#define _POSIX_C_SOURCE 200809L
#include "bc/declared_maintenance_store.h"
#include "bc/canonical.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static yyjson_val *f(yyjson_val *v,const char *k){return yyjson_obj_get(v,k);}
static const char *s(yyjson_val *v,const char *k){const char *p=yyjson_get_str(f(v,k));return p?p:"";}
static bool same(yyjson_val *a,yyjson_val *b){return a&&b&&bc_json_equal(a,b);}
static bool pin_same(yyjson_val *ref,yyjson_val *v){return same(f(ref,"id"),f(v,"id"))&&same(f(ref,"content_hash"),f(v,"content_hash"));}
static BcStatus fail(BcError *e,BcStatus st,const char *code){return bc_error(e,st,code,"declared_maintenance","Exact maintenance source custody is unavailable");}
static BcStatus sql(BcStore *store,const char *query,int count,const char *const *args,PGresult **out,BcError *e){
    *out=PQexecParams(store->connection,query,count,NULL,args,NULL,NULL,0);
    if(!*out||(PQresultStatus(*out)!=PGRES_TUPLES_OK&&PQresultStatus(*out)!=PGRES_COMMAND_OK)){
        PQclear(*out);*out=NULL;return fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_DATABASE");
    }
    return BC_OK;
}
static BcStatus freeze(BcStore *store,yyjson_mut_doc *doc,BcJson *out,BcError *e){
    size_t n=0;char *raw=doc?yyjson_mut_write(doc,0,&n):NULL;
    if(!raw)return fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    BcStatus st=bc_json_parse(store->allocator,raw,n,NULL,out,e);free(raw);
    return st;
}
static BcStatus validate(BcStore *store,BcSchemaRegistry *schemas,const char *definition,yyjson_val *v,const char *expected,BcError *e){
    BcStatus st=bc_schema_validate(schemas,"maintenance_rt",definition,v,e);char hash[65];
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,v,"record",hash,e);
    if(st==BC_OK&&(strcmp(hash,s(v,"content_hash"))||(expected&&strcmp(expected,hash))||strcmp(store->workspace,s(v,"workspace_id"))))
        st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_RECORD_INTEGRITY");
    return st;
}
static BcStatus sources(BcStore *store,BcArtifactStore *fs,const char *project,yyjson_val *rows,BcError *e){
    if(!fs)return fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_ARTIFACT_STORE_REQUIRED");
    BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(rows);i++){
        yyjson_val *v=yyjson_arr_get(rows,i);PGresult *r=NULL;
        const char *p[]={store->workspace,project,s(v,"artifact_id"),s(v,"sha256"),store->issuer,store->subject};
        st=sql(store,"WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR SHARE) SELECT a.byte_length::text FROM carbon.artifacts a WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a",6,p,&r,e);
        if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
        BcArtifact artifact={0};
        if(st==BC_OK){
            char *end=NULL;errno=0;unsigned long long n=strtoull(PQgetvalue(r,0,0),&end,10);
            BcStringView declared=bc_json_number(f(v,"byte_length"));
            if(errno||!end||*end||!n||n>16777216u||declared.len!=strlen(PQgetvalue(r,0,0))||memcmp(declared.data,PQgetvalue(r,0,0),declared.len))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_ARTIFACT_METADATA");
            else artifact.byte_length=(uint64_t)n;
        }
        if(st==BC_OK)(void)snprintf(artifact.sha256,sizeof(artifact.sha256),"%s",s(v,"sha256"));
        int fd=-1;if(st==BC_OK)st=bc_artifact_open_verified(fs,&artifact,&fd,e);if(fd>=0)(void)close(fd);
        PQclear(r);
    }
    return st;
}
static BcStatus heads(BcStore *store,const char *project,yyjson_val *values,BcError *e){
    BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(values);i++){
        yyjson_val *v=yyjson_arr_get(values,i),*ref=f(v,"revision");PGresult *r=NULL;
        st=sql(store,"SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$3 AND slot_kind=$4 AND slot_id=$5::uuid AND record_kind=$6 AND record_id=$7::uuid AND content_hash=$8 FOR SHARE",8,
            (const char *[]){store->workspace,project,s(v,"namespace"),s(v,"slot_kind"),s(v,"slot_id"),s(v,"kind"),s(ref,"id"),s(ref,"content_hash")},&r,e);
        if(st==BC_OK&&PQntuples(r)!=1)st=fail(e,BC_CONFLICT,"MAINTENANCE_SOURCE_CAPTURE_CHANGED");
        PQclear(r);
    }
    return st;
}
static BcStatus record(BcStore *store,const char *project,const char *kind,yyjson_val *v,BcError *e){
    BcString raw={0};BcStatus st=bc_canonical_encode(store->allocator,BC_CANONICAL_BASE,v,"",&raw,e);
    BcRecordRef ref={"base",kind,s(v,"id"),s(v,"content_hash"),"record"};
    if(st==BC_OK)st=bc_store_record_put(store,project,&ref,(BcStringView){raw.data,raw.len},e);
    bc_string_free(&raw);
    return st;
}
static BcStatus source_link(BcStore *store,const char *project,const BcRecordRef *owner,const char *ns,const char *kind,yyjson_val *ref,BcError *e){
    char hash[65];const char *expected=s(ref,"content_hash");
    if(!strcmp(ns,"base")&&!strcmp(kind,"ReviewDecision")){
        BcStatus st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,ref,"record",hash,e);
        if(st!=BC_OK)return st;
        expected=hash;
    }
    BcRecordRef target={ns,kind,s(ref,"id"),expected,"record"};
    return bc_store_link(store,project,owner,"source",&target,e);
}
static BcStatus envelope_link(BcStore *store,const char *project,const BcRecordRef *owner,yyjson_val *envelope,BcError *e){
    if(!envelope||yyjson_is_null(envelope))return BC_OK;
    yyjson_val *sel=f(envelope,"selection"),*review=f(sel,"acceptance_revision");
    BcStatus st=source_link(store,project,owner,"whole_life",s(sel,"definition"),f(sel,"revision"),e);
    if(st==BC_OK)st=source_link(store,project,owner,"whole_life","ExtensionResourceRevision",f(sel,"resource_revision"),e);
    if(st==BC_OK)st=source_link(store,project,owner,"whole_life",s(review,"kind"),f(review,"revision"),e);
    return st;
}
static BcStatus scope_witness(BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *binding,BcError *e){
    yyjson_val *context=f(binding,"base_context"),*scope=f(context,"assessment_scope"),*resources=f(context,"resource_revisions"),*witness=NULL;char hash[65];
    BcStatus st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,scope,"record",hash,e);
    if(st==BC_OK&&strcmp(hash,s(scope,"content_hash")))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_SCOPE_WITNESS");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(resources);i++){
        yyjson_val *v=yyjson_arr_get(resources,i);
        if(strcmp(s(v,"resource_type"),"assessment_scope")||strcmp(s(f(v,"payload"),"id"),s(scope,"id")))continue;
        if(witness)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_SCOPE_WITNESS");
        witness=v;
    }
    if(st==BC_OK&&!witness)st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_SCOPE_WITNESS");
    BcRecordRef ref={"base","RevisionedResource",s(witness,"id"),s(witness,"content_hash"),"record"};BcString raw={0};BcJson original={0};
    if(st==BC_OK)st=bc_store_record_get(store,project,&ref,&raw,e);
    if(st==BC_OK)st=bc_json_parse(store->allocator,raw.data,raw.len,NULL,&original,e);
    bc_string_free(&raw);yyjson_val *v=yyjson_doc_get_root(original.doc);char actual[65];
    if(st==BC_OK)st=bc_schema_validate(schemas,"base","RevisionedResource",v,e);
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,v,"record",actual,e);
    if(st==BC_OK&&strcmp(actual,ref.hash))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_SCOPE_WITNESS");
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,f(v,"payload"),"record",actual,e);
    if(st==BC_OK&&(strcmp(s(v,"resource_type"),"assessment_scope")||strcmp(actual,hash)||strcmp(s(f(v,"payload"),"id"),s(scope,"id"))))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_SCOPE_WITNESS");
    bc_json_free(&original);return st;
}
static bool covered_head(yyjson_val *binding,const char *ns,const char *kind,yyjson_val *ref,const char *slot,yyjson_val *slot_id){
    yyjson_val *values=f(binding,"current_heads");
    for(size_t i=0;i<yyjson_arr_size(values);i++){
        yyjson_val *head=yyjson_arr_get(values,i);
        if(!strcmp(s(head,"namespace"),ns)&&!strcmp(s(head,"kind"),kind)&&pin_same(f(head,"revision"),ref)&&
            (!slot||!strcmp(s(head,"slot_kind"),slot))&&(!slot_id||same(f(head,"slot_id"),slot_id)))return true;
    }
    return false;
}
static BcStatus envelope_coverage(yyjson_val *binding,yyjson_val *envelope,BcError *e){
    if(!envelope||yyjson_is_null(envelope))return BC_OK;
    yyjson_val *sel=f(envelope,"selection"),*review=f(sel,"acceptance_revision");char slot[128];
    (void)snprintf(slot,sizeof(slot),"review.%s",s(sel,"definition"));
    if(!covered_head(binding,"whole_life","ExtensionResourceRevision",f(sel,"resource_revision"),NULL,NULL)||
       !covered_head(binding,"whole_life",s(review,"kind"),f(review,"revision"),slot,f(f(sel,"revision"),"id")))
        return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_HEAD_REQUIRED");
    return BC_OK;
}
static BcStatus coverage(BcStore *store,yyjson_val *binding,BcError *e){
    yyjson_val *base=f(binding,"base_context"),*sel=f(binding,"selection"),*project=f(base,"project_revision");
    if(!covered_head(binding,"base","Project",project,"project",f(binding,"project_id"))||
       !covered_head(binding,"base","RevisionedResource",f(binding,"lifecycle_resource_revision"),NULL,NULL)||
       !covered_head(binding,"base","MappingDecision",f(sel,"mapping_revision"),NULL,NULL))
        return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_HEAD_REQUIRED");
    const char *keys[]={"quantity_revision","mapping_revision","impact_revision"};
    const char *scopes[]={"quantity_value","mapping","impact_value"};
    const char *kinds[]={"QuantityObservation","MappingDecision","ImpactObservation"};
    yyjson_val *reviews=f(base,"review_decisions"),*evidence=f(base,"evidence");
    for(size_t group=0;group<4;group++){
        size_t count=group<3?1:yyjson_arr_size(evidence);
        for(size_t i=0;i<count;i++){
            yyjson_val *subject=group<3?f(sel,keys[group]):yyjson_arr_get(evidence,i);const char *scope=group<3?scopes[group]:"evidence_anchor",*kind=group<3?kinds[group]:"Evidence";
            yyjson_val *review=NULL;
            for(size_t j=0;j<yyjson_arr_size(reviews);j++){
                yyjson_val *v=yyjson_arr_get(reviews,j);
                if(same(f(v,"subject_id"),f(subject,"id"))&&!strcmp(s(v,"approval_scope"),scope))review=v;
            }
            if(!review)return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_HEAD_REQUIRED");
            char hash[65],slot[128];BcStatus st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,review,"record",hash,e);if(st!=BC_OK)return st;
            (void)snprintf(slot,sizeof(slot),"review.%s",kind);bool found=false;
            for(size_t j=0;j<yyjson_arr_size(f(binding,"current_heads"));j++){
                yyjson_val *v=yyjson_arr_get(f(binding,"current_heads"),j),*ref=f(v,"revision");
                if(!strcmp(s(v,"namespace"),"base")&&!strcmp(s(v,"kind"),"ReviewDecision")&&!strcmp(s(v,"slot_kind"),slot)&&
                   same(f(v,"slot_id"),f(subject,"id"))&&same(f(ref,"id"),f(review,"id"))&&!strcmp(s(ref,"content_hash"),hash))found=true;
            }
            if(!found)return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_HEAD_REQUIRED");
        }
    }
    for(size_t i=0;i<yyjson_arr_size(evidence);i++){
        yyjson_val *v=yyjson_arr_get(evidence,i);bool found=false;
        for(size_t j=0;j<yyjson_arr_size(f(binding,"source_artifacts"));j++){
            yyjson_val *artifact=yyjson_arr_get(f(binding,"source_artifacts"),j);
            if(same(f(artifact,"artifact_id"),f(v,"source_document_id"))&&same(f(artifact,"sha256"),f(v,"source_content_hash")))found=true;
        }
        if(!found)return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CAPTURE_SOURCE_REQUIRED");
    }
    yyjson_val *records=f(binding,"source_records");BcStatus st=envelope_coverage(binding,f(records,"aggregate"),e);
    if(st==BC_OK)st=envelope_coverage(binding,f(records,"equipment"),e);
    if(st==BC_OK)st=envelope_coverage(binding,f(records,"source_factor"),e);
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(records,"events"));i++)st=envelope_coverage(binding,yyjson_arr_get(f(records,"events"),i),e);
    return st;
}
BcStatus bc_declared_maintenance_binding_publish(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *binding,BcError *e){
    BcStatus st=bc_store_require_role(store,BC_ROLE_EDITOR,e);if(st==BC_OK)st=bc_store_require_role(store,BC_ROLE_REVIEWER,e);
    if(st==BC_OK)st=validate(store,schemas,"Binding",binding,NULL,e);
    if(st==BC_OK&&strcmp(project,s(binding,"project_id")))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_PROJECT_SCOPE");
    if(st==BC_OK)st=coverage(store,binding,e);
    if(st==BC_OK)st=scope_witness(store,schemas,project,binding,e);
    if(st==BC_OK)st=heads(store,project,f(binding,"current_heads"),e);
    if(st==BC_OK)st=sources(store,fs,project,f(binding,"source_artifacts"),e);
    BcJson projection={0};if(st==BC_OK)st=bc_declared_maintenance_project(store->allocator,schemas,binding,NULL,NULL,NULL,&projection,e);bc_json_free(&projection);
    if(st==BC_OK)st=record(store,project,"DeclaredMaintenanceBinding",binding,e);
    BcRecordRef owner={"base","DeclaredMaintenanceBinding",s(binding,"id"),s(binding,"content_hash"),"record"};
    yyjson_val *context=f(binding,"base_context");
    const char *arrays[]={"resource_revisions","material_uses","quantity_observations","product_revisions","mapping_decisions","factor_observations","declaration_revisions","review_decisions","evidence"};
    const char *kinds[]={"RevisionedResource","MaterialUseRevision","QuantityObservation","ProductRevision","MappingDecision","ImpactObservation","DeclarationRevision","ReviewDecision","Evidence"};
    for(size_t i=0;st==BC_OK&&i<sizeof(arrays)/sizeof(arrays[0]);i++)for(size_t j=0;st==BC_OK&&j<yyjson_arr_size(f(context,arrays[i]));j++)st=source_link(store,project,&owner,"base",kinds[i],yyjson_arr_get(f(context,arrays[i]),j),e);
    const char *roots[]={"project_revision","methodology_profile","assessment_scope","lifecycle_plan"};
    const char *root_kinds[]={"Project","MethodologyProfileRevision","AssessmentScope","LifecyclePlan"};
    for(size_t i=0;st==BC_OK&&i<4;i++)if(i!=2)st=source_link(store,project,&owner,"base",root_kinds[i],f(context,roots[i]),e);
    yyjson_val *records=f(binding,"source_records");
    if(st==BC_OK)st=envelope_link(store,project,&owner,f(records,"aggregate"),e);
    if(st==BC_OK)st=envelope_link(store,project,&owner,f(records,"equipment"),e);
    if(st==BC_OK)st=envelope_link(store,project,&owner,f(records,"source_factor"),e);
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(records,"events"));i++)st=envelope_link(store,project,&owner,yyjson_arr_get(f(records,"events"),i),e);
    yyjson_val *resource=f(binding,"lifecycle_resource_revision");BcRecordRef parent={"base","RevisionedResource",s(resource,"id"),s(resource,"content_hash"),"record"};
    if(st==BC_OK)st=bc_store_link(store,project,&parent,"maintenance_binding",&owner,e);
    return st;
}
BcStatus bc_declared_maintenance_binding_read(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,const BcRecordRef *ref,bool current,BcJson *out,BcError *e){
    *out=(BcJson){0};BcString raw={0};BcStatus st=bc_store_record_get(store,project,ref,&raw,e);
    if(st==BC_OK)st=bc_json_parse(store->allocator,raw.data,raw.len,NULL,out,e);
    bc_string_free(&raw);
    yyjson_val *v=yyjson_doc_get_root(out->doc);
    if(st==BC_OK)st=validate(store,schemas,"Binding",v,ref->hash,e);
    if(st==BC_OK&&strcmp(project,s(v,"project_id")))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_PROJECT_SCOPE");
    if(st==BC_OK)st=coverage(store,v,e);
    if(st==BC_OK)st=scope_witness(store,schemas,project,v,e);
    if(st==BC_OK)st=sources(store,fs,project,f(v,"source_artifacts"),e);
    if(st==BC_OK&&current)st=heads(store,project,f(v,"current_heads"),e);
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
BcStatus bc_declared_maintenance_bindings_load(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *resources,BcJson *out,BcError *e){
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *array=doc?yyjson_mut_arr(doc):NULL;if(doc)yyjson_mut_doc_set_root(doc,array);
    BcStatus st=array?BC_OK:fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(resources);i++){
        yyjson_val *resource=yyjson_arr_get(resources,i);if(strcmp(s(resource,"resource_type"),"lifecycle_plan"))continue;
        PGresult *r=NULL;st=sql(store,"SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' AND source_kind='RevisionedResource' AND source_id=$3::uuid AND source_hash=$4 AND relation='maintenance_binding' AND target_namespace='base' AND target_kind='DeclaredMaintenanceBinding' LIMIT 2",4,(const char *[]){store->workspace,project,s(resource,"id"),s(resource,"content_hash")},&r,e);
        if(st==BC_OK&&PQntuples(r)>1)st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_BINDING_AMBIGUOUS");
        BcJson binding={0};
        if(st==BC_OK&&PQntuples(r)==1){BcRecordRef ref={"base","DeclaredMaintenanceBinding",PQgetvalue(r,0,0),PQgetvalue(r,0,1),"record"};st=bc_declared_maintenance_binding_read(store,schemas,fs,project,&ref,false,&binding,e);}
        if(st==BC_OK&&binding.doc&&!yyjson_mut_arr_append(array,yyjson_val_mut_copy(doc,yyjson_doc_get_root(binding.doc))))st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
        bc_json_free(&binding);
        PQclear(r);
    }
    if(st==BC_OK)st=freeze(store,doc,out,e);
    yyjson_mut_doc_free(doc);
    return st;
}
static bool copy(yyjson_mut_doc *doc,yyjson_mut_val *v,const char *k,yyjson_val *value){return value&&yyjson_mut_obj_add_val(doc,v,k,yyjson_val_mut_copy(doc,value));}
static BcStatus finish_record(BcStore *store,yyjson_mut_doc *doc,BcJson *out,BcError *e){
    BcJson temporary={0};BcStatus st=freeze(store,doc,&temporary,e);char hash[65];
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(temporary.doc),"record",hash,e);
    if(st==BC_OK&&!yyjson_mut_obj_add_strcpy(doc,yyjson_mut_doc_get_root(doc),"content_hash",hash))st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    if(st==BC_OK)st=freeze(store,doc,out,e);
    bc_json_free(&temporary);
    return st;
}
BcStatus bc_declared_maintenance_capture_store(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *candidates,yyjson_val *base,const BcDeclaredMaintenanceMetadata *meta,BcJson *out,BcError *e){
    *out=(BcJson){0};if(!yyjson_arr_size(candidates))return BC_OK;
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=doc?yyjson_mut_obj(doc):NULL,*refs=doc?yyjson_mut_arr(doc):NULL,*hs=doc?yyjson_mut_arr(doc):NULL,*artifacts=doc?yyjson_mut_arr(doc):NULL;
    if(doc)yyjson_mut_doc_set_root(doc,v);
    BcStatus st=v&&refs&&hs&&artifacts?BC_OK:fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    bool ok=st==BC_OK&&yyjson_mut_obj_add_strcpy(doc,v,"id",meta->id)&&yyjson_mut_obj_add_strcpy(doc,v,"workspace_id",store->workspace)&&yyjson_mut_obj_add_strcpy(doc,v,"project_id",project)&&yyjson_mut_obj_add_strcpy(doc,v,"created_at",meta->created_at)&&yyjson_mut_obj_add_strcpy(doc,v,"created_by",meta->created_by)&&yyjson_mut_obj_add_val(doc,v,"binding_revisions",refs)&&yyjson_mut_obj_add_val(doc,v,"current_heads",hs)&&yyjson_mut_obj_add_val(doc,v,"source_artifacts",artifacts);
    if(ok)ok=yyjson_mut_obj_add_val(doc,v,"input_hash",f(base,"input_hash")?yyjson_val_mut_copy(doc,f(base,"input_hash")):yyjson_mut_null(doc));
    if(st==BC_OK&&!ok)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(candidates);i++){
        yyjson_val *binding=yyjson_arr_get(candidates,i);if(!pin_same(f(binding,"plan_revision"),f(base,"lifecycle_plan")))continue;
        bool resource_selected=false;
        for(size_t j=0;j<yyjson_arr_size(f(base,"resource_revisions"));j++)if(pin_same(f(binding,"lifecycle_resource_revision"),yyjson_arr_get(f(base,"resource_revisions"),j)))resource_selected=true;
        if(!resource_selected)continue;
        st=heads(store,project,f(binding,"current_heads"),e);if(st==BC_OK)st=sources(store,fs,project,f(binding,"source_artifacts"),e);
        yyjson_mut_val *pin=yyjson_mut_obj(doc);ok=pin&&copy(doc,pin,"id",f(binding,"id"))&&copy(doc,pin,"content_hash",f(binding,"content_hash"))&&yyjson_mut_arr_append(refs,pin);
        const char *arrays[]={"current_heads","source_artifacts"};yyjson_mut_val *targets[]={hs,artifacts};
        for(size_t j=0;ok&&j<2;j++)for(size_t k=0;ok&&k<yyjson_arr_size(f(binding,arrays[j]));k++)ok=yyjson_mut_arr_append(targets[j],yyjson_val_mut_copy(doc,yyjson_arr_get(f(binding,arrays[j]),k)));
        if(st==BC_OK&&!ok)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    }
    if(st==BC_OK&&yyjson_mut_arr_size(refs))st=finish_record(store,doc,out,e);
    if(st==BC_OK&&out->doc)st=validate(store,schemas,"Capture",yyjson_doc_get_root(out->doc),NULL,e);
    if(st==BC_OK&&out->doc)st=record(store,project,"DeclaredMaintenanceCapture",yyjson_doc_get_root(out->doc),e);
    yyjson_val *capture=yyjson_doc_get_root(out->doc);BcRecordRef owner={"base","DeclaredMaintenanceCapture",s(capture,"id"),s(capture,"content_hash"),"record"};
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(capture,"binding_revisions"));i++)st=source_link(store,project,&owner,"base","DeclaredMaintenanceBinding",yyjson_arr_get(f(capture,"binding_revisions"),i),e);
    yyjson_mut_doc_free(doc);if(st!=BC_OK)bc_json_free(out);
    return st;
}
static BcStatus capture_bindings(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *capture,bool current,BcJson *out,BcError *e){
    BcStatus st=validate(store,schemas,"Capture",capture,NULL,e);
    if(st==BC_OK&&strcmp(project,s(capture,"project_id")))st=fail(e,BC_INVALID_INPUT,"MAINTENANCE_PROJECT_SCOPE");
    if(st==BC_OK)st=sources(store,fs,project,f(capture,"source_artifacts"),e);
    if(st==BC_OK&&current)st=heads(store,project,f(capture,"current_heads"),e);
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *array=doc?yyjson_mut_arr(doc):NULL;if(doc)yyjson_mut_doc_set_root(doc,array);
    if(st==BC_OK&&!array)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(f(capture,"binding_revisions"));i++){
        yyjson_val *pin=yyjson_arr_get(f(capture,"binding_revisions"),i);BcRecordRef ref={"base","DeclaredMaintenanceBinding",s(pin,"id"),s(pin,"content_hash"),"record"};BcJson binding={0};
        st=bc_declared_maintenance_binding_read(store,schemas,fs,project,&ref,current,&binding,e);
        if(st==BC_OK&&!yyjson_mut_arr_append(array,yyjson_val_mut_copy(doc,yyjson_doc_get_root(binding.doc))))st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
        bc_json_free(&binding);
    }
    if(st==BC_OK)st=freeze(store,doc,out,e);
    yyjson_mut_doc_free(doc);
    return st;
}
BcStatus bc_declared_maintenance_capture_check(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *capture,yyjson_val *base,BcError *e){
    BcJson bindings={0};BcStatus st=capture_bindings(store,schemas,fs,project,capture,true,&bindings,e);
    if(st==BC_OK&&base){
        if(f(capture,"input_hash")&&!yyjson_is_null(f(capture,"input_hash"))&&!same(f(capture,"input_hash"),f(base,"input_hash")))st=fail(e,BC_CONFLICT,"MAINTENANCE_CAPTURE_INPUT_CHANGED");
        if(st==BC_OK)st=bc_declared_maintenance_gate_bundle(store->allocator,schemas,yyjson_doc_get_root(bindings.doc),base,NULL,NULL,e);
    }
    bc_json_free(&bindings);
    return st;
}
BcStatus bc_declared_maintenance_capture_link(BcStore *store,const char *project,const BcRecordRef *owner,yyjson_val *capture,BcError *e){
    if(!capture)return BC_OK;
    BcRecordRef ref={"base","DeclaredMaintenanceCapture",s(capture,"id"),s(capture,"content_hash"),"record"};
    return bc_store_link(store,project,owner,"maintenance_source_capture",&ref,e);
}
BcStatus bc_declared_maintenance_capture_read(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,const BcRecordRef *owner,BcJson *out,bool *found,BcError *e){
    *out=(BcJson){0};*found=false;PGresult *r=NULL;
    BcStatus st=sql(store,"SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace=$3 AND source_kind=$4 AND source_id=$5::uuid AND source_hash=$6 AND relation='maintenance_source_capture' AND target_namespace='base' AND target_kind='DeclaredMaintenanceCapture' LIMIT 2",6,(const char *[]){store->workspace,project,owner->namespace_name,owner->kind,owner->id,owner->hash},&r,e);
    if(st==BC_OK&&PQntuples(r)>1)st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CAPTURE_AMBIGUOUS");
    if(st==BC_OK&&PQntuples(r)==1){
        BcRecordRef ref={"base","DeclaredMaintenanceCapture",PQgetvalue(r,0,0),PQgetvalue(r,0,1),"record"};BcString raw={0};
        st=bc_store_record_get(store,project,&ref,&raw,e);if(st==BC_OK)st=bc_json_parse(store->allocator,raw.data,raw.len,NULL,out,e);
    bc_string_free(&raw);
        if(st==BC_OK)st=validate(store,schemas,"Capture",yyjson_doc_get_root(out->doc),ref.hash,e);
        BcJson bindings={0};if(st==BC_OK)st=capture_bindings(store,schemas,fs,project,yyjson_doc_get_root(out->doc),false,&bindings,e);bc_json_free(&bindings);
        if(st==BC_OK)*found=true;
    }
    PQclear(r);if(st!=BC_OK)bc_json_free(out);
    return st;
}
