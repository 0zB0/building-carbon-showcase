#define _GNU_SOURCE
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

BcMaintenanceConfig bc_maintenance_config(void){
    return(BcMaintenanceConfig){.max_objects=100000,.max_total_bytes=UINT64_C(1099511627776),
        .max_dump_bytes=UINT64_C(68719476736),.timeout_seconds=3600};
}
static uint64_t timestamp(void){time_t now=time(NULL);return now>0?(uint64_t)now:0;}
static BcStatus phase(const BcMaintenanceConfig *c,const char *name,const BcMaintenanceResult *r,BcError *e){
    return !c->progress||c->progress(c->progress_context,name,r->backup_id,r->exported_snapshot)?BC_OK:mt_fail(e,BC_CANCELLED,"MAINTENANCE_CANCELLED");
}
static bool config(const BcMaintenanceConfig *c){
    return c&&c->database_reference&&c->artifact_root&&c->postgres_bin&&c->max_objects&&
        c->max_objects<=MT_OBJECTS&&c->max_total_bytes&&c->max_dump_bytes&&c->timeout_seconds&&c->timeout_seconds<=86400;
}
static BcStatus command(PGconn *c,const char *sql,BcError *e){
    PGresult *r=mt_query(c,sql,0,NULL,e);if(!r)return e?e->status:BC_STORAGE_FAILURE;PQclear(r);return BC_OK;
}
static BcStatus backup_id(char out[37],BcError *e){
    /* Operational package identity, never an authentication credential. */
    unsigned char bytes[16];if(RAND_bytes(bytes,sizeof(bytes))!=1)return mt_fail(e,BC_INTERNAL_ERROR,"MAINTENANCE_ID_FAILED");
    bytes[6]=(unsigned char)((bytes[6]&15u)|64u);bytes[8]=(unsigned char)((bytes[8]&63u)|128u);
    static const char hex[]="0123456789abcdef";size_t p=0;
    for(size_t i=0;i<16;++i){if(i==4||i==6||i==8||i==10)out[p++]='-';out[p++]=hex[bytes[i]>>4];out[p++]=hex[bytes[i]&15u];}out[p]=0;return BC_OK;
}
static BcStatus safe_new_root(const char *path,const char *protected_a,const char *protected_b,MtRoot *out,BcError *e){
    if(!path||path[0]!='/'||strlen(path)>4095||!strrchr(path,'/')||path[strlen(path)-1]=='/')return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_ABSOLUTE_PATH_REQUIRED");
    char parent[4096],proposed[4096];strcpy(parent,path);char *slash=strrchr(parent,'/');
    const char *leaf=path+(size_t)(slash-parent)+1;
    if(!*leaf||!strcmp(leaf,".")||!strcmp(leaf,".."))return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PATH_UNSAFE");
    if(slash==parent)slash[1]=0;else *slash=0;
    MtRoot p={.fd=-1};BcStatus status=mt_root(parent,false,&p,e);
    if(status!=BC_OK)return status;
    int n=snprintf(proposed,sizeof(proposed),"%s%s%s",p.path,strcmp(p.path,"/")?"/":"",leaf);mt_root_close(&p);
    if(n<0||(size_t)n>=sizeof(proposed)||(protected_a&&mt_related(proposed,protected_a))||(protected_b&&mt_related(proposed,protected_b)))
        return mt_fail(e,BC_CONFLICT,"MAINTENANCE_SOURCE_TARGET_OVERLAP");
    return mt_root(path,true,out,e);
}
BcStatus bc_maintenance_gc_guard(PGconn *c,bool *allowed,BcError *e){
    if(allowed)*allowed=false;
    if(!c||!allowed||PQstatus(c)!=CONNECTION_OK||PQtransactionStatus(c)!=PQTRANS_IDLE)return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_GC_CONNECTION");
    BcStatus status=command(c,"BEGIN; SELECT pg_advisory_xact_lock(1840911,14)",e);
    PGresult *r=status==BC_OK?mt_query(c,"SELECT EXISTS(SELECT 1 FROM carbon.backup_fences WHERE state='active')",0,NULL,e):NULL;
    if(!r&&status==BC_OK)status=e?e->status:BC_STORAGE_FAILURE;
    if(r&&(PQntuples(r)!=1||PQgetisnull(r,0,0)||(strcmp(PQgetvalue(r,0,0),"t")&&strcmp(PQgetvalue(r,0,0),"f"))))
        status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_GC_FENCE_CHECK");
    bool active=r&&PQntuples(r)==1&&!strcmp(PQgetvalue(r,0,0),"t");PQclear(r);
    if(status!=BC_OK||active){PGresult *rollback=PQexec(c,"ROLLBACK");PQclear(rollback);return status;}
    *allowed=true;return BC_OK;
}
BcStatus bc_maintenance_gc_guard_end(PGconn *c,BcError *e){
    if(!c||PQtransactionStatus(c)!=PQTRANS_INTRANS)return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_GC_TRANSACTION");
    return command(c,"COMMIT",e);
}
static int object_order(const void *left,const void *right){return strcmp(((const BcArtifact *)left)->sha256,((const BcArtifact *)right)->sha256);}
static BcStatus objects(yyjson_val *refs,const BcMaintenanceConfig *cfg,BcArtifact **out,size_t *count,uint64_t *bytes,BcError *e){
    *out=NULL;*count=0;*bytes=0;size_t n=yyjson_arr_size(refs),size=0;
    if(!bc_size_multiply(n?n:1,sizeof(**out),&size))return mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
    BcArtifact *list=bc_alloc(&bc_system_allocator,size);if(!list)return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    for(size_t i=0;i<n;++i){yyjson_val *v=yyjson_arr_get(refs,i);const char *hash=mt_text(v,"sha256");uint64_t length=0;
        if(!mt_hash(hash)||!mt_number(yyjson_obj_get(v,"byte_length"),&length)){bc_free(&bc_system_allocator,list);return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_INVALID");}
        strcpy(list[i].sha256,hash);list[i].byte_length=length;}
    qsort(list,n,sizeof(*list),object_order);size_t unique=0;
    for(size_t i=0;i<n;++i){if(unique&&!strcmp(list[unique-1].sha256,list[i].sha256)){
            if(list[unique-1].byte_length!=list[i].byte_length){bc_free(&bc_system_allocator,list);return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_LENGTH_CONFLICT");}continue;}
        if(unique>=cfg->max_objects||list[i].byte_length>cfg->max_total_bytes-*bytes){bc_free(&bc_system_allocator,list);return mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_COPY_LIMIT");}
        *bytes+=list[i].byte_length;list[unique++]=list[i];}
    *out=list;*count=unique;return BC_OK;
}
static BcStatus empty_sha256(MtRoot *root,BcError *e){
    if(mkdirat(root->fd,"sha256",0700)||fsync(root->fd))return mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_OBJECT_ROOT");
    return BC_OK;
}
static BcStatus write_manifest(MtRoot *package,MtRoot *source,BcMaintenanceResult *result,yyjson_val *refs,
                               BcArtifact *list,size_t count,const char *dump_hash,uint64_t dump_size,
                               uint64_t fence_time,uint64_t snapshot_time,uint64_t dump_time,uint64_t exporter_time,
                               uint64_t schema_version,BcError *e){
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *root=doc?yyjson_mut_obj(doc):NULL,*dump=doc?yyjson_mut_obj(doc):NULL,*array=doc?yyjson_mut_arr(doc):NULL;
    char registry_hash[65]={0},device[32],inode[32];BcStatus status=mt_registry_hash(registry_hash,e);
    (void)snprintf(device,sizeof(device),"%ju",(uintmax_t)source->st.st_dev);(void)snprintf(inode,sizeof(inode),"%ju",(uintmax_t)source->st.st_ino);
    bool ok=root&&dump&&array&&yyjson_mut_obj_add_str(doc,root,"format",BC_MAINTENANCE_FORMAT)&&
        yyjson_mut_obj_add_strcpy(doc,root,"backup_id",result->backup_id)&&yyjson_mut_obj_add_strcpy(doc,root,"exported_snapshot",result->exported_snapshot)&&
        yyjson_mut_obj_add_uint(doc,root,"schema_version",schema_version)&&yyjson_mut_obj_add_strcpy(doc,root,"registry_sha256",registry_hash)&&
        yyjson_mut_obj_add_strcpy(doc,root,"source_root",source->path)&&yyjson_mut_obj_add_strcpy(doc,root,"source_root_device",device)&&yyjson_mut_obj_add_strcpy(doc,root,"source_root_inode",inode)&&
        yyjson_mut_obj_add_strcpy(doc,dump,"sha256",dump_hash)&&yyjson_mut_obj_add_uint(doc,dump,"byte_length",dump_size)&&yyjson_mut_obj_add_val(doc,root,"dump",dump)&&
        yyjson_mut_obj_add_val(doc,root,"references",yyjson_val_mut_copy(doc,refs))&&yyjson_mut_obj_add_val(doc,root,"objects",array)&&
        yyjson_mut_obj_add_uint(doc,root,"snapshot_started_at",snapshot_time)&&yyjson_mut_obj_add_uint(doc,root,"dump_finished_at",dump_time)&&
        yyjson_mut_obj_add_uint(doc,root,"exporter_alive_until",exporter_time)&&yyjson_mut_obj_add_uint(doc,root,"backup_finished_at",timestamp())&&
        yyjson_mut_obj_add_uint(doc,root,"fence_started_at",fence_time)&&yyjson_mut_obj_add_str(doc,root,"identity_backup","outside_app_backup");
    for(size_t i=0;ok&&i<count;++i){yyjson_mut_val *v=yyjson_mut_obj(doc);ok=v&&yyjson_mut_obj_add_strcpy(doc,v,"sha256",list[i].sha256)&&yyjson_mut_obj_add_uint(doc,v,"byte_length",list[i].byte_length)&&yyjson_mut_arr_append(array,v);}
    if(doc)yyjson_mut_doc_set_root(doc,root);
    if(status==BC_OK)status=ok?mt_json_file(package->fd,"manifest.json",doc,e):mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
    yyjson_mut_doc_free(doc);BcString manifest={0};
    if(status==BC_OK)status=mt_read_file(package->fd,"manifest.json",MT_MANIFEST_BYTES,&manifest,e);
    if(status==BC_OK)status=bc_sha256(manifest.data,manifest.len,result->manifest_sha256,e);
    bc_string_free(&manifest);int complete=-1;
    if(status==BC_OK)status=mt_new_file(package->fd,"COMPLETE",&complete,e);
    if(status==BC_OK)status=mt_write(complete,result->manifest_sha256,64,e);
    if(status==BC_OK)status=mt_write(complete,"\n",1,e);
    if(status==BC_OK&&(fchmod(complete,0400)||fsync(complete)||fsync(package->fd)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SYNC_FAILED");
    if(complete>=0)close(complete);
    return status;
}
BcStatus bc_maintenance_backup(const BcMaintenanceConfig *cfg,const char *path,BcMaintenanceResult *out,BcError *e){
    if(out)*out=(BcMaintenanceResult){0};
    if(!config(cfg)||!path||!out)return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_CONFIG_REQUIRED");
    MtRoot source={.fd=-1},package={.fd=-1};PGconn *exporter=NULL,*reader=NULL;PGresult *r=NULL;BcJson refs={0};BcArtifact *list=NULL;
    size_t count=0;uint64_t total=0,fence_time=0,snapshot_time=0,dump_time=0,exporter_time=0,schema_version=0;int dump=-1;char dump_hash[65];uint64_t dump_size=0;
    BcStatus status=mt_root(cfg->artifact_root,false,&source,e);
    if(status==BC_OK)status=safe_new_root(path,source.path,NULL,&package,e);
    if(status==BC_OK)status=empty_sha256(&package,e);
    if(status==BC_OK){exporter=mt_connect(cfg->database_reference,e);if(!exporter)status=e?e->status:BC_STORAGE_FAILURE;}
    /* A committed retention fence must survive a crash regardless of the
       caller's session preference. fsync cannot be repaired at session scope. */
    if(status==BC_OK){r=mt_query(exporter,"SHOW fsync",0,NULL,e);
        if(!r||PQntuples(r)!=1||strcmp(PQgetvalue(r,0,0),"on"))status=mt_fail(e,BC_CAPABILITY_UNAVAILABLE,"MAINTENANCE_DURABILITY_REQUIRED");
        PQclear(r);}
    if(status==BC_OK)status=command(exporter,"SET synchronous_commit=on",e);
    if(status==BC_OK)status=backup_id(out->backup_id,e);
    if(status==BC_OK)status=command(exporter,"BEGIN; SELECT pg_advisory_xact_lock(1840911,14)",e);
    const char *id[]={out->backup_id};
    if(status==BC_OK){r=mt_query(exporter,"INSERT INTO carbon.backup_fences(id,state) VALUES($1::uuid,'active') RETURNING floor(extract(epoch FROM started_at))::bigint::text",1,id,e);
        if(!r||PQntuples(r)!=1||!mt_u64(PQgetvalue(r,0,0),&fence_time))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_FENCE_REQUIRED");
        PQclear(r);}
    if(status==BC_OK)status=command(exporter,"COMMIT",e);
    if(status==BC_OK)status=phase(cfg,"fence_committed",out,e);
    if(status==BC_OK)status=command(exporter,"BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY",e);
    if(status==BC_OK){r=mt_query(exporter,"SELECT pg_export_snapshot()",0,NULL,e);
        if(!r||PQntuples(r)!=1||strlen(PQgetvalue(r,0,0))>=sizeof(out->exported_snapshot))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SNAPSHOT_EXPORT");
        else strcpy(out->exported_snapshot,PQgetvalue(r,0,0));
        PQclear(r);snapshot_time=timestamp();}
    if(status==BC_OK)status=phase(cfg,"snapshot_exported",out,e);
    if(status==BC_OK){reader=mt_connect(cfg->database_reference,e);if(!reader)status=e?e->status:BC_STORAGE_FAILURE;}
    if(status==BC_OK)status=command(reader,"BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY",e);
    if(status==BC_OK){char *literal=PQescapeLiteral(reader,out->exported_snapshot,strlen(out->exported_snapshot));char sql[512];
        int n=literal?snprintf(sql,sizeof(sql),"SET TRANSACTION SNAPSHOT %s",literal):-1;PQfreemem(literal);
        status=n<0||(size_t)n>=sizeof(sql)?mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SNAPSHOT_IMPORT"):command(reader,sql,e);}
    if(status==BC_OK)status=mt_schema(reader,&schema_version,e);
    if(status==BC_OK)status=mt_references(reader,&refs,e);
    if(status==BC_OK)status=objects(yyjson_doc_get_root(refs.doc),cfg,&list,&count,&total,e);
    if(status==BC_OK)status=command(reader,"COMMIT",e);
    if(status==BC_OK)status=phase(cfg,"references_imported",out,e);
    if(status==BC_OK)status=mt_new_file(package.fd,"database.pgdump",&dump,e);
    if(status==BC_OK)status=phase(cfg,"dump_started",out,e);
    if(status==BC_OK)status=mt_run_pg(exporter,cfg,false,out->exported_snapshot,dump,e);
    if(status==BC_OK&&(fchmod(dump,0400)||fsync(dump)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SYNC_FAILED");
    if(status==BC_OK)status=mt_digest_fd(dump,cfg->max_dump_bytes,dump_hash,&dump_size,e);
    if(status==BC_OK){r=mt_query(exporter,"SELECT 1",0,NULL,e);if(!r||PQtransactionStatus(exporter)!=PQTRANS_INTRANS)status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_EXPORTER_GONE");PQclear(r);dump_time=timestamp();}
    if(status==BC_OK)status=phase(cfg,"dump_finished",out,e);
    if(status==BC_OK)status=command(exporter,"COMMIT",e);
    if(status==BC_OK){exporter_time=timestamp();status=phase(cfg,"copy_started",out,e);}
    for(size_t i=0;status==BC_OK&&i<count;++i){status=mt_copy_object(&source,&package,&list[i],e);if(status==BC_OK)status=phase(cfg,"object_copied",out,e);}
    if(status==BC_OK)status=write_manifest(&package,&source,out,yyjson_doc_get_root(refs.doc),list,count,dump_hash,dump_size,fence_time,snapshot_time,dump_time,exporter_time,schema_version,e);
    MtPackage checked={.root={.fd=-1}};
    if(status==BC_OK)status=mt_package(path,out->manifest_sha256,&checked,e);
    if(status==BC_OK){*out=checked.result;mt_package_close(&checked);status=phase(cfg,"package_verified",out,e);}
    if(status==BC_OK){const char *parameters[]={out->backup_id,out->manifest_sha256};r=mt_query(exporter,"UPDATE carbon.backup_fences SET state='verified',manifest_hash=$2 WHERE id=$1::uuid AND state='active' RETURNING id",2,parameters,e);
        if(!r||PQntuples(r)!=1)status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_FENCE_STATE_CHANGED");
        PQclear(r);}
    /* On every failure the already committed fence remains active. Closing an
       exporter rolls back only its read transaction, never that durable fence. */
    if(dump>=0)close(dump);
    PQfinish(reader);PQfinish(exporter);bc_json_free(&refs);bc_free(&bc_system_allocator,list);mt_root_close(&source);mt_root_close(&package);return status;
}
BcStatus bc_maintenance_verify(const char *path,const char *expected,BcMaintenanceResult *out,BcError *e){
    if(!out)return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_RESULT_REQUIRED");
    *out=(BcMaintenanceResult){0};
    MtPackage package={.root={.fd=-1}};BcStatus status=mt_package(path,expected,&package,e);
    if(status==BC_OK)*out=package.result;
    mt_package_close(&package);return status;
}
BcStatus bc_maintenance_restore(const BcMaintenanceConfig *cfg,const char *path,const char *expected,BcMaintenanceResult *out,BcError *e){
    if(out)*out=(BcMaintenanceResult){0};
    if(!config(cfg)||!out||!mt_hash(expected))return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_TRUSTED_MANIFEST_REQUIRED");
    MtPackage package={.root={.fd=-1}};MtRoot target={.fd=-1};PGconn *connection=NULL;int dump=-1;BcJson references={0};
    BcStatus status=mt_package(path,expected,&package,e);
    uint64_t dump_length=0,schema_version=0,manifest_schema_version=0;
    if(status==BC_OK&&!mt_number(yyjson_obj_get(package.value,"schema_version"),&manifest_schema_version))
        status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_MANIFEST_INVALID");
    if(status==BC_OK&&(!mt_number(yyjson_obj_get(yyjson_obj_get(package.value,"dump"),"byte_length"),&dump_length)||
        package.result.object_count>cfg->max_objects||package.result.copied_bytes>cfg->max_total_bytes||dump_length>cfg->max_dump_bytes))
        status=mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_RESTORE_LIMIT");
    if(status==BC_OK){*out=package.result;connection=mt_connect(cfg->database_reference,e);if(!connection)status=e?e->status:BC_STORAGE_FAILURE;}
    PGresult *r=NULL;
    /* The target may already contain operators/functions and a database or
       role search_path that prefers public. Refusal must not execute them. */
    if(status==BC_OK)status=command(connection,"SET search_path=pg_catalog",e);
    /* A relation-only check misses executable functions, standalone types and
       other namespaced objects. Catalog dependencies cover every public object;
       extensions also need a check when all their objects live in pg_catalog.
       Only the default template extension is admitted in an empty target. */
    if(status==BC_OK){r=mt_query(connection,
        "SELECT EXISTS(SELECT 1 FROM pg_catalog.pg_namespace WHERE nspname NOT IN('pg_catalog','information_schema','public') AND nspname NOT LIKE 'pg_%') "
        "OR EXISTS(SELECT 1 FROM pg_catalog.pg_depend d JOIN pg_catalog.pg_namespace n ON n.oid=d.refobjid "
        "WHERE d.refclassid='pg_catalog.pg_namespace'::pg_catalog.regclass AND n.nspname='public') "
        "OR EXISTS(SELECT 1 FROM pg_catalog.pg_extension x JOIN pg_catalog.pg_namespace n ON n.oid=x.extnamespace "
        "WHERE x.extname<>'plpgsql' OR n.nspname<>'pg_catalog')",0,NULL,e);
        if(!r||PQntuples(r)!=1||strcmp(PQgetvalue(r,0,0),"f"))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_EMPTY_SEPARATE_DATABASE_REQUIRED");
        PQclear(r);}
    if(status==BC_OK)status=safe_new_root(cfg->artifact_root,mt_text(package.value,"source_root"),package.root.path,&target,e);
    uint64_t device=0,inode=0;
    if(status==BC_OK&&(!mt_u64(mt_text(package.value,"source_root_device"),&device)||!mt_u64(mt_text(package.value,"source_root_inode"),&inode)||
        (device==(uint64_t)target.st.st_dev&&inode==(uint64_t)target.st.st_ino)))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_SOURCE_TARGET_OVERLAP");
    if(status==BC_OK)status=empty_sha256(&target,e);
    if(status==BC_OK&&(mkdirat(target.fd,"staging",0700)||fsync(target.fd)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SYNC_FAILED");
    if(status==BC_OK){dump=openat(package.root.fd,"database.pgdump",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(dump<0)status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_PACKAGE_FILE_MISSING");}
    /* Execute only the same pinned bytes that passed the external manifest
       check, even if another process replaces the package directory entry. */
    if(status==BC_OK){char actual[65];uint64_t length=0;
        status=mt_digest_fd(dump,dump_length,actual,&length,e);
        if(status==BC_OK&&(length!=dump_length||strcmp(actual,mt_text(yyjson_obj_get(package.value,"dump"),"sha256"))))
            status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_PACKAGE_DIGEST");}
    if(status==BC_OK)status=mt_run_pg(connection,cfg,true,NULL,dump,e);
    if(status==BC_OK)status=command(connection,"BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY",e);
    if(status==BC_OK)status=mt_schema(connection,&schema_version,e);
    if(status==BC_OK&&schema_version!=manifest_schema_version)
        status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_SCHEMA_MANIFEST_MISMATCH");
    if(status==BC_OK){const char *id[]={out->backup_id};r=mt_query(connection,"SELECT state FROM carbon.backup_fences WHERE id=$1::uuid",1,id,e);
        if(!r||PQntuples(r)!=1||strcmp(PQgetvalue(r,0,0),"active"))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_MIXED_DATABASE_SNAPSHOT");
        PQclear(r);}
    if(status==BC_OK)status=mt_references(connection,&references,e);
    if(status==BC_OK&&!bc_json_equal(yyjson_doc_get_root(references.doc),yyjson_obj_get(package.value,"references")))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_DATABASE_REFERENCE_MISMATCH");
    yyjson_val *array=yyjson_obj_get(package.value,"objects");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(array);++i){yyjson_val *v=yyjson_arr_get(array,i);BcArtifact ref={0};strcpy(ref.sha256,mt_text(v,"sha256"));
        if(!mt_number(yyjson_obj_get(v,"byte_length"),&ref.byte_length))status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_OBJECT_MANIFEST");
        if(status==BC_OK)status=mt_copy_object(&package.root,&target,&ref,e);}
    if(status==BC_OK)status=mt_replay(connection,&target,cfg,&out->replayed_snapshots,e);
    if(status==BC_OK)status=command(connection,"COMMIT",e);
    if(status==BC_OK){int marker=-1;status=mt_new_file(target.fd,"RESTORE_COMPLETE",&marker,e);
        if(status==BC_OK)status=mt_write(marker,out->manifest_sha256,64,e);
        if(status==BC_OK)status=mt_write(marker,"\n",1,e);
        if(status==BC_OK&&(fchmod(marker,0400)||fsync(marker)||fsync(target.fd)))status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SYNC_FAILED");
        if(marker>=0)close(marker);}
    if(dump>=0)close(dump);
    PQfinish(connection);bc_json_free(&references);mt_package_close(&package);mt_root_close(&target);return status;
}
