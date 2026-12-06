#include "base_physical.h"
#include "bc/epd_source_sets.h"
#include "bc/quantity_basis.h"
#include "bc/declared_maintenance.h"
#include "bc/average_replacements.h"
#include "bc/average_v2_application.h"

static BcStringView pv(const char *v) { return (BcStringView){v,strlen(v)}; }
static yyjson_val *profile_rule(ScBasePhysical *,const char *);
static BcStatus bad(ScBasePhysical *p,const char *code,const char *path,const char *detail) {
    return serr(p->c,BC_INVALID_INPUT,code,path,detail);
}
static int compare(ScBasePhysical *p,BcStringView a,BcStringView b) {
    int order=0;if(p->c->status==BC_OK)p->c->status=bc_decimal_compare_numbers(a,b,&order,p->c->error);return order;
}
static BcString math(ScBasePhysical *p,BcDecimalOperation operation,BcStringView a,BcStringView b) {
    BcString out={0};uint32_t flags=0;
    if(p->c->status==BC_OK)p->c->status=bc_decimal_calculate(p->c->a,operation,BC_DECIMAL_BASE_V1,a,b,&out,&flags,p->c->error);
    return out;
}
static yyjson_val *find(ScBasePhysical *p,const char *definition,yyjson_val *id,bool source) {
    ScIndexEntry *entry=sc_index_entry(p->c,source?p->source_index:p->c->index,definition,id);
    if(!entry&&source)entry=sc_index_entry(p->c,p->c->index,definition,id);
    return entry?entry->value:NULL;
}
/* Array snapshots own these borrowed values. Build each exact snapshot index
 * once, rather than charging a full event/selection scan for every material. */
static ScRecordIndex *rows_index(ScBasePhysical *p,const char *const *definitions,yyjson_val *const *arrays,size_t groups) {
    size_t count=0,bytes=0;
    for(size_t i=0;i<groups;i++){
        size_t n=yyjson_arr_size(arrays[i]);
        if(n>SIZE_MAX-count){(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_SIZE_OVERFLOW","records","Physical index count overflow");return NULL;}
        count+=n;
    }
    if(!bc_size_multiply(count,sizeof(BcScenarioRecord),&bytes)){
        (void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_SIZE_OVERFLOW","records","Physical index size overflow");return NULL;
    }
    BcScenarioRecord *records=bc_alloc(p->c->a,bytes?bytes:1);
    if(!records){soom(p->c);return NULL;}
    size_t n=0;
    for(size_t i=0;i<groups;i++)for(size_t j=0;j<yyjson_arr_size(arrays[i])&&step(p->c);j++)
        records[n++]=(BcScenarioRecord){definitions[i],sc_at(p->c,arrays[i],j)};
    ScRecordIndex *index=sc_index_create(p->c,records,n);bc_free(p->c->a,records);return index;
}
static yyjson_val *physical_record(ScBasePhysical *p,const char *definition,yyjson_val *id) {
    ScIndexEntry *entry=sc_index_entry(p->c,p->physical_index,definition,id);return entry?entry->value:NULL;
}
static bool included(ScBasePhysical *p,yyjson_val *id) {
    if(!step(p->c))return false;
    size_t lo=0,hi=p->scope_count;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;if(strcmp(ss(p->scope_ids[mid]),ss(id))<0)lo=mid+1;else hi=mid;}
    return lo<p->scope_count&&seq(p->scope_ids[lo],id);
}
static void evidence(ScBasePhysical *p,yyjson_val *value,size_t depth) {
    if(!value||!step(p->c))return;
    if(depth>64){(void)bad(p,"BASE_PHYSICAL_DEPTH_LIMIT","evidence_ids","Physical source nesting exceeds its bound");return;}
    if(yyjson_is_obj(value)){
        yyjson_val *ids=sf(value,"evidence_ids");
        for(size_t i=0;i<yyjson_arr_size(ids)&&step(p->c);i++){
            yyjson_val *anchor=find(p,"Evidence",sc_at(p->c,ids,i),false);
            if(!anchor){(void)bad(p,"BASE_PHYSICAL_EVIDENCE_MISSING","evidence_ids","Physical source evidence is outside the exact selected closure");break;}
            (void)p->reviewed(p->owner,"Evidence",anchor,"evidence_anchor");
        }
        yyjson_obj_iter it=yyjson_obj_iter_with(value);yyjson_val *key;
        while((key=yyjson_obj_iter_next(&it)))evidence(p,yyjson_obj_iter_get_val(key),depth+1);
    }else if(yyjson_is_arr(value))for(size_t i=0;i<yyjson_arr_size(value)&&step(p->c);i++)evidence(p,sc_at(p->c,value,i),depth+1);
}
static yyjson_val *unit(ScBasePhysical *p,yyjson_val *ref) {
    yyjson_val *registry=sf(p->sources->methodology_profile,"module_registry"),*rows=sf(registry,"units");
    if(!seq(sf(ref,"registry_revision_id"),sf(registry,"id"))){(void)bad(p,"BASE_PHYSICAL_UNIT_REGISTRY","unit","Physical quantity must use the exact pinned registry");return NULL;}
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++){
        yyjson_val *v=sc_at(p->c,rows,i);
        if(seq(sf(v,"unit_id"),sf(ref,"unit_id"))){if(!seq(sf(v,"dimension"),sf(ref,"dimension")))(void)bad(p,"BASE_PHYSICAL_UNIT_DIMENSION","unit","Physical quantity unit dimension differs from its pinned registry");return v;}
    }
    (void)bad(p,"BASE_PHYSICAL_UNIT_MISSING","unit","Physical unit is not registered");return NULL;
}
static BcString si(ScBasePhysical *p,yyjson_val *measurement,const char *dimension,const char *si_unit) {
    yyjson_val *u=unit(p,sf(measurement,"unit"));
    if(p->c->status==BC_OK&&(!sis(sf(u,"dimension"),dimension)||!sis(sf(u,"si_unit_id"),si_unit)))
        (void)bad(p,"BASE_PHYSICAL_UNIT_INCOMPATIBLE","unit","Physical quantity does not have the required explicit dimension and SI basis");
    if(compare(p,bc_json_string(sf(measurement,"value")),pv("0"))<0)(void)bad(p,"BASE_PHYSICAL_NEGATIVE_ACTIVITY","value","Physical source quantities cannot be negative");
    return math(p,BC_DECIMAL_MULTIPLY,bc_json_string(sf(measurement,"value")),bc_json_string(sf(u,"scale_to_si")));
}
static bool condition(ScBasePhysical *p,yyjson_val *basis,const char *key,yyjson_val *wanted) {
    yyjson_val *rows=sf(basis,"conditions");size_t matches=0;bool equal=false;
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++){
        yyjson_val *row=sc_at(p->c,rows,i);
        if(!sis(sf(row,"property_namespace"),"urn:building-carbon:physical-input")||!sis(sf(row,"property_id"),key))continue;
        matches++;equal=sis(sf(row,"property_revision"),"1")&&sis(sf(row,"operator"),"eq")&&seq(sf(row,"value"),wanted)&&yyjson_arr_size(sf(row,"evidence_ids"));
    }
    if(matches!=1||!equal)(void)bad(p,"BASE_PHYSICAL_FACTOR_CONDITION","reference_basis.conditions","Factor must explicitly bind the exact physical source boundary");
    return p->c->status==BC_OK;
}
static bool matches_condition(yyjson_val *rows,const char *key,yyjson_val *wanted) {
    size_t count=0;bool matches=false;yyjson_arr_iter it=yyjson_arr_iter_with(rows);yyjson_val *row;
    while((row=yyjson_arr_iter_next(&it)))if(sis(sf(row,"property_namespace"),"urn:building-carbon:physical-input")&&sis(sf(row,"property_id"),key)){
        count++;matches=sis(sf(row,"property_revision"),"1")&&sis(sf(row,"operator"),"eq")&&seq(sf(row,"value"),wanted)&&yyjson_arr_size(sf(row,"evidence_ids"));
    }
    return count==1&&matches;
}
static yyjson_val *factor(ScBasePhysical *p,yyjson_val *id) {
    yyjson_val *v=find(p,"ImpactObservation",id,false),*declaration=v?find(p,"DeclarationRevision",sf(v,"declaration_revision_id"),false):NULL;
    if(!v||!declaration||!sis(sf(v,"declaration_state"),"declared")||!sis(sf(sf(v,"status"),"review"),"accepted")||!sf(v,"value")){
        (void)bad(p,"BASE_PHYSICAL_FACTOR_MISSING","factor_observation_id","Physical process requires an exact declared, accepted factor and declaration");return NULL;
    }
    const char *date=ss(sf(p->sources->scenario_revision,"created_at"));
    if(!sis(sf(declaration,"declaration_status"),"active")||strlen(date)<10||strlen(ss(sf(declaration,"valid_from")))!=10||strlen(ss(sf(declaration,"valid_until")))!=10||memcmp(date,ss(sf(declaration,"valid_from")),10)<0||memcmp(date,ss(sf(declaration,"valid_until")),10)>0)
        (void)bad(p,"BASE_PHYSICAL_DECLARATION_UNAVAILABLE","DeclarationRevision","Physical process declaration is not applicable at the exact scenario date");
    (void)p->reviewed(p->owner,"ImpactObservation",v,"impact_value");
    return p->c->status==BC_OK?v:NULL;
}
static yyjson_val *factor_product(ScBasePhysical *p,yyjson_val *impact) {
    yyjson_val *chosen=NULL,*declaration=find(p,"DeclarationRevision",sf(impact,"declaration_revision_id"),false);
    ScFieldIndex *products=sc_field_index(p->c,p->c->index,"ProductRevision","product_variant_id");
    yyjson_val *variant=sf(impact,"product_variant_id");
    for(size_t i=sc_field_first(products,variant);sc_field_matches(products,i,variant)&&step(p->c);i++){
        yyjson_val *product=products->entries[i].value,*refs=sf(product,"declaration_revision_ids");bool member=false;
        for(size_t j=0;j<yyjson_arr_size(refs)&&step(p->c);j++)if(seq(sc_at(p->c,refs,j),sf(declaration,"id")))member=true;
        if(!member)continue;
        bool associated=false,selected=true;
        p->c->status=bc_epd_source_set_eligibility(p->c->a,p->c->schemas,p->epd_source_sets,declaration,product,impact,&associated,&selected,p->c->error);
        if(p->c->status!=BC_OK||!selected)continue;
        if(chosen&&!seq(chosen,product)){(void)bad(p,"BASE_PHYSICAL_PRODUCT_AMBIGUOUS","product_revisions","Exact physical factor has multiple eligible immutable product bindings");return NULL;}chosen=product;
    }
    if(!chosen&&p->c->status==BC_OK)(void)bad(p,"BASE_PHYSICAL_PRODUCT_MISSING","product_revisions","Physical factor must bind one exact eligible product revision");
    return chosen;
}
static void metadata(ScBasePhysical *p,yyjson_mut_val *out,yyjson_val *source,const char *id) {
    (void)sput(p->c,out,"id",sstr(p->c,id));
    const char *keys[]={"workspace_id","created_at","created_by"};
    for(size_t i=0;i<3;i++)(void)sput(p->c,out,keys[i],scopy(p->c,sf(source,keys[i])));
}
static void identity(ScBasePhysical *p,const char *kind,yyjson_val *source,yyjson_val *part,yyjson_val *scope,const char *time,char id[37]) {
    yyjson_mut_val *key=sarr(p->c);(void)sapp(p->c,key,sstr(p->c,"building-carbon:base-physical:v2"));
    (void)sapp(p->c,key,sstr(p->c,kind));(void)sapp(p->c,key,scopy(p->c,sf(p->sources->project_revision,"project_id")));
    (void)sapp(p->c,key,scopy(p->c,sf(source,"id")));(void)sapp(p->c,key,scopy(p->c,part));
    (void)sapp(p->c,key,scopy(p->c,scope));(void)sapp(p->c,key,sstr(p->c,time));(void)sc_uuid(p->c,key,id);
}
static bool module_in(ScBasePhysical *p,yyjson_val *report,yyjson_val *impact) {
    yyjson_val *covered=sf(impact,"covered_module_ids"),*refs=sf(report,"module_refs");
    for(size_t i=0;i<yyjson_arr_size(covered)&&step(p->c);i++){
        bool present=false;for(size_t j=0;j<yyjson_arr_size(refs)&&step(p->c);j++)if(seq(sc_at(p->c,covered,i),sf(sc_at(p->c,refs,j),"module_id")))present=true;
        if(!present)return false;
    }
    return yyjson_arr_size(covered)>0;
}
static void select_factor(ScBasePhysical *p,const char *flow,const char *event,yyjson_val *scope,yyjson_val *impact) {
    if(!factor_product(p,impact))return;
    yyjson_val *reports=sf(p->sources->methodology_profile,"report_sets");bool any=false;
    for(size_t i=0;i<yyjson_arr_size(reports)&&step(p->c);i++){
        yyjson_val *report=sc_at(p->c,reports,i);if(!module_in(p,report,impact))continue;
        yyjson_mut_val *row=sobj(p->c),*ids=sarr(p->c);
        (void)sput(p->c,row,"physical_flow_id",sstr(p->c,flow));(void)sput(p->c,row,"event_id",sstr(p->c,event));
        (void)sput(p->c,row,"scope_id",scopy(p->c,scope));(void)sput(p->c,row,"report_set_id",scopy(p->c,sf(report,"report_set_id")));
        (void)sapp(p->c,ids,scopy(p->c,sf(impact,"id")));(void)sput(p->c,row,"factor_observation_ids",ids);(void)sapp(p->c,p->selections,row);any=true;
    }
    if(!any)(void)bad(p,"BASE_PHYSICAL_REPORT_SET_MISSING","factor_observation_id","Physical factor has no exact allowed reporting set");
}
static yyjson_mut_val *event(ScBasePhysical *p,yyjson_val *source,yyjson_val *part,yyjson_val *scope,const char *time,const char *type,const char *rule,char id[37]) {
    identity(p,type,source,part,scope,time,id);yyjson_mut_val *row=sobj(p->c);metadata(p,row,source,id);
    (void)sput(p->c,row,"event_type",sstr(p->c,type));(void)sput(p->c,row,"time_years",sstr(p->c,time));
    (void)sput(p->c,row,"physical_scope_id",scopy(p->c,scope));(void)sput(p->c,row,"affected_fraction",sstr(p->c,"1"));
    (void)sput(p->c,row,"rule_id",sstr(p->c,rule));(void)sseal(p->c,row,BC_CANONICAL_BASE,"record","content_hash");
    (void)sapp(p->c,p->events,row);return row;
}
static void flow(ScBasePhysical *p,yyjson_val *source,yyjson_val *part,const char *event_id,yyjson_val *scope,const char *time,const char *purpose,BcStringView amount,yyjson_val *unit_ref,yyjson_val *impact,yyjson_val *quantity_id) {
    if(yyjson_mut_arr_size(p->flows)>=p->c->limits.max_events){(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_EVENT_LIMIT","physical_flows","Physical source expansion exceeds its flow budget");return;}
    char id[37];identity(p,purpose,source,part,scope,time,id);yyjson_mut_val *row=sobj(p->c),*quantity=sobj(p->c);metadata(p,row,source,id);
    (void)sput(p->c,row,"event_id",sstr(p->c,event_id));(void)sput(p->c,row,"scope_id",scopy(p->c,scope));(void)sput(p->c,row,"purpose",sstr(p->c,purpose));
    yyjson_mut_val *value=p->c->status==BC_OK?yyjson_mut_strncpy(p->c->doc,amount.data,amount.len):NULL;
    if(!value&&p->c->status==BC_OK)soom(p->c);
    (void)sput(p->c,quantity,"value",value);(void)sput(p->c,quantity,"unit",scopy(p->c,unit_ref));(void)sput(p->c,row,"activity",quantity);
    if(quantity_id)(void)sput(p->c,row,"quantity_observation_id",scopy(p->c,quantity_id));
    (void)sseal(p->c,row,BC_CANONICAL_BASE,"record","content_hash");(void)sapp(p->c,p->flows,row);select_factor(p,id,event_id,scope,impact);
}
static void expected_module(ScBasePhysical *p,yyjson_val *impact,const char *wanted) {
    yyjson_val *modules=sf(impact,"covered_module_ids");
    if(yyjson_arr_size(modules)!=1||!sis(sc_at(p->c,modules,0),wanted))
        (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"AGGREGATE_NOT_DECOMPOSABLE","covered_module_ids","Physical process requires its exact source module; an opaque aggregate is not split");
}
static bool effective_dependency(ScBasePhysical *p,yyjson_val *id) {
    ScRecordIndex *index=p->c->index;bool found=false;
    for(size_t i=0;i<index->count&&step(p->c);i++){
        ScIndexEntry *r=&index->entries[i];if(!seq(sf(r->value,"id"),id))continue;
        found=true;
        if(!strcmp(r->definition,"ProductRevision")){
            bool selected=false;
            for(size_t j=0;j<index->count&&step(p->c);j++)if(!strcmp(index->entries[j].definition,"MappingDecision")&&sis(sf(index->entries[j].value,"decision"),"accepted")&&spin(sf(index->entries[j].value,"product_revision"),r->value))selected=true;
            if(!selected)return false;
        }
        if(!strcmp(r->definition,"QuantityObservation")){
            bool selected=false;
            for(size_t j=0;j<index->count&&step(p->c);j++){
                ScIndexEntry *m=&index->entries[j];if(strcmp(m->definition,"MaterialUseRevision"))continue;
                yyjson_val *qid=sf(m->value,"quantity_observation_id");ScFieldIndex *selections=sc_field_index(p->c,index,"QuantitySelection","material_use_id");
                for(size_t k=sc_field_first(selections,sf(m->value,"id"));sc_field_matches(selections,k,sf(m->value,"id"))&&step(p->c);k++)qid=sf(selections->entries[k].value,"quantity_observation_id");
                if(seq(qid,id))selected=true;
            }
            if(!selected)return false;
        }
    }
    return found;
}
static void model(ScBasePhysical *p,yyjson_val *input) {
    yyjson_val *hash=sf(input,"model_input_hash"),*ids=sf(input,"evidence_ids");bool bound=false;
    for(size_t i=0;i<yyjson_arr_size(ids)&&step(p->c);i++){
        yyjson_val *v=find(p,"Evidence",sc_at(p->c,ids,i),false);
        if(seq(sf(v,"source_content_hash"),hash))bound=true;
    }
    if(!bound)(void)bad(p,"BASE_ENERGY_MODEL_SOURCE_MISMATCH","model_input_hash","Energy model hash must pin one of this input's exact reviewed source artifacts");
    ids=sf(input,"dependency_revision_ids");
    for(size_t i=0;i<yyjson_arr_size(ids)&&step(p->c);i++)if(!effective_dependency(p,sc_at(p->c,ids,i)))
        (void)bad(p,"BASE_ENERGY_DEPENDENCY_STALE","dependency_revision_ids","Energy input still depends on an absent or superseded effective physical revision");
}
static uint64_t integer(yyjson_val *value) {
    BcStringView raw=bc_json_number(value);uint64_t out=0;
    for(size_t i=0;i<raw.len;i++){unsigned char ch=(unsigned char)raw.data[i];if(ch<'0'||ch>'9'||out>(UINT64_MAX-(uint64_t)(ch-'0'))/10)return UINT64_MAX;out=out*10+(uint64_t)(ch-'0');}
    return raw.len?out:UINT64_MAX;
}
static void annual(ScBasePhysical *p,yyjson_val *input,bool water) {
    yyjson_val *project=p->sources->project_revision,*scope=sf(project,"project_id"),*values=sf(input,"year_values");
    if(!seq(sf(input,"project_id"),scope)||!included(p,scope)){
        (void)bad(p,"BASE_ANNUAL_PROJECT_SCOPE","project_id","Project-level annual sources require their exact logical project scope in AssessmentScope");return;
    }
    evidence(p,input,0);if(!water)model(p,input);
    const char *dimension=water?"volume":"energy";
    uint64_t start=integer(sf(project,"assessment_start_year"));size_t expected=0;
    BcStringView period=bc_json_string(sf(sf(project,"reference_period"),"value"));
    for(size_t n=0;n<401&&step(p->c);n++){
        char time[16];(void)snprintf(time,sizeof(time),"%zu",n);
        int endpoint=compare(p,pv(time),period);if(endpoint>=0){expected=n;break;}
        if(start+(uint64_t)n>2300){(void)bad(p,"BASE_ANNUAL_YEAR_RANGE","year_values","Annual source exceeds the frozen calendar range");break;}
        yyjson_val *selected=NULL;
        for(size_t j=0;j<yyjson_arr_size(values)&&step(p->c);j++)if(integer(sf(sc_at(p->c,values,j),"calendar_year"))==start+(uint64_t)n){
            if(selected)(void)bad(p,"BASE_ANNUAL_YEAR_OVERLAP","year_values","An annual physical interval may occur only once per service");
            selected=sc_at(p->c,values,j);
        }
        if(!selected){(void)bad(p,"BASE_ANNUAL_YEAR_MISSING","year_values","Every calendar interval requires explicit quantity and factor; no extrapolation or missing zero");break;}
        yyjson_val *impact=factor(p,sf(selected,"factor_observation_id")),*basis=sf(impact,"reference_basis"),*target=unit(p,sf(basis,"unit"));
        expected_module(p,impact,water?"B7":"B6");
        if(water)(void)condition(p,basis,"service_boundary",sf(input,"service_boundary"));
        else {(void)condition(p,basis,"carrier_id",sf(input,"carrier_id"));(void)condition(p,basis,"service_id",sf(input,"service_id"));}
        yyjson_val *q=sf(selected,"quantity");yyjson_val *qunit=unit(p,sf(q,"unit"));
        if(!sis(sf(qunit,"dimension"),dimension)||!sis(sf(target,"dimension"),dimension)||!seq(sf(qunit,"si_unit_id"),sf(target,"si_unit_id")))
            (void)bad(p,"BASE_ANNUAL_UNIT_INCOMPATIBLE","year_values.quantity","Annual input and exact factor must have the same registered physical energy or water basis");
        if(compare(p,bc_json_string(sf(q,"value")),pv("0"))<0)(void)bad(p,"BASE_PHYSICAL_NEGATIVE_ACTIVITY","year_values.quantity","Annual source quantity cannot be negative");
        BcString amount=math(p,BC_DECIMAL_MULTIPLY,bc_json_string(sf(q,"value")),bc_json_string(sf(qunit,"scale_to_si")));
        BcString normalized=math(p,BC_DECIMAL_DIVIDE,(BcStringView){amount.data,amount.len},bc_json_string(sf(target,"scale_to_si")));bc_string_free(&amount);amount=normalized;
        if(!water&&sis(sf(input,"input_kind"),"service_demand")){
            yyjson_val *conversion=sf(input,"conversion");
            if(!sis(sf(conversion,"rule_id"),"service_demand_to_delivered_v1"))
                (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_ENERGY_CONVERSION_RULE_UNSUPPORTED","conversion.rule_id","Useful demand conversion requires the explicit supported once-only rule");
            normalized=math(p,BC_DECIMAL_DIVIDE,(BcStringView){amount.data,amount.len},bc_json_string(sf(conversion,"efficiency_or_scop")));bc_string_free(&amount);amount=normalized;
        }
        char eid[37];(void)event(p,input,sf(selected,"calendar_year"),scope,time,"maintain",water?"base_annual_water_v1":"base_annual_energy_v1",eid);
        flow(p,input,sf(selected,"calendar_year"),eid,scope,time,water?"water":"energy",(BcStringView){amount.data,amount.len},sf(basis,"unit"),impact,NULL);bc_string_free(&amount);
    }
    char count[16];(void)snprintf(count,sizeof(count),"%zu",expected);
    if(p->c->status==BC_OK&&(compare(p,pv(count),period)!=0||expected!=yyjson_arr_size(values)))
        (void)bad(p,"BASE_ANNUAL_PERIOD_COVERAGE","year_values","Annual resources must exactly cover the integer reference period; a partial year needs an explicit duration contract");
}
static yyjson_val *scope_product(ScBasePhysical *,yyjson_val *);
static bool anchor_context(ScBasePhysical *p,yyjson_val *plan,yyjson_val *old,yyjson_val *old_event,yyjson_val *current){
    yyjson_val *facts=p->sources->physical_source_facts,*chosen=NULL;
    if(yyjson_arr_size(facts)>4096){(void)serr(p->c,BC_RESOURCE_LIMIT,"BASE_PHYSICAL_SOURCE_CONTEXT_LIMIT","physical_source_facts","Physical anchor facts exceed the bounded capture set");return false;}
    for(size_t i=0;i<yyjson_arr_size(facts)&&step(p->c);i++){
        yyjson_val *v=sc_at(p->c,facts,i);if(!spin(sf(v,"plan_revision"),plan))continue;
        if(chosen)(void)bad(p,"BASE_TRANSPORT_SOURCE_CONTEXT_AMBIGUOUS","physical_source_facts","One plan has multiple different captured physical contexts");
        chosen=v;
    }
    if(!chosen){(void)bad(p,"BASE_TRANSPORT_SOURCE_CONTEXT_MISSING","physical_source_facts","Transport requires exact byte-verified captured source pins, not only an equal scalar amount");return false;}
    const char *fields[]={"plan_revision","flow_revision","event_revision","quantity_revision","material_use_revision","product_revision","mapping_revision"};
    if(yyjson_obj_size(chosen)!=7)(void)bad(p,"BASE_PHYSICAL_SOURCE_CONTEXT_INVALID","physical_source_facts","Captured physical source context has one closed seven-pin shape");
    for(size_t i=0;i<7&&step(p->c);i++)(void)schema(p->c,"base","RevisionRef",sf(chosen,fields[i]));
    yyjson_val *quantity=find(p,"QuantityObservation",sf(current,"quantity_observation_id"),false),*material=find(p,"MaterialUseRevision",sf(sf(chosen,"material_use_revision"),"id"),false),*mapping=find(p,"MappingDecision",sf(sf(chosen,"mapping_revision"),"id"),false),*product=scope_product(p,current);
    if(!spin(sf(chosen,"flow_revision"),old)||!spin(sf(chosen,"event_revision"),old_event)||!spin(sf(chosen,"quantity_revision"),quantity)||!spin(sf(chosen,"material_use_revision"),material)||!spin(sf(chosen,"mapping_revision"),mapping)||!spin(sf(chosen,"product_revision"),product)||!seq(sf(material,"physical_scope_id"),sf(current,"scope_id"))||!seq(sf(mapping,"material_use_id"),sf(material,"id"))||!spin(sf(mapping,"product_revision"),product)||!sis(sf(mapping,"decision"),"accepted"))
        (void)bad(p,"BASE_TRANSPORT_SOURCE_PIN_CHANGED","physical_source_facts","Captured quantity, material, product or mapping differs from the effective physical source; an old factory route is not implicitly rebound");
    return p->c->status==BC_OK;
}
static yyjson_val *anchor_flow(ScBasePhysical *p,yyjson_val *plan,yyjson_val *flows,yyjson_val *events) {
    yyjson_val *id=sf(plan,"physical_flow_id"),*old=NULL;
    for(size_t i=0;i<yyjson_arr_size(flows)&&step(p->c);i++)if(seq(sf(sc_at(p->c,flows,i),"id"),id)){
        yyjson_val *candidate=sc_at(p->c,flows,i),*event=NULL;
        for(size_t j=0;j<yyjson_arr_size(events)&&step(p->c);j++)if(seq(sf(sc_at(p->c,events,j),"id"),sf(candidate,"event_id")))event=sc_at(p->c,events,j);
        return anchor_context(p,plan,candidate,event,candidate)?candidate:NULL;
    }
    old=find(p,"PhysicalFlow",id,true);
    yyjson_val *old_event=old?find(p,"LifecycleEvent",sf(old,"event_id"),true):NULL;
    if(!old||!old_event){(void)bad(p,"BASE_TRANSPORT_ANCHOR_MISSING","physical_flow_id","Transport must pin an actual selected or permitted immutable parent physical flow");return NULL;}
    if(schema(p->c,"base","PhysicalFlow",old)!=BC_OK||seal_check(p->c,BC_CANONICAL_BASE,old,"record","content_hash")!=BC_OK||schema(p->c,"base","LifecycleEvent",old_event)!=BC_OK||seal_check(p->c,BC_CANONICAL_BASE,old_event,"record","content_hash")!=BC_OK)return NULL;
    yyjson_val *chosen=NULL;
    for(size_t i=0;i<yyjson_arr_size(flows)&&step(p->c);i++){
        yyjson_val *candidate=sc_at(p->c,flows,i),*candidate_event=NULL;
        candidate_event=physical_record(p,"LifecycleEvent",sf(candidate,"event_id"));
        if(!seq(sf(candidate,"scope_id"),sf(old,"scope_id"))||!seq(sf(candidate,"quantity_observation_id"),sf(old,"quantity_observation_id"))||!seq(sf(candidate,"activity"),sf(old,"activity"))||!seq(sf(candidate,"purpose"),sf(old,"purpose")))continue;
        const char *keys[]={"event_type","time_years","physical_scope_id","affected_fraction"};bool equal=true;
        for(size_t j=0;j<4;j++)if(!seq(sf(candidate_event,keys[j]),sf(old_event,keys[j])))equal=false;
        if(equal){if(chosen)(void)bad(p,"BASE_TRANSPORT_ANCHOR_AMBIGUOUS","physical_flow_id","Historical anchor matches multiple selected physical effects");chosen=candidate;}
    }
    if(!chosen)(void)bad(p,"BASE_TRANSPORT_ANCHOR_STALE","physical_flow_id","Old source flow does not preserve exact selected quantity, activity, scope and event semantics");
    if(chosen&&!anchor_context(p,plan,old,old_event,chosen))return NULL;
    return chosen;
}
static BcStatus mass_source_evidence(void *context,yyjson_val *ids,bool *accepted,BcError *error) {
    ScBasePhysical *p=context;(void)error;*accepted=true;yyjson_arr_iter it=yyjson_arr_iter_with(ids);yyjson_val *id;
    while((id=yyjson_arr_iter_next(&it))&&step(p->c)) {
        yyjson_val *source=find(p,"Evidence",id,false);
        if(!source||!p->reviewed(p->owner,"Evidence",source,"evidence_anchor"))*accepted=false;
    }
    return p->c->status;
}
static BcStatus mass_source_step(void *context,BcError *error) {
    ScBasePhysical *p=context;(void)error;(void)step(p->c);return p->c->status;
}
static BcString installed_mass(ScBasePhysical *p,yyjson_val *anchor) {
    yyjson_val *q=sf(anchor,"activity"),*u=unit(p,sf(q,"unit"));
    yyjson_val *quantity=find(p,"QuantityObservation",sf(anchor,"quantity_observation_id"),false),*product=NULL,*material=NULL;
    bool dry=quantity&&sis(sf(quantity,"quantity_semantics"),"installed_dry_mass");
    if(sis(sf(u,"dimension"),"mass")&&!dry)return si(p,q,"mass","kg");
    ScFieldIndex *materials=sc_field_index(p->c,p->c->index,"MaterialUseRevision","physical_scope_id");
    for(size_t i=sc_field_first(materials,sf(anchor,"scope_id"));sc_field_matches(materials,i,sf(anchor,"scope_id"))&&step(p->c);i++){
        yyjson_val *use=materials->entries[i].value;ScFieldIndex *mappings=sc_field_index(p->c,p->c->index,"MappingDecision","material_use_id");
        for(size_t j=sc_field_first(mappings,sf(use,"id"));sc_field_matches(mappings,j,sf(use,"id"))&&step(p->c);j++)if(sis(sf(mappings->entries[j].value,"decision"),"accepted")){
            yyjson_val *candidate=find(p,"ProductRevision",sf(sf(mappings->entries[j].value,"product_revision"),"id"),false);
            if(product&&!seq(product,candidate))(void)bad(p,"BASE_TRANSPORT_PRODUCT_AMBIGUOUS","physical_flow_id","Transport mass requires one exact selected product");
            product=candidate;material=use;
        }
    }
    bool adopted=false;yyjson_val *properties=sf(product,"properties");
    for(size_t i=0;i<yyjson_arr_size(properties)&&step(p->c);i++)
        if(sis(sf(sc_at(p->c,properties,i),"property_namespace"),"urn:building-carbon:quantity-basis"))adopted=true;
    if(dry&&product&&p->c->status==BC_OK) {
        bool required_basis=false,compatible=false;
        p->c->status=bc_quantity_basis_semantics(quantity,sf(product,"reference_basis"),&required_basis,&compatible,p->c->error);
        if(p->c->status==BC_OK&&compatible)return si(p,q,"mass","kg");
    }
    if(adopted&&!dry&&p->c->status==BC_OK&&sis(sf(sf(sf(product,"reference_basis"),"unit"),"dimension"),"volume")){
        BcQuantityBasisContext context={.allocator=p->c->a,.schemas=p->c->schemas,.quantity=quantity,.material_use=material,
            .product=product,.registry=sf(p->sources->methodology_profile,"module_registry"),.reference_basis=sf(product,"reference_basis"),
            .evidence=mass_source_evidence,.step=mass_source_step,.context=p,.profile=p->sources->methodology_profile};
        BcString result={0};
        if(!seq(sf(q,"unit"),sf(quantity,"unit")))
            (void)bad(p,"BASE_TRANSPORT_MASS_SOURCE_MISSING","mass","Physical transport activity must retain the exact selected volume unit");
        if(p->c->status==BC_OK)p->c->status=bc_quantity_basis_transport_volume_mass(&context,bc_json_string(sf(q,"value")),&result,p->c->error);
        return result;
    }
    if((adopted||dry)&&p->c->status==BC_OK) {
        BcQuantityBasisContext context={.allocator=p->c->a,.schemas=p->c->schemas,.quantity=quantity,.material_use=material,
            .product=product,.registry=sf(p->sources->methodology_profile,"module_registry"),.reference_basis=sf(product,"reference_basis"),
            .evidence=mass_source_evidence,.step=mass_source_step,.context=p,.profile=p->sources->methodology_profile};
        BcQuantityBasisResult path={0};p->c->status=bc_quantity_basis_resolve(&context,&path,p->c->error);
        yyjson_val *target=unit(p,sf(sf(product,"reference_basis"),"unit"));
        if(p->c->status==BC_OK&&(!path.compatible||!path.converted||!seq(sf(q,"unit"),sf(quantity,"unit"))||
            !sis(sf(target,"dimension"),"mass")||!sis(sf(target,"si_unit_id"),"kg")))
            (void)bad(p,path.code?path.code:"BASE_TRANSPORT_MASS_SOURCE_MISSING","mass","Transport mass requires the exact selected Product-owned quantity conversion");
        BcString amount={0};
        if(p->c->status==BC_OK)p->c->status=bc_decimal_normalize_number(p->c->a,bc_json_string(sf(q,"value")),&amount,p->c->error);
        yyjson_val *rows=path.conversions.doc?yyjson_doc_get_root(path.conversions.doc):NULL;
        for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++) {
            BcString next=math(p,BC_DECIMAL_MULTIPLY,(BcStringView){amount.data,amount.len},bc_json_string(sf(sc_at(p->c,rows,i),"multiplier")));
            bc_string_free(&amount);amount=next;
        }
        BcString result=math(p,BC_DECIMAL_MULTIPLY,(BcStringView){amount.data,amount.len},bc_json_string(sf(target,"scale_to_si")));
        bc_string_free(&amount);bc_quantity_basis_result_free(&path);return result;
    }
    yyjson_val *chosen=NULL;
    for(size_t i=0;i<p->c->index->count&&step(p->c);i++){
        ScIndexEntry *entry=&p->c->index->entries[i];if(strcmp(entry->definition,"ConversionObservation")||!seq(sf(entry->value,"input_unit"),sf(q,"unit")))continue;
        yyjson_val *target=unit(p,sf(entry->value,"output_unit"));if(!sis(sf(target,"dimension"),"mass")||!sis(sf(target,"si_unit_id"),"kg")||!matches_condition(sf(entry->value,"conditions"),"product_revision_id",sf(product,"id"))||!matches_condition(sf(entry->value,"conditions"),"quantity_semantics",sf(quantity,"quantity_semantics")))continue;
        if(chosen)(void)bad(p,"BASE_TRANSPORT_DENSITY_AMBIGUOUS","conversions","Transport mass requires one exact product/quantity-bound conversion");
        chosen=entry->value;
    }
    if(!chosen||!quantity||!product){(void)bad(p,"BASE_TRANSPORT_MASS_SOURCE_MISSING","mass","Volume or count cannot become transport mass without an explicit selected conversion and product");return (BcString){0};}
    (void)condition(p,chosen,"product_revision_id",sf(product,"id"));(void)condition(p,chosen,"quantity_semantics",sf(quantity,"quantity_semantics"));evidence(p,chosen,0);
    BcString converted=math(p,BC_DECIMAL_MULTIPLY,bc_json_string(sf(q,"value")),bc_json_string(sf(chosen,"multiplier")));
    yyjson_val *target=unit(p,sf(chosen,"output_unit"));BcString result=math(p,BC_DECIMAL_MULTIPLY,(BcStringView){converted.data,converted.len},bc_json_string(sf(target,"scale_to_si")));bc_string_free(&converted);return result;
}
static yyjson_val *scope_product(ScBasePhysical *p,yyjson_val *anchor) {
    yyjson_val *chosen=NULL;ScFieldIndex *materials=sc_field_index(p->c,p->c->index,"MaterialUseRevision","physical_scope_id");
    for(size_t i=sc_field_first(materials,sf(anchor,"scope_id"));sc_field_matches(materials,i,sf(anchor,"scope_id"))&&step(p->c);i++){
        ScFieldIndex *mappings=sc_field_index(p->c,p->c->index,"MappingDecision","material_use_id");yyjson_val *use=materials->entries[i].value;
        for(size_t j=sc_field_first(mappings,sf(use,"id"));sc_field_matches(mappings,j,sf(use,"id"))&&step(p->c);j++)if(sis(sf(mappings->entries[j].value,"decision"),"accepted")){
            yyjson_val *candidate=find(p,"ProductRevision",sf(sf(mappings->entries[j].value,"product_revision"),"id"),false);
            if(chosen&&!seq(chosen,candidate))(void)bad(p,"BASE_PHYSICAL_PRODUCT_AMBIGUOUS","physical_scope_id","Physical source needs one exact effective mapped product");
            chosen=candidate;
        }
    }
    return chosen;
}
static yyjson_val *physical_property_choice(ScBasePhysical *p,yyjson_val *product,const char *name,const char *alternative) {
    yyjson_val *rows=sf(product,"properties"),*chosen=NULL;
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++){
        yyjson_val *v=sc_at(p->c,rows,i);if(!sis(sf(v,"property_namespace"),"urn:building-carbon:physical-input")||
            (!sis(sf(v,"property_id"),name)&&(!alternative||!sis(sf(v,"property_id"),alternative))))continue;
        if(chosen)(void)bad(p,"BASE_PHYSICAL_PROPERTY_AMBIGUOUS","properties","Physical input property must have one exact source binding");
        chosen=v;
    }
    if(chosen){
        if(!sis(sf(chosen,"property_revision"),"1")||!sis(sf(sf(chosen,"scaling"),"mode"),"forbidden")||sf(sf(chosen,"scaling"),"rule_id")||yyjson_arr_size(sf(sf(chosen,"scaling"),"validity_conditions"))||!sis(sf(sf(chosen,"test_method"),"kind"),"not_applicable"))
            (void)bad(p,"BASE_PHYSICAL_PROPERTY_CONVENTION","properties","Physical engineering assumptions use revision1, forbidden scaling and an explicit not-applicable test-method reason");
        if(yyjson_arr_size(sf(sf(chosen,"applicability"),"conditions")))
            (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_PHYSICAL_PROPERTY_APPLICABILITY_UNRESOLVED","properties.applicability","Conditional physical engineering assumptions require an exact application-condition binding");
        evidence(p,chosen,0);
    }
    return chosen;
}
static yyjson_val *physical_property(ScBasePhysical *p,yyjson_val *product,const char *name) {
    return physical_property_choice(p,product,name,NULL);
}
typedef enum { WASTE_UNKNOWN, WASTE_DELIVERED_FRACTION, WASTE_INSTALLED_MARKUP } WasteBasis;
typedef struct { WasteBasis basis; BcString rate; } WasteSource;
static WasteSource waste_source_product(ScBasePhysical *p,yyjson_val *product) {
    WasteSource out={0};
    yyjson_val *property=physical_property_choice(p,product,"construction_waste_fraction","construction_waste_markup");
    if(!property)return out;
    bool markup=sis(sf(property,"property_id"),"construction_waste_markup");
    const char *basis_name=markup?"fraction_of_installed":"fraction_of_delivered";
    yyjson_val *q=sf(property,"value"),*u=unit(p,sf(q,"unit"));
    if(!sis(sf(u,"dimension"),"dimensionless")||!sis(sf(u,"scale_to_si"),"1")||!sis(sf(u,"si_unit_id"),"dimensionless"))
        (void)bad(p,"BASE_WASTE_FRACTION_UNIT","properties.value","Waste fraction requires an exact registered dimensionless Measurement");
    bool basis=false;size_t basis_count=0;yyjson_val *conditions=sf(property,"reference_conditions");
    for(size_t i=0;i<yyjson_arr_size(conditions)&&step(p->c);i++){
        yyjson_val *row=sc_at(p->c,conditions,i);if(sis(sf(row,"property_namespace"),"urn:building-carbon:physical-input")&&sis(sf(row,"property_id"),"fraction_basis")){
            basis_count++;basis=sis(sf(row,"property_revision"),"1")&&sis(sf(row,"operator"),"eq")&&sis(sf(row,"value"),basis_name)&&yyjson_arr_size(sf(row,"evidence_ids"));
        }
    }
    if(yyjson_arr_size(conditions)!=1||basis_count!=1||!basis||compare(p,bc_json_string(sf(q,"value")),pv("0"))<0||
        (!markup&&compare(p,bc_json_string(sf(q,"value")),pv("1"))>=0))
        (void)bad(p,"BASE_WASTE_FRACTION_BASIS","properties.reference_conditions","Delivered loss requires 0<=f<1 of delivered quantity; installed markup requires m>=0 of installed quantity with its distinct exact property and basis");
    yyjson_val *rule=profile_rule(p,markup?"installed_markup_to_registered_module":"delivered_fraction_to_registered_module"),*parameters=sf(rule,"parameters");
    if(!sis(sf(sf(parameters,"destination_module"),"literal"),"A5")||!sis(sf(sf(parameters,"basis"),"literal"),basis_name)||!yyjson_is_true(sf(parameters,"include_production"))||!yyjson_is_true(sf(parameters,"include_transport"))||
        (markup&&(!sis(sf(rule,"rule_kind"),"loss_allocation")||!sis(sf(rule,"verification_status"),"explicit_project_convention")||
         !sis(sf(sf(parameters,"arithmetic_recipe"),"literal"),"installed_times_one_plus_markup_v1"))))
        (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_WASTE_PROFILE_UNSUPPORTED","rules","This bounded loss source convention requires explicit delivered-fraction production and transport allocation to A5");
    if(p->c->status==BC_OK)p->c->status=bc_decimal_normalize_number(p->c->a,bc_json_string(sf(q,"value")),&out.rate,p->c->error);
    if(p->c->status==BC_OK)out.basis=markup?WASTE_INSTALLED_MARKUP:WASTE_DELIVERED_FRACTION;
    return out;
}
static void markup_quantities(ScBasePhysical *p,BcStringView installed,BcStringView markup,BcString *delivered,BcString *lost) {
    BcString multiplier=math(p,BC_DECIMAL_ADD,pv("1"),markup);
    *delivered=math(p,BC_DECIMAL_MULTIPLY,installed,(BcStringView){multiplier.data,multiplier.len});
    *lost=math(p,BC_DECIMAL_MULTIPLY,installed,markup);
    BcString balance=math(p,BC_DECIMAL_ADD,installed,(BcStringView){lost->data,lost->len});
    if(compare(p,(BcStringView){delivered->data,delivered->len},(BcStringView){balance.data,balance.len})!=0)
        (void)bad(p,"BASE_WASTE_DECIMAL_CONSERVATION","construction_waste_markup","The explicit BASE28 delivered and lost quantities cannot reconcile; no approximate inverse fraction is permitted");
    bc_string_free(&multiplier);bc_string_free(&balance);
}
static void transport(ScBasePhysical *p,yyjson_val *plan,yyjson_val *flows,yyjson_val *events) {
    if(!seq(sf(plan,"project_id"),sf(p->sources->project_revision,"project_id"))){(void)bad(p,"BASE_TRANSPORT_PROJECT_SCOPE","project_id","Transport plan belongs to another project");return;}
    yyjson_val *anchor=anchor_flow(p,plan,flows,events);if(!anchor)return;
    if(!sis(sf(anchor,"purpose"),"installed_product")&&!sis(sf(anchor,"purpose"),"replacement_product")){
        (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_TRANSPORT_ANCHOR_PURPOSE_UNSUPPORTED","physical_flow_id","This BASE route transports an actual installed or replacement product; other explicit physical transport uses its defined EXT source");return;
    }
    if(!included(p,sf(anchor,"scope_id"))){(void)bad(p,"BASE_TRANSPORT_SCOPE_EXCLUDED","physical_flow_id","Transport source scope is not included");return;}
    WasteSource waste=waste_source_product(p,scope_product(p,anchor));bool waste_known=waste.basis!=WASTE_UNKNOWN;
    BcString remaining={0},markup_lost={0};
    if(waste.basis==WASTE_DELIVERED_FRACTION)remaining=math(p,BC_DECIMAL_SUBTRACT,pv("1"),(BcStringView){waste.rate.data,waste.rate.len});
    BcString actual_mass=installed_mass(p,anchor),expected_mass={0};
    if(waste.basis==WASTE_DELIVERED_FRACTION)expected_mass=math(p,BC_DECIMAL_DIVIDE,(BcStringView){actual_mass.data,actual_mass.len},(BcStringView){remaining.data,remaining.len});
    else if(waste.basis==WASTE_INSTALLED_MARKUP)markup_quantities(p,(BcStringView){actual_mass.data,actual_mass.len},(BcStringView){waste.rate.data,waste.rate.len},&expected_mass,&markup_lost);
    yyjson_val *legs=sf(plan,"legs");
    for(size_t i=0;i<yyjson_arr_size(legs)&&step(p->c);i++){
        yyjson_val *leg=sc_at(p->c,legs,i);evidence(p,leg,0);
        if(!sis(sf(leg,"activity_basis"),"tonne_km")){
            (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_TRANSPORT_ACTIVITY_UNSUPPORTED","activity_basis","BASE lacks explicit trip/capacity/fuel/energy quantities for this mode; use its defined EXT typed route");break;
        }
        for(size_t j=0;j<i&&step(p->c);j++)if(seq(sf(sc_at(p->c,legs,j),"sequence"),sf(leg,"sequence"))||seq(sf(sc_at(p->c,legs,j),"leg_id"),sf(leg,"leg_id")))
            (void)bad(p,"BASE_TRANSPORT_LEG_OVERLAP","legs","Transport leg identity and sequence must be unique");
        yyjson_val *impact=factor(p,sf(leg,"factor_observation_id")),*basis=sf(impact,"reference_basis"),*target=unit(p,sf(basis,"unit"));expected_module(p,impact,"A4");
        const char *keys[]={"mode","vehicle_class","fuel","load_assumption","empty_return_included","fuel_boundary"};
        for(size_t j=0;j<6;j++)(void)condition(p,basis,keys[j],sf(leg,keys[j]));
        if(!sis(sf(target,"dimension"),"mass_distance")||!sis(sf(target,"si_unit_id"),"kg_m"))
            (void)bad(p,"BASE_TRANSPORT_FACTOR_UNIT","reference_basis.unit","Tonne-kilometre factor must explicitly register the mass-distance SI basis kg_m");
        BcString mass=si(p,sf(leg,"mass"),"mass","kg"),distance=si(p,sf(leg,"distance"),"length","m");
        if(compare(p,(BcStringView){mass.data,mass.len},waste_known?(BcStringView){expected_mass.data,expected_mass.len}:(BcStringView){actual_mass.data,actual_mass.len})!=0)
            (void)bad(p,"BASE_TRANSPORT_MASS_STALE","mass","Declared leg mass differs from the exact selected material quantity and reviewed conversion");
        BcStringView installed=waste_known?(BcStringView){actual_mass.data,actual_mass.len}:(BcStringView){mass.data,mass.len};
        BcString activity=math(p,BC_DECIMAL_MULTIPLY,installed,(BcStringView){distance.data,distance.len});
        BcString normalized=math(p,BC_DECIMAL_DIVIDE,(BcStringView){activity.data,activity.len},bc_json_string(sf(target,"scale_to_si")));
        yyjson_val *source_event=physical_record(p,"LifecycleEvent",sf(anchor,"event_id"));
        flow(p,plan,sf(leg,"leg_id"),ss(sf(anchor,"event_id")),sf(anchor,"scope_id"),ss(sf(source_event,"time_years")),"transport",(BcStringView){normalized.data,normalized.len},sf(basis,"unit"),impact,NULL);
        if(waste_known){
            BcString lost={0};
            if(waste.basis==WASTE_INSTALLED_MARKUP){
                if(p->c->status==BC_OK)p->c->status=bc_decimal_normalize_number(p->c->a,(BcStringView){markup_lost.data,markup_lost.len},&lost,p->c->error);
            }else lost=math(p,BC_DECIMAL_SUBTRACT,(BcStringView){mass.data,mass.len},(BcStringView){actual_mass.data,actual_mass.len});
            BcString lost_distance=math(p,BC_DECIMAL_MULTIPLY,(BcStringView){lost.data,lost.len},(BcStringView){distance.data,distance.len});
            BcString lost_activity=math(p,BC_DECIMAL_DIVIDE,(BcStringView){lost_distance.data,lost_distance.len},bc_json_string(sf(target,"scale_to_si")));
            flow(p,plan,sf(leg,"leg_id"),ss(sf(anchor,"event_id")),sf(anchor,"scope_id"),ss(sf(source_event,"time_years")),"construction_loss",(BcStringView){lost_activity.data,lost_activity.len},sf(basis,"unit"),impact,NULL);
            bc_string_free(&lost);bc_string_free(&lost_distance);bc_string_free(&lost_activity);
        }
        bc_string_free(&mass);bc_string_free(&distance);bc_string_free(&activity);bc_string_free(&normalized);
    }
    bc_string_free(&actual_mass);bc_string_free(&expected_mass);bc_string_free(&waste.rate);bc_string_free(&remaining);bc_string_free(&markup_lost);
}
typedef struct { char id[37]; BcString fraction; } Cohort;
static yyjson_val *profile_rule(ScBasePhysical *p,const char *strategy) {
    yyjson_val *rows=sf(p->sources->methodology_profile,"rules"),*chosen=NULL;
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++){
        yyjson_val *row=sc_at(p->c,rows,i);
        if(sis(sf(row,"strategy_id"),strategy)&&sis(sf(row,"strategy_revision"),"1")){
            if(chosen)(void)bad(p,"BASE_LIFECYCLE_RULE_AMBIGUOUS","rules","Lifecycle strategy must resolve to one exact pinned profile rule");
            chosen=row;
        }
    }
    if(!chosen)(void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_LIFECYCLE_RULE_UNSUPPORTED","rules","Lifecycle expansion requires its exact registered profile strategy");
    return chosen;
}
static yyjson_doc *life_event(ScBasePhysical *p,yyjson_val *source,yyjson_val *part,yyjson_val *scope,const char *time,const char *type,const char *rule,const char *previous,const char *next,BcStringView fraction) {
    if(yyjson_mut_arr_size(p->events)>=p->c->limits.max_events){(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_EVENT_LIMIT","lifecycle_events","Physical event expansion exceeds its event budget");return NULL;}
    yyjson_mut_val *identity_parts=sarr(p->c);(void)sapp(p->c,identity_parts,scopy(p->c,part));
    (void)sapp(p->c,identity_parts,previous?sstr(p->c,previous):scopy(p->c,NULL));(void)sapp(p->c,identity_parts,next?sstr(p->c,next):scopy(p->c,NULL));
    yyjson_doc *parts=simut(p->c,identity_parts);
    char id[37];identity(p,type,source,yyjson_doc_get_root(parts),scope,time,id);yyjson_doc_free(parts);
    yyjson_mut_val *row=sobj(p->c);metadata(p,row,source,id);
    (void)sput(p->c,row,"event_type",sstr(p->c,type));(void)sput(p->c,row,"time_years",sstr(p->c,time));
    (void)sput(p->c,row,"physical_scope_id",scopy(p->c,scope));
    yyjson_mut_val *value=p->c->status==BC_OK?yyjson_mut_strncpy(p->c->doc,fraction.data,fraction.len):NULL;if(!value&&p->c->status==BC_OK)soom(p->c);
    (void)sput(p->c,row,"affected_fraction",value);(void)sput(p->c,row,"rule_id",sstr(p->c,rule));
    if(previous)(void)sput(p->c,row,"previous_instance_id",sstr(p->c,previous));
    if(next)(void)sput(p->c,row,"new_instance_id",sstr(p->c,next));
    (void)sseal(p->c,row,BC_CANONICAL_BASE,"record","content_hash");(void)sapp(p->c,p->events,row);return simut(p->c,row);
}
static yyjson_val *material_for_flow(ScBasePhysical *p,yyjson_val *initial) {
    yyjson_val *chosen=NULL;ScFieldIndex *materials=sc_field_index(p->c,p->c->index,"MaterialUseRevision","physical_scope_id");
    for(size_t i=sc_field_first(materials,sf(initial,"scope_id"));sc_field_matches(materials,i,sf(initial,"scope_id"))&&step(p->c);i++){
        yyjson_val *candidate=materials->entries[i].value;if(!sis(sf(candidate,"inclusion"),"included"))continue;
        if(chosen)(void)bad(p,"BASE_LIFECYCLE_MATERIAL_AMBIGUOUS","physical_scope_id","Lifecycle source scope requires one included material");
        chosen=candidate;
    }
    return chosen;
}
static void replacement_production(ScBasePhysical *p,yyjson_val *initial,yyjson_val *action,yyjson_val *selections,BcStringView fraction) {
    BcString amount=math(p,BC_DECIMAL_MULTIPLY,bc_json_string(sf(sf(initial,"activity"),"value")),fraction);
    char flow_id[37];identity(p,"replacement_product",action,sf(initial,"id"),sf(initial,"scope_id"),ss(sf(action,"time_years")),flow_id);bool emitted=false;
    for(size_t i=0;i<yyjson_arr_size(selections)&&step(p->c);i++){
        yyjson_val *selected=sc_at(p->c,selections,i);if(!seq(sf(selected,"physical_flow_id"),sf(initial,"id")))continue;
        yyjson_val *ids=sf(selected,"factor_observation_ids");
        for(size_t j=0;j<yyjson_arr_size(ids)&&step(p->c);j++){
            yyjson_val *impact=factor(p,sc_at(p->c,ids,j));
            if(!emitted){flow(p,action,sf(initial,"id"),ss(sf(action,"id")),sf(initial,"scope_id"),ss(sf(action,"time_years")),"replacement_product",(BcStringView){amount.data,amount.len},sf(sf(initial,"activity"),"unit"),impact,sf(initial,"quantity_observation_id"));emitted=true;}
            else select_factor(p,flow_id,ss(sf(action,"id")),sf(initial,"scope_id"),impact);
        }
    }
    bc_string_free(&amount);
    if(!emitted&&p->c->status==BC_OK)(void)bad(p,"BASE_LIFECYCLE_PRODUCTION_SOURCE_MISSING","factor_selections","Replacement must retain the exact selected production source factors");
}
static BcString removal_quantity(ScBasePhysical *p,yyjson_val *initial,yyjson_val *impact,BcStringView fraction) {
    yyjson_val *source=sf(initial,"activity"),*target=unit(p,sf(sf(impact,"reference_basis"),"unit")),*u=unit(p,sf(source,"unit"));BcString base={0};
    if(seq(sf(u,"dimension"),sf(target,"dimension"))&&seq(sf(u,"si_unit_id"),sf(target,"si_unit_id")))base=math(p,BC_DECIMAL_MULTIPLY,bc_json_string(sf(source,"value")),bc_json_string(sf(u,"scale_to_si")));
    else if(sis(sf(target,"dimension"),"mass")&&sis(sf(target,"si_unit_id"),"kg"))base=installed_mass(p,initial);
    else (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_EOL_QUANTITY_BASIS_UNSUPPORTED","reference_basis.unit","End route requires the exact selected quantity or its reviewed mass conversion");
    BcString scaled=math(p,BC_DECIMAL_MULTIPLY,(BcStringView){base.data,base.len},fraction);bc_string_free(&base);
    base=math(p,BC_DECIMAL_DIVIDE,(BcStringView){scaled.data,scaled.len},bc_json_string(sf(target,"scale_to_si")));bc_string_free(&scaled);return base;
}
static void literal_condition(ScBasePhysical *p,yyjson_val *basis,const char *name,const char *wanted) {
    yyjson_val *rows=sf(basis,"conditions");size_t count=0;bool compatible=false;
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++){
        yyjson_val *row=sc_at(p->c,rows,i);if(!sis(sf(row,"property_namespace"),"urn:building-carbon:physical-input")||!sis(sf(row,"property_id"),name))continue;
        count++;compatible=sis(sf(row,"property_revision"),"1")&&sis(sf(row,"operator"),"eq")&&sis(sf(row,"value"),wanted)&&yyjson_arr_size(sf(row,"evidence_ids"));
    }
    if(count!=1||!compatible)(void)bad(p,"BASE_PHYSICAL_PROCESS_BOUNDARY","reference_basis.conditions","Physical process factor must state its exact non-overlapping engineering source boundary");
}
static yyjson_doc *loss_key(ScBasePhysical *p,yyjson_val *anchor,yyjson_val *impact,const char *kind) {
    yyjson_mut_val *key=sarr(p->c);(void)sapp(p->c,key,scopy(p->c,sf(anchor,"id")));(void)sapp(p->c,key,scopy(p->c,sf(impact,"id")));(void)sapp(p->c,key,sstr(p->c,kind));return simut(p->c,key);
}
static int loss_selection_order(const void *a,const void *b) {
    return strcmp(ss(sf(*(yyjson_val *const *)a,"physical_flow_id")),ss(sf(*(yyjson_val *const *)b,"physical_flow_id")));
}
static bool loss_sources_present(ScBasePhysical *p) {
    ScRecordIndex *index=p->c->index;
    size_t first=sc_index_lower(index->entries,index->count,"ProductRevision",(BcStringView){"",0});
    for(size_t i=first;i<index->count&&!strcmp(index->entries[i].definition,"ProductRevision")&&step(p->c);i++){
        yyjson_val *properties=sf(index->entries[i].value,"properties");
        for(size_t j=0;j<yyjson_arr_size(properties)&&step(p->c);j++){
            yyjson_val *property=sc_at(p->c,properties,j);
            if(sis(sf(property,"property_namespace"),"urn:building-carbon:physical-input")&&
                (sis(sf(property,"property_id"),"construction_waste_fraction")||
                 sis(sf(property,"property_id"),"construction_waste_markup")||
                 sis(sf(property,"property_id"),"construction_other_factor_observation_id")||
                 sis(sf(property,"property_id"),"construction_waste_treatment_factor_observation_id")))return true;
        }
    }
    return false;
}
static void losses(ScBasePhysical *p,yyjson_val *anchors,yyjson_val *selections) {
    /* Absent source-owned loss properties remain unknown. No per-material
     * factor search or repeated inspection of a shared product is necessary. */
    if(!loss_sources_present(p))return;
    size_t n=yyjson_arr_size(selections),bytes=0,seen_bytes=0;
    if(!bc_size_multiply(n,sizeof(yyjson_val *),&bytes)||!bc_size_multiply(p->c->index->count,sizeof(size_t),&seen_bytes)){
        (void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_SIZE_OVERFLOW","factor_selections","Physical loss index size overflow");return;
    }
    yyjson_val **ordered=bc_alloc(p->c->a,bytes?bytes:1);size_t *seen=bc_alloc(p->c->a,seen_bytes?seen_bytes:1);
    if(!ordered||!seen){bc_free(p->c->a,ordered);bc_free(p->c->a,seen);soom(p->c);return;}
    memset(seen,0,seen_bytes);
    for(size_t i=0;i<n&&step(p->c);i++)ordered[i]=sc_at(p->c,selections,i);
    if(p->c->status==BC_OK)qsort(ordered,n,sizeof(*ordered),loss_selection_order);
    for(size_t i=0;i<yyjson_arr_size(anchors)&&step(p->c);i++){
        yyjson_val *anchor=sc_at(p->c,anchors,i);if(!sis(sf(anchor,"purpose"),"installed_product")&&!sis(sf(anchor,"purpose"),"replacement_product"))continue;
        yyjson_val *product=scope_product(p,anchor);
        WasteSource waste=waste_source_product(p,product);bool known=waste.basis!=WASTE_UNKNOWN;
        BcString remaining={0},ratio={0};
        yyjson_val *properties[]={physical_property(p,product,"construction_other_factor_observation_id"),physical_property(p,product,"construction_waste_treatment_factor_observation_id")};
        if(!known&&!properties[0]&&!properties[1]){bc_string_free(&waste.rate);continue;}
        yyjson_val *action=physical_record(p,"LifecycleEvent",sf(anchor,"event_id"));
        if(waste.basis==WASTE_DELIVERED_FRACTION){remaining=math(p,BC_DECIMAL_SUBTRACT,pv("1"),(BcStringView){waste.rate.data,waste.rate.len});ratio=math(p,BC_DECIMAL_DIVIDE,(BcStringView){waste.rate.data,waste.rate.len},(BcStringView){remaining.data,remaining.len});}
        size_t lo=0,hi=n;
        while(known&&lo<hi&&step(p->c)){size_t mid=lo+(hi-lo)/2;if(strcmp(ss(sf(ordered[mid],"physical_flow_id")),ss(sf(anchor,"id")))<0)lo=mid+1;else hi=mid;}
        for(size_t j=lo;known&&j<n&&seq(sf(ordered[j],"physical_flow_id"),sf(anchor,"id"))&&step(p->c);j++){
            yyjson_val *selection=ordered[j];
            yyjson_val *ids=sf(selection,"factor_observation_ids");
            for(size_t k=0;k<yyjson_arr_size(ids)&&step(p->c);k++){
                ScIndexEntry *entry=sc_index_entry(p->c,p->c->index,"ImpactObservation",sc_at(p->c,ids,k));
                if(!entry||seen[(size_t)(entry-p->c->index->entries)]==i+1)continue;
                seen[(size_t)(entry-p->c->index->entries)]=i+1;
                yyjson_val *impact=factor(p,sc_at(p->c,ids,k)),*modules=sf(impact,"covered_module_ids");bool production=true;
                for(size_t a=0;a<yyjson_arr_size(modules)&&step(p->c);a++)if(!sis(sc_at(p->c,modules,a),"A1")&&!sis(sc_at(p->c,modules,a),"A2")&&!sis(sc_at(p->c,modules,a),"A3")&&!sis(sc_at(p->c,modules,a),"A1-A3"))production=false;
                if(!production)continue;
                BcString delivered={0},amount={0};
                if(waste.basis==WASTE_INSTALLED_MARKUP)markup_quantities(p,bc_json_string(sf(sf(anchor,"activity"),"value")),(BcStringView){waste.rate.data,waste.rate.len},&delivered,&amount);
                else{
                    delivered=math(p,BC_DECIMAL_DIVIDE,bc_json_string(sf(sf(anchor,"activity"),"value")),(BcStringView){remaining.data,remaining.len});
                    amount=math(p,BC_DECIMAL_SUBTRACT,(BcStringView){delivered.data,delivered.len},bc_json_string(sf(sf(anchor,"activity"),"value")));
                }
                bc_string_free(&delivered);yyjson_doc *part=loss_key(p,anchor,impact,"manufacturing");
                flow(p,product,yyjson_doc_get_root(part),ss(sf(action,"id")),sf(anchor,"scope_id"),ss(sf(action,"time_years")),"construction_loss",(BcStringView){amount.data,amount.len},sf(sf(anchor,"activity"),"unit"),impact,sf(anchor,"quantity_observation_id"));yyjson_doc_free(part);bc_string_free(&amount);
            }
        }
        const char *boundaries[]={"construction_other_excluding_material_loss","construction_waste_treatment"};
        for(size_t j=0;j<2&&step(p->c);j++){
            yyjson_val *property=properties[j];if(!property)continue;
            if(j&&!known){(void)bad(p,"BASE_WASTE_FRACTION_REQUIRED","properties","Treatment source cannot invent a quantity when the waste fraction is unknown");break;}
            yyjson_val *impact=factor(p,sf(property,"value"));expected_module(p,impact,j?"C4":"A5");literal_condition(p,sf(impact,"reference_basis"),"process_scope",boundaries[j]);
            BcStringView lost_ratio=waste.basis==WASTE_INSTALLED_MARKUP?(BcStringView){waste.rate.data,waste.rate.len}:(BcStringView){ratio.data,ratio.len};
            BcString amount=removal_quantity(p,anchor,impact,j?lost_ratio:pv("1"));yyjson_doc *part=loss_key(p,anchor,impact,boundaries[j]);
            flow(p,product,yyjson_doc_get_root(part),ss(sf(action,"id")),sf(anchor,"scope_id"),ss(sf(action,"time_years")),j?"construction_loss":"other",(BcStringView){amount.data,amount.len},sf(sf(impact,"reference_basis"),"unit"),impact,NULL);
            yyjson_doc_free(part);bc_string_free(&amount);
        }
        bc_string_free(&waste.rate);bc_string_free(&remaining);bc_string_free(&ratio);
    }
    bc_free(p->c->a,ordered);bc_free(p->c->a,seen);
}
static void removal(ScBasePhysical *p,yyjson_val *initial,yyjson_val *material,yyjson_val *action,BcStringView fraction) {
    yyjson_val *routes=sf(p->lifecycle,"end_of_life_routes");BcString total={0};p->c->status=p->c->status==BC_OK?bc_decimal_normalize_number(p->c->a,pv("0"),&total,p->c->error):p->c->status;size_t count=0;
    for(size_t i=0;i<yyjson_arr_size(routes)&&step(p->c);i++){
        yyjson_val *route=sc_at(p->c,routes,i);if(!seq(sf(route,"material_use_id"),sf(material,"id")))continue;count++;evidence(p,route,0);
        BcString sum=math(p,BC_DECIMAL_ADD,(BcStringView){total.data,total.len},bc_json_string(sf(route,"fraction")));bc_string_free(&total);total=sum;
        BcString share=math(p,BC_DECIMAL_MULTIPLY,fraction,bc_json_string(sf(route,"fraction")));yyjson_val *ids=sf(route,"factor_observation_ids");
        for(size_t j=0;j<yyjson_arr_size(ids)&&step(p->c);j++){
            yyjson_val *impact=factor(p,sc_at(p->c,ids,j)),*basis=sf(impact,"reference_basis"),*modules=sf(impact,"covered_module_ids");
            for(size_t k=0;k<yyjson_arr_size(modules)&&step(p->c);k++)if(!sis(sc_at(p->c,modules,k),"C1")&&!sis(sc_at(p->c,modules,k),"C2")&&!sis(sc_at(p->c,modules,k),"C3")&&!sis(sc_at(p->c,modules,k),"C4"))
                (void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"AGGREGATE_NOT_DECOMPOSABLE","factor_observation_ids","End route cannot extract an unknown component from an opaque source aggregate");
            for(size_t k=0;k<j&&step(p->c);k++){
                yyjson_val *prior=find(p,"ImpactObservation",sc_at(p->c,ids,k),false),*prior_modules=sf(prior,"covered_module_ids");
                for(size_t a=0;a<yyjson_arr_size(modules)&&step(p->c);a++)for(size_t b=0;b<yyjson_arr_size(prior_modules)&&step(p->c);b++)if(seq(sc_at(p->c,modules,a),sc_at(p->c,prior_modules,b)))
                    (void)bad(p,"BASE_EOL_FACTOR_OVERLAP","factor_observation_ids","An end route cannot count the same physical source process twice");
            }
            (void)condition(p,basis,"route_id",sf(route,"route_id"));(void)condition(p,basis,"end_of_waste_boundary",sf(route,"end_of_waste_boundary"));
            BcString amount=removal_quantity(p,initial,impact,(BcStringView){share.data,share.len});
            yyjson_mut_val *key=sarr(p->c);(void)sapp(p->c,key,scopy(p->c,sf(route,"route_id")));(void)sapp(p->c,key,scopy(p->c,sf(impact,"id")));yyjson_doc *part=simut(p->c,key);
            flow(p,action,yyjson_doc_get_root(part),ss(sf(action,"id")),sf(initial,"scope_id"),ss(sf(action,"time_years")),"removed_product",(BcStringView){amount.data,amount.len},sf(basis,"unit"),impact,NULL);
            yyjson_doc_free(part);bc_string_free(&amount);
        }
        bc_string_free(&share);
    }
    if(count&&compare(p,(BcStringView){total.data,total.len},pv("1"))!=0)(void)bad(p,"BASE_EOL_FRACTION_BALANCE","end_of_life_routes","Alternative end routes must sum to one with the same removed-source denominator");
    bc_string_free(&total);
}
static bool maintenance_claimed(ScBasePhysical *p,yyjson_val *action) {
    if(!sis(sf(action,"event_type"),"maintain")||!yyjson_arr_size(p->sources->maintenance_bindings))return false;
    yyjson_val *bindings=p->sources->maintenance_bindings;
    if(yyjson_arr_size(bindings)>128){(void)bad(p,"MAINTENANCE_BINDING_LIMIT","maintenance_bindings","Selected maintenance source set exceeds its bound");return false;}
    for(size_t i=0;i<yyjson_arr_size(bindings)&&step(p->c);i++){
        yyjson_val *binding=sc_at(p->c,bindings,i),*sel=sf(binding,"selection"),*context=sf(binding,"base_context");
        if(!spin(sf(binding,"plan_revision"),p->lifecycle))continue;
        yyjson_val *resource=find(p,"RevisionedResource",sf(sf(binding,"lifecycle_resource_revision"),"id"),false);
        if(!resource||!spin(sf(binding,"lifecycle_resource_revision"),resource)||!seq(sf(resource,"payload"),p->lifecycle))continue;
        yyjson_val *uses=sf(context,"material_uses");
        for(size_t j=0;j<yyjson_arr_size(uses)&&step(p->c);j++)if(spin(sf(sel,"material_use_revision"),sc_at(p->c,uses,j))&&seq(sf(sc_at(p->c,uses,j),"physical_scope_id"),sf(action,"physical_scope_id")))return true;
    }
    return false;
}
static void life_action(ScBasePhysical *p,yyjson_val *initial,yyjson_val *material,yyjson_val *action,yyjson_val *selections,Cohort *cohorts,size_t *count,size_t capacity) {
    yyjson_val *previous=sf(action,"previous_instance_id"),*next=sf(action,"new_instance_id");size_t old=*count;
    for(size_t i=0;i<*count&&step(p->c);i++)if(sis(previous,cohorts[i].id))old=i;
    bool replace=sis(sf(action,"event_type"),"replace")||sis(sf(action,"event_type"),"refurbish");
    if(old==*count||(!replace&&!sis(sf(action,"event_type"),"remove"))||(replace&&!yyjson_is_str(next))){(void)bad(p,"BASE_LIFECYCLE_INSTANCE_BINDING","previous_instance_id","Physical intervention requires one exact still-installed source instance and explicit successor");return;}
    BcStringView fraction=bc_json_string(sf(action,"affected_fraction"));
    if(compare(p,fraction,pv("0"))<=0||compare(p,fraction,(BcStringView){cohorts[old].fraction.data,cohorts[old].fraction.len})>0){(void)bad(p,"BASE_LIFECYCLE_FRACTION_BALANCE","affected_fraction","Affected fraction must be positive and no larger than the exact source cohort remainder");return;}
    if(replace)for(size_t i=0;i<*count&&step(p->c);i++)if(sis(next,cohorts[i].id))(void)bad(p,"BASE_LIFECYCLE_INSTANCE_REUSE","new_instance_id","An intervention cannot reuse an existing physical instance identity");
    removal(p,initial,material,action,fraction);
    if(replace)replacement_production(p,initial,action,selections,fraction);
    BcString remainder=math(p,BC_DECIMAL_SUBTRACT,(BcStringView){cohorts[old].fraction.data,cohorts[old].fraction.len},fraction);bc_string_free(&cohorts[old].fraction);cohorts[old].fraction=remainder;
    if(replace&&p->c->status==BC_OK){
        if(*count>=capacity){(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_EVENT_LIMIT","events","Physical cohort partition exceeds its event budget");return;}
        Cohort *added=&cohorts[(*count)++];(void)snprintf(added->id,sizeof(added->id),"%s",ss(next));p->c->status=bc_decimal_normalize_number(p->c->a,fraction,&added->fraction,p->c->error);
    }
}
static bool average_enabled(ScBasePhysical *p) {
    if (p->average_checked) return p->average_enabled;
    p->average_checked = true;
    yyjson_val *rules = sf(p->sources->methodology_profile, "rules");
    for (size_t i = 0; i < yyjson_arr_size(rules) && step(p->c); ++i) {
        yyjson_val *rule = sc_at(p->c, rules, i);
        if (sis(sf(rule, "strategy_id"), BC_AVERAGE_REPLACEMENT_COUNT) ||
            sis(sf(rule, "strategy_id"), BC_AVERAGE_REPLACEMENT_SCHEDULE)) p->average_enabled = true;
    }
    return p->average_enabled;
}
static yyjson_val *average_binding(ScBasePhysical *p, yyjson_val *material) {
    if (bc_average_v2_profile(p->sources->methodology_profile)) {
        if (!p->sources->average_v2_application)
            return NULL;
        if (!p->average_v2_resource_checked) {
            p->average_v2_resource_checked = true;
            ScRecordIndex *index = p->c->index;
            size_t first = sc_index_lower(index->entries, index->count, "RevisionedResource", (BcStringView){"", 0});
            for (size_t i = first; i < index->count && !strcmp(index->entries[i].definition, "RevisionedResource") && step(p->c); ++i) {
                yyjson_val *resource = index->entries[i].value;
                if (!sis(sf(resource, "resource_type"), "lifecycle_plan") || !seq(sf(resource, "payload"), p->lifecycle))
                    continue;
                if (p->average_v2_resource) {
                    (void)bad(p, "AVERAGE_V2_RESOURCE_AMBIGUOUS", "lifecycle_plan", "The selected lifecycle plan must have one exact source Resource");
                    break;
                }
                p->average_v2_resource = resource;
            }
        }
        yyjson_val *binding = NULL;
        if (p->c->status == BC_OK && !p->average_v2_resource)
            (void)bad(p, "AVERAGE_V2_RESOURCE_REQUIRED", "lifecycle_plan", "The actual lifecycle Resource is required");
        if (p->c->status == BC_OK)
            p->c->status = bc_average_v2_application_binding(p->sources->average_v2_application,
                material, p->sources->methodology_profile, p->average_v2_resource, &binding, p->c->error);
        return binding;
    }
    yyjson_val *found = NULL, *rows = p->sources->average_bindings;
    for (size_t i = 0; i < yyjson_arr_size(rows) && step(p->c); ++i) {
        yyjson_val *binding = sc_at(p->c, rows, i), *selection = sf(binding, "selection");
        if (!seq(sf(sf(selection, "material_use_revision"), "id"), sf(material, "id")) ||
            !spin(sf(selection, "lifecycle_plan_revision"), p->lifecycle)) continue;
        yyjson_val *resource = find(p, "RevisionedResource", sf(sf(selection, "lifecycle_resource_revision"), "id"), false);
        if (!resource || !spin(sf(selection, "lifecycle_resource_revision"), resource) ||
            !seq(sf(resource, "payload"), p->lifecycle)) continue;
        if (!spin(sf(selection, "material_use_revision"), material) ||
            !spin(sf(selection, "methodology_profile_revision"), p->sources->methodology_profile)) {
            (void)bad(p, "AVERAGE_SELECTED_SOURCE_CHANGED", "average_bindings", "Average binding must pin the actual material and selected profile");
            return NULL;
        }
        if (found) {
            (void)bad(p, "AVERAGE_BINDING_AMBIGUOUS", "average_bindings", "A material has more than one exact period binding");
            return NULL;
        }
        found = binding;
    }
    return found;
}
static void lifecycle(ScBasePhysical *p,yyjson_val *initial,yyjson_val *initial_event,yyjson_val *selections) {
    yyjson_val *material=material_for_flow(p,initial);if(!material)return;
    yyjson_val *life=NULL,*scope=sf(initial,"scope_id");size_t explicit_count=0;
    ScFieldIndex *lives=sc_field_index(p->c,p->plan_index,"ServiceLife","material_use_id"),
        *events=sc_field_index(p->c,p->plan_index,"LifecycleEvent","physical_scope_id"),
        *end_routes=sc_field_index(p->c,p->plan_index,"EndOfLifeRoute","material_use_id");
    for(size_t i=sc_field_first(lives,sf(material,"id"));sc_field_matches(lives,i,sf(material,"id"))&&step(p->c);i++){
        if(life)(void)bad(p,"BASE_SERVICE_LIFE_AMBIGUOUS","service_lives","Only one exact service life may govern a material scope");
        life=lives->entries[i].value;
    }
    for(size_t i=sc_field_first(events,scope);sc_field_matches(events,i,scope)&&step(p->c);i++)if(!sis(sf(events->entries[i].value,"event_type"),"install")&&!maintenance_claimed(p,events->entries[i].value))explicit_count++;
    bool routes=sc_field_matches(end_routes,sc_field_first(end_routes,sf(material,"id")),sf(material,"id"));
    if (average_enabled(p)) {
        yyjson_val *binding = average_binding(p, material);
        if (p->c->status == BC_OK && !binding)
            (void)bad(p, "AVERAGE_BINDING_REQUIRED", "average_bindings", "Average replacement accounting requires an approved exact native binding before calculation");
        for (size_t i = sc_field_first(events, scope); sc_field_matches(events, i, scope) && step(p->c); ++i)
            if (!sis(sf(events->entries[i].value, "event_type"), "install"))
                (void)serr(p->c, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_PHYSICAL_HISTORY_UNSUPPORTED", "events", "The period-production model cannot discard an authored physical intervention");
        if (p->c->status == BC_OK && (!life || routes))
            (void)serr(p->c, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_PHYSICAL_HISTORY_UNSUPPORTED", "service_lives", "Average production requires its exact service life and does not model terminal physical history");
        /* Binding projection and the final gate validate the complete source
         * recipe. No automatic discrete replacements or terminal cohort is made. */
        return;
    }
    if(!life&&!explicit_count&&!routes)return;
    if(life&&explicit_count){(void)bad(p,"BASE_LIFECYCLE_SCHEDULE_CONFLICT","events","An automatic schedule and explicit intervention of the same material require a separately defined reviewed schedule strategy");return;}
    size_t capacity=p->c->limits.max_events+1,bytes=0;if(capacity<=p->c->limits.max_events||!bc_size_multiply(capacity,sizeof(Cohort),&bytes)){(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_SIZE_OVERFLOW","events","Physical partition size overflow");return;}
    Cohort *cohorts=bc_alloc(p->c->a,bytes);yyjson_val **actions=bc_alloc(p->c->a,(explicit_count?explicit_count:1)*sizeof(*actions));
    if(!cohorts||!actions){bc_free(p->c->a,cohorts);bc_free(p->c->a,actions);soom(p->c);return;}memset(cohorts,0,bytes);size_t count=1;
    (void)snprintf(cohorts[0].id,sizeof(cohorts[0].id),"%s",ss(sf(initial_event,"new_instance_id")));p->c->status=bc_decimal_normalize_number(p->c->a,pv("1"),&cohorts[0].fraction,p->c->error);
    yyjson_val *schedule=profile_rule(p,"discrete_k_times_service_life");(void)profile_rule(p,"events_only_no_fractional_count");yyjson_val *endpoint=profile_rule(p,"strictly_before_reference_period");
    BcStringView period=bc_json_string(sf(sf(p->sources->project_revision,"reference_period"),"value"));
    if(life){
        evidence(p,life,0);yyjson_val *q=sf(life,"value");
        if(!sis(sf(sf(q,"unit"),"unit_id"),"year")||compare(p,bc_json_string(sf(q,"value")),pv("0"))<=0)(void)bad(p,"BASE_SERVICE_LIFE_NOT_POSITIVE_YEARS","service_lives","Service life must be an explicit positive year quantity");
        if(yyjson_arr_size(sf(life,"conditions")))(void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"BASE_SERVICE_LIFE_CONDITIONS_UNSUPPORTED","service_lives.conditions","Conditional reference service life requires a separately proven application-condition binding");
        BcString time=math(p,BC_DECIMAL_ADD,bc_json_string(sf(initial_event,"time_years")),bc_json_string(sf(q,"value")));
        while(step(p->c)&&compare(p,(BcStringView){time.data,time.len},period)<0){
            char life_hash[65];if(p->c->status==BC_OK)p->c->status=bc_canonical_digest(p->c->a,BC_CANONICAL_BASE,life,"record",life_hash,p->c->error);
            yyjson_mut_val *life_key=sarr(p->c);(void)sapp(p->c,life_key,scopy(p->c,sf(initial,"id")));if(p->c->status==BC_OK)(void)sapp(p->c,life_key,sstr(p->c,life_hash));yyjson_doc *key_doc=simut(p->c,life_key);
            char successor[37];identity(p,"replacement-instance",material,yyjson_doc_get_root(key_doc),scope,time.data,successor);
            yyjson_doc *event_doc=life_event(p,material,yyjson_doc_get_root(key_doc),scope,time.data,"replace",ss(sf(schedule,"rule_id")),cohorts[count-1].id,successor,pv("1"));
            life_action(p,initial,material,yyjson_doc_get_root(event_doc),selections,cohorts,&count,capacity);yyjson_doc_free(event_doc);yyjson_doc_free(key_doc);
            BcString next=math(p,BC_DECIMAL_ADD,(BcStringView){time.data,time.len},bc_json_string(sf(q,"value")));
            if(compare(p,(BcStringView){next.data,next.len},(BcStringView){time.data,time.len})<=0)(void)serr(p->c,BC_RESOURCE_LIMIT,"SCHEDULE_NO_NUMERIC_PROGRESS","service_lives","Service life does not advance in the pinned decimal context");
            bc_string_free(&time);time=next;
        }
        bc_string_free(&time);
    }else {
        size_t n=0;
        for(size_t i=sc_field_first(events,scope);sc_field_matches(events,i,scope)&&step(p->c);i++){yyjson_val *v=events->entries[i].value;if(!sis(sf(v,"event_type"),"install")&&!maintenance_claimed(p,v))actions[n++]=v;}
        for(size_t i=1;i<n&&step(p->c);i++){yyjson_val *v=actions[i];size_t j=i;while(j&&step(p->c)&&compare(p,bc_json_string(sf(actions[j-1],"time_years")),bc_json_string(sf(v,"time_years")))>0){actions[j]=actions[j-1];j--;}actions[j]=v;}
        for(size_t i=0;i<n&&step(p->c);i++){
            yyjson_val *v=actions[i];int end=compare(p,bc_json_string(sf(v,"time_years")),period);
            if(compare(p,bc_json_string(sf(v,"time_years")),bc_json_string(sf(initial_event,"time_years")))<=0||end>0||(end==0&&!sis(sf(v,"event_type"),"remove")))
                (void)bad(p,"BASE_LIFECYCLE_EVENT_OUTSIDE_PERIOD","time_years","Intervention must follow actual installation and replacement must be strictly before the endpoint");
            for(size_t j=0;j<i&&step(p->c);j++)if(seq(sf(actions[j],"time_years"),sf(v,"time_years"))&&seq(sf(actions[j],"previous_instance_id"),sf(v,"previous_instance_id")))
                (void)bad(p,"COINCIDENT_EVENT_CONFLICT","events","Coincident interventions cannot claim the same unpartitioned physical source instance");
            if(!sis(sf(v,"event_type"),"remove")&&!seq(sf(v,"rule_id"),sf(schedule,"rule_id")))
                (void)bad(p,"BASE_LIFECYCLE_EVENT_RULE_MISMATCH","rule_id","Replacement or refurbishment must pin the exact supported profile rule");
            (void)sapp(p->c,p->events,scopy(p->c,v));life_action(p,initial,material,v,selections,cohorts,&count,capacity);
        }
    }
    if(routes)for(size_t i=0;i<count&&step(p->c);i++)if(compare(p,(BcStringView){cohorts[i].fraction.data,cohorts[i].fraction.len},pv("0"))>0){
        yyjson_doc *event_doc=life_event(p,material,sf(initial,"id"),scope,ss(sf(sf(p->sources->project_revision,"reference_period"),"value")),"remove",ss(sf(endpoint,"rule_id")),cohorts[i].id,NULL,(BcStringView){cohorts[i].fraction.data,cohorts[i].fraction.len});
        removal(p,initial,material,yyjson_doc_get_root(event_doc),(BcStringView){cohorts[i].fraction.data,cohorts[i].fraction.len});yyjson_doc_free(event_doc);
    }
    for(size_t i=0;i<count;i++)bc_string_free(&cohorts[i].fraction);
    bc_free(p->c->a,cohorts);bc_free(p->c->a,actions);
}

static yyjson_val *array_id(ScBasePhysical *p,yyjson_val *rows,yyjson_val *id) {
    yyjson_val *found=NULL;for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++)if(seq(sf(sc_at(p->c,rows,i),"id"),id)){
        if(found)(void)bad(p,"BASE_OVERRIDE_FLOW_DUPLICATE","replacement_flow_ids","Derived physical flow identity is not unique");
        found=sc_at(p->c,rows,i);
    }
    return found;
}
static bool event_equivalent(yyjson_val *a,yyjson_val *b) {
    static const char *const fields[]={"event_type","time_years","physical_scope_id","affected_fraction"};
    for(size_t i=0;i<4;i++)if(!seq(sf(a,fields[i]),sf(b,fields[i])))return false;
    return true;
}
static bool reported_atom(ScBasePhysical *p,yyjson_val *impact,yyjson_val *action,yyjson_val *physical,yyjson_val *atom) {
    if(sis(sf(action,"event_type"),"replace"))return sis(atom,"B4");
    if(sis(sf(action,"event_type"),"refurbish"))return sis(atom,"B5");
    if(sis(sf(physical,"purpose"),"construction_loss"))return sis(atom,"A5");
    yyjson_val *covered=sf(impact,"covered_module_ids"),*modules=sf(sf(p->sources->methodology_profile,"module_registry"),"modules");
    for(size_t i=0;i<yyjson_arr_size(covered)&&step(p->c);i++)for(size_t j=0;j<yyjson_arr_size(modules)&&step(p->c);j++){
        yyjson_val *m=sc_at(p->c,modules,j);if(!seq(sf(m,"module_id"),sc_at(p->c,covered,i)))continue;
        yyjson_val *atoms=sf(m,"atomic_module_ids");for(size_t k=0;k<yyjson_arr_size(atoms)&&step(p->c);k++)if(seq(sc_at(p->c,atoms,k),atom))return true;
    }
    return false;
}
static void overrides(ScBasePhysical *p,yyjson_val *flows,yyjson_val *events,yyjson_val *selections) {
    yyjson_val *rows=sf(p->lifecycle,"process_overrides");
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(p->c);i++){
        yyjson_val *row=sc_at(p->c,rows,i);evidence(p,row,0);
        if(!sis(sf(row,"mode"),"replace_whole_aggregate")){(void)serr(p->c,BC_CAPABILITY_UNAVAILABLE,"AGGREGATE_NOT_DECOMPOSABLE","explicit_component_ids","A CalculationLine has no typed component decomposition; whole-source replacement remains available");break;}
        yyjson_val *line=find(p,"CalculationLine",sf(row,"source_contribution_id"),true),*old_flow=find(p,"PhysicalFlow",sf(line,"physical_flow_id"),true),*old_event=find(p,"LifecycleEvent",sf(line,"event_id"),true);
        if(!line||!old_flow||!old_event){(void)bad(p,"BASE_OVERRIDE_SOURCE_MISSING","source_contribution_id","Override needs its exact authorised immutable snapshot line and source flow/event witnesses");break;}
        if(schema(p->c,"base","CalculationLine",line)!=BC_OK||schema(p->c,"base","PhysicalFlow",old_flow)!=BC_OK||schema(p->c,"base","LifecycleEvent",old_event)!=BC_OK||seal_check(p->c,BC_CANONICAL_BASE,old_flow,"record","content_hash")!=BC_OK||seal_check(p->c,BC_CANONICAL_BASE,old_event,"record","content_hash")!=BC_OK)break;
        yyjson_val *original=NULL,*original_event=NULL;
        for(size_t j=0;j<yyjson_arr_size(flows)&&step(p->c);j++){
            yyjson_val *v=sc_at(p->c,flows,j),*action=array_id(p,events,sf(v,"event_id"));
            if(!seq(sf(v,"scope_id"),sf(old_flow,"scope_id"))||((sf(v,"quantity_observation_id")||sf(old_flow,"quantity_observation_id"))&&!seq(sf(v,"quantity_observation_id"),sf(old_flow,"quantity_observation_id")))||!seq(sf(v,"activity"),sf(old_flow,"activity"))||!seq(sf(v,"purpose"),sf(old_flow,"purpose"))||!event_equivalent(action,old_event))continue;
            if(original)(void)bad(p,"BASE_OVERRIDE_SOURCE_AMBIGUOUS","source_contribution_id","Old snapshot source matches multiple effective physical effects");
            original=v;original_event=action;
        }
        yyjson_val *source_factor=find(p,"ImpactObservation",sf(line,"factor_observation_id"),false);
        if(!original||!source_factor||!seq(sf(line,"scope_id"),sf(original,"scope_id"))||!seq(sf(line,"event_time_years"),sf(original_event,"time_years"))||!seq(sf(line,"covered_module_ids"),sf(source_factor,"covered_module_ids"))||!seq(sf(line,"method_revision_id"),sf(sf(source_factor,"method"),"method_revision_id"))||!seq(sf(line,"indicator_id"),sf(source_factor,"indicator_id"))){
            (void)bad(p,"BASE_OVERRIDE_SOURCE_STALE","source_contribution_id","Snapshot source no longer matches the exact effective quantity, activity, scope, event, factor and method");break;
        }
        bool selected=false;
        for(size_t j=0;j<yyjson_arr_size(selections)&&step(p->c);j++){
            yyjson_val *v=sc_at(p->c,selections,j);if(!seq(sf(v,"physical_flow_id"),sf(original,"id"))||!seq(sf(v,"report_set_id"),sf(line,"report_set_id")))continue;
            yyjson_val *ids=sf(v,"factor_observation_ids");for(size_t k=0;k<yyjson_arr_size(ids)&&step(p->c);k++)if(seq(sc_at(p->c,ids,k),sf(source_factor,"id")))selected=true;
        }
        if(!selected){(void)bad(p,"BASE_OVERRIDE_SOURCE_NOT_SELECTED","source_contribution_id","Whole override must remove one actually selected exact contribution in its report view");break;}
        for(size_t j=0;j<i&&step(p->c);j++)if(seq(sf(sc_at(p->c,rows,j),"source_contribution_id"),sf(row,"source_contribution_id")))
            (void)bad(p,"BASE_OVERRIDE_SOURCE_DUPLICATE","source_contribution_id","One source contribution cannot be replaced twice");
        yyjson_val *targets=sf(row,"replacement_flow_ids"),*modules=sf(sf(p->sources->methodology_profile,"module_registry"),"modules");
        for(size_t j=0;j<yyjson_arr_size(targets)&&step(p->c);j++){
            yyjson_val *id=sc_at(p->c,targets,j),*replacement=array_id(p,flows,id),*action=array_id(p,events,sf(replacement,"event_id"));
            if(!replacement||seq(id,sf(original,"id"))||!seq(sf(replacement,"scope_id"),sf(original,"scope_id"))||!seq(sf(replacement,"event_id"),sf(original,"event_id"))){(void)bad(p,"BASE_OVERRIDE_REPLACEMENT_SCOPE","replacement_flow_ids","Every replacement must be an actual different derived flow on this exact physical effect and event");break;}
            for(size_t k=0;k<j&&step(p->c);k++)if(seq(sc_at(p->c,targets,k),id))(void)bad(p,"BASE_OVERRIDE_REPLACEMENT_DUPLICATE","replacement_flow_ids","Replacement physical flows may occur only once");
            bool used=false;
            for(size_t k=0;k<yyjson_arr_size(selections)&&step(p->c);k++){
                yyjson_val *selection=sc_at(p->c,selections,k);if(!seq(sf(selection,"physical_flow_id"),id)||!seq(sf(selection,"report_set_id"),sf(line,"report_set_id")))continue;
                yyjson_val *ids=sf(selection,"factor_observation_ids");
                for(size_t a=0;a<yyjson_arr_size(ids)&&step(p->c);a++){
                    yyjson_val *impact=factor(p,sc_at(p->c,ids,a));used=true;
                    if(!seq(sf(sf(impact,"method"),"method_revision_id"),sf(line,"method_revision_id"))||!seq(sf(impact,"indicator_id"),sf(line,"indicator_id"))||!seq(sf(impact,"module_registry_revision_id"),sf(line,"module_registry_revision_id")))
                        (void)bad(p,"BASE_OVERRIDE_METHOD_MISMATCH","replacement_flow_ids","Replacement must preserve the exact method, indicator, registry and report view");
                    for(size_t m=0;m<yyjson_arr_size(modules)&&step(p->c);m++){
                        yyjson_val *module=sc_at(p->c,modules,m),*atoms=sf(module,"atomic_module_ids");if(yyjson_arr_size(atoms)!=1||!seq(sc_at(p->c,atoms,0),sf(module,"module_id")))continue;
                        if(reported_atom(p,impact,action,replacement,sf(module,"module_id"))&&!reported_atom(p,source_factor,original_event,original,sf(module,"module_id")))
                            (void)bad(p,"BASE_OVERRIDE_MODULE_MISMATCH","replacement_flow_ids","Whole replacement cannot add an unrelated reporting process to the original contribution");
                    }
                }
            }
            if(!used)(void)bad(p,"BASE_OVERRIDE_REPLACEMENT_NOT_SELECTED","replacement_flow_ids","Replacement flow has no exact selected factor in this report view");
        }
        for(size_t m=0;m<yyjson_arr_size(modules)&&step(p->c);m++){
            yyjson_val *module=sc_at(p->c,modules,m),*atoms=sf(module,"atomic_module_ids");if(yyjson_arr_size(atoms)!=1||!seq(sc_at(p->c,atoms,0),sf(module,"module_id"))||!reported_atom(p,source_factor,original_event,original,sf(module,"module_id")))continue;
            bool covered=false;
            for(size_t j=0;j<yyjson_arr_size(targets)&&step(p->c);j++){
                yyjson_val *replacement=array_id(p,flows,sc_at(p->c,targets,j)),*action=array_id(p,events,sf(replacement,"event_id"));
                for(size_t k=0;k<yyjson_arr_size(selections)&&step(p->c);k++){
                    yyjson_val *selection=sc_at(p->c,selections,k);if(!seq(sf(selection,"physical_flow_id"),sf(replacement,"id"))||!seq(sf(selection,"report_set_id"),sf(line,"report_set_id")))continue;
                    yyjson_val *ids=sf(selection,"factor_observation_ids");for(size_t a=0;a<yyjson_arr_size(ids)&&step(p->c);a++)covered|=reported_atom(p,find(p,"ImpactObservation",sc_at(p->c,ids,a),false),action,replacement,sf(module,"module_id"));
                }
            }
            if(!covered)(void)bad(p,"BASE_OVERRIDE_COVERAGE_MISSING","replacement_flow_ids","Whole aggregate replacement must cover every exact original reporting atom");
        }
        /* Rebuild the selected rows after validation. The raw plan and original
         * source line remain immutable provenance; the numeric pool contains
         * only the replacement contribution for this report view. */
        if(p->c->status==BC_OK){
            yyjson_mut_val *next=sarr(p->c);
            yyjson_mut_arr_iter it=yyjson_mut_arr_iter_with(p->selections);yyjson_mut_val *v;
            while((v=yyjson_mut_arr_iter_next(&it))&&step(p->c)){
                bool match=sis(sf(original,"id"),yyjson_mut_get_str(yyjson_mut_obj_get(v,"physical_flow_id")))&&sis(sf(line,"report_set_id"),yyjson_mut_get_str(yyjson_mut_obj_get(v,"report_set_id")));
                yyjson_mut_val *copy=yyjson_mut_val_mut_copy(p->c->doc,v);
                if(match){yyjson_mut_val *ids=yyjson_mut_obj_get(copy,"factor_observation_ids"),*kept=sarr(p->c);yyjson_mut_arr_iter values=yyjson_mut_arr_iter_with(ids);yyjson_mut_val *id;
                    while((id=yyjson_mut_arr_iter_next(&values)))if(!sis(sf(source_factor,"id"),yyjson_mut_get_str(id)))(void)sapp(p->c,kept,yyjson_mut_val_mut_copy(p->c->doc,id));
                    yyjson_mut_obj_remove_key(copy,"factor_observation_ids");(void)sput(p->c,copy,"factor_observation_ids",kept);if(!yyjson_mut_arr_size(kept))continue;
                }
                (void)sapp(p->c,next,copy);
            }
            yyjson_mut_arr_clear(p->selections);yyjson_mut_arr_iter fresh=yyjson_mut_arr_iter_with(next);
            while((v=yyjson_mut_arr_iter_next(&fresh)))(void)sapp(p->c,p->selections,yyjson_mut_val_mut_copy(p->c->doc,v));
        }
    }
}

static bool stock_close(ScBasePhysical *p,BcStringView a,BcStringView b,yyjson_val *tolerance) {
    int order=compare(p,a,b);BcString delta=math(p,BC_DECIMAL_SUBTRACT,order<0?b:a,order<0?a:b);
    bool equal=compare(p,(BcStringView){delta.data,delta.len},bc_json_string(tolerance))<=0;bc_string_free(&delta);return equal;
}
static void stock_add(ScBasePhysical *p,BcString *sum,BcStringView amount,bool subtract) {
    BcString value=math(p,subtract?BC_DECIMAL_SUBTRACT:BC_DECIMAL_ADD,(BcStringView){sum->data,sum->len},amount);bc_string_free(sum);*sum=value;
}
static BcString stock_zero(ScBasePhysical *p) {
    BcString out={0};if(p->c->status==BC_OK)p->c->status=bc_decimal_normalize_number(p->c->a,pv("0"),&out,p->c->error);return out;
}
static int stock_movement_order(const void *a,const void *b) {
    yyjson_val *av=*(yyjson_val *const *)a,*bv=*(yyjson_val *const *)b;int order=0;BcError error={0};
    (void)bc_decimal_compare_numbers(bc_json_string(sf(av,"time_years")),bc_json_string(sf(bv,"time_years")),&order,&error);
    return order?order:strcmp(ss(sf(av,"movement_id")),ss(sf(bv,"movement_id")));
}
static void stock_transfer(ScBasePhysical *p,yyjson_val *stock,yyjson_val *row,bool initial) {
    bool incoming=initial||sis(sf(row,"kind"),"transfer_in");
    yyjson_val *other=find(p,"BiogenicStockRecord",sf(row,initial?"source_stock_record_id":"counterparty_stock_record_id"),false);
    if(!other||seq(sf(other,"id"),sf(stock,"id"))||!seq(sf(other,"stock_unit"),sf(stock,"stock_unit"))||!seq(sf(other,"reference_period_years"),sf(stock,"reference_period_years"))){
        (void)bad(p,"BIOGENIC_TRANSFER_SOURCE_MISSING","counterparty_stock_record_id","Transfer needs a different exact selected stock on the same kg-C time basis");return;
    }
    BcString amount=stock_zero(p);size_t matches=0;yyjson_val *moves=sf(other,"movements");
    for(size_t i=0;i<yyjson_arr_size(moves)&&step(p->c);i++){
        yyjson_val *v=sc_at(p->c,moves,i);
        if(!sis(sf(v,"kind"),incoming?"transfer_out":"transfer_in")||!seq(sf(v,"counterparty_stock_record_id"),sf(stock,"id")))continue;
        if(initial?!sis(sf(v,"time_years"),"0"):!seq(sf(v,"time_years"),sf(row,"time_years")))continue;
        matches++;stock_add(p,&amount,bc_json_string(sf(v,"amount_kgc")),false);
    }
    if(!incoming&&sis(sf(row,"time_years"),"0")){
        yyjson_val *sources=sf(other,"initial_sources");
        for(size_t i=0;i<yyjson_arr_size(sources)&&step(p->c);i++){
            yyjson_val *v=sc_at(p->c,sources,i);if(!sis(sf(v,"kind"),"transferred_in")||!seq(sf(v,"source_stock_record_id"),sf(stock,"id")))continue;
            matches++;stock_add(p,&amount,bc_json_string(sf(v,"amount_kgc")),false);
        }
    }
    /* One transfer counterpart per instant avoids an unspecified allocation
     * between several same-time rows. A user can provide one summed movement. */
    if(matches!=1||!stock_close(p,(BcStringView){amount.data,amount.len},bc_json_string(sf(row,"amount_kgc")),sf(stock,"balance_tolerance_kgc")))
        (void)bad(p,"BIOGENIC_TRANSFER_BALANCE","movements","Transfer counterpart must match the same exact physical amount and instant; transfer is not fresh atmospheric uptake");
    bc_string_free(&amount);
}
static void stock(ScBasePhysical *p,yyjson_val *value) {
    evidence(p,value,0);yyjson_val *product=find(p,"ProductRevision",sf(sf(value,"product_revision"),"id"),false),*u=unit(p,sf(value,"stock_unit"));
    if(!product||!spin(sf(value,"product_revision"),product)||!included(p,sf(value,"physical_scope_id"))||!seq(sf(value,"reference_period_years"),sf(sf(p->sources->project_revision,"reference_period"),"value"))||!sis(sf(u,"dimension"),"mass")||!sis(sf(u,"si_unit_id"),"kgC")||!sis(sf(u,"scale_to_si"),"1")||!seq(sf(sf(value,"stock_basis"),"product_variant_id"),sf(product,"product_variant_id")))
        (void)bad(p,"BIOGENIC_STOCK_SOURCE_BASIS","stock_unit","Stock must preserve its exact product, included physical scope, assessment period and registered kg-C basis");
    yyjson_val *material=find(p,"MaterialUseRevision",sf(value,"material_use_id"),false);bool mapped=false;
    ScFieldIndex *mappings=sc_field_index(p->c,p->c->index,"MappingDecision","material_use_id");
    if(material&&seq(sf(material,"physical_scope_id"),sf(value,"physical_scope_id")))for(size_t i=sc_field_first(mappings,sf(material,"id"));sc_field_matches(mappings,i,sf(material,"id"))&&step(p->c);i++)
        mapped|=sis(sf(mappings->entries[i].value,"decision"),"accepted")&&spin(sf(mappings->entries[i].value,"product_revision"),product);
    if(!mapped)(void)bad(p,"BIOGENIC_STOCK_PRODUCT_NOT_EFFECTIVE","product_revision","Product stock requires its exact effective material mapping; a superseded product is not rebound");
    (void)profile_rule(p,"preserve_pinned_method_values");
    BcString balance=stock_zero(p),uptake=stock_zero(p);yyjson_val *sources=sf(value,"initial_sources");
    for(size_t i=0;i<yyjson_arr_size(sources)&&step(p->c);i++){
        yyjson_val *v=sc_at(p->c,sources,i);
        for(size_t j=0;j<i&&step(p->c);j++)if(seq(sf(sc_at(p->c,sources,j),"source_id"),sf(v,"source_id")))(void)bad(p,"BIOGENIC_SOURCE_DUPLICATE","initial_sources","Initial stock source identities must be unique");
        stock_add(p,&balance,bc_json_string(sf(v,"amount_kgc")),false);
        if(sis(sf(v,"kind"),"atmospheric_uptake"))stock_add(p,&uptake,bc_json_string(sf(v,"amount_kgc")),false);
        if(sis(sf(v,"kind"),"transferred_in"))stock_transfer(p,value,v,true);
    }
    if(!stock_close(p,(BcStringView){balance.data,balance.len},bc_json_string(sf(value,"initial_stock_kgc")),sf(value,"balance_tolerance_kgc")))
        (void)bad(p,"BIOGENIC_INITIAL_BALANCE","initial_stock_kgc","Initial sources must sum to the explicit physical stock");
    yyjson_val *moves=sf(value,"movements");size_t n=yyjson_arr_size(moves),bytes=0;
    if(!bc_size_multiply(n,sizeof(yyjson_val *),&bytes))(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_SIZE_OVERFLOW","movements","Stock movement index size overflow");
    yyjson_val **ordered=p->c->status==BC_OK?bc_alloc(p->c->a,bytes?bytes:1):NULL;
    if(!ordered&&p->c->status==BC_OK)soom(p->c);
    for(size_t i=0;i<n&&step(p->c);i++){
        ordered[i]=sc_at(p->c,moves,i);
        for(size_t j=0;j<i&&step(p->c);j++)if(seq(sf(ordered[j],"movement_id"),sf(ordered[i],"movement_id")))(void)bad(p,"BIOGENIC_MOVEMENT_DUPLICATE","movements","Stock movement identities must be unique");
    }
    if(p->c->status==BC_OK)qsort(ordered,n,sizeof(*ordered),stock_movement_order);
    for(size_t first=0;first<n&&step(p->c);){
        size_t end=first+1;while(end<n&&seq(sf(ordered[first],"time_years"),sf(ordered[end],"time_years"))&&step(p->c))end++;
        for(size_t i=first;i<end&&step(p->c);i++){
            yyjson_val *v=ordered[i];if(compare(p,bc_json_string(sf(v,"time_years")),bc_json_string(sf(value,"reference_period_years")))>0)(void)bad(p,"BIOGENIC_MOVEMENT_OUTSIDE_PERIOD","time_years","Physical movement lies outside its pinned assessment period");
            bool out=sis(sf(v,"kind"),"transfer_out")||sis(sf(v,"kind"),"emission");stock_add(p,&balance,bc_json_string(sf(v,"amount_kgc")),out);
            if(sis(sf(v,"kind"),"atmospheric_uptake"))stock_add(p,&uptake,bc_json_string(sf(v,"amount_kgc")),false);
            if(sis(sf(v,"kind"),"transfer_in")||sis(sf(v,"kind"),"transfer_out"))stock_transfer(p,value,v,false);
        }
        if(compare(p,(BcStringView){balance.data,balance.len},pv("0"))<0)(void)bad(p,"BIOGENIC_STOCK_NEGATIVE","movements","No physical movement interval may end with a negative carbon stock");
        first=end;
    }
    if(!stock_close(p,(BcStringView){balance.data,balance.len},bc_json_string(sf(value,"remaining_stock_kgc")),sf(value,"balance_tolerance_kgc"))||!stock_close(p,(BcStringView){uptake.data,uptake.len},bc_json_string(sf(value,"atmospheric_uptake_kgc")),sf(value,"balance_tolerance_kgc")))
        (void)bad(p,"BIOGENIC_STOCK_BALANCE","remaining_stock_kgc","Declared remaining stock and atmospheric uptake must match the physical source ledger; transfer cannot create an uptake credit");
    yyjson_val *ids=sf(value,"biogenic_impact_observation_ids");
    for(size_t i=0;i<yyjson_arr_size(ids)&&step(p->c);i++){
        yyjson_val *impact=factor(p,sc_at(p->c,ids,i));if(!sis(sf(impact,"indicator_id"),"GWP-biogenic"))(void)bad(p,"BIOGENIC_INDICATOR_MISMATCH","biogenic_impact_observation_ids","Physical kg C references separate method-specific GWP-biogenic observations, never GWP-total by unit similarity");
        if(sis(sf(value,"interpretation_status"),"resolved"))(void)condition(p,sf(impact,"reference_basis"),"accounting_convention",sf(value,"accounting_convention"));
    }
    if(sis(sf(value,"interpretation_status"),"resolved")){
        yyjson_val *ref=sf(sf(value,"end_scenario"),"scenario_revision"),*scenario=find(p,"ScenarioRevision",sf(ref,"id"),true);
        if(!scenario||!spin(ref,scenario))(void)bad(p,"BIOGENIC_END_SCENARIO_MISSING","end_scenario.scenario_revision","Resolved interpretation needs its exact authorised end scenario; no current/latest substitution");
    }
    bc_free(p->c->a,ordered);bc_string_free(&balance);bc_string_free(&uptake);
}

BcStatus sc_base_physical_maintenance(ScBasePhysical *p,yyjson_mut_val *root) {
    if(!yyjson_arr_size(p->sources->maintenance_bindings))return p->c->status;
    yyjson_mut_val *selected=sarr(p->c);
    for(size_t i=0;i<yyjson_arr_size(p->sources->maintenance_bindings)&&step(p->c);i++){
        yyjson_val *binding=sc_at(p->c,p->sources->maintenance_bindings,i),*sel=sf(binding,"selection");
        if(!spin(sf(binding,"plan_revision"),p->lifecycle))continue;
        yyjson_val *resource=find(p,"RevisionedResource",sf(sf(binding,"lifecycle_resource_revision"),"id"),false);
        if(!resource||!spin(sf(binding,"lifecycle_resource_revision"),resource)||!seq(sf(resource,"payload"),p->lifecycle))continue;
        yyjson_val *impact=factor(p,sf(sf(sel,"impact_revision"),"id")),*product=factor_product(p,impact),
            *quantity=find(p,"QuantityObservation",sf(sf(sel,"quantity_revision"),"id"),false),
            *mapping=find(p,"MappingDecision",sf(sf(sel,"mapping_revision"),"id"),false);
        if(!product||!spin(sf(sel,"product_revision"),product)||!quantity||!mapping){(void)bad(p,"MAINTENANCE_PHYSICAL_IDENTITY","maintenance_bindings","Binding needs the exact effective reviewed product, quantity and mapping");break;}
        (void)p->reviewed(p->owner,"QuantityObservation",quantity,"quantity_value");
        (void)p->reviewed(p->owner,"MappingDecision",mapping,"mapping");
        yyjson_doc *base=simut(p->c,root);BcJson projection={0};size_t checks=0;
        BcDeclaredMaintenanceLimits limits={p->c->checks<p->c->limits.max_reference_checks?p->c->limits.max_reference_checks-p->c->checks:0,
            p->c->limits.cancelled,p->c->limits.cancellation_context};
        if(p->c->status==BC_OK)p->c->status=bc_declared_maintenance_project(p->c->a,p->c->schemas,binding,yyjson_doc_get_root(base),&limits,&checks,&projection,p->c->error);
        if(checks>p->c->limits.max_reference_checks-p->c->checks)(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_REFERENCE_LIMIT","","Maintenance expansion exceeds the shared reference budget");
        else p->c->checks+=checks;
        yyjson_val *projected=yyjson_doc_get_root(projection.doc),*events=sf(projected,"events");
        for(size_t j=0;j<yyjson_arr_size(events)&&step(p->c);j++){
            yyjson_val *event=sc_at(p->c,events,j);bool exists=false;
            for(size_t k=0;k<yyjson_arr_size(sf(yyjson_doc_get_root(base),"lifecycle_events"))&&step(p->c);k++)if(seq(sf(sc_at(p->c,sf(yyjson_doc_get_root(base),"lifecycle_events"),k),"id"),sf(event,"id")))exists=true;
            if(!exists)(void)sapp(p->c,p->events,scopy(p->c,event));
        }
        if(p->c->status==BC_OK){
            if(yyjson_mut_arr_size(p->flows)>=p->c->limits.max_events)(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_EVENT_LIMIT","physical_flows","Maintenance flow exceeds its finite event budget");
            else (void)sapp(p->c,p->flows,scopy(p->c,sf(projected,"flow")));
            (void)sapp(p->c,p->selections,scopy(p->c,sf(projected,"selection")));
            (void)sapp(p->c,selected,scopy(p->c,binding));
        }
        bc_json_free(&projection);yyjson_doc_free(base);
    }
    yyjson_doc *base=simut(p->c,root),*bindings=simut(p->c,selected);size_t checks=0;
    BcDeclaredMaintenanceLimits limits={p->c->checks<p->c->limits.max_reference_checks?p->c->limits.max_reference_checks-p->c->checks:0,
        p->c->limits.cancelled,p->c->limits.cancellation_context};
    if(p->c->status==BC_OK)p->c->status=bc_declared_maintenance_gate_bundle(p->c->a,p->c->schemas,yyjson_doc_get_root(bindings),yyjson_doc_get_root(base),&limits,&checks,p->c->error);
    if(checks>p->c->limits.max_reference_checks-p->c->checks)(void)serr(p->c,BC_RESOURCE_LIMIT,"SCENARIO_REFERENCE_LIMIT","","Maintenance ownership exceeds the shared reference budget");
    else p->c->checks+=checks;
    yyjson_doc_free(base);yyjson_doc_free(bindings);return p->c->status;
}

BcStatus sc_base_physical_average(ScBasePhysical *p, yyjson_mut_val *root) {
    if (!p || !p->c || !p->sources || !root) return BC_INVALID_INPUT;
    yyjson_val *bindings = p->sources->average_bindings;
    for (size_t i = 0; i < yyjson_arr_size(bindings) && step(p->c); ++i) {
        yyjson_val *binding = sc_at(p->c, bindings, i), *selection = sf(binding, "selection");
        if (!spin(sf(selection, "lifecycle_plan_revision"), p->lifecycle)) continue;
        yyjson_val *material = find(p, "MaterialUseRevision", sf(sf(selection, "material_use_revision"), "id"), false);
        if (!material || average_binding(p, material) != binding) {
            if (p->c->status == BC_OK) (void)bad(p, "AVERAGE_SELECTED_SOURCE_CHANGED", "average_bindings", "The selected period source must match the effective material and lifecycle resource");
            break;
        }
        yyjson_val *quantity = find(p, "QuantityObservation", sf(sf(selection, "quantity_revision"), "id"), false);
        yyjson_val *mapping = find(p, "MappingDecision", sf(sf(selection, "mapping_revision"), "id"), false);
        yyjson_val *impact = factor(p, sf(sf(selection, "impact_revision"), "id"));
        if (!quantity || !mapping || !impact || !spin(sf(selection, "quantity_revision"), quantity) ||
            !spin(sf(selection, "mapping_revision"), mapping) || !spin(sf(selection, "impact_revision"), impact)) {
            (void)bad(p, "AVERAGE_SELECTED_SOURCE_CHANGED", "average_bindings", "An average binding cannot inject an unselected quantity, mapping or impact");
            break;
        }
        (void)p->reviewed(p->owner, "QuantityObservation", quantity, "quantity_value");
        (void)p->reviewed(p->owner, "MappingDecision", mapping, "mapping");
        (void)p->reviewed(p->owner, "ImpactObservation", impact, "impact_value");
        yyjson_doc *base = simut(p->c, root);
        BcJson projection = {0}; size_t checks = 0;
        BcAverageReplacementLimits limits = bc_average_replacement_limits();
        limits.max_reference_checks = p->c->checks < p->c->limits.max_reference_checks ? p->c->limits.max_reference_checks - p->c->checks : 0;
        limits.cancelled = p->c->limits.cancelled;
        limits.cancellation_context = p->c->limits.cancellation_context;
        if (p->c->status == BC_OK)
            p->c->status = bc_average_replacement_project(p->c->a, p->c->schemas, binding, yyjson_doc_get_root(base), &limits, &checks, &projection, p->c->error);
        if (checks > p->c->limits.max_reference_checks - p->c->checks)
            (void)serr(p->c, BC_RESOURCE_LIMIT, "SCENARIO_REFERENCE_LIMIT", "", "Average projection exceeds the shared reference budget");
        else p->c->checks += checks;
        yyjson_val *expected = sf(yyjson_doc_get_root(projection.doc), "selection");
        size_t owners = 0;
        for (size_t j = 0; j < yyjson_mut_arr_size(p->selections) && step(p->c); ++j) {
            yyjson_mut_val *actual = yyjson_mut_arr_get(p->selections, j);
            static const char *const keys[] = {"physical_flow_id", "event_id", "scope_id", "report_set_id"};
            bool match = true;
            for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); ++k) {
                const char *value = yyjson_mut_get_str(yyjson_mut_obj_get(actual, keys[k]));
                if (!value || strcmp(value, ss(sf(expected, keys[k])))) match = false;
            }
            if (!match) continue;
            ++owners;
            yyjson_mut_val *factors = yyjson_mut_obj_get(actual, "factor_observation_ids");
            bool present = false;
            for (size_t k = 0; k < yyjson_mut_arr_size(factors) && step(p->c); ++k) {
                const char *id = yyjson_mut_get_str(yyjson_mut_arr_get(factors, k));
                if (id && !strcmp(id, ss(sf(impact, "id")))) present = true;
            }
            if (!present) (void)sapp(p->c, factors, scopy(p->c, sf(impact, "id")));
        }
        if (p->c->status == BC_OK && owners != 1)
            (void)bad(p, "AVERAGE_SOURCE_PRODUCTION_SELECTION_REQUIRED", "factor_selections", "The period contribution must extend exactly one genuine initial-production selection");
        bc_json_free(&projection);
        yyjson_doc_free(base);
    }
    return p->c->status;
}

BcStatus sc_base_physical_expand(ScBasePhysical *p) {
    if(!p||!p->c||!p->sources||!p->reviewed)return BC_INVALID_INPUT;
    yyjson_doc *flows=simut(p->c,p->flows),*events=simut(p->c,p->events),*selections=simut(p->c,p->selections);
    yyjson_val *initials=yyjson_doc_get_root(flows);
    const char *const physical_definitions[]={"LifecycleEvent"},
        *const plan_definitions[]={"ServiceLife","LifecycleEvent","EndOfLifeRoute"};
    yyjson_val *physical_arrays[]={yyjson_doc_get_root(events)},
        *plan_arrays[]={sf(p->lifecycle,"service_lives"),sf(p->lifecycle,"events"),sf(p->lifecycle,"end_of_life_routes")};
    bool life_effects=yyjson_arr_size(plan_arrays[0])||yyjson_arr_size(plan_arrays[2]);
    for(size_t i=0;i<yyjson_arr_size(plan_arrays[1])&&step(p->c);i++)if(!sis(sf(sc_at(p->c,plan_arrays[1],i),"event_type"),"install"))life_effects=true;
    p->physical_index=rows_index(p,physical_definitions,physical_arrays,1);
    p->plan_index=(life_effects || average_enabled(p))?rows_index(p,plan_definitions,plan_arrays,3):NULL;
    for(size_t i=0;i<yyjson_arr_size(initials)&&step(p->c);i++){
        yyjson_val *initial=sc_at(p->c,initials,i),*e=NULL;if(!sis(sf(initial,"purpose"),"installed_product"))continue;
        /* Absent physical processes do not relax material/scope/product ownership. */
        (void)material_for_flow(p,initial);
        (void)scope_product(p,initial);
        e=physical_record(p,"LifecycleEvent",sf(initial,"event_id"));
        if(!e||!yyjson_is_str(sf(e,"new_instance_id")))(void)bad(p,"BASE_INITIAL_INSTANCE_MISSING","new_instance_id","Lifecycle source requires the actual installed instance identity");
        else if(life_effects || average_enabled(p))lifecycle(p,initial,e,yyjson_doc_get_root(selections));
    }
    sc_index_free(p->c->a,p->physical_index);p->physical_index=NULL;
    /* Cached array positions borrow their immutable document. Clear them before
     * releasing a phase snapshot, even if a later allocation reuses its address. */
    sc_arrays_free(p->c);
    yyjson_doc_free(flows);yyjson_doc_free(events);flows=simut(p->c,p->flows);events=simut(p->c,p->events);
    yyjson_doc *physical_selections=simut(p->c,p->selections);
    physical_arrays[0]=yyjson_doc_get_root(events);
    p->physical_index=rows_index(p,physical_definitions,physical_arrays,1);
    if (average_enabled(p) && loss_sources_present(p))
        (void)serr(p->c, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_SOURCE_PROCESS_UNSUPPORTED", "product_revisions", "The period-production model cannot silently omit an authored loss process");
    if (p->c->status == BC_OK) losses(p,yyjson_doc_get_root(flows),yyjson_doc_get_root(physical_selections));
    const char *const input_definitions[]={"BiogenicStockRecord","EnergyInput","TransportPlan","WaterInput"};
    for(size_t kind=0;kind<4&&p->c->status==BC_OK;kind++){
        ScRecordIndex *index=p->c->index;const char *definition=input_definitions[kind];
        size_t first=sc_index_lower(index->entries,index->count,definition,(BcStringView){"",0});
        for(size_t i=first;i<index->count&&!strcmp(index->entries[i].definition,definition)&&step(p->c);i++){
            yyjson_val *input=index->entries[i].value;
            if (average_enabled(p)) {
                (void)serr(p->c, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_SOURCE_PROCESS_UNSUPPORTED", definition, "The selected period-production capability does not model this additional process");
                break;
            }
            if(kind==0)stock(p,input);
            else if(kind==1||kind==3)annual(p,input,kind==3);
            else transport(p,input,yyjson_doc_get_root(flows),yyjson_doc_get_root(events));
        }
    }
    sc_index_free(p->c->a,p->physical_index);p->physical_index=NULL;
    sc_arrays_free(p->c);
    yyjson_doc_free(flows);yyjson_doc_free(events);yyjson_doc_free(selections);yyjson_doc_free(physical_selections);
    if(p->c->status==BC_OK&&!p->inspection_only&&yyjson_arr_size(sf(p->lifecycle,"process_overrides"))){
        flows=simut(p->c,p->flows);events=simut(p->c,p->events);selections=simut(p->c,p->selections);
        overrides(p,yyjson_doc_get_root(flows),yyjson_doc_get_root(events),yyjson_doc_get_root(selections));
        sc_arrays_free(p->c);
        yyjson_doc_free(flows);yyjson_doc_free(events);yyjson_doc_free(selections);
    }
    sc_index_free(p->c->a,p->plan_index);p->plan_index=NULL;
    return p->c->status;
}
