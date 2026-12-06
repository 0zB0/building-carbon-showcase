#include "ifc_replacement_internal.h"
#include "internal.h"
#include "bc/epd_source_set_store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static yyjson_val *get(yyjson_val *v,const char *key) {return yyjson_obj_get(v,key);}
static bool is(yyjson_val *v,const char *key,const char *value) {return !strcmp(bi_text(v,key),value);}
static const char *value_hash(yyjson_val *v) {return get(v,"content_hash")?bi_text(v,"content_hash"):bi_text(v,"preview_hash");}
static bool pin_equal(yyjson_val *a,yyjson_val *b) {
    return a && b && is(a,"id",bi_text(b,"id")) && is(a,"content_hash",value_hash(b));
}
static BcRecordRef record_ref(const char *family,const char *kind,yyjson_val *v,const char *hash) {
    return (BcRecordRef){family,kind,bi_text(v,"id"),hash?hash:value_hash(v),!strcmp(kind,"ReplacementPreview")?"preview":"record"};
}
static yyjson_mut_val *pin(yyjson_mut_doc *d,yyjson_val *v) {
    yyjson_mut_val *r=yyjson_mut_obj(d);
    return r && bi_copy(d,r,"id",get(v,"id")) && bi_string(d,r,"content_hash",value_hash(v))?r:NULL;
}
static BcStatus permission(BcStore *s,bool write,bool review,BcError *e) {
    if(!s || !s->authorized || !s->in_transaction)return bi_error(e,BC_INVALID_INPUT,"IFC_AUTHORIZATION_REQUIRED");
    BcStatus st=bc_store_require_role(s,write?BC_ROLE_EDITOR:BC_ROLE_READ,e);
    if(st==BC_OK && review)st=bc_store_require_role(s,BC_ROLE_REVIEWER,e);
    if(st==BC_OK && write)s->role=BC_ROLE_EDITOR;
    return st;
}
static BcStatus integrity(BcStore *s,BcSchemaRegistry *schemas,const char *family,const char *kind,
                           yyjson_val *v,const char *hash,bool schema,BcError *e) {
    const char *definition=!strcmp(family,"whole_life") && !strcmp(kind,"RevisionedResource")?"ExtensionResourceRevision":kind;
    BcStatus st=schema?bc_schema_validate_ex(schemas,family,definition,v,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e):BC_OK;
    BcCanonicalProfile canonical=!strcmp(family,"whole_life")?BC_CANONICAL_WHOLE_LIFE:
                                !strcmp(family,"quantity")?BC_CANONICAL_QUANTITY:BC_CANONICAL_BASE;
    const char *projection=!strcmp(kind,"ReplacementPreview")?"preview":"record";char actual[65];
    if(st==BC_OK && !strcmp(family,"quantity"))st=bc_quantity_hash(s->allocator,v,"content_hash",actual,e);
    else if(st==BC_OK)st=bc_canonical_digest_ex(s->allocator,canonical,v,projection,IR_BYTES,actual,e);
    const char *member=!strcmp(kind,"ReplacementPreview")?"preview_hash":"content_hash";
    if(st==BC_OK && (strcmp(actual,hash) || !is(v,"workspace_id",s->workspace) ||
        (strcmp(kind,"ReviewDecision") && !is(v,member,actual))))
        st=bi_error(e,BC_STORAGE_FAILURE,"IFC_REPLACEMENT_RECORD_INTEGRITY");
    return st;
}
static BcStatus exact(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *family,
                       const char *kind,yyjson_val *reference,bool schema,BcJson *out,BcError *e) {
    if(!bi_id(bi_text(reference,"id")) || !bi_hash(bi_text(reference,"content_hash")))return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_REFERENCE");
    BcRecordRef ref={family,kind,bi_text(reference,"id"),bi_text(reference,"content_hash"),"record"};
    BcString bytes={0};BcStatus st=bc_store_record_get(s,project,&ref,&bytes,e);
    if(st==BC_OK)st=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,out,e);
    if(st==BC_OK)st=integrity(s,schemas,family,kind,yyjson_doc_get_root(out->doc),ref.hash,schema,e);
    bc_string_free(&bytes);if(st!=BC_OK)bc_json_free(out);return st;
}
static BcStatus store_json(BcStore *s,const char *project,const char *family,const char *kind,
                            yyjson_val *value,const char *hash,BcError *e) {
    BcString bytes={0};BcStatus st=bi_bytes(s->allocator,value,IR_BYTES,&bytes,e);
    BcRecordRef ref=record_ref(family,kind,value,hash);
    if(st==BC_OK)st=bc_store_record_put(s,project,&ref,(BcStringView){bytes.data,bytes.len},e);
    bc_string_free(&bytes);return st;
}
static BcStatus current_model(BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *current,
                               BcJson *model,BcError *e) {
    PGresult *r=NULL;const char *p[]={s->workspace,project,bi_text(current,"id"),bi_text(current,"content_hash")};
    BcStatus st=bi_sql(s,"SELECT m.raw_bytes,m.content_hash FROM carbon.record_edges e JOIN carbon.heads h ON "
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash)="
        "(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) JOIN carbon.records m ON "
        "(m.workspace_id,m.project_id,m.namespace,m.kind,m.id,m.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE e.workspace_id=$1::uuid "
        "AND e.project_id=$2::uuid AND e.source_namespace='base' AND e.source_kind='Project' AND e.source_id=$3::uuid "
        "AND e.source_hash=$4 AND e.relation='active_model' AND h.namespace='base' AND h.slot_kind='model' "
        "AND h.slot_id=$2::uuid AND m.kind='ModelRevision' FOR SHARE OF h",4,p,NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_CONFLICT,"IFC_ACTIVE_MODEL_CHANGED_OR_AMBIGUOUS");
    if(st==BC_OK)st=bi_bytea(s,r,0,0,model,e);
    if(st==BC_OK)st=integrity(s,schemas,"base","ModelRevision",yyjson_doc_get_root(model->doc),PQgetvalue(r,0,1),true,e);
    PQclear(r);return st;
}
static BcStatus model_dataset(BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *current,
                               yyjson_val *model,BcJson *dataset,BcError *e) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(current,"active_dataset_revision_refs"));yyjson_val *ref;size_t matches=0;BcStatus st=BC_OK;
    while(st==BC_OK && (ref=yyjson_arr_iter_next(&it))) {
        BcJson candidate={0};st=exact(s,schemas,project,"base","DatasetManifest",ref,true,&candidate,e);
        yyjson_val *v=yyjson_doc_get_root(candidate.doc);yyjson_arr_iter sections=yyjson_arr_iter_with(get(v,"sections"));yyjson_val *section;size_t found=0;
        while((section=yyjson_arr_iter_next(&sections)))if(is(section,"kind","model_revision")) {
            yyjson_arr_iter pins=yyjson_arr_iter_with(get(section,"record_refs"));yyjson_val *p;
            while((p=yyjson_arr_iter_next(&pins)))if(pin_equal(p,model))found++;
        }
        if(st==BC_OK && found) {
            if(found!=1 || ++matches!=1 || !is(v,"state","accepted"))st=bi_error(e,BC_CONFLICT,"IFC_MODEL_DATASET_AMBIGUOUS");
            else {*dataset=candidate;candidate=(BcJson){0};}
        }
        bc_json_free(&candidate);
    }
    if(st==BC_OK && matches!=1)st=bi_error(e,BC_CONFLICT,"IFC_MODEL_DATASET_NOT_ACTIVE");
    return st;
}
static bool array_has(yyjson_val *array,const char *text) {
    yyjson_arr_iter it=yyjson_arr_iter_with(array);yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it)))if(yyjson_is_str(v) && !strcmp(yyjson_get_str(v),text))return true;
    return false;
}
static bool dataset_has(yyjson_val *dataset,const char *kind,const char *id) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(dataset,"sections"));yyjson_val *section;
    while((section=yyjson_arr_iter_next(&it)))if(is(section,"kind",kind)) {
        yyjson_arr_iter refs=yyjson_arr_iter_with(get(section,"record_refs"));yyjson_val *r;
        while((r=yyjson_arr_iter_next(&refs)))if(is(r,"id",id))return true;
    }
    return false;
}
static BcStatus old_scopes(BcStore *s,const char *project,yyjson_val *dataset,BcJson *out,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT m.raw_bytes "
        "FROM carbon.record_edges e JOIN carbon.records m ON(m.workspace_id,m.project_id,m.namespace,m.kind,m.id,m.content_hash)="
        "(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) WHERE e.workspace_id=$1::uuid "
        "AND e.project_id=$2::uuid AND e.source_namespace='base' AND e.source_kind='DatasetManifest' AND e.source_id=$3::uuid "
        "AND e.source_hash=$4 AND e.relation='material_use' AND m.kind='MaterialUseRevision'",4,
        (const char *[]){s->workspace,project,bi_text(dataset,"id"),bi_text(dataset,"content_hash")},NULL,NULL,&r,e);
    yyjson_mut_doc *d=st==BC_OK?bi_doc(s->allocator):NULL;yyjson_mut_val *scopes=d?yyjson_mut_arr(d):NULL;
    if(st==BC_OK && !scopes)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    for(int i=0;st==BC_OK && i<PQntuples(r);i++) {
        BcJson use={0};st=bi_bytea(s,r,i,0,&use,e);const char *id=bi_text(yyjson_doc_get_root(use.doc),"physical_scope_id");
        if(st==BC_OK && !bi_id(id))st=bi_error(e,BC_INVALID_INPUT,"IFC_OLD_PHYSICAL_SCOPE_ID");
        if(st==BC_OK && !yyjson_mut_arr_add_strcpy(d,scopes,id))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        bc_json_free(&use);
    }
    if(st==BC_OK)st=bi_freeze(s->allocator,d,scopes,IR_BYTES,out,e);
    PQclear(r);yyjson_mut_doc_free(d);return st;
}
static bool scoped(yyjson_val *v,yyjson_val *scopes) {
    if(array_has(scopes,bi_text(v,"physical_scope_id")))return true;
    yyjson_arr_iter included=yyjson_arr_iter_with(get(v,"included_scope_ids"));yyjson_val *id;
    while((id=yyjson_arr_iter_next(&included)))if(yyjson_is_str(id) && array_has(scopes,yyjson_get_str(id)))return true;
    yyjson_arr_iter events=yyjson_arr_iter_with(get(v,"events"));yyjson_val *event;
    while((event=yyjson_arr_iter_next(&events)))if(scoped(event,scopes))return true;
    return false;
}
static BcStatus root_dependency(BcStore *s,const char *project,const char *family,const char *kind,
                                 const char *id,const char *hash,yyjson_val *dataset,bool *found,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"WITH RECURSIVE a(namespace,kind,id,hash) AS(SELECT $3::text,$4::text,$5::uuid,$6::text "
        "UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN a "
        "ON(a.namespace,a.kind,a.id,a.hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE "
        "e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.target_namespace IN('base','whole_life','quantity') "
        "AND e.source_kind NOT IN('SourceImportIntent','SupportContext','ImportPreview','MappingJobInput','MappingPreview') "
        "AND NOT(e.target_namespace='quantity' AND e.target_kind='SupportContext')) SELECT EXISTS(SELECT 1 FROM a JOIN "
        "carbon.record_edges owner ON(owner.target_namespace,owner.target_kind,owner.target_id,owner.target_hash)="
        "(a.namespace,a.kind,a.id,a.hash) WHERE owner.workspace_id=$1::uuid AND owner.project_id=$2::uuid AND "
        "owner.source_namespace='base' AND owner.source_kind='DatasetManifest' AND owner.source_id=$7::uuid "
        "AND owner.source_hash=$8 AND owner.target_kind IN('ModelRevision','ElementRevision','MaterialUseRevision','QuantityObservation'))",8,
        (const char *[]){s->workspace,project,family,kind,id,hash,bi_text(dataset,"id"),bi_text(dataset,"content_hash")},NULL,NULL,&r,e);
    if(st==BC_OK)*found=!strcmp(PQgetvalue(r,0,0),"t");
    PQclear(r);return st;
}
static BcStatus roots(BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *dataset,
                       BcJson *out,BcError *e) {
    BcJson scopes={0};BcStatus st=old_scopes(s,project,dataset,&scopes,e);PGresult *r=NULL;
    if(st==BC_OK)st=bi_sql(s,"SELECT h.namespace,h.slot_kind,h.slot_id::text,h.record_kind,h.record_id::text,h.content_hash,r.raw_bytes "
        "FROM carbon.heads h JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid "
        "AND h.project_id=$2::uuid AND ((h.namespace='base' AND(h.slot_kind='mapping' OR h.slot_kind LIKE 'resource.%')) "
        "OR(h.namespace='whole_life' AND h.slot_kind LIKE 'resource.%') OR(h.namespace='quantity' AND h.slot_kind='inventory')) "
        "ORDER BY h.namespace,h.slot_kind,h.slot_id LIMIT 100001 FOR SHARE OF h",2,(const char *[]){s->workspace,project},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)>100000)st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_ROOT_LIMIT");
    yyjson_mut_doc *d=st==BC_OK?bi_doc(s->allocator):NULL;yyjson_mut_val *array=d?yyjson_mut_arr(d):NULL;
    if(st==BC_OK && !array)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    for(int i=0;st==BC_OK && i<PQntuples(r);i++) {
        BcJson record={0};st=bi_bytea(s,r,i,6,&record,e);yyjson_val *v=yyjson_doc_get_root(record.doc);
        const char *family=PQgetvalue(r,i,0),*slot=PQgetvalue(r,i,1),*kind=PQgetvalue(r,i,3),*disposition="preserve";
        if(st==BC_OK)st=integrity(s,schemas,family,kind,v,PQgetvalue(r,i,5),strcmp(family,"quantity")!=0,e);
        bool dependency=false;
        if(st==BC_OK && !strcmp(slot,"mapping"))dependency=dataset_has(dataset,"material_use",bi_text(v,"material_use_id"));
        else if(st==BC_OK)st=root_dependency(s,project,family,kind,bi_text(v,"id"),PQgetvalue(r,i,5),dataset,&dependency,e);
        if(dependency && !strcmp(slot,"mapping"))disposition="replace_mapping";
        else if(dependency && !strcmp(slot,"resource.quantity_selections"))disposition="replace_quantity_selections";
        else if(dependency && !strcmp(slot,"resource.mapping_rules"))disposition="replace_mapping_rules";
        else if(!strcmp(slot,"resource.assessment_scope") && scoped(get(v,"payload"),yyjson_doc_get_root(scopes.doc)))disposition="remap_scope";
        else if(!strcmp(slot,"resource.lifecycle_plan") && scoped(get(v,"payload"),yyjson_doc_get_root(scopes.doc)))disposition="remap_lifecycle";
        else if(dependency)disposition="retire_review";
        yyjson_mut_val *item=yyjson_mut_obj(d),*ref=yyjson_mut_obj(d);
        bool ok=item && ref && bi_string(d,item,"namespace",family) && bi_string(d,item,"slot_kind",slot) &&
            bi_string(d,item,"slot_id",PQgetvalue(r,i,2)) && bi_string(d,item,"record_kind",kind) &&
            bi_string(d,ref,"id",PQgetvalue(r,i,4)) && bi_string(d,ref,"content_hash",PQgetvalue(r,i,5)) &&
            yyjson_mut_obj_add_val(d,item,"revision",ref) && bi_string(d,item,"disposition",disposition) && yyjson_mut_arr_append(array,item);
        if(st==BC_OK && !ok)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        bc_json_free(&record);
    }
    if(st==BC_OK)st=bi_freeze(s->allocator,d,array,IR_BYTES,out,e);
    yyjson_mut_doc_free(d);PQclear(r);bc_json_free(&scopes);return st;
}
BcStatus bi_ifc_replacement_context(BcStore *s,const char *project,const char *import,BcJson *out,BcError *e) {
    *out=(BcJson){0};PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT r.raw_bytes,r.content_hash FROM carbon.records r WHERE "
        "r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='ifc_rt' AND r.kind='ReplacementContext' AND "
        "r.id=$3::uuid AND octet_length(r.raw_bytes)<=16777216",3,(const char *[]){s->workspace,project,import},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)>1)st=bi_error(e,BC_STORAGE_FAILURE,"IFC_REPLACEMENT_CONTEXT_AMBIGUOUS");
    if(st==BC_OK && PQntuples(r)==1)st=bi_bytea(s,r,0,0,out,e);
    if(st==BC_OK && out->doc)st=integrity(s,NULL,"ifc_rt","ReplacementContext",yyjson_doc_get_root(out->doc),PQgetvalue(r,0,1),false,e);
    if(st==BC_OK && out->doc && (!is(yyjson_doc_get_root(out->doc),"project_id",project) || !is(yyjson_doc_get_root(out->doc),"id",import)))
        st=bi_error(e,BC_STORAGE_FAILURE,"IFC_REPLACEMENT_CONTEXT_SCOPE");
    PQclear(r);if(st!=BC_OK)bc_json_free(out);return st;
}
static BcStatus artifact_access(BcStore *s,BcArtifactStore *fs,const char *project,yyjson_val *ref,
                                BcString *bytes,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR SHARE) SELECT a.sha256,a.byte_length::text FROM carbon.artifacts a WHERE a.workspace_id=$1::uuid "
        "AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 AND(a.visibility='workspace_members' OR EXISTS(" 
        "SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a",6,
        (const char *[]){s->workspace,project,bi_text(ref,"id"),bi_text(ref,"content_hash"),s->issuer,s->subject},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
    if(st==BC_OK && fs) {
        BcArtifact artifact={0};(void)snprintf(artifact.sha256,sizeof(artifact.sha256),"%s",PQgetvalue(r,0,0));
        artifact.byte_length=strtoull(PQgetvalue(r,0,1),NULL,10);
        if(bytes)st=bc_artifact_read(fs,&artifact,BC_BASE_IMPORT_SOURCE_BYTES,bytes,e);
        else {int fd=-1;st=bc_artifact_open_verified(fs,&artifact,&fd,e);if(fd>=0)(void)close(fd);}
    }
    PQclear(r);return st;
}
BcStatus bi_ifc_replacement_access(BcStore *s,BcArtifactStore *fs,const char *project,const char *import,BcError *e) {
    BcJson context={0};BcStatus st=bi_ifc_replacement_context(s,project,import,&context,e);
    yyjson_arr_iter it=yyjson_arr_iter_with(get(yyjson_doc_get_root(context.doc),"source_artifacts"));yyjson_val *ref;
    while(st==BC_OK && (ref=yyjson_arr_iter_next(&it)))st=artifact_access(s,fs,project,ref,NULL,e);
    bc_json_free(&context);return st;
}
BcStatus bi_ifc_replacement_capture(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,
                                    yyjson_val *current,yyjson_val *request,const BcBaseImportMetadata *m,
                                    BcJson *out,BcError *e) {
    *out=(BcJson){0};if(!get(request,"previous_model_revision_id"))return BC_OK;
    BcStatus st=permission(s,true,false,e);BcJson model={0},dataset={0},snapshot={0};
    if(st==BC_OK && !is(request,"import_kind","ifc"))st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_KIND");
    if(st==BC_OK)st=current_model(s,schemas,project,current,&model,e);
    yyjson_val *mv=yyjson_doc_get_root(model.doc);
    if(st==BC_OK && !is(mv,"id",bi_text(request,"previous_model_revision_id")))st=bi_error(e,BC_CONFLICT,"IFC_PREVIOUS_MODEL_CHANGED");
    if(st==BC_OK)st=model_dataset(s,schemas,project,current,mv,&dataset,e);
    yyjson_val *dv=yyjson_doc_get_root(dataset.doc);
    if(st==BC_OK)st=roots(s,schemas,project,dv,&snapshot,e);
    yyjson_mut_doc *d=st==BC_OK?bi_doc(s->allocator):NULL;yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL,*artifacts=d?yyjson_mut_arr(d):NULL;
    bool ok=v && artifacts && bi_string(d,v,"id",m->import_id) && bi_string(d,v,"workspace_id",s->workspace) &&
        bi_string(d,v,"project_id",project) && bi_string(d,v,"created_at",m->created_at) && bi_string(d,v,"created_by",s->subject) &&
        yyjson_mut_obj_add_val(d,v,"source_project_revision",pin(d,current)) && yyjson_mut_obj_add_val(d,v,"previous_model_revision",pin(d,mv)) &&
        yyjson_mut_obj_add_val(d,v,"previous_dataset_revision",pin(d,dv)) && bi_copy(d,v,"model_id",get(mv,"model_id")) &&
        bi_copy(d,v,"dataset_id",get(dv,"dataset_id")) && bi_copy(d,v,"active_roots",yyjson_doc_get_root(snapshot.doc));
    yyjson_arr_iter it=yyjson_arr_iter_with(get(dv,"artifacts"));yyjson_val *a;
    while(st==BC_OK && ok && (a=yyjson_arr_iter_next(&it))) {
        yyjson_mut_val *ref=yyjson_mut_obj(d);ok=ref && bi_string(d,ref,"id",bi_text(a,"artifact_id")) && bi_copy(d,ref,"content_hash",get(a,"content_hash")) && yyjson_mut_arr_append(artifacts,ref);
    }
    ok=ok && yyjson_mut_obj_add_val(d,v,"source_artifacts",artifacts);
    if(st==BC_OK)st=ok?bi_seal(s->allocator,d,v,"content_hash","record",out,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=store_json(s,project,"ifc_rt","ReplacementContext",yyjson_doc_get_root(out->doc),NULL,e);
    if(st==BC_OK)st=bi_ifc_replacement_access(s,fs,project,m->import_id,e);
    yyjson_mut_doc_free(d);bc_json_free(&model);bc_json_free(&dataset);bc_json_free(&snapshot);
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
static bool known_kind(const char *kind) {
    static const char *kinds[]={"Project","DatasetManifest","ModelRevision","ElementRevision","MaterialUseRevision","Evidence",
        "QuantityObservation","QuantitySelection","ReviewDecision","ModuleRegistryRevision","MethodologyProfileRevision",
        "ApplicationRequirementSet","ProductRevision","DeclarationRevision","ImpactObservation","MappingRule","MappingDecision",
        "RevisionedResource","AssessmentScope","LifecyclePlan","LifecycleEvent","ProcessOverride","TransportPlan",
        "EnergyInput","WaterInput","BiogenicStockRecord"};
    for(size_t i=0;i<sizeof(kinds)/sizeof(kinds[0]);i++)if(!strcmp(kind,kinds[i]))return true;
    return false;
}
static BcStatus pool_add(BcStore *s,BcSchemaRegistry *schemas,IrSource *source,const char *kind,const char *hash,
                          BcJson *document,BcError *e) {
    if(!known_kind(kind))return BC_OK;
    if(source->count>=IR_RECORD_LIMIT || strlen(kind)>100)return bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_SOURCE_LIMIT");
    size_t bytes=yyjson_doc_get_read_size(document->doc);
    if(bytes>IR_BYTES-source->bytes)return bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_SOURCE_BYTES");
    BcStatus st=integrity(s,schemas,"base",kind,yyjson_doc_get_root(document->doc),hash,true,e);
    if(st==BC_OK) {
        IrOwnedRecord *r=&source->owned[source->count++];*r=(IrOwnedRecord){.document=*document};*document=(BcJson){0};
        (void)snprintf(r->kind,sizeof(r->kind),"%s",kind);(void)snprintf(r->hash,sizeof(r->hash),"%s",hash);source->bytes+=bytes;
    }
    return st;
}
static int owned_order(const void *a,const void *b) {
    const IrOwnedRecord *x=a,*y=b;int order=strcmp(x->kind,y->kind);
    return order?order:strcmp(bi_text(yyjson_doc_get_root(x->document.doc),"id"),bi_text(yyjson_doc_get_root(y->document.doc),"id"));
}
static const IrOwnedRecord *owned_find(const IrSource *source,const char *kind,const char *id) {
    if(!source || !kind || !id)return NULL;
    size_t low=0,high=source->count;
    while(low<high) {
        size_t mid=low+(high-low)/2;const IrOwnedRecord *r=&source->owned[mid];int order=strcmp(r->kind,kind);
        if(!order)order=strcmp(bi_text(yyjson_doc_get_root(r->document.doc),"id"),id);
        if(order<0)low=mid+1;else high=mid;
    }
    if(low==source->count)return NULL;
    const IrOwnedRecord *r=&source->owned[low];
    return !strcmp(r->kind,kind) && is(yyjson_doc_get_root(r->document.doc),"id",id)?r:NULL;
}
yyjson_val *ir_find(const IrSource *source,const char *kind,const char *id) {
    const IrOwnedRecord *r=owned_find(source,kind,id);return r?yyjson_doc_get_root(r->document.doc):NULL;
}
const char *ir_hash(const IrSource *source,const char *kind,const char *id) {
    const IrOwnedRecord *r=owned_find(source,kind,id);return r?r->hash:"";
}
static const char source_cte[]=
    "WITH RECURSIVE a(namespace,kind,id,hash) AS(SELECT namespace,record_kind,record_id,content_hash FROM carbon.heads "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND(namespace='base' OR namespace='whole_life') AND(slot_kind='project' OR "
    "slot_kind='mapping' OR slot_kind LIKE 'resource.%') UNION SELECT namespace,kind,id,content_hash FROM carbon.records "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND kind='DatasetManifest' AND "
    "((id=$3::uuid AND content_hash=$4) OR(id=$5::uuid AND content_hash=$6)) UNION SELECT e.target_namespace,e.target_kind,"
    "e.target_id,e.target_hash FROM carbon.record_edges e JOIN a ON(a.namespace,a.kind,a.id,a.hash)="
    "(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid "
    "AND e.target_namespace='base' AND e.source_kind NOT IN('SourceImportIntent','SupportContext','ImportPreview',"
    "'MappingJobInput','MappingPreview','ScenarioRevision','ChangePreview','CalculationSnapshot')) ";
static BcStatus pool_load(BcStore *s,BcSchemaRegistry *schemas,const char *project,IrSource *out,BcError *e) {
    out->owned=bc_alloc(s->allocator,IR_RECORD_LIMIT*sizeof(*out->owned));
    if(!out->owned)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    memset(out->owned,0,IR_RECORD_LIMIT*sizeof(*out->owned));
    yyjson_val *old=yyjson_doc_get_root(out->previous_dataset.doc),*next=yyjson_doc_get_root(out->prepared_dataset.doc);
    const char *p[]={s->workspace,project,bi_text(next,"id"),bi_text(next,"content_hash"),bi_text(old,"id"),bi_text(old,"content_hash")};
    char sql[4000];PGresult *r=NULL;
    (void)snprintf(sql,sizeof(sql),"%s SELECT count(*),COALESCE(sum(octet_length(r.raw_bytes)),0) FROM a JOIN carbon.records r "
        "ON(r.namespace,r.kind,r.id,r.content_hash)=(a.namespace,a.kind,a.id,a.hash) WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid",source_cte);
    BcStatus st=bi_sql(s,sql,6,p,NULL,NULL,&r,e);
    if(st==BC_OK && (strtoull(PQgetvalue(r,0,0),NULL,10)>IR_RECORD_LIMIT-2 || strtoull(PQgetvalue(r,0,1),NULL,10)>IR_BYTES))
        st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_SOURCE_LIMIT");
    PQclear(r);r=NULL;
    (void)snprintf(sql,sizeof(sql),"%s SELECT r.kind,r.content_hash,r.raw_bytes FROM a JOIN carbon.records r "
        "ON(r.namespace,r.kind,r.id,r.content_hash)=(a.namespace,a.kind,a.id,a.hash) WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid "
        "AND r.namespace='base' AND r.kind<>'ReviewDecision' ORDER BY r.kind,r.id",source_cte);
    if(st==BC_OK)st=bi_sql(s,sql,6,p,NULL,NULL,&r,e);
    for(int i=0;st==BC_OK && i<PQntuples(r);i++) {
        BcJson document={0};if(!known_kind(PQgetvalue(r,i,0)))continue;
        st=bi_bytea(s,r,i,2,&document,e);
        if(st==BC_OK)st=pool_add(s,schemas,out,PQgetvalue(r,i,0),PQgetvalue(r,i,1),&document,e);
        bc_json_free(&document);
    }
    PQclear(r);r=NULL;
    (void)snprintf(sql,sizeof(sql),"%s SELECT h.record_id FROM carbon.heads h JOIN a ON h.namespace='base' AND h.slot_kind='review.'||a.kind AND h.slot_id=a.id "
        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid FOR SHARE OF h",source_cte);
    if(st==BC_OK)st=bi_sql(s,sql,6,p,NULL,NULL,&r,e);
    PQclear(r);r=NULL;
    (void)snprintf(sql,sizeof(sql),"%s SELECT DISTINCT r.content_hash,r.raw_bytes FROM a JOIN carbon.heads h ON "
        "h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='review.'||a.kind AND h.slot_id=a.id "
        "JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) JOIN carbon.record_edges e ON "
        "(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) AND e.relation='subject' AND "
        "(e.target_namespace,e.target_kind,e.target_id,e.target_hash)=(a.namespace,a.kind,a.id,a.hash) WHERE r.kind='ReviewDecision'",source_cte);
    if(st==BC_OK)st=bi_sql(s,sql,6,p,NULL,NULL,&r,e);
    for(int i=0;st==BC_OK && i<PQntuples(r);i++) {
        BcJson document={0};st=bi_bytea(s,r,i,1,&document,e);
        if(st==BC_OK)st=pool_add(s,schemas,out,"ReviewDecision",PQgetvalue(r,i,0),&document,e);
        bc_json_free(&document);
    }
    PQclear(r);r=NULL;
    yyjson_val *current=yyjson_doc_get_root(out->project.doc);
    if(st==BC_OK)st=bi_sql(s,"SELECT raw_bytes,content_hash FROM carbon.library_records WHERE workspace_id=$1::uuid AND "
        "namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid FOR SHARE",2,
        (const char *[]){s->workspace,bi_text(current,"methodology_profile_revision_id")},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_PROFILE_NOT_AVAILABLE");
    if(st==BC_OK)st=bi_bytea(s,r,0,0,&out->profile,e);
    if(st==BC_OK)st=integrity(s,schemas,"base","MethodologyProfileRevision",yyjson_doc_get_root(out->profile.doc),PQgetvalue(r,0,1),true,e);
    PQclear(r);
    if(st==BC_OK) {
        BcJson profile_copy={0};BcString bytes={0};
        st=bi_bytes(s->allocator,yyjson_doc_get_root(out->profile.doc),IR_BYTES,&bytes,e);
        if(st==BC_OK)st=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,&profile_copy,e);
        if(st==BC_OK)st=pool_add(s,schemas,out,"MethodologyProfileRevision",bi_text(yyjson_doc_get_root(profile_copy.doc),"content_hash"),&profile_copy,e);
        bc_json_free(&profile_copy);bc_string_free(&bytes);
    }
    if(st==BC_OK) {
        BcJson registry={0};BcString bytes={0};yyjson_val *v=get(yyjson_doc_get_root(out->profile.doc),"module_registry");
        st=bi_bytes(s->allocator,v,IR_BYTES,&bytes,e);
        if(st==BC_OK)st=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,&registry,e);
        if(st==BC_OK)st=pool_add(s,schemas,out,"ModuleRegistryRevision",bi_text(v,"content_hash"),&registry,e);
        bc_json_free(&registry);bc_string_free(&bytes);
    }
    qsort(out->owned,out->count,sizeof(*out->owned),owned_order);
    size_t used=0;
    for(size_t i=0;st==BC_OK && i<out->count;i++) {
        if(used && !owned_order(&out->owned[used-1],&out->owned[i])) {
            if(strcmp(out->owned[used-1].hash,out->owned[i].hash))st=bi_error(e,BC_CONFLICT,"IFC_SOURCE_REVISION_AMBIGUOUS");
            bc_json_free(&out->owned[i].document);
        } else if(used++!=i) {out->owned[used-1]=out->owned[i];out->owned[i]=(IrOwnedRecord){0};}
    }
    if(st==BC_OK) {
        out->count=used;out->records=bc_alloc(s->allocator,out->count*sizeof(*out->records));
        if(!out->records)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        for(size_t i=0;st==BC_OK && i<out->count;i++)out->records[i]=(BcScenarioRecord){out->owned[i].kind,yyjson_doc_get_root(out->owned[i].document.doc)};
    }
    return st;
}
static BcStatus artifact_summaries(BcStore *s,BcArtifactStore *fs,const char *project,IrSource *out,BcError *e) {
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *array=d?yyjson_mut_arr(d):NULL;bool ok=array!=NULL;
    yyjson_val *datasets[]={yyjson_doc_get_root(out->previous_dataset.doc),yyjson_doc_get_root(out->prepared_dataset.doc)};
    for(size_t i=0;ok && i<2;i++) {
        yyjson_arr_iter it=yyjson_arr_iter_with(get(datasets[i],"artifacts"));yyjson_val *artifact;
        while(ok && (artifact=yyjson_arr_iter_next(&it))) {
            bool found=false;yyjson_mut_arr_iter existing=yyjson_mut_arr_iter_with(array);yyjson_mut_val *item;
            while((item=yyjson_mut_arr_iter_next(&existing)))
                if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(item,"artifact_id")),bi_text(artifact,"artifact_id")))found=true;
            if(found)continue;
            item=yyjson_mut_obj(d);const char *fields[]={"artifact_id","content_hash","media_type","redistribution"};ok=item!=NULL;
            for(size_t k=0;ok && k<4;k++)ok=bi_copy(d,item,fields[k],get(artifact,fields[k]));
            ok=ok && yyjson_mut_arr_append(array,item);
        }
    }
    BcStatus st=ok?BC_OK:bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    for(size_t i=0;st==BC_OK && i<out->count;i++)if(!strcmp(out->records[i].definition,"Evidence")) {
        yyjson_val *ev=out->records[i].value;bool found=false;
        for(size_t j=0;j<yyjson_mut_arr_size(array);j++) {
            yyjson_mut_val *v=yyjson_mut_arr_get(array,j);
            if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(v,"artifact_id")),bi_text(ev,"source_document_id"))) {
                found=true;if(strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(v,"content_hash")),bi_text(ev,"source_content_hash")))st=bi_error(e,BC_INVALID_INPUT,"IFC_EVIDENCE_ARTIFACT_HASH");
            }
        }
        if(found || st!=BC_OK)continue;
        if(yyjson_mut_arr_size(array)>=256){st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_ARTIFACT_LIMIT");break;}
        PGresult *r=NULL;st=bi_sql(s,"SELECT media_type,redistribution FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4",4,
            (const char *[]){s->workspace,project,bi_text(ev,"source_document_id"),bi_text(ev,"source_content_hash")},NULL,NULL,&r,e);
        if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_EVIDENCE_ARTIFACT_MISSING");
        yyjson_mut_val *item=yyjson_mut_obj(d),*ref=yyjson_mut_obj(d);BcJson frozen={0};
        if(st==BC_OK)ok=item && ref && bi_string(d,item,"artifact_id",bi_text(ev,"source_document_id")) && bi_string(d,item,"content_hash",bi_text(ev,"source_content_hash")) &&
            bi_string(d,item,"media_type",PQgetvalue(r,0,0)) && bi_string(d,item,"redistribution",PQgetvalue(r,0,1)) && yyjson_mut_arr_append(array,item) &&
            bi_string(d,ref,"id",bi_text(ev,"source_document_id")) && bi_string(d,ref,"content_hash",bi_text(ev,"source_content_hash"));
        if(st==BC_OK)st=ok?bi_freeze(s->allocator,d,ref,4096,&frozen,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=artifact_access(s,fs,project,yyjson_doc_get_root(frozen.doc),NULL,e);
        PQclear(r);bc_json_free(&frozen);
    }
    if(st==BC_OK)st=bi_freeze(s->allocator,d,array,IR_BYTES,&out->artifacts,e);
    yyjson_mut_doc_free(d);return st;
}
static BcStatus root_documents(BcStore *s,BcSchemaRegistry *schemas,const char *project,IrSource *source,BcError *e) {
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *array=d?yyjson_mut_arr(d):NULL;
    BcStatus st=array?BC_OK:bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_arr_iter it=yyjson_arr_iter_with(yyjson_doc_get_root(source->roots.doc));yyjson_val *root;
    while(st==BC_OK && (root=yyjson_arr_iter_next(&it))) {
        BcJson record={0};st=exact(s,schemas,project,bi_text(root,"namespace"),bi_text(root,"record_kind"),get(root,"revision"),
                                   strcmp(bi_text(root,"namespace"),"quantity")!=0,&record,e);
        if(st==BC_OK && !yyjson_mut_arr_append(array,yyjson_val_mut_copy(d,yyjson_doc_get_root(record.doc))))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        bc_json_free(&record);
    }
    if(st==BC_OK)st=bi_freeze(s->allocator,d,array,IR_BYTES,&source->root_documents,e);
    yyjson_mut_doc_free(d);return st;
}
static BcStatus source_facts(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,IrSource *source,BcError *e) {
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *declarations=d?yyjson_mut_arr(d):NULL;bool ok=declarations!=NULL;
    for(size_t i=0;ok && i<source->count;i++)if(!strcmp(source->records[i].definition,"DeclarationRevision"))ok=yyjson_mut_arr_append(declarations,yyjson_val_mut_copy(d,source->records[i].value));
    BcStatus st=ok?bi_freeze(s->allocator,d,declarations,IR_BYTES,&source->declarations,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=bc_epd_source_set_facts(s,schemas,fs,project,yyjson_doc_get_root(source->declarations.doc),&source->epd_source_sets,e);
    yyjson_mut_doc_free(d);return st;
}
void bi_ifc_replacement_source_free(BcAllocator *a,IrSource *s) {
    if(!s)return;
    for(size_t i=0;i<s->count;i++)bc_json_free(&s->owned[i].document);
    bc_free(a,s->owned);bc_free(a,s->records);bc_json_free(&s->context);bc_json_free(&s->project);
    bc_json_free(&s->previous_dataset);bc_json_free(&s->prepared_dataset);bc_json_free(&s->profile);bc_json_free(&s->roots);bc_json_free(&s->root_documents);bc_json_free(&s->artifacts);
    bc_json_free(&s->declarations);bc_json_free(&s->epd_source_sets);
    bi_ifc_geometry_close(s->previous_geometry);bi_ifc_geometry_close(s->new_geometry);bc_string_free(&s->previous_source);bc_string_free(&s->new_source);*s=(IrSource){0};
}
BcStatus bi_ifc_replacement_source(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,
                                   const char *import,bool current,IrSource *out,BcError *e) {
    *out=(IrSource){0};BcStatus st=permission(s,false,false,e);PGresult *r=NULL;
    if(st==BC_OK)st=bi_ifc_replacement_context(s,project,import,&out->context,e);
    if(st==BC_OK)st=ir_check_time(s,out,e);
    yyjson_val *context=yyjson_doc_get_root(out->context.doc);
    if(st==BC_OK && !context)st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_CONTEXT_NOT_FOUND");
    if(st==BC_OK)st=bi_project(s,project,&out->project,e);
    yyjson_val *pv=yyjson_doc_get_root(out->project.doc);
    if(st==BC_OK && current && !pin_equal(get(context,"source_project_revision"),pv))st=bi_error(e,BC_CONFLICT,"IFC_STALE_PROJECT");
    if(st==BC_OK)st=exact(s,schemas,project,"base","DatasetManifest",get(context,"previous_dataset_revision"),true,&out->previous_dataset,e);
    if(st==BC_OK)st=bi_sql(s,"SELECT r.raw_bytes,r.content_hash FROM carbon.base_import_prepares p JOIN carbon.base_import_intents i "
        "USING(workspace_id,project_id,import_id) JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(p.workspace_id,p.project_id,'base','DatasetManifest',p.dataset_revision_id,p.dataset_hash) WHERE p.workspace_id=$1::uuid AND "
        "p.project_id=$2::uuid AND p.import_id=$3::uuid AND i.import_kind='ifc' AND i.expires_at>clock_timestamp()",3,
        (const char *[]){s->workspace,project,import},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_PREPARED_NOT_FOUND_OR_EXPIRED");
    if(st==BC_OK)st=bi_bytea(s,r,0,0,&out->prepared_dataset,e);
    if(st==BC_OK)st=integrity(s,schemas,"base","DatasetManifest",yyjson_doc_get_root(out->prepared_dataset.doc),PQgetvalue(r,0,1),true,e);
    PQclear(r);r=NULL;
    yyjson_val *prepared=yyjson_doc_get_root(out->prepared_dataset.doc);
    if(st==BC_OK && (!is(prepared,"state","prepared") || !is(prepared,"dataset_id",bi_text(context,"dataset_id"))))st=bi_error(e,BC_CONFLICT,"IFC_REPLACEMENT_DATASET_BINDING");
    if(st==BC_OK)st=bi_ifc_replacement_access(s,fs,project,import,e);
    if(st==BC_OK)st=bi_sources_verify(s,fs,project,import,e);
    if(st==BC_OK)st=roots(s,schemas,project,yyjson_doc_get_root(out->previous_dataset.doc),&out->roots,e);
    if(st==BC_OK && current && !bc_json_equal(yyjson_doc_get_root(out->roots.doc),get(context,"active_roots")))st=bi_error(e,BC_CONFLICT,"IFC_REPLACEMENT_ACTIVE_ROOTS_CHANGED");
    if(st==BC_OK)st=root_documents(s,schemas,project,out,e);
    if(st==BC_OK)st=pool_load(s,schemas,project,out,e);
    if(st==BC_OK)st=source_facts(s,schemas,fs,project,out,e);
    out->previous_model=ir_find(out,"ModelRevision",bi_text(get(context,"previous_model_revision"),"id"));
    yyjson_arr_iter sections=yyjson_arr_iter_with(get(prepared,"sections"));yyjson_val *section;size_t models=0;
    while((section=yyjson_arr_iter_next(&sections)))if(is(section,"kind","model_revision")) {
        yyjson_val *refs=get(section,"record_refs");models+=yyjson_arr_size(refs);
        if(yyjson_arr_size(refs)==1)out->new_model=ir_find(out,"ModelRevision",bi_text(yyjson_arr_get(refs,0),"id"));
    }
    if(st==BC_OK && (!out->previous_model || !pin_equal(get(context,"previous_model_revision"),out->previous_model) || !out->new_model || models!=1 ||
        !is(out->new_model,"model_id",bi_text(context,"model_id"))))st=bi_error(e,BC_CONFLICT,"IFC_REPLACEMENT_MODEL_BINDING");
    if(st==BC_OK)st=artifact_summaries(s,fs,project,out,e);
    yyjson_mut_doc *d=st==BC_OK?bi_doc(s->allocator):NULL;
    yyjson_val *models_to_read[]={out->previous_model,out->new_model};BcString *bytes[]={&out->previous_source,&out->new_source};
    for(size_t i=0;st==BC_OK && i<2;i++) {
        yyjson_mut_val *ref=d?yyjson_mut_obj(d):NULL;
        bool ok=ref && bi_string(d,ref,"id",bi_text(models_to_read[i],"source_artifact_id")) && bi_string(d,ref,"content_hash",bi_text(models_to_read[i],"source_hash"));
        BcJson frozen={0};st=ok?bi_freeze(s->allocator,d,ref,4096,&frozen,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=artifact_access(s,fs,project,yyjson_doc_get_root(frozen.doc),bytes[i],e);
        bc_json_free(&frozen);
    }
    yyjson_mut_doc_free(d);
    if(st==BC_OK)st=bi_ifc_geometry_open(s->allocator,(BcStringView){out->previous_source.data,out->previous_source.len},&out->previous_geometry,e);
    if(st==BC_OK)st=bi_ifc_geometry_open(s->allocator,(BcStringView){out->new_source.data,out->new_source.len},&out->new_geometry,e);
    if(st!=BC_OK)bi_ifc_replacement_source_free(s->allocator,out);
    return st;
}
static BcStatus protocol(BcStore *s,BcSchemaRegistry *schemas,const char *kind,const char *id,BcJson *out,char project[37],BcError *e) {
    *out=(BcJson){0};PGresult *r=NULL;
    BcStatus st=bi_sql(s,"SELECT project_id::text,raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND "
        "namespace='ifc_rt' AND kind=$2 AND id=$3::uuid AND octet_length(raw_bytes)<=167772160",3,
        (const char *[]){s->workspace,kind,id},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_NOT_FOUND");
    if(st==BC_OK){(void)snprintf(project,37,"%s",PQgetvalue(r,0,0));st=bi_bytea(s,r,0,1,out,e);}
    if(st==BC_OK)st=integrity(s,schemas,"ifc_rt",kind,yyjson_doc_get_root(out->doc),PQgetvalue(r,0,2),true,e);
    if(st==BC_OK && !is(yyjson_doc_get_root(out->doc),"project_id",project))st=bi_error(e,BC_STORAGE_FAILURE,"IFC_PROTOCOL_PROJECT_BINDING");
    PQclear(r);return st;
}
static BcStatus private_head(BcStore *s,const char *project,const char *slot,const char *id,const char *kind,yyjson_val *old,yyjson_val *next,BcError *e) {
    BcRecordRef previous=record_ref("ifc_rt",kind,old,NULL),following=record_ref("ifc_rt",kind,next,NULL);BcSlot head={"ifc_rt",slot,id};
    return bc_store_head_cas(s,project,&head,old?&previous:NULL,&following,e);
}
static BcStatus preview_for_mapping(BcStore *s,BcSchemaRegistry *schemas,yyjson_val *mapping,BcJson *out,char project[37],BcError *e) {
    BcStatus st=protocol(s,schemas,"ReplacementPreview",bi_text(get(mapping,"preview_revision"),"id"),out,project,e);
    if(st==BC_OK && !pin_equal(get(mapping,"preview_revision"),yyjson_doc_get_root(out->doc)))st=bi_error(e,BC_INVALID_INPUT,"IFC_MAPPING_PREVIEW_PIN");
    return st;
}
static BcStatus not_expired(BcStore *s,yyjson_val *preview,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT $1::timestamptz>clock_timestamp()",1,(const char *[]){bi_text(preview,"expires_at")},NULL,NULL,&r,e);
    if(st==BC_OK && strcmp(PQgetvalue(r,0,0),"t"))st=bi_error(e,BC_CONFLICT,"IFC_REPLACEMENT_PREVIEW_EXPIRED");
    PQclear(r);return st;
}
static BcStatus current_mapping(BcStore *s,const char *project,const char *preview,yyjson_val *mapping,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='ifc_rt' AND slot_kind='identity_mapping' AND slot_id=$3::uuid AND record_kind='IdentityMappingRevision' "
        "AND record_id=$4::uuid AND content_hash=$5 FOR SHARE",5,(const char *[]){s->workspace,project,preview,bi_text(mapping,"id"),value_hash(mapping)},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_CONFLICT,"IFC_IDENTITY_MAPPING_STALE");
    PQclear(r);return st;
}
static BcStatus mapping_recheck(BcStore *s,BcSchemaRegistry *schemas,yyjson_val *preview,yyjson_val *proposal,const IrSource *source,BcError *e) {
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *input=d?yyjson_mut_obj(d):NULL;BcJson command={0},rebuilt={0};
    bool ok=input && bi_string(d,input,"preview_hash",bi_text(preview,"preview_hash")) && bi_copy(d,input,"previous_mapping_revision",get(proposal,"previous_revision")) &&
        bi_copy(d,input,"groups",get(proposal,"groups")) && bi_copy(d,input,"reason",get(proposal,"reason"));
    BcStatus st=ok?bi_freeze(s->allocator,d,input,IR_BYTES,&command,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcIfcReplacementMetadata m={bi_text(proposal,"id"),bi_text(proposal,"created_at"),bi_text(preview,"expires_at")};
    if(st==BC_OK)st=ir_mapping_build(s->allocator,schemas,s->workspace,bi_text(proposal,"created_by"),preview,yyjson_doc_get_root(command.doc),source,&m,&rebuilt,e);
    if(st==BC_OK && !bc_json_equal(proposal,yyjson_doc_get_root(rebuilt.doc)))st=bi_error(e,BC_CONFLICT,"IFC_IDENTITY_MAPPING_PLAN_CHANGED");
    bc_json_free(&command);bc_json_free(&rebuilt);yyjson_mut_doc_free(d);return st;
}
BcStatus bc_ifc_replacement_preview_create(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *input,
                                           const BcIfcReplacementMetadata *m,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !schemas || !fs || !out || !bi_id(project) || !m || !bi_id(m->id) || !m->created_at || !m->expires_at)return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_ARGUMENT");
    BcStatus st=permission(s,true,false,e);if(st==BC_OK)st=bc_schema_validate(schemas,"ifc_rt","ReplacementPreviewInput",input,e);
    if(st==BC_OK)st=bi_lock_project(s,project,e);
    IrSource source={0};
    if(st==BC_OK)st=bi_ifc_replacement_source(s,schemas,fs,project,bi_text(input,"import_id"),true,&source,e);
    if(st==BC_OK)st=ir_preview_build(s->allocator,schemas,s->workspace,s->subject,input,&source,m,out,e);
    if(st==BC_OK)st=permission(s,true,false,e);
    if(st==BC_OK)st=not_expired(s,yyjson_doc_get_root(out->doc),e);
    if(st==BC_OK)st=store_json(s,project,"ifc_rt","ReplacementPreview",yyjson_doc_get_root(out->doc),NULL,e);
    if(st==BC_OK)st=private_head(s,project,"replacement_preview",m->id,"ReplacementPreview",NULL,yyjson_doc_get_root(out->doc),e);
    bi_ifc_replacement_source_free(s->allocator,&source);if(st!=BC_OK)bc_json_free(out);return st;
}
BcStatus bc_ifc_identity_mapping_create(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *preview_id,yyjson_val *input,
                                        const BcIfcReplacementMetadata *m,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !schemas || !fs || !out || !bi_id(preview_id) || !m || !bi_id(m->id) || !m->created_at)return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_ARGUMENT");
    BcStatus st=permission(s,true,false,e);BcJson preview={0},prior={0};IrSource source={0};char project[37]={0};
    if(st==BC_OK)st=bc_schema_validate(schemas,"ifc_rt","IdentityMappingInput",input,e);
    if(st==BC_OK)st=protocol(s,schemas,"ReplacementPreview",preview_id,&preview,project,e);
    yyjson_val *pv=yyjson_doc_get_root(preview.doc),*previous=get(input,"previous_mapping_revision");
    if(st==BC_OK)st=bi_lock_project(s,project,e);
    if(st==BC_OK)st=not_expired(s,pv,e);
    if(st==BC_OK && yyjson_is_obj(previous))st=exact(s,schemas,project,"ifc_rt","IdentityMappingRevision",previous,true,&prior,e);
    if(st==BC_OK && prior.doc && !pin_equal(get(yyjson_doc_get_root(prior.doc),"preview_revision"),pv))st=bi_error(e,BC_INVALID_INPUT,"IFC_MAPPING_PREVIOUS_PREVIEW");
    if(st==BC_OK)st=bi_ifc_replacement_source(s,schemas,fs,project,bi_text(pv,"import_id"),true,&source,e);
    BcIfcReplacementMetadata metadata=*m;metadata.expires_at=bi_text(pv,"expires_at");
    if(st==BC_OK)st=ir_mapping_build(s->allocator,schemas,s->workspace,s->subject,pv,input,&source,&metadata,out,e);
    if(st==BC_OK)st=permission(s,true,false,e);
    /* Exact source anchors are reviewable candidates. They have no active head,
     * accepted Dataset ownership or ReviewDecision until the final worker. */
    yyjson_arr_iter anchors=yyjson_arr_iter_with(get(yyjson_doc_get_root(out->doc),"evidence"));yyjson_val *anchor;
    while(st==BC_OK && (anchor=yyjson_arr_iter_next(&anchors)))st=store_json(s,project,"base","Evidence",anchor,NULL,e);
    if(st==BC_OK)st=store_json(s,project,"ifc_rt","IdentityMappingRevision",yyjson_doc_get_root(out->doc),NULL,e);
    if(st==BC_OK)st=ir_capture_store(s,schemas,fs,project,"IdentityMappingRevision",yyjson_doc_get_root(out->doc),&source,e);
    if(st==BC_OK)st=private_head(s,project,"identity_mapping",preview_id,"IdentityMappingRevision",yyjson_doc_get_root(prior.doc),yyjson_doc_get_root(out->doc),e);
    bc_json_free(&preview);bc_json_free(&prior);bi_ifc_replacement_source_free(s->allocator,&source);if(st!=BC_OK)bc_json_free(out);return st;
}
static bool equal_sets(yyjson_val *a,yyjson_val *b) {
    if(yyjson_arr_size(a)!=yyjson_arr_size(b))return false;
    yyjson_arr_iter it=yyjson_arr_iter_with(a);yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it)))if(!array_has(b,yyjson_get_str(v)))return false;
    return true;
}
static BcStatus confirmation_actor(BcStore *s,const char *project,yyjson_val *mapping,const char *reason,BcError *e) {
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL;BcJson frozen={0};
    bool ok=v && bi_copy(d,v,"id",get(mapping,"id")) && bi_string(d,v,"workspace_id",s->workspace) && bi_string(d,v,"project_id",project) &&
        bi_copy(d,v,"created_at",get(mapping,"created_at")) && bi_string(d,v,"created_by",s->subject) && bi_string(d,v,"actor_iss",s->issuer) &&
        bi_string(d,v,"actor_sub",s->subject) && yyjson_mut_obj_add_val(d,v,"mapping_revision",pin(d,mapping)) && bi_string(d,v,"reason",reason);
    BcStatus st=ok?bi_seal(s->allocator,d,v,"content_hash","record",&frozen,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=store_json(s,project,"ifc_rt","ReplacementConfirmationActor",yyjson_doc_get_root(frozen.doc),NULL,e);
    bc_json_free(&frozen);yyjson_mut_doc_free(d);return st;
}
BcStatus bc_ifc_identity_mapping_confirm(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *mapping_id,yyjson_val *input,
                                         const BcIfcReplacementMetadata *m,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !schemas || !fs || !out || !bi_id(mapping_id) || !m || !bi_id(m->id) || !m->created_at)return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_ARGUMENT");
    BcStatus st=permission(s,true,true,e);BcJson proposal={0},preview={0},capture={0};IrSource source={0};char project[37]={0};
    if(st==BC_OK)st=bc_schema_validate(schemas,"ifc_rt","MappingConfirmInput",input,e);
    if(st==BC_OK)st=protocol(s,schemas,"IdentityMappingRevision",mapping_id,&proposal,project,e);
    yyjson_val *mv=yyjson_doc_get_root(proposal.doc);
    if(st==BC_OK && (!is(mv,"status","proposed") || !is(input,"content_hash",value_hash(mv))))st=bi_error(e,BC_CONFLICT,"IFC_MAPPING_NOT_CURRENT_PROPOSAL");
    if(st==BC_OK)st=preview_for_mapping(s,schemas,mv,&preview,project,e);
    yyjson_val *pv=yyjson_doc_get_root(preview.doc);
    if(st==BC_OK)st=bi_lock_project(s,project,e);
    if(st==BC_OK)st=current_mapping(s,project,bi_text(pv,"id"),mv,e);
    if(st==BC_OK)st=not_expired(s,pv,e);
    bool confirmed=is(input,"decision","confirmed");
    if(st==BC_OK && confirmed && (!equal_sets(get(mv,"required_evidence_hashes"),get(input,"accepted_evidence_hashes")) ||
        !equal_sets(get(mv,"required_transfer_subject_hashes"),get(input,"accepted_transfer_subject_hashes"))))st=bi_error(e,BC_INVALID_INPUT,"IFC_MAPPING_EXACT_NEW_EVIDENCE_AND_SUBJECT_ACCEPTANCE_REQUIRED");
    if(st==BC_OK && !confirmed && (yyjson_arr_size(get(input,"accepted_evidence_hashes")) || yyjson_arr_size(get(input,"accepted_transfer_subject_hashes"))))st=bi_error(e,BC_INVALID_INPUT,"IFC_REJECTION_CANNOT_ACCEPT_TRANSFER_HASHES");
    yyjson_arr_iter proofs=yyjson_arr_iter_with(get(mv,"partition_proofs"));yyjson_val *proof;
    while(st==BC_OK && confirmed && (proof=yyjson_arr_iter_next(&proofs)))if(!is(proof,"state","verified"))st=bi_error(e,BC_INVALID_INPUT,"IFC_MAPPING_PARTITION_UNRESOLVED");
    if(st==BC_OK && confirmed)st=bi_ifc_replacement_source(s,schemas,fs,project,bi_text(pv,"import_id"),true,&source,e);
    if(st==BC_OK && !confirmed)st=bi_sources_verify(s,fs,project,bi_text(pv,"import_id"),e);
    if(st==BC_OK && !confirmed)st=ir_artifact_refs_check(s,fs,project,get(pv,"source_artifacts"),e);
    if(st==BC_OK)st=ir_capture_read(s,schemas,fs,project,"IdentityMappingRevision",mv,confirmed,&capture,e);
    if(st==BC_OK && confirmed)st=mapping_recheck(s,schemas,pv,mv,&source,e);
    yyjson_mut_doc *d=st==BC_OK?bi_doc(s->allocator):NULL;yyjson_mut_val *v=d?yyjson_val_mut_copy(d,mv):NULL;
    bool ok=v && yyjson_mut_obj_put(v,yyjson_mut_str(d,"id"),yyjson_mut_strcpy(d,m->id)) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"created_at"),yyjson_mut_strcpy(d,m->created_at)) && yyjson_mut_obj_put(v,yyjson_mut_str(d,"created_by"),yyjson_mut_strcpy(d,s->subject)) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"previous_revision"),pin(d,mv)) && yyjson_mut_obj_put(v,yyjson_mut_str(d,"status"),yyjson_mut_strcpy(d,confirmed?"confirmed":"rejected")) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"reason"),yyjson_val_mut_copy(d,get(input,"reason"))) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"accepted_evidence_hashes"),yyjson_val_mut_copy(d,get(input,"accepted_evidence_hashes"))) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"accepted_transfer_subject_hashes"),yyjson_val_mut_copy(d,get(input,"accepted_transfer_subject_hashes"))) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"confirmed_by"),confirmed?yyjson_mut_strcpy(d,s->subject):yyjson_mut_null(d)) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"confirmed_at"),confirmed?yyjson_mut_strcpy(d,m->created_at):yyjson_mut_null(d));
    if(st==BC_OK)st=ok?bi_seal(s->allocator,d,v,"content_hash","record",out,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=bc_schema_validate_ex(schemas,"ifc_rt","IdentityMappingRevision",yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    if(st==BC_OK)st=permission(s,true,true,e);
    if(st==BC_OK)st=store_json(s,project,"ifc_rt","IdentityMappingRevision",yyjson_doc_get_root(out->doc),NULL,e);
    if(st==BC_OK && confirmed)st=confirmation_actor(s,project,yyjson_doc_get_root(out->doc),bi_text(input,"reason"),e);
    if(st==BC_OK && capture.doc)st=ir_capture_link(s,project,"IdentityMappingRevision",yyjson_doc_get_root(out->doc),yyjson_doc_get_root(capture.doc),e);
    if(st==BC_OK)st=private_head(s,project,"identity_mapping",bi_text(pv,"id"),"IdentityMappingRevision",mv,yyjson_doc_get_root(out->doc),e);
    yyjson_mut_doc_free(d);bc_json_free(&proposal);bc_json_free(&preview);bc_json_free(&capture);bi_ifc_replacement_source_free(s->allocator,&source);if(st!=BC_OK)bc_json_free(out);return st;
}
BcStatus ir_protocol_load(BcStore *s,BcSchemaRegistry *schemas,const char *kind,const char *id,BcJson *out,char project[37],BcError *e) {
    return protocol(s,schemas,kind,id,out,project,e);
}
BcStatus ir_exact(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *family,const char *kind,yyjson_val *ref,BcJson *out,BcError *e) {
    return exact(s,schemas,project,family,kind,ref,true,out,e);
}
BcStatus ir_mapping_current(BcStore *s,const char *project,const char *preview,yyjson_val *mapping,BcError *e) {
    return current_mapping(s,project,preview,mapping,e);
}
BcStatus ir_mapping_recheck(BcStore *s,BcSchemaRegistry *schemas,yyjson_val *preview,yyjson_val *proposal,const IrSource *source,BcError *e) {
    return mapping_recheck(s,schemas,preview,proposal,source,e);
}
BcStatus ir_artifact_refs_check(BcStore *s,BcArtifactStore *fs,const char *project,yyjson_val *refs,BcError *e) {
    yyjson_arr_iter it=yyjson_arr_iter_with(refs);yyjson_val *ref;BcStatus st=BC_OK;
    while(st==BC_OK && (ref=yyjson_arr_iter_next(&it)))st=artifact_access(s,fs,project,ref,NULL,e);
    return st;
}
BcStatus ir_confirmation_actor_check(BcStore *s,const char *project,yyjson_val *mapping,BcError *e) {
    PGresult *r=NULL;BcJson actor={0};BcStatus st=bi_sql(s,"SELECT raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='ifc_rt' AND kind='ReplacementConfirmationActor' AND id=$3::uuid",3,(const char *[]){s->workspace,project,bi_text(mapping,"id")},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_CONFIRMATION_ACTOR_ISSUER_BINDING");
    if(st==BC_OK)st=bi_bytea(s,r,0,0,&actor,e);
    yyjson_val *v=yyjson_doc_get_root(actor.doc);
    if(st==BC_OK)st=integrity(s,NULL,"ifc_rt","ReplacementConfirmationActor",v,PQgetvalue(r,0,1),false,e);
    if(st==BC_OK && (!is(v,"actor_iss",s->issuer) || !is(v,"actor_sub",s->subject) || !pin_equal(get(v,"mapping_revision"),mapping)))st=bi_error(e,BC_INVALID_INPUT,"IFC_CONFIRMATION_ACTOR_ISSUER_BINDING");
    PQclear(r);bc_json_free(&actor);return st;
}
BcStatus ir_check_time(BcStore *s,IrSource *source,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT to_char(clock_timestamp() AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"')",0,NULL,NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)==1)(void)snprintf(source->checked_at,sizeof(source->checked_at),"%s",PQgetvalue(r,0,0));
    else if(st==BC_OK)st=bi_error(e,BC_STORAGE_FAILURE,"IFC_REPLACEMENT_CLOCK");
    PQclear(r);return st;
}
BcStatus ir_capture_read(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,const char *kind,yyjson_val *owner,bool current,BcJson *out,BcError *e) {
    BcRecordRef ref=record_ref("ifc_rt",kind,owner,NULL);bool found=false;
    BcStatus st=bc_epd_source_capture_read(s,schemas,fs,project,&ref,out,&found,e);
    if(st==BC_OK && current && !found)st=bi_error(e,BC_CONFLICT,"IFC_EPD_SOURCE_CAPTURE_REQUIRED");
    if(st==BC_OK && current)st=bc_epd_source_capture_check(s,schemas,fs,project,yyjson_doc_get_root(out->doc),e);
    return st;
}
BcStatus ir_capture_link(BcStore *s,const char *project,const char *kind,yyjson_val *owner,yyjson_val *capture,BcError *e) {
    BcRecordRef ref=record_ref("ifc_rt",kind,owner,NULL);
    return bc_epd_source_capture_link(s,project,&ref,capture,e);
}
BcStatus ir_capture_store(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,const char *kind,yyjson_val *owner,const IrSource *source,BcError *e) {
    char id[37];BcStatus st=bi_uuid(bi_text(owner,"id"),"epd-source-capture",id,e);BcJson capture={0};
    BcEpdSourceSetMetadata metadata={id,bi_text(owner,"created_at"),s->subject};
    if(st==BC_OK)st=bc_epd_source_capture_store(s,schemas,fs,project,yyjson_doc_get_root(source->declarations.doc),yyjson_doc_get_root(source->epd_source_sets.doc),&metadata,&capture,e);
    if(st==BC_OK)st=ir_capture_link(s,project,kind,owner,yyjson_doc_get_root(capture.doc),e);
    bc_json_free(&capture);return st;
}
