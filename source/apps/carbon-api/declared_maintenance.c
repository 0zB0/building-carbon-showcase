#include "declared_maintenance.h"
#include "scenario_store.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {yyjson_mut_doc *doc;BcStatus status;BcError *error;} Author;
static yyjson_val *f(yyjson_val *v,const char *k){return yyjson_obj_get(v,k);}
static const char *s(yyjson_val *v,const char *k){const char *p=yyjson_get_str(f(v,k));return p?p:"";}
static bool eq(yyjson_val *a,yyjson_val *b){return a&&b&&bc_json_equal(a,b);}
static void put(Author *a,yyjson_mut_val *v,const char *key,yyjson_mut_val *value){
    if(a->status==BC_OK&&(!value||!yyjson_mut_obj_add_val(a->doc,v,key,value)))a->status=bc_api_error(a->error,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
}
static void copy(Author *a,yyjson_mut_val *v,const char *key,yyjson_val *value){if(a->status==BC_OK)put(a,v,key,value?yyjson_val_mut_copy(a->doc,value):yyjson_mut_null(a->doc));}
static void text(Author *a,yyjson_mut_val *v,const char *key,const char *value){if(a->status==BC_OK)put(a,v,key,yyjson_mut_strcpy(a->doc,value));}
static void append(Author *a,yyjson_mut_val *v,yyjson_mut_val *value){if(a->status==BC_OK&&(!value||!yyjson_mut_arr_append(v,value)))a->status=bc_api_error(a->error,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");}
static yyjson_mut_val *pin(Author *a,yyjson_val *v){yyjson_mut_val *out=yyjson_mut_obj(a->doc);copy(a,out,"id",f(v,"id"));copy(a,out,"content_hash",f(v,"content_hash"));return out;}
static BcStatus freeze(yyjson_mut_doc *doc,BcJson *out,BcError *e){BcString raw={0};BcStatus st=bc_api_serialize(doc,&raw,e);if(st==BC_OK)st=bc_json_parse(&bc_system_allocator,raw.data,raw.len,NULL,out,e);bc_string_free(&raw);return st;}
static BcStatus exact(BcStore *store,BcSchemaRegistry *schemas,const char *project,const char *ns,const char *kind,yyjson_val *ref,BcJson *out,BcError *e){
    BcString raw={0};BcRecordRef wanted={ns,kind,s(ref,"id"),s(ref,"content_hash"),"record"};BcStatus st=bc_store_record_get(store,project,&wanted,&raw,e);
    if(st==BC_OK)st=bc_json_parse(store->allocator,raw.data,raw.len,NULL,out,e);
    bc_string_free(&raw);yyjson_val *v=yyjson_doc_get_root(out->doc);char hash[65];
    const char *family=!strcmp(kind,"InputAcceptanceReview")?"whole_life_rt":ns;
    if(st==BC_OK)st=bc_schema_validate(schemas,family,kind,v,e);
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,!strcmp(ns,"whole_life")?BC_CANONICAL_WHOLE_LIFE:BC_CANONICAL_BASE,v,"record",hash,e);
    if(st==BC_OK&&(strcmp(hash,s(ref,"content_hash"))||strcmp(s(v,"id"),s(ref,"id"))))st=bc_api_error(e,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_PIN");
    return st;
}
static void head(Author *a,BcStore *store,const char *project,yyjson_mut_val *heads,const char *ns,const char *kind,yyjson_val *ref){
    if(a->status!=BC_OK)return;
    PGresult *r=NULL;
    a->status=bc_api_db_query(store,"SELECT slot_kind,slot_id::text FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$3 AND record_kind=$4 AND record_id=$5::uuid AND content_hash=$6 ORDER BY slot_kind,slot_id LIMIT 3 FOR SHARE",6,
        (const char *[]){store->workspace,project,ns,kind,s(ref,"id"),s(ref,"content_hash")},&r,a->error);
    if(a->status==BC_OK&&PQntuples(r)!=1)a->status=bc_api_error(a->error,BC_CONFLICT,"MAINTENANCE_SOURCE_CAPTURE_CHANGED");
    if(a->status==BC_OK){yyjson_mut_val *v=yyjson_mut_obj(a->doc);text(a,v,"namespace",ns);text(a,v,"kind",kind);text(a,v,"slot_kind",PQgetvalue(r,0,0));text(a,v,"slot_id",PQgetvalue(r,0,1));put(a,v,"revision",pin(a,ref));append(a,heads,v);}
    PQclear(r);
}
static yyjson_val *row(Author *a,yyjson_val *rows,const char *key,yyjson_val *value){
    yyjson_val *found=NULL;
    for(size_t i=0;a->status==BC_OK&&i<yyjson_arr_size(rows);i++)if(eq(f(yyjson_arr_get(rows,i),key),value)){
        if(found)a->status=bc_api_error(a->error,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_AMBIGUOUS");
        found=yyjson_arr_get(rows,i);
    }
    if(a->status==BC_OK&&!found)a->status=bc_api_error(a->error,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_MISSING");
    return found;
}
static yyjson_mut_val *envelope(Author *a,BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *selection,yyjson_mut_val *heads){
    if(!selection||yyjson_is_null(selection))return yyjson_mut_null(a->doc);
    BcJson value={0},resource={0},review={0};yyjson_val *review_ref=f(selection,"acceptance_revision");
    if(a->status==BC_OK)a->status=exact(store,schemas,project,"whole_life",s(selection,"definition"),f(selection,"revision"),&value,a->error);
    if(a->status==BC_OK)a->status=exact(store,schemas,project,"whole_life","ExtensionResourceRevision",f(selection,"resource_revision"),&resource,a->error);
    if(a->status==BC_OK)a->status=exact(store,schemas,project,"whole_life",s(review_ref,"kind"),f(review_ref,"revision"),&review,a->error);
    const char *kind=s(selection,"definition"),*array=!strcmp(kind,"DeclaredEventAggregation")?"declared_aggregations":!strcmp(kind,"EquipmentInstance")?"equipment":!strcmp(kind,"LifecycleEventExtension")?"events":"factors";
    yyjson_val *members=f(f(yyjson_doc_get_root(resource.doc),"payload"),array),*member=NULL;
    for(size_t i=0;a->status==BC_OK&&i<yyjson_arr_size(members);i++){
        yyjson_val *candidate=yyjson_arr_get(members,i);
        if(!strcmp(s(candidate,"id"),s(f(selection,"revision"),"id"))){
            if(member)a->status=bc_api_error(a->error,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_AMBIGUOUS");
            member=candidate;
        }
    }
    char member_hash[65];
    if(a->status==BC_OK&&!member)a->status=bc_api_error(a->error,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_MEMBERSHIP");
    if(a->status==BC_OK)a->status=bc_canonical_digest(store->allocator,BC_CANONICAL_WHOLE_LIFE,member,"record",member_hash,a->error);
    if(a->status==BC_OK&&strcmp(member_hash,s(f(selection,"revision"),"content_hash")))a->status=bc_api_error(a->error,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_MEMBERSHIP");
    head(a,store,project,heads,"whole_life","ExtensionResourceRevision",f(selection,"resource_revision"));
    head(a,store,project,heads,"whole_life",s(review_ref,"kind"),f(review_ref,"revision"));
    yyjson_mut_val *out=yyjson_mut_obj(a->doc);copy(a,out,"selection",selection);copy(a,out,"value",yyjson_doc_get_root(value.doc));copy(a,out,"acceptance",yyjson_doc_get_root(review.doc));
    bc_json_free(&value);bc_json_free(&resource);bc_json_free(&review);return out;
}
static BcStatus details(BcStore *store,BcSchemaRegistry *schemas,yyjson_val *binding,unsigned status,BcApiResponse *out,BcError *e){
    BcJson projection={0};BcStatus st=bc_declared_maintenance_project(store->allocator,schemas,binding,NULL,NULL,NULL,&projection,e);
    Author a={.doc=yyjson_mut_doc_new(NULL),.status=st,.error=e};yyjson_mut_val *v=a.doc?yyjson_mut_obj(a.doc):NULL;
    if(a.doc)yyjson_mut_doc_set_root(a.doc,v);else a.status=bc_api_error(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    copy(&a,v,"binding",binding);copy(&a,v,"projection",yyjson_doc_get_root(projection.doc));
    text(&a,v,"message","Opaque period total booked once at the last covered maintenance event; no annual emission distribution.");
    BcJson response={0};if(a.status==BC_OK)a.status=freeze(a.doc,&response,e);
    if(a.status==BC_OK)a.status=bc_api_json_response_for(schemas,"maintenance_rt","BindingDetails",&response,status,out,e);
    if(a.status==BC_OK){(void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",s(binding,"project_id"));(void)snprintf(out->etag,sizeof(out->etag),"\"%s\"",s(binding,"content_hash"));(void)snprintf(out->location,sizeof(out->location),"/api/v1/runtime/maintenance/0.1.0/bindings/%s",s(binding,"id"));}
    bc_json_free(&response);bc_json_free(&projection);yyjson_mut_doc_free(a.doc);return a.status;
}
static BcStatus replay_access(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const char *project,BcApiResponse *out,BcError *e){
    BcJson response={0};BcStatus st=bc_json_parse(store->allocator,out->body.data,out->body.len,NULL,&response,e);
    yyjson_val *binding=f(yyjson_doc_get_root(response.doc),"binding");BcRecordRef ref={"base","DeclaredMaintenanceBinding",s(binding,"id"),s(binding,"content_hash"),"record"};BcJson actual={0};
    if(st==BC_OK)st=bc_declared_maintenance_binding_read(store,schemas,cfg->artifacts,project,&ref,false,&actual,e);
    if(st==BC_OK)st=bc_api_scenario_record_access(store,project,&ref,e);
    char digest[65];if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,binding,"record",digest,e);
    if(st==BC_OK&&strcmp(digest,s(yyjson_doc_get_root(actual.doc),"content_hash")))st=bc_api_error(e,BC_STORAGE_FAILURE,"MAINTENANCE_RECORD_INTEGRITY");
    if(st==BC_OK){(void)snprintf(out->etag,sizeof(out->etag),"\"%s\"",s(binding,"content_hash"));(void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);}
    bc_json_free(&actual);bc_json_free(&response);return st;
}
BcStatus bc_api_declared_maintenance_binding_write(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *project,yyjson_val *body,BcApiResponse *out,BcError *e){
    if(!cfg||!cfg->artifacts||!bc_api_identifier(project)||req->query_count)return bc_api_error(e,BC_INVALID_INPUT,"MAINTENANCE_ARGUMENT");
    BcStatus st=bc_store_require_role(store,BC_ROLE_EDITOR,e);if(st==BC_OK)st=bc_store_require_role(store,BC_ROLE_REVIEWER,e);
    if(st==BC_OK)st=bc_schema_validate(schemas,"maintenance_rt","BindingWrite",body,e);
    bool repeated=false;char request_hash[65];if(st==BC_OK)st=bc_api_replay(store,req,"writeDeclaredMaintenanceBinding",project,body,request_hash,&repeated,out,e);
    if(st==BC_OK&&repeated)return replay_access(cfg,store,schemas,project,out,e);
    BcJson current={0},baseline={0},baseline_project={0},descriptor={0},resource={0},binding={0};BcDomainGraph graph={0};BcStoredScenarioSources sources={0};
    if(st==BC_OK)st=bc_api_project_guard(store,req,project,true,&current,e);
    yyjson_val *selection=f(body,"selection"),*baseline_ref=f(selection,"base_scenario_revision");
    if(st==BC_OK)st=exact(store,schemas,project,"base","ScenarioRevision",baseline_ref,&baseline,e);
    PGresult *r=NULL;if(st==BC_OK)st=bc_api_db_query(store,"SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND slot_kind='scenario' AND record_kind='ScenarioRevision' AND record_id=$3::uuid AND content_hash=$4 FOR SHARE",4,(const char *[]){store->workspace,project,s(baseline_ref,"id"),s(baseline_ref,"content_hash")},&r,e);
    if(st==BC_OK&&PQntuples(r)!=1)st=bc_api_error(e,BC_CONFLICT,"MAINTENANCE_BASELINE_NOT_CURRENT");
    PQclear(r);
    BcRecordRef source_ref={"base","ScenarioRevision",s(baseline_ref,"id"),s(baseline_ref,"content_hash"),"record"};
    if(st==BC_OK)st=bc_api_scenario_record_access(store,project,&source_ref,e);
    /* EXT source authoring can advance Project without changing this exact
     * BASE scenario. Its dependency nodes still bind its original Project.
     * Keep that witness for describe; current remains the lock/CAS authority. */
    if(st==BC_OK)st=exact(store,schemas,project,"base","Project",f(yyjson_doc_get_root(baseline.doc),"base_project_revision"),&baseline_project,e);
    if(st==BC_OK)st=bc_domain_graph_load_revision(store,schemas,project,yyjson_doc_get_root(current.doc),&source_ref,&graph,e);
    if(st==BC_OK)st=bc_api_scenario_sources(cfg,&graph,yyjson_doc_get_root(baseline_project.doc),yyjson_doc_get_root(baseline.doc),&sources,e);
    BcScenarioMetadata metadata={s(baseline_ref,"id"),s(yyjson_doc_get_root(baseline.doc),"created_at"),store->subject,"carbon-c17-maintenance-source-v1"};
    if(st==BC_OK)st=bc_scenario_describe_base(store->allocator,schemas,&sources.sources,&metadata,NULL,&descriptor,e);
    Author a={.doc=yyjson_mut_doc_new(NULL),.status=st,.error=e};yyjson_mut_val *root=a.doc?yyjson_mut_obj(a.doc):NULL,*base=a.doc?yyjson_mut_obj(a.doc):NULL,*heads=a.doc?yyjson_mut_arr(a.doc):NULL,*artifacts=a.doc?yyjson_mut_arr(a.doc):NULL,*records=a.doc?yyjson_mut_obj(a.doc):NULL;
    if(a.doc)yyjson_mut_doc_set_root(a.doc,root);
    if(!root||!base||!heads||!artifacts||!records)a.status=bc_api_error(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    put(&a,root,"base_context",base);put(&a,root,"source_records",records);put(&a,root,"current_heads",heads);put(&a,root,"source_artifacts",artifacts);copy(&a,root,"selection",selection);
    put(&a,records,"aggregate",envelope(&a,store,schemas,project,f(selection,"aggregate"),heads));
    put(&a,records,"equipment",envelope(&a,store,schemas,project,f(selection,"equipment"),heads));
    put(&a,records,"source_factor",envelope(&a,store,schemas,project,f(selection,"source_factor"),heads));
    yyjson_mut_val *events=a.doc?yyjson_mut_arr(a.doc):NULL;put(&a,records,"events",events);
    for(size_t i=0;a.status==BC_OK&&i<yyjson_arr_size(f(selection,"events"));i++)append(&a,events,envelope(&a,store,schemas,project,yyjson_arr_get(f(selection,"events"),i),heads));
    yyjson_val *selected=yyjson_doc_get_root(descriptor.doc);
    const char *array_names[]={"material_uses","quantity_observations","product_revisions","mapping_decisions","factor_observations","declaration_revisions"};
    const char *pin_keys[]={"material_use_revision","quantity_revision","product_revision","mapping_revision","impact_revision","declaration_revision"};
    for(size_t i=0;a.status==BC_OK&&i<6;i++){
        yyjson_val *ref=f(selection,pin_keys[i]),*value=row(&a,f(selected,array_names[i]),"id",f(ref,"id"));
        if(a.status==BC_OK&&!eq(f(value,"content_hash"),f(ref,"content_hash")))a.status=bc_api_error(e,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_PIN");
        yyjson_mut_val *values=yyjson_mut_arr(a.doc);append(&a,values,a.status==BC_OK?yyjson_val_mut_copy(a.doc,value):NULL);put(&a,base,array_names[i],values);
    }
    head(&a,store,project,heads,"base","MappingDecision",f(selection,"mapping_revision"));
    yyjson_mut_val *qs=yyjson_mut_arr(a.doc);yyjson_val *quantity_selection=row(&a,f(selected,"quantity_selections"),"material_use_id",f(f(selection,"material_use_revision"),"id"));
    if(a.status==BC_OK&&!eq(f(quantity_selection,"quantity_observation_id"),f(f(selection,"quantity_revision"),"id")))a.status=bc_api_error(e,BC_INVALID_INPUT,"MAINTENANCE_PHYSICAL_IDENTITY");
    append(&a,qs,a.status==BC_OK?yyjson_val_mut_copy(a.doc,quantity_selection):NULL);put(&a,base,"quantity_selections",qs);
    yyjson_mut_val *evidence=yyjson_mut_arr(a.doc),*reviews=yyjson_mut_arr(a.doc),*descriptors=yyjson_mut_arr(a.doc);put(&a,base,"evidence",evidence);put(&a,base,"review_decisions",reviews);put(&a,base,"source_artifacts",descriptors);
    for(size_t i=0;a.status==BC_OK&&i<yyjson_arr_size(f(selected,"evidence"));i++){
        yyjson_val *value=yyjson_arr_get(f(selected,"evidence"),i);append(&a,evidence,yyjson_val_mut_copy(a.doc,value));
        PGresult *artifact=NULL;a.status=bc_api_db_query(store,"SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4 FOR SHARE",4,(const char *[]){store->workspace,project,s(value,"source_document_id"),s(value,"source_content_hash")},&artifact,e);
        if(a.status==BC_OK&&PQntuples(artifact)!=1)a.status=bc_api_error(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
        if(a.status==BC_OK){yyjson_mut_val *v=yyjson_mut_obj(a.doc),*desc=yyjson_mut_obj(a.doc);text(&a,v,"artifact_id",s(value,"source_document_id"));text(&a,v,"sha256",s(value,"source_content_hash"));char *end=NULL;unsigned long long length=strtoull(PQgetvalue(artifact,0,0),&end,10);if(!end||*end||!length||length>16777216u)a.status=bc_api_error(e,BC_RESOURCE_LIMIT,"MAINTENANCE_SOURCE_SIZE");put(&a,v,"byte_length",yyjson_mut_uint(a.doc,(uint64_t)length));append(&a,artifacts,v);
            text(&a,desc,"artifact_id",s(value,"source_document_id"));text(&a,desc,"content_hash",s(value,"source_content_hash"));text(&a,desc,"media_type",PQgetvalue(artifact,0,1));text(&a,desc,"redistribution",PQgetvalue(artifact,0,2));append(&a,descriptors,desc);}
        PQclear(artifact);
    }
    /* Keep exact current review receipts. Dependency recipes are checked by the
     * ordinary source factory again before any numerical preview/publication. */
    for(size_t i=0;a.status==BC_OK&&i<yyjson_arr_size(f(selected,"review_decisions"));i++){
        yyjson_val *review=yyjson_arr_get(f(selected,"review_decisions"),i);append(&a,reviews,yyjson_val_mut_copy(a.doc,review));char hash[65];a.status=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,review,"record",hash,e);
        yyjson_mut_val *p=yyjson_mut_obj(a.doc);copy(&a,p,"id",f(review,"id"));text(&a,p,"content_hash",hash);
        if(a.status==BC_OK){yyjson_doc *pin_doc=yyjson_mut_val_imut_copy(p,NULL);if(!pin_doc)a.status=bc_api_error(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");else head(&a,store,project,heads,"base","ReviewDecision",yyjson_doc_get_root(pin_doc));yyjson_doc_free(pin_doc);}
    }
    copy(&a,base,"methodology_profile",f(selected,"methodology_profile"));
    yyjson_val *assessment=NULL,*assessment_resource=NULL;
    for(size_t i=0;a.status==BC_OK&&i<yyjson_arr_size(f(selected,"resource_revisions"));i++)if(!strcmp(s(yyjson_arr_get(f(selected,"resource_revisions"),i),"resource_type"),"assessment_scope"))assessment=f(yyjson_arr_get(f(selected,"resource_revisions"),i),"payload");
    for(size_t i=0;a.status==BC_OK&&i<yyjson_arr_size(f(selected,"resource_revisions"));i++)if(!strcmp(s(yyjson_arr_get(f(selected,"resource_revisions"),i),"resource_type"),"assessment_scope"))assessment_resource=yyjson_arr_get(f(selected,"resource_revisions"),i);
    if(a.status==BC_OK&&!assessment)a.status=bc_api_error(e,BC_INVALID_INPUT,"MAINTENANCE_SCOPE_MISSING");
    copy(&a,base,"assessment_scope",assessment);
    BcApiResponse authored={0};BcApiRequest delegated=*req;delegated.method="PUT";
    if(a.status==BC_OK)a.status=bc_api_project_resource_with_config(cfg,store,schemas,&delegated,project,"lifecycle_plan",f(body,"resource_write"),&authored,e);
    if(a.status==BC_OK)a.status=bc_json_parse(store->allocator,authored.body.data,authored.body.len,NULL,&resource,e);
    bc_api_response_free(&authored);bc_json_free(&current);
    if(a.status==BC_OK)a.status=bc_api_get_project(store,project,&current,e);
    yyjson_val *new_resource=yyjson_doc_get_root(resource.doc),*new_project=yyjson_doc_get_root(current.doc),*plan=f(new_resource,"payload");
    copy(&a,base,"project_revision",new_project);copy(&a,base,"lifecycle_plan",plan);yyjson_mut_val *resources=yyjson_mut_arr(a.doc);append(&a,resources,a.status==BC_OK?yyjson_val_mut_copy(a.doc,new_resource):NULL);append(&a,resources,a.status==BC_OK?yyjson_val_mut_copy(a.doc,assessment_resource):NULL);put(&a,base,"resource_revisions",resources);
    head(&a,store,project,heads,"base","Project",new_project);head(&a,store,project,heads,"base","RevisionedResource",new_resource);
    const char *meta[]={"id","workspace_id","project_id","created_at","created_by"};for(size_t i=0;i<5;i++)copy(&a,root,meta[i],f(new_resource,meta[i]));
    put(&a,root,"lifecycle_resource_revision",pin(&a,new_resource));put(&a,root,"plan_revision",pin(&a,plan));text(&a,root,"temporal_policy",BC_DECLARED_MAINTENANCE_STRATEGY);put(&a,root,"normative",yyjson_mut_false(a.doc));
    BcJson temporary={0};if(a.status==BC_OK)a.status=freeze(a.doc,&temporary,e);char hash[65];if(a.status==BC_OK)a.status=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(temporary.doc),"record",hash,e);if(a.status==BC_OK)text(&a,root,"content_hash",hash);bc_json_free(&temporary);
    if(a.status==BC_OK)a.status=freeze(a.doc,&binding,e);
    if(a.status==BC_OK)a.status=bc_declared_maintenance_binding_publish(store,schemas,cfg->artifacts,project,yyjson_doc_get_root(binding.doc),e);
    if(a.status==BC_OK)a.status=details(store,schemas,yyjson_doc_get_root(binding.doc),201,out,e);
    if(a.status==BC_OK)a.status=bc_store_idempotency_finish(store,"writeDeclaredMaintenanceBinding",project,req->idempotency_key,request_hash,201,(BcStringView){out->body.data,out->body.len},e);
    bc_json_free(&binding);bc_json_free(&resource);bc_json_free(&descriptor);bc_json_free(&baseline_project);bc_json_free(&baseline);bc_json_free(&current);bc_api_scenario_sources_free(&sources);bc_domain_graph_free(&graph);yyjson_mut_doc_free(a.doc);return a.status;
}
BcStatus bc_api_declared_maintenance_binding_get(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *id,BcApiResponse *out,BcError *e){
    if(!cfg||!cfg->artifacts||!bc_api_identifier(id)||req->query_count)return bc_api_error(e,BC_INVALID_INPUT,"MAINTENANCE_ARGUMENT");
    BcJson found={0},binding={0};char project[37]={0};BcStatus st=bc_api_record_lookup(store,"base","DeclaredMaintenanceBinding",id,&found,project,e);
    yyjson_val *v=yyjson_doc_get_root(found.doc);BcRecordRef ref={"base","DeclaredMaintenanceBinding",s(v,"id"),s(v,"content_hash"),"record"};
    if(st==BC_OK)st=bc_api_scenario_record_access(store,project,&ref,e);
    if(st==BC_OK)st=bc_declared_maintenance_binding_read(store,schemas,cfg->artifacts,project,&ref,false,&binding,e);
    if(st==BC_OK)st=details(store,schemas,yyjson_doc_get_root(binding.doc),200,out,e);
    bc_json_free(&found);bc_json_free(&binding);return st;
}
BcStatus bc_api_declared_maintenance_capture(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *bindings,yyjson_val *descriptor,const BcRecordRef *owner,const char *now,BcError *e){
    if(!yyjson_arr_size(bindings))return BC_OK;
    BcDeclaredMaintenanceMetadata meta={owner->id,now,store->subject};BcJson capture={0};
    BcStatus st=bc_declared_maintenance_capture_store(store,schemas,fs,project,bindings,descriptor,&meta,&capture,e);
    if(st==BC_OK)st=bc_declared_maintenance_capture_link(store,project,owner,yyjson_doc_get_root(capture.doc),e);
    bc_json_free(&capture);return st;
}
BcStatus bc_api_declared_maintenance_scenario_capture(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const char *project,const BcScenarioSources *sources,yyjson_val *revision,const BcRecordRef *owner,const char *now,BcError *e){
    if(!yyjson_arr_size(sources->maintenance_bindings))return BC_OK;
    /* Commit has already linked the exact proposed and parent source graphs.
     * Re-read that immutable root so inherited mappings have their real parent
     * revisions. The proposed-only pool is not a complete ancestry witness. */
    BcDomainGraph graph={0};BcStoredScenarioSources selected={0};BcJson descriptor={0};
    BcScenarioMetadata meta={owner->id,now,store->subject,"carbon-c17-maintenance-capture-v1"};
    BcStatus st=bc_domain_graph_load_revision(store,schemas,project,sources->project_revision,owner,&graph,e);
    if(st==BC_OK)st=bc_api_scenario_sources(cfg,&graph,sources->project_revision,revision,&selected,e);
    if(st==BC_OK)st=bc_scenario_describe_base(store->allocator,schemas,&selected.sources,&meta,NULL,&descriptor,e);
    if(st==BC_OK)st=bc_api_declared_maintenance_capture(store,schemas,cfg->artifacts,project,selected.sources.maintenance_bindings,yyjson_doc_get_root(descriptor.doc),owner,now,e);
    bc_json_free(&descriptor);bc_api_scenario_sources_free(&selected);bc_domain_graph_free(&graph);return st;
}
