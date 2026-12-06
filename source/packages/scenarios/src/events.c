#include "internal.h"

typedef struct {
    yyjson_val *event;
    BcString time;
    bool automatic;
} Action;
typedef struct {
    Sc c;
    Action *actions;
    size_t count, capacity, total_rows;
    yyjson_mut_val *rows;
    BcStringView row_fraction;
    const char **row_predecessors;
    size_t row_predecessor_count;
} Expansion;
static int dec_cmp(Sc *c, BcStringView a, BcStringView b) {
    int sign = 0;
    if (c->status == BC_OK)
        c->status = bc_decimal_compare_numbers(a, b, &sign, c->error);
    return sign;
}
static BcStringView sv(const char *s) {
    return (BcStringView){s, strlen(s)};
}
static BcString value_copy(Sc *c, BcStringView s) {
    BcString out = {0};
    if (c->status == BC_OK)
        c->status = bc_decimal_normalize_number(c->a, s, &out, c->error);
    return out;
}
static BcString op(Sc *c, BcDecimalOperation kind, BcStringView a, BcStringView b) {
    BcString out = {0};
    uint32_t flags = 0;
    if (c->status == BC_OK)
        c->status = bc_decimal_calculate(c->a, kind, BC_DECIMAL_STRICT_V1, a, b, &out, &flags, c->error);
    return out;
}
static bool action_add(Expansion *x, yyjson_val *event, BcStringView time, bool automatic) {
    if (!step(&x->c))
        return false;
    if (x->count >= x->c.limits.max_events) {
        (void)serr(&x->c, BC_RESOURCE_LIMIT, "SCENARIO_EVENT_LIMIT", "events",
                   "Event expansion exceeds its event budget");
        return false;
    }
    if (x->count == x->capacity) {
        size_t n = x->capacity ? x->capacity * 2 : 8, bytes = 0;
        if (!bc_size_multiply(n, sizeof(*x->actions), &bytes)) {
            (void)serr(&x->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "events", "Event count overflow");
            return false;
        }
        void *p = bc_resize(x->c.a, x->actions, x->capacity * sizeof(*x->actions), bytes);
        if (!p) {
            soom(&x->c);
            return false;
        }
        x->actions = p;
        x->capacity = n;
    }
    BcString t = value_copy(&x->c, time);
    if (x->c.status != BC_OK)
        return false;
    x->actions[x->count++] = (Action){event, t, automatic};
    return true;
}
static yyjson_mut_val *key(Expansion *x, const char *kind, yyjson_val *equipment, yyjson_val *event,
                           const char *time, const char *instance) {
    yyjson_mut_val *k = sarr(&x->c);
    (void)sapp(&x->c, k, sstr(&x->c, "building-carbon:physical-source:v1"));
    (void)sapp(&x->c, k, sstr(&x->c, kind));
    (void)sapp(&x->c, k, scopy(&x->c, sf(equipment, "id")));
    (void)sapp(&x->c, k, scopy(&x->c, event ? sf(event, "id") : NULL));
    (void)sapp(&x->c, k, sstr(&x->c, time));
    (void)sapp(&x->c, k, instance ? sstr(&x->c, instance) : scopy(&x->c, NULL));
    return k;
}
static void instance_id(Expansion *x, yyjson_val *equipment, yyjson_val *event, const char *time,
                        char out[37]) {
    (void)sc_uuid(&x->c, key(x, "instance", equipment, event, time, NULL), out);
}
static void row(Expansion *x, yyjson_val *equipment, yyjson_val *event, const char *type, const char *time,
                unsigned phase, const char *instance, const char *previous, bool terminal) {
    if (x->c.status != BC_OK)
        return;
    if (x->total_rows >= x->c.limits.max_events) {
        (void)serr(&x->c, BC_RESOURCE_LIMIT, "SCENARIO_EVENT_LIMIT", "physical_sources",
                   "Physical source expansion exceeds its event budget");
        return;
    }
    ++x->total_rows;
    char id[37], physical[37];
    (void)sc_uuid(&x->c, key(x, type, equipment, event, time, instance), id);
    (void)sc_uuid(&x->c, key(x, "physical-effect", equipment, event, time, instance), physical);
    yyjson_mut_val *r = sobj(&x->c);
    (void)sput(&x->c, r, "event_id", sstr(&x->c, id));
    (void)sput(&x->c, r, "physical_flow_id", sstr(&x->c, physical));
    (void)sput(&x->c, r, "physical_instance_id", sstr(&x->c, instance));
    (void)sput(&x->c, r, "previous_instance_id", previous ? sstr(&x->c, previous) : scopy(&x->c, NULL));
    (void)sput(&x->c, r, "equipment_id", scopy(&x->c, sf(equipment, "id")));
    (void)sput(&x->c, r, "physical_scope_id", scopy(&x->c, sf(equipment, "physical_scope_id")));
    (void)sput(&x->c, r, "event_type", sstr(&x->c, type));
    (void)sput(&x->c, r, "time_years", sstr(&x->c, time));
    char digits[16];
    (void)snprintf(digits, sizeof(digits), "%u", phase);
    (void)sput(&x->c, r, "phase_rank", yyjson_mut_rawcpy(x->c.doc, digits));
    (void)sput(&x->c, r, "terminal", terminal ? yyjson_mut_true(x->c.doc) : yyjson_mut_false(x->c.doc));
    yyjson_mut_val *count=scopy(&x->c,sf(equipment,"count"));
    if(x->row_fraction.data&&dec_cmp(&x->c,x->row_fraction,sv("1"))!=0){
        yyjson_val *source_count=sf(equipment,"count");
        BcString scaled=op(&x->c,BC_DECIMAL_MULTIPLY,bc_json_number(source_count),x->row_fraction);
        count=scaled.data?sstr(&x->c,scaled.data):NULL;bc_string_free(&scaled);
        (void)sput(&x->c,r,"applied_fraction",yyjson_mut_strncpy(x->c.doc,x->row_fraction.data,x->row_fraction.len));
    }
    (void)sput(&x->c, r, "count", count);
    if(x->row_predecessor_count>1){
        yyjson_mut_val *predecessors=sarr(&x->c);
        for(size_t i=0;i<x->row_predecessor_count&&step(&x->c);i++)(void)sapp(&x->c,predecessors,sstr(&x->c,x->row_predecessors[i]));
        (void)sput(&x->c,r,"source_instance_ids",predecessors);
    }
    (void)sput(&x->c, r, "product_ref", scopy(&x->c, sf(equipment, "product_ref")));
    (void)sput(&x->c, r, "impact_refs", scopy(&x->c, sf(equipment, "impact_refs")));
    (void)sput(&x->c, r, "source_event_ref", event ? scopy(&x->c, sf(event, "id")) : scopy(&x->c, NULL));
    (void)sput(&x->c, r, "reporting_module", scopy(&x->c, event ? sf(event, "reporting_module") : NULL));
    char equipment_hash[65], event_hash[65];
    if (x->c.status == BC_OK)
        x->c.status = bc_canonical_digest(x->c.a, BC_CANONICAL_WHOLE_LIFE, equipment, "record",
                                          equipment_hash, x->c.error);
    if (x->c.status == BC_OK)
        (void)sput(&x->c, r, "source_equipment_hash", sstr(&x->c, equipment_hash));
    if (event && x->c.status == BC_OK)
        x->c.status =
            bc_canonical_digest(x->c.a, BC_CANONICAL_WHOLE_LIFE, event, "record", event_hash, x->c.error);
    (void)sput(&x->c, r, "source_event_hash", event ? sstr(&x->c, event_hash) : scopy(&x->c, NULL));
    static const char *const carried[] = {"incoming_products",       "outgoing_flow_refs",
                                          "consumable_product_refs", "activity_factor_refs",
                                          "post_event_dependencies", "aggregation_ref"};
    for (size_t i = 0; i < sizeof(carried) / sizeof(*carried); ++i)
        (void)sput(&x->c, r, carried[i], scopy(&x->c, event ? sf(event, carried[i]) : NULL));
    (void)sput(&x->c, r, "equipment_evidence_refs", scopy(&x->c, sf(equipment, "evidence_refs")));
    (void)sput(&x->c, r, "event_evidence_refs", scopy(&x->c, event ? sf(event, "evidence_refs") : NULL));
    (void)sput(&x->c, r, "requires_process_closure", yyjson_mut_true(x->c.doc));
    (void)sapp(&x->c, x->rows, r);
}
static bool known_years(Sc *c, yyjson_val *q) {
    if (!q || !sis(sf(q, "state"), "known") || !sis(sf(q, "unit_id"), "yr") ||
        !sis(sf(q, "quantity_kind"), "time")) {
        (void)serr(c, BC_INVALID_INPUT, "SERVICE_LIFE_NOT_KNOWN_YEARS", "service_life",
                   "Automatic service life must be a known positive number of years");
        return false;
    }
    if (dec_cmp(c, bc_json_string(sf(q, "value")), sv("0")) <= 0)
        (void)serr(c, BC_INVALID_INPUT, "SERVICE_LIFE_NOT_POSITIVE", "service_life",
                   "Automatic service life must be positive");
    return c->status == BC_OK;
}
static void automatic(Expansion *x, yyjson_val *eq, yyjson_val *event, BcStringView period) {
    yyjson_val *schedule = sf(event, "schedule"), *life = sf(schedule, "service_life"),
               *eq_life = sf(eq, "service_life"), *initial = sf(schedule, "initial_condition"),
               *installation = sf(eq, "installation_state");
    if (!sis(sf(event, "event_type"), "replace") ||
        !sis(sf(schedule, "boundary_rule_id"), "discrete_initial_remaining_then_successor_rsl_v1")) {
        (void)serr(&x->c, BC_CAPABILITY_UNAVAILABLE, "AUTOMATIC_EVENT_RULE_UNSUPPORTED", "schedule",
                   "Only the pinned discrete replacement strategy is supported");
        return;
    }
    if (!known_years(&x->c, life) || !known_years(&x->c, eq_life))
        return;
    BcStringView rsl = bc_json_string(sf(life, "value"));
    if (dec_cmp(&x->c, rsl, bc_json_string(sf(eq_life, "value"))) != 0) {
        (void)serr(&x->c, BC_INVALID_INPUT, "SERVICE_LIFE_CONFLICT", "schedule",
                   "Event and physical equipment must agree on the successor service life");
        return;
    }
    BcString first = {0};
    if (sis(sf(initial, "kind"), "new")) {
        if (!sis(sf(installation, "kind"), "new")) {
            (void)serr(&x->c, BC_INVALID_INPUT, "INITIAL_CONDITION_CONFLICT", "initial_condition",
                       "New schedule cannot replace a retained initial condition");
            return;
        }
        first = op(&x->c, BC_DECIMAL_ADD, bc_json_string(sf(installation, "installed_at_years")), rsl);
    } else {
        if (!sis(sf(installation, "kind"), "retained")) {
            (void)serr(&x->c, BC_INVALID_INPUT, "INITIAL_CONDITION_CONFLICT", "initial_condition",
                       "Retained schedule requires retained equipment");
            return;
        }
        BcString remaining =
            op(&x->c, BC_DECIMAL_SUBTRACT, rsl, bc_json_string(sf(installation, "age_years")));
        if (sis(sf(initial, "kind"), "retained_age")) {
            if (dec_cmp(&x->c, bc_json_string(sf(initial, "age_years")),
                        bc_json_string(sf(installation, "age_years"))) != 0)
                (void)serr(&x->c, BC_INVALID_INPUT, "INITIAL_AGE_CONFLICT", "initial_condition",
                           "Schedule age and retained equipment age differ");
            first = value_copy(&x->c, (BcStringView){remaining.data, remaining.len});
        } else if (sis(sf(initial, "kind"), "remaining_life")) {
            yyjson_val *q = sf(initial, "remaining_life");
            if (known_years(&x->c, q))
                first = value_copy(&x->c, bc_json_string(sf(q, "value")));
        }
        yyjson_val *explicit_remaining = sf(installation, "remaining_life");
        if (!yyjson_is_null(explicit_remaining) && known_years(&x->c, explicit_remaining) &&
            dec_cmp(&x->c, bc_json_string(sf(explicit_remaining, "value")),
                    (BcStringView){remaining.data, remaining.len}) != 0)
            (void)serr(&x->c, BC_INVALID_INPUT, "REMAINING_LIFE_CONFLICT", "installation_state",
                       "Explicit remaining life conflicts with service life minus age");
        if (first.data && dec_cmp(&x->c, (BcStringView){first.data, first.len},
                                  (BcStringView){remaining.data, remaining.len}) != 0)
            (void)serr(&x->c, BC_INVALID_INPUT, "REMAINING_LIFE_CONFLICT", "initial_condition",
                       "Schedule remaining life conflicts with service life minus age");
        bc_string_free(&remaining);
    }
    if (x->c.status == BC_OK &&
        (!first.data || dec_cmp(&x->c, (BcStringView){first.data, first.len}, sv("0")) <= 0))
        (void)serr(
            &x->c, BC_INVALID_INPUT, "START_INTERVENTION_REQUIRED", "initial_condition",
            "Expired retained equipment requires an explicit start intervention or extension decision");
    /* time_years is the template's first actual event. Its disagreement is a
     * stale template, never an instruction to move a physically derived time. */
    if (first.data &&
        dec_cmp(&x->c, (BcStringView){first.data, first.len}, bc_json_string(sf(event, "time_years"))) != 0)
        (void)serr(&x->c, BC_INVALID_INPUT, "AUTOMATIC_FIRST_EVENT_MISMATCH", "time_years",
                   "Template first event does not match its initial remaining life");
    while (first.data && step(&x->c) && dec_cmp(&x->c, (BcStringView){first.data, first.len}, period) < 0) {
        if (!action_add(x, event, (BcStringView){first.data, first.len}, true))
            break;
        BcString next = op(&x->c, BC_DECIMAL_ADD, (BcStringView){first.data, first.len}, rsl);
        if (next.data &&
            dec_cmp(&x->c, (BcStringView){next.data, next.len}, (BcStringView){first.data, first.len}) <= 0)
            (void)serr(&x->c, BC_RESOURCE_LIMIT, "SCHEDULE_NO_NUMERIC_PROGRESS", "schedule",
                       "Replacement period is smaller than the decimal context can advance");
        bc_string_free(&first);
        first = next;
    }
    bc_string_free(&first);
}
static void sort_actions(Expansion *x) {
    for (size_t i = 1; i < x->count && step(&x->c); ++i) {
        Action v = x->actions[i];
        size_t j = i;
        while (j && step(&x->c) &&
               dec_cmp(&x->c, (BcStringView){x->actions[j - 1].time.data, x->actions[j - 1].time.len},
                       (BcStringView){v.time.data, v.time.len}) > 0) {
            x->actions[j] = x->actions[j - 1];
            --j;
        }
        x->actions[j] = v;
    }
    for (size_t i = 1; i < x->count; ++i)
        if (dec_cmp(&x->c, (BcStringView){x->actions[i - 1].time.data, x->actions[i - 1].time.len},
                    (BcStringView){x->actions[i].time.data, x->actions[i].time.len}) == 0)
            (void)serr(&x->c, BC_INVALID_INPUT, "COINCIDENT_EVENT_CONFLICT", "events",
                       "Coincident interventions require an explicit reviewed precedence decision");
}
static yyjson_val *find_event(Expansion *x, yyjson_val *events, yyjson_val *ref) {
    yyjson_val *found = NULL;
    for (size_t i = 0; i < yyjson_arr_size(events) && step(&x->c); ++i) {
        yyjson_val *e = yyjson_arr_get(events, i);
        if (seq(sf(e, "id"), sf(ref, "id"))) {
            if (found)
                (void)serr(&x->c, BC_INVALID_INPUT, "DUPLICATE_EVENT_ID", "events",
                           "Lifecycle event identities must be unique");
            found = e;
        }
    }
    if (!found)
        (void)serr(&x->c, BC_INVALID_INPUT, "LIFECYCLE_EVENT_MISSING", "maintenance_event_refs",
                   "Equipment schedule refers to an absent event");
    return found;
}
typedef struct { char id[37];BcString fraction; } EventCohort;
static void incoming_count(Expansion *x,yyjson_val *equipment,yyjson_val *event,BcStringView fraction) {
    yyjson_val *rows=sf(event,"incoming_products");if(!yyjson_arr_size(rows))return;
    yyjson_val *count=sf(equipment,"count");
    BcString expected=op(&x->c,BC_DECIMAL_MULTIPLY,bc_json_number(count),fraction),sum=value_copy(&x->c,sv("0"));
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(&x->c);i++){
        yyjson_val *q=sf(yyjson_arr_get(rows,i),"quantity");
        if(!sis(sf(q,"state"),"known")||!sis(sf(q,"unit_id"),"item")||!sis(sf(q,"quantity_kind"),"count"))
            (void)serr(&x->c,BC_INVALID_INPUT,"EVENT_INCOMING_COUNT_BASIS","incoming_products","Incoming source products must use the exact known count basis; no unit or missing-value guess");
        BcString next=op(&x->c,BC_DECIMAL_ADD,(BcStringView){sum.data,sum.len},bc_json_string(sf(q,"value")));bc_string_free(&sum);sum=next;
    }
    if(dec_cmp(&x->c,(BcStringView){expected.data,expected.len},(BcStringView){sum.data,sum.len})!=0)
        (void)serr(&x->c,BC_INVALID_INPUT,"EVENT_INCOMING_COUNT_MISMATCH","incoming_products","Incoming absolute counts must equal the affected source fraction exactly; they are never scaled twice");
    bc_string_free(&expected);bc_string_free(&sum);
}
static void apply_actions(Expansion *x,yyjson_val *equipment,BcStringView period) {
    size_t capacity=x->c.limits.max_events+1,bytes=0;
    if(capacity<=x->c.limits.max_events||!bc_size_multiply(capacity,sizeof(EventCohort),&bytes)){
        (void)serr(&x->c,BC_RESOURCE_LIMIT,"SCENARIO_SIZE_OVERFLOW","events","Physical cohort partition size overflow");return;
    }
    EventCohort *cohorts=bc_alloc(x->c.a,bytes);const char **predecessors=bc_alloc(x->c.a,capacity*sizeof(*predecessors));
    if(!cohorts||!predecessors){bc_free(x->c.a,cohorts);bc_free(x->c.a,predecessors);soom(&x->c);return;}
    memset(cohorts,0,bytes);size_t count=1;yyjson_val *installation=sf(equipment,"installation_state");
    const char *start=sis(sf(installation,"kind"),"new")?ss(sf(installation,"installed_at_years")):"0";
    if(dec_cmp(&x->c,sv(start),period)>=0)
        (void)serr(&x->c,BC_INVALID_INPUT,"INITIAL_INSTALL_OUTSIDE_PERIOD","installed_at_years","Actual initial installation must precede the reference-period endpoint");
    instance_id(x,equipment,NULL,start,cohorts[0].id);cohorts[0].fraction=value_copy(&x->c,sv("1"));
    if(x->c.status==BC_OK)row(x,equipment,NULL,sis(sf(installation,"kind"),"new")?"install":"retained",start,sis(sf(installation,"kind"),"new")?30u:40u,cohorts[0].id,NULL,false);
    for(size_t i=0;i<x->count&&step(&x->c);i++){
        Action *a=&x->actions[i];yyjson_val *event=a->event;BcStringView fraction=bc_json_string(sf(event,"affected_fraction"));
        if(dec_cmp(&x->c,(BcStringView){a->time.data,a->time.len},sv(start))<0)
            (void)serr(&x->c,BC_INVALID_INPUT,"EVENT_BEFORE_INITIAL_INSTALL","time_years","A physical item cannot receive an intervention before its explicit installation");
        size_t active=0,target=count;BcString stock=value_copy(&x->c,sv("0"));
        for(size_t j=0;j<count&&step(&x->c);j++)if(dec_cmp(&x->c,(BcStringView){cohorts[j].fraction.data,cohorts[j].fraction.len},sv("0"))>0){
            predecessors[active++]=cohorts[j].id;target=j;
            BcString next=op(&x->c,BC_DECIMAL_ADD,(BcStringView){stock.data,stock.len},(BcStringView){cohorts[j].fraction.data,cohorts[j].fraction.len});bc_string_free(&stock);stock=next;
        }
        bool partial=dec_cmp(&x->c,fraction,sv("1"))!=0;
        if(!active)(void)serr(&x->c,BC_INVALID_INPUT,"EVENT_AFTER_REMOVAL","events","A removed physical instance cannot receive a later intervention");
        else if(partial&&active!=1)(void)serr(&x->c,BC_CAPABILITY_UNAVAILABLE,"FRACTIONAL_SOURCE_PARTITION_REQUIRED","affected_fraction","A further partial intervention needs an explicit source cohort; the frozen Equipment ref cannot choose between different surviving generations");
        if(dec_cmp(&x->c,fraction,sv("0"))<=0||dec_cmp(&x->c,fraction,(BcStringView){stock.data,stock.len})>0)
            (void)serr(&x->c,BC_INVALID_INPUT,"EVENT_FRACTION_STOCK_MISMATCH","affected_fraction","Affected fraction is relative to the exact pinned equipment count and cannot exceed remaining source stock");
        bool replace=sis(sf(event,"event_type"),"replace")||sis(sf(event,"event_type"),"refurbish"),remove=sis(sf(event,"event_type"),"remove");
        x->row_predecessors=predecessors;x->row_predecessor_count=active;
        if(replace||remove){
            incoming_count(x,equipment,event,fraction);
            for(size_t j=0;j<count&&step(&x->c);j++)if(dec_cmp(&x->c,(BcStringView){cohorts[j].fraction.data,cohorts[j].fraction.len},sv("0"))>0&&(!partial||j==target)){
                BcStringView affected=partial?fraction:(BcStringView){cohorts[j].fraction.data,cohorts[j].fraction.len};x->row_fraction=affected;
                row(x,equipment,event,"remove",a->time.data,20,cohorts[j].id,NULL,remove&&dec_cmp(&x->c,(BcStringView){a->time.data,a->time.len},period)==0);
                BcString remainder=op(&x->c,BC_DECIMAL_SUBTRACT,(BcStringView){cohorts[j].fraction.data,cohorts[j].fraction.len},affected);bc_string_free(&cohorts[j].fraction);cohorts[j].fraction=remainder;
            }
            if(replace&&x->c.status==BC_OK){
                if(count>=capacity)(void)serr(&x->c,BC_RESOURCE_LIMIT,"SCENARIO_EVENT_LIMIT","events","Physical source cohorts exceed the event budget");
                else{
                    EventCohort *successor=&cohorts[count];instance_id(x,equipment,event,a->time.data,successor->id);successor->fraction=value_copy(&x->c,fraction);x->row_fraction=fraction;
                    const char *previous=active==1?predecessors[0]:NULL;
                    row(x,equipment,event,"install",a->time.data,30,successor->id,previous,false);row(x,equipment,event,"switch",a->time.data,40,successor->id,previous,false);row(x,equipment,event,"balance",a->time.data,90,successor->id,previous,false);count++;
                }
            }
        }else if(sis(sf(event,"event_type"),"maintain")||sis(sf(event,"event_type"),"repair")){
            for(size_t j=0;j<count&&step(&x->c);j++)if(dec_cmp(&x->c,(BcStringView){cohorts[j].fraction.data,cohorts[j].fraction.len},sv("0"))>0&&(!partial||j==target)){
                x->row_fraction=partial?fraction:(BcStringView){cohorts[j].fraction.data,cohorts[j].fraction.len};row(x,equipment,event,ss(sf(event,"event_type")),a->time.data,50,cohorts[j].id,NULL,false);
            }
        }else (void)serr(&x->c,BC_CAPABILITY_UNAVAILABLE,"EVENT_PROCESS_CLOSURE_UNSUPPORTED","event_type","This event requires a separate physical process closure");
        x->row_fraction=(BcStringView){0};x->row_predecessor_count=0;bc_string_free(&stock);
    }
    if(x->c.status==BC_OK){BcString time=value_copy(&x->c,period);
        for(size_t i=0;i<count&&step(&x->c);i++)if(dec_cmp(&x->c,(BcStringView){cohorts[i].fraction.data,cohorts[i].fraction.len},sv("0"))>0){x->row_fraction=(BcStringView){cohorts[i].fraction.data,cohorts[i].fraction.len};row(x,equipment,NULL,"remove",time.data,20,cohorts[i].id,NULL,true);}
        x->row_fraction=(BcStringView){0};bc_string_free(&time);
    }
    for(size_t i=0;i<count;i++)bc_string_free(&cohorts[i].fraction);
    x->row_predecessors=NULL;x->row_predecessor_count=0;bc_free(x->c.a,predecessors);bc_free(x->c.a,cohorts);
}
static void expand_equipment(Expansion *x, yyjson_val *eq, yyjson_val *events, BcStringView period) {
    if (schema(&x->c, "whole_life", "EquipmentInstance", eq) != BC_OK)
        return;
    if (!sis(sf(eq, "review_state"), "accepted")) {
        (void)serr(&x->c, BC_INVALID_INPUT, "EQUIPMENT_NOT_REVIEWED", "equipment",
                   "Physical schedule requires accepted equipment inputs");
        return;
    }
    yyjson_val *refs = sf(eq, "maintenance_event_refs");
    for (size_t i = 0; i < yyjson_arr_size(refs) && step(&x->c); ++i) {
        yyjson_val *e = find_event(x, events, yyjson_arr_get(refs, i));
        if (!e || schema(&x->c, "whole_life", "LifecycleEventExtension", e) != BC_OK)
            continue;
        if (!sis(sf(e, "review_state"), "accepted") ||
            !sis(sf(sf(e, "physical_item_ref"), "definition"), "EquipmentInstance") ||
            !seq(sf(sf(e, "physical_item_ref"), "id"), sf(eq, "id"))) {
            (void)serr(&x->c, BC_INVALID_INPUT, "EVENT_EQUIPMENT_MISMATCH", "physical_item_ref",
                       "Accepted lifecycle event must target this exact equipment");
            break;
        }
        if(sis(sf(sf(e,"schedule"),"kind"),"automatic_rsl")&&!sis(sf(e,"affected_fraction"),"1")){
            (void)serr(&x->c,BC_CAPABILITY_UNAVAILABLE,"FRACTIONAL_AUTOMATIC_SOURCE_PARTITION_REQUIRED","affected_fraction","A partial automatic lifetime needs its own explicitly partitioned equipment source");break;
        }
        if (sis(sf(sf(e, "schedule"), "kind"), "automatic_rsl"))
            automatic(x, eq, e, period);
        else {
            BcStringView t = bc_json_string(sf(e, "time_years"));
            int endpoint = dec_cmp(&x->c, t, period);
            if (endpoint > 0 || (endpoint == 0 && sis(sf(e, "event_type"), "replace")))
                (void)serr(&x->c, BC_INVALID_INPUT, "LIFECYCLE_EVENT_OUTSIDE_PERIOD", "time_years",
                           "New replacement is not permitted at the terminal endpoint");
            else
                (void)action_add(x, e, t, false);
        }
    }
    sort_actions(x);
    if (x->c.status != BC_OK)
        return;
    apply_actions(x,eq,period);
}
static int row_order(Sc *c, yyjson_val *a, yyjson_val *b) {
    int time = dec_cmp(c, bc_json_string(sf(a, "time_years")), bc_json_string(sf(b, "time_years")));
    if (time)
        return time;
    BcStringView av = bc_json_number(sf(a, "phase_rank")), bv = bc_json_number(sf(b, "phase_rank"));
    if (av.len != bv.len)
        return av.len > bv.len ? 1 : -1;
    int phase = memcmp(av.data, bv.data, av.len);
    if (phase)
        return phase;
    int instance = strcmp(ss(sf(a, "physical_instance_id")), ss(sf(b, "physical_instance_id")));
    return instance ? instance : strcmp(ss(sf(a, "event_id")), ss(sf(b, "event_id")));
}
BcStatus bc_scenario_expand_events(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *equipment,
                                   yyjson_val *events, BcStringView period, const BcScenarioLimits *limits,
                                   BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !out || !yyjson_is_arr(equipment) || !yyjson_is_arr(events) || !period.data ||
        period.len > 1024)
        return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "",
                        "Physical source expansion requires exact equipment, events and reference period");
    Expansion x = {
        .c = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_scenario_limits()}};
    if (yyjson_arr_size(equipment) > x.c.limits.max_records ||
        yyjson_arr_size(events) > x.c.limits.max_events)
        return bc_error(error, BC_RESOURCE_LIMIT, "SCENARIO_EVENT_LIMIT", "",
                        "Physical source input exceeds its record budget");
    if (dec_cmp(&x.c, period, sv("0")) <= 0)
        (void)serr(&x.c, BC_INVALID_INPUT, "REFERENCE_PERIOD_INVALID", "reference_period",
                   "Reference period must be a positive finite decimal");
    if (!sdoc(&x.c))
        return x.c.status;
    x.rows = sarr(&x.c);
    for (size_t i = 0; i < yyjson_arr_size(equipment) && step(&x.c); ++i) {
        for (size_t j = 0; j < i; ++j)
            if (seq(sf(yyjson_arr_get(equipment, i), "id"), sf(yyjson_arr_get(equipment, j), "id")))
                (void)serr(&x.c, BC_INVALID_INPUT, "DUPLICATE_EQUIPMENT_ID", "equipment",
                           "Physical equipment identities must be unique");
        expand_equipment(&x, yyjson_arr_get(equipment, i), events, period);
        for (size_t j = 0; j < x.count; ++j)
            bc_string_free(&x.actions[j].time);
        x.count = 0;
    }
    /* Every provided schedule belongs to an explicitly selected physical item. */
    for (size_t i = 0; i < yyjson_arr_size(events) && step(&x.c); ++i) {
        yyjson_val *e = yyjson_arr_get(events, i);
        bool used = false;
        for (size_t j = 0; j < yyjson_arr_size(equipment); ++j) {
            yyjson_val *refs = sf(yyjson_arr_get(equipment, j), "maintenance_event_refs");
            for (size_t k = 0; k < yyjson_arr_size(refs); ++k)
                if (seq(sf(yyjson_arr_get(refs, k), "id"), sf(e, "id")))
                    used = true;
        }
        if (!used)
            (void)serr(&x.c, BC_INVALID_INPUT, "UNOWNED_LIFECYCLE_EVENT", "events",
                       "Provided event is not in a selected equipment schedule");
    }
    yyjson_doc *d = simut(&x.c, x.rows);
    yyjson_mut_val *root = sobj(&x.c);
    if (d) {
        yyjson_val *rows = yyjson_doc_get_root(d);
        size_t n = yyjson_arr_size(rows);
        yyjson_val **ordered = bc_alloc(a, n ? n * sizeof(*ordered) : 1);
        if (!ordered)
            soom(&x.c);
        else {
            for (size_t i = 0; i < n; ++i)
                ordered[i] = yyjson_arr_get(rows, i);
            for (size_t i = 1; i < n && step(&x.c); ++i) {
                yyjson_val *v = ordered[i];
                size_t j = i;
                while (j && step(&x.c) && row_order(&x.c, ordered[j - 1], v) > 0) {
                    ordered[j] = ordered[j - 1];
                    --j;
                }
                ordered[j] = v;
            }
            yyjson_mut_val *sorted = sarr(&x.c);
            for (size_t i = 0; i < n; ++i)
                (void)sapp(&x.c, sorted, scopy(&x.c, ordered[i]));
            (void)sput(&x.c, root, "sources", sorted);
            bc_free(a, ordered);
        }
        yyjson_doc_free(d);
    }
    (void)sput(&x.c, root, "strategy_id", sstr(&x.c, "discrete_initial_remaining_then_successor_rsl_v1"));
    (void)sput(&x.c, root, "profile_completeness", sstr(&x.c, "partial"));
    BcString normalized_period = value_copy(&x.c, period);
    (void)sput(&x.c, root, "reference_period_years", sstr(&x.c, normalized_period.data));
    bc_string_free(&normalized_period);
    (void)sseal(&x.c, root, BC_CANONICAL_JSON, "record", "content_hash");
    bc_free(a, x.actions);
    return sfinish(&x.c, root, out);
}
