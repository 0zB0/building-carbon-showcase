#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include "bc/declared_maintenance_sources.h"
#include "bc/average_replacement_sources.h"
#include "average_dispatch.h"
#include "average_v2_jobs_internal.h"
#include "water_dispatch.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
static yyjson_val *physical_base(yyjson_val *bundle){yyjson_val *base=yyjson_obj_get(bundle,"base_bundle");return base?base:bundle;}
static yyjson_val *physical_by_id(yyjson_val *rows,const char *id){for(size_t i=0;i<yyjson_arr_size(rows);i++){yyjson_val *v=yyjson_arr_get(rows,i);if(!strcmp(cj_text(v,"id"),id))return v;}return NULL;}
static bool physical_equal(yyjson_val *a,yyjson_val *b){return (!a&&!b)||(a&&b&&bc_json_equal(a,b));}
static bool physical_event_equal(yyjson_val *a,yyjson_val *b){const char *keys[]={"event_type","time_years","physical_scope_id","affected_fraction"};for(size_t i=0;i<4;i++)if(!physical_equal(yyjson_obj_get(a,keys[i]),yyjson_obj_get(b,keys[i])))return false;return true;}
static yyjson_val *physical_scope_material(yyjson_val *base,const char *scope){yyjson_val *rows=yyjson_obj_get(base,"material_uses"),*found=NULL;for(size_t i=0;i<yyjson_arr_size(rows);i++){yyjson_val *v=yyjson_arr_get(rows,i);if(!strcmp(cj_text(v,"physical_scope_id"),scope)&&!strcmp(cj_text(v,"inclusion"),"included")){if(found)return NULL;found=v;}}return found;}
static yyjson_val *physical_material_mapping(yyjson_val *base,yyjson_val *material){yyjson_val *rows=yyjson_obj_get(base,"mapping_decisions"),*found=NULL;for(size_t i=0;i<yyjson_arr_size(rows);i++){yyjson_val *v=yyjson_arr_get(rows,i);if(!strcmp(cj_text(v,"material_use_id"),cj_text(material,"id"))&&!strcmp(cj_text(v,"decision"),"accepted")){if(found)return NULL;found=v;}}return found;}
static bool physical_same_record(yyjson_val *a,yyjson_val *b){return a&&b&&!strcmp(cj_text(a,"id"),cj_text(b,"id"))&&!strcmp(cj_text(a,"content_hash"),cj_text(b,"content_hash"));}
static BcStatus physical_transport_binding(yyjson_val *old_base,yyjson_val *base,yyjson_val *plan,BcError *e){
    yyjson_val *old=physical_by_id(yyjson_obj_get(old_base,"physical_flows"),cj_text(plan,"physical_flow_id")),*old_event=physical_by_id(yyjson_obj_get(old_base,"lifecycle_events"),cj_text(old,"event_id")),*found=NULL,*flows=yyjson_obj_get(base,"physical_flows");
    if(!old||!old_event)return cj_error(e,BC_CONFLICT,"PHYSICAL_SOURCE_FLOW_UNRESOLVED");
    for(size_t i=0;i<yyjson_arr_size(flows);i++){
        yyjson_val *flow=yyjson_arr_get(flows,i),*event=physical_by_id(yyjson_obj_get(base,"lifecycle_events"),cj_text(flow,"event_id"));const char *keys[]={"scope_id","purpose","activity","quantity_observation_id"};bool same=physical_event_equal(event,old_event);for(size_t k=0;k<4;k++)same&=physical_equal(yyjson_obj_get(flow,keys[k]),yyjson_obj_get(old,keys[k]));if(same){if(found)return cj_error(e,BC_CONFLICT,"PHYSICAL_SOURCE_FLOW_AMBIGUOUS");found=flow;}
    }
    if(!found)return cj_error(e,BC_CONFLICT,"PHYSICAL_SOURCE_FLOW_CHANGED");
    yyjson_val *old_material=physical_scope_material(old_base,cj_text(old,"scope_id")),*material=physical_scope_material(base,cj_text(found,"scope_id")),*old_mapping=physical_material_mapping(old_base,old_material),*mapping=physical_material_mapping(base,material);
    yyjson_val *old_product=physical_by_id(yyjson_obj_get(old_base,"product_revisions"),cj_text(yyjson_obj_get(old_mapping,"product_revision"),"id")),*product=physical_by_id(yyjson_obj_get(base,"product_revisions"),cj_text(yyjson_obj_get(mapping,"product_revision"),"id"));
    yyjson_val *old_q=physical_by_id(yyjson_obj_get(old_base,"quantity_observations"),cj_text(old,"quantity_observation_id")),*q=physical_by_id(yyjson_obj_get(base,"quantity_observations"),cj_text(found,"quantity_observation_id"));
    if(!physical_same_record(old_material,material)||!physical_same_record(old_mapping,mapping)||!physical_same_record(old_product,product)||!physical_same_record(old_q,q))return cj_error(e,BC_CONFLICT,"PHYSICAL_SOURCE_BINDING_CHANGED");
    return BC_OK;
}
static BcStatus physical_override_snapshot(BcStore *s,int fd,uint64_t length,yyjson_val *bundle,yyjson_val *plan,yyjson_val *relations,bool found[256],size_t *budget,BcError *e){
    if(length>BC_CALCULATION_JOB_ARTIFACT_BYTES||length>*budget)return cj_error(e,BC_RESOURCE_LIMIT,"PHYSICAL_SOURCE_SNAPSHOT_LIMIT");
    *budget-=(size_t)length;char *raw=bc_alloc(s->allocator,(size_t)length+1);if(!raw)return cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    size_t got=0;BcStatus status=BC_OK;while(status==BC_OK&&got<(size_t)length){ssize_t n=pread(fd,raw+got,(size_t)length-got,(off_t)got);if(n<0&&errno==EINTR)continue;if(n<=0)status=cj_error(e,BC_STORAGE_FAILURE,"PHYSICAL_SOURCE_SNAPSHOT_READ");else got+=(size_t)n;}
    BcJson old={0};if(status==BC_OK)status=bc_calculation_private_parse(s->allocator,raw,(size_t)length,&old,e);bc_free(s->allocator,raw);
    yyjson_val *snap=yyjson_doc_get_root(old.doc),*old_base=yyjson_obj_get(snap,"input_bundle"),*base=physical_base(bundle),*instructions=yyjson_obj_get(plan,"process_overrides");size_t checks=0;
    if(status==BC_OK&&yyjson_obj_get(plan,"physical_flow_id"))status=physical_transport_binding(old_base,base,plan,e);
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(instructions);i++){
        yyjson_val *instruction=yyjson_arr_get(instructions,i);char relation[80];(void)snprintf(relation,sizeof(relation),"physical_source_line.%s",cj_text(instruction,"source_contribution_id"));bool permitted=false;
        for(size_t j=0;j<yyjson_arr_size(relations);j++){const char *actual=yyjson_get_str(yyjson_arr_get(relations,j));if(actual&&(!strcmp(actual,relation)||!strcmp(actual,"physical_source_snapshot")))permitted=true;}
        if(!permitted)continue;
        yyjson_val *line=physical_by_id(yyjson_obj_get(snap,"lines"),cj_text(instruction,"source_contribution_id"));if(!line)continue;found[i]=true;
        yyjson_val *old_flow=physical_by_id(yyjson_obj_get(old_base,"physical_flows"),cj_text(line,"physical_flow_id")),*old_event=physical_by_id(yyjson_obj_get(old_base,"lifecycle_events"),cj_text(line,"event_id"));
        if(!old_flow||!old_event){status=cj_error(e,BC_STORAGE_FAILURE,"PHYSICAL_SOURCE_LINE_UNRESOLVED");break;}
        yyjson_val *ids=yyjson_obj_get(instruction,"replacement_flow_ids"),*selected=yyjson_obj_get(base,"factor_selections");
        for(size_t j=0;status==BC_OK&&j<yyjson_arr_size(ids);j++){
            const char *id=yyjson_get_str(yyjson_arr_get(ids,j));yyjson_val *flow=physical_by_id(yyjson_obj_get(base,"physical_flows"),id),*event=physical_by_id(yyjson_obj_get(base,"lifecycle_events"),cj_text(flow,"event_id"));
            if(!flow||!event||strcmp(cj_text(flow,"scope_id"),cj_text(line,"scope_id"))||!physical_event_equal(event,old_event)){status=cj_error(e,BC_CONFLICT,"PHYSICAL_OVERRIDE_PROMISE_CHANGED");break;}
            bool used=false;
            for(size_t k=0;status==BC_OK&&k<yyjson_arr_size(selected);k++){
                if(++checks>2000000u){status=cj_error(e,BC_RESOURCE_LIMIT,"PHYSICAL_OVERRIDE_REFERENCE_LIMIT");break;}
                yyjson_val *selection=yyjson_arr_get(selected,k);if(strcmp(cj_text(selection,"physical_flow_id"),id)||strcmp(cj_text(selection,"report_set_id"),cj_text(line,"report_set_id")))continue;
                yyjson_val *factors=yyjson_obj_get(selection,"factor_observation_ids");for(size_t a=0;status==BC_OK&&a<yyjson_arr_size(factors);a++){
                    yyjson_val *factor=physical_by_id(yyjson_obj_get(base,"factor_observations"),yyjson_get_str(yyjson_arr_get(factors,a)));used=true;
                    if(!factor||strcmp(cj_text(yyjson_obj_get(factor,"method"),"method_revision_id"),cj_text(line,"method_revision_id"))||strcmp(cj_text(factor,"indicator_id"),cj_text(line,"indicator_id"))||strcmp(cj_text(factor,"module_registry_revision_id"),cj_text(line,"module_registry_revision_id")))status=cj_error(e,BC_CONFLICT,"PHYSICAL_OVERRIDE_METHOD_CHANGED");
                }
            }
            if(status==BC_OK&&!used)status=cj_error(e,BC_CONFLICT,"PHYSICAL_OVERRIDE_PROMISE_CHANGED");
        }
        for(size_t j=0;status==BC_OK&&j<yyjson_arr_size(selected);j++){
            if(++checks>2000000u){status=cj_error(e,BC_RESOURCE_LIMIT,"PHYSICAL_OVERRIDE_REFERENCE_LIMIT");break;}
            yyjson_val *selection=yyjson_arr_get(selected,j);if(strcmp(cj_text(selection,"report_set_id"),cj_text(line,"report_set_id")))continue;
            yyjson_val *flow=physical_by_id(yyjson_obj_get(base,"physical_flows"),cj_text(selection,"physical_flow_id")),*event=physical_by_id(yyjson_obj_get(base,"lifecycle_events"),cj_text(flow,"event_id"));
            const char *keys[]={"scope_id","purpose","activity","quantity_observation_id"};bool same=physical_event_equal(event,old_event);
            for(size_t k=0;k<4;k++)same&=physical_equal(yyjson_obj_get(flow,keys[k]),yyjson_obj_get(old_flow,keys[k]));
            if(!same)continue;
            yyjson_val *factors=yyjson_obj_get(selection,"factor_observation_ids");for(size_t k=0;status==BC_OK&&k<yyjson_arr_size(factors);k++)if(!strcmp(yyjson_get_str(yyjson_arr_get(factors,k)),cj_text(line,"factor_observation_id")))status=cj_error(e,BC_CONFLICT,"PHYSICAL_OVERRIDE_SOURCE_STILL_SELECTED");
        }
    }
    bc_json_free(&old);return status;
}
BcStatus cj_physical_current(BcStore *s,BcArtifactStore *fs,const char *project,yyjson_val *bundle,BcError *e){
    yyjson_val *plans=yyjson_obj_get(physical_base(bundle),"transport_plans");BcStatus status=BC_OK;
    if(yyjson_arr_size(plans)>256)return cj_error(e,BC_RESOURCE_LIMIT,"PHYSICAL_SOURCE_PLAN_LIMIT");
    for(size_t i=0;status==BC_OK&&i<=yyjson_arr_size(plans);i++){
        bool lifecycle=i==yyjson_arr_size(plans);yyjson_val *plan=lifecycle?yyjson_obj_get(physical_base(bundle),"lifecycle_plan"):yyjson_arr_get(plans,i);
        if(lifecycle&&!yyjson_arr_size(yyjson_obj_get(plan,"process_overrides")))continue;
        const char *kind=lifecycle?"LifecyclePlan":"TransportPlan";PGresult *rows=NULL;
        bool found[256]={0};size_t budget=512u*1024u*1024u;
        if(lifecycle&&yyjson_arr_size(yyjson_obj_get(plan,"process_overrides"))>256)return cj_error(e,BC_RESOURCE_LIMIT,"PHYSICAL_OVERRIDE_LIMIT");
        status=cj_sql(s,"SELECT c.snapshot_id::text,jsonb_agg(e.relation ORDER BY e.relation)::text FROM carbon.record_edges e JOIN carbon.calculation_snapshots c ON(c.workspace_id,c.project_id,c.snapshot_id,c.index_hash)=(e.workspace_id,e.project_id,e.target_id,e.target_hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace='base' AND e.source_kind=$5 AND e.source_id=$3::uuid AND e.source_hash=$4 AND (e.relation='physical_source_snapshot' OR e.relation LIKE 'physical_source_line.%') AND e.target_namespace='base' AND e.target_kind='CalculationSnapshotIndex' AND c.namespace='base' GROUP BY c.snapshot_id ORDER BY c.snapshot_id::text LIMIT 257",5,(const char *[]){s->workspace,project,cj_text(plan,"id"),cj_text(plan,"content_hash"),kind},NULL,NULL,&rows,e);
        if(status==BC_OK&&(PQntuples(rows)<1||PQntuples(rows)>(lifecycle?256:16)))status=cj_error(e,BC_CONFLICT,"PHYSICAL_SOURCE_CAPTURE_REQUIRED");
        for(int j=0;status==BC_OK&&j<PQntuples(rows);j++){
            int fd=-1;uint64_t length=0;char hash[65],actual[37];status=bc_calculation_snapshot_open(s,fs,PQgetvalue(rows,j,0),&fd,&length,hash,actual,e);
            if(status==BC_OK&&strcmp(actual,project))status=cj_error(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_PROJECT_MISMATCH");
            BcJson relations={0};if(status==BC_OK)status=bc_json_parse(s->allocator,PQgetvalue(rows,j,1),strlen(PQgetvalue(rows,j,1)),NULL,&relations,e);
            if(status==BC_OK)status=physical_override_snapshot(s,fd,length,bundle,plan,yyjson_doc_get_root(relations.doc),found,&budget,e);
            bc_json_free(&relations);
            if(fd>=0)close(fd);
        }
        PQclear(rows);
        for(size_t j=0;status==BC_OK&&lifecycle&&j<yyjson_arr_size(yyjson_obj_get(plan,"process_overrides"));j++)if(!found[j])status=cj_error(e,BC_CONFLICT,"PHYSICAL_SOURCE_LINE_UNRESOLVED");
    }
    return status;
}
BcStatus cj_physical_sources(BcStore *s,BcArtifactStore *fs,const char *project,const char *job,yyjson_val *bundle,BcError *e){
    BcStatus status=cj_physical_current(s,fs,project,bundle,e);yyjson_val *plans=yyjson_obj_get(physical_base(bundle),"transport_plans");
    for(size_t i=0;status==BC_OK&&i<=yyjson_arr_size(plans);i++){
        bool lifecycle=i==yyjson_arr_size(plans);yyjson_val *plan=lifecycle?yyjson_obj_get(physical_base(bundle),"lifecycle_plan"):yyjson_arr_get(plans,i);
        if(lifecycle&&!yyjson_arr_size(yyjson_obj_get(plan,"process_overrides")))continue;
        const char *kind=lifecycle?"LifecyclePlan":"TransportPlan";PGresult *rows=NULL;
        status=cj_sql(s,"INSERT INTO carbon.calculation_job_sources(workspace_id,project_id,job_id,artifact_id,sha256) SELECT DISTINCT c.workspace_id,c.project_id,$3::uuid,a.artifact_id,a.sha256 FROM carbon.record_edges e JOIN carbon.calculation_snapshots c ON(c.workspace_id,c.project_id,c.snapshot_id,c.index_hash)=(e.workspace_id,e.project_id,e.target_id,e.target_hash) JOIN carbon.calculation_job_sources a ON(a.workspace_id,a.project_id,a.job_id)=(c.workspace_id,c.project_id,c.job_id) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace='base' AND e.source_kind=$6 AND e.source_id=$4::uuid AND e.source_hash=$5 AND (e.relation='physical_source_snapshot' OR e.relation LIKE 'physical_source_line.%') AND e.target_namespace='base' AND e.target_kind='CalculationSnapshotIndex' AND c.namespace='base' ON CONFLICT DO NOTHING",6,(const char *[]){s->workspace,project,job,cj_text(plan,"id"),cj_text(plan,"content_hash"),kind},NULL,NULL,&rows,e);PQclear(rows);
    }
    if(status==BC_OK)status=cj_sources_verify(s,fs,project,job,e);
    return status;
}
static BcStatus epd_capture_binding(yyjson_val *capture,yyjson_val *declarations,yyjson_val *facts,BcError *e){
    yyjson_val *refs=yyjson_obj_get(capture,"declaration_refs");
    if(!bc_json_equal(yyjson_obj_get(capture,"facts"),facts)||yyjson_arr_size(refs)!=yyjson_arr_size(declarations))return cj_error(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_BINDING");
    /* Both captures use the same deterministic extractor on the exact frozen
     * BASE bundle. Compare its preserved order in linear bounded work. */
    for(size_t i=0;i<yyjson_arr_size(declarations);i++){
        yyjson_val *declaration=yyjson_arr_get(declarations,i),*ref=yyjson_arr_get(refs,i);
        if(strcmp(cj_text(ref,"id"),cj_text(declaration,"id"))||strcmp(cj_text(ref,"content_hash"),cj_text(declaration,"content_hash")))return cj_error(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_BINDING");
    }
    return BC_OK;
}
BcStatus cj_epd_capture(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *bundle,const BcCalculationJobMetadata *m,BcJson *out,BcError *e){
    yyjson_val *base=physical_base(bundle);
    BcJson declarations={0},facts={0};BcStatus status=bc_epd_source_set_bundle_declarations(s->allocator,base,&declarations,e);
    if(status==BC_OK)status=bc_epd_source_set_facts(s,schemas,fs,project,yyjson_doc_get_root(declarations.doc),&facts,e);
    if(status==BC_OK)status=bc_epd_source_set_gate_bundle(s->allocator,schemas,yyjson_doc_get_root(facts.doc),base,e);
    if(status==BC_OK&&yyjson_obj_get(bundle,"base_calculation_snapshot")){
        PGresult *rows=NULL;status=cj_sql(s,"SELECT raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND kind='EpdSourceCapture' AND id=$3::uuid",3,(const char *[]){s->workspace,project,cj_text(bundle,"id")},NULL,NULL,&rows,e);
        BcJson frozen={0};char digest[65];
        if(status==BC_OK&&PQntuples(rows)==1)status=cj_bytea(s,rows,0,0,&frozen,e);
        if(status==BC_OK&&frozen.doc)status=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(frozen.doc),"record",digest,e);
        if(status==BC_OK&&frozen.doc&&strcmp(digest,PQgetvalue(rows,0,1)))status=cj_error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_CAPTURE_INTEGRITY");
        if(status==BC_OK&&frozen.doc)status=bc_epd_source_capture_check(s,schemas,fs,project,yyjson_doc_get_root(frozen.doc),e);
        if(status==BC_OK&&frozen.doc)status=epd_capture_binding(yyjson_doc_get_root(frozen.doc),yyjson_doc_get_root(declarations.doc),yyjson_doc_get_root(facts.doc),e);
        if(status==BC_OK&&!frozen.doc&&yyjson_arr_size(yyjson_doc_get_root(facts.doc)))status=cj_error(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_REQUIRED");
        bc_json_free(&frozen);PQclear(rows);
    }
    BcEpdSourceSetMetadata meta={m->job_id,m->created_at,m->created_by};
    if(status==BC_OK)status=bc_epd_source_capture_store(s,schemas,fs,project,yyjson_doc_get_root(declarations.doc),yyjson_doc_get_root(facts.doc),&meta,out,e);
    bc_json_free(&declarations);bc_json_free(&facts);return status;
}
BcStatus cj_epd_sources(BcStore *s,const char *project,const char *job,yyjson_val *capture,BcError *e){
    const char *p[]={s->workspace,project,job,cj_text(capture,"content_hash")};PGresult *rows=NULL;
    BcStatus status=cj_sql(s,"WITH RECURSIVE custody(namespace,kind,id,hash) AS(SELECT 'base'::text,'EpdSourceCapture'::text,$3::uuid,$4::text UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM custody c JOIN carbon.record_edges e ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)=($1::uuid,$2::uuid,c.namespace,c.kind,c.id,c.hash)) INSERT INTO carbon.calculation_job_sources(workspace_id,project_id,job_id,artifact_id,sha256) SELECT DISTINCT $1::uuid,$2::uuid,$3::uuid,a.id,a.sha256 FROM custody c JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=($1::uuid,$2::uuid,c.namespace,c.kind,c.id,c.hash) JOIN carbon.artifacts a ON a.workspace_id=r.workspace_id AND a.project_id=r.project_id AND a.id=(r.projection->>'source_document_id')::uuid AND a.sha256=r.projection->>'source_content_hash' WHERE r.namespace='base' AND r.kind='Evidence' ON CONFLICT DO NOTHING",4,p,NULL,NULL,&rows,e);
    PQclear(rows);return status;
}
BcStatus cj_epd_current(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *payload,yyjson_val *bundle,BcError *e){
    yyjson_val *metadata=yyjson_obj_get(payload,"metadata"),*pin=yyjson_obj_get(metadata,"epd_source_capture");BcStatus status=BC_OK;BcJson capture={0};
    if(pin){
        status=bc_schema_validate(schemas,"base","RevisionRef",pin,e);
        if(status==BC_OK&&strcmp(cj_text(pin,"id"),cj_text(metadata,"job_id")))status=cj_error(e,BC_INVALID_INPUT,"EPD_SOURCE_CAPTURE_JOB_BINDING");
        BcString raw={0};BcRecordRef ref={"base","EpdSourceCapture",cj_text(pin,"id"),cj_text(pin,"content_hash"),"record"};
        if(status==BC_OK)status=bc_store_record_get(s,project,&ref,&raw,e);
        if(status==BC_OK)status=bc_calculation_private_parse(s->allocator,raw.data,raw.len,&capture,e);
        bc_string_free(&raw);
        if(status==BC_OK)status=bc_epd_source_capture_check(s,schemas,fs,project,yyjson_doc_get_root(capture.doc),e);
    }
    BcJson declarations={0},facts={0};
    yyjson_val *base=physical_base(bundle);
    if(status==BC_OK&&base)status=bc_epd_source_set_bundle_declarations(s->allocator,base,&declarations,e);
    if(status==BC_OK&&base)status=bc_epd_source_set_facts(s,schemas,fs,project,yyjson_doc_get_root(declarations.doc),&facts,e);
    if(status==BC_OK&&base&&pin)status=epd_capture_binding(yyjson_doc_get_root(capture.doc),yyjson_doc_get_root(declarations.doc),yyjson_doc_get_root(facts.doc),e);
    if(status==BC_OK&&base&&!pin&&yyjson_arr_size(yyjson_doc_get_root(facts.doc)))status=cj_error(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_REQUIRED");
    if(status==BC_OK&&base)status=bc_epd_source_set_gate_bundle(s->allocator,schemas,yyjson_doc_get_root(facts.doc),base,e);
    if(status==BC_OK&&base)status=cj_physical_current(s,fs,project,base,e);
    bc_json_free(&capture);bc_json_free(&declarations);bc_json_free(&facts);return status;
}
    static yyjson_val *get(yyjson_val *v,const char *k){return yyjson_obj_get(v,k);
    }
    static BcStatus sources(BcStore *s,const BcJobsConfig *cfg,const char *project,const char *job,yyjson_val *bundle,BcError *e){
    yyjson_val *array=get(bundle,"source_artifacts");
    if(!yyjson_is_arr(array)||yyjson_arr_size(array)>20000)return cj_error(e,BC_RESOURCE_LIMIT,"CALCULATION_SOURCE_LIMIT");
    yyjson_arr_iter it=yyjson_arr_iter_with(array);
    yyjson_val *v;
    BcStatus status=BC_OK;
    while(status==BC_OK&&(v=yyjson_arr_iter_next(&it))){
    const char *id=cj_text(v,"artifact_id"),*sha=cj_text(v,"content_hash");
    if(!cj_id(id)||!cj_hash(sha))return cj_error(e,BC_INVALID_INPUT,"SOURCE_REFERENCE_INVALID");
    const char *p[]={s->workspace,project,job,id,sha};
    PGresult *r=NULL;
    status=cj_sql(s,"INSERT INTO carbon.calculation_job_sources(workspace_id,project_id,job_id,artifact_id,sha256) VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5)",5,p,NULL,NULL,&r,e);
    PQclear(r);
    r=NULL;
    if(status==BC_OK)status=cj_sql(s,"SELECT sha256,byte_length::text FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4",4,(const char*[]){s->workspace,project,id,sha},NULL,NULL,&r,e);
    if(status==BC_OK&&PQntuples(r)!=1)status=cj_error(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
    if(status==BC_OK){BcArtifact a={0};
    (void)snprintf(a.sha256,sizeof(a.sha256),"%s",PQgetvalue(r,0,0));
    a.byte_length=strtoull(PQgetvalue(r,0,1),NULL,10);
    int fd=-1;
    status=bc_artifact_open_verified(cfg->artifacts,&a,&fd,e);
    if(fd>=0)(void)close(fd);
    }PQclear(r);
    }
    if(status==BC_OK)status=cj_sources_acl(s,project,job,e);
    return status;
    }
static BcStatus average_current(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *files,
                                const char *project,yyjson_val *payload,yyjson_val *bundle,
                                BcAverageV2EnqueueContext *prepared,BcError *e){
    if(!prepared)return cj_average_sources_current(s,schemas,files,project,payload,bundle,e);
    bool handled=false;
    BcStatus status=av2j_sources_current(s,schemas,files,project,payload,bundle,prepared,&handled,e);
    if(status==BC_OK&&!handled)status=cj_error(e,BC_INVALID_INPUT,"AVERAGE_V2_REUSE_CONTEXT");
    return status;
}
    BcStatus bc_calculation_jobs_enqueue_prepared(BcStore *s,BcSchemaRegistry *schemas,const BcJobsConfig *cfg,const char *project,const char *key,yyjson_val *request,yyjson_val *bundle,const BcCalculationJobMetadata *m,BcAverageV2EnqueueContext *prepared,BcJson *out,BcError *e){
    if(out)*out=(BcJson){0};
    if(!s||!s->authorized||s->role!=BC_ROLE_EDITOR||!cfg||!cfg->artifacts||!m||!out||!cj_id(project)||!cj_id(m->job_id)||!cj_id(m->snapshot_id)||!cj_id(m->assessment_id)||!cj_id(m->assessment_revision_id)||!m->created_at||!m->created_by||strcmp(m->created_by,s->subject)||strlen(s->subject)>200||!key||!*key||strlen(key)>200)return cj_error(e,BC_INVALID_INPUT,"CALCULATION_JOB_ARGUMENT");
    BcStatus status=bc_schema_validate(schemas,"base","CalculationRequest",request,e);
    if(status==BC_OK)status=bc_schema_validate_ex(schemas,"base","CalculationInputBundle",bundle,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    yyjson_val *scenario=get(bundle,"scenario_revision"),*profile=get(bundle,"methodology_profile");
    if(status==BC_OK&&(strcmp(cj_text(bundle,"workspace_id"),s->workspace)||strcmp(cj_text(bundle,"project_id"),project)||strcmp(cj_text(request,"scenario_revision_id"),cj_text(scenario,"id"))||strcmp(cj_text(request,"methodology_profile_revision_id"),cj_text(profile,"id"))))status=cj_error(e,BC_INVALID_INPUT,"CALCULATION_SCOPE_MISMATCH");
    if(status==BC_OK)status=bc_calculation_validate_report_sets(s->allocator,profile,get(request,"report_set_ids"),e);
    char input_hash[65]={0};
    if(status==BC_OK)status=bc_canonical_digest_ex(s->allocator,BC_CANONICAL_BASE,bundle,"input",BC_CALCULATION_JOB_ARTIFACT_BYTES,input_hash,e);
    if(status==BC_OK&&strcmp(input_hash,cj_text(bundle,"input_hash")))status=cj_error(e,BC_INVALID_INPUT,"INPUT_HASH_MISMATCH");
    if(status==BC_OK&&get(request,"expected_input_hash")&&strcmp(input_hash,cj_text(request,"expected_input_hash")))status=cj_error(e,BC_CONFLICT,"EXPECTED_INPUT_HASH_MISMATCH");
    const char *pin[]={s->workspace,project,cj_text(scenario,"scenario_id"),cj_text(scenario,"id"),cj_text(scenario,"content_hash")};
    PGresult *r=NULL;
    if(status==BC_OK)status=cj_sql(s,"SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND slot_kind='scenario' AND slot_id=$3::uuid AND record_kind='ScenarioRevision' AND record_id=$4::uuid AND content_hash=$5 FOR UPDATE",5,pin,NULL,NULL,&r,e);
    if(status==BC_OK&&PQntuples(r)!=1)status=cj_error(e,BC_CONFLICT,"STALE_SCENARIO");
    PQclear(r);
    r=NULL;
    BcJson declarations={0},facts={0},capture={0};
    if(status==BC_OK)status=bc_epd_source_set_bundle_declarations(s->allocator,bundle,&declarations,e);
    if(status==BC_OK)status=bc_epd_source_set_facts(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(declarations.doc),&facts,e);
    if(status==BC_OK)status=bc_epd_source_set_gate_bundle(s->allocator,schemas,yyjson_doc_get_root(facts.doc),bundle,e);
    BcJson scenario_capture={0};bool scenario_captured=false;
    BcRecordRef scenario_ref={"base","ScenarioRevision",cj_text(scenario,"id"),cj_text(scenario,"content_hash"),"record"};
    if(status==BC_OK)status=bc_epd_source_capture_read(s,schemas,cfg->artifacts,project,&scenario_ref,&scenario_capture,&scenario_captured,e);
    if(status==BC_OK&&scenario_captured)status=bc_epd_source_capture_check(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(scenario_capture.doc),e);
    if(status==BC_OK&&!scenario_captured&&yyjson_arr_size(yyjson_doc_get_root(facts.doc)))status=cj_error(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_REQUIRED");
    bc_json_free(&scenario_capture);
    BcEpdSourceSetMetadata capture_metadata={m->job_id,m->created_at,m->created_by};
    if(status==BC_OK)status=bc_epd_source_capture_store(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(declarations.doc),yyjson_doc_get_root(facts.doc),&capture_metadata,&capture,e);
    BcJson maintenance_capture={0};
    if(status==BC_OK)status=bc_declared_maintenance_sources_enqueue(s,schemas,cfg->artifacts,project,bundle,m,&maintenance_capture,e);
    BcJson average_bindings={0},average_v2_selector={0};bool average_v2_handled=false;
    if(status==BC_OK)status=av2j_sources_enqueue(s,schemas,cfg->artifacts,project,bundle,
        m->job_id,m->created_at,m->created_by,prepared,&average_v2_selector,&average_v2_handled,e);
    if(status==BC_OK&&prepared&&!average_v2_handled)status=cj_error(e,BC_INVALID_INPUT,"AVERAGE_V2_REUSE_CONTEXT");
    if(status==BC_OK&&!average_v2_handled)status=bc_average_replacement_sources_enqueue(s,schemas,cfg->artifacts,project,bundle,m,&average_bindings,e);
    BcJson water_context={0};
    if(status==BC_OK&&get(bundle,"base_bundle"))status=bc_water_cycle_sources_check(s,schemas,cfg->artifacts,
        project,bundle,NULL,&water_context,e);
    BcString bytes={0};
    BcArtifact artifact={0};
    if(status==BC_OK)status=cj_bytes(s->allocator,bundle,BC_CALCULATION_JOB_ARTIFACT_BYTES,&bytes,e);
    if(status==BC_OK)status=bc_artifact_put(cfg->artifacts,bytes.data,bytes.len,&artifact,e);
    bc_string_free(&bytes);
    yyjson_mut_doc *d=cj_doc(s->allocator);
    yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL,*metadata=d?yyjson_mut_obj(d):NULL;
    BcJson payload={0};
    bool ok=root&&metadata&&cj_string(d,root,"bundle_version","calculation-job-v1")&&cj_string(d,root,"input_sha256",artifact.sha256)&&yyjson_mut_obj_add_uint(d,root,"input_length",artifact.byte_length)&&cj_copy(d,root,"request",request)&&cj_string(d,metadata,"job_id",m->job_id)&&cj_string(d,metadata,"snapshot_id",m->snapshot_id)&&cj_string(d,metadata,"assessment_id",m->assessment_id)&&cj_string(d,metadata,"assessment_revision_id",m->assessment_revision_id)&&cj_string(d,metadata,"created_at",m->created_at)&&cj_string(d,metadata,"created_by",m->created_by)&&yyjson_mut_obj_add_val(d,root,"metadata",metadata);
    yyjson_val *captured=yyjson_doc_get_root(capture.doc);yyjson_mut_val *capture_ref=d?yyjson_mut_obj(d):NULL;
    ok=ok&&capture_ref&&cj_copy(d,capture_ref,"id",get(captured,"id"))&&cj_copy(d,capture_ref,"content_hash",get(captured,"content_hash"))&&yyjson_mut_obj_add_val(d,metadata,"epd_source_capture",capture_ref);
    if(maintenance_capture.doc){
        yyjson_val *value=yyjson_doc_get_root(maintenance_capture.doc);yyjson_mut_val *ref=d?yyjson_mut_obj(d):NULL;
        ok=ok&&ref&&cj_copy(d,ref,"id",get(value,"id"))&&cj_copy(d,ref,"content_hash",get(value,"content_hash"))&&yyjson_mut_obj_add_val(d,metadata,"declared_maintenance_capture",ref);
    }
    if(yyjson_arr_size(yyjson_doc_get_root(average_bindings.doc)))
        ok=ok&&cj_copy(d,metadata,"average_replacement_bindings",yyjson_doc_get_root(average_bindings.doc));
    if(average_v2_handled)
        ok=ok&&yyjson_is_obj(yyjson_doc_get_root(average_v2_selector.doc))&&
            cj_copy(d,metadata,"average_replacement_bindings_v2",yyjson_doc_get_root(average_v2_selector.doc));
    if(water_context.doc)
        ok=ok&&cj_copy(d,metadata,"water_cycle_source_context",yyjson_doc_get_root(water_context.doc));
    if(status==BC_OK)status=ok?cj_freeze(s->allocator,d,root,65536,&payload,e):cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=bc_declared_maintenance_sources_current(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(payload.doc),bundle,e);
    if(status==BC_OK)status=average_current(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(payload.doc),bundle,prepared,e);
    if(status==BC_OK)status=cj_water_sources_current(s,schemas,cfg->artifacts,project,
        yyjson_doc_get_root(payload.doc),bundle,NULL,e);
    if(status==BC_OK)status=cj_bytes(s->allocator,yyjson_doc_get_root(payload.doc),65536,&bytes,e);
    unsigned max=cfg->max_attempts?cfg->max_attempts:3;
    if(status==BC_OK)status=bc_store_enqueue(s,project,m->job_id,"calculation",(BcStringView){bytes.data,bytes.len},input_hash,(int)max,e);
    bc_string_free(&bytes);
    if(status==BC_OK){const char *p[]={s->workspace,project,m->job_id,key};
    status=cj_sql(s,"UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid",4,p,NULL,NULL,&r,e);
    PQclear(r);
    r=NULL;
    }
    char length[32];
    (void)snprintf(length,sizeof(length),"%llu",(unsigned long long)artifact.byte_length);
    const char *p[]={s->workspace,project,m->job_id,artifact.sha256,length,input_hash,cj_text(scenario,"scenario_id"),cj_text(scenario,"id"),cj_text(scenario,"content_hash"),m->snapshot_id,m->assessment_id,m->assessment_revision_id};
    if(status==BC_OK)status=cj_sql(s,"INSERT INTO carbon.calculation_job_inputs(workspace_id,project_id,job_id,input_sha256,input_length,input_hash,scenario_id,scenario_revision_id,scenario_hash,snapshot_id,assessment_id,assessment_revision_id) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,$7::uuid,$8::uuid,$9,$10::uuid,$11::uuid,$12::uuid)",12,p,NULL,NULL,&r,e);
    PQclear(r);
    if(status==BC_OK)status=sources(s,cfg,project,m->job_id,bundle,e);
    if(status==BC_OK&&average_v2_handled)status=bc_average_v2_sources_attach(s,schemas,cfg->artifacts,
        project,m->job_id,yyjson_doc_get_root(average_v2_selector.doc),e);
    if(status==BC_OK)status=cj_epd_sources(s,project,m->job_id,captured,e);
    if(status==BC_OK)status=cj_physical_sources(s,cfg->artifacts,project,m->job_id,bundle,e);
    if(status==BC_OK)status=cj_reviews_capture(s,project,m->job_id,get(bundle,"review_decisions"),e);
    if(status==BC_OK)status=bc_declared_maintenance_sources_current(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(payload.doc),bundle,e);
    if(status==BC_OK)status=average_current(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(payload.doc),bundle,prepared,e);
    if(status==BC_OK)status=cj_water_sources_current(s,schemas,cfg->artifacts,project,
        yyjson_doc_get_root(payload.doc),bundle,NULL,e);
    yyjson_mut_doc_free(d);
    d=cj_doc(s->allocator);
    root=d?yyjson_mut_obj(d):NULL;
    char job_url[100],events_url[110];
    (void)snprintf(job_url,sizeof(job_url),"/api/v1/jobs/%s",m->job_id);
    (void)snprintf(events_url,sizeof(events_url),"%s/events",job_url);
    ok=root&&cj_string(d,root,"job_id",m->job_id)&&cj_string(d,root,"operation","calculation")&&cj_string(d,root,"state","queued")&&cj_string(d,root,"job_url",job_url)&&cj_string(d,root,"events_url",events_url)&&yyjson_mut_obj_add_bool(d,root,"replayed",false);
    if(status==BC_OK)status=ok?cj_freeze(s->allocator,d,root,65536,out,e):cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=bc_schema_validate(schemas,"base","AsyncOperation",yyjson_doc_get_root(out->doc),e);
    bc_string_free(&bytes);
    bc_json_free(&payload);
    bc_json_free(&declarations);bc_json_free(&facts);bc_json_free(&capture);
    bc_json_free(&maintenance_capture);
    bc_json_free(&average_bindings);
    bc_json_free(&average_v2_selector);
    bc_json_free(&water_context);
    yyjson_mut_doc_free(d);
    if(status!=BC_OK)bc_json_free(out);
    return status;
    }
BcStatus bc_calculation_jobs_enqueue(BcStore *s,BcSchemaRegistry *schemas,const BcJobsConfig *cfg,
                                     const char *project,const char *key,yyjson_val *request,
                                     yyjson_val *bundle,const BcCalculationJobMetadata *m,
                                     BcJson *out,BcError *e){
    return bc_calculation_jobs_enqueue_prepared(s,schemas,cfg,project,key,request,bundle,m,NULL,out,e);
}
