#include "service_context.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    char value[65];
} Fact;
typedef struct {
    Fact *values;
    size_t count, capacity;
} Facts;
typedef struct {
    BcStringView id;
    yyjson_val *value;
} Coverage;
typedef struct {
    const char *definition, *id;
    yyjson_val *value;
    size_t visited;
    bool prepared, has_service;
    const char *purpose;
    char nature[65], requirements[65];
    Coverage *coverage;
    size_t coverage_count;
    bool coverage_indexed;
} Entity;
typedef struct {
    const char *key;
    Entity *energy;
} Selected;
typedef struct {
    const char *physical, *zone;
} Physical;
typedef struct {
    BcAllocator *allocator;
    const BcCalculationLimits *limits;
    BcError *error;
    BcStatus status;
    size_t *checks, generation;
    Entity *entities;
    size_t count;
} Context;
typedef struct {
    Context *context;
    yyjson_val *coverage;
    Facts zones, ownership;
    Physical *physical;
    size_t count, capacity;
    bool has_service;
    const char *building_id;
} Projection;
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(get(v, key));
    return s ? s : "";
}
static bool is(yyjson_val *v, const char *s) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(s) && !memcmp(yyjson_get_str(v), s, strlen(s));
}
static bool present(yyjson_val *v) {
    return v && !yyjson_is_null(v);
}
static BcStatus fail(Context *c, BcStatus status, const char *code) {
    if (c->status == BC_OK)
        c->status = bc_error(c->error, status, code, "",
                             "Captured operational service contexts cannot establish an equivalent comparison");
    return c->status;
}
static bool step(Context *c) {
    if (c->status != BC_OK)
        return false;
    if (c->limits->cancelled && c->limits->cancelled(c->limits->cancellation_context)) {
        (void)fail(c, BC_CANCELLED, "COMPARISON_CANCELLED");
        return false;
    }
    if (*c->checks >= c->limits->max_reference_checks) {
        (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_REFERENCE_LIMIT");
        return false;
    }
    (*c->checks)++;
    return true;
}
static void *allocate(Context *c, size_t count, size_t size) {
    size_t bytes = 0;
    if (!bc_size_multiply(count, size, &bytes)) {
        (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_SIZE_OVERFLOW");
        return NULL;
    }
    void *p = c->status == BC_OK ? bc_alloc(c->allocator, bytes ? bytes : 1) : NULL;
    if (!p && c->status == BC_OK)
        (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    return p;
}
static yyjson_mut_doc *document(Context *c) {
    yyjson_alc alc = {c->allocator->allocate, c->allocator->resize, c->allocator->release,
                      c->allocator->context};
    yyjson_mut_doc *d = c->status == BC_OK ? yyjson_mut_doc_new(&alc) : NULL;
    if (!d && c->status == BC_OK)
        (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    return d;
}
static bool added(Context *c, bool ok) {
    if (!ok)
        (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    return ok && c->status == BC_OK;
}
static bool put(Context *c, yyjson_mut_doc *d, yyjson_mut_val *object, const char *key,
                 yyjson_mut_val *value) {
    if (c->status != BC_OK)
        return false;
    return added(c, value && yyjson_mut_obj_add_val(d, object, key, value));
}
static BcStatus digest(Context *c, yyjson_mut_val *value, char hash[65]) {
    yyjson_alc alc = {c->allocator->allocate, c->allocator->resize, c->allocator->release,
                      c->allocator->context};
    yyjson_doc *frozen = c->status == BC_OK && value ? yyjson_mut_val_imut_copy(value, &alc) : NULL;
    if (c->status == BC_OK && !frozen)
        (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    BcString encoded = {0};
    if (c->status == BC_OK)
        c->status = bc_canonical_encode_ex(c->allocator, BC_CANONICAL_JSON,
                                            yyjson_doc_get_root(frozen), "",
                                            BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &encoded, c->error);
    if (c->status == BC_OK)
        c->status = bc_sha256(encoded.data, encoded.len, hash, c->error);
    bc_string_free(&encoded);
    yyjson_doc_free(frozen);
    return c->status;
}
static int fact_order(const void *a, const void *b) {
    return strcmp(((const Fact *)a)->value, ((const Fact *)b)->value);
}
static void fact(Context *c, Facts *facts, const char hash[65]) {
    if (!step(c))
        return;
    if (facts->count == facts->capacity) {
        size_t capacity = facts->capacity ? facts->capacity * 2 : 8;
        if (capacity < facts->capacity) {
            (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_SIZE_OVERFLOW");
            return;
        }
        Fact *next = allocate(c, capacity, sizeof(*next));
        if (!next)
            return;
        if (facts->count)
            memcpy(next, facts->values, facts->count * sizeof(*next));
        bc_free(c->allocator, facts->values);
        facts->values = next;
        facts->capacity = capacity;
    }
    memcpy(facts->values[facts->count++].value, hash, 65);
}
static yyjson_mut_val *fact_array(Context *c, yyjson_mut_doc *d, Facts *facts) {
    yyjson_mut_val *array = yyjson_mut_arr(d);
    if (!added(c, array != NULL))
        return NULL;
    if (facts->count > 1)
        qsort(facts->values, facts->count, sizeof(*facts->values), fact_order);
    for (size_t i = 0; i < facts->count && step(c); i++)
        if (!i || strcmp(facts->values[i].value, facts->values[i - 1].value))
            (void)added(c, yyjson_mut_arr_add_strcpy(d, array, facts->values[i].value));
    return array;
}
static bool metadata(const char *key) {
    static const char *const fields[] = {"id", "evidence_refs", "evidence_ids", "raw_value",
                                         "review_state", "created_at", "created_by", "content_hash",
                                         "requirement_id", "reason"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        if (!strcmp(key, fields[i]))
            return true;
    return false;
}
static bool set_field(const char *key) {
    static const char *const fields[] = {"physical_space_ids", "included_process_ids",
                                         "uncovered_services", "comfort_criteria",
                                         "reference_conditions", "served_scope_ids", "service_types",
                                         "zone_ids", "system_ids"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        if (!strcmp(key, fields[i]))
            return true;
    return false;
}
/* Semantic projection only: original source records and their ordering/seals
 * are never rewritten. Ordered schedule entries remain ordered. */
static yyjson_mut_val *semantic(Context *c, yyjson_mut_doc *d, yyjson_val *v, const char *key,
                                 size_t depth) {
    if (!step(c))
        return NULL;
    if (depth > 64) {
        (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_CONTEXT_DEPTH");
        return NULL;
    }
    if (!v)
        return yyjson_mut_null(d);
    if (yyjson_is_obj(v)) {
        yyjson_mut_val *object = yyjson_mut_obj(d);
        if (!added(c, object != NULL))
            return NULL;
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *name;
        while ((name = yyjson_obj_iter_next(&it)) && c->status == BC_OK) {
            const char *member = yyjson_get_str(name);
            if (!metadata(member)) {
                /* ReferenceCondition.value also permits categorical text. Only
                 * a typed EXT quantity or BASE Measurement has a Decimal value. */
                bool measurement = (is(get(v, "state"), "known") && get(v, "quantity_kind") && get(v, "unit_id")) ||
                                   yyjson_is_obj(get(v, "unit"));
                const char *normalizer = !strcmp(member, "value") && !measurement ? "" : member;
                (void)put(c, d, object, member,
                           semantic(c, d, yyjson_obj_iter_get_val(name), normalizer, depth + 1));
            }
        }
        return object;
    }
    if (yyjson_is_arr(v)) {
        yyjson_mut_val *array = yyjson_mut_arr(d);
        if (!added(c, array != NULL))
            return NULL;
        Facts facts = {0};
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *item;
        while ((item = yyjson_arr_iter_next(&it)) && c->status == BC_OK) {
            yyjson_mut_val *projected = semantic(c, d, item, "", depth + 1);
            if (set_field(key)) {
                char hash[65];
                if (digest(c, projected, hash) == BC_OK)
                    fact(c, &facts, hash);
            } else if (projected)
                (void)added(c, yyjson_mut_arr_append(array, projected));
        }
        if (set_field(key))
            array = fact_array(c, d, &facts);
        bc_free(c->allocator, facts.values);
        return array;
    }
    if (yyjson_is_str(v) && (!strcmp(key, "value") || !strcmp(key, "presence_fraction") ||
                             !strcmp(key, "operating_fraction"))) {
        BcString number = {0};
        c->status = bc_decimal_normalize_number(c->allocator, bc_json_string(v), &number, c->error);
        yyjson_mut_val *result = c->status == BC_OK ? yyjson_mut_strcpy(d, number.data) : NULL;
        bc_string_free(&number);
        if (c->status == BC_OK)
            (void)added(c, result != NULL);
        return result;
    }
    yyjson_mut_val *copy = yyjson_val_mut_copy(d, v);
    (void)added(c, copy != NULL);
    return copy;
}
static void field(Context *c, yyjson_mut_doc *d, yyjson_mut_val *object, yyjson_val *source,
                   const char *key) {
    (void)put(c, d, object, key, semantic(c, d, get(source, key), key, 0));
}
static int entity_order(const void *a, const void *b) {
    const Entity *x = a, *y = b;
    int order = strcmp(x->definition, y->definition);
    return order ? order : strcmp(x->id, y->id);
}
static Entity *resolve(Context *c, const char *definition, const char *id) {
    if (!step(c))
        return NULL;
    Entity key = {.definition = definition, .id = id};
    size_t lo = 0, hi = c->count;
    while (lo < hi && step(c)) {
        size_t mid = lo + (hi - lo) / 2;
        if (entity_order(c->entities + mid, &key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (c->status != BC_OK)
        return NULL;
    if (lo == c->count || entity_order(c->entities + lo, &key)) {
        (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_UNRESOLVED");
        return NULL;
    }
    return c->entities + lo;
}
static Entity *reference(Context *c, yyjson_val *v, const char *definition) {
    if (strcmp(text(v, "definition"), definition) || !*text(v, "id")) {
        (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_UNRESOLVED");
        return NULL;
    }
    return resolve(c, definition, text(v, "id"));
}
static bool contains(Context *c, yyjson_val *array, const char *id, bool refs) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)) && step(c))
        if (refs ? !strcmp(text(v, "id"), id) : is(v, id))
            return true;
    return false;
}
static void index_entities(Context *c, yyjson_val *snapshot) {
    static const char *const arrays[] = {"models", "buildings", "zones", "use_schedules", "systems", "delivered", "areas"};
    static const char *const definitions[] = {"OperationalModelRevision", "BuildingDescription", "Zone",
                                             "UseSchedule", "TechnicalSystem", "DeliveredEnergy", "AreaRevision"};
    yyjson_val *resources = get(get(snapshot, "input_bundle"), "resource_revisions");
    size_t count = 0;
    yyjson_arr_iter it = yyjson_arr_iter_with(resources);
    yyjson_val *resource;
    while ((resource = yyjson_arr_iter_next(&it)) && step(c))
        for (size_t i = 0; i < sizeof(arrays) / sizeof(arrays[0]); i++) {
            size_t n = yyjson_arr_size(get(get(resource, "payload"), arrays[i]));
            if (n > SIZE_MAX - count || n > c->limits->max_reference_checks -
                                               (count > c->limits->max_reference_checks
                                                    ? c->limits->max_reference_checks : count)) {
                (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_REFERENCE_LIMIT");
                return;
            }
            count += n;
        }
    c->entities = allocate(c, count, sizeof(*c->entities));
    if (!c->entities)
        return;
    it = yyjson_arr_iter_with(resources);
    while ((resource = yyjson_arr_iter_next(&it)) && c->status == BC_OK)
        for (size_t i = 0; i < sizeof(arrays) / sizeof(arrays[0]); i++) {
            yyjson_arr_iter values = yyjson_arr_iter_with(get(get(resource, "payload"), arrays[i]));
            yyjson_val *v;
            while ((v = yyjson_arr_iter_next(&values)) && step(c))
                c->entities[c->count++] = (Entity){.definition = definitions[i], .id = text(v, "id"), .value = v};
        }
    qsort(c->entities, c->count, sizeof(*c->entities), entity_order);
    for (size_t i = 1; i < c->count && step(c); i++)
        if (!entity_order(c->entities + i - 1, c->entities + i))
            (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
}
static void physical(Projection *p, const char *id, const char *zone) {
    Context *c = p->context;
    if (!step(c))
        return;
    if (p->count == p->capacity) {
        size_t capacity = p->capacity ? p->capacity * 2 : 8;
        if (capacity < p->capacity) {
            (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_SIZE_OVERFLOW");
            return;
        }
        Physical *next = allocate(c, capacity, sizeof(*next));
        if (!next)
            return;
        if (p->count)
            memcpy(next, p->physical, p->count * sizeof(*next));
        bc_free(c->allocator, p->physical);
        p->physical = next;
        p->capacity = capacity;
    }
    p->physical[p->count++] = (Physical){id, zone};
}
static int physical_order(const void *a, const void *b) {
    return strcmp(((const Physical *)a)->physical, ((const Physical *)b)->physical);
}
static void zone_anchor(Context *c, yyjson_mut_doc *d, yyjson_mut_val *value, yyjson_val *zone) {
    field(c, d, value, zone, "physical_space_ids");
    field(c, d, value, zone, "use_type");
    Entity *area = reference(c, get(zone, "area_ref"), "AreaRevision");
    yyjson_mut_val *facts = c->status == BC_OK ? yyjson_mut_obj(d) : NULL;
    if (c->status == BC_OK && !added(c, facts != NULL))
        return;
    if (area) {
        static const char *const fields[] = {"definition_id", "area_type", "value", "included_space_ids"};
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
            field(c, d, facts, area->value, fields[i]);
        (void)put(c, d, value, "area", facts);
    }
}
static void ownership_atom(Projection *p, yyjson_val *service, Entity *zone, yyjson_val *scope) {
    Context *c = p->context;
    yyjson_mut_doc *d = document(c);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    if (root) {
        if (zone)
            zone_anchor(c, d, root, zone->value);
        if (scope)
            (void)put(c, d, root, "physical_scope", semantic(c, d, scope, "", 0));
        (void)put(c, d, root, "service", semantic(c, d, service, "", 0));
        char hash[65];
        if (digest(c, root, hash) == BC_OK)
            fact(c, &p->ownership, hash);
    } else if (c->status == BC_OK)
        (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
}
static void system_ownership(Projection *p, Entity *system) {
    Context *c = p->context;
    if (!system || system->visited == c->generation || !step(c))
        return;
    yyjson_val *v = system->value;
    bool selected_service = contains(c, get(v, "service_types"), text(p->coverage, "service_id"), false);
    if (!selected_service && !contains(c, get(p->coverage, "system_ids"), system->id, false))
        return;
    system->visited = c->generation;
    p->has_service = true;
    yyjson_arr_iter services = yyjson_arr_iter_with(get(v, "service_types"));
    yyjson_val *service;
    while ((service = yyjson_arr_iter_next(&services)) && step(c)) {
        if (selected_service && !is(service, text(p->coverage, "service_id")))
            continue;
        yyjson_val *allocation = get(v, "service_allocation");
        yyjson_arr_iter zones = yyjson_arr_iter_with(yyjson_arr_size(allocation)
                                                        ? allocation : get(v, "served_zone_refs"));
        yyjson_val *ref;
        bool any = false;
        while ((ref = yyjson_arr_iter_next(&zones)) && step(c)) {
            const char *id = text(ref, "id");
            if (yyjson_arr_size(allocation)) {
                if (!is(get(ref, "service_id"), yyjson_get_str(service)) || is(get(ref, "share"), "0"))
                    continue;
                id = yyjson_get_str(get(ref, "zone_id"));
                if (!id) {
                    ownership_atom(p, service, NULL, NULL);
                    any = true;
                    continue;
                }
                if (!contains(c, get(v, "served_zone_refs"), id, true)) {
                    (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
                    break;
                }
            }
            if (yyjson_arr_size(get(p->coverage, "zone_ids")) &&
                !contains(c, get(p->coverage, "zone_ids"), id, false))
                continue;
            Entity *zone = resolve(c, "Zone", id);
            if (zone) {
                ownership_atom(p, service, zone, NULL);
                any = true;
            }
        }
        yyjson_arr_iter scopes = yyjson_arr_iter_with(get(v, "served_scope_ids"));
        yyjson_val *scope;
        while ((scope = yyjson_arr_iter_next(&scopes)) && step(c)) {
            ownership_atom(p, service, NULL, scope);
            any = true;
        }
        if (!any && c->status == BC_OK)
            ownership_atom(p, service, NULL, NULL);
    }
}
static void zone_service(Projection *p, Entity *zone) {
    Context *c = p->context;
    if (!zone || zone->visited == c->generation || !step(c))
        return;
    zone->visited = c->generation;
    p->has_service = true;
    Entity *schedule = reference(c, get(zone->value, "use_schedule_ref"), "UseSchedule");
    if (!schedule)
        return;
    if (!contains(c, get(schedule->value, "zone_ids"), zone->id, false)) {
        (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
        return;
    }
    yyjson_mut_doc *d = document(c);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *use = d ? yyjson_mut_obj(d) : NULL;
    if (!root || !use) {
        if (c->status == BC_OK)
            (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
        return;
    }
    zone_anchor(c, d, root, zone->value);
    static const char *const names[] = {"design_occupants", "timezone", "interval", "entries",
                                         "people_heat_gains", "ventilation_requirement", "dhw_use",
                                         "comfort_criteria"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        field(c, d, use, schedule->value, names[i]);
    (void)put(c, d, root, "use", use);
    char hash[65];
    if (digest(c, root, hash) == BC_OK)
        fact(c, &p->zones, hash);
    yyjson_mut_doc_free(d);
    yyjson_arr_iter ids = yyjson_arr_iter_with(get(zone->value, "physical_space_ids"));
    yyjson_val *id;
    while ((id = yyjson_arr_iter_next(&ids)) && c->status == BC_OK)
        physical(p, yyjson_get_str(id), zone->id);
    yyjson_arr_iter systems = yyjson_arr_iter_with(get(zone->value, "system_refs"));
    yyjson_val *ref;
    while ((ref = yyjson_arr_iter_next(&systems)) && step(c))
        if (!yyjson_arr_size(get(p->coverage, "system_ids")) ||
            contains(c, get(p->coverage, "system_ids"), text(ref, "id"), false))
            system_ownership(p, reference(c, ref, "TechnicalSystem"));
}
static void building_service(Projection *p, Entity *building) {
    Context *c = p->context;
    if (!building || building->visited == c->generation || !step(c))
        return;
    if (p->building_id && strcmp(p->building_id, building->id)) {
        (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
        return;
    }
    p->building_id = building->id;
    building->visited = c->generation;
    yyjson_val *selected = get(p->coverage, "zone_ids"), *zones = get(building->value, "zone_refs");
    yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_arr_size(selected) ? selected : zones);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)) && step(c)) {
        const char *id = yyjson_arr_size(selected) ? yyjson_get_str(v) : text(v, "id");
        if (yyjson_arr_size(selected) && !contains(c, zones, id, true)) {
            (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
            break;
        }
        Entity *zone = resolve(c, "Zone", id);
        if (zone && !contains(c, get(building->value, "use_schedule_refs"),
                              text(get(zone->value, "use_schedule_ref"), "id"), true)) {
            (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
            break;
        }
        zone_service(p, zone);
    }
}
static void dependencies(Projection *p, yyjson_val *array, const char *building_id) {
    Context *c = p->context;
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *dependency;
    while ((dependency = yyjson_arr_iter_next(&it)) && step(c)) {
        if (!is(get(dependency, "namespace"), "extension"))
            continue;
        yyjson_val *ref = get(dependency, "target");
        const char *definition = text(ref, "definition"), *id = text(ref, "id");
        if (!strcmp(definition, "BuildingDescription")) {
            if (*building_id && strcmp(building_id, id))
                (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
            else
                building_service(p, reference(c, ref, "BuildingDescription"));
        } else if (!strcmp(definition, "Zone")) {
            if (!yyjson_arr_size(get(p->coverage, "zone_ids")) ||
                contains(c, get(p->coverage, "zone_ids"), id, false))
                zone_service(p, reference(c, ref, "Zone"));
        } else if (!strcmp(definition, "UseSchedule")) {
            Entity *schedule = reference(c, ref, "UseSchedule");
            yyjson_arr_iter zones = yyjson_arr_iter_with(schedule ? get(schedule->value, "zone_ids") : NULL);
            yyjson_val *zone_id;
            while ((zone_id = yyjson_arr_iter_next(&zones)) && step(c)) {
                if (yyjson_arr_size(get(p->coverage, "zone_ids")) &&
                    !contains(c, get(p->coverage, "zone_ids"), yyjson_get_str(zone_id), false))
                    continue;
                Entity *zone = resolve(c, "Zone", yyjson_get_str(zone_id));
                if (zone && strcmp(text(get(zone->value, "use_schedule_ref"), "id"), id))
                    (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
                else
                    zone_service(p, zone);
            }
        } else if (!strcmp(definition, "TechnicalSystem")) {
            if (yyjson_arr_size(get(p->coverage, "system_ids"))) {
                if (contains(c, get(p->coverage, "system_ids"), id, false))
                    system_ownership(p, reference(c, ref, "TechnicalSystem"));
            } else {
                Entity *system = reference(c, ref, "TechnicalSystem");
                bool include = !yyjson_arr_size(get(p->coverage, "zone_ids"));
                yyjson_arr_iter zones = yyjson_arr_iter_with(system ? get(system->value, "served_zone_refs") : NULL);
                yyjson_val *zone;
                while (!include && (zone = yyjson_arr_iter_next(&zones)) && step(c))
                    include = contains(c, get(p->coverage, "zone_ids"), text(zone, "id"), false);
                if (include)
                    system_ownership(p, system);
            }
        }
    }
}
static int id_order(BcStringView a, BcStringView b) {
    size_t count = a.len < b.len ? a.len : b.len;
    int order = count ? memcmp(a.data, b.data, count) : 0;
    return order ? order : (a.len > b.len) - (a.len < b.len);
}
static int coverage_order(const void *a, const void *b) {
    return id_order(((const Coverage *)a)->id, ((const Coverage *)b)->id);
}
static void coverage_witness(Context *c, Entity *model, yyjson_val *source) {
    if (!step(c))
        return;
    if (!model->coverage_indexed) {
        yyjson_val *manifest = get(model->value, "coverage_manifest");
        size_t count = yyjson_arr_size(manifest);
        if (count > c->limits->max_reference_checks) {
            (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_REFERENCE_LIMIT");
            return;
        }
        model->coverage = allocate(c, count, sizeof(*model->coverage));
        if (!model->coverage)
            return;
        yyjson_arr_iter it = yyjson_arr_iter_with(manifest);
        yyjson_val *row;
        while ((row = yyjson_arr_iter_next(&it)) && step(c))
            model->coverage[model->coverage_count++] = (Coverage){bc_json_string(get(row, "coverage_id")), row};
        if (model->coverage_count > 1)
            qsort(model->coverage, model->coverage_count, sizeof(*model->coverage), coverage_order);
        model->coverage_indexed = c->status == BC_OK;
    }
    BcStringView id = bc_json_string(get(source, "coverage_id"));
    size_t lo = 0, hi = model->coverage_count;
    while (lo < hi && step(c)) {
        size_t mid = lo + (hi - lo) / 2;
        if (id_order(model->coverage[mid].id, id) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (c->status != BC_OK)
        return;
    if (!id.len || lo == model->coverage_count || id_order(model->coverage[lo].id, id) ||
        (lo + 1 < model->coverage_count && !id_order(model->coverage[lo + 1].id, id))) {
        (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_MODEL_COVERAGE_UNRESOLVED");
        return;
    }
    /* The witness binds an output scope, not its computed energy or factor.
     * Selection is a calculation view; unrelated manifest entries are ignored. */
    yyjson_mut_doc *d = document(c);
    yyjson_mut_val *values[2] = {d ? yyjson_mut_obj(d) : NULL, d ? yyjson_mut_obj(d) : NULL};
    yyjson_val *originals[2] = {source, model->coverage[lo].value};
    static const char *const names[] = {"service_id", "energy_boundary", "zone_ids", "system_ids",
                                         "included_process_ids", "role", "parent_coverage_id", "interval"};
    if (c->status == BC_OK && (!values[0] || !values[1]))
        (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    char hashes[2][65];
    for (size_t i = 0; i < 2 && c->status == BC_OK; i++) {
        for (size_t j = 0; j < sizeof(names) / sizeof(names[0]); j++)
            field(c, d, values[i], originals[i], names[j]);
        (void)digest(c, values[i], hashes[i]);
    }
    if (c->status == BC_OK && strcmp(hashes[0], hashes[1]))
        (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_MODEL_COVERAGE_UNRESOLVED");
    yyjson_mut_doc_free(d);
}
static void prepare(Context *c, Entity *energy) {
    if (!energy || energy->prepared || !step(c))
        return;
    Entity *model = reference(c, get(energy->value, "model_ref"), "OperationalModelRevision");
    if (!model)
        return;
    coverage_witness(c, model, get(energy->value, "coverage"));
    if (c->status != BC_OK)
        return;
    c->generation++;
    Projection projection = {.context = c, .coverage = get(energy->value, "coverage")};
    yyjson_mut_doc *d = document(c);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *nature = d ? yyjson_mut_obj(d) : NULL;
    if (!root || !nature) {
        if (c->status == BC_OK)
            (void)fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
        return;
    }
    (void)put(c, d, nature, "model", semantic(c, d, get(model->value, "data_nature"), "", 0));
    (void)put(c, d, nature, "source", semantic(c, d, get(energy->value, "data_nature"), "", 0));
    (void)digest(c, nature, energy->nature);
    energy->purpose = text(model->value, "purpose");
    static const char *const coverage[] = {"service_id", "interval", "energy_boundary",
                                           "included_process_ids", "role", "parent_coverage_id"};
    for (size_t i = 0; i < sizeof(coverage) / sizeof(coverage[0]); i++)
        field(c, d, root, projection.coverage, coverage[i]);
    field(c, d, root, energy->value, "uncounted_auxiliaries");
    yyjson_val *diagnostics = get(model->value, "diagnostics");
    static const char *const diagnostic[] = {"state", "uncovered_services", "unmet_loads", "unmet_hours"};
    for (size_t i = 0; i < sizeof(diagnostic) / sizeof(diagnostic[0]); i++)
        field(c, d, root, diagnostics, diagnostic[i]);
    yyjson_val *building = get(model->value, "building_description_ref");
    const char *building_id = present(building) ? text(building, "id") : "";
    if (present(building))
        building_service(&projection, reference(c, building, "BuildingDescription"));
    else {
        yyjson_arr_iter zones = yyjson_arr_iter_with(get(projection.coverage, "zone_ids"));
        yyjson_val *zone;
        while ((zone = yyjson_arr_iter_next(&zones)) && step(c))
            zone_service(&projection, resolve(c, "Zone", yyjson_get_str(zone)));
    }
    yyjson_arr_iter systems = yyjson_arr_iter_with(get(projection.coverage, "system_ids"));
    yyjson_val *system;
    while ((system = yyjson_arr_iter_next(&systems)) && step(c))
        system_ownership(&projection, resolve(c, "TechnicalSystem", yyjson_get_str(system)));
    dependencies(&projection, get(model->value, "dependency_refs"), building_id);
    dependencies(&projection, get(energy->value, "dependency_refs"), building_id);
    if (projection.count > 1)
        qsort(projection.physical, projection.count, sizeof(*projection.physical), physical_order);
    for (size_t i = 1; i < projection.count && step(c); i++)
        if (!strcmp(projection.physical[i - 1].physical, projection.physical[i].physical))
            (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_AMBIGUOUS");
    (void)put(c, d, root, "zones", fact_array(c, d, &projection.zones));
    (void)put(c, d, root, "service_ownership", fact_array(c, d, &projection.ownership));
    if (digest(c, root, energy->requirements) == BC_OK) {
        energy->has_service = projection.has_service;
        energy->prepared = true;
    }
    bc_free(c->allocator, projection.zones.values);
    bc_free(c->allocator, projection.ownership.values);
    bc_free(c->allocator, projection.physical);
    yyjson_mut_doc_free(d);
}
static bool selected(yyjson_val *line, const char *report) {
    return !strcmp(text(line, "report_set_id"), report) &&
           is(get(get(line, "reporting_module"), "module_id"), "B6");
}
static bool model_origin(yyjson_val *line) {
    yyjson_val *origin = get(line, "origin");
    return is(get(origin, "namespace"), "extension") &&
           is(get(get(origin, "target"), "definition"), "DeliveredEnergy");
}
static int selected_order(const void *a, const void *b) {
    const Selected *x = a, *y = b;
    return strcmp(x->key, y->key);
}
static Selected *selection(Context *c, yyjson_val *snapshot, const char *report, size_t *count) {
    yyjson_arr_iter it = yyjson_arr_iter_with(get(snapshot, "lines"));
    yyjson_val *line;
    size_t n = 0;
    bool needs_index = false;
    while ((line = yyjson_arr_iter_next(&it)) && step(c))
        if (selected(line, report)) {
            n++;
            if (n > c->limits->max_lines) {
                (void)fail(c, BC_RESOURCE_LIMIT, "EXT_COMPARISON_LINE_LIMIT");
                return NULL;
            }
            needs_index = needs_index || model_origin(line);
        }
    *count = 0;
    if (!n || c->status != BC_OK)
        return NULL;
    Selected *values = allocate(c, n, sizeof(*values));
    if (!values)
        return NULL;
    if (needs_index)
        index_entities(c, snapshot);
    it = yyjson_arr_iter_with(get(snapshot, "lines"));
    while ((line = yyjson_arr_iter_next(&it)) && step(c))
        if (selected(line, report)) {
            Entity *energy = model_origin(line)
                                 ? resolve(c, "DeliveredEnergy", text(get(get(line, "origin"), "target"), "id"))
                                 : NULL;
            values[(*count)++] = (Selected){text(line, "coverage_key"), energy};
        }
    qsort(values, *count, sizeof(*values), selected_order);
    return values;
}
static void group(Context *c, Selected *values, size_t count, unsigned kind, Facts *out,
                    bool *model, bool *service, bool *legacy) {
    for (size_t i = 0; i < count && step(c); i++) {
        Entity *energy = values[i].energy;
        if (!energy) {
            *legacy = true;
            continue;
        }
        prepare(c, energy);
        if (c->status != BC_OK)
            return;
        *model = true;
        *service = *service || energy->has_service;
        if (kind == BC_SERVICE_CONTEXT_PURPOSE) {
            char hash[65];
            c->status = bc_sha256(energy->purpose, strlen(energy->purpose), hash, c->error);
            if (c->status == BC_OK)
                fact(c, out, hash);
        } else
            fact(c, out, kind == BC_SERVICE_CONTEXT_NATURE ? energy->nature : energy->requirements);
    }
    if (out->count > 1)
        qsort(out->values, out->count, sizeof(*out->values), fact_order);
    size_t used = 0;
    for (size_t i = 0; i < out->count && step(c); i++)
        if (!i || strcmp(out->values[i].value, out->values[i - 1].value))
            out->values[used++] = out->values[i];
    out->count = used;
}
BcStatus bc_whole_life_service_context(BcAllocator *allocator, yyjson_val *baseline,
                                       yyjson_val *alternative, const char *report,
                                       const BcCalculationLimits *limits, unsigned *differences,
                                       BcError *error) {
    if (differences)
        *differences = 0;
    if (!allocator || !baseline || !alternative || !report || !limits || !differences)
        return bc_error(error, BC_INVALID_INPUT, "EXT_COMPARISON_CONTEXT_ARGUMENT", "", "Invalid service-context arguments");
    size_t checks = 0;
    Context c[2] = {{.allocator = allocator, .limits = limits, .error = error, .checks = &checks},
                    {.allocator = allocator, .limits = limits, .error = error, .checks = &checks}};
    size_t counts[2] = {0};
    Selected *values[2] = {selection(c, baseline, report, counts), NULL};
    if (c[0].status == BC_OK)
        values[1] = selection(c + 1, alternative, report, counts + 1);
    BcStatus status = c[0].status == BC_OK ? c[1].status : c[0].status;
    size_t i = 0, j = 0;
    unsigned result = 0;
    while (status == BC_OK && i < counts[0] && j < counts[1]) {
        if (!step(c)) {
            status = c[0].status;
            break;
        }
        int order = strcmp(values[0][i].key, values[1][j].key);
        size_t begin[2] = {i, j};
        if (order <= 0)
            while (i < counts[0] && !strcmp(values[0][begin[0]].key, values[0][i].key))
                i++;
        if (order >= 0)
            while (j < counts[1] && !strcmp(values[1][begin[1]].key, values[1][j].key))
                j++;
        if (order)
            continue;
        for (unsigned kind = 1; kind <= BC_SERVICE_CONTEXT_REQUIREMENTS && status == BC_OK; kind <<= 1) {
            Facts facts[2] = {{0}};
            bool model[2] = {0}, service[2] = {0}, legacy[2] = {0};
            group(c, values[0] + begin[0], i - begin[0], kind, facts, model, service, legacy);
            if (c[0].status == BC_OK)
                group(c + 1, values[1] + begin[1], j - begin[1], kind, facts + 1, model + 1,
                       service + 1, legacy + 1);
            if (c[0].status == BC_OK && c[1].status == BC_OK &&
                (model[0] != model[1] || service[0] != service[1] ||
                 (legacy[0] && model[0]) || (legacy[1] && model[1])))
                (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "EXT_COMPARISON_CONTEXT_ONE_SIDED");
            status = c[0].status == BC_OK ? c[1].status : c[0].status;
            if (status == BC_OK && (facts[0].count != facts[1].count ||
                                    (facts[0].count && memcmp(facts[0].values, facts[1].values,
                                                               facts[0].count * sizeof(Fact)))))
                result |= kind;
            for (size_t k = 0; k < 2; k++)
                bc_free(allocator, facts[k].values);
        }
    }
    for (size_t k = 0; k < 2; k++) {
        bc_free(allocator, values[k]);
        for (size_t row = 0; row < c[k].count; row++)
            bc_free(allocator, c[k].entities[row].coverage);
        bc_free(allocator, c[k].entities);
    }
    if (status == BC_OK)
        *differences = result;
    return status;
}
