#include "bc/ifc_interpretation.h"
#include "bc/ifc_quantities.h"
#include "bc/decimal.h"
#include "bc/calculation.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IFC_INTERPRETATION_BYTES (8u * 1024u * 1024u)
static yyjson_val *get(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static bool is(yyjson_val *v, const char *key, const char *value) { return !strcmp(bi_text(v,key),value); }
static bool nullish(yyjson_val *v) { return !v || yyjson_is_null(v); }
static bool pin_equal(yyjson_val *pin, yyjson_val *record) {
    return nullish(pin) ? nullish(record) : record && is(pin,"id",bi_text(record,"id")) &&
           is(pin,"content_hash",bi_text(record,"content_hash"));
}
static yyjson_mut_val *pin(yyjson_mut_doc *d, yyjson_val *record) {
    if(nullish(record))return yyjson_mut_null(d);
    yyjson_mut_val *v=yyjson_mut_obj(d);
    return v && bi_copy(d,v,"id",get(record,"id")) && bi_copy(d,v,"content_hash",get(record,"content_hash"))?v:NULL;
}
static bool put(yyjson_mut_doc *d,yyjson_mut_val *v,const char *key,const char *text) {
    return yyjson_mut_obj_put(v,yyjson_mut_str(d,key),yyjson_mut_strcpy(d,text));
}
static BcStatus reject(BcError *e,const char *code) { return bi_error(e,BC_INVALID_INPUT,code); }
static uint64_t version(yyjson_val *v) {
    BcStringView n=bc_json_number(v);uint64_t value=0;
    if(!n.data || !n.len || n.len>16)return 0;
    for(size_t i=0;i<n.len;i++) {
        if(n.data[i]<'0' || n.data[i]>'9')return 0;
        value=value*10u+(uint64_t)(n.data[i]-'0');
    }
    return value && value<9007199254740991ULL?value:0;
}
static BcStatus checked(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,const char *kind,
                         yyjson_val *record,BcError *e) {
    BcStatus st=bc_schema_validate(schemas,"base",kind,record,e);char digest[65];
    if(st==BC_OK)st=bc_canonical_digest(a,BC_CANONICAL_BASE,record,"record",digest,e);
    if(st==BC_OK && (!is(record,"workspace_id",workspace) || !is(record,"content_hash",digest)))
        st=reject(e,"IFC_INTERPRETATION_SOURCE_INTEGRITY");
    return st;
}
static yyjson_val *find(const BcIfcInterpretationSource *s,const char *kind,const char *id) {
    yyjson_val *found=NULL;
    for(size_t i=0;i<s->record_count;i++)
        if(!strcmp(s->records[i].definition,kind) && is(s->records[i].value,"id",id)) {
            if(found)return NULL;
            found=s->records[i].value;
        }
    return found;
}
static bool in_section(yyjson_val *dataset,const char *kind,yyjson_val *record) {
    size_t count=0;yyjson_arr_iter it=yyjson_arr_iter_with(get(dataset,"sections"));yyjson_val *section;
    while((section=yyjson_arr_iter_next(&it)))if(is(section,"kind",kind)) {
        yyjson_arr_iter refs=yyjson_arr_iter_with(get(section,"record_refs"));yyjson_val *ref;
        while((ref=yyjson_arr_iter_next(&refs)))if(pin_equal(ref,record))count++;
    }
    return count==1;
}
static BcStatus source_evidence(BcAllocator *a,BcSchemaRegistry *schemas,const BcIfcInterpretationSource *s,
                                 yyjson_val *q,BcError *e) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(q,"evidence_ids"));yyjson_val *id;BcStatus st=BC_OK;
    while(st==BC_OK && (id=yyjson_arr_iter_next(&it))) {
        yyjson_val *ev=find(s,"Evidence",yyjson_get_str(id));BcJson dependencies={0};
        if(!ev || !in_section(s->dataset,"evidence",ev))st=reject(e,"IFC_QUANTITY_EVIDENCE_NOT_OWNED");
        if(st==BC_OK)st=bc_scenario_review_dependencies(a,schemas,s->records,s->record_count,s->artifacts,
                                                        "Evidence",ev,&dependencies,e);
        size_t accepted=0;
        for(size_t i=0;st==BC_OK && i<s->record_count;i++) {
            yyjson_val *r=s->records[i].value;
            if(strcmp(s->records[i].definition,"ReviewDecision") || !is(r,"subject_id",yyjson_get_str(id)))continue;
            st=bc_schema_validate(schemas,"base","ReviewDecision",r,e);
            if(st==BC_OK && is(r,"decision","accepted") && is(r,"subject_type","evidence_anchor") &&
               is(r,"approval_scope","evidence_anchor") && pin_equal(get(r,"subject_revision"),ev) &&
               is(r,"subject_content_hash",bi_text(ev,"content_hash")) &&
               is(r,"interpreted_value_hash",bi_text(ev,"content_hash")) &&
               bc_json_equal(get(r,"dependency_hashes"),yyjson_doc_get_root(dependencies.doc)))accepted++;
        }
        if(st==BC_OK && accepted!=1)st=reject(e,"IFC_EXACT_EVIDENCE_REVIEW_REQUIRED");
        bc_json_free(&dependencies);
    }
    return st;
}
static BcStatus prerequisites(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,
                               yyjson_val *input,const BcIfcInterpretationSource *s,bool quantitative,BcError *e) {
    BcStatus st=bc_schema_validate(schemas,"ifc_rt",quantitative?"QuantityInterpretationInput":"Input",input,e);
    const char *kinds[]={"Project","DatasetManifest","ModelRevision","ElementRevision","MaterialUseRevision","MethodologyProfileRevision"};
    yyjson_val *values[]={s->project,s->dataset,s->model,s->element,s->material_use,s->profile};
    for(size_t i=0;st==BC_OK && i<sizeof(values)/sizeof(values[0]);i++)st=checked(a,schemas,workspace,kinds[i],values[i],e);
    if(st==BC_OK && (!pin_equal(get(input,"expected_project_revision"),s->project) ||
       !pin_equal(get(input,"source_dataset_revision"),s->dataset) || !pin_equal(get(input,"model_revision"),s->model) ||
       !pin_equal(get(input,"source_material_use_revision"),s->material_use) ||
       !pin_equal(get(input,"expected_quantity_resource_revision"),s->quantity_resource)))
        st=reject(e,"IFC_INTERPRETATION_PIN_MISMATCH");
    if(st==BC_OK && (!is(s->project,"status","active") || !is(s->dataset,"state","accepted") ||
       !is(s->material_use,"inclusion","unresolved") ||
       !is(s->project,"methodology_profile_revision_id",bi_text(s->profile,"id")) ||
       !is(s->material_use,"element_revision_id",bi_text(s->element,"id")) ||
       !pin_equal(get(s->element,"model_revision"),s->model) ||
       !in_section(s->dataset,"material_use",s->material_use) || !in_section(s->dataset,"element_revision",s->element) ||
       !in_section(s->dataset,"model_revision",s->model)))st=reject(e,"IFC_INTERPRETATION_SOURCE_BINDING");
    if(st==BC_OK && get(s->material_use,"fraction") && !is(s->material_use,"fraction","1"))
        st=bi_error(e,BC_CAPABILITY_UNAVAILABLE,"IFC_FRACTION_INTERPRETATION_UNAVAILABLE");
    size_t active=0;yyjson_arr_iter it=yyjson_arr_iter_with(get(s->project,"active_dataset_revision_refs"));yyjson_val *ref;
    while((ref=yyjson_arr_iter_next(&it)))if(pin_equal(ref,s->dataset))active++;
    if(st==BC_OK && active!=1)st=reject(e,"IFC_DATASET_NOT_ACTIVE");
    bool included=is(input,"inclusion","included");
    if(st==BC_OK && included)st=checked(a,schemas,workspace,"QuantityObservation",s->quantity,e);
    bool source_qto=is(s->quantity,"method","ifc_qto") && is(s->quantity,"algorithm_revision","carbon.ifc.exact-qto/1.0.0");
    bool derived=quantitative && (is(s->quantity,"method","geometry") || is(s->quantity,"method","assembly_derivation")) &&
        is(s->quantity,"algorithm_revision","carbon.ifc.filled-orthogonal-solids/1.0.0");
    if(st==BC_OK && included && (!pin_equal(get(input,"selected_quantity_revision"),s->quantity) ||
       !in_section(s->dataset,"quantity",s->quantity) || (!source_qto && !derived) ||
       !is(get(s->quantity,"status"),"review","candidate") || !is(s->quantity,"value_state","known") ||
       !is(s->quantity,"subject_id",bi_text(s->element,"id"))))st=reject(e,"IFC_SELECTED_QUANTITY_NOT_OWNED_KNOWN_SOURCE");
    if(st==BC_OK && included) {
        const char *semantics=bi_text(s->quantity,"quantity_semantics");
        bool volume=!strcmp(semantics,"installed_net_volume") || !strcmp(semantics,"installed_gross_volume");
        bool area=!strcmp(semantics,"installed_net_area") || !strcmp(semantics,"installed_gross_area") ||
            !strcmp(semantics,"installed_net_side_area") || !strcmp(semantics,"installed_gross_side_area") ||
            !strcmp(semantics,"installed_net_footprint_area") || !strcmp(semantics,"installed_gross_footprint_area");
        bool mass=quantitative && (!strcmp(semantics,"installed_net_mass") || !strcmp(semantics,"installed_gross_mass"));
        if(quantitative) {
            area=area || !strcmp(semantics,"installed_net_side_area") || !strcmp(semantics,"installed_gross_side_area") ||
                !strcmp(semantics,"installed_net_footprint_area") || !strcmp(semantics,"installed_gross_footprint_area") || !strcmp(semantics,"installed_total_surface_area");
            volume=volume || !strcmp(semantics,"layer_net_volume") || !strcmp(semantics,"constituent_net_volume") || !strcmp(semantics,"assembly_net_volume");
        }
        yyjson_val *unit=get(s->quantity,"unit"),*registry=get(s->profile,"module_registry");
        size_t matches=0;yyjson_arr_iter units=yyjson_arr_iter_with(get(registry,"units"));yyjson_val *definition;
        while((definition=yyjson_arr_iter_next(&units)))
            if(is(definition,"unit_id",bi_text(unit,"unit_id")) &&
               is(definition,"dimension",volume?"volume":area?"area":mass?"mass":"__unsupported__"))matches++;
        if(!is(unit,"registry_revision_id",bi_text(registry,"id")) || matches!=1 || is(s->quantity,"net_gross","unknown"))
            st=reject(e,"IFC_QUANTITY_PROFILE_UNIT_SEMANTICS_MISMATCH");
        int order=0;
        if(st==BC_OK)st=bc_decimal_compare_numbers(bc_json_string(get(s->quantity,"value")),(BcStringView){"0",1},&order,e);
        if(st==BC_OK && order<0)st=reject(e,"IFC_NEGATIVE_QUANTITY");
        if(st==BC_OK)st=source_evidence(a,schemas,s,s->quantity,e);
    }
    if(st==BC_OK && quantitative && included) {
        yyjson_val *proof=s->quantity_derivation;char digest[65];
        st=bc_schema_validate_ex(schemas,"ifc_rt","QuantityDerivationProof",proof,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
        if(st==BC_OK)st=bc_canonical_digest(a,BC_CANONICAL_BASE,proof,"record",digest,e);
        if(st==BC_OK && (!is(proof,"workspace_id",workspace) || !is(proof,"project_id",bi_text(s->project,"project_id")) ||
           !is(proof,"content_hash",digest) || !pin_equal(get(input,"quantity_derivation_revision"),proof) ||
           !bc_json_equal(get(proof,"quantity"),s->quantity) || !pin_equal(get(proof,"material_use_revision"),s->material_use) ||
           !pin_equal(get(proof,"element_revision"),s->element) || !pin_equal(get(proof,"model_revision"),s->model) ||
           !is(get(proof,"source_artifact"),"id",bi_text(s->model,"source_artifact_id")) ||
           !is(get(proof,"source_artifact"),"content_hash",bi_text(s->model,"source_hash")) ||
           !is(input,"accepted_measurement_semantics",bi_text(proof,"measurement_kind"))))st=reject(e,"IFC_QUANTITY_DERIVATION_PIN_OR_MEASUREMENT_MISMATCH");
        if(st==BC_OK && derived && (!is(s->quantity,"geometry_quality","usable") || !is(proof,"geometry_quality","usable") ||
           nullish(get(proof,"geometry_settings")) || !is(get(proof,"geometry_settings"),"algorithm_revision",bi_text(s->quantity,"algorithm_revision"))))
            st=reject(e,"IFC_QUANTITY_GEOMETRY_NOT_VALIDATED_USABLE");
        size_t matches=0;yyjson_arr_iter refs=yyjson_arr_iter_with(get(proof,"evidence_revisions"));yyjson_val *evidence_ref;
        while(st==BC_OK && (evidence_ref=yyjson_arr_iter_next(&refs))) {
            yyjson_val *ev=find(s,"Evidence",bi_text(evidence_ref,"id"));
            if(!ev || !pin_equal(evidence_ref,ev) || !in_section(s->dataset,"evidence",ev))st=reject(e,"IFC_QUANTITY_DERIVATION_EVIDENCE_PIN");
            yyjson_arr_iter ids=yyjson_arr_iter_with(get(s->quantity,"evidence_ids"));yyjson_val *id;bool owns=false;
            while((id=yyjson_arr_iter_next(&ids)))if(is(ev,"id",yyjson_get_str(id)))owns=true;
            if(!owns && st==BC_OK)st=reject(e,"IFC_QUANTITY_DERIVATION_EVIDENCE_PIN");
            matches++;
        }
        if(st==BC_OK && matches!=yyjson_arr_size(get(s->quantity,"evidence_ids")))st=reject(e,"IFC_QUANTITY_DERIVATION_EVIDENCE_PIN");
    }
    return st;
}
static BcStatus seal(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_mut_doc *d,yyjson_mut_val *v,
                      const char *kind,BcJson *out,BcError *e) {
    BcStatus st=bi_seal(a,d,v,"content_hash","record",out,e);
    if(st==BC_OK)st=bc_schema_validate(schemas,"base",kind,yyjson_doc_get_root(out->doc),e);
    return st;
}
static bool meta(yyjson_mut_doc *d,yyjson_mut_val *v,const char *id,const char *workspace,const char *actor,
                 const BcIfcInterpretationMetadata *m) {
    return put(d,v,"id",id) && put(d,v,"workspace_id",workspace) && put(d,v,"created_at",m->created_at) &&
           put(d,v,"created_by",actor);
}
typedef struct { const char *id,*hash; } Ref;
static int ref_order(const void *a,const void *b) { return strcmp(((const Ref *)a)->id,((const Ref *)b)->id); }
static BcStatus refs_replace(BcAllocator *a,yyjson_mut_doc *d,yyjson_val *old,yyjson_val *removed,
                              yyjson_val *added,yyjson_mut_val **out,BcError *e) {
    size_t n=yyjson_arr_size(old),bytes=0;
    if(n>8192 || !bc_size_multiply(n+1,sizeof(Ref),&bytes))return bi_error(e,BC_RESOURCE_LIMIT,"IFC_RECORD_LIMIT");
    Ref *refs=bc_alloc(a,bytes);if(!refs)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    size_t used=0,found=0;yyjson_arr_iter it=yyjson_arr_iter_with(old);yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it))) {
        if(removed && pin_equal(v,removed)){found++;continue;}
        refs[used++]=(Ref){bi_text(v,"id"),bi_text(v,"content_hash")};
    }
    if(added)refs[used++]=(Ref){bi_text(added,"id"),bi_text(added,"content_hash")};
    qsort(refs,used,sizeof(*refs),ref_order);
    BcStatus st=removed && found!=1?reject(e,"IFC_REPLACED_REFERENCE_NOT_EXACT"):BC_OK;
    *out=yyjson_mut_arr(d);bool ok=*out!=NULL;
    for(size_t i=0;st==BC_OK && ok && i<used;i++) {
        if(i && !strcmp(refs[i-1].id,refs[i].id)){st=reject(e,"IFC_REFERENCE_DUPLICATE");break;}
        yyjson_mut_val *r=yyjson_mut_obj(d);
        ok=r && bi_string(d,r,"id",refs[i].id) && bi_string(d,r,"content_hash",refs[i].hash) && yyjson_mut_arr_append(*out,r);
    }
    if(st==BC_OK && !ok)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    bc_free(a,refs);return st;
}
static BcStatus dataset(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_mut_doc *d,const char *workspace,
                         const char *actor,const BcIfcInterpretationSource *s,const BcIfcInterpretationMetadata *m,
                         yyjson_val *mu,yyjson_val *q,BcJson *out,BcError *e) {
    yyjson_mut_val *root=yyjson_val_mut_copy(d,s->dataset),*sections=yyjson_mut_arr(d);BcStatus st=BC_OK;
    bool ok=root && sections && meta(d,root,m->dataset_revision_id,workspace,actor,m) &&
        put(d,root,"version","ifc-interpretation/1") && yyjson_mut_obj_put(root,yyjson_mut_str(d,"sections"),sections);
    if(!ok)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_arr_iter it=yyjson_arr_iter_with(get(s->dataset,"sections"));yyjson_val *section;
    while(st==BC_OK && (section=yyjson_arr_iter_next(&it))) {
        bool material=is(section,"kind","material_use"),quantity=q && is(section,"kind","quantity");
        if(!material && !quantity) {
            if(!yyjson_mut_arr_append(sections,yyjson_val_mut_copy(d,section)))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
            continue;
        }
        yyjson_mut_val *refs=NULL,*copy=yyjson_val_mut_copy(d,section),*payload=yyjson_mut_obj(d);
        st=refs_replace(a,d,get(section,"record_refs"),material?s->material_use:NULL,material?mu:q,&refs,e);
        if(st==BC_OK && (!copy || !payload || !yyjson_mut_obj_add_val(d,payload,"records",refs)))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        BcJson frozen={0};char hash[65];
        if(st==BC_OK)st=bi_freeze(a,d,payload,IFC_INTERPRETATION_BYTES,&frozen,e);
        if(st==BC_OK)st=bc_canonical_digest(a,BC_CANONICAL_BASE,yyjson_doc_get_root(frozen.doc),"record",hash,e);
        if(st==BC_OK && (!put(d,copy,"section_hash",hash) ||
           !yyjson_mut_obj_put(copy,yyjson_mut_str(d,"record_refs"),yyjson_val_mut_copy(d,get(yyjson_doc_get_root(frozen.doc),"records"))) ||
           !yyjson_mut_obj_put(copy,yyjson_mut_str(d,"record_count"),yyjson_mut_uint(d,yyjson_mut_arr_size(refs))) ||
           !yyjson_mut_arr_append(sections,copy)))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        bc_json_free(&frozen);
    }
    if(st==BC_OK)st=seal(a,schemas,d,root,"DatasetManifest",out,e);
    return st;
}
static BcStatus interpretation_build(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,
                                     const char *actor,yyjson_val *input,const BcIfcInterpretationSource *s,
                                     const BcIfcInterpretationMetadata *m,bool quantitative,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!a || !schemas || !bi_id(workspace) || !actor || !*actor || !input || !s || !m || !out || !m->created_at ||
       (!s->records && s->record_count) || s->record_count>8192)return reject(e,"IFC_INTERPRETATION_ARGUMENT");
    const char *ids[]={m->receipt_id,m->material_use_id,m->quantity_id,m->selection_id,m->review_id,
        m->dataset_revision_id,m->project_revision_id,m->quantity_resource_id};
    for(size_t i=0;i<sizeof(ids)/sizeof(ids[0]);i++) {
        if(!bi_id(ids[i]))return reject(e,"IFC_INTERPRETATION_METADATA");
        for(size_t j=0;j<i;j++)if(!strcmp(ids[i],ids[j]))return reject(e,"IFC_INTERPRETATION_METADATA");
    }
    BcStatus st=prerequisites(a,schemas,workspace,input,s,quantitative,e);
    bool included=is(input,"inclusion","included");
    yyjson_mut_doc *d=st==BC_OK?bi_doc(a):NULL;
    if(st==BC_OK && !d)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcJson q={0},mu={0},selection={0},review={0},resource={0},manifest={0},project={0},receipt={0};
    char review_hash[65]={0};
    yyjson_mut_val *root=NULL;
    if(st==BC_OK && included) {
        root=yyjson_val_mut_copy(d,s->quantity);
        if(!root || !meta(d,root,m->quantity_id,workspace,actor,m) ||
           !put(d,yyjson_mut_obj_get(root,"status"),"review","accepted"))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=seal(a,schemas,d,root,"QuantityObservation",&q,e);
    }
    if(st==BC_OK) {
        root=yyjson_val_mut_copy(d,s->material_use);
        bool ok=root && meta(d,root,m->material_use_id,workspace,actor,m) && put(d,root,"inclusion",bi_text(input,"inclusion"));
        if(included)ok=ok && put(d,root,"quantity_observation_id",m->quantity_id);
        else ok=ok && put(d,root,"exclusion_reason",bi_text(input,"exclusion_reason")) && put(d,root,"scope_rule_id",bi_text(input,"scope_rule_id"));
        if(!ok)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=seal(a,schemas,d,root,"MaterialUseRevision",&mu,e);
    }
    if(st==BC_OK && included) {
        root=yyjson_mut_obj(d);
        if(!root || !meta(d,root,m->selection_id,workspace,actor,m) || !bi_string(d,root,"material_use_id",m->material_use_id) ||
           !bi_string(d,root,"quantity_observation_id",m->quantity_id) || !yyjson_mut_obj_add_bool(d,root,"manual_override",false) ||
           !bi_copy(d,root,"reason",get(input,"reason")))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=seal(a,schemas,d,root,"QuantitySelection",&selection,e);
        BcJson dependencies={0};
        if(st==BC_OK)st=bc_scenario_review_dependencies(a,schemas,s->records,s->record_count,s->artifacts,
            "QuantityObservation",yyjson_doc_get_root(q.doc),&dependencies,e);
        root=yyjson_mut_obj(d);yyjson_mut_val *fields=yyjson_mut_arr(d);
        bool ok=root && fields && meta(d,root,m->review_id,workspace,actor,m) && bi_string(d,root,"subject_id",m->quantity_id) &&
            bi_string(d,root,"subject_content_hash",bi_text(yyjson_doc_get_root(q.doc),"content_hash")) &&
            bi_string(d,root,"reviewer_id",actor) && bi_string(d,root,"reviewed_at",m->created_at) &&
            bi_string(d,root,"decision","accepted") && bi_string(d,root,"subject_type","quantity_observation") &&
            bi_string(d,root,"approval_scope","quantity_value") &&
            bi_string(d,root,"interpreted_value_hash",bi_text(yyjson_doc_get_root(q.doc),"content_hash")) &&
            yyjson_mut_arr_add_str(d,fields,"/value") && yyjson_mut_arr_add_str(d,fields,"/unit") &&
            yyjson_mut_arr_add_str(d,fields,"/quantity_semantics") && yyjson_mut_arr_add_str(d,fields,"/net_gross") &&
            yyjson_mut_obj_add_val(d,root,"field_paths",fields) &&
            yyjson_mut_obj_add_val(d,root,"subject_revision",pin(d,yyjson_doc_get_root(q.doc))) &&
            bi_copy(d,root,"reason",get(input,"reason")) && bi_copy(d,root,"evidence_ids",get(s->quantity,"evidence_ids"));
        if(quantitative)ok=ok && yyjson_mut_arr_add_str(d,fields,"/measurement_basis") &&
            yyjson_mut_arr_add_str(d,fields,"/geometry_quality") && yyjson_mut_arr_add_str(d,fields,"/algorithm_revision");
        if(st==BC_OK)ok=ok && bi_copy(d,root,"dependency_hashes",yyjson_doc_get_root(dependencies.doc));
        if(st==BC_OK && !ok)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=bi_freeze(a,d,root,IFC_INTERPRETATION_BYTES,&review,e);
        if(st==BC_OK)st=bc_schema_validate(schemas,"base","ReviewDecision",yyjson_doc_get_root(review.doc),e);
        if(st==BC_OK)st=bc_canonical_digest(a,BC_CANONICAL_BASE,yyjson_doc_get_root(review.doc),"record",review_hash,e);
        bc_json_free(&dependencies);
    }
    if(st==BC_OK && included) {
        root=yyjson_mut_obj(d);yyjson_mut_val *payload=yyjson_mut_obj(d);
        yyjson_mut_val *observations=s->quantity_resource?yyjson_val_mut_copy(d,get(get(s->quantity_resource,"payload"),"observations")):yyjson_mut_arr(d);
        yyjson_mut_val *selections=s->quantity_resource?yyjson_val_mut_copy(d,get(get(s->quantity_resource,"payload"),"selections")):yyjson_mut_arr(d);
        uint64_t old_version=s->quantity_resource?version(get(s->quantity_resource,"version")):0;
        if(s->quantity_resource && !old_version)st=reject(e,"IFC_QUANTITY_RESOURCE_VERSION");
        bool ok=root && payload && observations && selections && meta(d,root,m->quantity_resource_id,workspace,actor,m) &&
            bi_string(d,root,"project_id",bi_text(s->project,"project_id")) && bi_string(d,root,"resource_type","quantity_selections") &&
            yyjson_mut_obj_add_uint(d,root,"version",old_version+1) && yyjson_mut_obj_add_val(d,root,"previous_revision",pin(d,s->quantity_resource)) &&
            yyjson_mut_arr_append(observations,yyjson_val_mut_copy(d,yyjson_doc_get_root(q.doc))) &&
            yyjson_mut_arr_append(selections,yyjson_val_mut_copy(d,yyjson_doc_get_root(selection.doc))) &&
            yyjson_mut_obj_add_val(d,payload,"observations",observations) && yyjson_mut_obj_add_val(d,payload,"selections",selections) &&
            yyjson_mut_obj_add_val(d,root,"payload",payload);
        if(st==BC_OK)st=ok?seal(a,schemas,d,root,"RevisionedResource",&resource,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    }
    if(st==BC_OK)st=dataset(a,schemas,d,workspace,actor,s,m,yyjson_doc_get_root(mu.doc),yyjson_doc_get_root(q.doc),&manifest,e);
    if(st==BC_OK) {
        root=yyjson_val_mut_copy(d,s->project);yyjson_mut_val *refs=NULL;uint64_t n=version(get(s->project,"version"));
        st=n?refs_replace(a,d,get(s->project,"active_dataset_revision_refs"),s->dataset,yyjson_doc_get_root(manifest.doc),&refs,e):reject(e,"IFC_PROJECT_VERSION");
        if(st==BC_OK && (!root || !meta(d,root,m->project_revision_id,workspace,actor,m) || !put(d,root,"updated_at",m->created_at) ||
           !yyjson_mut_obj_put(root,yyjson_mut_str(d,"version"),yyjson_mut_uint(d,n+1)) ||
           !yyjson_mut_obj_put(root,yyjson_mut_str(d,"active_dataset_revision_refs"),refs)))st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=seal(a,schemas,d,root,"Project",&project,e);
    }
    if(st==BC_OK) {
        root=yyjson_mut_obj(d);yyjson_mut_val *artifacts=yyjson_mut_arr(d);
        bool ok=root && artifacts && meta(d,root,m->receipt_id,workspace,actor,m) && bi_string(d,root,"project_id",bi_text(s->project,"project_id"));
        const char *input_keys[]={"inclusion","quantity_acceptance","reason","exclusion_reason","scope_rule_id"};
        for(size_t i=0;ok && i<sizeof(input_keys)/sizeof(input_keys[0]);i++)if(get(input,input_keys[i]))ok=bi_copy(d,root,input_keys[i],get(input,input_keys[i]));
        if(quantitative)ok=ok && bi_copy(d,root,"quantity_derivation_revision",get(input,"quantity_derivation_revision")) &&
            bi_copy(d,root,"accepted_measurement_semantics",get(input,"accepted_measurement_semantics"));
        const char *keys[]={"source_project_revision","source_dataset_revision","model_revision","source_material_use_revision","source_quantity_revision",
            "material_use_revision","quantity_revision","quantity_selection_revision","previous_quantity_resource_revision","quantity_resource_revision","dataset_revision","project_revision"};
        yyjson_val *values[]={s->project,s->dataset,s->model,s->material_use,included?s->quantity:NULL,yyjson_doc_get_root(mu.doc),
            yyjson_doc_get_root(q.doc),yyjson_doc_get_root(selection.doc),s->quantity_resource,
            included?yyjson_doc_get_root(resource.doc):s->quantity_resource,yyjson_doc_get_root(manifest.doc),yyjson_doc_get_root(project.doc)};
        for(size_t i=0;ok && i<sizeof(keys)/sizeof(keys[0]);i++)ok=yyjson_mut_obj_add_val(d,root,keys[i],pin(d,values[i]));
        yyjson_mut_val *review_pin=included?yyjson_mut_obj(d):yyjson_mut_null(d);
        if(included)ok=ok && review_pin && bi_string(d,review_pin,"id",m->review_id) && bi_string(d,review_pin,"content_hash",review_hash);
        ok=ok && yyjson_mut_obj_add_val(d,root,"quantity_review_revision",review_pin);
        yyjson_arr_iter it=yyjson_arr_iter_with(get(s->dataset,"artifacts"));yyjson_val *artifact;
        while(ok && (artifact=yyjson_arr_iter_next(&it))) {
            yyjson_mut_val *ref=yyjson_mut_obj(d);
            ok=ref && bi_string(d,ref,"id",bi_text(artifact,"artifact_id")) && bi_copy(d,ref,"content_hash",get(artifact,"content_hash")) && yyjson_mut_arr_append(artifacts,ref);
        }
        ok=ok && yyjson_mut_obj_add_val(d,root,"source_artifacts",artifacts);
        if(!ok)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(st==BC_OK)st=bi_seal(a,d,root,"content_hash","record",&receipt,e);
        if(st==BC_OK)st=bc_schema_validate(schemas,"ifc_rt",quantitative?"QuantityInterpretationReceipt":"Receipt",yyjson_doc_get_root(receipt.doc),e);
    }
    if(st==BC_OK) {
        root=yyjson_mut_obj(d);const char *keys[]={"material_use","quantity","selection","review","quantity_resource","dataset","project","receipt"};
        BcJson *values[]={&mu,&q,&selection,&review,&resource,&manifest,&project,&receipt};bool ok=root!=NULL;
        for(size_t i=0;ok && i<sizeof(keys)/sizeof(keys[0]);i++)
            ok=yyjson_mut_obj_add_val(d,root,keys[i],values[i]->doc?yyjson_val_mut_copy(d,yyjson_doc_get_root(values[i]->doc)):yyjson_mut_null(d));
        st=ok?bi_freeze(a,d,root,IFC_INTERPRETATION_BYTES,out,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    }
    bc_json_free(&q);bc_json_free(&mu);bc_json_free(&selection);bc_json_free(&review);bc_json_free(&resource);
    bc_json_free(&manifest);bc_json_free(&project);bc_json_free(&receipt);yyjson_mut_doc_free(d);
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
BcStatus bc_ifc_interpretation_build(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,const char *actor,
    yyjson_val *input,const BcIfcInterpretationSource *source,const BcIfcInterpretationMetadata *metadata,BcJson *out,BcError *e) {
    return interpretation_build(a,schemas,workspace,actor,input,source,metadata,false,out,e);
}
BcStatus bc_ifc_quantity_interpretation_build(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,const char *actor,
    yyjson_val *input,const BcIfcInterpretationSource *source,const BcIfcInterpretationMetadata *metadata,BcJson *out,BcError *e) {
    return interpretation_build(a,schemas,workspace,actor,input,source,metadata,true,out,e);
}
