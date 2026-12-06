#define _POSIX_C_SOURCE 200809L
#include "bc/declared_maintenance_sources.h"
#include "bc/canonical.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static yyjson_val *f(yyjson_val *v,const char *k){return yyjson_obj_get(v,k);}
static const char *s(yyjson_val *v,const char *k){const char *p=yyjson_get_str(f(v,k));return p?p:"";}
static bool eq(yyjson_val *a,yyjson_val *b){return a&&b&&bc_json_equal(a,b);}
static yyjson_val *base_of(yyjson_val *bundle){return f(bundle,"base_bundle")?f(bundle,"base_bundle"):bundle;}
static BcStatus fail(BcError *e,BcStatus st,const char *code){return bc_error(e,st,code,"declared_maintenance","Exact once-only maintenance source custody is unavailable");}
static BcStatus sql(PGconn *connection,const char *query,int count,const char *const *p,PGresult **out,BcError *e){
    *out=PQexecParams(connection,query,count,NULL,p,NULL,NULL,0);
    if(!*out||(PQresultStatus(*out)!=PGRES_TUPLES_OK&&PQresultStatus(*out)!=PGRES_COMMAND_OK)){PQclear(*out);*out=NULL;return fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_DATABASE");}return BC_OK;
}
static BcStatus freeze(BcAllocator *a,yyjson_mut_doc *doc,BcJson *out,BcError *e){
    size_t n=0;char *raw=doc?yyjson_mut_write(doc,0,&n):NULL;if(!raw)return fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    BcStatus st=bc_json_parse(a,raw,n,NULL,out,e);free(raw);
    return st;
}
static BcStatus get(PGconn *connection,BcAllocator *a,BcSchemaRegistry *schemas,const char *ws,const char *project,const char *ns,const char *kind,const char *id,const char *hash,BcJson *out,BcError *e){
    *out=(BcJson){0};PGresult *r=NULL;
    BcStatus st=sql(connection,"SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND octet_length(raw_bytes)<=16777216",6,(const char *[]){ws,project,ns,kind,id,hash},&r,e);
    if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_RECORD_MISSING");
    if(st==BC_OK){size_t n=0;unsigned char *raw=PQunescapeBytea((const unsigned char *)PQgetvalue(r,0,0),&n);if(!raw)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");else st=bc_json_parse(a,(const char *)raw,n,NULL,out,e);PQfreemem(raw);}PQclear(r);
    const char *family=ns,*definition=kind;
    if(!strcmp(kind,"DeclaredMaintenanceBinding")){family="maintenance_rt";definition="Binding";}
    else if(!strcmp(kind,"DeclaredMaintenanceCapture")){family="maintenance_rt";definition="Capture";}
    else if(!strcmp(kind,"InputAcceptanceReview"))family="whole_life_rt";
    bool private_index=(!strcmp(ns,"base")&&!strcmp(kind,"CalculationSnapshotIndex"))||
        (!strcmp(ns,"whole_life")&&!strcmp(kind,"ExtendedCalculationSnapshotIndex"));
    if(st==BC_OK&&!private_index)st=bc_schema_validate(schemas,family,definition,yyjson_doc_get_root(out->doc),e);
    char digest[65];if(st==BC_OK)st=bc_canonical_digest(a,!strcmp(ns,"whole_life")?BC_CANONICAL_WHOLE_LIFE:BC_CANONICAL_BASE,yyjson_doc_get_root(out->doc),"record",digest,e);
    yyjson_val *value=yyjson_doc_get_root(out->doc);
    if(st==BC_OK&&(strcmp(hash,digest)||strcmp(id,s(value,"id"))||
        (f(value,"workspace_id")&&strcmp(ws,s(value,"workspace_id")))||
        (f(value,"project_id")&&strcmp(project,s(value,"project_id")))))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_RECORD_INTEGRITY");
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
static BcStatus edge(PGconn *connection,const char *ws,const char *project,const BcRecordRef *owner,const char *relation,const BcRecordRef *target,BcError *e){
    PGresult *r=NULL;BcStatus st=sql(connection,"SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace=$3 AND source_kind=$4 AND source_id=$5::uuid AND source_hash=$6 AND relation=$7 AND target_namespace=$8 AND target_kind=$9 AND target_id=$10::uuid AND target_hash=$11",11,
        (const char *[]){ws,project,owner->namespace_name,owner->kind,owner->id,owner->hash,relation,target->namespace_name,target->kind,target->id,target->hash},&r,e);
    if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_EDGE_MISSING");
    PQclear(r);
    return st;
}
static BcStatus source_index(BcStore *store,const char *project,yyjson_val *snapshot,BcRecordRef *out,char id[37],char hash[65],BcError *e){
    PGresult *r=NULL;BcStatus st=sql(store->connection,"SELECT snapshot_id::text,index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND snapshot_id=$3::uuid AND result_hash=$4",4,
        (const char *[]){store->workspace,project,s(snapshot,"id"),s(snapshot,"result_hash")},&r,e);
    if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_BASE_SNAPSHOT_PIN");
    if(st==BC_OK){(void)snprintf(id,37,"%s",PQgetvalue(r,0,0));(void)snprintf(hash,65,"%s",PQgetvalue(r,0,1));*out=(BcRecordRef){"base","CalculationSnapshotIndex",id,hash,"record"};}PQclear(r);
    return st;
}
static BcStatus job_capture(BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *payload,BcJson *out,BcError *e){
    yyjson_val *meta=f(payload,"metadata"),*pin=f(meta,"declared_maintenance_capture");
    if(!pin)return fail(e,BC_CONFLICT,"MAINTENANCE_CAPTURE_REQUIRED");
    BcStatus st=bc_schema_validate(schemas,"base","RevisionRef",pin,e);
    if(st==BC_OK&&strcmp(s(pin,"id"),s(meta,"job_id")))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_JOB_PIN");
    if(st==BC_OK)st=get(store->connection,store->allocator,schemas,store->workspace,project,"base","DeclaredMaintenanceCapture",s(pin,"id"),s(pin,"content_hash"),out,e);
    return st;
}
BcStatus bc_declared_maintenance_sources_enqueue(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *bundle,const BcCalculationJobMetadata *meta,BcJson *out,BcError *e){
    *out=(BcJson){0};yyjson_val *base=base_of(bundle);if(!bc_declared_maintenance_capture_required(base))return BC_OK;
    BcJson parent_capture={0},bindings={0};bool found=false;BcStatus st=BC_OK;
    if(f(bundle,"base_bundle")){
        BcRecordRef owner={0};char id[37],hash[65];st=source_index(store,project,f(bundle,"base_calculation_snapshot"),&owner,id,hash,e);
        if(st==BC_OK)st=bc_declared_maintenance_capture_read(store,schemas,fs,project,&owner,&parent_capture,&found,e);
    }else{
        yyjson_val *scenario=f(base,"scenario_revision");BcRecordRef owner={"base","ScenarioRevision",s(scenario,"id"),s(scenario,"content_hash"),"record"};
        st=bc_declared_maintenance_capture_read(store,schemas,fs,project,&owner,&parent_capture,&found,e);
    }
    if(st==BC_OK&&!found)st=fail(e,BC_CONFLICT,"MAINTENANCE_SOURCE_CAPTURE_REQUIRED");
    if(st==BC_OK)st=bc_declared_maintenance_capture_check(store,schemas,fs,project,yyjson_doc_get_root(parent_capture.doc),base,e);
    if(st==BC_OK)st=bc_declared_maintenance_bindings_load(store,schemas,fs,project,f(base,"resource_revisions"),&bindings,e);
    BcDeclaredMaintenanceMetadata m={meta->job_id,meta->created_at,meta->created_by};
    if(st==BC_OK)st=bc_declared_maintenance_capture_store(store,schemas,fs,project,yyjson_doc_get_root(bindings.doc),base,&m,out,e);
    if(st==BC_OK&&(!out->doc||!yyjson_arr_size(f(yyjson_doc_get_root(out->doc),"binding_revisions"))))st=fail(e,BC_CONFLICT,"MAINTENANCE_CAPTURE_REQUIRED");
    if(st==BC_OK&&!eq(f(yyjson_doc_get_root(out->doc),"binding_revisions"),f(yyjson_doc_get_root(parent_capture.doc),"binding_revisions")))st=fail(e,BC_CONFLICT,"MAINTENANCE_SOURCE_CAPTURE_CHANGED");
    bc_json_free(&parent_capture);bc_json_free(&bindings);if(st!=BC_OK)bc_json_free(out);
    return st;
}
BcStatus bc_declared_maintenance_sources_current(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *payload,yyjson_val *bundle,BcError *e){
    yyjson_val *base=base_of(bundle),*pin=f(f(payload,"metadata"),"declared_maintenance_capture");bool required=bc_declared_maintenance_capture_required(base);
    if(!required&&!pin)return BC_OK;
    if(!required)return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_UNEXPECTED");
    BcJson capture={0};BcStatus st=job_capture(store,schemas,project,payload,&capture,e);
    if(st==BC_OK)st=bc_declared_maintenance_capture_check(store,schemas,fs,project,yyjson_doc_get_root(capture.doc),base,e);
    bc_json_free(&capture);
    return st;
}
BcStatus bc_declared_maintenance_sources_publish(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *payload,yyjson_val *bundle,yyjson_val *snapshot,const BcRecordRef *index,atomic_bool *stopped,BcError *e){
    if(!bc_declared_maintenance_capture_required(base_of(bundle)))return BC_OK;
    if(stopped&&atomic_load_explicit(stopped,memory_order_acquire))return fail(e,BC_CANCELLED,"MAINTENANCE_STOPPED");
    BcStatus st=bc_declared_maintenance_sources_current(store,schemas,fs,project,payload,bundle,e);BcJson bindings={0},capture={0},original={0};
    if(st==BC_OK)st=job_capture(store,schemas,project,payload,&original,e);
    if(st==BC_OK)st=bc_declared_maintenance_bindings_load(store,schemas,fs,project,f(base_of(bundle),"resource_revisions"),&bindings,e);
    BcDeclaredMaintenanceMetadata meta={s(snapshot,"id"),s(snapshot,"created_at"),store->subject};
    if(st==BC_OK)st=bc_declared_maintenance_capture_store(store,schemas,fs,project,yyjson_doc_get_root(bindings.doc),base_of(bundle),&meta,&capture,e);
    if(st==BC_OK&&(!capture.doc||!eq(f(yyjson_doc_get_root(capture.doc),"binding_revisions"),f(yyjson_doc_get_root(original.doc),"binding_revisions"))))st=fail(e,BC_CONFLICT,"MAINTENANCE_SOURCE_CAPTURE_CHANGED");
    if(st==BC_OK)st=bc_declared_maintenance_capture_link(store,project,index,yyjson_doc_get_root(capture.doc),e);
    if(st==BC_OK&&stopped&&atomic_load_explicit(stopped,memory_order_acquire))st=fail(e,BC_CANCELLED,"MAINTENANCE_STOPPED");
    bc_json_free(&bindings);bc_json_free(&capture);bc_json_free(&original);
    return st;
}
typedef struct {PGconn *connection;BcAllocator *a;BcSchemaRegistry *schemas;BcArtifactStore *fs;const char *ws,*project;} Historical;
static BcStatus original(Historical *h,const char *ns,const char *kind,yyjson_val *v,const char *external_hash,BcError *e){
    char hash[65];BcStatus st=bc_canonical_digest(h->a,!strcmp(ns,"whole_life")?BC_CANONICAL_WHOLE_LIFE:BC_CANONICAL_BASE,v,"record",hash,e);
    if(st==BC_OK&&external_hash&&strcmp(hash,external_hash))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_RECORD_INTEGRITY");
    BcJson actual={0};if(st==BC_OK)st=get(h->connection,h->a,h->schemas,h->ws,h->project,ns,kind,s(v,"id"),hash,&actual,e);
    /* The exact namespace-aware canonical digest above binds the complete
     * semantic record. Registered set arrays may legitimately differ in raw
     * ordering; ordered arrays remain covered by their canonical recipe. */
    bc_json_free(&actual);
    return st;
}
static BcStatus artifact(Historical *h,yyjson_val *v,BcError *e){
    PGresult *r=NULL;BcStatus st=sql(h->connection,"SELECT byte_length::text FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4",4,(const char *[]){h->ws,h->project,s(v,"artifact_id"),s(v,"sha256")},&r,e);
    if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_SOURCE_MISSING");
    BcArtifact source={0};if(st==BC_OK){BcStringView length=bc_json_number(f(v,"byte_length"));const char *raw=PQgetvalue(r,0,0);char *end=NULL;errno=0;unsigned long long n=strtoull(raw,&end,10);
        if(errno||!end||*end||!n||n>16777216u||length.len!=strlen(raw)||memcmp(length.data,raw,length.len))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_SOURCE_METADATA");
        else{source.byte_length=(uint64_t)n;(void)snprintf(source.sha256,sizeof(source.sha256),"%s",s(v,"sha256"));}}
    int fd=-1;if(st==BC_OK)st=bc_artifact_open_verified(h->fs,&source,&fd,e);if(fd>=0)(void)close(fd);
    PQclear(r);
    return st;
}
static BcStatus source_envelope(Historical *h,yyjson_val *v,BcError *e){
    if(!v||yyjson_is_null(v))return BC_OK;
    yyjson_val *sel=f(v,"selection"),*acceptance=f(sel,"acceptance_revision");
    BcStatus st=original(h,"whole_life",s(sel,"definition"),f(v,"value"),s(f(sel,"revision"),"content_hash"),e);
    if(st==BC_OK)st=original(h,"whole_life",s(acceptance,"kind"),f(v,"acceptance"),s(f(acceptance,"revision"),"content_hash"),e);
    BcJson resource={0};yyjson_val *ref=f(sel,"resource_revision");if(st==BC_OK)st=get(h->connection,h->a,h->schemas,h->ws,h->project,"whole_life","ExtensionResourceRevision",s(ref,"id"),s(ref,"content_hash"),&resource,e);
    const char *kind=s(sel,"definition"),*array=!strcmp(kind,"DeclaredEventAggregation")?"declared_aggregations":!strcmp(kind,"EquipmentInstance")?"equipment":!strcmp(kind,"LifecycleEventExtension")?"events":"factors";
    yyjson_val *members=f(f(yyjson_doc_get_root(resource.doc),"payload"),array);size_t found=0;
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(members);i++){
        yyjson_val *member=yyjson_arr_get(members,i);if(strcmp(s(member,"id"),s(f(sel,"revision"),"id")))continue;
        char hash[65];st=bc_canonical_digest(h->a,BC_CANONICAL_WHOLE_LIFE,member,"record",hash,e);found++;
        if(st==BC_OK&&strcmp(hash,s(f(sel,"revision"),"content_hash")))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_SOURCE_MEMBERSHIP");
    }
    if(st==BC_OK&&found!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_SOURCE_MEMBERSHIP");
    bc_json_free(&resource);
    return st;
}
static BcStatus binding_originals(Historical *h,yyjson_val *binding,BcError *e){
    BcStatus st=original(h,"base","DeclaredMaintenanceBinding",binding,s(binding,"content_hash"),e);yyjson_val *base=f(binding,"base_context"),*records=f(binding,"source_records");
    const char *roots[]={"project_revision","methodology_profile","assessment_scope","lifecycle_plan"},*root_kinds[]={"Project","MethodologyProfileRevision","AssessmentScope","LifecyclePlan"};
    for(size_t i=0;st==BC_OK&&i<4;i++)if(i!=2)st=original(h,"base",root_kinds[i],f(base,roots[i]),NULL,e);
    const char *arrays[]={"resource_revisions","material_uses","quantity_observations","product_revisions","mapping_decisions","factor_observations","declaration_revisions","review_decisions","evidence"};
    const char *kinds[]={"RevisionedResource","MaterialUseRevision","QuantityObservation","ProductRevision","MappingDecision","ImpactObservation","DeclarationRevision","ReviewDecision","Evidence"};
    for(size_t i=0;st==BC_OK&&i<9;i++)for(size_t j=0;st==BC_OK&&j<yyjson_arr_size(f(base,arrays[i]));j++)st=original(h,"base",kinds[i],yyjson_arr_get(f(base,arrays[i]),j),NULL,e);
    yyjson_val *scope=f(base,"assessment_scope"),*resources=f(base,"resource_revisions");size_t scopes=0;char scope_hash[65];
    if(st==BC_OK)st=bc_canonical_digest(h->a,BC_CANONICAL_BASE,scope,"record",scope_hash,e);
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(resources);i++){
        yyjson_val *r=yyjson_arr_get(resources,i);if(strcmp(s(r,"resource_type"),"assessment_scope"))continue;
        char hash[65];st=bc_canonical_digest(h->a,BC_CANONICAL_BASE,f(r,"payload"),"record",hash,e);
        if(st==BC_OK&&!strcmp(hash,scope_hash)&&!strcmp(s(f(r,"payload"),"id"),s(scope,"id")))scopes++;
    }
    if(st==BC_OK&&(scopes!=1||strcmp(scope_hash,s(scope,"content_hash"))))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_SCOPE_WITNESS");
    /* Quantity selections are verified against the actual selected frozen
     * bundle by gate_bundle; do not assume an independently persisted row. */
    BcJson baseline={0};yyjson_val *baseline_ref=f(f(binding,"selection"),"base_scenario_revision");
    if(st==BC_OK)st=get(h->connection,h->a,h->schemas,h->ws,h->project,"base","ScenarioRevision",s(baseline_ref,"id"),s(baseline_ref,"content_hash"),&baseline,e);
    bc_json_free(&baseline);
    if(st==BC_OK)st=source_envelope(h,f(records,"aggregate"),e);
    if(st==BC_OK)st=source_envelope(h,f(records,"equipment"),e);
    if(st==BC_OK)st=source_envelope(h,f(records,"source_factor"),e);
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(records,"events"));i++)st=source_envelope(h,yyjson_arr_get(f(records,"events"),i),e);
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(binding,"source_artifacts"));i++)st=artifact(h,yyjson_arr_get(f(binding,"source_artifacts"),i),e);
    return st;
}
static BcStatus line_binding(Historical *h,yyjson_val *binding,yyjson_val *snapshot,yyjson_val *base,yyjson_val *outer,BcError *e){
    BcJson projection={0};BcStatus st=bc_declared_maintenance_project(h->a,h->schemas,binding,base,NULL,NULL,&projection,e);
    yyjson_val *p=yyjson_doc_get_root(projection.doc),*flow=f(p,"flow"),*source_snapshot=f(outer,"base_calculation_snapshot")?f(outer,"base_calculation_snapshot"):snapshot,*line=NULL;size_t count=0;
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(source_snapshot,"lines"));i++){yyjson_val *v=yyjson_arr_get(f(source_snapshot,"lines"),i);if(eq(f(v,"physical_flow_id"),f(flow,"id"))){line=v;count++;}}
    if(st==BC_OK&&(count!=1||!eq(f(line,"factor_observation_id"),f(f(f(binding,"selection"),"impact_revision"),"id"))||!eq(f(line,"event_id"),f(flow,"event_id"))||!eq(f(line,"activity"),f(flow,"activity"))||!yyjson_equals_str(f(line,"reporting_module_id"),"B2")))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_LINE_MISMATCH");
    if(st==BC_OK&&f(outer,"base_calculation_snapshot")){
        size_t selected=0,transferred=0;yyjson_val *keys=f(f(outer,"calculation_plan"),"base_line_keys");
        for(size_t i=0;i<yyjson_arr_size(keys);i++)if(eq(yyjson_arr_get(keys,i),f(line,"stable_line_key")))selected++;
        for(size_t i=0;i<yyjson_arr_size(f(snapshot,"lines"));i++)if(eq(f(yyjson_arr_get(f(snapshot,"lines"),i),"source_base_line_key"),f(line,"stable_line_key")))transferred++;
        if(selected>1||transferred!=selected)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_TRANSFER_MISMATCH");
    }
    bc_json_free(&projection);
    return st;
}
BcStatus bc_declared_maintenance_sources_captured_validate(PGconn *connection,BcAllocator *a,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *ws,const char *project,yyjson_val *capture,yyjson_val *snapshot,yyjson_val *index,BcError *e){
    yyjson_val *outer=f(snapshot,"input_bundle"),*base=base_of(outer);bool required=bc_declared_maintenance_capture_required(base);
    if(!required)return !capture||yyjson_is_null(capture)?BC_OK:fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_UNEXPECTED");
    if(!capture||yyjson_is_null(capture))return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_REQUIRED");
    Historical h={connection,a,schemas,fs,ws,project};BcStatus st=bc_schema_validate(schemas,"maintenance_rt","Capture",capture,e);
    if(st==BC_OK&&(strcmp(ws,s(capture,"workspace_id"))||strcmp(project,s(capture,"project_id"))||
        strcmp(ws,s(index,"workspace_id"))||strcmp(project,s(index,"project_id"))||
        !eq(f(capture,"id"),f(snapshot,"id"))||!eq(f(index,"id"),f(snapshot,"id"))||
        !eq(f(index,"result_hash"),f(snapshot,"result_hash"))||!eq(f(index,"input_hash"),f(outer,"input_hash"))||
        !eq(f(index,"job_id"),f(f(snapshot,"publication_guard"),"job_id"))||
        !eq(f(index,"assessment_revision_ref"),f(snapshot,"assessment_revision_ref"))||
        !eq(f(f(index,"scenario_revision"),"id"),f(f(outer,"scenario_revision"),"id"))||
        !eq(f(f(index,"scenario_revision"),"content_hash"),f(f(outer,"scenario_revision"),"content_hash"))||
        !eq(f(capture,"input_hash"),f(base,"input_hash"))||!yyjson_arr_size(f(capture,"binding_revisions"))))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_SNAPSHOT_PIN");
    if(st==BC_OK)st=original(&h,"base","DeclaredMaintenanceCapture",capture,s(capture,"content_hash"),e);
    const char *ns=f(outer,"base_bundle")?"whole_life":"base",*kind=f(outer,"base_bundle")?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex";char index_hash[65];
    if(st==BC_OK)st=bc_canonical_digest(a,!strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,index,"record",index_hash,e);
    BcRecordRef owner={ns,kind,s(index,"id"),index_hash,"record"},receipt={"base","DeclaredMaintenanceCapture",s(capture,"id"),s(capture,"content_hash"),"record"};
    if(st==BC_OK)st=original(&h,ns,kind,index,index_hash,e);
    if(st==BC_OK)st=edge(connection,ws,project,&owner,"maintenance_source_capture",&receipt,e);
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *array=doc?yyjson_mut_arr(doc):NULL;if(doc)yyjson_mut_doc_set_root(doc,array);if(st==BC_OK&&!array)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(capture,"binding_revisions"));i++){
        yyjson_val *ref=yyjson_arr_get(f(capture,"binding_revisions"),i);BcJson binding={0};st=get(connection,a,schemas,ws,project,"base","DeclaredMaintenanceBinding",s(ref,"id"),s(ref,"content_hash"),&binding,e);
        BcRecordRef target={"base","DeclaredMaintenanceBinding",s(ref,"id"),s(ref,"content_hash"),"record"};
        if(st==BC_OK)st=edge(connection,ws,project,&receipt,"source",&target,e);
        if(st==BC_OK)st=binding_originals(&h,yyjson_doc_get_root(binding.doc),e);
        if(st==BC_OK)st=line_binding(&h,yyjson_doc_get_root(binding.doc),snapshot,base,outer,e);
        if(st==BC_OK&&!yyjson_mut_arr_append(array,yyjson_val_mut_copy(doc,yyjson_doc_get_root(binding.doc))))st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
        bc_json_free(&binding);
    }
    BcJson bindings={0};if(st==BC_OK)st=freeze(a,doc,&bindings,e);
    if(st==BC_OK)st=bc_declared_maintenance_gate_bundle(a,schemas,yyjson_doc_get_root(bindings.doc),base,NULL,NULL,e);
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(capture,"current_heads"));i++){
        yyjson_val *head=yyjson_arr_get(f(capture,"current_heads"),i),*ref=f(head,"revision");BcJson record={0};st=get(connection,a,schemas,ws,project,s(head,"namespace"),s(head,"kind"),s(ref,"id"),s(ref,"content_hash"),&record,e);bc_json_free(&record);
    }
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(capture,"source_artifacts"));i++)st=artifact(&h,yyjson_arr_get(f(capture,"source_artifacts"),i),e);
    if(st==BC_OK&&f(outer,"base_calculation_snapshot")){
        yyjson_val *source=f(outer,"base_calculation_snapshot");PGresult *r=NULL;
        st=sql(connection,"SELECT index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND snapshot_id=$3::uuid AND result_hash=$4",4,(const char *[]){ws,project,s(source,"id"),s(source,"result_hash")},&r,e);
        if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_BASE_SNAPSHOT_PIN");
        if(st==BC_OK){BcRecordRef source_owner={"base","CalculationSnapshotIndex",s(source,"id"),PQgetvalue(r,0,0),"record"};PGresult *edges=NULL;
            st=sql(connection,"SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' AND source_kind='CalculationSnapshotIndex' AND source_id=$3::uuid AND source_hash=$4 AND relation='maintenance_source_capture' AND target_namespace='base' AND target_kind='DeclaredMaintenanceCapture'",4,(const char *[]){ws,project,source_owner.id,source_owner.hash},&edges,e);
            if(st==BC_OK&&PQntuples(edges)!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_BASE_CAPTURE_REQUIRED");
            BcJson old={0};if(st==BC_OK)st=get(connection,a,schemas,ws,project,"base","DeclaredMaintenanceCapture",PQgetvalue(edges,0,0),PQgetvalue(edges,0,1),&old,e);
            if(st==BC_OK&&(!eq(f(yyjson_doc_get_root(old.doc),"binding_revisions"),f(capture,"binding_revisions"))||!eq(f(yyjson_doc_get_root(old.doc),"input_hash"),f(base,"input_hash"))))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_BASE_CAPTURE_CHANGED");
            bc_json_free(&old);PQclear(edges);
        }PQclear(r);
    }
    bc_json_free(&bindings);yyjson_mut_doc_free(doc);
    return st;
}
BcStatus bc_declared_maintenance_sources_read(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,yyjson_val *snapshot,yyjson_val *index,BcJson *out,BcError *e){
    *out=(BcJson){0};yyjson_val *outer=f(snapshot,"input_bundle"),*base=base_of(outer);if(!bc_declared_maintenance_capture_required(base))return BC_OK;
    bool ext=f(outer,"base_bundle")!=NULL,found=false;BcRecordRef owner={ext?"whole_life":"base",ext?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex",s(index,"id"),s(index,"content_hash"),"record"};
    BcStatus st=bc_declared_maintenance_capture_read(store,schemas,fs,s(base,"project_id"),&owner,out,&found,e);
    if(st==BC_OK&&!found)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_REQUIRED");
    if(st==BC_OK)st=bc_declared_maintenance_sources_captured_validate(store->connection,store->allocator,schemas,fs,store->workspace,s(base,"project_id"),yyjson_doc_get_root(out->doc),snapshot,index,e);
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
BcStatus bc_declared_maintenance_sources_snapshot_guard(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,BcError *e){
    PGresult *r=NULL;BcStatus st=sql(store->connection,"SELECT namespace,project_id::text,artifact_sha256,artifact_length::text,index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND snapshot_id=$2::uuid LIMIT 2",2,(const char *[]){store->workspace,id},&r,e);
    if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_SNAPSHOT_PIN");
    char project[37]={0},hash[65]={0},index_hash[65]={0};const char *ns="base";uint64_t length=0;
    if(st==BC_OK){
        if(!strcmp(PQgetvalue(r,0,0),"base"))ns="base";
        else if(!strcmp(PQgetvalue(r,0,0),"whole_life_inputs_0_3"))ns="whole_life";
        else st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_SNAPSHOT_NAMESPACE");
        (void)snprintf(project,sizeof(project),"%s",PQgetvalue(r,0,1));(void)snprintf(hash,sizeof(hash),"%s",PQgetvalue(r,0,2));(void)snprintf(index_hash,sizeof(index_hash),"%s",PQgetvalue(r,0,4));char *end=NULL;errno=0;unsigned long long n=strtoull(PQgetvalue(r,0,3),&end,10);if(errno||!end||*end||!n||n>BC_CALCULATION_PRIVATE_CANONICAL_BYTES)st=fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_SNAPSHOT_SIZE");else length=(uint64_t)n;
    }PQclear(r);
    const char *kind=!strcmp(ns,"whole_life")?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex";
    BcJson index={0};if(st==BC_OK)st=get(store->connection,store->allocator,schemas,store->workspace,project,ns,kind,id,index_hash,&index,e);
    /* Only actual immutable, hash-verified source-profile records attached to
     * the exact BASE input Scenario prove a cheap legacy path. Missing/unknown
     * provenance falls through to frozen bytes; job metadata is not authority. */
    char base_id[37],base_index_hash[65];
    (void)snprintf(base_id,sizeof(base_id),"%s",id);(void)snprintf(base_index_hash,sizeof(base_index_hash),"%s",index_hash);
    bool inherited_known=!strcmp(ns,"base");BcJson inherited={0},extension_scenario={0};
    if(st==BC_OK&&!strcmp(ns,"whole_life")){
        yyjson_val *idx=yyjson_doc_get_root(index.doc),*scenario_ref=f(idx,"scenario_revision");
        st=get(store->connection,store->allocator,schemas,store->workspace,project,"whole_life","ExtensionScenarioRevision",s(scenario_ref,"id"),s(scenario_ref,"content_hash"),&extension_scenario,e);
        yyjson_val *base_pin=f(f(yyjson_doc_get_root(extension_scenario.doc),"state"),"base_pin");PGresult *sources=NULL;
        if(st==BC_OK)st=sql(store->connection,
            "SELECT b.snapshot_id::text,b.index_hash,b.result_hash FROM carbon.whole_life_inputs i JOIN carbon.calculation_snapshots b ON(b.workspace_id,b.project_id,b.snapshot_id,b.result_hash)=(i.workspace_id,i.project_id,i.base_snapshot_id,i.base_result_hash) WHERE i.workspace_id=$1::uuid AND i.project_id=$2::uuid AND i.input_hash=$3 AND i.scenario_revision_id=$4::uuid AND i.scenario_hash=$5 AND i.purpose='calculation_input' AND b.namespace='base' AND b.input_hash=$6 LIMIT 2",6,
            (const char *[]){store->workspace,project,s(idx,"input_hash"),s(scenario_ref,"id"),s(scenario_ref,"content_hash"),s(base_pin,"base_input_hash")},&sources,e);
        if(st==BC_OK&&PQntuples(sources)==1){
            (void)snprintf(base_id,sizeof(base_id),"%s",PQgetvalue(sources,0,0));(void)snprintf(base_index_hash,sizeof(base_index_hash),"%s",PQgetvalue(sources,0,1));
            st=get(store->connection,store->allocator,schemas,store->workspace,project,"base","CalculationSnapshotIndex",base_id,base_index_hash,&inherited,e);
            yyjson_val *actual=yyjson_doc_get_root(inherited.doc);
            if(st==BC_OK&&(!eq(f(actual,"scenario_revision"),f(base_pin,"scenario_revision_ref"))||
                !eq(f(actual,"input_hash"),f(base_pin,"base_input_hash"))||strcmp(s(actual,"result_hash"),PQgetvalue(sources,0,2))))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_BASE_SNAPSHOT_PIN");
            if(st==BC_OK)inherited_known=true;
        }
        PQclear(sources);
    }
    PGresult *profiles=NULL;if(st==BC_OK&&inherited_known)st=sql(store->connection,
        "SELECT p.raw_bytes,p.id::text,p.content_hash FROM carbon.record_edges si JOIN carbon.record_edges sp ON(sp.workspace_id,sp.project_id,sp.source_namespace,sp.source_kind,sp.source_id,sp.source_hash)=(si.workspace_id,si.project_id,si.target_namespace,si.target_kind,si.target_id,si.target_hash) JOIN carbon.records p ON(p.workspace_id,p.project_id,p.namespace,p.kind,p.id,p.content_hash)=(sp.workspace_id,sp.project_id,sp.target_namespace,sp.target_kind,sp.target_id,sp.target_hash) WHERE si.workspace_id=$1::uuid AND si.project_id=$2::uuid AND si.source_namespace='base' AND si.source_kind='CalculationSnapshotIndex' AND si.source_id=$3::uuid AND si.source_hash=$4 AND si.relation='input_scenario' AND si.target_namespace='base' AND si.target_kind='ScenarioRevision' AND sp.target_namespace='base' AND sp.target_kind='MethodologyProfileRevision' AND octet_length(p.raw_bytes)<=4194304 LIMIT 65",4,(const char *[]){store->workspace,project,base_id,base_index_hash},&profiles,e);
    bool legacy=st==BC_OK&&profiles&&PQntuples(profiles)>0&&PQntuples(profiles)<65;
    for(int i=0;st==BC_OK&&legacy&&i<PQntuples(profiles);i++){
        BcJson profile={0};st=get(store->connection,store->allocator,schemas,store->workspace,project,"base","MethodologyProfileRevision",PQgetvalue(profiles,i,1),PQgetvalue(profiles,i,2),&profile,e);
        yyjson_val *rules=f(yyjson_doc_get_root(profile.doc),"rules");for(size_t j=0;j<yyjson_arr_size(rules);j++)if(yyjson_equals_str(f(yyjson_arr_get(rules,j),"strategy_id"),BC_DECLARED_MAINTENANCE_STRATEGY))legacy=false;bc_json_free(&profile);
    }PQclear(profiles);bc_json_free(&inherited);bc_json_free(&extension_scenario);
    if(st==BC_OK&&legacy){bc_json_free(&index);return BC_OK;}
    BcArtifact artifact={.byte_length=length};(void)snprintf(artifact.sha256,sizeof(artifact.sha256),"%s",hash);int fd=-1;
    if(st==BC_OK)st=bc_artifact_open_verified(fs,&artifact,&fd,e);
    char *raw=st==BC_OK?bc_alloc(store->allocator,(size_t)length+1):NULL;if(st==BC_OK&&!raw)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    size_t got=0;while(st==BC_OK&&got<(size_t)length){ssize_t n=pread(fd,raw+got,(size_t)length-got,(off_t)got);if(n<0&&errno==EINTR)continue;if(n<=0)st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_SNAPSHOT_READ");else got+=(size_t)n;}if(fd>=0)(void)close(fd);
    BcJson snapshot={0},capture={0};if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,raw,(size_t)length,&snapshot,e);bc_free(store->allocator,raw);
    if(st==BC_OK)st=bc_declared_maintenance_sources_read(store,schemas,fs,yyjson_doc_get_root(snapshot.doc),yyjson_doc_get_root(index.doc),&capture,e);
    bc_json_free(&snapshot);bc_json_free(&capture);bc_json_free(&index);
    return st;
}
