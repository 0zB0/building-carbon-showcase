#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

BcStatus jobs_error(BcError *e,BcStatus status,const char *code) {
    return bc_error(e,status,code,"","Job operation could not be completed");
}
bool jobs_id(const char *s) {
    if(!s || strlen(s)!=36)return false;
    for(size_t i=0;i<36;++i) {
        if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;}
        else if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')))return false;
    }
    return true;
}
bool jobs_hash(const char *s) {
    if(!s || strlen(s)!=64)return false;
    for(size_t i=0;i<64;++i)if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')))return false;
    return true;
}
const char *jobs_text(yyjson_val *v,const char *key) {
    yyjson_val *s=yyjson_obj_get(v,key);
    return yyjson_is_str(s)&&!memchr(yyjson_get_str(s),0,yyjson_get_len(s))?yyjson_get_str(s):"";
}
bool jobs_same(yyjson_val *a,yyjson_val *b,const char *key) {
    return bc_json_equal(yyjson_obj_get(a,key),yyjson_obj_get(b,key));
}
bool jobs_pin(yyjson_val *ref,yyjson_val *record) {
    return ref && record && jobs_same(ref,record,"id") && jobs_same(ref,record,"content_hash");
}
BcStatus jobs_sql(BcStore *s,const char *sql,int n,const char *const *values,const int *lengths,
    const int *formats,PGresult **out,BcError *e) {
    *out=NULL;
    if(!s || !s->connection || !s->in_transaction || !s->authorized)return jobs_error(e,BC_INVALID_INPUT,"DB_AUTHORIZATION_REQUIRED");
    PGresult *r=PQexecParams(s->connection,sql,n,NULL,values,lengths,formats,0);
    if(!r || (PQresultStatus(r)!=PGRES_TUPLES_OK && PQresultStatus(r)!=PGRES_COMMAND_OK)) {
        const char *state=r?PQresultErrorField(r,PG_DIAG_SQLSTATE):NULL;
        BcStatus status=state && (!strcmp(state,"40001")||!strcmp(state,"40P01")||!strcmp(state,"55P03"))?BC_CONFLICT:BC_STORAGE_FAILURE;
        PQclear(r);return jobs_error(e,status,status==BC_CONFLICT?"DB_RETRY_TRANSACTION":"DATABASE_UNAVAILABLE");
    }
    *out=r;return BC_OK;
}
yyjson_mut_doc *jobs_document(BcAllocator *a) {
    yyjson_alc alc={a->allocate,a->resize,a->release,a->context};return yyjson_mut_doc_new(&alc);
}
bool jobs_string(yyjson_mut_doc *d,yyjson_mut_val *o,const char *key,const char *value) {
    return value && yyjson_mut_obj_add_strcpy(d,o,key,value);
}
bool jobs_copy(yyjson_mut_doc *d,yyjson_mut_val *o,const char *key,yyjson_val *value) {
    return value && yyjson_mut_obj_add_val(d,o,key,yyjson_val_mut_copy(d,value));
}
BcStatus jobs_freeze(BcAllocator *a,yyjson_mut_doc *d,yyjson_mut_val *root,size_t maximum,BcJson *out,BcError *e) {
    *out=(BcJson){0};yyjson_alc alc={a->allocate,a->resize,a->release,a->context};
    yyjson_mut_doc_set_root(d,root);size_t n=0;char *bytes=yyjson_mut_write_opts(d,0,&alc,&n,NULL);
    if(!bytes)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcJsonLimits limits=bc_json_limits();limits.max_bytes=maximum;limits.max_string_bytes=10u*1024u*1024u;limits.max_nodes=4000000;
    BcStatus status=bc_json_parse(a,bytes,n,&limits,out,e);bc_free(a,bytes);return status;
}
BcStatus jobs_bytes(BcAllocator *a,yyjson_val *v,BcString *out,BcError *e) {
    *out=(BcString){0};yyjson_alc alc={a->allocate,a->resize,a->release,a->context};size_t n=0;
    char *bytes=yyjson_val_write_opts(v,0,&alc,&n,NULL);
    if(!bytes)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    *out=(BcString){bytes,n,a};return BC_OK;
}
BcStatus jobs_bytea(BcAllocator *a,PGresult *r,int row,int col,size_t maximum,BcString *out,BcError *e) {
    *out=(BcString){0};size_t n=0;unsigned char *bytes=PQunescapeBytea((unsigned char*)PQgetvalue(r,row,col),&n);
    if(!bytes)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(n>maximum){PQfreemem(bytes);return jobs_error(e,BC_RESOURCE_LIMIT,"JOB_RECORD_LIMIT");}
    char *copy=bc_alloc(a,n+1);if(!copy){PQfreemem(bytes);return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
    memcpy(copy,bytes,n);copy[n]=0;PQfreemem(bytes);*out=(BcString){copy,n,a};return BC_OK;
}
static void uuid_bytes(const unsigned char bytes[16],char out[37]) {
    static const char hex[]="0123456789abcdef";size_t p=0;
    for(size_t i=0;i<16;++i){if(i==4||i==6||i==8||i==10)out[p++]='-';out[p++]=hex[bytes[i]>>4];out[p++]=hex[bytes[i]&15u];}
    out[p]=0;
}
/* UUIDs below identify application records/attempt owners, never credentials. */
BcStatus jobs_new_id(char out[37],BcError *e) {
    unsigned char bytes[16];if(RAND_bytes(bytes,sizeof(bytes))!=1)return jobs_error(e,BC_INTERNAL_ERROR,"RECORD_ID_FAILED");
    bytes[6]=(unsigned char)((bytes[6]&15u)|64u);bytes[8]=(unsigned char)((bytes[8]&63u)|128u);uuid_bytes(bytes,out);return BC_OK;
}
BcStatus jobs_time(int offset,char out[32],BcError *e) {
    time_t now=time(NULL);if(now==(time_t)-1 || offset<0 || offset>86400)return jobs_error(e,BC_INTERNAL_ERROR,"CLOCK_FAILED");
    now+=(time_t)offset;struct tm utc;
    if(!gmtime_r(&now,&utc) || !strftime(out,32,"%Y-%m-%dT%H:%M:%SZ",&utc))return jobs_error(e,BC_INTERNAL_ERROR,"CLOCK_FAILED");
    return BC_OK;
}
BcStatus jobs_record_id(BcAllocator *a,const char *job,const char *kind,const char *item,char out[37],BcError *e) {
    if(!jobs_id(job) || !kind || !item)return jobs_error(e,BC_INVALID_INPUT,"RECORD_ID_ARGUMENT");
    yyjson_mut_doc *d=jobs_document(a);if(!d)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_val *array=yyjson_mut_arr(d);BcJson frozen={0};BcString name={0};
    bool ok=array && yyjson_mut_arr_add_strcpy(d,array,job) && yyjson_mut_arr_add_strcpy(d,array,kind) && yyjson_mut_arr_add_strcpy(d,array,item);
    BcStatus status=ok?jobs_freeze(a,d,array,65536,&frozen,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=bc_canonical_encode(a,BC_CANONICAL_JSON,yyjson_doc_get_root(frozen.doc),"",&name,e);
    const unsigned char url_namespace[16]={0x6b,0xa7,0xb8,0x11,0x9d,0xad,0x11,0xd1,0x80,0xb4,0x00,0xc0,0x4f,0xd4,0x30,0xc8};
    const char prefix[]="building-carbon:job-record:v1:";unsigned char digest[20];unsigned n=0;
    EVP_MD_CTX *hash=status==BC_OK?EVP_MD_CTX_new():NULL;
    if(status==BC_OK && !hash)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK && (EVP_DigestInit_ex(hash,EVP_sha1(),NULL)!=1 || EVP_DigestUpdate(hash,url_namespace,sizeof(url_namespace))!=1 ||
        EVP_DigestUpdate(hash,prefix,sizeof(prefix)-1)!=1 || EVP_DigestUpdate(hash,name.data,name.len)!=1 || EVP_DigestFinal_ex(hash,digest,&n)!=1 || n!=20))
        status=jobs_error(e,BC_CAPABILITY_UNAVAILABLE,"UUID_V5_UNAVAILABLE");
    if(status==BC_OK){digest[6]=(unsigned char)((digest[6]&15u)|80u);digest[8]=(unsigned char)((digest[8]&63u)|128u);uuid_bytes(digest,out);}
    EVP_MD_CTX_free(hash);bc_string_free(&name);bc_json_free(&frozen);yyjson_mut_doc_free(d);return status;
}
BcStatus jobs_lock_project(BcStore *s,const char *project,BcError *e) {
    if(!jobs_id(project))return jobs_error(e,BC_INVALID_INPUT,"PROJECT_ID_INVALID");
    const char *p[]={s->workspace,project};PGresult *r=NULL;
    BcStatus status=jobs_sql(s,"SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='base' AND slot_kind='project' AND slot_id=$2::uuid FOR UPDATE",2,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"PROJECT_NOT_FOUND");
    PQclear(r);return status;
}
BcStatus jobs_record(BcStore *s,const char *project,const char *namespace_name,const char *kind,
    yyjson_val *v,const char *hash_member,BcError *e) {
    const char *id=jobs_text(v,"id"),*hash=jobs_text(v,hash_member);if(!jobs_id(id) || !jobs_hash(hash))return jobs_error(e,BC_INVALID_INPUT,"JOB_RECORD_PIN");
    BcString bytes={0};BcStatus status=jobs_bytes(s->allocator,v,&bytes,e);
    BcRecordRef ref={namespace_name,kind,id,hash,hash_member && !strcmp(namespace_name,"quantity")?hash_member:"record"};
    if(status==BC_OK)status=bc_store_record_put(s,project,&ref,(BcStringView){bytes.data,bytes.len},e);
    bc_string_free(&bytes);return status;
}
BcStatus jobs_artifact_descriptor(yyjson_val *v,BcArtifact *out,BcError *e) {
    const char *hash=jobs_text(v,"sha256");yyjson_val *length=yyjson_obj_get(v,"byte_length");uint64_t n=0;
    if(!jobs_hash(hash) || !yyjson_is_obj(v) || yyjson_obj_size(v)!=2)return jobs_error(e,BC_INVALID_INPUT,"JOB_ARTIFACT_DESCRIPTOR");
    if(yyjson_is_uint(length))n=yyjson_get_uint(length);
    else if(yyjson_is_raw(length)) {
        const char *raw=yyjson_get_raw(length);size_t count=yyjson_get_len(length);
        if(!count)return jobs_error(e,BC_INVALID_INPUT,"JOB_ARTIFACT_DESCRIPTOR");
        for(size_t i=0;i<count;++i){if(raw[i]<'0'||raw[i]>'9'||n>(UINT64_MAX-(uint64_t)(raw[i]-'0'))/10)return jobs_error(e,BC_INVALID_INPUT,"JOB_ARTIFACT_DESCRIPTOR");n=n*10+(uint64_t)(raw[i]-'0');}
    } else return jobs_error(e,BC_INVALID_INPUT,"JOB_ARTIFACT_DESCRIPTOR");
    if(!n || n>64u*1024u*1024u)return jobs_error(e,BC_RESOURCE_LIMIT,"JOB_ARTIFACT_LIMIT");
    memcpy(out->sha256,hash,65);out->byte_length=n;return BC_OK;
}
