#define _POSIX_C_SOURCE 200809L
#include "quantity_internal.h"
#include "bc/support_context.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static yyjson_mut_val *pin(yyjson_mut_doc *d,yyjson_val *v) {
    yyjson_mut_val *out=yyjson_mut_obj(d);
    return out && jobs_string(d,out,"id",jobs_text(v,"id")) && jobs_string(d,out,"content_hash",jobs_text(v,"content_hash"))?out:NULL;
}
static BcStatus parse_record(BcStore *s,PGresult *r,int column,BcJson *out,BcError *e) {
    BcString bytes={0};BcStatus status=jobs_bytea(s->allocator,r,0,column,16u*1024u*1024u,&bytes,e);
    if(status==BC_OK)status=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,out,e);
    bc_string_free(&bytes);return status;
}
static BcStatus seal(BcStore *s,yyjson_mut_doc *d,yyjson_mut_val *v,bool quantity,BcJson *out,BcError *e) {
    BcJson unsealed={0};char hash[65];BcStatus status=jobs_freeze(s->allocator,d,v,16u*1024u*1024u,&unsealed,e);
    if(status==BC_OK)status=quantity?bc_quantity_hash(s->allocator,yyjson_doc_get_root(unsealed.doc),"content_hash",hash,e):
        bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(unsealed.doc),"record",hash,e);
    if(status==BC_OK && !yyjson_mut_obj_put(v,yyjson_mut_str(d,"content_hash"),yyjson_mut_strcpy(d,hash)))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=jobs_freeze(s->allocator,d,v,16u*1024u*1024u,out,e);
    bc_json_free(&unsealed);return status;
}
typedef struct {const char *id,*hash;} Pin;
static int compare_pin(const void *a,const void *b){return strcmp(((const Pin*)a)->id,((const Pin*)b)->id);}
static BcStatus new_project(BcStore *s,yyjson_val *previous,yyjson_val *options,yyjson_val *manifest,const char *now,BcJson *out,BcError *e) {
    yyjson_val *active=get(previous,"active_dataset_revision_refs"),*old=get(options,"previous_dataset_revision_ref");
    size_t count=yyjson_arr_size(active);if(!yyjson_is_arr(active) || count>10000)return jobs_error(e,BC_RESOURCE_LIMIT,"ACTIVE_DATASET_LIMIT");
    Pin *pins=bc_alloc(s->allocator,(count+1)*sizeof(*pins));if(!pins)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    size_t n=0,removed=0;yyjson_arr_iter it=yyjson_arr_iter_with(active);yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it))) {
        if(!yyjson_is_null(old) && bc_json_equal(v,old)){++removed;continue;}
        pins[n++]=(Pin){jobs_text(v,"id"),jobs_text(v,"content_hash")};
    }
    BcStatus status=removed==(yyjson_is_null(old)?0u:1u)?BC_OK:jobs_error(e,BC_CONFLICT,"PREVIOUS_DATASET_NOT_ACTIVE");
    pins[n++]=(Pin){jobs_text(manifest,"id"),jobs_text(manifest,"content_hash")};qsort(pins,n,sizeof(*pins),compare_pin);
    for(size_t i=1;i<n;++i)if(!strcmp(pins[i-1].id,pins[i].id))status=jobs_error(e,BC_CONFLICT,"ACTIVE_DATASET_DUPLICATE");
    BcStringView raw=bc_json_number(get(previous,"version"));uint64_t version=0;
    if(!raw.data || !raw.len || raw.len>16)status=jobs_error(e,BC_STORAGE_FAILURE,"PROJECT_VERSION_INVALID");
    for(size_t i=0;i<raw.len && status==BC_OK;++i){if(raw.data[i]<'0'||raw.data[i]>'9')status=jobs_error(e,BC_STORAGE_FAILURE,"PROJECT_VERSION_INVALID");else version=version*10+(uint64_t)(raw.data[i]-'0');}
    if(status==BC_OK && (!version || version>=9007199254740991ULL))status=jobs_error(e,BC_RESOURCE_LIMIT,"PROJECT_VERSION_LIMIT");
    char id[37];if(status==BC_OK)status=jobs_new_id(id,e);
    yyjson_mut_doc *d=status==BC_OK?jobs_document(s->allocator):NULL;yyjson_mut_val *root=d?yyjson_val_mut_copy(d,previous):NULL,*refs=d?yyjson_mut_arr(d):NULL;
    if(status==BC_OK && (!d || !root || !refs))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    for(size_t i=0;i<n && status==BC_OK;++i) {
        yyjson_mut_val *p=yyjson_mut_obj(d);
        if(!p || !jobs_string(d,p,"id",pins[i].id) || !jobs_string(d,p,"content_hash",pins[i].hash) || !yyjson_mut_arr_append(refs,p))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    }
    if(status==BC_OK && (!yyjson_mut_obj_put(root,yyjson_mut_str(d,"id"),yyjson_mut_strcpy(d,id)) ||
        !yyjson_mut_obj_put(root,yyjson_mut_str(d,"updated_at"),yyjson_mut_strcpy(d,now)) ||
        !yyjson_mut_obj_put(root,yyjson_mut_str(d,"version"),yyjson_mut_uint(d,version+1)) ||
        !yyjson_mut_obj_put(root,yyjson_mut_str(d,"active_dataset_revision_refs"),refs)))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=seal(s,d,root,false,out,e);
    yyjson_mut_doc_free(d);bc_free(s->allocator,pins);return status;
}
static BcStatus copy_project_edges(BcStore *s,const char *project,yyjson_val *old,yyjson_val *next,yyjson_val *old_dataset,BcError *e) {
    const char *p[]={s->workspace,project,jobs_text(old,"id"),jobs_text(old,"content_hash"),jobs_text(next,"id"),jobs_text(next,"content_hash"),
        yyjson_is_null(old_dataset)?NULL:jobs_text(old_dataset,"id"),yyjson_is_null(old_dataset)?NULL:jobs_text(old_dataset,"content_hash")};PGresult *r=NULL;
    BcStatus status=jobs_sql(s,"INSERT INTO carbon.record_edges(workspace_id,project_id,source_namespace,source_kind,source_id,source_hash,relation,target_namespace,target_kind,target_id,target_hash) "
        "SELECT workspace_id,project_id,'base','Project',$5::uuid,$6,relation,target_namespace,target_kind,target_id,target_hash FROM carbon.record_edges "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' AND source_kind='Project' AND source_id=$3::uuid AND source_hash=$4 "
        "AND NOT (target_namespace='base' AND target_kind='DatasetManifest' AND $7::uuid IS NOT NULL AND target_id=$7::uuid AND target_hash=$8)",8,p,NULL,NULL,&r,e);
    PQclear(r);return status;
}
static BcStatus closure_limit(BcStore *s,const char *project,BcError *e) {
    const char *cte="WITH RECURSIVE active(namespace,kind,id,content_hash) AS ("
        "SELECT namespace,record_kind,record_id,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "((namespace='base' AND(slot_kind='project' OR slot_kind LIKE 'resource.%')) OR(namespace='quantity' AND slot_kind='inventory')) UNION "
        "SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN active a ON "
        "(a.namespace,a.kind,a.id,a.content_hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid), "
        "selected AS (SELECT * FROM active UNION SELECT r.namespace,r.kind,r.id,r.content_hash FROM carbon.heads h JOIN carbon.records r ON "
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
        "JOIN carbon.record_edges e ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) JOIN active a ON "
        "(a.namespace,a.kind,a.id,a.content_hash)=(e.target_namespace,e.target_kind,e.target_id,e.target_hash) "
        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind LIKE 'review.%' AND e.relation='subject') ";
    char sql[4096];int n=snprintf(sql,sizeof(sql),"%s SELECT count(*),coalesce(sum(octet_length(r.raw_bytes)),0),"
        "(SELECT count(*) FROM carbon.record_edges e JOIN selected a ON(a.namespace,a.kind,a.id,a.content_hash)="
        "(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid) "
        "FROM selected a JOIN carbon.records r ON(r.namespace,r.kind,r.id,r.content_hash)=(a.namespace,a.kind,a.id,a.content_hash) "
        "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid",cte);
    if(n<0 || (size_t)n>=sizeof(sql))return jobs_error(e,BC_INTERNAL_ERROR,"CLOSURE_QUERY_LIMIT");
    const char *p[]={s->workspace,project};PGresult *r=NULL;BcStatus status=jobs_sql(s,sql,2,p,NULL,NULL,&r,e);
    if(status==BC_OK && (PQntuples(r)!=1 || strtoull(PQgetvalue(r,0,0),NULL,10)>65536 || strtoull(PQgetvalue(r,0,1),NULL,10)>64u*1024u*1024u ||
        strtoull(PQgetvalue(r,0,2),NULL,10)>400000))status=jobs_error(e,BC_RESOURCE_LIMIT,"DOMAIN_CLOSURE_LIMIT");
    PQclear(r);return status;
}
BcStatus bc_jobs_quantity_commit(BcStore *s,const BcJobsConfig *config,BcSchemaRegistry *schemas,const char *import,const char *key,yyjson_val *command,
    yyjson_val *current_project,yyjson_val *inventory_slot,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !s->authorized || s->role!=BC_ROLE_EDITOR || !config || !config->artifacts || !schemas || !out || !jobs_id(import) || !key || !*key || strlen(key)>200)return jobs_error(e,BC_INVALID_INPUT,"QUANTITY_COMMIT_ARGUMENT");
    BcStatus status=bc_schema_validate(schemas,"quantity","CommitCommand",command,e);
    BcJson preview={0},manifest={0},actual_project={0},actual_slot={0},published_project={0},removed_targets={0},current_dependencies={0};BcString saved={0},bytes={0};PGresult *r=NULL;
    const char *p[]={s->workspace,import};
    if(status==BC_OK)status=jobs_sql(s,"SELECT q.project_id::text,q.artifact_sha256,q.artifact_length::text,q.source_hash,q.source_length::text,q.source_artifact_id::text,"
        "q.expires_at>clock_timestamp(),q.committable,q.publication_hash,v.raw_bytes,d.raw_bytes,j.status,q.removed_targets "
        "FROM carbon.quantity_prepares q JOIN carbon.jobs j ON(j.workspace_id,j.project_id,j.id)=(q.workspace_id,q.project_id,q.job_id) "
        "JOIN carbon.records v ON(v.workspace_id,v.project_id,v.namespace,v.kind,v.id,v.content_hash)="
        "(q.workspace_id,q.project_id,'quantity','ImportPreview',q.import_id,q.preview_hash) JOIN carbon.records d ON "
        "(d.workspace_id,d.project_id,d.namespace,d.kind,d.id,d.content_hash)=(q.workspace_id,q.project_id,'base','DatasetManifest',q.dataset_revision_id,q.dataset_hash) "
        "WHERE q.workspace_id=$1::uuid AND q.import_id=$2::uuid ORDER BY q.project_id LIMIT 2",2,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"IMPORT_NOT_FOUND");
    char project[37]={0};BcArtifact prepared={0},source={0};bool unexpired=false,committable=false;
    if(status==BC_OK) {
        memcpy(project,PQgetvalue(r,0,0),37);memcpy(prepared.sha256,PQgetvalue(r,0,1),65);prepared.byte_length=strtoull(PQgetvalue(r,0,2),NULL,10);
        memcpy(source.sha256,PQgetvalue(r,0,3),65);source.byte_length=strtoull(PQgetvalue(r,0,4),NULL,10);unexpired=!strcmp(PQgetvalue(r,0,6),"t");committable=!strcmp(PQgetvalue(r,0,7),"t");
        status=parse_record(s,r,9,&preview,e);if(status==BC_OK)status=parse_record(s,r,10,&manifest,e);
        if(status==BC_OK)status=parse_record(s,r,12,&removed_targets,e);
        if(status==BC_OK && (strcmp(jobs_text(yyjson_doc_get_root(preview.doc),"candidate_publication_hash"),PQgetvalue(r,0,8)) || strcmp(PQgetvalue(r,0,11),"succeeded")))status=jobs_error(e,BC_STORAGE_FAILURE,"PREPARED_PROOF_INVALID");
    }
    PQclear(r);r=NULL;yyjson_val *v=yyjson_doc_get_root(preview.doc),*m=yyjson_doc_get_root(manifest.doc),*options=get(v,"options"),*inventory=get(v,"candidate_inventory");
    if(status==BC_OK)status=jobs_source_permissions(s,project,get(m,"artifacts"),e);
    char request_hash[65];if(status==BC_OK)status=bc_quantity_hash(s->allocator,command,NULL,request_hash,e);
    bool replayed=false;int code=0;
    if(status==BC_OK)status=bc_store_idempotency(s,"quantityCommit",import,key,request_hash,&replayed,&code,&saved,e);
    if(status==BC_OK && replayed){status=bc_json_parse(s->allocator,saved.data,saved.len,NULL,out,e);goto done;}
    if(status==BC_OK)status=jobs_lock_project(s,project,e);
    if(status==BC_OK) {
        const char *rp[]={s->workspace,project,import};status=jobs_sql(s,"SELECT 1 FROM carbon.quantity_commit_receipts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND import_id=$3::uuid",3,rp,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r))status=jobs_error(e,BC_CONFLICT,"IMPORT_ALREADY_COMMITTED");
        PQclear(r);r=NULL;
    }
    if(status==BC_OK && (!unexpired || !committable || !yyjson_is_true(get(v,"committable"))))status=jobs_error(e,BC_CONFLICT,!unexpired?"EXPIRED_PREVIEW":"BLOCKED_COMMIT");
    if(status==BC_OK && yyjson_arr_size(yyjson_doc_get_root(removed_targets.doc))!=yyjson_arr_size(get(v,"removed_source_item_ids")))status=jobs_error(e,BC_STORAGE_FAILURE,"REMOVAL_PROOF_INVALID");
    if(status==BC_OK)status=jobs_removed_dependencies(s,project,yyjson_doc_get_root(removed_targets.doc),&current_dependencies,e);
    if(status==BC_OK && !bc_json_equal(yyjson_doc_get_root(current_dependencies.doc),get(v,"dependency_diagnostics")))status=jobs_error(e,BC_CONFLICT,"DEPENDENCY_STATE_CHANGED");
    if(status==BC_OK && (strcmp(jobs_text(command,"expected_preview_hash"),jobs_text(v,"preview_hash")) || strcmp(jobs_text(command,"accepted_options_hash"),jobs_text(v,"options_hash")) ||
        strcmp(jobs_text(command,"accepted_source_hash"),jobs_text(options,"source_hash")) || !jobs_same(command,options,"expected_inventory_slot_etag") || !jobs_same(command,options,"expected_project_revision_ref") ||
        !bc_json_equal(get(command,"acknowledged_removed_source_item_ids"),get(v,"removed_source_item_ids"))))status=jobs_error(e,BC_CONFLICT,"COMMIT_BINDING_MISMATCH");
    BcSlot project_slot={"base","project",project};
    if(status==BC_OK)status=bc_store_head_get(s,project,&project_slot,&bytes,e);
    if(status==BC_OK)status=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,&actual_project,e);
    bc_string_free(&bytes);
    yyjson_val *old_project=yyjson_doc_get_root(actual_project.doc);
    if(status==BC_OK && (!jobs_pin(get(command,"expected_project_revision_ref"),old_project) || strcmp(jobs_text(old_project,"status"),"active") ||
        (current_project && !bc_json_equal(current_project,old_project))))status=jobs_error(e,BC_CONFLICT,"STALE_PROJECT");
    if(status==BC_OK)status=bc_jobs_inventory_slot(s,schemas,project,jobs_text(inventory,"source_inventory_id"),&actual_slot,e);
    yyjson_val *slot=yyjson_doc_get_root(actual_slot.doc);
    if(status==BC_OK && (strcmp(jobs_text(slot,"slot_etag"),jobs_text(command,"expected_inventory_slot_etag")) || (inventory_slot && !bc_json_equal(inventory_slot,slot)) ||
        !bc_json_equal(get(slot,"current_inventory_revision_ref"),get(options,"previous_inventory_revision_ref")) || !bc_json_equal(get(slot,"current_dataset_revision_ref"),get(options,"previous_dataset_revision_ref"))))status=jobs_error(e,BC_CONFLICT,"STALE_INVENTORY");
    /* The private proof was validated before its immutable DB descriptor was
     * published. Rehash actual stored bytes without materializing a large JSON. */
    int fd=-1;if(status==BC_OK)status=bc_artifact_open_verified(config->artifacts,&prepared,&fd,e);if(fd>=0){close(fd);fd=-1;}
    if(status==BC_OK)status=bc_artifact_open_verified(config->artifacts,&source,&fd,e);
    if(fd>=0)close(fd);
    char now[32];if(status==BC_OK)status=jobs_time(0,now,e);
    if(status==BC_OK)status=new_project(s,old_project,options,m,now,&published_project,e);
    yyjson_val *newp=yyjson_doc_get_root(published_project.doc);
    if(status==BC_OK)status=bc_schema_validate(schemas,"base","Project",newp,e);
    if(status==BC_OK)status=jobs_record(s,project,"base","Project",newp,"content_hash",e);
    if(status==BC_OK)status=copy_project_edges(s,project,old_project,newp,get(options,"previous_dataset_revision_ref"),e);
    BcRecordRef new_project_ref={"base","Project",jobs_text(newp,"id"),jobs_text(newp,"content_hash"),"record"},old_project_ref={"base","Project",jobs_text(old_project,"id"),jobs_text(old_project,"content_hash"),"record"};
    BcRecordRef next_dataset={"base","DatasetManifest",jobs_text(m,"id"),jobs_text(m,"content_hash"),"record"},next_inventory={"quantity","InventoryRevision",jobs_text(inventory,"id"),jobs_text(inventory,"content_hash"),"record"};
    yyjson_val *old_dataset=get(options,"previous_dataset_revision_ref"),*old_inventory=get(options,"previous_inventory_revision_ref");
    BcRecordRef previous_dataset={"base","DatasetManifest",jobs_text(old_dataset,"id"),jobs_text(old_dataset,"content_hash"),"record"},previous_inventory={"quantity","InventoryRevision",jobs_text(old_inventory,"id"),jobs_text(old_inventory,"content_hash"),"record"};
    BcSlot dataset_slot={"base","dataset",jobs_text(inventory,"dataset_id")},inventory_head={"quantity","inventory",jobs_text(inventory,"source_inventory_id")};
    if(status==BC_OK)status=bc_store_link(s,project,&new_project_ref,"dataset",&next_dataset,e);
    if(status==BC_OK) {
        const char *expiry[]={s->workspace,project,import};
        status=jobs_sql(s,"SELECT 1 FROM carbon.quantity_prepares WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND import_id=$3::uuid AND expires_at>clock_timestamp()",3,expiry,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_CONFLICT,"EXPIRED_PREVIEW");
        PQclear(r);r=NULL;
    }
    if(status==BC_OK)status=bc_store_head_cas(s,project,&inventory_head,yyjson_is_null(old_inventory)?NULL:&previous_inventory,&next_inventory,e);
    if(status==BC_OK)status=bc_store_head_cas(s,project,&dataset_slot,yyjson_is_null(old_dataset)?NULL:&previous_dataset,&next_dataset,e);
    if(status==BC_OK)status=bc_store_head_cas(s,project,&project_slot,&old_project_ref,&new_project_ref,e);
    if(status==BC_OK)status=bc_jobs_support_refresh(s,schemas,project,e);
    if(status==BC_OK)status=closure_limit(s,project,e);
    char receipt_id[37];if(status==BC_OK)status=jobs_record_id(s->allocator,import,"receipt","quantity-commit",receipt_id,e);
    yyjson_mut_doc *d=status==BC_OK?jobs_document(s->allocator):NULL;yyjson_mut_val *receipt=d?yyjson_mut_obj(d):NULL;
    if(status==BC_OK && (!receipt || !jobs_string(d,receipt,"id",receipt_id) || !jobs_string(d,receipt,"workspace_id",s->workspace) || !jobs_string(d,receipt,"project_id",project) ||
        !jobs_string(d,receipt,"import_id",import) || !jobs_string(d,receipt,"source_inventory_id",jobs_text(inventory,"source_inventory_id")) || !yyjson_mut_obj_add_bool(d,receipt,"immutable",true) ||
        !yyjson_mut_obj_add_val(d,receipt,"inventory_revision_ref",pin(d,inventory)) || !yyjson_mut_obj_add_val(d,receipt,"dataset_revision_ref",pin(d,m)) ||
        !yyjson_mut_obj_add_val(d,receipt,"project_revision_ref",pin(d,newp)) || !jobs_copy(d,receipt,"active_dataset_revision_refs",get(newp,"active_dataset_revision_refs")) ||
        !jobs_string(d,receipt,"accepted_preview_hash",jobs_text(v,"preview_hash")) || !jobs_string(d,receipt,"committed_at",now)))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=seal(s,d,receipt,true,out,e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"quantity","ImportReceipt",yyjson_doc_get_root(out->doc),e);
    if(status==BC_OK)status=jobs_record(s,project,"quantity","ImportReceipt",yyjson_doc_get_root(out->doc),"content_hash",e);
    if(status==BC_OK) {
        const char *rp[]={s->workspace,project,import,receipt_id,jobs_text(yyjson_doc_get_root(out->doc),"content_hash")};
        status=jobs_sql(s,"INSERT INTO carbon.quantity_commit_receipts(workspace_id,project_id,import_id,receipt_id,receipt_hash) VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5)",5,rp,NULL,NULL,&r,e);PQclear(r);r=NULL;
    }
    if(status==BC_OK)status=jobs_bytes(s->allocator,yyjson_doc_get_root(out->doc),&bytes,e);
    if(status==BC_OK)status=bc_store_idempotency_finish(s,"quantityCommit",import,key,request_hash,201,(BcStringView){bytes.data,bytes.len},e);
    yyjson_mut_doc_free(d);
done:
    PQclear(r);bc_string_free(&saved);bc_string_free(&bytes);bc_json_free(&preview);bc_json_free(&manifest);bc_json_free(&actual_project);bc_json_free(&actual_slot);bc_json_free(&published_project);bc_json_free(&removed_targets);bc_json_free(&current_dependencies);
    if(status!=BC_OK)bc_json_free(out);
    return status;
}
