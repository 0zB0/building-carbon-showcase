#define _POSIX_C_SOURCE 200809L
#include "quantity_internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static BcRecordRef reference(const char *ns,const char *kind,yyjson_val *v) {
    return (BcRecordRef){ns,kind,jobs_text(v,"id"),jobs_text(v,"content_hash"),"record"};
}
static BcStatus stopped(atomic_bool *stop,BcError *e) {
    return stop && atomic_load(stop)?jobs_error(e,BC_CANCELLED,"WORKER_STOPPED"):BC_OK;
}
static BcStatus batch_begin(BcStore *s,const BcClaimedJob *job,atomic_bool *stop,BcError *e) {
    BcStatus status=stopped(stop,e);if(status==BC_OK)status=jobs_claim_begin(s,job,e);
    if(status==BC_OK)status=bc_store_job_fence(s,job,e);
    if(status!=BC_OK)bc_store_rollback(s);
    return status;
}
static BcStatus target(BcStore *s,const char *project,const char *kind,const char *id,BcRecordRef *out,char hash[65],BcError *e) {
    const char *p[]={s->workspace,project,kind,id};PGresult *r=NULL;
    if(!jobs_id(id))return jobs_error(e,BC_INVALID_INPUT,"PUBLICATION_DEPENDENCY_ID");
    BcStatus status=jobs_sql(s,"SELECT content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='base' AND kind=$3 AND id=$4::uuid",4,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"PUBLICATION_DEPENDENCY_UNRESOLVED");
    if(status==BC_OK){memcpy(hash,PQgetvalue(r,0,0),65);*out=(BcRecordRef){"base",kind,id,hash,"record"};}
    PQclear(r);return status;
}
static BcStatus link_id(BcStore *s,const char *project,const BcRecordRef *source,const char *relation,const char *kind,const char *id,BcError *e) {
    BcRecordRef next={0};char hash[65];BcStatus status=target(s,project,kind,id,&next,hash,e);
    if(status==BC_OK)status=bc_store_link(s,project,source,relation,&next,e);
    return status;
}
static BcStatus base_rows(BcStore *s,const BcClaimedJob *job,yyjson_val *rows,const char *kind,atomic_bool *stop,BcError *e) {
    yyjson_arr_iter it=yyjson_arr_iter_with(rows);yyjson_val *row;size_t count=0;
    BcStatus status=BC_OK;
    while((row=yyjson_arr_iter_next(&it)) && status==BC_OK) {
        if(count%64==0)status=batch_begin(s,job,stop,e);
        if(status==BC_OK)status=jobs_record(s,job->project,"base",kind,row,"content_hash",e);
        ++count;
        if(status==BC_OK && (count%64==0 || count==yyjson_arr_size(rows)))status=bc_store_commit(s,e);
    }
    if(status!=BC_OK)bc_store_rollback(s);
    return status;
}
static BcStatus dependency_rows(BcStore *s,const BcClaimedJob *job,yyjson_val *rows,const char *kind,
    const BcRecordRef *dataset,atomic_bool *stop,BcError *e) {
    yyjson_arr_iter it=yyjson_arr_iter_with(rows);yyjson_val *row;size_t count=0;BcStatus status=BC_OK;
    while((row=yyjson_arr_iter_next(&it)) && status==BC_OK) {
        if(count%64==0)status=batch_begin(s,job,stop,e);
        BcRecordRef source=reference("base",kind,row);
        if(status==BC_OK)status=bc_store_link(s,job->project,dataset,kind,&source,e);
        if(status==BC_OK && !strcmp(kind,"MaterialUseRevision"))status=link_id(s,job->project,&source,"quantity_observation_id","QuantityObservation",jobs_text(row,"quantity_observation_id"),e);
        if(status==BC_OK && !strcmp(kind,"MaterialUseRevision"))status=link_id(s,job->project,&source,"application_requirements_revision_id","ApplicationRequirementSet",jobs_text(row,"application_requirements_revision_id"),e);
        if(status==BC_OK && !strcmp(kind,"QuantityObservation")) {
            yyjson_arr_iter ei=yyjson_arr_iter_with(get(row,"evidence_ids"));yyjson_val *id;
            while(status==BC_OK && (id=yyjson_arr_iter_next(&ei)))status=link_id(s,job->project,&source,"evidence_ids","Evidence",yyjson_get_str(id),e);
            yyjson_val *unit=get(row,"unit");
            if(status==BC_OK && unit)status=link_id(s,job->project,&source,"registry_revision_id","ModuleRegistryRevision",jobs_text(unit,"registry_revision_id"),e);
        }
        ++count;
        if(status==BC_OK && (count%64==0 || count==yyjson_arr_size(rows)))status=bc_store_commit(s,e);
    }
    if(status!=BC_OK)bc_store_rollback(s);
    return status;
}
BcStatus jobs_quantity_publish(BcStore *s,const BcWorkerConfig *config,const BcClaimedJob *job,BcSchemaRegistry *schemas,
    yyjson_val *bundle,yyjson_val *output,const BcArtifact *artifact,atomic_bool *stop,BcError *e) {
    (void)schemas;
    yyjson_val *publication=get(output,"publication"),*preview=get(output,"preview"),*inventory=get(preview,"candidate_inventory"),*manifest=get(publication,"dataset_manifest"),*support=get(bundle,"support_context"),*options=get(preview,"options");
    BcStatus status=batch_begin(s,job,stop,e);
    if(status==BC_OK)status=jobs_bundle_validate(s,schemas,job->project,bundle,false,e);
    if(status==BC_OK)status=jobs_bundle_acl(s,job->project,bundle,e);
    if(status==BC_OK)status=jobs_record(s,job->project,"base","MethodologyProfileRevision",get(support,"methodology_profile"),"content_hash",e);
    if(status==BC_OK)status=jobs_record(s,job->project,"base","ModuleRegistryRevision",get(support,"unit_registry"),"content_hash",e);
    if(status==BC_OK)status=bc_store_commit(s,e);else bc_store_rollback(s);
    if(status==BC_OK)status=base_rows(s,job,get(get(support,"application_requirements_resource"),"payload"),"ApplicationRequirementSet",stop,e);
    const char *arrays[]={"material_uses","quantities","evidence"},*kinds[]={"MaterialUseRevision","QuantityObservation","Evidence"};
    for(size_t i=0;i<3 && status==BC_OK;++i)status=base_rows(s,job,get(publication,arrays[i]),kinds[i],stop,e);
    if(status==BC_OK)status=batch_begin(s,job,stop,e);
    if(status==BC_OK)status=jobs_record(s,job->project,"base","DatasetManifest",manifest,"content_hash",e);
    if(status==BC_OK)status=bc_store_commit(s,e);else bc_store_rollback(s);
    BcRecordRef dataset=reference("base","DatasetManifest",manifest);
    for(size_t i=0;i<3 && status==BC_OK;++i)status=dependency_rows(s,job,get(publication,arrays[i]),kinds[i],&dataset,stop,e);
    BcJson removed_targets={0},current_dependencies={0};BcString removed_bytes={0};
    if(status==BC_OK)status=jobs_removed_targets(s->allocator,get(bundle,"previous_inventory"),get(preview,"removed_source_item_ids"),&removed_targets,e);
    if(status==BC_OK)status=jobs_bytes(s->allocator,yyjson_doc_get_root(removed_targets.doc),&removed_bytes,e);
    if(status==BC_OK)status=jobs_claim_begin(s,job,e);
    /* Project first, then job fence, identical to every API publication writer. */
    if(status==BC_OK)status=jobs_lock_project(s,job->project,e);
    if(status==BC_OK)status=bc_store_job_fence(s,job,e);
    if(status==BC_OK)status=stopped(stop,e);
    if(status==BC_OK)status=jobs_bundle_validate(s,schemas,job->project,bundle,false,e);
    if(status==BC_OK)status=jobs_bundle_acl(s,job->project,bundle,e);
    if(status==BC_OK)status=jobs_removed_dependencies(s,job->project,yyjson_doc_get_root(removed_targets.doc),&current_dependencies,e);
    if(status==BC_OK && !bc_json_equal(yyjson_doc_get_root(current_dependencies.doc),get(preview,"dependency_diagnostics")))status=jobs_error(e,BC_CONFLICT,"DEPENDENCY_STATE_CHANGED");
    if(status==BC_OK)status=jobs_record(s,job->project,"quantity","InventoryRevision",inventory,"content_hash",e);
    if(status==BC_OK)status=jobs_record(s,job->project,"quantity","ImportPreview",preview,"preview_hash",e);
    BcRecordRef inventory_ref=reference("quantity","InventoryRevision",inventory);
    if(status==BC_OK)status=bc_store_link(s,job->project,&inventory_ref,"dataset",&dataset,e);
    BcArtifact source={0};if(status==BC_OK)status=jobs_artifact_descriptor(get(bundle,"source"),&source,e);
    if(status==BC_OK)status=jobs_artifact_ref_put(s,job->project,job->id,"prepared",artifact,e);
    if(status==BC_OK) {
        char length[32],source_length[32];(void)snprintf(length,sizeof(length),"%" PRIu64,artifact->byte_length);(void)snprintf(source_length,sizeof(source_length),"%" PRIu64,source.byte_length);
        const char *p[]={s->workspace,job->project,jobs_text(preview,"id"),job->id,jobs_text(inventory,"source_inventory_id"),jobs_text(inventory,"dataset_id"),jobs_text(preview,"preview_hash"),
            jobs_text(inventory,"id"),jobs_text(inventory,"content_hash"),jobs_text(manifest,"id"),jobs_text(manifest,"content_hash"),jobs_text(preview,"candidate_publication_hash"),artifact->sha256,length,
            jobs_text(get(bundle,"metadata"),"source_artifact_id"),source.sha256,source_length,jobs_text(options,"expected_inventory_slot_etag"),jobs_text(get(options,"expected_project_revision_ref"),"id"),
            jobs_text(get(options,"expected_project_revision_ref"),"content_hash"),jobs_text(preview,"options_hash"),jobs_text(preview,"expires_at"),yyjson_is_true(get(preview,"committable"))?"true":"false",removed_bytes.data};
        int lengths[24]={0},formats[24]={0};lengths[23]=(int)removed_bytes.len;formats[23]=1;
        PGresult *r=NULL;status=jobs_sql(s,"INSERT INTO carbon.quantity_prepares(workspace_id,project_id,import_id,job_id,source_inventory_id,dataset_id,preview_hash,inventory_id,inventory_hash,"
            "dataset_revision_id,dataset_hash,publication_hash,artifact_sha256,artifact_length,source_artifact_id,source_hash,source_length,expected_slot_etag,expected_project_id,expected_project_hash,options_hash,expires_at,committable,removed_targets) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6::uuid,$7,$8::uuid,$9,$10::uuid,$11,$12,$13,$14::bigint,$15::uuid,$16,$17::bigint,$18,$19::uuid,$20,$21,$22::timestamptz,$23::boolean,$24::bytea)",24,p,lengths,formats,&r,e);PQclear(r);
    }
    if(status==BC_OK) {
        status=bc_store_job_progress(s,job,"prepared",(int64_t)yyjson_arr_size(get(inventory,"entries")),(int64_t)yyjson_arr_size(get(inventory,"entries")),e);
    }
    if(status==BC_OK) {
        char result[256];int n=snprintf(result,sizeof(result),"{\"resource_type\":\"quantity_import_preview\",\"resource_id\":\"%s\",\"content_hash\":\"%s\"}",jobs_text(preview,"id"),jobs_text(preview,"preview_hash"));
        if(n<0 || (size_t)n>=sizeof(result))status=jobs_error(e,BC_INTERNAL_ERROR,"JOB_RESULT_LIMIT");
        else status=bc_store_job_finish(s,job,(BcStringView){result,(size_t)n},e);
    }
    if(status==BC_OK && config->observe)config->observe(config->observe_context,BC_WORKER_BEFORE_COMMIT);
    if(status==BC_OK)status=bc_store_commit(s,e);else bc_store_rollback(s);
    if(status==BC_OK && config->observe)config->observe(config->observe_context,BC_WORKER_COMMITTED);
    bc_json_free(&removed_targets);bc_json_free(&current_dependencies);bc_string_free(&removed_bytes);
    return status;
}
