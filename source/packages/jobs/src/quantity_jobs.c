#define _POSIX_C_SOURCE 200809L
#include "quantity_internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static BcRecordRef ref(const char *ns,const char *kind,yyjson_val *v,const char *member) {
    return (BcRecordRef){ns,kind,jobs_text(v,"id"),jobs_text(v,member),!strcmp(ns,"quantity")?member:"record"};
}
static BcStatus editor(BcStore *s,BcError *e) {
    return s && s->in_transaction && s->authorized && s->role==BC_ROLE_EDITOR?BC_OK:jobs_error(e,BC_INVALID_INPUT,"DB_EDITOR_REQUIRED");
}
BcStatus jobs_claim_begin(BcStore *s,const BcClaimedJob *job,BcError *e) {
    BcActorScope actor={job->workspace,job->issuer,job->subject};
    return bc_store_begin(s,&actor,BC_ROLE_EDITOR,e);
}
BcStatus jobs_json_artifact(BcAllocator *a,BcArtifactStore *store,const BcArtifact *artifact,BcJson *out,BcError *e) {
    *out=(BcJson){0};BcString bytes={0};BcStatus status=bc_artifact_read(store,artifact,JOB_BUNDLE_MAX,&bytes,e);
    BcJsonLimits limits=bc_json_limits();limits.max_bytes=JOB_BUNDLE_MAX;limits.max_nodes=4000000;limits.max_string_bytes=10u*1024u*1024u;
    if(status==BC_OK)status=bc_json_parse(a,bytes.data,bytes.len,&limits,out,e);
    bc_string_free(&bytes);return status;
}
BcStatus jobs_artifact_ref_put(BcStore *s,const char *project,const char *job,const char *role,const BcArtifact *artifact,BcError *e) {
    char length[32];(void)snprintf(length,sizeof(length),"%" PRIu64,artifact->byte_length);
    const char *p[]={s->workspace,project,job,role,artifact->sha256,length};PGresult *r=NULL;
    BcStatus status=jobs_sql(s,"INSERT INTO carbon.job_artifacts(workspace_id,project_id,job_id,role,sha256,byte_length) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5,$6::bigint) ON CONFLICT DO NOTHING RETURNING sha256",6,p,NULL,NULL,&r,e);
    bool inserted=status==BC_OK && PQntuples(r)==1;PQclear(r);r=NULL;
    if(status==BC_OK && !inserted) {
        status=jobs_sql(s,"SELECT 1 FROM carbon.job_artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
            "AND job_id=$3::uuid AND role=$4 AND sha256=$5 AND byte_length=$6::bigint",6,p,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_CONFLICT,"JOB_ARTIFACT_CONFLICT");
        PQclear(r);
    }
    return status;
}
static BcStatus existing_pin(BcStore *s,const char *project,const char *ns,const char *kind,yyjson_val *v,BcError *e) {
    if(!jobs_id(jobs_text(v,"id")) || !jobs_hash(jobs_text(v,"content_hash")))return jobs_error(e,BC_INVALID_INPUT,"JOB_REFERENCE_INVALID");
    const char *p[]={s->workspace,project,ns,kind,jobs_text(v,"id"),jobs_text(v,"content_hash")};PGresult *r=NULL;
    BcStatus status=jobs_sql(s,"SELECT 1 FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 UNION ALL "
        "SELECT 1 FROM carbon.library_records WHERE workspace_id=$1::uuid AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 LIMIT 1",6,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"JOB_REFERENCE_NOT_AUTHORIZED");
    PQclear(r);return status;
}
BcStatus jobs_source_permissions(BcStore *s,const char *project,yyjson_val *artifacts,BcError *e) {
    if(!yyjson_is_arr(artifacts) || yyjson_arr_size(artifacts)>10000)return jobs_error(e,BC_RESOURCE_LIMIT,"SOURCE_ARTIFACT_LIMIT");
    yyjson_arr_iter it=yyjson_arr_iter_with(artifacts);yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it))) {
        const char *id=jobs_text(v,"artifact_id"),*hash=jobs_text(v,"content_hash");
        if(!*id)id=jobs_text(v,"id");
        if(!jobs_id(id) || !jobs_hash(hash))return jobs_error(e,BC_INVALID_INPUT,"SOURCE_ARTIFACT_REFERENCE");
        const char *p[]={s->workspace,project,id,hash,s->issuer,s->subject};PGresult *r=NULL;
        BcStatus status=jobs_sql(s,"SELECT visibility FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
            "AND id=$3::uuid AND sha256=$4",4,p,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"ARTIFACT_ACCESS_DENIED");
        bool restricted=status==BC_OK && strcmp(PQgetvalue(r,0,0),"workspace_members");PQclear(r);r=NULL;
        if(status==BC_OK && restricted) {
            const char *grant[]={s->workspace,project,id,s->issuer,s->subject};
            status=jobs_sql(s,"SELECT 1 FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                "AND artifact_id=$3::uuid AND actor_iss=$4 AND actor_sub=$5 AND active FOR SHARE",5,grant,NULL,NULL,&r,e);
            if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"ARTIFACT_ACCESS_DENIED");
            PQclear(r);
        }
        if(status!=BC_OK)return status;
    }
    return BC_OK;
}
BcStatus jobs_previous_acl(BcStore *s,const char *project,yyjson_val *options,BcError *e) {
    yyjson_val *pin=get(options,"previous_dataset_revision_ref");if(yyjson_is_null(pin))return BC_OK;
    BcRecordRef manifest=ref("base","DatasetManifest",pin,"content_hash");BcString bytes={0};BcJson json={0};
    BcStatus status=bc_store_record_get(s,project,&manifest,&bytes,e);
    if(status==BC_OK)status=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,&json,e);
    if(status==BC_OK)status=jobs_source_permissions(s,project,get(yyjson_doc_get_root(json.doc),"artifacts"),e);
    bc_json_free(&json);bc_string_free(&bytes);return status;
}
BcStatus jobs_bundle_acl(BcStore *s,const char *project,yyjson_val *bundle,BcError *e) {
    BcStatus status=jobs_previous_acl(s,project,get(bundle,"options"),e);
    if(status!=BC_OK)return status;
    yyjson_mut_doc *d=jobs_document(s->allocator);yyjson_mut_val *array=d?yyjson_mut_arr(d):NULL,*v=d?yyjson_mut_obj(d):NULL;BcJson list={0};
    bool ok=array && v && jobs_string(d,v,"id",jobs_text(get(bundle,"metadata"),"source_artifact_id")) && jobs_string(d,v,"content_hash",jobs_text(get(bundle,"source"),"sha256")) && yyjson_mut_arr_append(array,v);
    status=ok?jobs_freeze(s->allocator,d,array,65536,&list,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=jobs_source_permissions(s,project,yyjson_doc_get_root(list.doc),e);
    bc_json_free(&list);yyjson_mut_doc_free(d);return status;
}
static BcStatus source_upload_register(BcStore *s,const char *project,yyjson_val *bundle,const BcArtifact *source,BcError *e) {
    yyjson_val *metadata=get(bundle,"metadata");char length[32];(void)snprintf(length,sizeof(length),"%" PRIu64,source->byte_length);
    const char *p[]={s->workspace,project,jobs_text(metadata,"source_artifact_id"),source->sha256,length,jobs_text(get(bundle,"support_context"),"id"),jobs_text(metadata,"source_redistribution")};PGresult *r=NULL;
    BcStatus status=jobs_sql(s,"INSERT INTO carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,visibility,redistribution,parent_namespace,parent_kind,parent_id) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,'text/csv','restricted',$7,'quantity','SupportContext',$6::uuid) ON CONFLICT DO NOTHING RETURNING id",7,p,NULL,NULL,&r,e);
    bool inserted=status==BC_OK && PQntuples(r)==1;PQclear(r);r=NULL;
    if(status==BC_OK && !inserted) {
        status=jobs_sql(s,"SELECT 1 FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4 AND byte_length=$5::bigint "
            "AND parent_namespace='quantity' AND parent_kind='SupportContext' AND parent_id=$6::uuid AND redistribution=$7",7,p,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_CONFLICT,"SOURCE_ARTIFACT_CONFLICT");
        PQclear(r);r=NULL;
    }
    if(status==BC_OK) {
        const char *grant[]={s->workspace,project,p[2],s->issuer,s->subject};
        status=jobs_sql(s,"INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) ON CONFLICT DO NOTHING",5,grant,NULL,NULL,&r,e);PQclear(r);
    }
    if(status==BC_OK)status=jobs_bundle_acl(s,project,bundle,e);
    return status;
}
BcStatus jobs_bundle_validate(BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *bundle,bool current,BcError *e) {
    BcStatus status=editor(s,e);if(status!=BC_OK)return status;
    const char *keys[]={"bundle_version","source","options","inventory_slot","support_context","previous_inventory","previous_publication","dependency_diagnostics","metadata"};
    if(!yyjson_is_obj(bundle) || yyjson_obj_size(bundle)!=sizeof(keys)/sizeof(keys[0]) || strcmp(jobs_text(bundle,"bundle_version"),"quantity-prepare-job-v1"))return jobs_error(e,BC_INVALID_INPUT,"JOB_BUNDLE_VERSION");
    for(size_t i=0;i<sizeof(keys)/sizeof(keys[0]);++i)if(!get(bundle,keys[i]))return jobs_error(e,BC_INVALID_INPUT,"JOB_BUNDLE_MEMBER");
    yyjson_val *options=get(bundle,"options"),*slot=get(bundle,"inventory_slot"),*support=get(bundle,"support_context"),*metadata=get(bundle,"metadata");
    BcArtifact source={0};status=jobs_artifact_descriptor(get(bundle,"source"),&source,e);
    if(status==BC_OK && source.byte_length>10u*1024u*1024u)status=jobs_error(e,BC_RESOURCE_LIMIT,"CSV_SOURCE_LIMIT");
    if(status==BC_OK)status=bc_schema_validate(schemas,"quantity","PrepareOptions",options,e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"quantity","InventorySlot",slot,e);
    if(status==BC_OK)status=bc_quantity_support_validate(s->allocator,schemas,support,e);
    if(status!=BC_OK)return status;
    if(strcmp(jobs_text(support,"workspace_id"),s->workspace) || strcmp(jobs_text(support,"project_id"),project) ||
       strcmp(jobs_text(slot,"workspace_id"),s->workspace) || strcmp(jobs_text(slot,"project_id"),project) ||
       strcmp(source.sha256,jobs_text(options,"source_hash")) || !jobs_pin(get(options,"support_context_ref"),support) ||
       !jobs_pin(get(options,"expected_project_revision_ref"),get(support,"project_revision")) ||
       !jobs_same(options,slot,"source_inventory_id") || strcmp(jobs_text(options,"expected_inventory_slot_etag"),jobs_text(slot,"slot_etag")))return jobs_error(e,BC_INVALID_INPUT,"JOB_BUNDLE_SCOPE");
    char hash[65];status=bc_quantity_hash(s->allocator,slot,"slot_etag",hash,e);
    if(status==BC_OK && strcmp(hash,jobs_text(slot,"slot_etag")))status=jobs_error(e,BC_INVALID_INPUT,"INVENTORY_SLOT_HASH");
    const char *ids[]={"import_id","job_id","inventory_revision_id","dataset_revision_id","source_artifact_id"};
    for(size_t i=0;i<sizeof(ids)/sizeof(ids[0]);++i)if(!jobs_id(jobs_text(metadata,ids[i])))return jobs_error(e,BC_INVALID_INPUT,"JOB_METADATA_ID");
    if(!yyjson_is_obj(metadata) || yyjson_obj_size(metadata)!=11 || strcmp(jobs_text(metadata,"created_by"),s->subject) ||
        !*jobs_text(metadata,"supported_claim") || strlen(jobs_text(metadata,"supported_claim"))>2000)return jobs_error(e,BC_INVALID_INPUT,"JOB_METADATA_INVALID");
    const char *role=jobs_text(metadata,"source_role"),*redistribution=jobs_text(metadata,"source_redistribution");
    if((strcmp(role,"real_product") && strcmp(role,"project_assumption") && strcmp(role,"synthetic_numeric")) ||
       (strcmp(redistribution,"allowed") && strcmp(redistribution,"reference_only") && strcmp(redistribution,"unknown")))return jobs_error(e,BC_INVALID_INPUT,"JOB_METADATA_POLICY");
    if(status==BC_OK)status=bc_schema_validate(schemas,"base","UtcTimestamp",get(metadata,"created_at"),e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"base","UtcTimestamp",get(metadata,"expires_at"),e);
    if(status==BC_OK)status=existing_pin(s,project,"base","Project",get(support,"project_revision"),e);
    if(status==BC_OK)status=existing_pin(s,project,"base","MethodologyProfileRevision",get(support,"methodology_profile"),e);
    if(status==BC_OK)status=existing_pin(s,project,"base","ModuleRegistryRevision",get(support,"unit_registry"),e);
    if(status==BC_OK)status=existing_pin(s,project,"base","RevisionedResource",get(support,"application_requirements_resource"),e);
    if(status==BC_OK)status=jobs_previous_acl(s,project,options,e);
    if(status==BC_OK && !yyjson_is_null(get(bundle,"previous_inventory"))) {
        status=existing_pin(s,project,"quantity","InventoryRevision",get(bundle,"previous_inventory"),e);
        if(status==BC_OK && !jobs_pin(get(options,"previous_inventory_revision_ref"),get(bundle,"previous_inventory")))status=jobs_error(e,BC_CONFLICT,"PREVIOUS_INVENTORY_PIN");
        BcArtifact previous={0};if(status==BC_OK)status=jobs_artifact_descriptor(get(bundle,"previous_publication"),&previous,e);
        if(status==BC_OK) {
            const char *p[]={s->workspace,project,jobs_text(get(bundle,"previous_inventory"),"id"),jobs_text(get(bundle,"previous_inventory"),"content_hash"),previous.sha256};PGresult *r=NULL;
            status=jobs_sql(s,"SELECT 1 FROM carbon.quantity_prepares q JOIN carbon.quantity_commit_receipts c USING(workspace_id,project_id,import_id) "
                "WHERE q.workspace_id=$1::uuid AND q.project_id=$2::uuid AND q.inventory_id=$3::uuid AND q.inventory_hash=$4 AND q.artifact_sha256=$5",5,p,NULL,NULL,&r,e);
            if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_PUBLICATION_NOT_COMMITTED");
            PQclear(r);
        }
    } else if(!yyjson_is_null(get(bundle,"previous_publication")))status=jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_PUBLICATION_PAIR");
    if(status==BC_OK && !yyjson_is_arr(get(bundle,"dependency_diagnostics")))status=jobs_error(e,BC_INVALID_INPUT,"DEPENDENCY_DIAGNOSTICS_REQUIRED");
    if(status==BC_OK && current) {
        BcJson actual_slot={0};status=bc_jobs_inventory_slot(s,schemas,project,jobs_text(slot,"source_inventory_id"),&actual_slot,e);
        if(status==BC_OK && !bc_json_equal(slot,yyjson_doc_get_root(actual_slot.doc)))status=jobs_error(e,BC_CONFLICT,"STALE_INVENTORY_SLOT");
        bc_json_free(&actual_slot);
        const char *p[]={s->workspace,project,jobs_text(get(options,"expected_project_revision_ref"),"id"),jobs_text(get(options,"expected_project_revision_ref"),"content_hash"),
            jobs_text(slot,"source_inventory_id"),jobs_text(get(slot,"current_inventory_revision_ref"),"id"),jobs_text(get(slot,"current_inventory_revision_ref"),"content_hash")};PGresult *r=NULL;
        if(status==BC_OK)status=jobs_sql(s,"SELECT 1 FROM carbon.heads h JOIN carbon.projects p ON(p.workspace_id,p.id)=(h.workspace_id,h.project_id) "
            "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='project' AND h.slot_id=$2::uuid "
            "AND h.record_id=$3::uuid AND h.content_hash=$4 AND NOT p.archived",4,p,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_CONFLICT,"STALE_PROJECT");
        PQclear(r);r=NULL;
        const char *inventory_params[]={s->workspace,project,p[4]};
        if(status==BC_OK)status=jobs_sql(s,"SELECT record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
            "AND namespace='quantity' AND slot_kind='inventory' AND slot_id=$3::uuid",3,inventory_params,NULL,NULL,&r,e);
        if(status==BC_OK && (yyjson_is_null(get(slot,"current_inventory_revision_ref"))?PQntuples(r)!=0:
            PQntuples(r)!=1 || strcmp(PQgetvalue(r,0,0),p[5]) || strcmp(PQgetvalue(r,0,1),p[6])))status=jobs_error(e,BC_CONFLICT,"STALE_INVENTORY");
        PQclear(r);
    }
    return status;
}

static BcStatus replay_async(BcStore *s,BcString *saved,BcJson *out,BcError *e) {
    BcJson old={0};BcStatus status=bc_json_parse(s->allocator,saved->data,saved->len,NULL,&old,e);
    yyjson_mut_doc *d=status==BC_OK?jobs_document(s->allocator):NULL;
    if(status==BC_OK && !d)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK){yyjson_mut_val *root=yyjson_val_mut_copy(d,yyjson_doc_get_root(old.doc));
        if(!root || !yyjson_mut_obj_put(root,yyjson_mut_str(d,"replayed"),yyjson_mut_bool(d,true)))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        else status=jobs_freeze(s->allocator,d,root,65536,out,e);}
    yyjson_mut_doc_free(d);bc_json_free(&old);return status;
}
BcStatus bc_jobs_quantity_enqueue(BcStore *s,const BcJobsConfig *config,const char *project,const char *key,yyjson_val *bundle,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    BcStatus status=editor(s,e);
    if(status!=BC_OK)return status;
    if(!out || !config || !config->artifacts || !jobs_id(project) || !key || !*key || strlen(key)>200 || config->max_attempts<1 || config->max_attempts>20)return jobs_error(e,BC_INVALID_INPUT,"JOB_ENQUEUE_ARGUMENT");
    BcSchemaRegistry *schemas=NULL;status=bc_schema_registry_create(s->allocator,&schemas,e);
    yyjson_val *metadata=get(bundle,"metadata");yyjson_mut_doc *d=jobs_document(s->allocator);BcJson causal={0};BcString bytes={0},saved={0};char hash[65];
    if(!d)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL;
    bool ok=root && jobs_copy(d,root,"options",get(bundle,"options")) && jobs_copy(d,root,"source",get(bundle,"source")) &&
        jobs_copy(d,root,"source_role",get(metadata,"source_role")) && jobs_copy(d,root,"source_redistribution",get(metadata,"source_redistribution")) && jobs_copy(d,root,"supported_claim",get(metadata,"supported_claim"));
    if(status==BC_OK)status=ok?jobs_freeze(s->allocator,d,root,16u*1024u*1024u,&causal,e):jobs_error(e,BC_INVALID_INPUT,"JOB_BUNDLE_MEMBER");
    if(status==BC_OK)status=bc_quantity_hash(s->allocator,yyjson_doc_get_root(causal.doc),NULL,hash,e);
    bool replayed=false;int code=0;
    if(status==BC_OK)status=bc_store_idempotency(s,"quantityPrepare",project,key,hash,&replayed,&code,&saved,e);
    if(status==BC_OK && replayed){status=replay_async(s,&saved,out,e);goto done;}
    if(status==BC_OK)status=jobs_lock_project(s,project,e);
    if(status==BC_OK)status=jobs_bundle_validate(s,schemas,project,bundle,true,e);
    BcArtifact source={0},input={0};int fd=-1;
    if(status==BC_OK)status=jobs_artifact_descriptor(get(bundle,"source"),&source,e);
    if(status==BC_OK)status=bc_artifact_open_verified(config->artifacts,&source,&fd,e);
    if(fd>=0)close(fd);
    if(status==BC_OK)status=jobs_bytes(s->allocator,bundle,&bytes,e);
    if(status==BC_OK && bytes.len>16u*1024u*1024u)status=jobs_error(e,BC_RESOURCE_LIMIT,"JOB_INPUT_LIMIT");
    if(status==BC_OK)status=bc_artifact_put(config->artifacts,bytes.data,bytes.len,&input,e);
    bc_string_free(&bytes);
    if(status==BC_OK) {
        root=yyjson_mut_obj(d);ok=root && jobs_string(d,root,"bundle_version","quantity-prepare-ref-v1") && jobs_string(d,root,"sha256",input.sha256) && yyjson_mut_obj_add_uint(d,root,"byte_length",input.byte_length);
        BcJson payload={0};status=ok?jobs_freeze(s->allocator,d,root,65536,&payload,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=jobs_bytes(s->allocator,yyjson_doc_get_root(payload.doc),&bytes,e);
        if(status==BC_OK)status=bc_store_enqueue(s,project,jobs_text(metadata,"job_id"),"quantity_prepare",(BcStringView){bytes.data,bytes.len},hash,(int)config->max_attempts,e);
        bc_json_free(&payload);bc_string_free(&bytes);
    }
    if(status==BC_OK) {
        const char *p[]={s->workspace,project,jobs_text(metadata,"job_id"),key};PGresult *r=NULL;
        status=jobs_sql(s,"UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid",4,p,NULL,NULL,&r,e);PQclear(r);
    }
    if(status==BC_OK)status=jobs_artifact_ref_put(s,project,jobs_text(metadata,"job_id"),"source",&source,e);
    if(status==BC_OK)status=jobs_artifact_ref_put(s,project,jobs_text(metadata,"job_id"),"input",&input,e);
    if(status==BC_OK)status=jobs_record(s,project,"quantity","SupportContext",get(bundle,"support_context"),"content_hash",e);
    if(status==BC_OK)status=source_upload_register(s,project,bundle,&source,e);
    if(status==BC_OK) {
        char url[128],events[128];(void)snprintf(url,sizeof(url),"/api/v1/jobs/%s",jobs_text(metadata,"job_id"));(void)snprintf(events,sizeof(events),"/api/v1/jobs/%s/events",jobs_text(metadata,"job_id"));
        root=yyjson_mut_obj(d);ok=root && jobs_string(d,root,"job_id",jobs_text(metadata,"job_id")) && jobs_string(d,root,"operation","import_prepare") && jobs_string(d,root,"state","queued") &&
            jobs_string(d,root,"job_url",url) && jobs_string(d,root,"events_url",events) && yyjson_mut_obj_add_bool(d,root,"replayed",false);
        status=ok?jobs_freeze(s->allocator,d,root,65536,out,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=bc_schema_validate(schemas,"base","AsyncOperation",yyjson_doc_get_root(out->doc),e);
        if(status==BC_OK)status=jobs_bytes(s->allocator,yyjson_doc_get_root(out->doc),&bytes,e);
        if(status==BC_OK)status=bc_store_idempotency_finish(s,"quantityPrepare",project,key,hash,202,(BcStringView){bytes.data,bytes.len},e);
    }
done:
    if(status!=BC_OK)bc_json_free(out);
    bc_string_free(&bytes);bc_string_free(&saved);bc_json_free(&causal);yyjson_mut_doc_free(d);bc_schema_registry_free(schemas);return status;
}
