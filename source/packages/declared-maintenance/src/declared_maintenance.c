#include "bc/declared_maintenance.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcError *error;
    BcStatus status;
    BcDeclaredMaintenanceLimits limits;
    size_t checks;
    yyjson_mut_doc *doc;
} Dm;
static yyjson_val *f(yyjson_val *v,const char *k){return yyjson_obj_get(v,k);}
static const char *s(yyjson_val *v,const char *k){const char *p=yyjson_get_str(f(v,k));return p?p:"";}
static bool is(yyjson_val *v,const char *text){return yyjson_equals_str(v,text);}
static bool eq(yyjson_val *a,yyjson_val *b){return a&&b&&bc_json_equal(a,b);}
static BcStatus fail(Dm *d,BcStatus st,const char *code,const char *message){
    if(d->status==BC_OK)d->status=bc_error(d->error,st,code,"declared_maintenance",message);
    return d->status;
}
static bool step(Dm *d){
    if(d->status!=BC_OK)return false;
    if(d->limits.cancelled&&d->limits.cancelled(d->limits.cancellation_context)){
        (void)fail(d,BC_CANCELLED,"MAINTENANCE_CANCELLED","Maintenance source validation was cancelled");return false;
    }
    if(d->checks++>=d->limits.max_reference_checks){
        (void)fail(d,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT","Maintenance source work exceeds its finite budget");return false;
    }
    return true;
}
static void *alloc(void *ctx,size_t n){return bc_alloc(ctx,n);}
static void *resize(void *ctx,void *p,size_t old,size_t n){return bc_resize(ctx,p,old,n);}
static void release(void *ctx,void *p){bc_free(ctx,p);}
static yyjson_mut_val *object(Dm *d){
    yyjson_mut_val *v=d->status==BC_OK?yyjson_mut_obj(d->doc):NULL;
    if(!v&&d->status==BC_OK)(void)fail(d,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY","Maintenance allocation failed");
    return v;
}
static yyjson_mut_val *array(Dm *d){
    yyjson_mut_val *v=d->status==BC_OK?yyjson_mut_arr(d->doc):NULL;
    if(!v&&d->status==BC_OK)(void)fail(d,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY","Maintenance allocation failed");
    return v;
}
static void put(Dm *d,yyjson_mut_val *v,const char *k,yyjson_mut_val *value){
    if(d->status==BC_OK&&(!value||!yyjson_mut_obj_add_val(d->doc,v,k,value)))
        (void)fail(d,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY","Maintenance allocation failed");
}
static void copy(Dm *d,yyjson_mut_val *v,const char *k,yyjson_val *value){
    if(d->status==BC_OK)put(d,v,k,value?yyjson_val_mut_copy(d->doc,value):yyjson_mut_null(d->doc));
}
static void text(Dm *d,yyjson_mut_val *v,const char *k,const char *value){
    if(d->status==BC_OK)put(d,v,k,yyjson_mut_strcpy(d->doc,value));
}
static void append(Dm *d,yyjson_mut_val *v,yyjson_mut_val *value){
    if(d->status==BC_OK&&(!value||!yyjson_mut_arr_append(v,value)))
        (void)fail(d,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY","Maintenance allocation failed");
}
static yyjson_doc *immutable(Dm *d,yyjson_mut_val *v){
    yyjson_alc a={alloc,resize,release,d->a};
    yyjson_doc *out=d->status==BC_OK?yyjson_mut_val_imut_copy(v,&a):NULL;
    if(!out&&d->status==BC_OK)(void)fail(d,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY","Maintenance allocation failed");
    return out;
}
static void digest(Dm *d,BcCanonicalProfile profile,yyjson_val *v,char out[65]){
    if(d->status==BC_OK)d->status=bc_canonical_digest(d->a,profile,v,"record",out,d->error);
}
static void interpreted_digest(Dm *d,yyjson_val *v,char out[65]){
    if(!f(v,"review_ref")){digest(d,BC_CANONICAL_WHOLE_LIFE,v,out);return;}
    yyjson_mut_val *copy=d->status==BC_OK?yyjson_val_mut_copy(d->doc,v):NULL;
    if(!copy&&d->status==BC_OK)(void)fail(d,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY","Maintenance allocation failed");
    if(copy)yyjson_mut_obj_remove_key(copy,"review_ref");
    yyjson_doc *value=immutable(d,copy);
    if(value)digest(d,BC_CANONICAL_WHOLE_LIFE,yyjson_doc_get_root(value),out);
    yyjson_doc_free(value);
}
static void seal(Dm *d,yyjson_mut_val *v){
    yyjson_doc *snapshot=immutable(d,v);char hash[65];
    if(snapshot)digest(d,BC_CANONICAL_BASE,yyjson_doc_get_root(snapshot),hash);
    yyjson_doc_free(snapshot);if(d->status==BC_OK)text(d,v,"content_hash",hash);
}
static bool pin(Dm *d,yyjson_val *ref,yyjson_val *v,BcCanonicalProfile profile){
    char hash[65];if(!step(d))return false;
    if(!v||strcmp(s(ref,"id"),s(v,"id"))){(void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_PIN","Exact selected source is missing or has another identity");return false;}
    digest(d,profile,v,hash);
    if(d->status==BC_OK&&(strcmp(s(ref,"content_hash"),hash)||(f(v,"content_hash")&&strcmp(s(v,"content_hash"),hash))))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_PIN","Selected source contents differ from their exact pin");
    return d->status==BC_OK;
}
static yyjson_mut_val *pin_value(Dm *d,yyjson_val *v){
    yyjson_mut_val *out=object(d);copy(d,out,"id",f(v,"id"));copy(d,out,"content_hash",f(v,"content_hash"));
    return out;
}
static bool has(Dm *d,yyjson_val *values,yyjson_val *wanted){
    for(size_t i=0;i<yyjson_arr_size(values)&&step(d);i++)if(eq(yyjson_arr_get(values,i),wanted))return true;
    return false;
}
static yyjson_val *find(Dm *d,yyjson_val *rows,const char *key,yyjson_val *id){
    yyjson_val *out=NULL;
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(d);i++)if(eq(f(yyjson_arr_get(rows,i),key),id)){
        if(out){(void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_AMBIGUOUS","Selected source identity is duplicated");break;}out=yyjson_arr_get(rows,i);
    }
    if(!out&&d->status==BC_OK)(void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_MISSING","Selected source is outside the exact effective source closure");
    return out;
}
static yyjson_val *selected(Dm *d,yyjson_val *base,yyjson_val *selection,const char *key,const char *rows){
    yyjson_val *ref=f(selection,key),*v=find(d,f(base,rows),"id",f(ref,"id"));(void)pin(d,ref,v,BC_CANONICAL_BASE);
    return v;
}
static int compare(Dm *d,yyjson_val *a,yyjson_val *b){
    int result=0;if(d->status==BC_OK)d->status=bc_decimal_compare_numbers(bc_json_string(a),bc_json_string(b),&result,d->error);return result;
}
static bool number(Dm *d,yyjson_val *v,const char *wanted){
    int result=0;if(d->status==BC_OK)d->status=bc_decimal_compare_numbers(bc_json_string(v),(BcStringView){wanted,strlen(wanted)},&result,d->error);return d->status==BC_OK&&result==0;
}
static void accepted(Dm *d,yyjson_val *base,yyjson_val *value,const char *scope){
    yyjson_val *reviews=f(base,"review_decisions");size_t count=0;
    for(size_t i=0;i<yyjson_arr_size(reviews)&&step(d);i++){
        yyjson_val *r=yyjson_arr_get(reviews,i);
        if(!eq(f(r,"subject_id"),f(value,"id"))||!is(f(r,"approval_scope"),scope))continue;
        count++;
        if(!is(f(r,"decision"),"accepted")||!eq(f(r,"subject_content_hash"),f(value,"content_hash"))||
           !eq(f(r,"interpreted_value_hash"),f(value,"content_hash")))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_REVIEW_REQUIRED","Selected BASE source requires its exact accepted review");
    }
    if(d->status==BC_OK&&count!=1)(void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_REVIEW_REQUIRED","One exact accepted BASE source review is required");
}
static void source_evidence(Dm *d,yyjson_val *refs,yyjson_val *review,yyjson_val *selection,yyjson_val *base){
    for(size_t i=0;i<yyjson_arr_size(refs)&&step(d);i++){
        yyjson_val *ref=f(yyjson_arr_get(refs,i),"revision");
        if(!has(d,f(selection,"evidence_revisions"),ref)||!has(d,f(review,"dependency_hashes"),f(ref,"content_hash")))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_EVIDENCE_REQUIRED","Original source evidence must be selected and bound by source acceptance");
        yyjson_val *evidence=find(d,f(base,"evidence"),"id",f(ref,"id"));
        (void)pin(d,ref,evidence,BC_CANONICAL_BASE);accepted(d,base,evidence,"evidence_anchor");
    }
}
static yyjson_val *source(Dm *d,yyjson_val *envelope,yyjson_val *expected,const char *kind,yyjson_val *selection,yyjson_val *base){
    yyjson_val *sel=f(envelope,"selection"),*v=f(envelope,"value"),*review=f(envelope,"acceptance"),*review_ref=f(sel,"acceptance_revision");
    if(!eq(sel,expected)||!is(f(sel,"definition"),kind))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_PIN","Source envelope does not match its explicit selection");
    (void)pin(d,f(sel,"revision"),v,BC_CANONICAL_WHOLE_LIFE);
    (void)pin(d,f(review_ref,"revision"),review,BC_CANONICAL_WHOLE_LIFE);
    if(!is(f(v,"review_state"),"accepted")||!is(f(review,"decision"),"accepted"))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_REVIEW_REQUIRED","Source aggregate/event/factor is not accepted");
    if(is(f(review_ref,"kind"),"InputAcceptanceReview")){
        yyjson_val *subject=f(review,"subject");
        if(!is(f(subject,"namespace"),"whole_life")||!is(f(subject,"definition"),kind)||!eq(f(subject,"revision"),f(sel,"revision")))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_REVIEW_REQUIRED","Source acceptance receipt does not bind the exact entity");
    }else if(!is(f(f(review,"reviewed_subject"),"definition"),kind)||!eq(f(f(review,"reviewed_subject"),"id"),f(v,"id")))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_REVIEW_REQUIRED","Explicit source review has another subject");
    /* The review recipe excludes its own receipt pointer. Full revision pins
     * above still seal review_ref and every other source field. A valid receipt
     * may be reused by a later resource revision containing the same entity. */
    char hash[65];interpreted_digest(d,v,hash);
    if(d->status==BC_OK&&strcmp(s(review,"interpreted_value_hash"),hash))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_SOURCE_REVIEW_REQUIRED","Source acceptance interpreted digest differs");
    source_evidence(d,f(v,"evidence_refs"),review,selection,base);
    return v;
}
static void cohort_rule(Dm *d,yyjson_val *profile,const char *kind,const char *strategy){
    yyjson_val *rules=f(profile,"rules"),*selected_rule=NULL;size_t count=0;
    for(size_t i=0;i<yyjson_arr_size(rules)&&step(d);i++){
        yyjson_val *r=yyjson_arr_get(rules,i);if(!is(f(r,"rule_kind"),kind))continue;
        count++;selected_rule=r;
    }
    if(count!=1||!is(f(selected_rule,"strategy_id"),strategy)||!is(f(selected_rule,"strategy_revision"),"1")||
       (!is(f(selected_rule,"choice_status"),"fixed")&&!is(f(selected_rule,"choice_status"),"project_choice")))
        (void)fail(d,BC_CAPABILITY_UNAVAILABLE,"MAINTENANCE_LIFETIME_RULE_REQUIRED","Known equipment lifetime requires the exact pinned discrete replacement and strict endpoint rules");
}
static bool life_known(Dm *d,yyjson_val *q,yyjson_val *envelope,yyjson_val *selection,yyjson_val *base){
    if(!is(f(q,"state"),"known"))return false;
    if(!is(f(q,"quantity_kind"),"time")||!is(f(q,"unit_id"),"yr")||number(d,f(q,"value"),"0"))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_LIFETIME_UNITS","Known equipment lifetime must be a positive exact year quantity");
    source_evidence(d,f(q,"evidence_refs"),f(envelope,"acceptance"),selection,base);
    return true;
}
static void source_cohort(Dm *d,yyjson_val *envelope,yyjson_val *selection,yyjson_val *base,yyjson_val *first_event,yyjson_val *last){
    yyjson_val *equipment=f(envelope,"value"),*installation=f(equipment,"installation_state"),
        *life=f(equipment,"service_life"),*remaining=f(installation,"remaining_life"),*profile=f(base,"methodology_profile"),
        *period=f(f(base,"project_revision"),"reference_period");
    bool known=life_known(d,life,envelope,selection,base),explicit_remaining=life_known(d,remaining,envelope,selection,base);
    if(is(f(installation,"kind"),"new")&&compare(d,f(installation,"installed_at_years"),f(first_event,"time_years"))>0)
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_COHORT_CHANGED","Covered service precedes the source equipment installation");
    /* Unknown life is not zero, infinity or an asserted full-period stock proof.
     * Only the explicitly pinned discrete accounting rule gives known life a
     * replacement meaning; it is not a universal physical-expiry assumption. */
    if((!known&&!explicit_remaining)||d->status!=BC_OK)return;
    cohort_rule(d,profile,"replacement_schedule","discrete_k_times_service_life");
    cohort_rule(d,profile,"endpoint","strictly_before_reference_period");
    if(!is(f(f(period,"unit"),"dimension"),"time")||!is(f(f(period,"unit"),"unit_id"),"year"))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_LIFETIME_UNITS","Project period must use the exact pinned BASE year unit");
    BcString first={0};BcStringView expected={0};uint32_t flags=0;
    if(d->status==BC_OK&&known){
        BcDecimalOperation op=is(f(installation,"kind"),"new")?BC_DECIMAL_ADD:BC_DECIMAL_SUBTRACT;
        BcStringView left=is(f(installation,"kind"),"new")?bc_json_string(f(installation,"installed_at_years")):bc_json_string(f(life,"value"));
        BcStringView right=is(f(installation,"kind"),"new")?bc_json_string(f(life,"value")):bc_json_string(f(installation,"age_years"));
        d->status=bc_decimal_calculate(d->a,op,BC_DECIMAL_STRICT_V1,left,right,&first,&flags,d->error);
        expected=(BcStringView){first.data,first.len};
    }
    if(d->status==BC_OK&&explicit_remaining){
        BcStringView value=bc_json_string(f(remaining,"value"));int result=0;
        if(known)d->status=bc_decimal_compare_numbers(expected,value,&result,d->error);
        if(d->status==BC_OK&&known&&result!=0)
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_LIFETIME_CONFLICT","Source remaining life differs from service life minus retained age");
        if(!known)expected=value;
    }
    if(d->status==BC_OK){
        int positive=0,before_end=0,by_last=0;
        d->status=bc_decimal_compare_numbers(expected,(BcStringView){"0",1},&positive,d->error);
        if(d->status==BC_OK)d->status=bc_decimal_compare_numbers(expected,bc_json_string(f(period,"value")),&before_end,d->error);
        if(d->status==BC_OK)d->status=bc_decimal_compare_numbers(expected,bc_json_string(f(last,"time_years")),&by_last,d->error);
        if(d->status==BC_OK&&(positive<=0||(before_end<0&&by_last<=0)))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_COHORT_CHANGED","Pinned lifetime rule changes source stock before or at the last covered service; same-year ordering is unproven");
    }
    bc_string_free(&first);
}
static yyjson_val *rule(Dm *d,yyjson_val *profile,yyjson_val *id){
    yyjson_val *out=find(d,f(profile,"rules"),"rule_id",id);
    if(!is(f(out,"strategy_id"),BC_DECLARED_MAINTENANCE_STRATEGY)||!is(f(out,"strategy_revision"),"1")||
       !is(f(out,"choice_status"),"project_choice")||!is(f(out,"verification_status"),"explicit_project_convention")||
       !is(f(f(f(out,"parameters"),"application_basis"),"literal"),"aggregate_once")||
       !is(f(f(f(out,"parameters"),"count_basis"),"literal"),"one_installed_item"))
        (void)fail(d,BC_CAPABILITY_UNAVAILABLE,"MAINTENANCE_PROFILE_OPT_IN_REQUIRED","Opaque aggregate booking requires the exact explicit non-normative project strategy");
    return out;
}
static void identity(Dm *d,yyjson_val *binding,char id[37]){
    if(d->status!=BC_OK)return;
    yyjson_mut_val *key=array(d);append(d,key,yyjson_mut_strcpy(d->doc,"building-carbon:declared-maintenance:opaque-B2:v1"));
    append(d,key,yyjson_val_mut_copy(d->doc,f(binding,"project_id")));append(d,key,yyjson_val_mut_copy(d->doc,f(binding,"selection")));
    append(d,key,yyjson_val_mut_copy(d->doc,f(binding,"plan_revision")));
    yyjson_doc *v=immutable(d,key);BcString bytes={0};char hash[65];
    if(d->status==BC_OK)d->status=bc_canonical_encode(d->a,BC_CANONICAL_JSON,yyjson_doc_get_root(v),"",&bytes,d->error);
    if(d->status==BC_OK)d->status=bc_sha256(bytes.data,bytes.len,hash,d->error);
    bc_string_free(&bytes);yyjson_doc_free(v);
    if(d->status!=BC_OK)return;
    hash[12]='8';const char variants[]="89ab";unsigned nibble=(unsigned)(hash[16]<='9'?hash[16]-'0':hash[16]-'a'+10);hash[16]=variants[nibble&3u];
    (void)snprintf(id,37,"%.8s-%.4s-%.4s-%.4s-%.12s",hash,hash+8,hash+12,hash+16,hash+20);
}
static void project(Dm *d,yyjson_val *binding,yyjson_val *base,yyjson_mut_val **out){
    if(d->status==BC_OK)d->status=bc_schema_validate(d->schemas,"maintenance_rt","Binding",binding,d->error);
    (void)pin(d,binding,binding,BC_CANONICAL_BASE);
    yyjson_val *sel=f(binding,"selection"),*profile=f(base,"methodology_profile"),*plan=f(base,"lifecycle_plan"),*scope=f(base,"assessment_scope");
    (void)pin(d,f(sel,"methodology_profile_revision"),profile,BC_CANONICAL_BASE);
    (void)pin(d,f(binding,"plan_revision"),plan,BC_CANONICAL_BASE);(void)rule(d,profile,f(sel,"profile_rule_id"));
    yyjson_val *resource=find(d,f(base,"resource_revisions"),"id",f(f(binding,"lifecycle_resource_revision"),"id"));
    (void)pin(d,f(binding,"lifecycle_resource_revision"),resource,BC_CANONICAL_BASE);
    if(!is(f(resource,"resource_type"),"lifecycle_plan")||!eq(f(resource,"payload"),plan)||
       !eq(f(binding,"project_id"),f(f(base,"project_revision"),"project_id"))||
       !eq(f(binding,"workspace_id"),f(f(base,"project_revision"),"workspace_id")))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_PLAN_PIN","Binding is outside its exact selected project and lifecycle plan");
    yyjson_val *use=selected(d,base,sel,"material_use_revision","material_uses"),*q=selected(d,base,sel,"quantity_revision","quantity_observations"),
        *product=selected(d,base,sel,"product_revision","product_revisions"),*mapping=selected(d,base,sel,"mapping_revision","mapping_decisions"),
        *impact=selected(d,base,sel,"impact_revision","factor_observations"),*declaration=selected(d,base,sel,"declaration_revision","declaration_revisions");
    accepted(d,base,q,"quantity_value");accepted(d,base,mapping,"mapping");accepted(d,base,impact,"impact_value");
    yyjson_val *qs=find(d,f(base,"quantity_selections"),"material_use_id",f(use,"id"));
    if(!eq(f(qs,"quantity_observation_id"),f(q,"id"))||!eq(f(mapping,"material_use_id"),f(use,"id"))||
       !eq(f(mapping,"product_revision"),f(sel,"product_revision"))||!eq(f(impact,"product_variant_id"),f(product,"product_variant_id"))||
       !eq(f(impact,"declaration_revision_id"),f(declaration,"id"))||!has(d,f(product,"declaration_revision_ids"),f(declaration,"id"))||
       !has(d,f(scope,"included_scope_ids"),f(use,"physical_scope_id")))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_PHYSICAL_IDENTITY","Exact included quantity/material/product/mapping/declaration binding is required");
    yyjson_val *basis=f(impact,"reference_basis"),*quantity=q;
    if(!number(d,f(quantity,"value"),"1")||!is(f(f(quantity,"unit"),"unit_id"),"item")||
       !is(f(f(quantity,"unit"),"dimension"),"count")||!eq(f(quantity,"unit"),f(basis,"unit"))||
       !number(d,f(basis,"quantity"),"1")||!is(f(impact,"declaration_state"),"declared")||!f(impact,"value")||
       !is(f(f(impact,"status"),"review"),"accepted")||yyjson_arr_size(f(impact,"covered_module_ids"))!=1||
       !is(yyjson_arr_get(f(impact,"covered_module_ids"),0),"B2"))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_FACTOR_BASIS","V1 requires one actual installed item and its exact declared B2 factor per item");
    yyjson_val *report=find(d,f(profile,"report_sets"),"report_set_id",f(sel,"report_set_id"));bool b2=false;
    for(size_t i=0;i<yyjson_arr_size(f(report,"module_refs"))&&step(d);i++){
        yyjson_val *module=yyjson_arr_get(f(report,"module_refs"),i);b2|=is(f(module,"module_id"),"B2")&&eq(f(module,"registry_revision_id"),f(impact,"module_registry_revision_id"));
    }
    if(!b2)(void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_REPORT_SET","Selected report set must explicitly include exact B2");
    yyjson_val *records=f(binding,"source_records"),*aggregate=source(d,f(records,"aggregate"),f(sel,"aggregate"),"DeclaredEventAggregation",sel,base),
        *equipment=source(d,f(records,"equipment"),f(sel,"equipment"),"EquipmentInstance",sel,base),*source_factor=NULL;
    BcStringView item_count=bc_json_number(f(equipment,"count"));
    if(!is(f(aggregate,"application_basis"),"aggregate_once")||!eq(f(aggregate,"scaling_rule_id"),f(sel,"profile_rule_id"))||
       item_count.len!=1||item_count.data[0]!='1'||!eq(f(equipment,"physical_scope_id"),f(use,"physical_scope_id"))||
       !eq(f(aggregate,"physical_scope_id"),f(use,"physical_scope_id"))||
       !is(f(f(equipment,"product_ref"),"definition"),"ProductRevision")||!eq(f(f(equipment,"product_ref"),"revision"),f(sel,"product_revision"))||
       !eq(f(aggregate,"declared_service_period_years"),f(f(f(base,"project_revision"),"reference_period"),"value")))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_AGGREGATE_SCOPE","Aggregate period/count/item/product/scope and explicit booking rule must agree");
    yyjson_val *factor_ref=f(aggregate,"factor_ref");
    if(is(f(factor_ref,"definition"),"ImpactObservation")){
        if(!eq(f(factor_ref,"revision"),f(sel,"impact_revision"))||!yyjson_is_null(f(sel,"source_factor"))||!yyjson_is_null(f(records,"source_factor")))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_FACTOR_ADOPTION","Aggregate does not name the exact selected BASE impact");
    }else{
        source_factor=source(d,f(records,"source_factor"),f(sel,"source_factor"),"FactorRevision",sel,base);
        yyjson_val *modules=f(source_factor,"covered_modules");
        if(!eq(f(factor_ref,"id"),f(source_factor,"id"))||!is(f(source_factor,"factor_kind"),"activity")||
           !is(f(f(source_factor,"value"),"state"),"known")||!is(f(f(source_factor,"reference_quantity"),"state"),"known")||
           !eq(f(f(source_factor,"value"),"value"),f(impact,"value"))||!is(f(f(source_factor,"value"),"unit_id"),"kgCO2e")||
           !number(d,f(f(source_factor,"reference_quantity"),"value"),"1")||!is(f(f(source_factor,"reference_quantity"),"unit_id"),"item")||
           !eq(f(source_factor,"method"),f(impact,"method"))||!eq(f(source_factor,"indicator_id"),f(impact,"indicator_id"))||
           yyjson_arr_size(modules)!=1||!is(f(yyjson_arr_get(modules,0),"module_id"),"B2")||
           !eq(f(yyjson_arr_get(modules,0),"registry_revision_id"),f(impact,"module_registry_revision_id")))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_FACTOR_ADOPTION","Explicit adoption must preserve the original factor value/basis/method/B2 boundary");
    }
    yyjson_val *events=f(records,"events"),*event_pins=f(sel,"events"),*covered=f(aggregate,"covered_event_refs"),*planned=f(plan,"events");
    size_t count=yyjson_arr_size(events);char count_text[32];(void)snprintf(count_text,sizeof(count_text),"%zu",count);
    if(!count||count>256||count!=yyjson_arr_size(event_pins)||count!=yyjson_arr_size(covered)||!number(d,f(aggregate,"event_count_included"),count_text))
        (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_EVENT_COUNT","Exact unique covered events must equal the declared included count");
    yyjson_mut_val *projected=object(d),*base_events=array(d),*source_event_refs=array(d);yyjson_val *last=NULL,*last_source=NULL;
    for(size_t i=0;i<count&&step(d);i++){
        yyjson_val *value=source(d,yyjson_arr_get(events,i),yyjson_arr_get(event_pins,i),"LifecycleEventExtension",sel,base);
        yyjson_val *ref=f(yyjson_arr_get(event_pins,i),"revision");size_t covered_count=0;yyjson_val *actual=NULL;
        for(size_t j=0;j<count&&step(d);j++)if(eq(f(yyjson_arr_get(covered,j),"id"),f(value,"id")))covered_count++;
        for(size_t j=0;j<i&&step(d);j++)if(eq(f(f(yyjson_arr_get(events,j),"value"),"id"),f(value,"id")))covered_count++;
        if(covered_count!=1||!is(f(value,"event_type"),"maintain")||!number(d,f(value,"affected_fraction"),"1")||
           !eq(f(f(value,"physical_item_ref"),"id"),f(equipment,"id"))||!eq(f(f(value,"aggregation_ref"),"id"),f(aggregate,"id"))||
           !is(f(f(value,"reporting_module"),"module_id"),"B2")||
           yyjson_arr_size(f(value,"incoming_products"))||yyjson_arr_size(f(value,"outgoing_flow_refs"))||
           yyjson_arr_size(f(value,"consumable_product_refs"))||yyjson_arr_size(f(value,"activity_factor_refs"))||yyjson_arr_size(f(value,"post_event_dependencies"))||
           (last_source&&compare(d,f(last_source,"time_years"),f(value,"time_years"))>=0))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_EVENT_BINDING","Ordered genuine maintenance events must be complete, distinct and owned by this opaque aggregate");
        for(size_t j=0;j<yyjson_arr_size(planned)&&step(d);j++){
            yyjson_val *event=yyjson_arr_get(planned,j);
            if(!eq(f(event,"physical_scope_id"),f(use,"physical_scope_id"))||!eq(f(event,"time_years"),f(value,"time_years")))continue;
            if(actual)(void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_EVENT_AMBIGUOUS","One covered source event needs one exact BASE maintenance event");
            actual=event;
        }
        if(!actual||!is(f(actual,"event_type"),"maintain")||!number(d,f(actual,"affected_fraction"),"1")||
           !eq(f(actual,"rule_id"),f(sel,"profile_rule_id"))||f(actual,"previous_instance_id")||f(actual,"new_instance_id"))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_EVENT_BINDING","Maintenance must not remove/reinstall stock or reset RSL");
        if(compare(d,f(value,"time_years"),f(aggregate,"declared_service_period_years"))>=0||number(d,f(value,"time_years"),"0"))
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_EVENT_PERIOD","Covered maintenance must be strictly within its exact declared period");
        append(d,base_events,d->status==BC_OK?yyjson_val_mut_copy(d->doc,actual):NULL);
        append(d,source_event_refs,d->status==BC_OK?yyjson_val_mut_copy(d->doc,ref):NULL);last=actual;last_source=value;
    }
    source_cohort(d,f(records,"equipment"),sel,base,f(yyjson_arr_get(events,0),"value"),last_source);
    size_t matching=0;
    for(size_t i=0;i<yyjson_arr_size(planned)&&step(d);i++){
        yyjson_val *event=yyjson_arr_get(planned,i);if(!eq(f(event,"physical_scope_id"),f(use,"physical_scope_id")))continue;
        if(is(f(event,"event_type"),"maintain"))matching++;
        else if(!is(f(event,"event_type"),"install")&&compare(d,f(event,"time_years"),f(last,"time_years"))<=0)
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_COHORT_CHANGED","V1 opaque coverage cannot cross a replacement/refurbishment/removal of the source item");
    }
    if(matching!=count)(void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_EVENT_COUNT","The selected plan contains unowned maintenance events in this physical scope");
    /* The actual factory may also derive replacements from reviewed RSL facts.
     * An opaque total for one source item cannot silently span those cohorts. */
    yyjson_val *derived=f(base,"lifecycle_events");
    for(size_t i=0;i<yyjson_arr_size(derived)&&step(d);i++){
        yyjson_val *event=yyjson_arr_get(derived,i);
        if(eq(f(event,"physical_scope_id"),f(use,"physical_scope_id"))&&
           !is(f(event,"event_type"),"maintain")&&!is(f(event,"event_type"),"install")&&
           compare(d,f(event,"time_years"),f(last,"time_years"))<=0)
            (void)fail(d,BC_INVALID_INPUT,"MAINTENANCE_COHORT_CHANGED","Opaque source coverage cannot cross an actual derived stock change");
    }
    char flow_id[37]={0};identity(d,binding,flow_id);
    yyjson_mut_val *flow=object(d),*activity=object(d),*selection=object(d),*factors=array(d);
    text(d,flow,"id",flow_id);copy(d,flow,"workspace_id",f(binding,"workspace_id"));copy(d,flow,"created_at",f(plan,"created_at"));copy(d,flow,"created_by",f(plan,"created_by"));
    copy(d,flow,"event_id",f(last,"id"));copy(d,flow,"scope_id",f(use,"physical_scope_id"));text(d,flow,"purpose","other");
    text(d,activity,"value","1");copy(d,activity,"unit",f(quantity,"unit"));put(d,flow,"activity",activity);
    copy(d,flow,"quantity_observation_id",f(q,"id"));seal(d,flow);
    text(d,selection,"physical_flow_id",flow_id);copy(d,selection,"event_id",f(last,"id"));copy(d,selection,"scope_id",f(use,"physical_scope_id"));
    copy(d,selection,"report_set_id",f(sel,"report_set_id"));append(d,factors,d->status==BC_OK?yyjson_val_mut_copy(d->doc,f(impact,"id")):NULL);put(d,selection,"factor_observation_ids",factors);
    put(d,projected,"binding_revision",pin_value(d,binding));put(d,projected,"events",base_events);put(d,projected,"flow",flow);put(d,projected,"selection",selection);
    put(d,projected,"source_event_revisions",source_event_refs);put(d,projected,"anchor_event_revision",pin_value(d,last));
    copy(d,projected,"declared_service_period_years",f(aggregate,"declared_service_period_years"));copy(d,projected,"event_count_included",f(aggregate,"event_count_included"));
    text(d,projected,"temporal_policy",BC_DECLARED_MAINTENANCE_STRATEGY);put(d,projected,"normative",d->status==BC_OK?yyjson_mut_false(d->doc):NULL);seal(d,projected);*out=projected;
}
static Dm begin(BcAllocator *a,BcSchemaRegistry *schemas,const BcDeclaredMaintenanceLimits *limits,BcError *error){
    Dm d={.a=a,.schemas=schemas,.error=error,.status=BC_OK,.limits={2000000u,NULL,NULL}};
    if(limits)d.limits=*limits;
    yyjson_alc alc={alloc,resize,release,a};d.doc=yyjson_mut_doc_new(&alc);
    if(!d.doc)(void)fail(&d,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY","Maintenance allocation failed");
    return d;
}
BcStatus bc_declared_maintenance_project(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *binding,yyjson_val *base,
    const BcDeclaredMaintenanceLimits *limits,size_t *checks,BcJson *out,BcError *error){
    if(out)memset(out,0,sizeof(*out));
    if(checks)*checks=0;
    if(!a||!schemas||!binding||!out)return bc_error(error,BC_INVALID_INPUT,"MAINTENANCE_ARGUMENT","","Maintenance projection requires exact inputs");
    Dm d=begin(a,schemas,limits,error);yyjson_mut_val *v=NULL;project(&d,binding,base?base:f(binding,"base_context"),&v);
    yyjson_doc *result=immutable(&d,v);
    if(d.status==BC_OK)d.status=bc_schema_validate(schemas,"maintenance_rt","Projection",yyjson_doc_get_root(result),error);
    if(d.status==BC_OK){out->doc=result;out->allocator=a;}else yyjson_doc_free(result);
    if(checks)*checks=d.checks;
    yyjson_mut_doc_free(d.doc);return d.status;
}
BcStatus bc_declared_maintenance_gate_bundle(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *bindings,yyjson_val *base,
    const BcDeclaredMaintenanceLimits *limits,size_t *checks,BcError *error){
    if(checks)*checks=0;
    if(!yyjson_arr_size(bindings))return BC_OK;
    if(!a||!schemas||!base||yyjson_arr_size(bindings)>128)return bc_error(error,BC_INVALID_INPUT,"MAINTENANCE_ARGUMENT","","Maintenance capture selection is invalid");
    Dm d=begin(a,schemas,limits,error);
    for(size_t i=0;i<yyjson_arr_size(bindings)&&step(&d);i++){
        yyjson_val *binding=yyjson_arr_get(bindings,i);yyjson_mut_val *expected=NULL;project(&d,binding,base,&expected);yyjson_doc *projection=immutable(&d,expected);
        yyjson_val *p=yyjson_doc_get_root(projection),*flow=f(p,"flow"),*selection=f(p,"selection");
        yyjson_val *actual=find(&d,f(base,"physical_flows"),"id",f(flow,"id"));
        if(!eq(actual,flow))(void)fail(&d,BC_INVALID_INPUT,"MAINTENANCE_PROJECTION_CHANGED","Selected flow differs from the exact once-only source projection");
        yyjson_val *events=f(p,"events");for(size_t j=0;j<yyjson_arr_size(events)&&step(&d);j++){
            yyjson_val *event=yyjson_arr_get(events,j),*found=find(&d,f(base,"lifecycle_events"),"id",f(event,"id"));
            if(!eq(found,event))(void)fail(&d,BC_INVALID_INPUT,"MAINTENANCE_PROJECTION_CHANGED","A covered maintenance event changed");
        }
        size_t used=0;yyjson_val *selections=f(base,"factor_selections"),*impact=f(f(binding,"selection"),"impact_revision");
        for(size_t j=0;j<yyjson_arr_size(selections)&&step(&d);j++){
            yyjson_val *row=yyjson_arr_get(selections,j);
            if(!eq(f(row,"scope_id"),f(flow,"scope_id"))||!has(&d,f(row,"factor_observation_ids"),f(impact,"id")))continue;
            used++;if(!eq(row,selection))(void)fail(&d,BC_INVALID_INPUT,"MAINTENANCE_DOUBLE_COUNT","Opaque maintenance aggregate is selected by another flow/event/report owner");
        }
        if(used!=1)(void)fail(&d,BC_INVALID_INPUT,"MAINTENANCE_DOUBLE_COUNT","Opaque maintenance aggregate must contribute once, never once per covered event");
        for(size_t j=0;j<i&&step(&d);j++)if(eq(f(f(yyjson_arr_get(bindings,j),"selection"),"aggregate"),f(f(binding,"selection"),"aggregate")))
            (void)fail(&d,BC_INVALID_INPUT,"MAINTENANCE_DOUBLE_COUNT","The exact same aggregate cannot have multiple selected bindings");
        yyjson_doc_free(projection);
    }
    if(checks)*checks=d.checks;
    yyjson_mut_doc_free(d.doc);return d.status;
}
bool bc_declared_maintenance_capture_required(yyjson_val *base){
    yyjson_val *rules=f(f(base,"methodology_profile"),"rules");
    for(size_t i=0;i<yyjson_arr_size(rules);i++){
        yyjson_val *rule_value=yyjson_arr_get(rules,i);
        if(!is(f(rule_value,"strategy_id"),BC_DECLARED_MAINTENANCE_STRATEGY))continue;
        yyjson_val *arrays[]={f(f(base,"lifecycle_plan"),"events"),f(base,"lifecycle_events")};
        for(size_t j=0;j<2;j++)for(size_t k=0;k<yyjson_arr_size(arrays[j]);k++){
            yyjson_val *event=yyjson_arr_get(arrays[j],k);
            if(is(f(event,"event_type"),"maintain")&&eq(f(event,"rule_id"),f(rule_value,"rule_id")))return true;
        }
    }
    return false;
}
