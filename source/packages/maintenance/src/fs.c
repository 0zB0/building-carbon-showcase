#define _GNU_SOURCE
#include "internal.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

BcStatus mt_fail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Application maintenance operation failed; no connection details are logged");
}
bool mt_hash(const char *value) {
    if (!value || strlen(value) != 64) return false;
    for (size_t i = 0; i < 64; ++i)
        if (!((value[i] >= '0' && value[i] <= '9') || (value[i] >= 'a' && value[i] <= 'f'))) return false;
    return true;
}
bool mt_u64(const char *value, uint64_t *out) {
    if (!value || !*value || (value[0] == '0' && value[1])) return false;
    uint64_t n = 0;
    for (; *value; ++value) {
        if (*value < '0' || *value > '9' || n > (UINT64_MAX - (unsigned)(*value - '0')) / 10) return false;
        n = n * 10 + (unsigned)(*value - '0');
    }
    *out = n;
    return true;
}
const char *mt_text(yyjson_val *value, const char *key) {
    yyjson_val *v = yyjson_obj_get(value, key);
    const char *s = yyjson_get_str(v);
    return s && !memchr(s, 0, yyjson_get_len(v)) ? s : "";
}
bool mt_number(yyjson_val *v, uint64_t *out) {
    BcStringView raw = bc_json_number(v);
    if (!raw.data || raw.len > 20) return false;
    char text[21]; memcpy(text, raw.data, raw.len); text[raw.len] = 0;
    return mt_u64(text, out);
}
void mt_root_close(MtRoot *root) {
    if (root->fd >= 0) close(root->fd);
    root->fd = -1;
}
BcStatus mt_root(const char *path, bool create, MtRoot *out, BcError *e) {
    *out = (MtRoot){.fd = -1};
    if (!path || path[0] != '/' || strlen(path) > 4095 || strlen(path) < 2 || path[strlen(path)-1] == '/')
        return mt_fail(e, BC_INVALID_INPUT, "MAINTENANCE_ABSOLUTE_PATH_REQUIRED");
    char copy[4096]; strcpy(copy, path);
    int dir = open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    char *save = NULL, *part = strtok_r(copy, "/", &save);
    while (dir >= 0 && part) {
        char *next = strtok_r(NULL, "/", &save);
        if (!strcmp(part, ".") || !strcmp(part, "..")) { close(dir); dir = -1; break; }
        if (!next && create) {
            struct stat parent;
            if (fstat(dir, &parent) || parent.st_uid != geteuid() || (parent.st_mode & 0022) ||
                mkdirat(dir, part, 0700) || fsync(dir)) { close(dir); dir = -1; break; }
        }
        int child = openat(dir, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(dir); dir = child; part = next;
    }
    if (dir < 0 || fstat(dir, &out->st) || (out->st.st_mode & 0022)) {
        if (dir >= 0) close(dir);
        return mt_fail(e, BC_STORAGE_FAILURE, create ? "MAINTENANCE_NEW_PRIVATE_PATH_REQUIRED" : "MAINTENANCE_PATH_UNSAFE");
    }
    if (!realpath(path, out->path)) { close(dir); return mt_fail(e, BC_STORAGE_FAILURE, "MAINTENANCE_PATH_UNSAFE"); }
    struct stat current;
    if (lstat(out->path, &current) || current.st_dev != out->st.st_dev || current.st_ino != out->st.st_ino) {
        close(dir); return mt_fail(e, BC_STORAGE_FAILURE, "MAINTENANCE_PATH_CHANGED");
    }
    out->fd = dir;
    return BC_OK;
}
bool mt_related(const char *a, const char *b) {
    size_t n = strlen(a), m = strlen(b);
    return !strcmp(a,b) || (n < m && !memcmp(a,b,n) && b[n] == '/') ||
           (m < n && !memcmp(a,b,m) && a[m] == '/');
}
BcStatus mt_new_file(int root, const char *name, int *out, BcError *e) {
    *out = openat(root, name, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    return *out < 0 ? mt_fail(e, BC_STORAGE_FAILURE, "MAINTENANCE_EXCLUSIVE_FILE_REQUIRED") : BC_OK;
}
BcStatus mt_write(int fd, const void *bytes, size_t size, BcError *e) {
    const unsigned char *p = bytes;
    while (size) {
        size_t wanted = size > 65536 ? 65536 : size;
        ssize_t n = write(fd, p, wanted);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return mt_fail(e, BC_STORAGE_FAILURE, "MAINTENANCE_WRITE_FAILED");
        p += (size_t)n; size -= (size_t)n;
    }
    return BC_OK;
}
BcStatus mt_digest_fd(int fd, uint64_t limit, char hash[65], uint64_t *size, BcError *e) {
    struct stat st;
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_nlink != 1 ||
        (uint64_t)st.st_size > limit || lseek(fd,0,SEEK_SET) < 0)
        return mt_fail(e, BC_STORAGE_FAILURE, "MAINTENANCE_FILE_INVALID");
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) return mt_fail(e, BC_OUT_OF_MEMORY, "MAINTENANCE_HASH_MEMORY");
    unsigned char buffer[65536], digest[32]; unsigned length = 0; uint64_t total = 0;
    bool ok = EVP_DigestInit_ex(ctx,EVP_sha256(),NULL) == 1;
    while (ok) {
        ssize_t n = read(fd,buffer,sizeof(buffer));
        if (n < 0 && errno == EINTR) continue;
        if (!n) break;
        if (n < 0 || (uint64_t)n > limit - total) { ok=false; break; }
        total += (uint64_t)n;
        ok = EVP_DigestUpdate(ctx,buffer,(size_t)n) == 1;
    }
    ok = ok && total == (uint64_t)st.st_size && EVP_DigestFinal_ex(ctx,digest,&length) == 1 && length == 32;
    EVP_MD_CTX_free(ctx);
    if (!ok || lseek(fd,0,SEEK_SET) < 0) return mt_fail(e, BC_STORAGE_FAILURE, "MAINTENANCE_DIGEST_FAILED");
    static const char hex[]="0123456789abcdef";
    for (size_t i=0;i<32;++i) { hash[i*2]=hex[digest[i]>>4]; hash[i*2+1]=hex[digest[i]&15u]; }
    hash[64]=0; *size=total; return BC_OK;
}
BcStatus mt_read_file(int root, const char *name, size_t limit, BcString *out, BcError *e) {
    *out=(BcString){0};
    int fd=openat(root,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    struct stat st;
    if (fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=1 || st.st_size<0 || (uint64_t)st.st_size>limit) {
        if(fd>=0)close(fd);
        return mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_FILE_INVALID");
    }
    size_t size=(size_t)st.st_size;
    char *data=bc_alloc(&bc_system_allocator,size+1);
    if(!data){close(fd);return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");}
    size_t used=0;
    while(used<size){ssize_t n=read(fd,data+used,size-used);if(n<0&&errno==EINTR)continue;
        if(n<=0){bc_free(&bc_system_allocator,data);close(fd);return mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_READ_FAILED");}used+=(size_t)n;}
    close(fd);data[size]=0;*out=(BcString){data,size,&bc_system_allocator};return BC_OK;
}
static int subdir(int parent,const char *name,bool create){
    if(create && mkdirat(parent,name,0700) && errno!=EEXIST)return -1;
    int fd=openat(parent,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    struct stat st;
    if(fd>=0 && (fstat(fd,&st)||(st.st_mode&0022))){close(fd);return -1;}
    return fd;
}
BcStatus mt_copy_object(MtRoot *source,MtRoot *target,const BcArtifact *ref,BcError *e){
    int from=-1,objects=-1,prefix=-1,to=-1;
    BcArtifactStore store={.root_fd=source->fd,.staging_fd=-1,.objects_fd=-1,.allocator=&bc_system_allocator};
    store.objects_fd=subdir(source->fd,"sha256",false);
    BcStatus status=store.objects_fd<0?mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_OBJECT_ROOT"):bc_artifact_open_verified(&store,ref,&from,e);
    if(store.objects_fd>=0)close(store.objects_fd);
    char part[3]={ref->sha256[0],ref->sha256[1],0};
    if(status==BC_OK){objects=subdir(target->fd,"sha256",true);if(objects<0)status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_OBJECT_ROOT");}
    if(status==BC_OK){prefix=subdir(objects,part,true);if(prefix<0||fsync(objects))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SYNC_FAILED");}
    if(status==BC_OK)status=mt_new_file(prefix,ref->sha256,&to,e);
    unsigned char buffer[65536];uint64_t total=0;
    while(status==BC_OK){ssize_t n=read(from,buffer,sizeof(buffer));if(n<0&&errno==EINTR)continue;if(!n)break;
        if(n<0||(uint64_t)n>ref->byte_length-total){status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_COPY_FAILED");break;}
        total+=(uint64_t)n;status=mt_write(to,buffer,(size_t)n,e);}
    if(status==BC_OK && (total!=ref->byte_length||fchmod(to,0400)||fsync(to)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_COPY_FAILED");
    char hash[65];uint64_t size=0;
    if(status==BC_OK)status=mt_digest_fd(to,ref->byte_length,hash,&size,e);
    if(status==BC_OK && (strcmp(hash,ref->sha256)||size!=ref->byte_length))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_COPY_DIGEST");
    if(status==BC_OK && (fsync(prefix)||fsync(target->fd)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SYNC_FAILED");
    if(from>=0)close(from);
    if(to>=0)close(to);
    if(prefix>=0)close(prefix);
    if(objects>=0)close(objects);
    return status;
}
BcStatus mt_json_file(int root,const char *name,yyjson_mut_doc *doc,BcError *e){
    size_t length=0;char *bytes=yyjson_mut_write(doc,YYJSON_WRITE_NOFLAG,&length);
    if(!bytes)return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
    if(length>=MT_MANIFEST_BYTES){free(bytes);return mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_MANIFEST_LIMIT");}
    int fd=-1;BcStatus status=mt_new_file(root,name,&fd,e);
    if(status==BC_OK)status=mt_write(fd,bytes,length,e);
    if(status==BC_OK)status=mt_write(fd,"\n",1,e);
    if(status==BC_OK&&(fchmod(fd,0400)||fsync(fd)||fsync(root)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SYNC_FAILED");
    if(fd>=0)close(fd);
    free(bytes);return status;
}
static bool keys(yyjson_val *v,const char *const *names,size_t count){
    if(!yyjson_is_obj(v)||yyjson_obj_size(v)!=count)return false;
    for(size_t i=0;i<count;++i)if(!yyjson_obj_get(v,names[i]))return false;
    return true;
}
static bool safe_uuid(const char *s){
    if(strlen(s)!=36)return false;
    for(size_t i=0;i<36;++i){
        if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;}
        else if(!strchr("0123456789abcdef",s[i]))return false;
    }
    return true;
}
static bool safe_snapshot(const char *s){
    size_t n=strlen(s);
    if(!n||n>=128)return false;
    for(size_t i=0;i<n;++i)if(!strchr("0123456789abcdefABCDEF-",s[i]))return false;
    return true;
}
static BcStatus checked_file(int root,const char *path,yyjson_val *ref,BcError *e){
    uint64_t expected=0,size=0;const char *digest=mt_text(ref,"sha256");char actual[65];
    if(!mt_hash(digest)||!mt_number(yyjson_obj_get(ref,"byte_length"),&expected))return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_MANIFEST_INVALID");
    int fd=-1;
    if(!strcmp(path,"database.pgdump"))fd=openat(root,path,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    else {
        int objects=openat(root,"sha256",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        char part[3]={digest[0],digest[1],0};
        int prefix=objects>=0?openat(objects,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC):-1;
        if(prefix>=0)fd=openat(prefix,digest,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
        if(prefix>=0)close(prefix);
        if(objects>=0)close(objects);
    }
    if(fd<0)return mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_PACKAGE_FILE_MISSING");
    BcStatus status=mt_digest_fd(fd,expected,actual,&size,e);
    if(status==BC_OK&&!strcmp(path,"database.pgdump")){
        char magic[5];
        if(pread(fd,magic,sizeof(magic),0)!=(ssize_t)sizeof(magic)||memcmp(magic,"PGDMP",5))status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_DUMP_FORMAT");
    }
    close(fd);
    if(status==BC_OK&&(size!=expected||strcmp(digest,actual)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_PACKAGE_DIGEST");
    return status;
}
static bool expected_object(yyjson_val *objects,const char *hash){
    size_t lo=0,hi=yyjson_arr_size(objects);
    while(lo<hi){size_t mid=lo+(hi-lo)/2;int cmp=strcmp(hash,mt_text(yyjson_arr_get(objects,mid),"sha256"));if(!cmp)return true;if(cmp<0)hi=mid;else lo=mid+1;}
    return false;
}
static BcStatus reference_closure(yyjson_val *refs,yyjson_val *objects,BcError *e){
    size_t count=yyjson_arr_size(objects);
    bool *seen=calloc(count?count:1,sizeof(*seen));
    if(!seen)return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    BcStatus status=BC_OK;
    const char *const fields[]={"source","row","sha256","byte_length"};
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(refs);++i){
        yyjson_val *v=yyjson_arr_get(refs,i);const char *source=mt_text(v,"source"),*row=mt_text(v,"row"),*hash=mt_text(v,"sha256");uint64_t length=0;
        if(!keys(v,fields,4)||!mt_reference_source_known(source)||!*row||strlen(row)>512||!mt_hash(hash)||!mt_number(yyjson_obj_get(v,"byte_length"),&length)){
            status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_INVALID");break;
        }
        if(i){yyjson_val *previous=yyjson_arr_get(refs,i-1);int order=strcmp(mt_text(previous,"source"),source);
            if(order>0||(!order&&strcmp(mt_text(previous,"row"),row)>=0)){status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_ORDER");break;}}
        size_t lo=0,hi=count;
        while(lo<hi){size_t mid=lo+(hi-lo)/2;int order=strcmp(hash,mt_text(yyjson_arr_get(objects,mid),"sha256"));if(order<=0)hi=mid;else lo=mid+1;}
        uint64_t actual=0;
        if(lo>=count||strcmp(hash,mt_text(yyjson_arr_get(objects,lo),"sha256"))||!mt_number(yyjson_obj_get(yyjson_arr_get(objects,lo),"byte_length"),&actual)||actual!=length)
            status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_CLOSURE");
        else seen[lo]=true;
    }
    for(size_t i=0;status==BC_OK&&i<count;++i)if(!seen[i])status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_UNREFERENCED_OBJECT");
    free(seen);return status;
}
static BcStatus inventory(MtPackage *p,BcError *e){
    DIR *root=fdopendir(dup(p->root.fd));if(!root)return mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_PACKAGE_LIST");
    struct dirent *entry;size_t files=0;BcStatus status=BC_OK;
    while((entry=readdir(root))){const char *n=entry->d_name;if(!strcmp(n,".")||!strcmp(n,".."))continue;
        if(strcmp(n,"manifest.json")&&strcmp(n,"COMPLETE")&&strcmp(n,"database.pgdump")&&strcmp(n,"sha256")){status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PACKAGE_EXTRA_FILE");break;}++files;}
    closedir(root);if(status!=BC_OK)return status;if(files!=4)return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PACKAGE_INCOMPLETE");
    int objects=openat(p->root.fd,"sha256",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    DIR *dirs=objects>=0?fdopendir(objects):NULL;if(!dirs){if(objects>=0)close(objects);return mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_OBJECT_ROOT");}
    uint64_t count=0;
    while(status==BC_OK&&(entry=readdir(dirs))){const char *n=entry->d_name;if(!strcmp(n,".")||!strcmp(n,".."))continue;
        if(strlen(n)!=2||!strchr("0123456789abcdef",n[0])||!strchr("0123456789abcdef",n[1])){status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_OBJECT_PATH");break;}
        int fd=openat(objects,n,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);DIR *blobs=fd>=0?fdopendir(fd):NULL;
        if(!blobs){if(fd>=0)close(fd);status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_OBJECT_PATH");break;}
        bool nonempty=false;struct dirent *blob;
        while((blob=readdir(blobs))){const char *hash=blob->d_name;if(!strcmp(hash,".")||!strcmp(hash,".."))continue;nonempty=true;
            if(!mt_hash(hash)||hash[0]!=n[0]||hash[1]!=n[1]||!expected_object(yyjson_obj_get(p->value,"objects"),hash)){status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PACKAGE_EXTRA_OBJECT");break;}++count;}
        closedir(blobs);if(!nonempty&&status==BC_OK)status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PACKAGE_EXTRA_OBJECT");}
    closedir(dirs);
    if(status==BC_OK&&count!=p->result.object_count)status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PACKAGE_INCOMPLETE");
    return status;
}
void mt_package_close(MtPackage *p){bc_json_free(&p->manifest);mt_root_close(&p->root);p->value=NULL;}
BcStatus mt_package(const char *path,const char *expected,MtPackage *p,BcError *e){
    *p=(MtPackage){.root={.fd=-1}};
    BcStatus status=mt_root(path,false,&p->root,e);BcString raw={0},complete={0};
    if(status==BC_OK)status=mt_read_file(p->root.fd,"manifest.json",MT_MANIFEST_BYTES,&raw,e);
    if(status==BC_OK)status=bc_sha256(raw.data,raw.len,p->result.manifest_sha256,e);
    if(status==BC_OK&&expected&&(!mt_hash(expected)||strcmp(expected,p->result.manifest_sha256)))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_MANIFEST_PIN");
    if(status==BC_OK)status=mt_read_file(p->root.fd,"COMPLETE",65,&complete,e);
    if(status==BC_OK&&(complete.len!=65||complete.data[64]!='\n'||memcmp(complete.data,p->result.manifest_sha256,64)))status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PACKAGE_INCOMPLETE");
    BcJsonLimits limits={MT_MANIFEST_BYTES,10000000,32,4096,20};
    if(status==BC_OK)status=bc_json_parse(&bc_system_allocator,raw.data,raw.len,&limits,&p->manifest,e);
    bc_string_free(&raw);bc_string_free(&complete);p->value=yyjson_doc_get_root(p->manifest.doc);
    const char *const names[]={"format","backup_id","exported_snapshot","schema_version","registry_sha256","source_root","source_root_device","source_root_inode","dump","references","objects","snapshot_started_at","dump_finished_at","exporter_alive_until","backup_finished_at","fence_started_at","identity_backup"};
    uint64_t version=0;
    if(status==BC_OK&&(!keys(p->value,names,sizeof(names)/sizeof(names[0]))||strcmp(mt_text(p->value,"format"),BC_MAINTENANCE_FORMAT)||
        strcmp(mt_text(p->value,"identity_backup"),"outside_app_backup")||!mt_number(yyjson_obj_get(p->value,"schema_version"),&version)||!mt_schema_version_known(version)||
        !safe_uuid(mt_text(p->value,"backup_id"))||!mt_hash(mt_text(p->value,"registry_sha256"))||!safe_snapshot(mt_text(p->value,"exported_snapshot"))))status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_MANIFEST_INVALID");
    if(status==BC_OK){strcpy(p->result.backup_id,mt_text(p->value,"backup_id"));strcpy(p->result.exported_snapshot,mt_text(p->value,"exported_snapshot"));}
    char registry[65];
    if(status==BC_OK)status=mt_registry_hash(registry,e);
    bool registry_compatible=false;
    if(status==BC_OK)status=mt_registry_compatible(mt_text(p->value,"registry_sha256"),
        yyjson_obj_get(p->value,"references"),&registry_compatible,e);
    uint64_t device=0,inode=0;
    const char *source=mt_text(p->value,"source_root");
    if(status==BC_OK&&(!registry_compatible||source[0]!='/'||strlen(source)>4095||
        !mt_u64(mt_text(p->value,"source_root_device"),&device)||!mt_u64(mt_text(p->value,"source_root_inode"),&inode)||!inode))status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_MANIFEST_INVALID");
    const char *times[]={"fence_started_at","snapshot_started_at","dump_finished_at","exporter_alive_until","backup_finished_at"};uint64_t previous=0;
    for(size_t i=0;status==BC_OK&&i<sizeof(times)/sizeof(times[0]);++i){uint64_t current=0;
        if(!mt_number(yyjson_obj_get(p->value,times[i]),&current)||!current||current<previous)status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_SNAPSHOT_TIMELINE");
        previous=current;}
    yyjson_val *refs=yyjson_obj_get(p->value,"references"),*objects=yyjson_obj_get(p->value,"objects");
    if(status==BC_OK&&(!yyjson_is_arr(refs)||!yyjson_is_arr(objects)||yyjson_arr_size(refs)>MT_REFERENCES||yyjson_arr_size(objects)>MT_OBJECTS))status=mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
    const char *const dump_fields[]={"sha256","byte_length"};
    if(status==BC_OK&&!keys(yyjson_obj_get(p->value,"dump"),dump_fields,2))status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_MANIFEST_INVALID");
    if(status==BC_OK)status=checked_file(p->root.fd,"database.pgdump",yyjson_obj_get(p->value,"dump"),e);
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(objects);++i){yyjson_val *v=yyjson_arr_get(objects,i);const char *hash=mt_text(v,"sha256");uint64_t length=0;
        const char *const fields[]={"sha256","byte_length"};
        if(!keys(v,fields,2)||!mt_hash(hash)||!mt_number(yyjson_obj_get(v,"byte_length"),&length)||(i&&strcmp(mt_text(yyjson_arr_get(objects,i-1),"sha256"),hash)>=0)||length>UINT64_MAX-p->result.copied_bytes){status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_OBJECT_MANIFEST");break;}
        p->result.copied_bytes+=length;char object_path[80];snprintf(object_path,sizeof(object_path),"sha256/%.2s/%s",hash,hash);status=checked_file(p->root.fd,object_path,v,e);}
    if(status==BC_OK)status=reference_closure(refs,objects,e);
    if(status==BC_OK){p->result.object_count=(uint64_t)yyjson_arr_size(objects);p->result.reference_count=(uint64_t)yyjson_arr_size(refs);status=inventory(p,e);}
    if(status!=BC_OK)mt_package_close(p);
    return status;
}
