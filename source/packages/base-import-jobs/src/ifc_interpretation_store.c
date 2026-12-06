#include "bc/ifc_interpretation.h"
#include "bc/ifc_quantities.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IFC_CLOSURE_LIMIT 8192u
#define IFC_CLOSURE_BYTES (8u * 1024u * 1024u)
static yyjson_val *get(yyjson_val *v,const char *key) { return yyjson_obj_get(v,key); }
static bool is(yyjson_val *v,const char *key,const char *text) { return !strcmp(bi_text(v,key),text); }
static bool nullish(yyjson_val *v) { return !v || yyjson_is_null(v); }
static bool same_pin(yyjson_val *a,yyjson_val *b) {
    return nullish(a)?nullish(b):b && is(a,"id",bi_text(b,"id")) && is(a,"content_hash",bi_text(b,"content_hash"));
}
static BcStatus permission(BcStore *s,bool write,BcError *e) {
    if(!s || !s->authorized || !s->in_transaction)return bi_error(e,BC_INVALID_INPUT,"IFC_AUTHORIZATION_REQUIRED");
    BcRole saved=s->role;BcStatus st=bc_store_require_role(s,write?BC_ROLE_EDITOR:BC_ROLE_READ,e);
    if(st==BC_OK && write)st=bc_store_require_role(s,BC_ROLE_REVIEWER,e);
    if(st==BC_OK)s->role=write?BC_ROLE_EDITOR:saved;
    return st;
}
static BcStatus integrity(BcStore *s,BcSchemaRegistry *schemas,const char *family,const char *kind,
                           yyjson_val *v,const char *hash,BcError *e) {
    BcStatus st=bc_schema_validate(schemas,family,kind,v,e);char actual[65];
    if(st==BC_OK)st=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,v,"record",actual,e);
    if(st==BC_OK && (strcmp(actual,hash) || !is(v,"workspace_id",s->workspace) ||
        (strcmp(kind,"ReviewDecision") && !is(v,"content_hash",actual))))
        st=bi_error(e,BC_STORAGE_FAILURE,"IFC_RECORD_INTEGRITY");
    return st;
}
static BcStatus exact(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *family,
                       const char *kind,yyjson_val *pin,BcJson *out,BcError *e) {
    if(!bi_id(bi_text(pin,"id")) || !bi_hash(bi_text(pin,"content_hash")))return bi_error(e,BC_INVALID_INPUT,"IFC_REFERENCE_INVALID");
    BcRecordRef ref={family,kind,bi_text(pin,"id"),bi_text(pin,"content_hash"),"record"};BcString bytes={0};
    BcStatus st=bc_store_record_get(s,project,&ref,&bytes,e);
    if(st==BC_OK)st=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,out,e);
    if(st==BC_OK)st=integrity(s,schemas,family,kind,yyjson_doc_get_root(out->doc),ref.hash,e);
    bc_string_free(&bytes);if(st!=BC_OK)bc_json_free(out);return st;
}
static BcStatus current_resource(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *resource,
                                  BcJson *out,BcError *e) {
    char slot[100];(void)snprintf(slot,sizeof(slot),"resource.%s",resource);
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT r.raw_bytes,r.content_hash FROM carbon.heads h JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid "
        "AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind=$3 AND h.slot_id=$2::uuid "
        "AND r.kind='RevisionedResource' AND octet_length(r.raw_bytes)<=8388608",3,
        (const char *[]){s->workspace,project,slot},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)>1)st=bi_error(e,BC_STORAGE_FAILURE,"IFC_RESOURCE_AMBIGUOUS");
    if(st==BC_OK && PQntuples(r)==1)st=bi_bytea(s,r,0,0,out,e);
    if(st==BC_OK && out->doc)st=integrity(s,schemas,"base","RevisionedResource",yyjson_doc_get_root(out->doc),PQgetvalue(r,0,1),e);
    PQclear(r);return st;
}
static BcStatus verify_source(BcStore *s,BcArtifactStore *fs,const char *project,yyjson_val *dataset,BcError *e) {
    const char *import=bi_text(get(dataset,"import_provenance"),"import_id");PGresult *r=NULL;
    BcStatus st=bi_sql(s,"SELECT 1 FROM carbon.base_import_intents i JOIN carbon.base_import_receipts r "
        "USING(workspace_id,project_id,import_id) WHERE i.workspace_id=$1::uuid AND i.project_id=$2::uuid "
        "AND i.import_id=$3::uuid AND i.dataset_id=$4::uuid AND i.import_kind='ifc'",4,
        (const char *[]){s->workspace,project,import,bi_text(dataset,"dataset_id")},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_SOURCE_IMPORT_NOT_ACCEPTED");
    PQclear(r);
    if(st==BC_OK)st=bi_sources_verify(s,fs,project,import,e);
    return st;
}
typedef struct {
    BcJson *documents;
    BcScenarioRecord *records;
    size_t count,bytes;
} Pool;
static const char *known_kind(const char *kind) {
    static const char *kinds[]={"DatasetManifest","ModelRevision","ElementRevision","MaterialUseRevision","QuantityObservation",
        "Evidence","ModuleRegistryRevision","MethodologyProfileRevision","ApplicationRequirementSet","ReviewDecision"};
    for(size_t i=0;i<sizeof(kinds)/sizeof(kinds[0]);i++)if(!strcmp(kind,kinds[i]))return kinds[i];
    return NULL;
}
static void pool_free(BcAllocator *a,Pool *p) {
    for(size_t i=0;i<p->count;i++)bc_json_free(p->documents+i);
    bc_free(a,p->documents);bc_free(a,p->records);memset(p,0,sizeof(*p));
}
static yyjson_val *pool_find(Pool *p,const char *kind,const char *id) {
    for(size_t i=0;i<p->count;i++)if(!strcmp(p->records[i].definition,kind) && is(p->records[i].value,"id",id))return p->records[i].value;
    return NULL;
}
static BcStatus pool_add(BcStore *s,BcSchemaRegistry *schemas,Pool *p,const char *kind,const char *hash,
                          BcJson *doc,BcError *e) {
    const char *stable=known_kind(kind);yyjson_val *value=yyjson_doc_get_root(doc->doc);
    if(!stable || p->count>=IFC_CLOSURE_LIMIT)return bi_error(e,BC_RESOURCE_LIMIT,"IFC_CLOSURE_LIMIT");
    BcStatus st=integrity(s,schemas,"base",stable,value,hash,e);yyjson_val *old=pool_find(p,kind,bi_text(value,"id"));
    if(st==BC_OK && old && !bc_json_equal(old,value))st=bi_error(e,BC_CONFLICT,"IFC_SOURCE_REVISION_AMBIGUOUS");
    if(st==BC_OK && !old) {
        p->documents[p->count]=*doc;*doc=(BcJson){0};
        p->records[p->count++]=(BcScenarioRecord){stable,value};
    }
    return st;
}
static const char source_cte[]=
    "WITH RECURSIVE a(namespace,kind,id,hash) AS(SELECT namespace,kind,id,content_hash FROM carbon.records "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND kind='DatasetManifest' "
    "AND id=$3::uuid AND content_hash=$4 UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash "
    "FROM carbon.record_edges e JOIN a ON(a.namespace,a.kind,a.id,a.hash)="
    "(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid "
    "AND e.project_id=$2::uuid AND e.target_namespace='base') ";
static BcStatus load_pool(BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *dataset,
                           Pool *p,BcError *e) {
    p->documents=bc_alloc(s->allocator,IFC_CLOSURE_LIMIT*sizeof(*p->documents));
    p->records=bc_alloc(s->allocator,IFC_CLOSURE_LIMIT*sizeof(*p->records));
    if(!p->documents || !p->records)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    memset(p->documents,0,IFC_CLOSURE_LIMIT*sizeof(*p->documents));
    const char *params[]={s->workspace,project,bi_text(dataset,"id"),bi_text(dataset,"content_hash")};
    char sql[3000];PGresult *r=NULL;
    (void)snprintf(sql,sizeof(sql),"%s SELECT count(*),COALESCE(sum(octet_length(r.raw_bytes)),0) FROM a JOIN carbon.records r "
        "ON(r.namespace,r.kind,r.id,r.content_hash)=(a.namespace,a.kind,a.id,a.hash) WHERE r.workspace_id=$1::uuid "
        "AND r.project_id=$2::uuid",source_cte);
    BcStatus st=bi_sql(s,sql,4,params,NULL,NULL,&r,e);
    if(st==BC_OK && (strtoull(PQgetvalue(r,0,0),NULL,10)>IFC_CLOSURE_LIMIT-512u ||
        strtoull(PQgetvalue(r,0,1),NULL,10)>IFC_CLOSURE_BYTES))st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_CLOSURE_LIMIT");
    PQclear(r);r=NULL;
    (void)snprintf(sql,sizeof(sql),"%s SELECT r.kind,r.content_hash,r.raw_bytes FROM a JOIN carbon.records r "
        "ON(r.namespace,r.kind,r.id,r.content_hash)=(a.namespace,a.kind,a.id,a.hash) WHERE r.workspace_id=$1::uuid "
        "AND r.project_id=$2::uuid ORDER BY r.kind,r.id",source_cte);
    if(st==BC_OK)st=bi_sql(s,sql,4,params,NULL,NULL,&r,e);
    for(int i=0;st==BC_OK && i<PQntuples(r);i++) {
        BcJson v={0};st=bi_bytea(s,r,i,2,&v,e);
        if(st==BC_OK)st=pool_add(s,schemas,p,PQgetvalue(r,i,0),PQgetvalue(r,i,1),&v,e);
        bc_json_free(&v);
    }
    PQclear(r);r=NULL;
    (void)snprintf(sql,sizeof(sql),"%s SELECT r.content_hash,r.raw_bytes FROM a JOIN carbon.heads h ON "
        "h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='review.Evidence' "
        "AND h.slot_id=a.id JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) JOIN carbon.record_edges e ON "
        "(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) AND e.relation='subject' "
        "AND(e.target_namespace,e.target_kind,e.target_id,e.target_hash)=(a.namespace,a.kind,a.id,a.hash) "
        "WHERE a.namespace='base' AND a.kind='Evidence' AND r.kind='ReviewDecision' ORDER BY r.id LIMIT 513",source_cte);
    if(st==BC_OK)st=bi_sql(s,sql,4,params,NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)>512)st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_REVIEW_LIMIT");
    for(int i=0;st==BC_OK && i<PQntuples(r);i++) {
        BcJson v={0};st=bi_bytea(s,r,i,1,&v,e);
        if(st==BC_OK)st=pool_add(s,schemas,p,"ReviewDecision",PQgetvalue(r,i,0),&v,e);
        bc_json_free(&v);
    }
    PQclear(r);return st;
}
static BcStatus load_profile(BcStore *s,BcSchemaRegistry *schemas,Pool *p,yyjson_val *project,
                              BcJson *profile,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT raw_bytes,content_hash FROM carbon.library_records WHERE "
        "workspace_id=$1::uuid AND namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid "
        "AND octet_length(raw_bytes)<=2097152 FOR SHARE",2,
        (const char *[]){s->workspace,bi_text(project,"methodology_profile_revision_id")},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_PROFILE_NOT_AVAILABLE");
    if(st==BC_OK)st=bi_bytea(s,r,0,0,profile,e);
    if(st==BC_OK)st=integrity(s,schemas,"base","MethodologyProfileRevision",yyjson_doc_get_root(profile->doc),PQgetvalue(r,0,1),e);
    PQclear(r);
    if(st==BC_OK) {
        yyjson_val *registry=get(yyjson_doc_get_root(profile->doc),"module_registry");
        yyjson_val *current=pool_find(p,"ModuleRegistryRevision",bi_text(registry,"id"));
        if(!current || !bc_json_equal(current,registry))st=bi_error(e,BC_CONFLICT,"IFC_PROFILE_REGISTRY_CHANGED");
    }
    return st;
}
static BcStatus active_checks(BcStore *s,const char *project,yyjson_val *input,yyjson_val *current,
                               BcError *e) {
    const char *p[]={s->workspace,project,bi_text(current,"id"),bi_text(current,"content_hash"),
        bi_text(get(input,"model_revision"),"id"),bi_text(get(input,"model_revision"),"content_hash"),
        bi_text(get(input,"source_material_use_revision"),"id")};PGresult *r=NULL;
    BcStatus st=bi_sql(s,"SELECT count(*),count(*) FILTER(WHERE e.target_namespace='base' AND "
        "e.target_kind='ModelRevision' AND e.target_id=$5::uuid AND e.target_hash=$6) FROM carbon.record_edges e "
        "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace='base' AND "
        "e.source_kind='Project' AND e.source_id=$3::uuid AND e.source_hash=$4 AND e.relation='active_model'",6,p,NULL,NULL,&r,e);
    if(st==BC_OK && (strcmp(PQgetvalue(r,0,0),"1") || strcmp(PQgetvalue(r,0,1),"1")))
        st=bi_error(e,BC_CONFLICT,"IFC_ACTIVE_MODEL_CHANGED_OR_AMBIGUOUS");
    PQclear(r);r=NULL;
    if(st==BC_OK)st=bi_sql(s,"SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='ifc_rt' AND slot_kind='source_material_use' AND slot_id=$3::uuid",3,
        (const char *[]){s->workspace,project,p[6]},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r))st=bi_error(e,BC_CONFLICT,"IFC_SOURCE_MATERIAL_ALREADY_INTERPRETED");
    PQclear(r);r=NULL;
    /* Current mapping dependencies must be reconsidered explicitly; historical
     * mappings and scenarios remain immutable and are not current inputs. */
    if(st==BC_OK)st=bi_sql(s,"WITH RECURSIVE a(namespace,kind,id,hash) AS(SELECT namespace,record_kind,record_id,content_hash "
        "FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND "
        "(slot_kind='mapping' OR slot_kind LIKE 'resource.%') UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash "
        "FROM carbon.record_edges e JOIN a ON(a.namespace,a.kind,a.id,a.hash)="
        "(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid) "
        "SELECT 1 FROM a JOIN carbon.records r ON(r.namespace,r.kind,r.id,r.content_hash)=(a.namespace,a.kind,a.id,a.hash) "
        "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' AND r.kind='MappingDecision' "
        "AND r.projection->>'material_use_id'=$3 LIMIT 1",3,(const char *[]){s->workspace,project,p[6]},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r))st=bi_error(e,BC_CONFLICT,"IFC_CURRENT_MAPPING_DEPENDENCY");
    PQclear(r);return st;
}
static BcStatus application(BcStore *s,BcSchemaRegistry *schemas,const char *project,Pool *pool,
                             yyjson_val *material,BcError *e) {
    BcJson resource={0};BcStatus st=current_resource(s,schemas,project,"application_requirements",&resource,e);
    yyjson_val *source=pool_find(pool,"ApplicationRequirementSet",bi_text(material,"application_requirements_revision_id"));
    size_t matches=0;yyjson_arr_iter it=yyjson_arr_iter_with(get(yyjson_doc_get_root(resource.doc),"payload"));yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it)))if(source && bc_json_equal(v,source))matches++;
    if(st==BC_OK && matches!=1)st=bi_error(e,BC_CONFLICT,"IFC_APPLICATION_REQUIREMENTS_CHANGED");
    bc_json_free(&resource);return st;
}
static BcStatus artifact_summary(BcStore *s,yyjson_val *dataset,BcJson *out,BcError *e) {
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *array=d?yyjson_mut_arr(d):NULL;bool ok=array!=NULL;
    yyjson_arr_iter it=yyjson_arr_iter_with(get(dataset,"artifacts"));yyjson_val *v;
    while(ok && (v=yyjson_arr_iter_next(&it))) {
        yyjson_mut_val *item=yyjson_mut_obj(d);const char *keys[]={"artifact_id","content_hash","media_type","redistribution"};
        ok=item!=NULL;for(size_t i=0;ok && i<4;i++)ok=bi_copy(d,item,keys[i],get(v,keys[i]));
        ok=ok && yyjson_mut_arr_append(array,item);
    }
    BcStatus st=ok?bi_freeze(s->allocator,d,array,IFC_CLOSURE_BYTES,out,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);return st;
}
static BcRecordRef ref(const char *family,const char *kind,yyjson_val *v) {
    return (BcRecordRef){family,kind,bi_text(v,"id"),bi_text(v,"content_hash"),"record"};
}
static BcStatus store_value(BcStore *s,const char *project,const char *family,const char *kind,yyjson_val *v,
                            const char *external_hash,BcError *e) {
    if(nullish(v))return BC_OK;
    BcRecordRef r=ref(family,kind,v);if(external_hash)r.hash=external_hash;
    BcString bytes={0};BcStatus st=bi_bytes(s->allocator,v,IFC_CLOSURE_BYTES,&bytes,e);
    if(st==BC_OK)st=bc_store_record_put(s,project,&r,(BcStringView){bytes.data,bytes.len},e);
    bc_string_free(&bytes);return st;
}
static BcStatus link_value(BcStore *s,const char *project,const BcRecordRef *from,const char *relation,
                           const char *kind,yyjson_val *v,BcError *e) {
    BcRecordRef to=ref("base",kind,v);return bc_store_link(s,project,from,relation,&to,e);
}
static BcStatus copy_edges(BcStore *s,const char *project,const BcRecordRef *old,const BcRecordRef *next,
                           const BcRecordRef *excluded,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT relation,target_namespace,target_kind,target_id,target_hash FROM carbon.record_edges "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace=$3 AND source_kind=$4 "
        "AND source_id=$5::uuid AND source_hash=$6",6,
        (const char *[]){s->workspace,project,old->namespace_name,old->kind,old->id,old->hash},NULL,NULL,&r,e);
    for(int i=0;st==BC_OK && i<PQntuples(r);i++) {
        BcRecordRef target={PQgetvalue(r,i,1),PQgetvalue(r,i,2),PQgetvalue(r,i,3),PQgetvalue(r,i,4),"record"};
        /* The captured support context is import provenance. Following it from
         * an active dataset would reintroduce its historical Project/datasets
         * as effective calculation inputs. The immutable source dataset keeps
         * that capture; the receipt pins the source dataset without an edge. */
        if(!strcmp(next->kind,"DatasetManifest") && !strcmp(PQgetvalue(r,i,0),"ifc_support_context"))continue;
        if(excluded && !strcmp(target.namespace_name,excluded->namespace_name) && !strcmp(target.kind,excluded->kind) &&
           !strcmp(target.id,excluded->id) && !strcmp(target.hash,excluded->hash))continue;
        st=bc_store_link(s,project,next,PQgetvalue(r,i,0),&target,e);
    }
    PQclear(r);return st;
}
static BcStatus publish_values(BcStore *s,BcSchemaRegistry *schemas,const char *project,
                                const BcIfcInterpretationSource *source,yyjson_val *publication,bool quantitative,BcError *e) {
    yyjson_val *receipt=get(publication,"receipt"),*q=get(publication,"quantity"),*mu=get(publication,"material_use"),
        *selection=get(publication,"selection"),*resource=get(publication,"quantity_resource"),
        *dataset=get(publication,"dataset"),*next_project=get(publication,"project");
    const char *keys[]={"material_use","quantity","selection","review","quantity_resource","dataset","project","receipt"};
    const char *receipt_kind=quantitative?"QuantityInterpretationReceipt":"Receipt";
    const char *kinds[]={"MaterialUseRevision","QuantityObservation","QuantitySelection","ReviewDecision","RevisionedResource","DatasetManifest","Project",receipt_kind};
    BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK && i<sizeof(keys)/sizeof(keys[0]);i++)st=store_value(s,project,i==7?"ifc_rt":"base",kinds[i],
        get(publication,keys[i]),i==3?bi_text(get(receipt,"quantity_review_revision"),"content_hash"):NULL,e);
    BcRecordRef old_dataset=ref("base","DatasetManifest",source->dataset),new_dataset=ref("base","DatasetManifest",dataset),
        old_mu=ref("base","MaterialUseRevision",source->material_use),new_mu=ref("base","MaterialUseRevision",mu),
        old_project=ref("base","Project",source->project),new_project=ref("base","Project",next_project),
        receipt_ref=ref("ifc_rt",receipt_kind,receipt);
    if(st==BC_OK)st=copy_edges(s,project,&old_dataset,&new_dataset,&old_mu,e);
    BcRecordRef replaced_quantity={0};
    for(size_t i=0;i<source->record_count;i++)
        if(!strcmp(source->records[i].definition,"QuantityObservation") &&
           is(source->records[i].value,"id",bi_text(source->material_use,"quantity_observation_id")))
            replaced_quantity=ref("base","QuantityObservation",source->records[i].value);
    if(st==BC_OK && !nullish(q) && !replaced_quantity.id)st=bi_error(e,BC_INVALID_INPUT,"IFC_SOURCE_QUANTITY_EDGE_MISSING");
    if(st==BC_OK)st=copy_edges(s,project,&old_mu,&new_mu,!nullish(q)?&replaced_quantity:NULL,e);
    /* Replace the old MU's quantity edge when inclusion picks another source.
     * Copy only structural dependencies; the old ambiguous quantity must not
     * compete with the explicit new selection in the effective material use. */
    if(st==BC_OK && !nullish(q)) {
        st=link_value(s,project,&new_mu,"quantity_observation_id","QuantityObservation",q,e);
    }
    if(st==BC_OK)st=link_value(s,project,&new_dataset,"material_use","MaterialUseRevision",mu,e);
    if(st==BC_OK && !nullish(q))st=link_value(s,project,&new_dataset,"quantity","QuantityObservation",q,e);
    if(st==BC_OK && !nullish(q)) {
        BcRecordRef old_q=ref("base","QuantityObservation",source->quantity),new_q=ref("base","QuantityObservation",q);
        st=copy_edges(s,project,&old_q,&new_q,NULL,e);
        if(st==BC_OK && quantitative && source->quantity_derivation) {
            BcRecordRef proof_ref=ref("ifc_rt","QuantityDerivationProof",source->quantity_derivation);
            st=bc_store_link(s,project,&new_q,"ifc_quantity_derivation",&proof_ref,e);
            if(st==BC_OK)st=bc_store_link(s,project,&receipt_ref,"ifc_quantity_derivation",&proof_ref,e);
        }
        BcRecordRef selection_ref=ref("base","QuantitySelection",selection);
        if(st==BC_OK)st=bc_store_link(s,project,&selection_ref,"quantity_observation_id",&new_q,e);
        if(st==BC_OK)st=bc_store_link(s,project,&selection_ref,"material_use_id",&new_mu,e);
        BcRecordRef review_ref={"base","ReviewDecision",bi_text(get(receipt,"quantity_review_revision"),"id"),
            bi_text(get(receipt,"quantity_review_revision"),"content_hash"),"record"};
        if(st==BC_OK)st=bc_store_link(s,project,&review_ref,"subject",&new_q,e);
        BcSlot review_slot={"base","review.QuantityObservation",new_q.id};
        if(st==BC_OK)st=bc_store_head_cas(s,project,&review_slot,NULL,&review_ref,e);
        BcRecordRef resource_ref=ref("base","RevisionedResource",resource),old_resource=ref("base","RevisionedResource",source->quantity_resource);
        if(st==BC_OK && source->quantity_resource)st=copy_edges(s,project,&old_resource,&resource_ref,NULL,e);
        if(st==BC_OK)st=bc_store_link(s,project,&resource_ref,"quantity",&new_q,e);
        if(st==BC_OK)st=bc_store_link(s,project,&resource_ref,"selection",&selection_ref,e);
        BcSlot resource_slot={"base","resource.quantity_selections",project};
        if(st==BC_OK)st=bc_store_head_cas(s,project,&resource_slot,source->quantity_resource?&old_resource:NULL,&resource_ref,e);
    }
    if(st==BC_OK)st=copy_edges(s,project,&old_project,&new_project,&old_dataset,e);
    if(st==BC_OK)st=bc_store_link(s,project,&new_project,"dataset",&new_dataset,e);
    BcSlot dataset_slot={"base","dataset",bi_text(dataset,"dataset_id")},project_slot={"base","project",project},
        guard_slot={"ifc_rt","source_material_use",old_mu.id};
    if(st==BC_OK)st=bc_store_head_cas(s,project,&dataset_slot,&old_dataset,&new_dataset,e);
    if(st==BC_OK)st=bc_store_head_cas(s,project,&project_slot,&old_project,&new_project,e);
    if(st==BC_OK)st=bc_store_head_cas(s,project,&guard_slot,NULL,&receipt_ref,e);
    if(st==BC_OK)st=bc_jobs_support_refresh(s,schemas,project,e);
    return st;
}
static BcStatus interpretation_publish(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,
                                       yyjson_val *input,const BcIfcInterpretationMetadata *m,bool quantitative,BcJson *receipt,BcError *e) {
    if(receipt)*receipt=(BcJson){0};
    if(!s || !schemas || !fs || !bi_id(project) || !input || !m || !receipt)return bi_error(e,BC_INVALID_INPUT,"IFC_INTERPRETATION_ARGUMENT");
    BcStatus st=permission(s,true,e);
    if(st==BC_OK)st=bc_schema_validate(schemas,"ifc_rt",quantitative?"QuantityInterpretationInput":"Input",input,e);
    if(st==BC_OK)st=bi_lock_project(s,project,e);
    BcJson current={0},dataset={0},resource={0},profile={0},artifacts={0},publication={0},derivation={0};Pool pool={0};
    if(st==BC_OK)st=bi_project(s,project,&current,e);
    yyjson_val *cv=yyjson_doc_get_root(current.doc);
    if(st==BC_OK && (!same_pin(get(input,"expected_project_revision"),cv) || !is(cv,"status","active")))
        st=bi_error(e,BC_CONFLICT,"IFC_STALE_PROJECT");
    if(st==BC_OK)st=active_checks(s,project,input,cv,e);
    if(st==BC_OK)st=exact(s,schemas,project,"base","DatasetManifest",get(input,"source_dataset_revision"),&dataset,e);
    yyjson_val *dv=yyjson_doc_get_root(dataset.doc);
    if(st==BC_OK)st=verify_source(s,fs,project,dv,e);
    if(st==BC_OK)st=current_resource(s,schemas,project,"quantity_selections",&resource,e);
    if(st==BC_OK && !same_pin(get(input,"expected_quantity_resource_revision"),yyjson_doc_get_root(resource.doc)))
        st=bi_error(e,BC_CONFLICT,"IFC_QUANTITY_RESOURCE_CHANGED");
    yyjson_arr_iter existing=yyjson_arr_iter_with(get(get(yyjson_doc_get_root(resource.doc),"payload"),"selections"));yyjson_val *selected;
    while(st==BC_OK && (selected=yyjson_arr_iter_next(&existing)))
        if(is(selected,"material_use_id",bi_text(get(input,"source_material_use_revision"),"id")))
            st=bi_error(e,BC_CONFLICT,"IFC_EXISTING_QUANTITY_SELECTION");
    if(st==BC_OK)st=load_pool(s,schemas,project,dv,&pool,e);
    if(st==BC_OK)st=load_profile(s,schemas,&pool,cv,&profile,e);
    BcIfcInterpretationSource source={.project=cv,.dataset=dv,.profile=yyjson_doc_get_root(profile.doc),
        .quantity_resource=yyjson_doc_get_root(resource.doc),.records=pool.records,.record_count=pool.count};
    source.model=pool_find(&pool,"ModelRevision",bi_text(get(input,"model_revision"),"id"));
    source.material_use=pool_find(&pool,"MaterialUseRevision",bi_text(get(input,"source_material_use_revision"),"id"));
    source.element=pool_find(&pool,"ElementRevision",bi_text(source.material_use,"element_revision_id"));
    source.quantity=pool_find(&pool,"QuantityObservation",bi_text(get(input,"selected_quantity_revision"),"id"));
    if(st==BC_OK && quantitative && !nullish(get(input,"quantity_derivation_revision")))
        st=exact(s,schemas,project,"ifc_rt","QuantityDerivationProof",get(input,"quantity_derivation_revision"),&derivation,e);
    source.quantity_derivation=yyjson_doc_get_root(derivation.doc);
    if(st==BC_OK && (!source.model || !source.material_use || !source.element))st=bi_error(e,BC_INVALID_INPUT,"IFC_SOURCE_CORE_NOT_OWNED");
    if(st==BC_OK)st=application(s,schemas,project,&pool,source.material_use,e);
    if(st==BC_OK)st=artifact_summary(s,dv,&artifacts,e);
    source.artifacts=yyjson_doc_get_root(artifacts.doc);
    if(st==BC_OK)st=quantitative?bc_ifc_quantity_interpretation_build(s->allocator,schemas,s->workspace,s->subject,input,&source,m,&publication,e):
        bc_ifc_interpretation_build(s->allocator,schemas,s->workspace,s->subject,input,&source,m,&publication,e);
    if(st==BC_OK)st=publish_values(s,schemas,project,&source,yyjson_doc_get_root(publication.doc),quantitative,e);
    if(st==BC_OK) {
        yyjson_mut_doc *d=bi_doc(s->allocator);
        if(!d)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        else st=bi_freeze(s->allocator,d,yyjson_val_mut_copy(d,get(yyjson_doc_get_root(publication.doc),"receipt")),IFC_CLOSURE_BYTES,receipt,e);
        yyjson_mut_doc_free(d);
    }
    pool_free(s->allocator,&pool);bc_json_free(&current);bc_json_free(&dataset);bc_json_free(&resource);bc_json_free(&profile);
    bc_json_free(&artifacts);bc_json_free(&publication);bc_json_free(&derivation);
    if(st!=BC_OK)bc_json_free(receipt);
    return st;
}
BcStatus bc_ifc_interpretation_publish(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,
    yyjson_val *input,const BcIfcInterpretationMetadata *m,BcJson *receipt,BcError *e) {
    return interpretation_publish(s,schemas,fs,project,input,m,false,receipt,e);
}
BcStatus bc_ifc_quantity_interpretation_publish(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,
    yyjson_val *input,const BcIfcInterpretationMetadata *m,BcJson *receipt,BcError *e) {
    return interpretation_publish(s,schemas,fs,project,input,m,true,receipt,e);
}
static BcStatus interpretation_get(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,
                                   const char *kind,BcJson *receipt,char project[37],BcError *e) {
    if(receipt)*receipt=(BcJson){0};
    if(project)project[0]=0;
    if(!s || !schemas || !fs || !bi_id(id) || !receipt || !project)return bi_error(e,BC_INVALID_INPUT,"IFC_RECEIPT_ARGUMENT");
    BcStatus st=permission(s,false,e);PGresult *r=NULL;
    if(st==BC_OK)st=bi_sql(s,"SELECT project_id,raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND namespace='ifc_rt' AND kind=$3 AND id=$2::uuid AND octet_length(raw_bytes)<=8388608 LIMIT 2",3,
        (const char *[]){s->workspace,id,kind},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_RECEIPT_NOT_FOUND_OR_AMBIGUOUS");
    if(st==BC_OK) {
        (void)snprintf(project,37,"%s",PQgetvalue(r,0,0));st=bi_bytea(s,r,0,1,receipt,e);
        if(st==BC_OK)st=integrity(s,schemas,"ifc_rt",kind,yyjson_doc_get_root(receipt->doc),PQgetvalue(r,0,2),e);
    }
    PQclear(r);r=NULL;BcJson dataset={0};
    if(st==BC_OK)st=bi_sql(s,"SELECT 1 FROM carbon.projects WHERE workspace_id=$1::uuid AND id=$2::uuid AND NOT archived FOR SHARE",2,
        (const char *[]){s->workspace,project},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_INVALID_INPUT,"IFC_PROJECT_UNAVAILABLE");
    PQclear(r);
    yyjson_val *value=yyjson_doc_get_root(receipt->doc);
    if(st==BC_OK && !strcmp(kind,"QuantityDerivationProof")) {
        st=bi_sources_verify(s,fs,project,bi_text(value,"import_id"),e);
        if(st==BC_OK && !is(get(value,"quantity"),"id",id))st=bi_error(e,BC_INVALID_INPUT,"IFC_QUANTITY_DERIVATION_ID_BINDING");
        BcJson q={0};
        if(st==BC_OK) {BcRecordRef rref=ref("base","QuantityObservation",get(value,"quantity"));BcString raw={0};st=bc_store_record_get(s,project,&rref,&raw,e);if(st==BC_OK)st=bc_json_parse(s->allocator,raw.data,raw.len,NULL,&q,e);bc_string_free(&raw);}
        if(st==BC_OK && !bc_json_equal(yyjson_doc_get_root(q.doc),get(value,"quantity")))st=bi_error(e,BC_STORAGE_FAILURE,"IFC_QUANTITY_DERIVATION_SOURCE_INTEGRITY");
        bc_json_free(&q);
    } else {
        if(st==BC_OK)st=exact(s,schemas,project,"base","DatasetManifest",get(value,"source_dataset_revision"),&dataset,e);
        if(st==BC_OK)st=verify_source(s,fs,project,yyjson_doc_get_root(dataset.doc),e);
    }
    bc_json_free(&dataset);if(st!=BC_OK)bc_json_free(receipt);return st;
}
BcStatus bc_ifc_interpretation_get(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,BcJson *out,char project[37],BcError *e) {
    return interpretation_get(s,schemas,fs,id,"Receipt",out,project,e);
}
BcStatus bc_ifc_quantity_interpretation_get(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,BcJson *out,char project[37],BcError *e) {
    return interpretation_get(s,schemas,fs,id,"QuantityInterpretationReceipt",out,project,e);
}
BcStatus bc_ifc_quantity_derivation_get(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,BcJson *out,char project[37],BcError *e) {
    return interpretation_get(s,schemas,fs,id,"QuantityDerivationProof",out,project,e);
}
