#include "completeness.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct { const char *ns, *kind, *id; yyjson_val *value; char hash[65]; bool declared, captured; } Fact;
typedef struct { const char *array, *kind; } Binding;
static const Binding base_bindings[] = {{"material_uses","MaterialUseRevision"}, {"evidence","Evidence"},
    {"review_decisions","ReviewDecision"}};
static const Binding ext_bindings[] = {{"contexts","ProjectContext"}, {"systems","TechnicalSystem"},
    {"equipment","EquipmentInstance"}, {"construction_activities","ConstructionActivity"},
    {"delivered","DeliveredEnergy"}, {"water_inputs","WaterInputExtension"},
    {"treatment_flows","TreatmentFlow"}, {"refrigerant_movements","RefrigerantMovement"},
    {"refrigerant_inventories","RefrigerantInventory"}, {"shipments","Shipment"},
    {"legs","TransportLegExtension"}};
typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcCalculationLimits limits;
    BcCalculationDiagnostics local_diagnostics, *diagnostics;
    BcError *error;
    BcStatus status;
    yyjson_val *base, *resources, *support, *profile, *scope, *declaration, *policy, *context, *anchor;
    BcJson parsed;
    Fact *facts;
    size_t fact_count, fact_capacity;
    yyjson_mut_doc *doc;
    yyjson_mut_val *member_refs, *support_refs, *evidence_refs, *review_refs, *dependency_hashes;
    bool allow_candidate_context;
} Check;
static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static const char *text(yyjson_val *v){const char *s=yyjson_get_str(v);return s?s:"";}
static bool is(yyjson_val *v,const char *s){return yyjson_is_str(v)&&yyjson_get_len(v)==strlen(s)&&!memcmp(yyjson_get_str(v),s,strlen(s));}
static bool equal(yyjson_val *a,yyjson_val *b){return a&&b&&bc_json_equal(a,b);}
static BcStatus fail(Check *c,BcStatus status,const char *code,const char *message){
    if(c->status==BC_OK)c->status=bc_error(c->error,status,code,"inventory_declaration",message);
    return c->status;
}
static bool step(Check *c){
    if(c->status!=BC_OK)return false;
    if(c->limits.cancelled&&c->limits.cancelled(c->limits.cancellation_context)){
        (void)fail(c,BC_CANCELLED,"CALCULATION_CANCELLED","Inventory validation was cancelled");return false;}
    if(c->diagnostics->reference_checks>=c->limits.max_reference_checks){
        (void)fail(c,BC_RESOURCE_LIMIT,"CALCULATION_REFERENCE_LIMIT","Inventory reference work exceeds the finite budget");return false;}
    ++c->diagnostics->reference_checks;return true;
}
static bool pin(yyjson_val *reference,yyjson_val *record){
    return equal(get(reference,"id"),get(record,"id"))&&equal(get(reference,"content_hash"),get(record,"content_hash"));
}
static int fact_order(const void *left,const void *right){
    const Fact *a=left,*b=right;int order=strcmp(a->ns,b->ns);
    if(!order)order=strcmp(a->kind,b->kind);
    if(!order)order=strcmp(a->id,b->id);
    return order;
}
static Fact *find(Check *c,const char *ns,const char *kind,const char *id){
    if(!step(c))return NULL;
    if(!c->fact_count)return NULL;
    Fact key={.ns=ns,.kind=kind,.id=id};
    return bsearch(&key,c->facts,c->fact_count,sizeof(*c->facts),fact_order);
}
static bool hash_add(Check *c,const char *hash){
    return yyjson_mut_arr_add_strcpy(c->doc,c->dependency_hashes,hash) ||
        fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory dependency allocation failed")==BC_OK;
}
static void fact_add(Check *c,const char *ns,const char *kind,yyjson_val *value){
    if(!step(c))return;
    if(c->fact_count==c->fact_capacity){
        size_t next=c->fact_capacity?c->fact_capacity*2u:128u,bytes=0,old=0;
        if(next>160000u||!bc_size_multiply(next,sizeof(Fact),&bytes)||
           !bc_size_multiply(c->fact_capacity,sizeof(Fact),&old)){
            (void)fail(c,BC_RESOURCE_LIMIT,"INVENTORY_SOURCE_LIMIT","Inventory source closure is too large");return;}
        Fact *facts=bc_resize(c->a,c->facts,old,bytes);
        if(!facts){(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory source index allocation failed");return;}
        c->facts=facts;c->fact_capacity=next;
    }
    const char *family=!strcmp(ns,"base")?"base":"whole_life";
    c->status=bc_schema_validate(c->schemas,family,kind,value,c->error);
    if(c->status!=BC_OK)return;
    if(!strcmp(ns,"base")&&!equal(get(value,"workspace_id"),get(c->base,"workspace_id"))){
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_SOURCE_SCOPE_MISMATCH","Inventory source record belongs to another workspace");return;}
    Fact *f=&c->facts[c->fact_count];*f=(Fact){.ns=ns,.kind=kind,.id=text(get(value,"id")),.value=value};
    c->status=bc_canonical_digest_ex(c->a,!strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,
        value,"record",BC_CALCULATION_PRIVATE_CANONICAL_BYTES,f->hash,c->error);
    if(c->status==BC_OK&&get(value,"content_hash")&&!is(get(value,"content_hash"),f->hash))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_SOURCE_HASH_MISMATCH","Inventory source content hash differs from its exact record");
    if(c->status==BC_OK)++c->fact_count;
}
static void index_sources(Check *c){
    for(size_t k=0;k<sizeof(base_bindings)/sizeof(base_bindings[0]);++k){
        yyjson_arr_iter it=yyjson_arr_iter_with(get(c->base,base_bindings[k].array));yyjson_val *v;
        while((v=yyjson_arr_iter_next(&it)))fact_add(c,"base",base_bindings[k].kind,v);
    }
    yyjson_arr_iter resources=yyjson_arr_iter_with(c->resources);yyjson_val *resource;
    while((resource=yyjson_arr_iter_next(&resources))){
        if(!equal(get(resource,"workspace_id"),get(c->base,"workspace_id"))||!equal(get(resource,"project_id"),get(c->base,"project_id"))){
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_RESOURCE_SCOPE_MISMATCH","Inventory source resource belongs to another workspace or project");break;}
        for(size_t k=0;k<sizeof(ext_bindings)/sizeof(ext_bindings[0]);++k){
        yyjson_arr_iter it=yyjson_arr_iter_with(get(get(resource,"payload"),ext_bindings[k].array));yyjson_val *v;
        while((v=yyjson_arr_iter_next(&it)))fact_add(c,"extension",ext_bindings[k].kind,v);
        }
    }
    yyjson_arr_iter support=yyjson_arr_iter_with(c->support);yyjson_val *record;
    while((record=yyjson_arr_iter_next(&support)))for(size_t k=0;k<sizeof(base_bindings)/sizeof(base_bindings[0]);++k)
        if(is(get(record,"definition"),base_bindings[k].kind))fact_add(c,"base",base_bindings[k].kind,get(record,"record"));
    if(c->status!=BC_OK)return;
    if(c->fact_count>1)qsort(c->facts,c->fact_count,sizeof(*c->facts),fact_order);
    size_t kept=0;
    for(size_t i=0;i<c->fact_count&&step(c);++i){
        if(kept&&!fact_order(&c->facts[kept-1],&c->facts[i])){
            if(strcmp(c->facts[kept-1].hash,c->facts[i].hash))
                (void)fail(c,BC_INVALID_INPUT,"INVENTORY_SOURCE_IDENTITY_CONFLICT","One frozen source identity has different contents");
        }else c->facts[kept++]=c->facts[i];
    }
    c->fact_count=kept;
}
static yyjson_val *rule(Check *c,yyjson_val *id){
    yyjson_val *found=NULL,*v;yyjson_arr_iter it=yyjson_arr_iter_with(get(c->profile,"rules"));
    while((v=yyjson_arr_iter_next(&it)))if(step(c)&&equal(get(v,"rule_id"),id)){
        if(found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_POLICY_AMBIGUOUS","Inventory profile rule is duplicated");
        found=v;
    }
    return found;
}
static bool has(yyjson_val *array,yyjson_val *value){
    yyjson_val *v;yyjson_arr_iter it=yyjson_arr_iter_with(array);
    while((v=yyjson_arr_iter_next(&it)))if(equal(v,value))return true;
    return false;
}
static bool keys(Check *c,yyjson_val *object,const char *const *allowed,size_t count){
    yyjson_obj_iter it=yyjson_obj_iter_with(object);yyjson_val *key;
    while((key=yyjson_obj_iter_next(&it))){bool known=false;
        for(size_t i=0;i<count;++i)known=known||is(key,allowed[i]);
        if(!known){(void)fail(c,BC_CAPABILITY_UNAVAILABLE,"INVENTORY_POLICY_PARAMETER_UNSUPPORTED","Inventory policy has an unsupported parameter");return false;}
    }
    return true;
}
static bool nonempty_strings(yyjson_val *array){
    if(!yyjson_is_arr(array)||!yyjson_arr_size(array))return false;
    yyjson_val *v;yyjson_arr_iter it=yyjson_arr_iter_with(array);
    while((v=yyjson_arr_iter_next(&it)))if(!yyjson_is_str(v)||!yyjson_get_len(v))return false;
    return true;
}
static void policy(Check *c){
    yyjson_val *v;yyjson_arr_iter it=yyjson_arr_iter_with(get(c->profile,"rules"));
    while((v=yyjson_arr_iter_next(&it)))if(is(get(v,"strategy_id"),"reviewed_inventory_coverage_v1")){
        if(c->policy){(void)fail(c,BC_INVALID_INPUT,"INVENTORY_POLICY_AMBIGUOUS","Profile has multiple inventory authority rules");return;}
        c->policy=v;
    }
    if(!c->policy)return;
    yyjson_val *parameters=get(c->policy,"parameters");
    const char *const allowed[]={"category_rule_ids","whole_life_scope_allowed"};
    if(!is(get(c->policy,"strategy_revision"),"1")||!is(get(c->policy,"rule_kind"),"scope")||
       is(get(c->policy,"verification_status"),"not_verified")||
       !keys(c,parameters,allowed,2)||!nonempty_strings(get(parameters,"category_rule_ids"))||
       !yyjson_is_bool(get(parameters,"whole_life_scope_allowed")))
        (void)fail(c,BC_CAPABILITY_UNAVAILABLE,"INVENTORY_POLICY_UNSUPPORTED","A verified exact inventory strategy revision and closed parameters are required");
    if(yyjson_arr_size(get(parameters,"category_rule_ids"))>BC_COMPLETENESS_CATEGORY_LIMIT)
        (void)fail(c,BC_RESOURCE_LIMIT,"INVENTORY_CATEGORY_LIMIT","Inventory policy exceeds the category budget");
}
static yyjson_val *artifact(Check *c,yyjson_val *id,yyjson_val *hash){
    yyjson_val *found=NULL,*v;yyjson_arr_iter it=yyjson_arr_iter_with(get(c->base,"source_artifacts"));
    while((v=yyjson_arr_iter_next(&it)))if(step(c)&&equal(get(v,"artifact_id"),id)){
        if(found||!equal(get(v,"content_hash"),hash)){
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_ARTIFACT_MISMATCH","Inventory evidence has no unique exact frozen source artifact");return NULL;}
        found=v;
    }
    if(!found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_ARTIFACT_MISMATCH","Inventory source artifact is not embedded in the exact BASE snapshot");
    return found;
}
static bool anchor_review(Check *c,Fact *evidence){
    size_t count=0;
    for(size_t i=0;i<c->fact_count&&step(c);++i){Fact *f=&c->facts[i];yyjson_val *v=f->value;
        if(strcmp(f->ns,"base")||strcmp(f->kind,"ReviewDecision")||
           !equal(get(v,"subject_id"),get(evidence->value,"id"))||!is(get(v,"approval_scope"),"evidence_anchor"))continue;
        if(!is(get(v,"decision"),"accepted")||!is(get(v,"subject_type"),"evidence_anchor")||
           !pin(get(v,"subject_revision"),evidence->value)||
           !is(get(v,"subject_content_hash"),evidence->hash)||!is(get(v,"interpreted_value_hash"),evidence->hash)||
           yyjson_arr_size(get(v,"dependency_hashes"))!=1||
           !equal(yyjson_arr_get(get(v,"dependency_hashes"),0),get(evidence->value,"source_content_hash"))){
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_EXACT_EVIDENCE_REVIEW_REQUIRED","Inventory evidence requires its one exact accepted anchor review");return false;}
        yyjson_mut_val *reference=yyjson_mut_obj(c->doc);
        if(!reference||!yyjson_mut_obj_add_strcpy(c->doc,reference,"id",f->id)||
           !yyjson_mut_obj_add_strcpy(c->doc,reference,"content_hash",f->hash)||
           !yyjson_mut_arr_append(c->review_refs,reference))
            (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory anchor review closure allocation failed");
        (void)hash_add(c,f->hash);++count;
    }
    if(count!=1)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_EXACT_EVIDENCE_REVIEW_REQUIRED","Inventory evidence has no unique exact accepted anchor review");
    return count==1&&c->status==BC_OK;
}
static Fact *evidence(Check *c,yyjson_val *reference,bool append){
    Fact *f=find(c,"base","Evidence",text(get(reference,"id")));
    if(!f||!is(get(reference,"content_hash"),f->hash)){
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_EVIDENCE_PIN_MISMATCH","Inventory justification evidence differs from its frozen pin");return NULL;}
    if(!artifact(c,get(f->value,"source_document_id"),get(f->value,"source_content_hash"))||!anchor_review(c,f))return NULL;
    (void)hash_add(c,f->hash);(void)hash_add(c,text(get(f->value,"source_content_hash")));
    if(append&&!yyjson_mut_arr_append(c->evidence_refs,yyjson_val_mut_copy(c->doc,reference)))
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory evidence closure allocation failed");
    return f;
}
/* References embedded in the typed source records are ordinary typed Evidence
   refs. The declaration string itself is parsed/schema checked separately. */
static void fact_evidence(Check *c,yyjson_val *v,size_t depth){
    if(!step(c))return;
    if(depth>64){(void)fail(c,BC_RESOURCE_LIMIT,"INVENTORY_SOURCE_DEPTH_LIMIT","Inventory source evidence exceeds the finite nesting limit");return;}
    if(yyjson_is_obj(v)){
        if(is(get(v,"definition"),"Evidence")&&get(v,"revision")){
            (void)evidence(c,get(v,"revision"),true);return;}
        yyjson_obj_iter it=yyjson_obj_iter_with(v);yyjson_val *key;
        while((key=yyjson_obj_iter_next(&it)))fact_evidence(c,yyjson_obj_iter_get_val(key),depth+1);
    }else if(yyjson_is_arr(v)){
        yyjson_arr_iter it=yyjson_arr_iter_with(v);yyjson_val *entry;
        while((entry=yyjson_arr_iter_next(&it)))fact_evidence(c,entry,depth+1);
    }
}
static void support_add(Check *c,Fact *f){
    if(!f||f->captured||!step(c))return;
    if(!is(get(f->value,"review_state"),"accepted")){
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_SCOPE_SUPPORT_NOT_ACCEPTED","A physical scope bridge requires accepted exact source facts");return;}
    yyjson_mut_val *reference=yyjson_mut_obj(c->doc),*revision=yyjson_mut_obj(c->doc);
    if(!reference||!revision||!yyjson_mut_obj_add_strcpy(c->doc,reference,"namespace",f->ns)||
       !yyjson_mut_obj_add_strcpy(c->doc,reference,"definition",f->kind)||
       !yyjson_mut_obj_add_strcpy(c->doc,revision,"id",f->id)||
       !yyjson_mut_obj_add_strcpy(c->doc,revision,"content_hash",f->hash)||
       !yyjson_mut_obj_add_val(c->doc,reference,"revision",revision)||
       !yyjson_mut_arr_append(c->support_refs,reference)){
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory physical scope support allocation failed");return;}
    f->captured=true;(void)hash_add(c,f->hash);fact_evidence(c,f->value,0);
}
static bool scope_match(Check *c,Fact *f,yyjson_val *scope){
    yyjson_val *v=f->value;
    if(!strcmp(f->kind,"MaterialUseRevision"))return equal(get(v,"physical_scope_id"),scope)&&is(get(v,"inclusion"),"included");
    if(get(v,"physical_scope_id"))return equal(get(v,"physical_scope_id"),scope);
    if(!strcmp(f->kind,"WaterInputExtension"))return equal(get(v,"scope_id"),scope);
    if(!strcmp(f->kind,"TransportLegExtension")){
        Fact *shipment=find(c,"extension","Shipment",text(get(get(v,"shipment_ref"),"id")));
        if(shipment&&has(get(shipment->value,"physical_scope_ids"),scope)){support_add(c,shipment);return c->status==BC_OK;}
        return false;
    }
    if(!strcmp(f->kind,"DeliveredEnergy")){
        yyjson_val *coverage=get(v,"coverage");
        if(has(get(coverage,"zone_ids"),scope))return true;
        yyjson_arr_iter it=yyjson_arr_iter_with(get(coverage,"system_ids"));yyjson_val *id;
        while((id=yyjson_arr_iter_next(&it))){Fact *system=find(c,"extension","TechnicalSystem",text(id));
            if(system&&has(get(system->value,"served_scope_ids"),scope)){support_add(c,system);return c->status==BC_OK;}}
        return false;
    }
    if(!strcmp(f->kind,"RefrigerantMovement")){
        for(size_t i=0;i<c->fact_count&&step(c);++i){Fact *inventory=&c->facts[i];
            if(strcmp(inventory->kind,"RefrigerantInventory"))continue;
            yyjson_arr_iter it=yyjson_arr_iter_with(get(inventory->value,"movements"));yyjson_val *movement;
            while((movement=yyjson_arr_iter_next(&it)))if(equal(get(movement,"id"),get(v,"id"))){
                Fact *equipment=find(c,"extension","EquipmentInstance",text(get(get(inventory->value,"equipment_ref"),"id")));
                if(equipment&&equal(get(equipment->value,"physical_scope_id"),scope)){
                    support_add(c,inventory);support_add(c,equipment);return c->status==BC_OK;}}
        }
    }
    return false;
}
static void source(Check *c,yyjson_val *reference,yyjson_val *scope,bool require_accepted){
    Fact *f=find(c,text(get(reference,"namespace")),text(get(reference,"definition")),text(get(get(reference,"revision"),"id")));
    if(!f||!is(get(get(reference,"revision"),"content_hash"),f->hash)||!scope_match(c,f,scope)){
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_MEMBER_PIN_SCOPE_MISMATCH","Inventory member must resolve to its exact owned physical scope and source hash");return;}
    if(require_accepted&&!strcmp(f->ns,"extension")&&!is(get(f->value,"review_state"),"accepted")){
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_MEMBER_NOT_ACCEPTED","Present inventory members require accepted source facts");return;}
    if(!yyjson_mut_arr_append(c->member_refs,yyjson_val_mut_copy(c->doc,reference)))
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory member closure allocation failed");
    (void)hash_add(c,f->hash);
    f->declared=true;
    fact_evidence(c,f->value,0);
}
static void init(Check *c,BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *base,yyjson_val *resources,
                 yyjson_val *support,const BcCalculationLimits *limits,BcCalculationDiagnostics *diagnostics,BcError *error){
    *c=(Check){.a=a,.schemas=schemas,.base=base,.resources=resources,.support=support,
        .profile=get(base,"methodology_profile"),.scope=get(base,"assessment_scope"),.error=error,
        .limits=limits?*limits:bc_calculation_limits()};
    c->diagnostics=diagnostics?diagnostics:&c->local_diagnostics;
    yyjson_alc alc={a->allocate,a->resize,a->release,a->context};c->doc=yyjson_mut_doc_new(&alc);
    if(!c->doc){(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory validation document allocation failed");return;}
    c->member_refs=yyjson_mut_arr(c->doc);c->support_refs=yyjson_mut_arr(c->doc);c->evidence_refs=yyjson_mut_arr(c->doc);c->review_refs=yyjson_mut_arr(c->doc);c->dependency_hashes=yyjson_mut_arr(c->doc);
    if(!c->member_refs||!c->support_refs||!c->evidence_refs||!c->review_refs||!c->dependency_hashes)
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory validation arrays allocation failed");
    policy(c);
}
static void clear(Check *c){bc_json_free(&c->parsed);bc_free(c->a,c->facts);yyjson_mut_doc_free(c->doc);}

static yyjson_val *module(Check *c,yyjson_val *id){
    yyjson_val *found=NULL,*v;yyjson_arr_iter it=yyjson_arr_iter_with(get(get(c->profile,"module_registry"),"modules"));
    while((v=yyjson_arr_iter_next(&it)))if(step(c)&&equal(get(v,"module_id"),id)){
        if(found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_MODULE_AMBIGUOUS","Inventory module registry is ambiguous");
        found=v;
    }
    if(!found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_MODULE_UNKNOWN","Inventory requirement names an unknown module");
    return found;
}
static yyjson_val *profile_report(Check *c,yyjson_val *id){
    yyjson_val *found=NULL,*v;yyjson_arr_iter it=yyjson_arr_iter_with(get(c->profile,"report_sets"));
    while((v=yyjson_arr_iter_next(&it)))if(step(c)&&equal(get(v,"report_set_id"),id)){
        if(found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_REPORT_AMBIGUOUS","Inventory report set is ambiguous");
        found=v;}
    if(!found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_REPORT_UNKNOWN","Inventory requirement names an unknown profile report set");
    return found;
}
static yyjson_val *category_rule(Check *c,yyjson_val *category){
    yyjson_val *ids=get(get(c->policy,"parameters"),"category_rule_ids"),*id,*found=NULL;
    yyjson_arr_iter it=yyjson_arr_iter_with(ids);
    while((id=yyjson_arr_iter_next(&it))){yyjson_val *r=rule(c,id);
        if(!r){(void)fail(c,BC_INVALID_INPUT,"INVENTORY_CATEGORY_RULE_MISSING","Inventory policy category rule is missing");return NULL;}
        if(equal(get(get(get(r,"parameters"),"category_id"),"literal"),get(category,"category_id"))){
            if(found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_CATEGORY_RULE_AMBIGUOUS","Inventory category has multiple methodology rules");
            found=r;}
    }
    if(!found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_CATEGORY_UNKNOWN","Inventory category is not required by this pinned profile");
    return found;
}
static bool exclusion_allowed(Check *c,yyjson_val *r,yyjson_val *rule_id){
    yyjson_val *excluded=rule(c,rule_id);
    return r&&has(get(get(r,"parameters"),"allowed_exclusion_rule_ids"),rule_id)&&excluded&&
        is(get(excluded,"strategy_revision"),"1")&&is(get(excluded,"strategy_id"),"reasoned_rule_or_missing")&&
        !is(get(excluded,"verification_status"),"not_verified");
}
static void validate_child_rule(Check *c,yyjson_val *r){
    yyjson_val *p=get(r,"parameters");
    const char *const allowed[]={"category_id","required_module_ids","required_report_set_ids","allowed_exclusion_rule_ids"};
    const char *const category_keys[]={"literal"};
    if(!is(get(r,"strategy_id"),"inventory_category_modules_v1")||!is(get(r,"strategy_revision"),"1")||
       !is(get(r,"rule_kind"),"scope")||is(get(r,"verification_status"),"not_verified")||
       !keys(c,p,allowed,4)||!keys(c,get(p,"category_id"),category_keys,1)||
       !yyjson_is_str(get(get(p,"category_id"),"literal"))||!yyjson_get_len(get(get(p,"category_id"),"literal"))||
       !nonempty_strings(get(p,"required_module_ids"))||!nonempty_strings(get(p,"required_report_set_ids"))||
       !yyjson_is_arr(get(p,"allowed_exclusion_rule_ids")))
        (void)fail(c,BC_CAPABILITY_UNAVAILABLE,"INVENTORY_CATEGORY_RULE_UNSUPPORTED","Inventory category requires a supported exact rule and closed parameters");
    yyjson_val *id;yyjson_arr_iter it=yyjson_arr_iter_with(get(p,"required_module_ids"));
    while((id=yyjson_arr_iter_next(&it))){(void)module(c,id);
        const char *groups[]={"required_modules","optional_modules"};bool allowed_module=false;
        for(size_t k=0;k<2;++k){yyjson_arr_iter refs=yyjson_arr_iter_with(get(c->profile,groups[k]));yyjson_val *ref;
            while((ref=yyjson_arr_iter_next(&refs)))if(equal(get(ref,"module_id"),id))allowed_module=true;}
        if(!allowed_module)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_MODULE_OUTSIDE_PROFILE","Inventory category requires a module outside the profile's permitted scope");
    }
    it=yyjson_arr_iter_with(get(p,"required_report_set_ids"));
    while((id=yyjson_arr_iter_next(&it)))(void)profile_report(c,id);
    it=yyjson_arr_iter_with(get(p,"allowed_exclusion_rule_ids"));
    while((id=yyjson_arr_iter_next(&it)))if(!yyjson_is_str(id)||!yyjson_get_len(id)||!rule(c,id))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_EXCLUSION_RULE_UNKNOWN","Inventory exclusion rule must resolve within the exact profile");
}
static void declaration(Check *c,yyjson_val *d){
    c->declaration=d;
    c->status=bc_schema_validate(c->schemas,"inventory_rt","Declaration",d,c->error);
    if(c->status!=BC_OK)return;
    if(!c->policy){(void)fail(c,BC_CAPABILITY_UNAVAILABLE,"INVENTORY_POLICY_REQUIRED","Profile has not opted into a supported inventory completeness strategy");return;}
    yyjson_val *records[]={c->profile,c->scope};const char *kinds[]={"MethodologyProfileRevision","AssessmentScope"};
    for(size_t i=0;i<2&&step(c);++i){char hash[65];
        c->status=bc_schema_validate(c->schemas,"base",kinds[i],records[i],c->error);
        if(c->status==BC_OK)c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,records[i],"record",hash,c->error);
        if(c->status==BC_OK&&(!is(get(records[i],"content_hash"),hash)||
           !equal(get(records[i],"workspace_id"),get(c->base,"workspace_id"))))
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_PROFILE_SCOPE_INTEGRITY","Inventory profile or assessment scope is not the exact sealed workspace record");
    }
    if(!equal(get(c->scope,"project_id"),get(c->base,"project_id")))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_PROFILE_SCOPE_INTEGRITY","Inventory assessment scope belongs to another project");
    if(!equal(get(d,"workspace_id"),get(c->base,"workspace_id"))||!equal(get(d,"project_id"),get(c->base,"project_id"))||
       !pin(get(d,"profile_revision"),c->profile)||!pin(get(d,"assessment_scope_revision"),c->scope)){
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_PROJECT_PROFILE_SCOPE_MISMATCH","Inventory declaration must pin this exact workspace, project, profile and assessment scope");return;}
    (void)hash_add(c,text(get(c->profile,"content_hash")));(void)hash_add(c,text(get(c->scope,"content_hash")));
    yyjson_val *ids=get(get(c->policy,"parameters"),"category_rule_ids"),*categories=get(d,"categories");
    if(yyjson_arr_size(ids)!=yyjson_arr_size(categories))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_CATEGORY_SET_INCOMPLETE","Inventory declaration must state every independently required profile category");
    size_t member_count=0;
    for(size_t i=0;i<yyjson_arr_size(categories)&&step(c);++i){
        yyjson_val *category=yyjson_arr_get(categories,i),*r=category_rule(c,category);
        if(r)validate_child_rule(c,r);
        for(size_t j=0;j<i;++j)if(equal(get(category,"category_id"),get(yyjson_arr_get(categories,j),"category_id")))
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_CATEGORY_DUPLICATE","Inventory category identity is duplicated");
        yyjson_val *state=get(category,"state"),*members=get(category,"members");
        if(is(state,"excluded")||is(state,"not_applicable")){
            if(!exclusion_allowed(c,r,get(category,"rule_id")))
                (void)fail(c,BC_INVALID_INPUT,"INVENTORY_EXCLUSION_NOT_PERMITTED","A named supported reviewed methodology rule must allow this category exclusion");
        }else if(!yyjson_is_null(get(category,"rule_id")))
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_UNEXPECTED_EXCLUSION_RULE","A present or unresolved category cannot carry a successful exclusion rule");
        yyjson_arr_iter refs=yyjson_arr_iter_with(get(category,"evidence_refs"));yyjson_val *ref;
        while((ref=yyjson_arr_iter_next(&refs)))(void)evidence(c,ref,true);
        yyjson_arr_iter treatments=yyjson_arr_iter_with(get(category,"module_treatments"));yyjson_val *treatment;
        while((treatment=yyjson_arr_iter_next(&treatments))){
            if(!exclusion_allowed(c,r,get(treatment,"rule_id")))
                (void)fail(c,BC_INVALID_INPUT,"INVENTORY_MODULE_TREATMENT_NOT_PERMITTED","An exact allowed methodology rule must justify this scope/module treatment");
            bool owned=equal(get(treatment,"scope_id"),get(category,"category_scope_id"))&&!is(state,"present");
            for(size_t j=0;j<yyjson_arr_size(members);++j)if(equal(get(treatment,"scope_id"),get(yyjson_arr_get(members,j),"scope_id")))owned=true;
            if(!owned)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_MODULE_TREATMENT_SCOPE","A module treatment must name a scope in its own declared category");
            yyjson_val *treatment_module=module(c,get(treatment,"module_id"));(void)treatment_module;
            (void)profile_report(c,get(treatment,"report_set_id"));
            refs=yyjson_arr_iter_with(get(treatment,"evidence_refs"));
            while((ref=yyjson_arr_iter_next(&refs)))(void)evidence(c,ref,true);
        }
        for(size_t j=0;j<yyjson_arr_size(members)&&step(c);++j){yyjson_val *member=yyjson_arr_get(members,j);
            if(++member_count>BC_COMPLETENESS_MEMBER_LIMIT){(void)fail(c,BC_RESOURCE_LIMIT,"INVENTORY_MEMBER_LIMIT","Inventory exceeds the 10000 member budget");break;}
            yyjson_arr_iter sources=yyjson_arr_iter_with(get(member,"source_refs"));yyjson_val *source_ref;
            while((source_ref=yyjson_arr_iter_next(&sources)))source(c,source_ref,get(member,"scope_id"),is(state,"present"));
        }
    }
    /* Omitting an actual included material/equipment source cannot manufacture
       completeness by shrinking either the declaration or the caller's plan. */
    for(size_t i=0;i<c->fact_count&&step(c);++i){Fact *f=&c->facts[i];
        bool required=(!strcmp(f->kind,"MaterialUseRevision")&&is(get(f->value,"inclusion"),"included"))||
            (!strcmp(f->kind,"EquipmentInstance")&&is(get(f->value,"review_state"),"accepted")&&
             (yyjson_get_bool(get(get(c->policy,"parameters"),"whole_life_scope_allowed"))||
              has(get(c->scope,"included_scope_ids"),get(f->value,"physical_scope_id"))));
        if(required&&!f->declared)
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_MEMBER_OMITTED","An included frozen physical inventory member is absent from the declaration");
    }
}
static int mut_ref_order(const void *left,const void *right){
    yyjson_mut_val *a=*(yyjson_mut_val *const *)left,*b=*(yyjson_mut_val *const *)right;
    if(yyjson_mut_is_str(a)&&yyjson_mut_is_str(b))return strcmp(yyjson_mut_get_str(a),yyjson_mut_get_str(b));
    const char *fields[]={"namespace","definition","id","content_hash"};
    for(size_t i=0;i<4;++i){yyjson_mut_val *x=yyjson_mut_obj_get(a,fields[i]),*y=yyjson_mut_obj_get(b,fields[i]);
        if(i>=2){yyjson_mut_val *xr=yyjson_mut_obj_get(a,"revision"),*yr=yyjson_mut_obj_get(b,"revision");
            if(xr)x=yyjson_mut_obj_get(xr,fields[i]);
            if(yr)y=yyjson_mut_obj_get(yr,fields[i]);}
        const char *xs=yyjson_mut_get_str(x),*ys=yyjson_mut_get_str(y);int order=strcmp(xs?xs:"",ys?ys:"");if(order)return order;}
    return 0;
}
static yyjson_mut_val *unique(Check *c,yyjson_mut_val *array){
    size_t count=yyjson_mut_arr_size(array),bytes=0;
    if(!bc_size_multiply(count,sizeof(yyjson_mut_val *),&bytes)){(void)fail(c,BC_RESOURCE_LIMIT,"INVENTORY_CLOSURE_LIMIT","Inventory closure size overflow");return NULL;}
    yyjson_mut_val **rows=bc_alloc(c->a,bytes?bytes:1),*out=yyjson_mut_arr(c->doc);
    if(!rows||!out){bc_free(c->a,rows);(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory sorted closure allocation failed");return NULL;}
    for(size_t i=0;i<count;++i)rows[i]=yyjson_mut_arr_get(array,i);
    if(count>1)qsort(rows,count,sizeof(*rows),mut_ref_order);
    for(size_t i=0;i<count&&step(c);++i)if(!i||mut_ref_order(&rows[i-1],&rows[i]))
        if(!yyjson_mut_arr_append(out,yyjson_mut_val_mut_copy(c->doc,rows[i])))
            (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory sorted closure copy failed");
    bc_free(c->a,rows);return out;
}
static void closure_result(Check *c,BcJson *out){
    yyjson_mut_val *root=c->doc?yyjson_mut_obj(c->doc):NULL;
    if(c->status==BC_OK&&(!root||!yyjson_mut_obj_add_val(c->doc,root,"member_refs",unique(c,c->member_refs))||
       !yyjson_mut_obj_add_val(c->doc,root,"support_refs",unique(c,c->support_refs))||
       !yyjson_mut_obj_add_val(c->doc,root,"evidence_refs",unique(c,c->evidence_refs))||
       !yyjson_mut_obj_add_val(c->doc,root,"review_refs",unique(c,c->review_refs))||
       !yyjson_mut_obj_add_val(c->doc,root,"dependency_hashes",unique(c,c->dependency_hashes))))
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory closure result allocation failed");
    if(c->status==BC_OK){yyjson_mut_doc_set_root(c->doc,root);yyjson_alc alc={c->a->allocate,c->a->resize,c->a->release,c->a->context};
        yyjson_doc *result=yyjson_mut_doc_imut_copy(c->doc,&alc);
        if(result)*out=(BcJson){result,c->a};else (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory closure freeze failed");}
}
BcStatus bc_inventory_declaration_closure(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *d,
    yyjson_val *base,yyjson_val *resources,yyjson_val *support,const BcCalculationLimits *limits,
    BcCalculationDiagnostics *diagnostics,BcJson *out,BcError *error){
    if(out)*out=(BcJson){0};
    if(!a||!schemas||!yyjson_is_obj(base)||!yyjson_is_arr(resources)||!out)
        return bc_error(error,BC_INVALID_INPUT,"INVENTORY_ARGUMENT","","Exact inventory declaration source context is required");
    Check c;init(&c,a,schemas,base,resources,support,limits,diagnostics,error);
    if(c.status==BC_OK)index_sources(&c);
    if(c.status==BC_OK)declaration(&c,d);
    if(c.status==BC_OK)closure_result(&c,out);
    BcStatus status=c.status;clear(&c);return status;
}

typedef struct { yyjson_val *category,*member,*scope; } Scope;
typedef struct { yyjson_val *cell,*category,*member,*owner,*treatment; size_t original; bool required; } Cell;
typedef struct { yyjson_val *value; const char *key; } Owner;
typedef struct {
    Scope *scopes;size_t scope_count;
    Cell *cells;size_t cell_count;
    Owner *owners;size_t owner_count;
    bool inventory_complete,narrow,whole_allowed;
} Plan;
static int scope_order(const void *left,const void *right){
    const Scope *a=left,*b=right;return strcmp(text(a->scope),text(b->scope));
}
static int cell_order(const void *left,const void *right){
    const Cell *a=left,*b=right;int order=strcmp(text(get(a->cell,"scope_id")),text(get(b->cell,"scope_id")));
    if(!order)order=strcmp(text(get(a->cell,"report_set_id")),text(get(b->cell,"report_set_id")));
    return order;
}
static int owner_order(const void *left,const void *right){const Owner *a=left,*b=right;return strcmp(a->key,b->key);}
static Scope *scope_find(Plan *p,yyjson_val *id){
    if(!p->scope_count)return NULL;
    Scope key={.scope=id};return bsearch(&key,p->scopes,p->scope_count,sizeof(*p->scopes),scope_order);
}
static yyjson_val *owner_find(Plan *p,yyjson_val *key){
    if(!p->owner_count)return NULL;
    Owner find_key={.key=text(key)};
    Owner *o=bsearch(&find_key,p->owners,p->owner_count,sizeof(*p->owners),owner_order);return o?get(o->value,"owner"):NULL;
}
static void *allocate(Check *c,size_t count,size_t item){
    size_t bytes=0;if(!bc_size_multiply(count,item,&bytes)){(void)fail(c,BC_RESOURCE_LIMIT,"INVENTORY_SIZE_OVERFLOW","Inventory index size overflow");return NULL;}
    void *out=bc_alloc(c->a,bytes?bytes:1);if(!out)(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory index allocation failed");return out;
}
static bool owner_matches(yyjson_val *owner,yyjson_val *source_ref){
    yyjson_val *target=get(owner,"target"),*revision=get(source_ref,"revision");
    if(!equal(get(owner,"namespace"),get(source_ref,"namespace"))||!equal(get(target,"definition"),get(source_ref,"definition")))return false;
    return is(get(owner,"namespace"),"base")?pin(get(target,"revision"),revision):equal(get(target,"id"),get(revision,"id"));
}
static void frozen(Check *c,yyjson_val *bundle){
    if(!c->policy||c->status!=BC_OK)return;
    index_sources(c);
    yyjson_val *requested=c->context;
    Fact *selected=NULL;size_t matches=0;
    size_t candidates=requested?1:c->fact_count;
    for(size_t i=0;i<candidates&&step(c);++i){Fact *context=requested?NULL:&c->facts[i];
        if(context&&strcmp(context->kind,"ProjectContext"))continue;
        yyjson_val *value=requested?requested:context->value;
        yyjson_arr_iter it=yyjson_arr_iter_with(get(value,"evidence_refs"));yyjson_val *ref;
        while((ref=yyjson_arr_iter_next(&it))){Fact *f=find(c,"base","Evidence",text(get(get(ref,"revision"),"id")));
            if(!f||!pin(get(ref,"revision"),f->value))continue;
            yyjson_arr_iter artifacts=yyjson_arr_iter_with(get(c->base,"source_artifacts"));yyjson_val *a;
            while((a=yyjson_arr_iter_next(&artifacts)))if(step(c)&&
                equal(get(a,"artifact_id"),get(f->value,"source_document_id"))&&
                equal(get(a,"content_hash"),get(f->value,"source_content_hash"))&&
                is(get(a,"media_type"),BC_INVENTORY_DECLARATION_MEDIA_TYPE)){
                ++matches;selected=f;c->context=value;
            }
        }
    }
    if(matches!=1||!selected){(void)fail(c,BC_INVALID_INPUT,"INVENTORY_DECLARATION_REQUIRED","One exact typed inventory declaration must be referenced by the selected ProjectContext");return;}
    c->anchor=selected->value;
    if((!c->allow_candidate_context&&!is(get(c->context,"review_state"),"accepted"))||!is(get(get(c->anchor,"locator"),"kind"),"json")||
       !is(get(get(c->anchor,"locator"),"pointer"),"")){
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_CONTEXT_NOT_ACCEPTED","Inventory completeness requires a frozen accepted Context and whole-source JSON evidence");return;}
    BcStringView bytes=bc_json_string(get(c->anchor,"source_text"));char sha[65];
    if(!bytes.len||bytes.len>BC_COMPLETENESS_DECLARATION_BYTES){(void)fail(c,BC_RESOURCE_LIMIT,"INVENTORY_SOURCE_BYTE_LIMIT","Inventory declaration source exceeds its finite limit");return;}
    c->status=bc_sha256(bytes.data,bytes.len,sha,c->error);
    if(c->status==BC_OK&&!is(get(c->anchor,"source_content_hash"),sha))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_SOURCE_BYTES_MISMATCH","Inventory source_text is not the exact pinned JSON artifact bytes");
    BcJsonLimits limits={BC_COMPLETENESS_DECLARATION_BYTES,1000000,32,BC_COMPLETENESS_DECLARATION_BYTES,32};
    if(c->status==BC_OK)c->status=bc_json_parse(c->a,bytes.data,bytes.len,&limits,&c->parsed,c->error);
    BcString canonical={0};
    if(c->status==BC_OK)c->status=bc_canonical_encode_ex(c->a,BC_CANONICAL_JSON,yyjson_doc_get_root(c->parsed.doc),"",
        BC_COMPLETENESS_DECLARATION_BYTES,&canonical,c->error);
    if(c->status==BC_OK&&(canonical.len!=bytes.len||memcmp(canonical.data,bytes.data,bytes.len)))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_SOURCE_NOT_CANONICAL","Inventory source artifact must use exact canonical JSON bytes");
    bc_string_free(&canonical);
    if(c->status==BC_OK){
        yyjson_mut_val *revision=yyjson_mut_obj(c->doc);
        if(!revision||!yyjson_mut_obj_add_strcpy(c->doc,revision,"id",selected->id)||
           !yyjson_mut_obj_add_strcpy(c->doc,revision,"content_hash",selected->hash)||
           !yyjson_mut_arr_append(c->evidence_refs,revision))
            (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory anchor closure allocation failed");
        (void)hash_add(c,selected->hash);(void)hash_add(c,text(get(c->anchor,"source_content_hash")));
        (void)anchor_review(c,selected);
    }
    if(c->status==BC_OK)declaration(c,yyjson_doc_get_root(c->parsed.doc));
    yyjson_val *categories=get(c->declaration,"categories"),*statuses=get(c->context,"category_statuses");
    if(yyjson_arr_size(categories)!=yyjson_arr_size(statuses))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_CONTEXT_CATEGORY_MISMATCH","Accepted Context must state the same complete category set as its source declaration");
    for(size_t i=0;i<yyjson_arr_size(categories)&&step(c);++i){yyjson_val *category=yyjson_arr_get(categories,i);size_t count=0;
        for(size_t j=0;j<yyjson_arr_size(statuses)&&step(c);++j){yyjson_val *s=yyjson_arr_get(statuses,j);
            if(!equal(get(s,"category_id"),get(category,"category_id")))continue;
            if(equal(get(s,"state"),get(category,"state"))&&equal(get(s,"reason"),get(category,"reason"))&&equal(get(s,"rule_id"),get(category,"rule_id")))++count;
        }
        if(count!=1)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_CONTEXT_CATEGORY_MISMATCH","Context status, reason and rule must agree with the exact declared category");
    }
    (void)bundle;
}
BcStatus bc_inventory_context_closure(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *context,
    yyjson_val *base,yyjson_val *resources,yyjson_val *support,const BcCalculationLimits *limits,
    BcCalculationDiagnostics *diagnostics,BcJson *out,BcError *error){
    if(out)*out=(BcJson){0};
    if(!a||!schemas||!yyjson_is_obj(context)||!yyjson_is_obj(base)||!yyjson_is_arr(resources)||!out)
        return bc_error(error,BC_INVALID_INPUT,"INVENTORY_ARGUMENT","","Exact candidate Context and inventory source descriptor are required");
    Check c;init(&c,a,schemas,base,resources,support,limits,diagnostics,error);
    c.context=context;c.allow_candidate_context=true;
    if(c.status==BC_OK&&!c.policy)(void)fail(&c,BC_CAPABILITY_UNAVAILABLE,"INVENTORY_POLICY_REQUIRED","Profile has not opted into a supported inventory completeness strategy");
    if(c.status==BC_OK)c.status=bc_schema_validate(schemas,"whole_life","ProjectContext",context,error);
    if(c.status==BC_OK)frozen(&c,NULL);
    if(c.status==BC_OK)closure_result(&c,out);
    BcStatus status=c.status;clear(&c);return status;
}
static void plan_clear(Check *c,Plan *p){bc_free(c->a,p->scopes);bc_free(c->a,p->cells);bc_free(c->a,p->owners);}
static bool module_has_atom(Check *c,yyjson_val *module_ref,yyjson_val *atom){
    if(!equal(get(module_ref,"registry_revision_id"),get(get(c->profile,"module_registry"),"id")))return false;
    yyjson_val *m=module(c,get(module_ref,"module_id"));return m&&has(get(m,"atomic_module_ids"),atom);
}
static bool profile_report_has_atom(Check *c,yyjson_val *report,yyjson_val *atom){
    yyjson_val *ref;yyjson_arr_iter it=yyjson_arr_iter_with(get(report,"module_refs"));
    while((ref=yyjson_arr_iter_next(&it)))if(module_has_atom(c,ref,atom))return true;
    return false;
}
static void obligation(Check *c,Plan *p,yyjson_val *scope_id,yyjson_val *report_id,yyjson_val *atom){
    size_t lo=0,hi=p->cell_count;
    while(lo<hi&&step(c)){size_t mid=lo+(hi-lo)/2;Cell *cell=&p->cells[mid];
        int order=strcmp(text(get(cell->cell,"scope_id")),text(scope_id));
        if(!order)order=strcmp(text(get(cell->cell,"report_set_id")),text(report_id));
        if(order<0)lo=mid+1;else hi=mid;
    }
    size_t covered=0;
    for(size_t i=lo;i<p->cell_count&&step(c);++i){Cell *cell=&p->cells[i];
        if(!equal(get(cell->cell,"scope_id"),scope_id)||!equal(get(cell->cell,"report_set_id"),report_id))break;
        if(module_has_atom(c,get(cell->cell,"reporting_module"),atom)){cell->required=true;++covered;}
    }
    /* Several disjoint flows, events or annual intervals may contribute to one
       module. Numeric ownership/overlap is validated by the actual engine;
       completeness independently prevents omitting an expected module atom. */
    if(!covered)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_COVERAGE_PLAN_INCOMPLETE",
        "The plan omits an independently required inventory/module/report atom");
}
static bool rule_atom(Check *c,yyjson_val *r,const char *atom){
    yyjson_val *id;yyjson_arr_iter it=yyjson_arr_iter_with(get(get(r,"parameters"),"required_module_ids"));
    while((id=yyjson_arr_iter_next(&it))){yyjson_val *m=module(c,id),*v;yyjson_arr_iter atoms=yyjson_arr_iter_with(get(m,"atomic_module_ids"));
        while((v=yyjson_arr_iter_next(&atoms)))if(is(v,atom))return true;}
    return false;
}
static yyjson_val *treatment_for(Check *c,const Cell *cell){
    yyjson_val *found=NULL,*v;yyjson_arr_iter it=yyjson_arr_iter_with(get(cell->category,"module_treatments"));
    while((v=yyjson_arr_iter_next(&it)))if(equal(get(v,"scope_id"),get(cell->cell,"scope_id"))&&
        equal(get(v,"report_set_id"),get(cell->cell,"report_set_id"))){
        yyjson_val *m=module(c,get(v,"module_id")),*actual=module(c,get(get(cell->cell,"reporting_module"),"module_id"));
        bool overlaps=false,entire=true;yyjson_arr_iter atoms=yyjson_arr_iter_with(get(actual,"atomic_module_ids"));yyjson_val *atom;
        while((atom=yyjson_arr_iter_next(&atoms))){bool included=has(get(m,"atomic_module_ids"),atom);overlaps=overlaps||included;entire=entire&&included;}
        if(overlaps){
            if(!entire||found)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_MODULE_TREATMENT_AMBIGUOUS","A module treatment cannot partially override an aggregate or conflict with another treatment");
            found=v;
        }
    }
    return found;
}
static void plan(Check *c,yyjson_val *bundle,Plan *p){
    *p=(Plan){.inventory_complete=true,.narrow=true,.whole_allowed=yyjson_get_bool(get(get(c->policy,"parameters"),"whole_life_scope_allowed"))};
    yyjson_val *categories=get(c->declaration,"categories"),*calculation_plan=get(bundle,"calculation_plan");
    size_t scopes=yyjson_arr_size(categories);
    for(size_t i=0;i<yyjson_arr_size(categories);++i)scopes+=yyjson_arr_size(get(yyjson_arr_get(categories,i),"members"));
    p->scopes=allocate(c,scopes,sizeof(*p->scopes));
    yyjson_val *raw_cells=get(calculation_plan,"required_coverage"),*raw_owners=get(calculation_plan,"process_owners");
    p->cell_count=yyjson_arr_size(raw_cells);p->owner_count=yyjson_arr_size(raw_owners);
    if(p->cell_count>c->limits.max_lines){(void)fail(c,BC_RESOURCE_LIMIT,"CALCULATION_LINE_LIMIT","Inventory plan exceeds the finite ledger limit");return;}
    p->cells=allocate(c,p->cell_count,sizeof(*p->cells));p->owners=allocate(c,p->owner_count,sizeof(*p->owners));
    if(c->status!=BC_OK)return;
    for(size_t i=0;i<yyjson_arr_size(categories)&&step(c);++i){yyjson_val *category=yyjson_arr_get(categories,i),*state=get(category,"state"),*members=get(category,"members");
        bool unresolved=is(state,"missing")||is(state,"expected");
        if(unresolved)p->inventory_complete=false;
        if(!is(state,"present"))p->scopes[p->scope_count++]=(Scope){category,NULL,get(category,"category_scope_id")};
        for(size_t j=0;j<yyjson_arr_size(members);++j){yyjson_val *member=yyjson_arr_get(members,j);
            p->scopes[p->scope_count++]=(Scope){category,member,get(member,"scope_id")};}
    }
    if(p->scope_count>1)qsort(p->scopes,p->scope_count,sizeof(*p->scopes),scope_order);
    for(size_t i=1;i<p->scope_count&&step(c);++i)if(!scope_order(&p->scopes[i-1],&p->scopes[i]))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_SCOPE_DUPLICATE","A physical/logical inventory scope belongs to more than one declaration member");
    yyjson_arr_iter included=yyjson_arr_iter_with(get(c->scope,"included_scope_ids"));yyjson_val *included_id;
    while((included_id=yyjson_arr_iter_next(&included)))if(step(c)&&!scope_find(p,included_id))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_ASSESSMENT_SCOPE_OMITTED","An explicitly included assessment scope is absent from the reviewed inventory");
    if(c->status!=BC_OK)return;
    for(size_t i=0;i<p->owner_count;++i){yyjson_val *owner=yyjson_arr_get(raw_owners,i);p->owners[i]=(Owner){owner,text(get(owner,"coverage_key"))};}
    if(p->owner_count>1)qsort(p->owners,p->owner_count,sizeof(*p->owners),owner_order);
    for(size_t i=1;i<p->owner_count&&step(c);++i)if(!owner_order(&p->owners[i-1],&p->owners[i]))
        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_OWNER_DUPLICATE","A coverage key has multiple physical owners");
    for(size_t i=0;i<p->cell_count&&step(c);++i){yyjson_val *cell=yyjson_arr_get(raw_cells,i);Scope *binding=scope_find(p,get(cell,"scope_id"));
        p->cells[i]=(Cell){.cell=cell,.original=i,.owner=owner_find(p,get(cell,"coverage_key"))};
        if(!binding){(void)fail(c,BC_INVALID_INPUT,"INVENTORY_CELL_SCOPE_UNDECLARED","A selected numeric/coverage scope is absent from the reviewed inventory");continue;}
        p->cells[i].category=binding->category;p->cells[i].member=binding->member;
        p->cells[i].treatment=treatment_for(c,&p->cells[i]);
        if(p->cells[i].treatment&&p->cells[i].owner)
            (void)fail(c,BC_INVALID_INPUT,"INVENTORY_EXCLUDED_NUMERIC_CONFLICT","A justified module treatment cannot also have a numeric owner");
        if(p->cells[i].owner){bool matches=false;yyjson_val *source_ref;yyjson_arr_iter refs=yyjson_arr_iter_with(get(binding->member,"source_refs"));
            while((source_ref=yyjson_arr_iter_next(&refs)))if(owner_matches(p->cells[i].owner,source_ref))matches=true;
            if(!matches)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_OWNER_NOT_DECLARED","Numeric cell owner must be an exact source declared for the same inventory scope");
        }
    }
    if(c->status!=BC_OK)return;
    if(p->cell_count>1)qsort(p->cells,p->cell_count,sizeof(*p->cells),cell_order);
    bool atoms[16]={0};
    static const char *const all_atoms[]={"A1","A2","A3","A4","A5","B1","B2","B3","B4","B5","B6","B7","C1","C2","C3","C4"};
    for(size_t i=0;i<p->scope_count&&step(c);++i){Scope *scope_entry=&p->scopes[i];yyjson_val *r=category_rule(c,scope_entry->category),*parameters=get(r,"parameters");
        yyjson_val *module_id;yyjson_arr_iter modules=yyjson_arr_iter_with(get(parameters,"required_module_ids"));
        while((module_id=yyjson_arr_iter_next(&modules))){yyjson_val *m=module(c,module_id),*atom;yyjson_arr_iter module_atoms=yyjson_arr_iter_with(get(m,"atomic_module_ids"));
            while((atom=yyjson_arr_iter_next(&module_atoms))){
                if(!is(atom,"A1")&&!is(atom,"A2")&&!is(atom,"A3"))p->narrow=false;
                for(size_t a=0;a<16;++a)if(is(atom,all_atoms[a]))atoms[a]=true;
                yyjson_val *report_id;yyjson_arr_iter reports=yyjson_arr_iter_with(get(parameters,"required_report_set_ids"));
                while((report_id=yyjson_arr_iter_next(&reports))){yyjson_val *report=profile_report(c,report_id);
                    if(!profile_report_has_atom(c,report,atom))
                        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_REQUIRED_REPORT_MODULE_MISMATCH","Inventory obligation is outside the pinned report set");
                    obligation(c,p,scope_entry->scope,report_id,atom);
                }
            }
        }
    }
    if(p->whole_allowed){
        static const char *const full_categories[]={"site_substructure","structure","envelope","finishes","heating_cooling_ventilation_dhw",
            "water_drainage_fire","electrical_controls","vertical_transport","onsite_generation_storage","external_temporary_works"};
        for(size_t i=0;i<10&&step(c);++i){bool found=false;
            for(size_t j=0;j<yyjson_arr_size(categories);++j)if(is(get(yyjson_arr_get(categories,j),"category_id"),full_categories[i])){
                found=true;yyjson_val *r=category_rule(c,yyjson_arr_get(categories,j));
                for(size_t k=0;k<16&&step(c);++k)if(k!=10&&k!=11&&!rule_atom(c,r,all_atoms[k]))
                    (void)fail(c,BC_CAPABILITY_UNAVAILABLE,"WHOLE_LIFE_CATEGORY_LIFECYCLE_INCOMPLETE","Each physical category requires its own initial, use-event and terminal lifecycle obligations");
                bool energy=i==4||i==6||i==7||i==8;
                if(energy&&!rule_atom(c,r,"B6"))
                    (void)fail(c,BC_CAPABILITY_UNAVAILABLE,"WHOLE_LIFE_CATEGORY_LIFECYCLE_INCOMPLETE","A serving-system category requires its own B6 coverage obligation");
                if(i==5&&!rule_atom(c,r,"B7"))
                    (void)fail(c,BC_CAPABILITY_UNAVAILABLE,"WHOLE_LIFE_CATEGORY_LIFECYCLE_INCOMPLETE","The water-system category requires its own B7 coverage obligation");
            }
            if(!found)(void)fail(c,BC_CAPABILITY_UNAVAILABLE,"WHOLE_LIFE_POLICY_INCOMPLETE","Whole-life permission requires the full supported building inventory taxonomy");}
        for(size_t i=0;i<16&&step(c);++i)if(!atoms[i])
            (void)fail(c,BC_CAPABILITY_UNAVAILABLE,"WHOLE_LIFE_POLICY_INCOMPLETE","Whole-life permission requires explicit A1 through C4 atomic obligations");
    }
    const char *scope_fields[]={"required_modules",NULL};
    for(size_t f=0;f<2&&step(c);++f){yyjson_val *refs=f?get(c->scope,"module_refs"):get(c->profile,scope_fields[f]);
        yyjson_arr_iter it=yyjson_arr_iter_with(refs);yyjson_val *ref;
        while((ref=yyjson_arr_iter_next(&it))){
            if(!equal(get(ref,"registry_revision_id"),get(get(c->profile,"module_registry"),"id")))
                (void)fail(c,BC_INVALID_INPUT,"INVENTORY_POLICY_REGISTRY_MISMATCH","Inventory methodology and scope module references require the exact pinned registry");
            yyjson_val *m=module(c,get(ref,"module_id")),*atom;yyjson_arr_iter required_atoms=yyjson_arr_iter_with(get(m,"atomic_module_ids"));
            while((atom=yyjson_arr_iter_next(&required_atoms))){bool covered=false;
                for(size_t i=0;i<16;++i)if(is(atom,all_atoms[i])&&atoms[i])covered=true;
                /* Outside-boundary modules use the same explicit category rule
                   lookup, without treating D as an A-C substitute. */
                if(!covered)for(size_t i=0;i<yyjson_arr_size(categories);++i)
                    if(rule_atom(c,category_rule(c,yyjson_arr_get(categories,i)),text(atom)))covered=true;
                if(!covered)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_POLICY_SCOPE_INCOMPLETE","Inventory rules omit a module required by the pinned profile or assessment scope");
            }
        }
    }
}

typedef struct { const Cell *cell;yyjson_val *interval;char group[65]; } Time;
static int instant(const char *a,size_t na,const char *b,size_t nb){
    if(na<20||nb<20)return 0;
    int order=memcmp(a,b,10);if(!order)order=memcmp(a+11,b+11,8);if(order)return order;
    size_t fa=a[19]=='.'?na-21:0,fb=b[19]=='.'?nb-21:0,n=fa>fb?fa:fb;
    for(size_t i=0;i<n;++i){char x=i<fa?a[20+i]:'0',y=i<fb?b[20+i]:'0';if(x!=y)return (x>y)?1:-1;}
    return 0;
}
static int val_instant(yyjson_val *a,yyjson_val *b){return instant(text(a),yyjson_get_len(a),text(b),yyjson_get_len(b));}
static int time_order(const void *left,const void *right){
    const Time *a=left,*b=right;int order=strcmp(a->group,b->group);
    if(!order)order=val_instant(get(a->interval,"start"),get(b->interval,"start"));
    return order;
}
static Fact *owner_fact(Check *c,yyjson_val *owner){
    yyjson_val *target=get(owner,"target");
    return find(c,text(get(owner,"namespace")),text(get(target,"definition")),
        text(is(get(owner,"namespace"),"base")?get(get(target,"revision"),"id"):get(target,"id")));
}
static yyjson_val *numeric_interval(Check *c,yyjson_val *bundle,const Cell *cell,Fact *f){
    yyjson_val *interval=!strcmp(f->kind,"DeliveredEnergy")?get(get(f->value,"coverage"),"interval"):
        !strcmp(f->kind,"WaterInputExtension")?get(f->value,"interval"):NULL;
    if(!strcmp(f->kind,"DeliveredEnergy")){
        yyjson_arr_iter proofs=yyjson_arr_iter_with(get(get(bundle,"calculation_plan"),"energy_source_allocations"));yyjson_val *proof;
        while((proof=yyjson_arr_iter_next(&proofs))){
            if(!is(get(get(proof,"source_ref"),"id"),f->id)||!equal(get(proof,"report_set_id"),get(cell->cell,"report_set_id")))continue;
            yyjson_arr_iter branches=yyjson_arr_iter_with(get(proof,"branches"));yyjson_val *branch;
            while((branch=yyjson_arr_iter_next(&branches)))if(step(c)&&equal(get(branch,"coverage_key"),get(cell->cell,"coverage_key")))interval=get(branch,"interval");
        }
    }
    return interval;
}
static bool temporal(Check *c,yyjson_val *bundle,Plan *p){
    Time *times=allocate(c,p->cell_count,sizeof(*times));size_t count=0;bool complete=true;
    if(c->status!=BC_OK)return false;
    for(size_t i=0;i<p->cell_count&&step(c);++i){Cell *cell=&p->cells[i];yyjson_val *m=module(c,get(get(cell->cell,"reporting_module"),"module_id"));
        bool operational=false;yyjson_arr_iter atoms=yyjson_arr_iter_with(get(m,"atomic_module_ids"));yyjson_val *atom;
        while((atom=yyjson_arr_iter_next(&atoms)))if(is(atom,"B6")||is(atom,"B7"))operational=true;
        if(!operational||!cell->owner)continue;
        Fact *f=owner_fact(c,cell->owner);yyjson_val *interval=f?numeric_interval(c,bundle,cell,f):NULL;
        if(!interval){complete=false;continue;}
        yyjson_mut_val *key=yyjson_mut_obj(c->doc),*dimensions=yyjson_mut_obj(c->doc);
        bool ok=key&&dimensions&&yyjson_mut_obj_add_val(c->doc,key,"scope",yyjson_val_mut_copy(c->doc,get(cell->cell,"scope_id")))&&
            yyjson_mut_obj_add_val(c->doc,key,"report",yyjson_val_mut_copy(c->doc,get(cell->cell,"report_set_id")))&&
            yyjson_mut_obj_add_strcpy(c->doc,key,"definition",f->kind);
        const char *energy[]={"service_id","zone_ids","system_ids","energy_boundary"};
        const char *water[]={"service_boundary","source_type","energy_boundary"};
        const char *const *fields=!strcmp(f->kind,"DeliveredEnergy")?energy:water;
        size_t field_count=!strcmp(f->kind,"DeliveredEnergy")?4u:3u;
        yyjson_val *source=!strcmp(f->kind,"DeliveredEnergy")?get(f->value,"coverage"):f->value;
        for(size_t j=0;j<field_count&&ok;++j){yyjson_val *v=get(source,fields[j]);
            if(v)ok=yyjson_mut_obj_add_val(c->doc,dimensions,fields[j],yyjson_val_mut_copy(c->doc,v));}
        ok=ok&&yyjson_mut_obj_add_val(c->doc,key,"dimensions",dimensions);
        if(!ok){(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory temporal key allocation failed");break;}
        yyjson_mut_doc_set_root(c->doc,key);yyjson_alc alc={c->a->allocate,c->a->resize,c->a->release,c->a->context};
        yyjson_doc *immutable=yyjson_mut_doc_imut_copy(c->doc,&alc);
        if(!immutable){(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory temporal key freeze failed");break;}
        times[count]=(Time){.cell=cell,.interval=interval};
        c->status=bc_canonical_digest(c->a,BC_CANONICAL_JSON,yyjson_doc_get_root(immutable),"record",times[count].group,c->error);
        yyjson_doc_free(immutable);++count;
    }
    if(count&&c->status==BC_OK){
        yyjson_val *project=get(c->base,"project_revision");BcStringView period=bc_json_string(get(get(project,"reference_period"),"value"));
        BcStringView year=bc_json_number(get(project,"assessment_start_year"));unsigned years=0,start_year=0;
        bool integral=period.len>0&&period.len<=4&&year.len==4;
        for(size_t i=0;i<period.len&&integral;++i){if(period.data[i]<'0'||period.data[i]>'9')integral=false;else years=years*10u+(unsigned)(period.data[i]-'0');}
        for(size_t i=0;i<year.len&&integral;++i){if(year.data[i]<'0'||year.data[i]>'9')integral=false;else start_year=start_year*10u+(unsigned)(year.data[i]-'0');}
        if(!integral||!years||start_year+years>9999u||!is(get(get(get(project,"reference_period"),"unit"),"unit_id"),"year"))complete=false;
        else{
            char begin[32],end[32];(void)snprintf(begin,sizeof(begin),"%04u-01-01T00:00:00Z",start_year);(void)snprintf(end,sizeof(end),"%04u-01-01T00:00:00Z",start_year+years);
            if(count>1)qsort(times,count,sizeof(*times),time_order);
            for(size_t i=0;i<count&&step(c);){size_t next=i+1;while(next<count&&!strcmp(times[i].group,times[next].group))++next;
                const char *cursor=begin;size_t cursor_len=strlen(begin);
                for(size_t j=i;j<next&&step(c);++j){yyjson_val *a=get(times[j].interval,"start"),*b=get(times[j].interval,"end");
                    if(instant(text(a),yyjson_get_len(a),begin,strlen(begin))<0||instant(text(b),yyjson_get_len(b),end,strlen(end))>0)
                        (void)fail(c,BC_INVALID_INPUT,"INVENTORY_INTERVAL_OUTSIDE_PERIOD","An operational contribution is outside the exact pinned reference period");
                    if(instant(text(a),yyjson_get_len(a),cursor,cursor_len)>0)complete=false;
                    if(instant(text(b),yyjson_get_len(b),cursor,cursor_len)>0){cursor=text(b);cursor_len=yyjson_get_len(b);}
                }
                if(instant(cursor,cursor_len,end,strlen(end)))complete=false;
                i=next;
            }
        }
    }
    bc_free(c->a,times);return complete&&c->status==BC_OK;
}
static bool make_string(Check *c,yyjson_mut_val *object,const char *key,const char *value){
    if(yyjson_mut_obj_add_strcpy(c->doc,object,key,value))return true;
    (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory result text allocation failed");return false;
}
static BcStatus freeze_result(Check *c,yyjson_mut_val *root,BcJson *out){
    if(c->status!=BC_OK)return c->status;
    yyjson_mut_doc_set_root(c->doc,root);yyjson_alc alc={c->a->allocate,c->a->resize,c->a->release,c->a->context};
    yyjson_doc *immutable=yyjson_mut_doc_imut_copy(c->doc,&alc);
    if(immutable)*out=(BcJson){immutable,c->a};else (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory result freeze failed");
    return c->status;
}
static BcStatus result(Check *c,yyjson_val *bundle,Plan *p,const bool *calculated,size_t count,BcCompletenessResult *out){
    if(count!=p->cell_count||(count&&!calculated))return fail(c,BC_INVALID_INPUT,"INVENTORY_NUMERIC_RESULT_MISMATCH","Actual numeric flags must match the exact frozen coverage plan");
    bool time_complete=temporal(c,bundle,p),complete=p->inventory_complete&&time_complete&&count>0;
    yyjson_mut_val *coverage=yyjson_mut_obj(c->doc),*cells=yyjson_mut_arr(c->doc),*limitations=yyjson_mut_arr(c->doc);
    if(!coverage||!cells||!limitations)return fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory coverage allocation failed");
    for(size_t i=0;i<p->cell_count&&step(c);++i){Cell *cell=&p->cells[i];yyjson_val *category=cell->category;
        yyjson_val *justification=cell->treatment?cell->treatment:category,*state=get(justification,"state");
        bool known=calculated[cell->original],justified=cell->treatment||(!cell->member&&(is(state,"excluded")||is(state,"not_applicable")));
        if(known&&!cell->owner)(void)fail(c,BC_INVALID_INPUT,"INVENTORY_NUMERIC_OWNER_MISSING","A calculated inventory cell has no actual typed process owner");
        if(justified&&(known||cell->owner))(void)fail(c,BC_INVALID_INPUT,"INVENTORY_EXCLUDED_NUMERIC_CONFLICT","An excluded/not-applicable category cannot publish numeric contributions");
        if(!known&&!justified)complete=false;
        yyjson_mut_val *v=yyjson_val_mut_copy(c->doc,cell->cell),*refs=yyjson_mut_arr(c->doc),*e=yyjson_mut_obj(c->doc),*revision=yyjson_mut_obj(c->doc);
        bool ok=v&&refs&&e&&revision&&yyjson_mut_obj_add_str(c->doc,e,"definition","Evidence")&&
            yyjson_mut_obj_add_val(c->doc,revision,"id",yyjson_val_mut_copy(c->doc,get(c->anchor,"id")))&&
            yyjson_mut_obj_add_val(c->doc,revision,"content_hash",yyjson_val_mut_copy(c->doc,get(c->anchor,"content_hash")))&&
            yyjson_mut_obj_add_val(c->doc,e,"revision",revision)&&yyjson_mut_arr_append(refs,e);
        yyjson_arr_iter evidence_refs=yyjson_arr_iter_with(get(justification,"evidence_refs"));yyjson_val *r;
        while((r=yyjson_arr_iter_next(&evidence_refs))){yyjson_mut_val *entry=yyjson_mut_obj(c->doc);
            ok=ok&&entry&&yyjson_mut_obj_add_str(c->doc,entry,"definition","Evidence")&&yyjson_mut_obj_add_val(c->doc,entry,"revision",yyjson_val_mut_copy(c->doc,r))&&yyjson_mut_arr_append(refs,entry);}
        ok=ok&&make_string(c,v,"state",known?"calculated_generic":justified?text(state):"missing")&&
            make_string(c,v,"reason",known?"Actual deterministic contribution under the exact reviewed inventory and profile.":text(get(justification,"reason")))&&
            yyjson_mut_obj_add_val(c->doc,v,"rule_id",justified?yyjson_val_mut_copy(c->doc,get(justification,"rule_id")):yyjson_mut_null(c->doc))&&
            yyjson_mut_obj_add_val(c->doc,v,"evidence_refs",refs)&&yyjson_mut_arr_append(cells,v);
        if(!ok)(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory coverage cell allocation failed");
    }
    bool whole=false;
    /* Route flags can restrict a claim, never authorize it. */
    yyjson_val *route;yyjson_arr_iter routes=yyjson_arr_iter_with(get(get(bundle,"calculation_plan"),"active_routes"));
    while((route=yyjson_arr_iter_next(&routes)))if(is(route,"WHOLE_LIFE"))whole=complete&&p->whole_allowed;
    yyjson_val *reports=get(get(bundle,"calculation_plan"),"report_sets");
    for(size_t i=0;i<yyjson_arr_size(reports);++i)if(!yyjson_get_bool(get(yyjson_arr_get(reports,i),"whole_life_scope_allowed")))whole=false;
    if(!p->inventory_complete&&!yyjson_mut_arr_add_str(c->doc,limitations,"Reviewed inventory still contains expected or missing categories."))
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory limitation allocation failed");
    if(!time_complete&&!yyjson_mut_arr_add_str(c->doc,limitations,"Operational sources do not establish complete coverage of the pinned reference period."))
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory limitation allocation failed");
    if(!complete&&!yyjson_mut_arr_add_str(c->doc,limitations,"Known contributions are partial; missing inventory, module or temporal coverage is not zero."))
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory limitation allocation failed");
    (void)make_string(c,coverage,"profile_completeness",complete?"complete":"partial");
    (void)make_string(c,coverage,"result_scope_label",whole?"whole_life":p->narrow?"selected_materials":"limited_lifecycle");
    if(!yyjson_mut_obj_add_val(c->doc,coverage,"cells",cells)||!yyjson_mut_obj_add_val(c->doc,coverage,"limitations",limitations))
        (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory coverage result allocation failed");
    if(c->status==BC_OK)(void)freeze_result(c,coverage,&out->coverage);
    yyjson_mut_val *totals=yyjson_mut_arr(c->doc);
    for(size_t i=0;i<yyjson_arr_size(reports)&&step(c);++i){yyjson_val *id=get(yyjson_arr_get(reports,i),"report_set_id");bool required=false;
        for(size_t j=0;j<p->cell_count;++j)if(p->cells[j].required&&equal(get(p->cells[j].cell,"report_set_id"),id))required=true;
        yyjson_mut_val *v=yyjson_mut_obj(c->doc);
        if(!v||!yyjson_mut_obj_add_val(c->doc,v,"report_set_id",yyjson_val_mut_copy(c->doc,id))||
           !yyjson_mut_obj_add_bool(c->doc,v,"complete_for_profile",complete&&required)||!yyjson_mut_arr_append(totals,v))
            (void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","Inventory report completeness allocation failed");
    }
    if(c->status==BC_OK)(void)freeze_result(c,totals,&out->reports);
    if(c->status==BC_OK){out->enabled=true;out->complete=complete;out->whole_life=whole;}
    return c->status;
}
void bc_completeness_result_free(BcCompletenessResult *result){
    if(result){bc_json_free(&result->coverage);bc_json_free(&result->reports);*result=(BcCompletenessResult){0};}
}
BcStatus bc_completeness_validate(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *bundle,
    const BcCalculationLimits *limits,BcCalculationDiagnostics *diagnostics,BcError *error){
    if(!a||!schemas||!yyjson_is_obj(bundle))return bc_error(error,BC_INVALID_INPUT,"INVENTORY_ARGUMENT","","Exact frozen inventory source context is required");
    Check c;init(&c,a,schemas,get(bundle,"base_bundle"),get(bundle,"resource_revisions"),get(bundle,"base_support_records"),limits,diagnostics,error);
    Plan p={0};
    if(c.status==BC_OK&&c.policy)frozen(&c,bundle);
    if(c.status==BC_OK&&c.policy)plan(&c,bundle,&p);
    BcStatus status=c.status;plan_clear(&c,&p);clear(&c);return status;
}
BcStatus bc_completeness_evaluate(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *bundle,
    const bool *calculated,size_t count,const BcCalculationLimits *limits,BcCalculationDiagnostics *diagnostics,
    BcCompletenessResult *out,BcError *error){
    if(out)*out=(BcCompletenessResult){0};
    if(!a||!schemas||!yyjson_is_obj(bundle)||!out)return bc_error(error,BC_INVALID_INPUT,"INVENTORY_ARGUMENT","","Exact frozen inventory source context and output are required");
    Check c;init(&c,a,schemas,get(bundle,"base_bundle"),get(bundle,"resource_revisions"),get(bundle,"base_support_records"),limits,diagnostics,error);
    Plan p={0};
    if(c.status==BC_OK&&c.policy)frozen(&c,bundle);
    if(c.status==BC_OK&&c.policy)plan(&c,bundle,&p);
    if(c.status==BC_OK&&c.policy)(void)result(&c,bundle,&p,calculated,count,out);
    BcStatus status=c.status;if(status!=BC_OK)bc_completeness_result_free(out);plan_clear(&c,&p);clear(&c);return status;
}
