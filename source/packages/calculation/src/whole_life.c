#include "bc/pv_numeric.h"
#include "bc/whole_life.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include "bc/completeness.h"
#include "bc/water_cycle.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    yyjson_val *bundle, *core, *policy, *plan, *registry;
    const BcCalculationMetadata *metadata;
    BcCalculationLimits limits;
    BcCalculationDiagnostics diagnostics;
    yyjson_mut_doc *doc;
    BcStatus status;
    BcError *error;
    BcCompletenessResult completeness;
} WholeLife;
typedef struct {
    yyjson_val *cell, *owner, *source, *factor, *base_line, *allocation, *branch, *mapping;
    yyjson_mut_val *line;
    char stable_key[65];
} LifeLine;
typedef struct { const char *array, *definition; } EntityType;
typedef struct { yyjson_val *value; BcStringView key; } OrderedLifeValue;
static const EntityType entity_types[] = {
    {"contexts", "ProjectContext"}, {"areas", "AreaRevision"}, {"factors", "FactorRevision"},
    {"conversions", "PhysicalConversion"}, {"construction_activities", "ConstructionActivity"},
    {"models", "OperationalModelRevision"}, {"buildings", "BuildingDescription"}, {"zones", "Zone"},
    {"envelope", "EnvelopeElement"}, {"use_schedules", "UseSchedule"}, {"climate", "ClimateInput"},
    {"systems", "TechnicalSystem"}, {"equipment", "EquipmentInstance"},
    {"refrigerant_inventories", "RefrigerantInventory"}, {"refrigerant_movements", "RefrigerantMovement"},
    {"demands", "EnergyDemand"}, {"delivered", "DeliveredEnergy"}, {"intensities", "EnergyIntensity"},
    {"demand_conversions", "DemandConversion"}, {"energy_balances", "EnergyBalance"},
    {"water_inputs", "WaterInputExtension"}, {"events", "LifecycleEventExtension"},
    {"declared_aggregations", "DeclaredEventAggregation"}, {"treatment_flows", "TreatmentFlow"},
    {"shipments", "Shipment"}, {"legs", "TransportLegExtension"}, {"reviews", "InputReviewDecision"},
    {"rules", "MappingRule"}
};
static yyjson_val *get(yyjson_val *v, const char *name) { return yyjson_obj_get(v, name); }
static const char *str(yyjson_val *v) { const char *s = yyjson_get_str(v); return s ? s : ""; }
static bool is(yyjson_val *v, const char *s) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(s) &&
           memcmp(yyjson_get_str(v), s, yyjson_get_len(v)) == 0;
}
static bool eq(yyjson_val *a, yyjson_val *b) { return a && b && bc_json_equal(a, b); }
static bool present(yyjson_val *v) { return v && !yyjson_is_null(v); }
static int compare_text(yyjson_val *left, yyjson_val *right) {
    BcStringView a = bc_json_string(left), b = bc_json_string(right);
    size_t n = a.len < b.len ? a.len : b.len;
    int result = n ? memcmp(a.data, b.data, n) : 0;
    return result ? result : (a.len > b.len) - (a.len < b.len);
}
static BcStatus problem(WholeLife *x, BcStatus status, const char *code, const char *message) {
    if (x->status == BC_OK)
        x->status = bc_error(x->error, status, code, "", message);
    return x->status;
}
static bool step(WholeLife *x) {
    if (x->status != BC_OK) return false;
    if (x->limits.cancelled && x->limits.cancelled(x->limits.cancellation_context)) {
        (void)problem(x, BC_CANCELLED, "CALCULATION_CANCELLED", "Calculation was cancelled"); return false;
    }
    if (x->diagnostics.reference_checks >= x->limits.max_reference_checks) {
        (void)problem(x, BC_RESOURCE_LIMIT, "CALCULATION_REFERENCE_LIMIT", "Reference work budget exceeded");
        return false;
    }
    ++x->diagnostics.reference_checks;
    return true;
}
static BcStatus water_cycle_step(void *context, BcError *error) {
    WholeLife *x = context;
    (void)error;
    (void)step(x);
    return x->status;
}
static BcStatus no_memory(WholeLife *x) {
    return problem(x, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "Whole-life calculation allocation failed");
}
static int ordered_life_compare(const void *left, const void *right) {
    const OrderedLifeValue *a = left, *b = right;
    size_t n = a->key.len < b->key.len ? a->key.len : b->key.len;
    int result = n ? memcmp(a->key.data, b->key.data, n) : 0;
    return result ? result : (a->key.len > b->key.len) - (a->key.len < b->key.len);
}
static OrderedLifeValue *ordered_life_values(WholeLife *x, yyjson_val *values, const char *member) {
    if (x->status != BC_OK) return NULL;
    size_t count = yyjson_arr_size(values), bytes = 0;
    if (!bc_size_multiply(count, sizeof(OrderedLifeValue), &bytes)) {
        (void)problem(x, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "Ordering size overflow"); return NULL;
    }
    OrderedLifeValue *items = bc_alloc(x->a, bytes ? bytes : 1);
    if (!items) { (void)no_memory(x); return NULL; }
    for (size_t i = 0; i < count; ++i) {
        yyjson_val *v = yyjson_arr_get(values, i);
        items[i] = (OrderedLifeValue){v, bc_json_string(get(v, member))};
    }
    qsort(items, count, sizeof(*items), ordered_life_compare); return items;
}
static yyjson_val *lookup(WholeLife *x, yyjson_val *array, const char *key, yyjson_val *id) {
    for (size_t i = 0; i < yyjson_arr_size(array); ++i) {
        if (!step(x)) return NULL;
        yyjson_val *v = yyjson_arr_get(array, i);
        if (eq(get(v, key), id)) return v;
    }
    return NULL;
}
static bool has(WholeLife *x, yyjson_val *array, yyjson_val *value) {
    for (size_t i = 0; i < yyjson_arr_size(array); ++i) {
        if (!step(x)) return false;
        if (eq(yyjson_arr_get(array, i), value)) return true;
    }
    return false;
}
static yyjson_val *entity(WholeLife *x, const char *definition, yyjson_val *id) {
    const char *name = NULL;
    for (size_t i = 0; i < sizeof(entity_types) / sizeof(entity_types[0]); ++i)
        if (strcmp(definition, entity_types[i].definition) == 0) name = entity_types[i].array;
    if (!name) {
        if (strcmp(definition, "EnergySourceAllocation") == 0)
            return lookup(x, get(x->plan, "energy_source_allocations"), "id", id);
        if (strcmp(definition, "ModuleMapping") == 0)
            return lookup(x, get(x->policy, "module_mappings"), "id", id);
        return NULL;
    }
    yyjson_val *resources = get(x->bundle, "resource_revisions"), *found = NULL;
    for (size_t i = 0; i < yyjson_arr_size(resources); ++i) {
        yyjson_val *rows = get(get(yyjson_arr_get(resources, i), "payload"), name);
        for (size_t j = 0; j < yyjson_arr_size(rows); ++j) {
            if (!step(x)) return NULL;
            yyjson_val *v = yyjson_arr_get(rows, j);
            if (eq(get(v, "id"), id)) {
                if (found) {
                    (void)problem(x, BC_INVALID_INPUT, "DUPLICATE_ENTITY_ID", "Entity identity is duplicated");
                    return NULL;
                }
                found = v;
            }
        }
    }
    return found;
}
static yyjson_val *resolve_entity(WholeLife *x, yyjson_val *ref) {
    yyjson_val *v = entity(x, str(get(ref, "definition")), get(ref, "id"));
    if (!v && x->status == BC_OK)
        (void)problem(x, BC_INVALID_INPUT, "UNRESOLVED_REFERENCE", "Extension reference is not embedded");
    return v;
}
static yyjson_val *base_record(WholeLife *x, yyjson_val *ref) {
    static const EntityType types[] = {
        {"material_uses", "MaterialUseRevision"}, {"factor_observations", "ImpactObservation"},
        {"quantity_observations", "QuantityObservation"}, {"product_revisions", "ProductRevision"},
        {"evidence", "Evidence"}, {"declaration_revisions", "DeclarationRevision"},
        {"review_decisions", "ReviewDecision"}, {"mapping_rules", "MappingRule"}
    };
    yyjson_val *revision = get(ref, "revision"), *id = get(revision, "id"), *v = NULL;
    const char *definition = str(get(ref, "definition"));
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i)
        if (strcmp(definition, types[i].definition) == 0)
            v = lookup(x, get(x->core, types[i].array), "id", id);
    if (strcmp(definition, "Project") == 0 && eq(id, get(get(x->core, "project_revision"), "id")))
        v = get(x->core, "project_revision");
    if (strcmp(definition, "ScenarioRevision") == 0 && eq(id, get(get(x->core, "scenario_revision"), "id")))
        v = get(x->core, "scenario_revision");
    if (strcmp(definition, "SourceArtifact") == 0) {
        v = lookup(x, get(x->core, "source_artifacts"), "artifact_id", id);
        if (v && eq(get(v, "content_hash"), get(revision, "content_hash"))) return v;
        (void)problem(x, BC_INVALID_INPUT, "BASE_REFERENCE_MISMATCH", "Source artifact pin is not embedded");
        return NULL;
    }
    yyjson_val *support = get(x->bundle, "base_support_records");
    for (size_t i = 0; i < yyjson_arr_size(support); ++i) {
        yyjson_val *s = yyjson_arr_get(support, i), *record = get(s, "record");
        if (is(get(s, "definition"), definition) && eq(get(record, "id"), id)) {
            if (v && !eq(v, record)) {
                (void)problem(x, BC_INVALID_INPUT, "CONFLICTING_BASE_SUPPORT", "Support redefines a base identity");
                return NULL;
            }
            v = record;
        }
    }
    if (!v) {
        (void)problem(x, BC_INVALID_INPUT, "BASE_REFERENCE_MISMATCH", "Base revision is not embedded");
        return NULL;
    }
    if (get(v, "content_hash")) {
        if (!eq(get(v, "content_hash"), get(revision, "content_hash"))) {
            (void)problem(x, BC_INVALID_INPUT, "BASE_REFERENCE_MISMATCH", "Base revision hash differs"); return NULL;
        }
    } else {
        char hash[65];
        x->status = bc_canonical_digest(x->a, BC_CANONICAL_BASE, v, "record", hash, x->error);
        if (x->status != BC_OK || !is(get(revision, "content_hash"), hash)) {
            (void)problem(x, BC_INVALID_INPUT, "BASE_REFERENCE_MISMATCH", "Base revision hash differs"); return NULL;
        }
    }
    return v;
}
static yyjson_val *dependency(WholeLife *x, yyjson_val *ref) {
    return is(get(ref, "namespace"), "base") ? base_record(x, get(ref, "target"))
                                              : resolve_entity(x, get(ref, "target"));
}
static bool pinned(yyjson_val *ref, yyjson_val *v) {
    return eq(get(ref, "id"), get(v, "id")) && eq(get(ref, "content_hash"), get(v, "content_hash"));
}
static BcStatus seal(WholeLife *x, BcCanonicalProfile profile, yyjson_val *v, const char *kind,
                      const char *member) {
    char hash[65];
    x->status = bc_canonical_digest(x->a, profile, v, kind, hash, x->error);
    if (x->status == BC_OK && !is(get(v, member), hash))
        return problem(x, BC_INVALID_INPUT, "HASH_MISMATCH", "Immutable object digest does not match");
    return x->status;
}
static yyjson_mut_val *obj(WholeLife *x) {
    yyjson_mut_val *v = x->status == BC_OK ? yyjson_mut_obj(x->doc) : NULL;
    if (!v && x->status == BC_OK) (void)no_memory(x);
    return v;
}
static yyjson_mut_val *arr(WholeLife *x) {
    yyjson_mut_val *v = x->status == BC_OK ? yyjson_mut_arr(x->doc) : NULL;
    if (!v && x->status == BC_OK) (void)no_memory(x);
    return v;
}
static yyjson_mut_val *clone(WholeLife *x, yyjson_val *v) {
    yyjson_mut_val *out = x->status == BC_OK && v ? yyjson_val_mut_copy(x->doc, v) : NULL;
    if (!out && x->status == BC_OK) (void)no_memory(x);
    return out;
}
static void put(WholeLife *x, yyjson_mut_val *v, const char *name, yyjson_mut_val *value) {
    if (x->status != BC_OK) return;
    yyjson_mut_val *key = yyjson_mut_strcpy(x->doc, name);
    if (!key || !value || !yyjson_mut_obj_add(v, key, value)) (void)no_memory(x);
}
static void text_field(WholeLife *x, yyjson_mut_val *v, const char *name, const char *s) {
    if (x->status == BC_OK) put(x, v, name, yyjson_mut_strcpy(x->doc, s));
}
static void copy_field(WholeLife *x, yyjson_mut_val *v, const char *name, yyjson_val *source) {
    put(x, v, name, clone(x, source));
}
static void null_field(WholeLife *x, yyjson_mut_val *v, const char *name) {
    if (x->status == BC_OK) put(x, v, name, yyjson_mut_null(x->doc));
}
static void bool_field(WholeLife *x, yyjson_mut_val *v, const char *name, bool value) {
    if (x->status == BC_OK) put(x, v, name, yyjson_mut_bool(x->doc, value));
}
static void push(WholeLife *x, yyjson_mut_val *v, yyjson_mut_val *item) {
    if (x->status == BC_OK && (!item || !yyjson_mut_arr_append(v, item))) (void)no_memory(x);
}
static BcStatus mutable_hash(WholeLife *x, yyjson_mut_val *v, const char *kind, char hash[65]) {
    if (x->status != BC_OK) return x->status;
    yyjson_alc a = {x->a->allocate, x->a->resize, x->a->release, x->a->context};
    yyjson_doc *tmp = yyjson_mut_val_imut_copy(v, &a);
    if (!tmp) return no_memory(x);
    x->status = bc_canonical_digest(x->a, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(tmp), kind,
                                     hash, x->error);
    yyjson_doc_free(tmp);
    return x->status;
}
static BcStatus math(WholeLife *x, BcDecimalOperation op, BcStringView left, BcStringView right,
                      BcString *out) {
    *out = (BcString){0};
    if (!step(x)) return x->status;
    if (x->diagnostics.decimal_operations >= x->limits.max_operations)
        return problem(x, BC_RESOURCE_LIMIT, "CALCULATION_OPERATION_LIMIT", "Decimal work budget exceeded");
    ++x->diagnostics.decimal_operations;
    uint32_t flags = 0;
    x->status = bc_decimal_calculate(x->a, op, BC_DECIMAL_STRICT_V1, left, right, out, &flags, x->error);
    x->diagnostics.decimal_status |= flags;
    return x->status;
}
static BcStatus copy_decimal(WholeLife *x, yyjson_val *value, BcString *out) {
    if (x->status != BC_OK) return x->status;
    x->status = bc_decimal_normalize_number(x->a, bc_json_string(value), out, x->error);
    return x->status;
}
static BcStringView view(const BcString *s) { return (BcStringView){s->data, s->len}; }
static bool number_equals(WholeLife *x, BcStringView a, BcStringView b) {
    if (x->status != BC_OK) return false;
    int comparison = 0;
    x->status = bc_decimal_compare_numbers(a, b, &comparison, x->error);
    return x->status == BC_OK && comparison == 0;
}
static int number_sign(WholeLife *x, yyjson_val *v) {
    int result = 0;
    if (x->status == BC_OK)
        x->status = bc_decimal_compare_numbers(bc_json_string(v), (BcStringView){"0", 1}, &result, x->error);
    return result;
}
static BcStatus convert(WholeLife *x, yyjson_val *quantity, yyjson_val *target_id, BcString *out) {
    *out = (BcString){0};
    if (x->status != BC_OK) return x->status;
    if (!is(get(quantity, "state"), "known"))
        return problem(x, BC_INVALID_INPUT, "SOURCE_QUANTITY_UNAVAILABLE", "Numeric source is not known");
    yyjson_val *units = get(x->policy, "units");
    yyjson_val *source = lookup(x, units, "unit_id", get(quantity, "unit_id"));
    yyjson_val *target = lookup(x, units, "unit_id", target_id);
    if (!source || !target || !eq(get(source, "quantity_kind"), get(target, "quantity_kind")) ||
        !eq(get(source, "canonical_unit_id"), get(target, "canonical_unit_id")))
        return problem(x, BC_INVALID_INPUT, "SOURCE_UNIT_INCOMPATIBLE", "Source and target unit dimensions differ");
    const char *kind = str(get(source, "quantity_kind"));
    bool non_affine = strcmp(kind, "energy") == 0 || strcmp(kind, "climate_impact") == 0 ||
                      strcmp(kind, "mass") == 0 || strcmp(kind, "mass_distance") == 0 || strcmp(kind, "water") == 0;
    if (non_affine && (number_sign(x, get(source, "offset_to_canonical")) ||
                       number_sign(x, get(target, "offset_to_canonical"))))
        return problem(x, BC_INVALID_INPUT, "SOURCE_UNIT_INCOMPATIBLE", "Offset is forbidden for this physical quantity");
    BcString product = {0}, canonical = {0}, shifted = {0};
    (void)math(x, BC_DECIMAL_MULTIPLY, bc_json_string(get(quantity, "value")),
               bc_json_string(get(source, "scale_to_canonical")), &product);
    if (x->status == BC_OK)
        (void)math(x, BC_DECIMAL_ADD, view(&product), bc_json_string(get(source, "offset_to_canonical")), &canonical);
    if (x->status == BC_OK)
        (void)math(x, BC_DECIMAL_SUBTRACT, view(&canonical), bc_json_string(get(target, "offset_to_canonical")), &shifted);
    if (x->status == BC_OK)
        (void)math(x, BC_DECIMAL_DIVIDE, view(&shifted), bc_json_string(get(target, "scale_to_canonical")), out);
    bc_string_free(&product); bc_string_free(&canonical); bc_string_free(&shifted);
    return x->status;
}
static yyjson_val *unit_id(WholeLife *x, const char *id) {
    yyjson_val *units = get(x->policy, "units");
    for (size_t i = 0; i < yyjson_arr_size(units); ++i) {
        yyjson_val *unit = yyjson_arr_get(units, i);
        if (is(get(unit, "unit_id"), id)) return get(unit, "unit_id");
    }
    (void)problem(x, BC_INVALID_INPUT, "UNKNOWN_UNIT", "Required unit is absent from the frozen policy");
    return NULL;
}

static BcStatus projection_hash(WholeLife *x, yyjson_val *source, const char *const *exclude,
                                 size_t excluded, char hash[65]) {
    yyjson_mut_val *value = obj(x);
    yyjson_obj_iter it = yyjson_obj_iter_with(source);
    yyjson_val *key;
    while (x->status == BC_OK && (key = yyjson_obj_iter_next(&it))) {
        bool omit = false;
        for (size_t i = 0; i < excluded; ++i) omit |= is(key, exclude[i]);
        if (!omit) copy_field(x, value, str(key), yyjson_obj_iter_get_val(key));
    }
    return mutable_hash(x, value, "record", hash);
}
static BcStatus reference_walk(WholeLife *x, yyjson_val *v, size_t depth) {
    if (!step(x)) return x->status;
    if (depth > 64)
        return problem(x, BC_RESOURCE_LIMIT, "CALCULATION_DEPTH_LIMIT", "Extension references exceed nesting limit");
    if (yyjson_is_arr(v)) {
        for (size_t i = 0; i < yyjson_arr_size(v) && x->status == BC_OK; ++i)
            (void)reference_walk(x, yyjson_arr_get(v, i), depth + 1);
        return x->status;
    }
    if (!yyjson_is_obj(v)) return BC_OK;
    if (yyjson_obj_size(v) == 2 && get(v, "definition") && get(v, "id"))
        (void)resolve_entity(x, v);
    if (yyjson_obj_size(v) == 2 && get(v, "definition") && get(v, "revision"))
        (void)base_record(x, v);
    if (is(get(v, "state"), "known") && get(v, "quantity_kind")) {
        yyjson_val *unit = lookup(x, get(x->policy, "units"), "unit_id", get(v, "unit_id"));
        if (!unit) return problem(x, BC_INVALID_INPUT, "UNKNOWN_UNIT", "Known quantity uses an unknown unit");
        const char *kind = str(get(v, "quantity_kind"));
        if (strcmp(kind, "factor_activity") && strcmp(kind, "equipment_size") &&
            strcmp(kind, "fuel_activity") && strcmp(kind, "thermal_bridge") &&
            !eq(get(v, "quantity_kind"), get(unit, "quantity_kind")))
            return problem(x, BC_INVALID_INPUT, "UNIT_DIMENSION_MISMATCH", "Known quantity has the wrong unit dimension");
    }
    if (get(v, "registry_revision_id") && get(v, "module_id")) {
        if (!eq(get(v, "registry_revision_id"), get(x->registry, "id")) ||
            !lookup(x, get(x->registry, "modules"), "module_id", get(v, "module_id")))
            return problem(x, BC_INVALID_INPUT, "MODULE_REFERENCE_MISMATCH", "Reporting module is not in the pinned registry");
    }
    yyjson_obj_iter it = yyjson_obj_iter_with(v);
    yyjson_val *key;
    while (x->status == BC_OK && (key = yyjson_obj_iter_next(&it)))
        (void)reference_walk(x, yyjson_obj_iter_get_val(key), depth + 1);
    return x->status;
}
static int instant_compare(yyjson_val *left, yyjson_val *right) {
    /* Both timestamps have already passed the strict schema format and Z suffix.
     * Compare fixed-width calendar fields, then decimal fractions with zero pad. */
    const char *a = str(left), *b = str(right);
    if (yyjson_get_len(left) < 20 || yyjson_get_len(right) < 20) return 0;
    int comparison = memcmp(a, b, 10);
    if (!comparison) comparison = memcmp(a + 11, b + 11, 8);
    if (comparison) return comparison;
    size_t na = a[19] == '.' ? yyjson_get_len(left) - 21 : 0;
    size_t nb = b[19] == '.' ? yyjson_get_len(right) - 21 : 0;
    size_t count = na > nb ? na : nb;
    for (size_t i = 0; i < count; ++i) {
        char da = i < na ? a[20 + i] : '0', db = i < nb ? b[20 + i] : '0';
        if (da != db) return (da > db) ? 1 : -1;
    }
    return 0;
}
static bool interval_valid(WholeLife *x, yyjson_val *interval) {
    if (instant_compare(get(interval, "start"), get(interval, "end")) >= 0) {
        (void)problem(x, BC_INVALID_INPUT, "INVALID_ENERGY_INTERVAL", "Half-open activity interval must have positive duration");
        return false;
    }
    return true;
}
static bool interval_overlap(yyjson_val *a, yyjson_val *b) {
    return instant_compare(get(a, "start"), get(b, "end")) < 0 &&
           instant_compare(get(b, "start"), get(a, "end")) < 0;
}
static bool intersects(WholeLife *x, yyjson_val *a, yyjson_val *b) {
    if (!yyjson_arr_size(a) || !yyjson_arr_size(b)) return true;
    for (size_t i = 0; i < yyjson_arr_size(a); ++i)
        if (has(x, b, yyjson_arr_get(a, i))) return true;
    return false;
}
static BcStatus carrier_basis(WholeLife *x, yyjson_val *id, yyjson_val *basis) {
    if (!yyjson_is_str(id))
        return problem(x, BC_INVALID_INPUT, "SELECTED_INPUT_UNRESOLVED", "Selected carrier is unresolved");
    yyjson_val *carrier = lookup(x, get(get(x->policy, "energy_carrier_registry"), "carriers"), "carrier_id", id);
    if (!carrier)
        return problem(x, BC_INVALID_INPUT, "UNKNOWN_ENERGY_CARRIER", "Carrier is not in the frozen registry");
    if (present(basis) && (!yyjson_is_str(basis) || !has(x, get(carrier, "permitted_energy_bases"), basis)))
        return problem(x, BC_INVALID_INPUT, "ENERGY_BASIS_NOT_PERMITTED", "Carrier does not permit the selected energy basis");
    return x->status;
}
static BcStatus accepted_model(WholeLife *x, yyjson_val *energy, bool demand) {
    yyjson_val *model = resolve_entity(x, get(energy, "model_ref"));
    if (!model) return x->status;
    if (!eq(get(model, "model_input_hash"), get(energy, "model_input_hash")))
        return problem(x, BC_INVALID_INPUT, "STALE_ENERGY_MODEL", "Energy result is pinned to another model input");
    if (!is(get(model, "review_state"), "accepted") || is(get(get(model, "diagnostics"), "state"), "rejected"))
        return problem(x, BC_INVALID_INPUT, "SELECTED_MODEL_UNREVIEWED", "Selected energy model is not accepted");
    yyjson_val *review = resolve_entity(x, get(model, "review_ref"));
    if (!review || !is(get(review, "decision"), "accepted") ||
        !eq(get(get(review, "reviewed_subject"), "id"), get(model, "id")) ||
        !is(get(get(review, "reviewed_subject"), "definition"), "OperationalModelRevision") ||
        !has(x, get(review, "dependency_hashes"), get(model, "model_input_hash")))
        return problem(x, BC_INVALID_INPUT, "SELECTED_MODEL_UNREVIEWED", "Model review is not bound to the selected model");
    static const char *const excluded[] = {"review_ref"};
    char hash[65];
    (void)projection_hash(x, model, excluded, 1, hash);
    if (x->status == BC_OK && !is(get(review, "interpreted_value_hash"), hash))
        return problem(x, BC_INVALID_INPUT, "MODEL_REVIEW_BINDING_MISMATCH", "Model review interpreted value does not match");
    if ((demand && !is(get(get(energy, "coverage"), "energy_boundary"), "service_output")) ||
        (!demand && is(get(get(energy, "coverage"), "energy_boundary"), "service_output")))
        return problem(x, BC_INVALID_INPUT, "DEMAND_BOUNDARY_MISMATCH", "Useful demand and delivered energy boundaries differ");
    if (!is(get(get(energy, "quantity"), "state"), "known"))
        return problem(x, BC_INVALID_INPUT, "REQUIRED_VALUE_MISSING", "Selected energy quantity is not known");
    return x->status;
}
static BcStatus verify_source_snapshot(WholeLife *x) {
    yyjson_val *source = get(x->bundle, "base_calculation_snapshot");
    if (!eq(get(source, "input_bundle"), x->core))
        return problem(x, BC_INVALID_INPUT, "BASE_CALCULATION_INPUT_MISMATCH", "Embedded source snapshot uses another frozen input");
    if (!eq(get(source, "workspace_id"), get(x->core, "workspace_id")) ||
        !pinned(get(get(source, "publication_guard"), "expected_scenario_revision"), get(x->core, "scenario_revision")))
        return problem(x, BC_INVALID_INPUT, "BASE_CALCULATION_INPUT_MISMATCH", "Source snapshot publication scope differs from its frozen input");
    if (seal(x, BC_CANONICAL_BASE, source, "result", "result_hash") != BC_OK) return x->status;
    BcJson checked = {0};
    BcCalculationDiagnostics diagnostics = {0};
    BcCalculationLimits remaining = x->limits;
    remaining.max_operations -= x->diagnostics.decimal_operations;
    remaining.max_reference_checks -= x->diagnostics.reference_checks;
    x->status = bc_calculate_base_ex(x->a, x->schemas, x->core, x->metadata, &remaining,
                                       &diagnostics, &checked, x->error);
    x->diagnostics.decimal_operations += diagnostics.decimal_operations;
    x->diagnostics.reference_checks += diagnostics.reference_checks;
    x->diagnostics.decimal_status |= diagnostics.decimal_status;
    if (x->status != BC_OK) return x->status;
    yyjson_val *expected = get(yyjson_doc_get_root(checked.doc), "lines"), *lines = get(source, "lines");
    size_t expected_count = yyjson_arr_size(expected);
    bool *used = bc_alloc(x->a, expected_count ? expected_count : 1);
    if (!used) { bc_json_free(&checked); return no_memory(x); }
    memset(used, 0, expected_count);
    if (yyjson_arr_size(expected) != yyjson_arr_size(lines))
        (void)problem(x, BC_INVALID_INPUT, "BASE_LINE_SELECTION_MISMATCH", "Source ledger omits or adds selected core contributions");
    static const char *const identity[] = {"physical_flow_id", "event_id", "scope_id", "material_use_id",
                                          "report_set_id", "factor_observation_id", "method_revision_id", "indicator_id"};
    static const char *const numeric[] = {"activity", "result_kgco2e", "event_time_years", "covered_module_ids",
                                          "module_registry_revision_id", "reporting_module_id"};
    for (size_t i = 0; i < yyjson_arr_size(lines) && x->status == BC_OK; ++i) {
        yyjson_val *line = yyjson_arr_get(lines, i), *match = NULL;
        for (size_t j = 0; j < yyjson_arr_size(expected); ++j) {
            if (!step(x)) break;
            yyjson_val *candidate = yyjson_arr_get(expected, j);
            bool same = true;
            for (size_t k = 0; k < sizeof(identity) / sizeof(identity[0]); ++k)
                same &= bc_json_equal(get(line, identity[k]), get(candidate, identity[k]));
            if (same) {
                if (used[j]) {
                    (void)problem(x, BC_INVALID_INPUT, "BASE_LINE_SELECTION_MISMATCH", "Source snapshot repeats one selected physical contribution");
                    break;
                }
                used[j] = true; match = candidate;
            }
        }
        if (!match) {
            (void)problem(x, BC_INVALID_INPUT, "BASE_LINE_SOURCE_MISMATCH", "Source ledger contribution is not selected by the core input");
            break;
        }
        for (size_t k = 0; k < sizeof(numeric) / sizeof(numeric[0]); ++k)
            if (!eq(get(line, numeric[k]), get(match, numeric[k])))
                (void)problem(x, BC_INVALID_INPUT, "BASE_LINE_ARITHMETIC_MISMATCH", "Source ledger differs from its original core numeric policy");
        yyjson_mut_val *key = arr(x);
        static const char *const key_names[] = {"physical_flow_id", "event_id", "scope_id", "material_use_id",
            "coverage_key", "report_set_id", "reporting_module_id", "method_revision_id", "indicator_id", "factor_observation_id"};
        for (size_t k = 0; k < sizeof(key_names) / sizeof(key_names[0]) && x->status == BC_OK; ++k) {
            yyjson_val *v = get(line, key_names[k]);
            push(x, key, v ? clone(x, v) : yyjson_mut_null(x->doc));
        }
        if (x->status == BC_OK) {
            yyjson_alc a = {x->a->allocate, x->a->resize, x->a->release, x->a->context};
            yyjson_doc *preimage = yyjson_mut_val_imut_copy(key, &a);
            if (!preimage) (void)no_memory(x);
            else {
                BcString encoded = {0}; char hash[65];
                x->status = bc_canonical_encode(x->a, BC_CANONICAL_JSON, yyjson_doc_get_root(preimage), "", &encoded, x->error);
                if (x->status == BC_OK) x->status = bc_sha256(encoded.data, encoded.len, hash, x->error);
                if (x->status == BC_OK && !is(get(line, "stable_line_key"), hash))
                    (void)problem(x, BC_INVALID_INPUT, "BASE_STABLE_LINE_KEY_MISMATCH", "Source base semantic line key is invalid");
                bc_string_free(&encoded); yyjson_doc_free(preimage);
            }
        }
    }
    bc_free(x->a, used);
    bc_json_free(&checked);
    return x->status;
}
static BcStatus initial_validation(WholeLife *x) {
    x->status = bc_schema_validate(x->schemas, "whole_life", "ExtensionInputBundle", x->bundle, x->error);
    if (x->status != BC_OK) return x->status;
    x->core = get(x->bundle, "base_bundle"); x->policy = get(x->bundle, "policy");
    x->plan = get(x->bundle, "calculation_plan");
    x->registry = get(get(x->core, "methodology_profile"), "module_registry");
    if (!is(get(x->bundle, "purpose"), "calculation_input"))
        return problem(x, BC_INVALID_INPUT, "DRAFT_BUNDLE_NOT_CALCULABLE", "Draft validation input cannot produce numeric output");
    if (!eq(get(x->bundle, "workspace_id"), get(x->core, "workspace_id")) ||
        !eq(get(x->bundle, "project_id"), get(x->core, "project_id")))
        return problem(x, BC_INVALID_INPUT, "PROJECT_SCOPE_MISMATCH", "Extension and base project scopes differ");
    yyjson_val *scenario = get(x->bundle, "scenario_revision"), *state = get(scenario, "state");
    if (!eq(get(scenario, "project_id"), get(x->bundle, "project_id")) ||
        !eq(get(scenario, "workspace_id"), get(x->bundle, "workspace_id")))
        return problem(x, BC_INVALID_INPUT, "PROJECT_SCOPE_MISMATCH", "Scenario scope differs");
    yyjson_val *base_pin = get(state, "base_pin");
    if (!pinned(get(base_pin, "scenario_revision_ref"), get(x->core, "scenario_revision")) ||
        !eq(get(base_pin, "base_input_hash"), get(x->core, "input_hash")))
        return problem(x, BC_INVALID_INPUT, "BASE_PIN_MISMATCH", "Scenario base pin differs from embedded base input");
    if (!pinned(get(state, "policy_ref"), x->policy) ||
        !pinned(get(x->policy, "base_methodology_profile_ref"), get(x->core, "methodology_profile")))
        return problem(x, BC_INVALID_INPUT, "PROFILE_PIN_MISMATCH", "Scenario policy or base profile pin differs");
    yyjson_val *allowed_method = lookup(x, get(get(x->core, "methodology_profile"), "allowed_methods"),
        "method_revision_id", get(get(x->policy, "method"), "method_revision_id"));
    if (!allowed_method || !eq(allowed_method, get(x->policy, "method")))
        return problem(x, BC_INVALID_INPUT, "METHOD_MISMATCH", "Extension policy method is not allowed by the pinned base profile");
    if (seal(x, BC_CANONICAL_WHOLE_LIFE, x->policy, "record", "content_hash") != BC_OK ||
        seal(x, BC_CANONICAL_WHOLE_LIFE, scenario, "record", "content_hash") != BC_OK ||
        seal(x, BC_CANONICAL_WHOLE_LIFE, state, "state", "state_hash") != BC_OK ||
        seal(x, BC_CANONICAL_WHOLE_LIFE, x->bundle, "input", "input_hash") != BC_OK)
        return x->status;
    yyjson_val *resources = get(x->bundle, "resource_revisions"), *refs = get(state, "resource_revision_refs");
    if (yyjson_arr_size(resources) != yyjson_arr_size(refs))
        return problem(x, BC_INVALID_INPUT, "RESOURCE_PIN_MISMATCH", "Scenario resource pins and embedded resources differ");
    for (size_t i = 0; i < yyjson_arr_size(resources) && x->status == BC_OK; ++i) {
        yyjson_val *resource = yyjson_arr_get(resources, i);
        if (!eq(get(resource, "workspace_id"), get(x->bundle, "workspace_id")) ||
            !eq(get(resource, "project_id"), get(x->bundle, "project_id")))
            return problem(x, BC_INVALID_INPUT, "PROJECT_SCOPE_MISMATCH", "Resource scope differs");
        (void)seal(x, BC_CANONICAL_WHOLE_LIFE, resource, "record", "content_hash");
        yyjson_val *ref = lookup(x, refs, "resource_type", get(resource, "resource_type"));
        if (!ref || !pinned(get(ref, "revision"), resource))
            return problem(x, BC_INVALID_INPUT, "RESOURCE_PIN_MISMATCH", "Resource is not pinned by the scenario");
        for (size_t j = 0; j < i; ++j)
            if (eq(get(resource, "resource_type"), get(yyjson_arr_get(resources, j), "resource_type")))
                return problem(x, BC_INVALID_INPUT, "DUPLICATE_RESOURCE_TYPE", "Resource type is duplicated");
    }
    yyjson_val *required = get(x->bundle, "required_resource_types");
    for (size_t i = 0; i < yyjson_arr_size(required); ++i)
        if (!lookup(x, resources, "resource_type", yyjson_arr_get(required, i)))
            return problem(x, BC_INVALID_INPUT, "MISSING_REQUIRED_RESOURCE", "Required resource is not frozen");
    yyjson_val *context = get(x->policy, "decimal_context");
    if (!number_equals(x, bc_json_number(get(context, "precision")), (BcStringView){"28", 2}) ||
        !is(get(context, "rounding"), "ROUND_HALF_EVEN") ||
        !number_equals(x, bc_json_number(get(context, "emax")), (BcStringView){"999999", 6}) ||
        !number_equals(x, bc_json_number(get(context, "emin")), (BcStringView){"-999999", 7}) ||
        !number_equals(x, bc_json_number(get(context, "clamp")), (BcStringView){"0", 1}))
        return problem(x, BC_CAPABILITY_UNAVAILABLE, "DECIMAL_CONTEXT_UNSUPPORTED", "Whole-life decimal context is unsupported");
    if (verify_source_snapshot(x) != BC_OK) return x->status;
    (void)reference_walk(x, resources, 0);
    (void)reference_walk(x, x->plan, 0);
    (void)reference_walk(x, get(x->policy, "module_mappings"), 0);
    yyjson_val *carriers = get(get(x->policy, "energy_carrier_registry"), "carriers");
    for (size_t i = 0; i < yyjson_arr_size(carriers); ++i) {
        yyjson_val *carrier = yyjson_arr_get(carriers, i), *bases = get(carrier, "permitted_energy_bases");
        for (size_t j = 0; j < i; ++j)
            if (eq(get(carrier, "carrier_id"), get(yyjson_arr_get(carriers, j), "carrier_id")))
                return problem(x, BC_INVALID_INPUT, "DUPLICATE_ENERGY_CARRIER", "Carrier ID is duplicated");
        for (size_t j = 0; j < yyjson_arr_size(bases); ++j) {
            yyjson_val *basis = yyjson_arr_get(bases, j), *kind = get(carrier, "kind");
            bool allowed = (is(kind, "electricity") && is(basis, "electricity_delivered")) ||
                           (is(kind, "fuel") && (is(basis, "LHV") || is(basis, "HHV"))) ||
                           (is(kind, "district_heat") && is(basis, "district_heat_delivered")) ||
                           (is(kind, "district_cooling") && is(basis, "district_cooling_delivered"));
            if (!allowed) return problem(x, BC_INVALID_INPUT, "CARRIER_KIND_BASIS_MISMATCH", "Carrier kind does not permit basis");
        }
    }
    yyjson_val *units = get(x->policy, "units");
    for (size_t i = 0; i < yyjson_arr_size(units); ++i)
        for (size_t j = 0; j < i; ++j) {
            if (!step(x)) return x->status;
            if (eq(get(yyjson_arr_get(units, i), "unit_id"), get(yyjson_arr_get(units, j), "unit_id")))
                return problem(x, BC_INVALID_INPUT, "DUPLICATE_UNIT", "Unit ID is duplicated");
        }
    return x->status;
}

static BcStatus tolerance(WholeLife *x, BcStringView left, BcStringView right, yyjson_val *bound,
                          const char *code) {
    BcString difference = {0};
    (void)math(x, BC_DECIMAL_SUBTRACT, left, right, &difference);
    if (x->status == BC_OK) {
        BcStringView absolute = view(&difference);
        if (absolute.len && absolute.data[0] == '-') { ++absolute.data; --absolute.len; }
        int comparison = 0;
        x->status = bc_decimal_compare_numbers(absolute, bc_json_string(bound), &comparison, x->error);
        if (x->status == BC_OK && comparison > 0)
            (void)problem(x, BC_INVALID_INPUT, code, "Physical balance exceeds the pinned tolerance");
    }
    bc_string_free(&difference);
    return x->status;
}
static void accumulate(WholeLife *x, BcString *total, BcStringView value, bool subtract) {
    BcString next = {0};
    (void)math(x, subtract ? BC_DECIMAL_SUBTRACT : BC_DECIMAL_ADD, view(total), value, &next);
    bc_string_free(total); *total = next;
}
static void zero(WholeLife *x, BcString *out) {
    *out = (BcString){0};
    if (x->status == BC_OK)
        x->status = bc_decimal_normalize_number(x->a, (BcStringView){"0", 1}, out, x->error);
}
static void positive_source(WholeLife *x, yyjson_val *quantity) {
    if (is(get(quantity, "state"), "known") && number_sign(x, get(quantity, "value")) < 0)
        (void)problem(x, BC_INVALID_INPUT, "NEGATIVE_PHYSICAL_ACTIVITY", "Physical source quantities must be nonnegative");
}
static BcStatus validate_model(WholeLife *x, yyjson_val *model) {
    yyjson_mut_val *projection = obj(x);
    const char *const names[] = {"dependency_refs", "external_input_manifest", "use_assumption_refs"};
    const char *const targets[] = {"dependencies", "external_input_manifest", "use_assumption_refs"};
    for (size_t i = 0; i < 3; ++i) copy_field(x, projection, targets[i], get(model, names[i]));
    char hash[65];
    (void)mutable_hash(x, projection, "record", hash);
    if (x->status == BC_OK && !is(get(model, "model_input_hash"), hash))
        return problem(x, BC_INVALID_INPUT, "MODEL_INPUT_HASH_MISMATCH", "Model inputs do not match their frozen hash");
    if (is(get(model, "model_kind"), "simulation_adapter")) {
        yyjson_val *building = resolve_entity(x, get(model, "building_description_ref"));
        if (!building || !yyjson_arr_size(get(building, "zone_refs")) || !present(get(building, "climate_ref")))
            return problem(x, BC_INVALID_INPUT, "SIMULATION_INPUT_MISSING", "Simulation model lacks its required building or climate input");
    }
    return x->status;
}
static BcStatus validate_conversion(WholeLife *x, yyjson_val *conversion) {
    yyjson_val *demand = resolve_entity(x, get(conversion, "demand_ref"));
    yyjson_val *allocations = get(conversion, "allocations");
    BcString shares = {0}; zero(x, &shares);
    for (size_t i = 0; i < yyjson_arr_size(allocations) && x->status == BC_OK; ++i) {
        yyjson_val *allocation = yyjson_arr_get(allocations, i);
        accumulate(x, &shares, bc_json_string(get(allocation, "share_of_useful_demand")), false);
        yyjson_val *output = resolve_entity(x, get(allocation, "output_ref"));
        if (!output) break;
        for (size_t j = 0; j < i; ++j)
            if (eq(get(allocation, "output_ref"), get(yyjson_arr_get(allocations, j), "output_ref")))
                (void)problem(x, BC_INVALID_INPUT, "DUPLICATE_DEMAND_OUTPUT", "Demand conversion repeats an output");
        (void)carrier_basis(x, get(allocation, "carrier_id"), get(allocation, "energy_basis"));
        if (!eq(get(output, "carrier_id"), get(allocation, "carrier_id")))
            (void)problem(x, BC_INVALID_INPUT, "DEMAND_CARRIER_MISMATCH", "Demand allocation changes the output carrier");
        if (!eq(get(output, "energy_basis"), get(allocation, "energy_basis")))
            (void)problem(x, BC_INVALID_INPUT, "DEMAND_ENERGY_BASIS_MISMATCH", "Demand allocation changes the output energy basis");
        yyjson_val *oc = get(output, "coverage"), *dc = get(demand, "coverage");
        yyjson_val *systems = get(oc, "system_ids");
        if (!is(get(output, "source_kind"), "derived_from_demand") ||
            !eq(get(get(output, "conversion_ref"), "id"), get(conversion, "id")) ||
            !eq(get(oc, "service_id"), get(allocation, "service_id")) ||
            !eq(get(oc, "service_id"), get(dc, "service_id")) ||
            yyjson_arr_size(systems) != 1 ||
            !eq(yyjson_arr_get(systems, 0), get(get(allocation, "system_ref"), "id")) ||
            !eq(get(oc, "interval"), get(dc, "interval")))
            (void)problem(x, BC_INVALID_INPUT, "DEMAND_OUTPUT_SCOPE_MISMATCH", "Demand output does not preserve its allocated physical and time scope");
        if (yyjson_arr_size(get(oc, "zone_ids")) != yyjson_arr_size(get(dc, "zone_ids")))
            (void)problem(x, BC_INVALID_INPUT, "DEMAND_OUTPUT_SCOPE_MISMATCH", "Demand output zones differ");
        for (size_t j = 0; j < yyjson_arr_size(get(oc, "zone_ids")); ++j)
            if (!has(x, get(dc, "zone_ids"), yyjson_arr_get(get(oc, "zone_ids"), j)))
                (void)problem(x, BC_INVALID_INPUT, "DEMAND_OUTPUT_SCOPE_MISMATCH", "Demand output zones differ");
        if (is(get(get(demand, "quantity"), "state"), "known") &&
            is(get(get(output, "quantity"), "state"), "known") &&
            is(get(get(allocation, "efficiency"), "state"), "known")) {
            BcString useful = {0}, share = {0}, efficiency = {0}, expected = {0};
            (void)convert(x, get(demand, "quantity"), get(get(output, "quantity"), "unit_id"), &useful);
            if (x->status == BC_OK)
                (void)math(x, BC_DECIMAL_MULTIPLY, view(&useful), bc_json_string(get(allocation, "share_of_useful_demand")), &share);
            if (x->status == BC_OK) (void)convert(x, get(allocation, "efficiency"), unit_id(x, "1"), &efficiency);
            if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(&share), view(&efficiency), &expected);
            if (x->status == BC_OK && !number_equals(x, view(&expected), bc_json_string(get(get(output, "quantity"), "value"))))
                (void)problem(x, BC_INVALID_INPUT, "DEMAND_CONVERSION_MISMATCH", "Delivered energy differs from useful-demand share divided by seasonal efficiency");
            bc_string_free(&useful); bc_string_free(&share); bc_string_free(&efficiency); bc_string_free(&expected);
        }
    }
    if (x->status == BC_OK && !number_equals(x, view(&shares), (BcStringView){"1", 1}))
        (void)problem(x, BC_INVALID_INPUT, "DEMAND_SHARES_MISMATCH", "Demand allocation shares must sum to one");
    bc_string_free(&shares);
    return x->status;
}
static BcStatus validate_energy(WholeLife *x, yyjson_val *energy, bool demand) {
    yyjson_val *coverage = get(energy, "coverage");
    if (!interval_valid(x, get(coverage, "interval"))) return x->status;
    bool selected = yyjson_get_bool(get(coverage, "selected_for_calculation"));
    if (selected && accepted_model(x, energy, demand) != BC_OK) return x->status;
    positive_source(x, get(energy, "quantity"));
    if (demand) {
        if (selected) {
            yyjson_val *conversion = resolve_entity(x, get(energy, "conversion_allocation_ref"));
            if (!conversion || !eq(get(get(conversion, "demand_ref"), "id"), get(energy, "id")))
                return problem(x, BC_INVALID_INPUT, "DEMAND_OUTPUT_SCOPE_MISMATCH", "Demand does not pin its own conversion");
        }
        return x->status;
    }
    if (yyjson_is_str(get(energy, "carrier_id")))
        (void)carrier_basis(x, get(energy, "carrier_id"), get(energy, "energy_basis"));
    else if (selected)
        return problem(x, BC_INVALID_INPUT, "SELECTED_INPUT_UNRESOLVED", "Selected energy carrier is unresolved");
    if (selected) {
        yyjson_val *factor = resolve_entity(x, get(energy, "factor_ref"));
        if (!factor) return x->status;
        if (!is(get(factor, "factor_kind"), "energy"))
            return problem(x, BC_INVALID_INPUT, "ENERGY_FACTOR_KIND_MISMATCH", "Delivered energy requires an energy factor");
        if (!has(x, get(factor, "applicable_carrier_ids"), get(energy, "carrier_id")))
            return problem(x, BC_INVALID_INPUT, "ENERGY_FACTOR_CARRIER_MISMATCH", "Energy factor applies to another carrier");
        if (!eq(get(factor, "energy_basis"), get(energy, "energy_basis")))
            return problem(x, BC_INVALID_INPUT, "ENERGY_FACTOR_BASIS_MISMATCH", "Energy factor uses another energy basis");
    }
    if (present(get(energy, "source_intensity_ref"))) {
        yyjson_val *intensity = resolve_entity(x, get(energy, "source_intensity_ref"));
        yyjson_val *area = resolve_entity(x, get(intensity, "area_ref"));
        if (intensity && area && is(get(get(intensity, "value"), "state"), "known") &&
            is(get(get(area, "value"), "state"), "known") && is(get(get(energy, "quantity"), "state"), "known")) {
            BcString product = {0}, expected = {0};
            (void)math(x, BC_DECIMAL_MULTIPLY, bc_json_string(get(get(intensity, "value"), "value")),
                       bc_json_string(get(get(area, "value"), "value")), &product);
            if (x->status == BC_OK)
                (void)math(x, BC_DECIMAL_MULTIPLY, view(&product), bc_json_string(get(intensity, "time_basis_years")), &expected);
            if (x->status == BC_OK && !number_equals(x, view(&expected), bc_json_string(get(get(energy, "quantity"), "value"))))
                (void)problem(x, BC_INVALID_INPUT, "INTENSITY_CONVERSION_MISMATCH", "Energy intensity times area and duration differs from absolute energy");
            bc_string_free(&product); bc_string_free(&expected);
        }
    }
    return x->status;
}
static BcStatus sort_movements(WholeLife *x, yyjson_val **moves, size_t count) {
    /* Equal-time movements retain their explicit frozen sequence. Decimal
     * comparison errors must propagate; a qsort callback cannot do that. */
    for (size_t i = 1; i < count && x->status == BC_OK; ++i) {
        yyjson_val *current = moves[i]; size_t position = i;
        while (position) {
            if (!step(x)) return x->status;
            int comparison = 0;
            x->status = bc_decimal_compare_numbers(bc_json_string(get(moves[position - 1], "time_years")),
                bc_json_string(get(current, "time_years")), &comparison, x->error);
            if (x->status != BC_OK || comparison <= 0) break;
            moves[position] = moves[position - 1]; --position;
        }
        moves[position] = current;
    }
    return x->status;
}
static BcStatus validate_refrigerant(WholeLife *x, yyjson_val *inventory) {
    yyjson_val *refs = get(inventory, "movements");
    size_t count = yyjson_arr_size(refs), bytes = 0;
    if (!bc_size_multiply(count, sizeof(yyjson_val *), &bytes))
        return problem(x, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "Refrigerant movement count overflow");
    yyjson_val **moves = bc_alloc(x->a, bytes ? bytes : 1);
    if (!moves) return no_memory(x);
    bool known = is(get(get(inventory, "initial_charge"), "state"), "known") &&
                 is(get(get(inventory, "closing_stock"), "state"), "known");
    for (size_t i = 0; i < count; ++i) {
        moves[i] = resolve_entity(x, yyjson_arr_get(refs, i));
        known &= moves[i] && is(get(get(moves[i], "mass"), "state"), "known");
        for (size_t j = 0; j < i; ++j)
            if (eq(yyjson_arr_get(refs, i), yyjson_arr_get(refs, j)))
                (void)problem(x, BC_INVALID_INPUT, "DUPLICATE_REFRIGERANT_MOVEMENT", "Inventory repeats a physical movement");
    }
    if (known && x->status == BC_OK) {
        (void)sort_movements(x, moves, count);
        BcString stock = {0}, closing = {0};
        (void)convert(x, get(inventory, "initial_charge"), unit_id(x, "kg"), &stock);
        for (size_t i = 0; i < count && x->status == BC_OK; ++i) {
            BcString amount = {0};
            (void)convert(x, get(moves[i], "mass"), unit_id(x, "kg"), &amount);
            if (x->status == BC_OK)
                accumulate(x, &stock, view(&amount), !is(get(moves[i], "movement_kind"), "topup") &&
                                                    !is(get(moves[i], "movement_kind"), "other_inflow"));
            int sign = 0;
            if (x->status == BC_OK)
                x->status = bc_decimal_compare_numbers(view(&stock), (BcStringView){"0", 1}, &sign, x->error);
            if (sign < 0) (void)problem(x, BC_INVALID_INPUT, "NEGATIVE_REFRIGERANT_STOCK", "Physical refrigerant inventory becomes negative");
            bc_string_free(&amount);
        }
        if (x->status == BC_OK) (void)convert(x, get(inventory, "closing_stock"), unit_id(x, "kg"), &closing);
        if (x->status == BC_OK)
            (void)tolerance(x, view(&stock), view(&closing), get(inventory, "balance_tolerance_kg"), "REFRIGERANT_BALANCE_MISMATCH");
        bc_string_free(&stock); bc_string_free(&closing);
    }
    bc_free(x->a, moves);
    return x->status;
}
static BcStatus validate_treatment(WholeLife *x, yyjson_val *flow) {
    yyjson_val *refs = get(flow, "output_refs");
    if (!yyjson_arr_size(refs) || !is(get(get(flow, "output_mass"), "state"), "known")) return x->status;
    BcString output = {0}, total = {0}, secondary = {0};
    (void)convert(x, get(flow, "output_mass"), unit_id(x, "kg"), &output);
    zero(x, &total); zero(x, &secondary);
    for (size_t i = 0; i < yyjson_arr_size(refs) && x->status == BC_OK; ++i) {
        yyjson_val *child = resolve_entity(x, yyjson_arr_get(refs, i));
        if (!child) break;
        if (!eq(get(get(child, "parent_flow_ref"), "id"), get(flow, "id")))
            (void)problem(x, BC_INVALID_INPUT, "TREATMENT_PARENT_MISMATCH", "Treatment child is bound to another parent");
        BcString input = {0}, expected = {0};
        if (x->status == BC_OK) (void)convert(x, get(child, "input_mass"), unit_id(x, "kg"), &input);
        if (x->status == BC_OK) {
            accumulate(x, &total, view(&input), false);
            if (is(get(child, "stage_kind"), "secondary_output")) accumulate(x, &secondary, view(&input), false);
            (void)math(x, BC_DECIMAL_MULTIPLY, view(&output), bc_json_string(get(child, "stage_fraction")), &expected);
        }
        if (x->status == BC_OK && !number_equals(x, view(&input), view(&expected)))
            (void)problem(x, BC_INVALID_INPUT, "TREATMENT_DENOMINATOR_MISMATCH", "Treatment child fraction is not based on parent output");
        bc_string_free(&input); bc_string_free(&expected);
    }
    if (x->status == BC_OK)
        (void)tolerance(x, view(&total), view(&output), get(flow, "tolerance_kg"), "TREATMENT_BALANCE_MISMATCH");
    if (x->status == BC_OK && present(get(flow, "processing_yield"))) {
        BcString input = {0}, expected = {0};
        (void)convert(x, get(flow, "input_mass"), unit_id(x, "kg"), &input);
        if (x->status == BC_OK)
            (void)math(x, BC_DECIMAL_MULTIPLY, view(&input), bc_json_string(get(flow, "processing_yield")), &expected);
        if (x->status == BC_OK && !number_equals(x, view(&secondary), view(&expected)))
            (void)problem(x, BC_INVALID_INPUT, "TREATMENT_YIELD_MISMATCH", "Secondary output differs from the pinned processing yield");
        bc_string_free(&input); bc_string_free(&expected);
    }
    bc_string_free(&output); bc_string_free(&total); bc_string_free(&secondary);
    return x->status;
}
/* Missing operands remain unknown. Only a fully known physical balance can
 * assert conservation; selected reuse/rainwater additionally requires it below. */
static bool water_balance_known(yyjson_val *balance) {
    static const char *const names[] = {"opening_stock", "inflow", "outflow", "losses", "closing_stock"};
    if (!present(balance)) return false;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (!is(get(get(balance, names[i]), "state"), "known")) return false;
    return true;
}
static BcStatus validate_water(WholeLife *x, yyjson_val *water) {
    yyjson_val *interval = get(water, "interval"), *balance = get(water, "reuse_balance");
    if (instant_compare(get(interval, "start"), get(interval, "end")) >= 0)
        return problem(x, BC_INVALID_INPUT, "INVALID_WATER_INTERVAL", "Water activity interval must have positive duration");
    if (!water_balance_known(balance)) return x->status;
    static const char *const names[] = {"opening_stock", "inflow", "outflow", "losses", "closing_stock"};
    BcString residual = {0};
    zero(x, &residual);
    yyjson_val *target = unit_id(x, "m3_water");
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && x->status == BC_OK; ++i) {
        BcString amount = {0};
        (void)convert(x, get(balance, names[i]), target, &amount);
        if (x->status == BC_OK) accumulate(x, &residual, view(&amount), i >= 2);
        bc_string_free(&amount);
    }
    if (x->status == BC_OK)
        (void)tolerance(x, view(&residual), (BcStringView){"0", 1}, get(balance, "tolerance_m3"), "WATER_BALANCE_MISMATCH");
    bc_string_free(&residual);
    return x->status;
}
static BcStatus selected_water_balance(WholeLife *x, yyjson_val *water) {
    if (!is(get(water, "source_type"), "reuse") && !is(get(water, "source_type"), "rainwater"))
        return x->status;
    yyjson_val *balance = get(water, "reuse_balance");
    if (!present(balance))
        return problem(x, BC_INVALID_INPUT, "WATER_REUSE_BALANCE_REQUIRED", "Selected reuse or rainwater requires an explicit water balance");
    if (!water_balance_known(balance))
        return problem(x, BC_INVALID_INPUT, "WATER_REUSE_BALANCE_UNAVAILABLE", "Selected reuse or rainwater balance has unknown operands");
    return x->status;
}
/* exact_interval joins a pinned constant factor to contained activity instants.
 * Static explicit scenarios retain their declared applicability policy. This
 * does not interpolate factors or assert a verified subannual simulation. */
static BcStatus factor_temporal_applicability(WholeLife *x, yyjson_val *factor, yyjson_val *activity) {
    if (!is(get(factor, "temporal_policy"), "exact_interval")) return x->status;
    yyjson_val *period = get(factor, "data_period");
    if (!present(period) || !yyjson_is_str(get(period, "start")) || !yyjson_is_str(get(period, "end")) ||
        instant_compare(get(period, "start"), get(period, "end")) >= 0)
        return problem(x, BC_INVALID_INPUT, "INVALID_FACTOR_INTERVAL", "Exact factor data period must have positive duration");
    if (!present(activity))
        return problem(x, BC_CAPABILITY_UNAVAILABLE, "FACTOR_ACTIVITY_INTERVAL_UNAVAILABLE", "Exact factor applicability requires an explicit activity interval");
    if (instant_compare(get(activity, "start"), get(period, "start")) < 0 ||
        instant_compare(get(activity, "end"), get(period, "end")) > 0)
        return problem(x, BC_INVALID_INPUT, "FACTOR_TEMPORAL_MISMATCH", "Activity interval is outside the exact factor data period");
    return x->status;
}
static BcStatus validate_balance(WholeLife *x, yyjson_val *balance) {
    static const char *const names[] = {"generation", "grid_import", "building_consumption", "export",
        "curtailment", "losses", "storage_charge", "storage_discharge", "storage_opening", "storage_closing"};
    /* The fixed precision context makes operation order observable. Keep the
     * frozen bus and storage formulas; do not fold these into a field-order sum. */
    const size_t bus_order[] = {0, 1, 7, 2, 3, 4, 6};
    const size_t stock_order[] = {8, 6, 7, 5, 9};
    bool bus_known = true, stock_known = true;
    for (size_t i = 0; i < sizeof(bus_order) / sizeof(bus_order[0]); ++i)
        if (!is(get(get(balance, names[bus_order[i]]), "state"), "known")) bus_known = false;
    for (size_t i = 0; i < sizeof(stock_order) / sizeof(stock_order[0]); ++i)
        if (!is(get(get(balance, names[stock_order[i]]), "state"), "known")) stock_known = false;
    /* These are independent conservation boundaries. Missing external bus
     * ports do not hide a fully known storage equation, and vice versa. */
    if (!bus_known && !stock_known) return x->status;
    BcString bus = {0}, stock = {0};
    if (bus_known) zero(x, &bus);
    if (stock_known) zero(x, &stock);
    for (size_t i = 0; bus_known && i < sizeof(bus_order) / sizeof(bus_order[0]) && x->status == BC_OK; ++i) {
        BcString amount = {0};
        (void)convert(x, get(balance, names[bus_order[i]]), unit_id(x, "kWh"), &amount);
        if (x->status == BC_OK) accumulate(x, &bus, view(&amount), i >= 3);
        bc_string_free(&amount);
    }
    for (size_t i = 0; stock_known && i < sizeof(stock_order) / sizeof(stock_order[0]) && x->status == BC_OK; ++i) {
        BcString amount = {0};
        (void)convert(x, get(balance, names[stock_order[i]]), unit_id(x, "kWh"), &amount);
        if (x->status == BC_OK) accumulate(x, &stock, view(&amount), i >= 2);
        bc_string_free(&amount);
    }
    if (x->status == BC_OK && bus_known)
        (void)tolerance(x, view(&bus), (BcStringView){"0", 1}, get(balance, "tolerance_kwh"), "ENERGY_BALANCE_MISMATCH");
    if (x->status == BC_OK && stock_known)
        (void)tolerance(x, view(&stock), (BcStringView){"0", 1}, get(balance, "tolerance_kwh"), "ENERGY_BALANCE_MISMATCH");
    bc_string_free(&bus); bc_string_free(&stock);
    return x->status;
}

static bool consumption_boundary(yyjson_val *value) {
    return is(value, "building_consumption") || is(value, "delivered_to_system") || is(value, "grid_import");
}
static BcStatus check_energy_pair(WholeLife *x, yyjson_val *a, yyjson_val *b) {
    yyjson_val *ac = get(a, "coverage"), *bc = get(b, "coverage");
    if (!yyjson_get_bool(get(ac, "selected_for_calculation")) ||
        !yyjson_get_bool(get(bc, "selected_for_calculation"))) return x->status;
    bool same_boundary = eq(get(ac, "energy_boundary"), get(bc, "energy_boundary")) ||
                         (consumption_boundary(get(ac, "energy_boundary")) && consumption_boundary(get(bc, "energy_boundary")));
    bool same_service = eq(get(ac, "service_id"), get(bc, "service_id")) ||
                        eq(get(ac, "coverage_id"), get(bc, "parent_coverage_id")) ||
                        eq(get(bc, "coverage_id"), get(ac, "parent_coverage_id"));
    bool partition = is(get(a, "source_kind"), "derived_from_demand") &&
                     is(get(b, "source_kind"), "derived_from_demand") && eq(get(a, "conversion_ref"), get(b, "conversion_ref"));
    if (partition) {
        yyjson_val *conversion = resolve_entity(x, get(a, "conversion_ref"));
        partition = conversion && is(get(conversion, "review_state"), "accepted");
        size_t a_count = 0, b_count = 0;
        yyjson_val *allocations = get(conversion, "allocations");
        for (size_t i = 0; i < yyjson_arr_size(allocations); ++i) {
            yyjson_val *id = get(get(yyjson_arr_get(allocations, i), "output_ref"), "id");
            a_count += eq(id, get(a, "id")) ? 1u : 0u;
            b_count += eq(id, get(b, "id")) ? 1u : 0u;
        }
        partition &= a_count == 1 && b_count == 1 && !eq(get(a, "id"), get(b, "id"));
    }
    if (eq(get(a, "carrier_id"), get(b, "carrier_id")) && same_service && same_boundary &&
        intersects(x, get(ac, "zone_ids"), get(bc, "zone_ids")) &&
        intersects(x, get(ac, "system_ids"), get(bc, "system_ids")) &&
        interval_overlap(get(ac, "interval"), get(bc, "interval")) && !partition)
        return problem(x, BC_INVALID_INPUT, "ENERGY_COVERAGE_OVERLAP", "Selected energy sources overlap the same physical consumption scope");
    return x->status;
}
static BcStatus validate_entities(WholeLife *x) {
    yyjson_val *resources = get(x->bundle, "resource_revisions");
    for (size_t i = 0; i < yyjson_arr_size(resources) && x->status == BC_OK; ++i) {
        yyjson_val *payload = get(yyjson_arr_get(resources, i), "payload");
        for (size_t t = 0; t < sizeof(entity_types) / sizeof(entity_types[0]) && x->status == BC_OK; ++t) {
            const char *definition = entity_types[t].definition;
            yyjson_val *rows = get(payload, entity_types[t].array);
            for (size_t j = 0; j < yyjson_arr_size(rows) && x->status == BC_OK; ++j) {
                yyjson_val *v = yyjson_arr_get(rows, j);
                (void)entity(x, definition, get(v, "id"));
                if (strcmp(definition, "FactorRevision") == 0) {
                    if (!eq(get(v, "method"), get(x->policy, "method")))
                        (void)problem(x, BC_INVALID_INPUT, "METHOD_MISMATCH", "Factor method differs from the frozen policy");
                    if (!has(x, get(get(x->core, "methodology_profile"), "allowed_indicators"), get(v, "indicator_id")))
                        (void)problem(x, BC_INVALID_INPUT, "PROFILE_INDICATOR_NOT_ALLOWED", "Factor indicator is not allowed by the base profile");
                    yyjson_val *ids = get(v, "applicable_carrier_ids");
                    for (size_t k = 0; k < yyjson_arr_size(ids); ++k)
                        (void)carrier_basis(x, yyjson_arr_get(ids, k), get(v, "energy_basis"));
                } else if (strcmp(definition, "OperationalModelRevision") == 0) (void)validate_model(x, v);
                else if (strcmp(definition, "DeliveredEnergy") == 0 || strcmp(definition, "EnergyDemand") == 0)
                    (void)validate_energy(x, v, strcmp(definition, "EnergyDemand") == 0);
                else if (strcmp(definition, "DemandConversion") == 0) (void)validate_conversion(x, v);
                else if (strcmp(definition, "RefrigerantInventory") == 0) (void)validate_refrigerant(x, v);
                else if (strcmp(definition, "TreatmentFlow") == 0) (void)validate_treatment(x, v);
                else if (strcmp(definition, "WaterInputExtension") == 0) (void)validate_water(x, v);
                else if (strcmp(definition, "EnergyBalance") == 0) {
                    (void)carrier_basis(x, get(v, "carrier_id"), NULL); (void)validate_balance(x, v);
                } else if (strcmp(definition, "TechnicalSystem") == 0) {
                    yyjson_val *ids = get(v, "carrier_ids");
                    for (size_t k = 0; k < yyjson_arr_size(ids); ++k) (void)carrier_basis(x, yyjson_arr_get(ids, k), NULL);
                } else if (strcmp(definition, "DeclaredEventAggregation") == 0 &&
                           is(get(v, "application_basis"), "per_event_normalized") &&
                           !eq(get(v, "normalization_count"), get(v, "event_count_included")))
                    (void)problem(x, BC_INVALID_INPUT, "AGGREGATED_EVENT_DOUBLE_COUNT", "Normalized event count differs from the declared included count");
                else if (strcmp(definition, "Shipment") == 0) {
                    yyjson_val *shares = get(get(v, "allocation"), "shares"), *refs = get(v, "leg_refs");
                    BcString total = {0}; zero(x, &total);
                    for (size_t k = 0; k < yyjson_arr_size(shares) && x->status == BC_OK; ++k)
                        accumulate(x, &total, bc_json_string(get(yyjson_arr_get(shares, k), "share")), false);
                    if (x->status == BC_OK && !number_equals(x, view(&total), (BcStringView){"1", 1}))
                        (void)problem(x, BC_INVALID_INPUT, "SHIPMENT_ALLOCATION_MISMATCH", "Shipment shares must sum to one");
                    bc_string_free(&total);
                    for (size_t k = 0; k < yyjson_arr_size(refs) && x->status == BC_OK; ++k) {
                        yyjson_val *leg = resolve_entity(x, yyjson_arr_get(refs, k));
                        int count_sign = 0;
                        char expected[32]; (void)snprintf(expected, sizeof(expected), "%zu", k + 1);
                        bool seen_sequence = false;
                        for (size_t n = 0; n < yyjson_arr_size(refs); ++n) {
                            yyjson_val *other = resolve_entity(x, yyjson_arr_get(refs, n));
                            if (x->status == BC_OK) {
                                x->status = bc_decimal_compare_numbers(bc_json_number(get(other, "sequence")),
                                    (BcStringView){expected, strlen(expected)}, &count_sign, x->error);
                                seen_sequence |= count_sign == 0;
                            }
                        }
                        if (!seen_sequence || !eq(get(get(leg, "shipment_ref"), "id"), get(v, "id")))
                            (void)problem(x, BC_INVALID_INPUT, "TRANSPORT_SEQUENCE_MISMATCH", "Shipment legs must have consecutive physical sequence numbers");
                    }
                }
            }
        }
    }
    /* Cross-resource selected-energy overlap uses actual time instants. */
    for (size_t i = 0; i < yyjson_arr_size(resources) && x->status == BC_OK; ++i) {
        yyjson_val *a = get(get(yyjson_arr_get(resources, i), "payload"), "delivered");
        for (size_t j = 0; j < yyjson_arr_size(a) && x->status == BC_OK; ++j)
            for (size_t r = 0; r <= i && x->status == BC_OK; ++r) {
                yyjson_val *b = get(get(yyjson_arr_get(resources, r), "payload"), "delivered");
                size_t end = r == i ? j : yyjson_arr_size(b);
                for (size_t k = 0; k < end && x->status == BC_OK; ++k) {
                    if (!step(x)) break;
                    (void)check_energy_pair(x, yyjson_arr_get(a, j), yyjson_arr_get(b, k));
                }
            }
    }
    return x->status;
}
static yyjson_val *module_atoms(WholeLife *x, yyjson_val *ref) {
    if (!eq(get(ref, "registry_revision_id"), get(x->registry, "id"))) return NULL;
    yyjson_val *module = lookup(x, get(x->registry, "modules"), "module_id", get(ref, "module_id"));
    return get(module, "atomic_module_ids");
}
static yyjson_val *profile_report(WholeLife *x, yyjson_val *report_id) {
    yyjson_val *report = lookup(x, get(x->plan, "report_sets"), "report_set_id", report_id);
    if (!report) {
        (void)problem(x, BC_INVALID_INPUT, "UNKNOWN_REPORT_SET", "Coverage references an absent report set"); return NULL;
    }
    yyjson_val *profile = lookup(x, get(get(x->core, "methodology_profile"), "report_sets"), "report_set_id",
                                  get(report, "profile_report_set_id"));
    if (!profile) (void)problem(x, BC_INVALID_INPUT, "PROFILE_REPORT_SET_UNRESOLVED", "Report set is not bound to a base profile report");
    return profile;
}
static BcStatus report_module(WholeLife *x, yyjson_val *report_id, yyjson_val *ref) {
    yyjson_val *report = profile_report(x, report_id), *atoms = module_atoms(x, ref);
    if (!report || !atoms) return problem(x, BC_INVALID_INPUT, "REPORT_SET_MODULE_MISMATCH", "Module is outside the report definition");
    yyjson_val *modules = get(report, "module_refs");
    for (size_t i = 0; i < yyjson_arr_size(atoms); ++i) {
        bool covered = false;
        for (size_t j = 0; j < yyjson_arr_size(modules); ++j)
            covered |= has(x, module_atoms(x, yyjson_arr_get(modules, j)), yyjson_arr_get(atoms, i));
        if (!covered) return problem(x, BC_INVALID_INPUT, "REPORT_SET_MODULE_MISMATCH", "Module is outside the report definition");
    }
    return x->status;
}
static BcStatus proof_review(WholeLife *x, yyjson_val *proof, const char *definition) {
    if (seal(x, BC_CANONICAL_WHOLE_LIFE, proof, "record", "content_hash") != BC_OK) return x->status;
    yyjson_val *review = resolve_entity(x, get(proof, "review_ref"));
    if (!is(get(proof, "review_state"), "accepted") || !review || !is(get(review, "decision"), "accepted"))
        return problem(x, BC_INVALID_INPUT, "PROOF_NOT_ACCEPTED", "Proof is not accepted by a pinned review");
    static const char *const excluded[] = {"content_hash", "review_ref"};
    char hash[65]; (void)projection_hash(x, proof, excluded, 2, hash);
    if (x->status == BC_OK && (!is(get(get(review, "reviewed_subject"), "definition"), definition) ||
        !eq(get(get(review, "reviewed_subject"), "id"), get(proof, "id")) || !is(get(review, "interpreted_value_hash"), hash)))
        return problem(x, BC_INVALID_INPUT, "PROOF_REVIEW_BINDING_MISMATCH", "Proof review does not bind these exact interpreted contents");
    yyjson_val *evidence = get(proof, "evidence_refs");
    for (size_t i = 0; i < yyjson_arr_size(evidence); ++i)
        if (!has(x, get(review, "dependency_hashes"), get(get(yyjson_arr_get(evidence, i), "revision"), "content_hash")))
            return problem(x, BC_INVALID_INPUT, "PROOF_REVIEW_BINDING_MISMATCH", "Proof review omits an evidence dependency");
    return x->status;
}
static BcStatus review_dependency_hash(WholeLife *x, yyjson_val *proof, yyjson_val *record) {
    yyjson_val *review = resolve_entity(x, get(proof, "review_ref"));
    char hash[65];
    if (x->status == BC_OK)
        x->status = bc_canonical_digest(x->a, BC_CANONICAL_WHOLE_LIFE, record, "record", hash, x->error);
    if (x->status == BC_OK) {
        bool found = false;
        yyjson_val *hashes = get(review, "dependency_hashes");
        for (size_t i = 0; i < yyjson_arr_size(hashes); ++i) found |= is(yyjson_arr_get(hashes, i), hash);
        if (!found) return problem(x, BC_INVALID_INPUT, "PROOF_REVIEW_BINDING_MISMATCH", "Proof review omits a frozen content dependency");
    }
    return x->status;
}
static int id_compare(const void *a, const void *b) {
    return strcmp(str(get(*(yyjson_val *const *)a, "id")), str(get(*(yyjson_val *const *)b, "id")));
}
static int interval_compare(const void *a, const void *b) {
    yyjson_val *x = get(*(yyjson_val *const *)a, "interval"), *y = get(*(yyjson_val *const *)b, "interval");
    int result = instant_compare(get(x, "start"), get(y, "start"));
    return result ? result : instant_compare(get(x, "end"), get(y, "end"));
}
static BcStatus validate_allocation(WholeLife *x, yyjson_val *proof) {
    if (proof_review(x, proof, "EnergySourceAllocation") != BC_OK) return x->status;
    yyjson_val *source = resolve_entity(x, get(proof, "source_ref"));
    if (!source || !yyjson_get_bool(get(get(source, "coverage"), "selected_for_calculation")) ||
        !is(get(source, "review_state"), "accepted"))
        return problem(x, BC_INVALID_INPUT, "ALLOCATION_SOURCE_NOT_SELECTED_ACCEPTED", "Partition source is not selected and accepted");
    (void)review_dependency_hash(x, proof, source);
    yyjson_mut_val *units_projection = obj(x); copy_field(x, units_projection, "units", get(x->policy, "units"));
    char hash[65]; (void)mutable_hash(x, units_projection, "record", hash);
    yyjson_val *review = resolve_entity(x, get(proof, "review_ref"));
    bool unit_hash = false;
    for (size_t i = 0; i < yyjson_arr_size(get(review, "dependency_hashes")); ++i)
        unit_hash |= is(yyjson_arr_get(get(review, "dependency_hashes"), i), hash);
    if (x->status == BC_OK && !unit_hash)
        return problem(x, BC_INVALID_INPUT, "PROOF_REVIEW_BINDING_MISMATCH", "Partition review does not pin its unit registry");
    yyjson_val *branches = get(proof, "branches"), *source_interval = get(get(source, "coverage"), "interval");
    size_t count = yyjson_arr_size(branches), bytes = 0;
    if (count > x->limits.max_lines || !bc_size_multiply(count, sizeof(yyjson_val *), &bytes))
        return problem(x, BC_RESOURCE_LIMIT, "CALCULATION_LINE_LIMIT", "Partition branch limit exceeded");
    yyjson_val **sorted = bc_alloc(x->a, bytes ? bytes : 1);
    if (!sorted) return no_memory(x);
    for (size_t i = 0; i < count; ++i) sorted[i] = yyjson_arr_get(branches, i);
    qsort(sorted, count, sizeof(*sorted), id_compare);
    BcString total = {0}; zero(x, &total);
    for (size_t i = 0; i < count && x->status == BC_OK; ++i) {
        yyjson_val *branch = sorted[i], *interval = get(branch, "interval");
        if (i && eq(get(sorted[i - 1], "id"), get(branch, "id")))
            (void)problem(x, BC_INVALID_INPUT, "DUPLICATE_ALLOCATION_BRANCH", "Partition repeats a branch identity");
        if (!interval_valid(x, interval)) break;
        if (instant_compare(get(interval, "start"), get(source_interval, "start")) < 0 ||
            instant_compare(get(interval, "end"), get(source_interval, "end")) > 0)
            (void)problem(x, BC_INVALID_INPUT, "ALLOCATION_INTERVAL_MISMATCH", "Partition branch is outside its source interval");
        for (size_t j = 0; j < i; ++j)
            if (eq(get(sorted[j], "coverage_key"), get(branch, "coverage_key")))
                (void)problem(x, BC_INVALID_INPUT, "DUPLICATE_ALLOCATION_COVERAGE", "Partition repeats a coverage identity");
        yyjson_val *owner = lookup(x, get(x->plan, "process_owners"), "coverage_key", get(branch, "coverage_key"));
        if (!owner || !is(get(get(owner, "owner"), "namespace"), "extension") ||
            !eq(get(get(owner, "owner"), "target"), get(proof, "source_ref")))
            (void)problem(x, BC_INVALID_INPUT, "ALLOCATION_COVERAGE_BINDING_MISMATCH", "Partition branch is not owned by its source");
        size_t matches = 0; yyjson_val *cells = get(x->plan, "required_coverage");
        for (size_t j = 0; j < yyjson_arr_size(cells); ++j) {
            yyjson_val *cell = yyjson_arr_get(cells, j);
            if (eq(get(cell, "coverage_key"), get(branch, "coverage_key")) &&
                eq(get(cell, "report_set_id"), get(proof, "report_set_id")) &&
                eq(get(cell, "reporting_module"), get(branch, "reporting_module"))) ++matches;
        }
        if (matches != 1) (void)problem(x, BC_INVALID_INPUT, "ALLOCATION_COVERAGE_BINDING_MISMATCH", "Partition branch requires one exact expected cell");
        BcString amount = {0};
        if (x->status == BC_OK) (void)convert(x, get(branch, "quantity"), get(get(source, "quantity"), "unit_id"), &amount);
        if (x->status == BC_OK) accumulate(x, &total, view(&amount), false);
        bc_string_free(&amount);
    }
    if (x->status == BC_OK && !number_equals(x, view(&total), bc_json_string(get(get(source, "quantity"), "value"))))
        (void)problem(x, BC_INVALID_INPUT, "ALLOCATION_QUANTITY_BALANCE_MISMATCH", "Partition branch quantities do not conserve their source");
    qsort(sorted, count, sizeof(*sorted), interval_compare);
    yyjson_val *cursor = get(source_interval, "start");
    for (size_t i = 0; i < count && x->status == BC_OK; ++i) {
        yyjson_val *interval = get(sorted[i], "interval");
        if (instant_compare(get(interval, "start"), cursor) > 0)
            (void)problem(x, BC_INVALID_INPUT, "ALLOCATION_INTERVAL_GAP", "Partition intervals leave a source-time gap");
        if (instant_compare(get(interval, "end"), cursor) > 0) cursor = get(interval, "end");
    }
    if (x->status == BC_OK && instant_compare(cursor, get(source_interval, "end")) != 0)
        (void)problem(x, BC_INVALID_INPUT, "ALLOCATION_INTERVAL_GAP", "Partition does not cover the complete source interval");
    bc_string_free(&total); bc_free(x->a, sorted);
    return x->status;
}

static BcStatus validate_mapping(WholeLife *x, yyjson_val *mapping) {
    if (proof_review(x, mapping, "ModuleMapping") != BC_OK) return x->status;
    yyjson_val *event = resolve_entity(x, get(mapping, "event_ref"));
    yyjson_val *origin = dependency(x, get(mapping, "origin")), *factor = dependency(x, get(mapping, "factor"));
    yyjson_val *atoms = module_atoms(x, get(mapping, "source_module"));
    bool permitted = event && origin && factor && is(get(event, "review_state"), "accepted") &&
        is(get(event, "event_type"), "replace") && eq(get(event, "reporting_module"), get(mapping, "target_module")) &&
        is(get(get(mapping, "target_module"), "module_id"), "B4") && yyjson_arr_size(atoms) > 0 &&
        !is(get(get(get(mapping, "origin"), "target"), "definition"), "DeliveredEnergy") &&
        !is(get(get(get(mapping, "origin"), "target"), "definition"), "EnergyDemand") &&
        !is(get(factor, "factor_kind"), "energy");
    for (size_t i = 0; i < yyjson_arr_size(atoms); ++i) {
        yyjson_val *atom = yyjson_arr_get(atoms, i);
        permitted &= is(atom, "A1") || is(atom, "A2") || is(atom, "A3") || is(atom, "A4") ||
                     is(atom, "A5") || is(atom, "C1") || is(atom, "C2") || is(atom, "C3") || is(atom, "C4");
    }
    if (!permitted)
        return problem(x, BC_INVALID_INPUT, "INVALID_REPLACEMENT_MODULE_MAPPING", "Replacement mapping is outside the supported reviewed B4 rule");
    if (!has(x, get(event, "post_event_dependencies"), get(mapping, "origin")))
        return problem(x, BC_INVALID_INPUT, "REPLACEMENT_EVENT_SOURCE_UNBOUND", "Replacement event does not bind the numeric source");
    if (present(get(origin, "reporting_module")) && !eq(get(origin, "reporting_module"), get(mapping, "source_module")))
        return problem(x, BC_INVALID_INPUT, "REPLACEMENT_EVENT_SOURCE_MODULE_MISMATCH", "Replacement source module differs from the mapping");
    (void)review_dependency_hash(x, mapping, event);
    (void)review_dependency_hash(x, mapping, origin);
    (void)review_dependency_hash(x, mapping, factor);
    if (is(get(get(get(mapping, "origin"), "target"), "definition"), "TransportLegExtension")) {
        yyjson_val *shipment = resolve_entity(x, get(origin, "shipment_ref"));
        yyjson_val *shares = get(get(shipment, "allocation"), "shares");
        yyjson_val *item = get(event, "physical_item_ref");
        yyjson_val *item_id = present(get(item, "revision")) ? get(get(item, "revision"), "id") : get(item, "id");
        bool bound = false;
        for (size_t i = 0; i < yyjson_arr_size(shares); ++i)
            bound |= eq(get(yyjson_arr_get(shares, i), "physical_scope_id"), item_id);
        if (!bound) return problem(x, BC_INVALID_INPUT, "REPLACEMENT_EVENT_SOURCE_UNBOUND", "Replacement shipment is not bound to the physical item");
    }
    return x->status;
}
static BcStatus validate_plan(WholeLife *x) {
    yyjson_val *reports = get(x->plan, "report_sets"), *owners = get(x->plan, "process_owners");
    yyjson_val *cells = get(x->plan, "required_coverage"), *proofs = get(x->plan, "energy_source_allocations");
    for (size_t i = 0; i < yyjson_arr_size(reports); ++i) {
        yyjson_val *report = yyjson_arr_get(reports, i);
        (void)profile_report(x, get(report, "report_set_id"));
        for (size_t j = 0; j < i; ++j)
            if (eq(get(report, "report_set_id"), get(yyjson_arr_get(reports, j), "report_set_id")))
                return problem(x, BC_INVALID_INPUT, "DUPLICATE_REPORT_SET", "Plan repeats a report identity");
    }
    for (size_t i = 0; i < yyjson_arr_size(owners); ++i) {
        yyjson_val *owner = yyjson_arr_get(owners, i);
        for (size_t j = 0; j < i; ++j) {
            if (!step(x)) return x->status;
            if (eq(get(owner, "coverage_key"), get(yyjson_arr_get(owners, j), "coverage_key")))
                return problem(x, BC_INVALID_INPUT, "DUPLICATE_PROCESS_OWNER", "Coverage process has multiple owners");
        }
    }
    for (size_t i = 0; i < yyjson_arr_size(cells); ++i) {
        yyjson_val *cell = yyjson_arr_get(cells, i);
        (void)report_module(x, get(cell, "report_set_id"), get(cell, "reporting_module"));
        for (size_t j = 0; j < i; ++j) {
            if (!step(x)) return x->status;
            yyjson_val *other = yyjson_arr_get(cells, j);
            if (eq(get(cell, "coverage_key"), get(other, "coverage_key")) &&
                eq(get(cell, "report_set_id"), get(other, "report_set_id")) &&
                eq(get(cell, "reporting_module"), get(other, "reporting_module")))
                return problem(x, BC_INVALID_INPUT, "DUPLICATE_COVERAGE_CELL", "Expected numeric coverage identity is duplicated");
        }
    }
    for (size_t i = 0; i < yyjson_arr_size(proofs) && x->status == BC_OK; ++i) {
        yyjson_val *proof = yyjson_arr_get(proofs, i);
        for (size_t j = 0; j < i; ++j) {
            yyjson_val *other = yyjson_arr_get(proofs, j);
            if (eq(get(proof, "id"), get(other, "id")) ||
                (eq(get(proof, "source_ref"), get(other, "source_ref")) && eq(get(proof, "report_set_id"), get(other, "report_set_id"))))
                return problem(x, BC_INVALID_INPUT, "MULTIPLE_ALLOCATION_PROOFS_FOR_SOURCE_VIEW", "Source/report view has multiple partition proofs");
        }
        (void)validate_allocation(x, proof);
    }
    yyjson_val *mappings = get(x->policy, "module_mappings");
    for (size_t i = 0; i < yyjson_arr_size(mappings) && x->status == BC_OK; ++i) {
        for (size_t j = 0; j < i; ++j)
            if (eq(get(yyjson_arr_get(mappings, i), "id"), get(yyjson_arr_get(mappings, j), "id")))
                return problem(x, BC_INVALID_INPUT, "DUPLICATE_MODULE_MAPPING", "Module mapping identity is duplicated");
        (void)validate_mapping(x, yyjson_arr_get(mappings, i));
    }
    return x->status;
}
static yyjson_val *factor_for_source(WholeLife *x, yyjson_val *source, const char *kind) {
    yyjson_val *ref = NULL;
    if (strcmp(kind, "DeliveredEnergy") == 0 || strcmp(kind, "TransportLegExtension") == 0 ||
        strcmp(kind, "WaterInputExtension") == 0) ref = get(source, "factor_ref");
    else if (strcmp(kind, "ConstructionActivity") == 0) {
        if (!is(get(get(source, "resource_path"), "kind"), "direct_activity")) {
            (void)problem(x, BC_CAPABILITY_UNAVAILABLE, "UNSUPPORTED_NUMERIC_DERIVATION", "Construction source requires a supported direct activity path");
            return NULL;
        }
        ref = get(get(source, "resource_path"), "factor_ref");
    } else if (strcmp(kind, "TreatmentFlow") == 0) ref = get(source, "treatment_factor_ref");
    else if (strcmp(kind, "RefrigerantMovement") == 0) {
        if (!is(get(source, "movement_kind"), "emitted") || yyjson_get_bool(get(source, "included_in_epd"))) {
            (void)problem(x, BC_INVALID_INPUT, "REFRIGERANT_SOURCE_BINDING_MISMATCH", "Refrigerant contribution must be an emitted mass outside the EPD boundary");
            return NULL;
        }
        yyjson_val *resources = get(x->bundle, "resource_revisions");
        for (size_t i = 0; i < yyjson_arr_size(resources); ++i) {
            yyjson_val *inventories = get(get(yyjson_arr_get(resources, i), "payload"), "refrigerant_inventories");
            for (size_t j = 0; j < yyjson_arr_size(inventories); ++j) {
                yyjson_val *inventory = yyjson_arr_get(inventories, j), *moves = get(inventory, "movements");
                for (size_t k = 0; k < yyjson_arr_size(moves); ++k)
                    if (eq(get(yyjson_arr_get(moves, k), "id"), get(source, "id"))) {
                        if (ref) {
                            (void)problem(x, BC_INVALID_INPUT, "REFRIGERANT_SOURCE_BINDING_MISMATCH", "Refrigerant movement belongs to multiple inventories");
                            return NULL;
                        }
                        ref = get(inventory, "characterization_factor_ref");
                    }
            }
        }
    } else {
        (void)problem(x, BC_CAPABILITY_UNAVAILABLE, "UNSUPPORTED_NUMERIC_DERIVATION", "Process owner has no implemented numeric source derivation");
        return NULL;
    }
    if (!present(ref)) {
        (void)problem(x, BC_INVALID_INPUT, "UNRESOLVED_LEDGER_SOURCE", "Numeric source does not pin its factor"); return NULL;
    }
    return resolve_entity(x, ref);
}
static bool factor_kind_allowed(const char *source, yyjson_val *factor) {
    yyjson_val *kind = get(factor, "factor_kind");
    if (strcmp(source, "DeliveredEnergy") == 0) return is(kind, "energy");
    if (strcmp(source, "TransportLegExtension") == 0) return is(kind, "transport");
    if (strcmp(source, "RefrigerantMovement") == 0) return is(kind, "refrigerant_characterization");
    if (strcmp(source, "WaterInputExtension") == 0) return is(kind, "water");
    if (strcmp(source, "TreatmentFlow") == 0) return is(kind, "treatment");
    return strcmp(source, "ConstructionActivity") == 0 && (is(kind, "activity") || is(kind, "energy") || is(kind, "water"));
}
static BcStatus choose_derivation(WholeLife *x, LifeLine *line) {
    const char *kind = str(get(get(line->owner, "target"), "definition"));
    line->source = dependency(x, line->owner);
    if (!line->source) return x->status;
    if (is(get(line->owner, "namespace"), "base")) {
        yyjson_val *source_lines = get(get(x->bundle, "base_calculation_snapshot"), "lines");
        for (size_t i = 0; i < yyjson_arr_size(source_lines); ++i) {
            yyjson_val *candidate = yyjson_arr_get(source_lines, i);
            if (eq(get(candidate, "material_use_id"), get(line->source, "id")) &&
                eq(get(candidate, "coverage_key"), get(line->cell, "coverage_key")) &&
                eq(get(candidate, "report_set_id"), get(line->cell, "report_set_id")) &&
                eq(get(candidate, "scope_id"), get(line->cell, "scope_id")) &&
                eq(get(candidate, "reporting_module_id"), get(get(line->cell, "reporting_module"), "module_id")) &&
                eq(get(candidate, "module_registry_revision_id"), get(get(line->cell, "reporting_module"), "registry_revision_id")) &&
                has(x, get(x->plan, "base_line_keys"), get(candidate, "stable_line_key"))) {
                if (line->base_line)
                    return problem(x, BC_INVALID_INPUT, "BASE_LINE_SELECTION_MISMATCH", "Base coverage resolves to multiple original lines");
                line->base_line = candidate;
            }
        }
        if (!line->base_line)
            return problem(x, BC_INVALID_INPUT, "BASE_LINE_SELECTION_MISMATCH", "Base transfer does not preserve its selected original line and coverage");
        line->factor = lookup(x, get(x->core, "factor_observations"), "id", get(line->base_line, "factor_observation_id"));
        return x->status;
    }
    if (!is(get(line->source, "review_state"), "accepted"))
        return problem(x, BC_INVALID_INPUT, "LEDGER_SOURCE_NOT_ACCEPTED", "Numeric source has not been accepted");
    line->factor = factor_for_source(x, line->source, kind);
    if (!line->factor) return x->status;
    if (!factor_kind_allowed(kind, line->factor))
        return problem(x, BC_CAPABILITY_UNAVAILABLE, "UNSUPPORTED_NUMERIC_DERIVATION", "Origin, derivation and factor kind do not match the closed numeric matrix");
    if (!is(get(line->factor, "review_state"), "accepted"))
        return problem(x, BC_INVALID_INPUT, "UNREVIEWED_LINE_FACTOR", "Numeric factor has not been accepted");
    if (strcmp(kind, "DeliveredEnergy") == 0) {
        if (!yyjson_get_bool(get(get(line->source, "coverage"), "selected_for_calculation")))
            return problem(x, BC_INVALID_INPUT, "LEDGER_SOURCE_NOT_SELECTED", "Numeric energy source is not selected");
        yyjson_val *proofs = get(x->plan, "energy_source_allocations");
        for (size_t i = 0; i < yyjson_arr_size(proofs); ++i) {
            yyjson_val *proof = yyjson_arr_get(proofs, i);
            if (!eq(get(get(proof, "source_ref"), "id"), get(line->source, "id")) ||
                !eq(get(proof, "report_set_id"), get(line->cell, "report_set_id"))) continue;
            line->allocation = proof;
            yyjson_val *branches = get(proof, "branches");
            for (size_t j = 0; j < yyjson_arr_size(branches); ++j) {
                yyjson_val *branch = yyjson_arr_get(branches, j);
                if (eq(get(branch, "coverage_key"), get(line->cell, "coverage_key")) &&
                    eq(get(branch, "reporting_module"), get(line->cell, "reporting_module"))) line->branch = branch;
            }
            if (!line->branch)
                return problem(x, BC_INVALID_INPUT, "SOURCE_ALLOCATION_BRANCH_MISMATCH", "Energy cell does not pin a matching reviewed partition branch");
        }
    }
    yyjson_val *mappings = get(x->policy, "module_mappings");
    for (size_t i = 0; i < yyjson_arr_size(mappings); ++i) {
        yyjson_val *mapping = yyjson_arr_get(mappings, i), *factor_ref = get(mapping, "factor");
        if (eq(get(mapping, "origin"), line->owner) &&
            eq(get(get(factor_ref, "target"), "id"), get(line->factor, "id")) &&
            eq(get(mapping, "target_module"), get(line->cell, "reporting_module"))) {
            if (line->mapping)
                return problem(x, BC_INVALID_INPUT, "MODULE_MAPPING_BINDING_MISMATCH", "Numeric source has multiple applicable module mappings");
            line->mapping = mapping;
        }
    }
    yyjson_val *source_module = line->mapping ? get(line->mapping, "source_module") : get(line->cell, "reporting_module");
    if (!has(x, get(line->factor, "covered_modules"), source_module))
        return problem(x, BC_INVALID_INPUT, "LINE_FACTOR_MODULE_MISMATCH", "Factor does not declare the selected physical source module");
    if (present(get(line->source, "reporting_module")) && !eq(get(line->source, "reporting_module"), source_module))
        return problem(x, BC_INVALID_INPUT, "LEDGER_SOURCE_MODULE_MISMATCH", "Source and reporting module differ without a reviewed mapping");
    return x->status;
}
static BcStatus prepare_life_lines(WholeLife *x, LifeLine **out, size_t *count) {
    *out = NULL; *count = 0;
    yyjson_val *cells = get(x->plan, "required_coverage"), *owners = get(x->plan, "process_owners");
    size_t n = yyjson_arr_size(cells), bytes = 0;
    if (n > x->limits.max_lines || !bc_size_multiply(n, sizeof(LifeLine), &bytes))
        return problem(x, BC_RESOURCE_LIMIT, "CALCULATION_LINE_LIMIT", "Whole-life line count exceeds budget");
    LifeLine *lines = bc_alloc(x->a, bytes ? bytes : 1);
    if (!lines) return no_memory(x);
    memset(lines, 0, bytes);
    for (size_t i = 0; i < n && x->status == BC_OK; ++i) {
        lines[i].cell = yyjson_arr_get(cells, i);
        yyjson_val *owner = lookup(x, owners, "coverage_key", get(lines[i].cell, "coverage_key"));
        if (!owner) continue;
        lines[i].owner = get(owner, "owner");
        (void)choose_derivation(x, lines + i);
        for (size_t j = 0; j < i && x->status == BC_OK; ++j) {
            if (!step(x)) break;
            if (!lines[j].source || !eq(get(lines[j].cell, "report_set_id"), get(lines[i].cell, "report_set_id")) ||
                !eq(lines[j].owner, lines[i].owner)) continue;
            /* Distinct exact BASE transfers preserve separate immutable source
             * lines and disjoint cells (for example A1 and opaque B2). The
             * selected-key check below still requires every key exactly once;
             * extension source reuse retains its existing allocation rule. */
            if (lines[i].base_line && lines[j].base_line &&
                !eq(get(lines[i].base_line, "stable_line_key"), get(lines[j].base_line, "stable_line_key")) &&
                !eq(get(lines[i].cell, "coverage_key"), get(lines[j].cell, "coverage_key")) &&
                (!eq(get(lines[i].cell, "scope_id"), get(lines[j].cell, "scope_id")) ||
                 !eq(get(lines[i].cell, "reporting_module"), get(lines[j].cell, "reporting_module")))) continue;
            if (!(lines[i].branch && lines[j].branch && !eq(get(lines[i].branch, "id"), get(lines[j].branch, "id"))))
                (void)problem(x, BC_INVALID_INPUT, "SOURCE_USED_MORE_THAN_ONCE", "One numeric source is used more than once in the same report view");
        }
    }
    yyjson_val *keys = get(x->plan, "base_line_keys");
    for (size_t i = 0; i < yyjson_arr_size(keys) && x->status == BC_OK; ++i) {
        size_t matches = 0;
        for (size_t j = 0; j < n; ++j)
            matches += lines[j].base_line && eq(get(lines[j].base_line, "stable_line_key"), yyjson_arr_get(keys, i)) ? 1u : 0u;
        if (matches != 1) (void)problem(x, BC_INVALID_INPUT, "BASE_LINE_SELECTION_MISMATCH", "Every selected base line must transfer exactly once");
    }
    if (x->status != BC_OK) { bc_free(x->a, lines); return x->status; }
    *out = lines; *count = n; return BC_OK;
}

/* The frozen water DTO declares building-energy inclusion but supplies no
 * reviewed process split or water/energy flow identity. An overlapping B6
 * source on an explicitly serving system cannot be proven disjoint from that
 * opaque B7 boundary. Refuse the unresolved case; never subtract a guessed
 * heating/pumping share or interpret arbitrary service names as a registry.
 * A bare overlap_resolution_rule_id is not an implemented numeric strategy. */
static BcStatus validate_water_energy_overlap(WholeLife *x, LifeLine *lines, size_t count) {
    for (size_t i = 0; i < count && x->status == BC_OK; ++i) {
        LifeLine *water = lines + i;
        if (!water->source || !is(get(get(water->owner, "target"), "definition"), "WaterInputExtension") ||
            !is(get(get(water->cell, "reporting_module"), "module_id"), "B7")) continue;
        yyjson_val *boundary = get(water->source, "energy_boundary");
        if (!yyjson_get_bool(get(boundary, "building_heating_included")) &&
            !yyjson_get_bool(get(boundary, "building_pumping_included"))) continue;
        for (size_t j = 0; j < count && step(x); ++j) {
            LifeLine *energy = lines + j;
            if (!energy->source || !eq(get(water->cell, "report_set_id"), get(energy->cell, "report_set_id")) ||
                !is(get(get(energy->owner, "target"), "definition"), "DeliveredEnergy") ||
                !is(get(get(energy->cell, "reporting_module"), "module_id"), "B6")) continue;
            yyjson_val *coverage = get(energy->source, "coverage");
            yyjson_val *interval = energy->branch ? get(energy->branch, "interval") : get(coverage, "interval");
            if (!interval_overlap(get(water->source, "interval"), interval)) continue;
            yyjson_val *systems = get(coverage, "system_ids");
            for (size_t k = 0; k < yyjson_arr_size(systems) && step(x); ++k) {
                yyjson_val *system = entity(x, "TechnicalSystem", yyjson_arr_get(systems, k));
                if (!system && x->status == BC_OK)
                    return problem(x, BC_INVALID_INPUT, "UNRESOLVED_REFERENCE", "Selected water-energy boundary references an absent system");
                if (system && has(x, get(system, "served_scope_ids"), get(water->source, "scope_id")))
                    return problem(x, BC_CAPABILITY_UNAVAILABLE, "WATER_BUILDING_ENERGY_BOUNDARY_UNRESOLVED",
                                   "Selected water includes building energy on an overlapping B6 system scope; an explicit reviewed process split is required");
            }
        }
    }
    return x->status;
}
static BcStatus source_activity(WholeLife *x, LifeLine *line, yyjson_val *target, BcString *out,
                                yyjson_val **interval) {
    *out = (BcString){0}; *interval = NULL;
    const char *kind = str(get(get(line->owner, "target"), "definition"));
    yyjson_val *source = line->source, *quantity = NULL;
    yyjson_val *activity_interval = strcmp(kind, "DeliveredEnergy") == 0 ?
        (line->branch ? get(line->branch, "interval") : get(get(source, "coverage"), "interval")) :
        (strcmp(kind, "WaterInputExtension") == 0 ? get(source, "interval") : NULL);
    if (factor_temporal_applicability(x, line->factor, activity_interval) != BC_OK) return x->status;
    if (strcmp(kind, "DeliveredEnergy") == 0) {
        quantity = line->branch ? get(line->branch, "quantity") : get(source, "quantity");
        *interval = line->branch ? get(line->branch, "interval") : get(get(source, "coverage"), "interval");
    } else if (strcmp(kind, "RefrigerantMovement") == 0) quantity = get(source, "mass");
    else if (strcmp(kind, "WaterInputExtension") == 0) {
        quantity = get(source, "quantity"); *interval = get(source, "interval");
        (void)selected_water_balance(x, source);
    }
    else if (strcmp(kind, "TreatmentFlow") == 0) quantity = get(source, "input_mass");
    else if (strcmp(kind, "ConstructionActivity") == 0) {
        yyjson_val *path = get(source, "resource_path"); quantity = get(path, "quantity");
        if (is(get(line->factor, "factor_kind"), "energy")) {
            if (!is(get(source, "activity_kind"), "energy") ||
                !has(x, get(line->factor, "applicable_carrier_ids"), get(path, "carrier_id")) ||
                !eq(get(path, "energy_basis"), get(line->factor, "energy_basis")))
                return problem(x, BC_INVALID_INPUT, "ENERGY_FACTOR_CARRIER_MISMATCH", "Construction energy is not bound to the same carrier and energy basis");
        } else if (is(get(source, "activity_kind"), "energy"))
            return problem(x, BC_CAPABILITY_UNAVAILABLE, "UNSUPPORTED_NUMERIC_DERIVATION", "Construction energy requires an energy factor");
    } else if (strcmp(kind, "TransportLegExtension") == 0) {
        yyjson_val *activity = get(source, "activity"), *mode = get(activity, "kind");
        yyjson_val *unit = lookup(x, get(x->policy, "units"), "unit_id", target);
        if (yyjson_arr_size(get(source, "additional_corrections")))
            return problem(x, BC_CAPABILITY_UNAVAILABLE, "TRANSPORT_CORRECTION_UNSUPPORTED", "Transport corrections must be resolved into a reviewed input revision");
        if (is(mode, "TKM")) {
            if (!is(target, "tkm") || !is(get(unit, "quantity_kind"), "mass_distance"))
                return problem(x, BC_INVALID_INPUT, "SOURCE_UNIT_INCOMPATIBLE", "TKM derivation requires a declared tkm factor");
            BcString mass = {0}, distance = {0}, tonnes = {0}, km = {0};
            positive_source(x, get(activity, "mass")); positive_source(x, get(activity, "distance"));
            if (x->status == BC_OK) (void)convert(x, get(activity, "mass"), unit_id(x, "kg"), &mass);
            if (x->status == BC_OK) (void)convert(x, get(activity, "distance"), unit_id(x, "m"), &distance);
            if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(&mass), (BcStringView){"1000", 4}, &tonnes);
            if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(&distance), (BcStringView){"1000", 4}, &km);
            if (x->status == BC_OK) (void)math(x, BC_DECIMAL_MULTIPLY, view(&tonnes), view(&km), out);
            bc_string_free(&mass); bc_string_free(&distance); bc_string_free(&tonnes); bc_string_free(&km);
            return x->status;
        }
        if (is(mode, "TRIP")) {
            if (!is(get(unit, "canonical_unit_id"), "vehicle_km"))
                return problem(x, BC_INVALID_INPUT, "SOURCE_UNIT_INCOMPATIBLE", "Trip derivation requires a vehicle-km factor");
            BcString distance = {0}, km = {0}, trips = {0};
            positive_source(x, get(activity, "distance_per_trip"));
            if (x->status == BC_OK) (void)convert(x, get(activity, "distance_per_trip"), unit_id(x, "m"), &distance);
            if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(&distance), (BcStringView){"1000", 4}, &km);
            if (x->status == BC_OK) (void)math(x, BC_DECIMAL_MULTIPLY, bc_json_number(get(activity, "trip_count")), view(&km), &trips);
            if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(&trips), bc_json_string(get(unit, "scale_to_canonical")), out);
            bc_string_free(&distance); bc_string_free(&km); bc_string_free(&trips); return x->status;
        }
        if (is(mode, "VEHICLE_KM")) quantity = get(activity, "vehicle_km");
        else if (is(mode, "FUEL") || is(mode, "ENERGY")) {
            quantity = get(activity, "quantity");
            if (is(mode, "FUEL") && !eq(get(activity, "energy_basis"), get(line->factor, "energy_basis")))
                return problem(x, BC_INVALID_INPUT, "ENERGY_FACTOR_BASIS_MISMATCH", "Transport fuel and factor energy bases differ");
            if (is(mode, "ENERGY")) (void)carrier_basis(x, get(activity, "carrier_id"), NULL);
        } else return problem(x, BC_CAPABILITY_UNAVAILABLE, "UNSUPPORTED_NUMERIC_DERIVATION", "Transport activity basis is unsupported");
    }
    positive_source(x, quantity);
    if (x->status == BC_OK) (void)convert(x, quantity, target, out);
    return x->status;
}
static yyjson_mut_val *pin_value(WholeLife *x, yyjson_val *source) {
    yyjson_mut_val *pin = obj(x); copy_field(x, pin, "id", get(source, "id"));
    copy_field(x, pin, "content_hash", get(source, "content_hash")); return pin;
}
static yyjson_mut_val *factor_dependency(WholeLife *x, LifeLine *line) {
    yyjson_mut_val *dependency_value = obj(x), *target = obj(x);
    text_field(x, dependency_value, "namespace", line->base_line ? "base" : "extension");
    text_field(x, target, "definition", line->base_line ? "ImpactObservation" : "FactorRevision");
    if (line->base_line) put(x, target, "revision", pin_value(x, line->factor));
    else copy_field(x, target, "id", get(line->factor, "id"));
    put(x, dependency_value, "target", target); return dependency_value;
}
static BcStatus line_identity(WholeLife *x, yyjson_mut_val *line, char hash[65]) {
    yyjson_mut_val *key = arr(x);
    static const char *const paths[][3] = {
        {"origin", "namespace", NULL}, {"origin", "target", "definition"},
        {"origin", "target", "@id"}, {"physical_flow_key", NULL, NULL}, {"event_key", NULL, NULL},
        {"event_time_years", NULL, NULL}, {"coverage_key", NULL, NULL}, {"report_set_id", NULL, NULL},
        {"reporting_module", "registry_revision_id", NULL}, {"reporting_module", "module_id", NULL},
        {"factor", "namespace", NULL}, {"factor", "target", "@id"},
        {"method_revision_id", NULL, NULL}, {"indicator_id", NULL, NULL},
        {"source_allocation_ref", NULL, NULL}, {"activity_interval", NULL, NULL}, {"module_mapping_ref", NULL, NULL}
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]) && x->status == BC_OK; ++i) {
        yyjson_mut_val *v = line;
        for (size_t j = 0; j < 3 && paths[i][j]; ++j) {
            if (strcmp(paths[i][j], "@id") == 0) {
                yyjson_mut_val *id = yyjson_mut_obj_get(v, "id");
                v = id ? id : yyjson_mut_obj_get(yyjson_mut_obj_get(v, "revision"), "id");
            } else v = yyjson_mut_obj_get(v, paths[i][j]);
        }
        push(x, key, v ? yyjson_mut_val_mut_copy(x->doc, v) : yyjson_mut_null(x->doc));
    }
    if (x->status != BC_OK) return x->status;
    yyjson_alc a = {x->a->allocate, x->a->resize, x->a->release, x->a->context};
    yyjson_doc *tmp = yyjson_mut_val_imut_copy(key, &a);
    if (!tmp) return no_memory(x);
    BcString encoded = {0};
    x->status = bc_canonical_encode(x->a, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(tmp), "", &encoded, x->error);
    if (x->status == BC_OK) x->status = bc_sha256(encoded.data, encoded.len, hash, x->error);
    bc_string_free(&encoded); yyjson_doc_free(tmp); return x->status;
}
static void union_refs(WholeLife *x, yyjson_mut_val *target, yyjson_val *refs) {
    for (size_t i = 0; i < yyjson_arr_size(refs) && x->status == BC_OK; ++i) {
        yyjson_val *ref = yyjson_arr_get(refs, i), *id = get(get(ref, "revision"), "id");
        bool found = false;
        for (size_t j = 0; j < yyjson_mut_arr_size(target); ++j) {
            yyjson_mut_val *other = yyjson_mut_obj_get(yyjson_mut_obj_get(yyjson_mut_arr_get(target, j), "revision"), "id");
            found |= yyjson_mut_get_len(other) == yyjson_get_len(id) &&
                     memcmp(yyjson_mut_get_str(other), yyjson_get_str(id), yyjson_get_len(id)) == 0;
        }
        if (!found) push(x, target, clone(x, ref));
    }
}
static void prefixed_field(WholeLife *x, yyjson_mut_val *value, const char *name, const char *prefix,
                            yyjson_val *id) {
    if (x->status != BC_OK) return;
    size_t np = strlen(prefix), ni = yyjson_get_len(id);
    if (ni > 4096 - np) { (void)problem(x, BC_RESOURCE_LIMIT, "CALCULATION_KEY_LIMIT", "Semantic key is too long"); return; }
    char buffer[4097]; memcpy(buffer, prefix, np); memcpy(buffer + np, str(id), ni); buffer[np + ni] = '\0';
    text_field(x, value, name, buffer);
}
static BcStatus build_life_line(WholeLife *x, LifeLine *line) {
    if (!line->source) return x->status;
    yyjson_val *factor = line->factor, *base = line->base_line;
    if (!eq(get(factor, "method"), get(x->policy, "method")))
        return problem(x, BC_INVALID_INPUT, "METHOD_MISMATCH", "Transferred or new factor method differs from the policy");
    BcString activity = {0}, numerator = {0}, ratio = {0}, multiplier = {0}, result = {0};
    yyjson_val *unit = base ? get(get(factor, "reference_basis"), "unit") : get(factor, "reference_quantity");
    yyjson_val *target = get(unit, "unit_id"), *interval = NULL;
    yyjson_val *denominator = base ? get(get(factor, "reference_basis"), "quantity") : get(get(factor, "reference_quantity"), "value");
    if (base) {
        (void)copy_decimal(x, get(get(base, "activity"), "value"), &activity);
        (void)copy_decimal(x, get(factor, "value"), &numerator);
        (void)copy_decimal(x, get(base, "result_kgco2e"), &result);
    } else {
        if (!is(get(get(factor, "reference_quantity"), "state"), "known") || number_sign(x, denominator) <= 0)
            (void)problem(x, BC_INVALID_INPUT, "UNKNOWN_LINE_FACTOR_VALUE", "Factor requires a known positive reference quantity");
        if (x->status == BC_OK) (void)convert(x, get(factor, "value"), unit_id(x, "kgCO2e"), &numerator);
        if (x->status == BC_OK) (void)source_activity(x, line, target, &activity, &interval);
        if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(&activity), bc_json_string(denominator), &ratio);
        if (x->status == BC_OK) (void)math(x, BC_DECIMAL_MULTIPLY, view(&ratio), view(&numerator), &result);
    }
    if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(&numerator), bc_json_string(denominator), &multiplier);
    yyjson_mut_val *out = obj(x);
    line->line = out;
    copy_field(x, out, "origin", line->owner);
    copy_field(x, out, "coverage_key", get(line->cell, "coverage_key"));
    copy_field(x, out, "report_set_id", get(line->cell, "report_set_id"));
    copy_field(x, out, "reporting_module", get(line->cell, "reporting_module"));
    put(x, out, "factor", factor_dependency(x, line));
    if (x->status == BC_OK) {
        text_field(x, out, "activity_value", activity.data);
        copy_field(x, out, "activity_unit_id", target);
        text_field(x, out, "multiplier", multiplier.data);
        text_field(x, out, "result_kgco2e", result.data);
    }
    copy_field(x, out, "method_revision_id", get(get(factor, "method"), "method_revision_id"));
    copy_field(x, out, "indicator_id", get(factor, "indicator_id"));
    put(x, out, "dependency_refs", arr(x));
    yyjson_mut_val *evidence = arr(x);
    if (base) {
        yyjson_val *ids = get(base, "evidence_ids");
        for (size_t i = 0; i < yyjson_arr_size(ids); ++i) {
            yyjson_val *record = lookup(x, get(x->core, "evidence"), "id", yyjson_arr_get(ids, i));
            yyjson_mut_val *ref = obj(x); text_field(x, ref, "definition", "Evidence");
            put(x, ref, "revision", pin_value(x, record)); push(x, evidence, ref);
        }
        copy_field(x, out, "source_base_line_key", get(base, "stable_line_key"));
        prefixed_field(x, out, "physical_flow_key", "base:", get(base, "physical_flow_id"));
        prefixed_field(x, out, "event_key", "base:", get(base, "event_id"));
        copy_field(x, out, "event_time_years", get(base, "event_time_years"));
        text_field(x, out, "derivation_rule_id", "base_line_transfer_v1");
    } else {
        union_refs(x, evidence, get(line->source, "evidence_refs")); union_refs(x, evidence, get(factor, "evidence_refs"));
        null_field(x, out, "source_base_line_key");
        prefixed_field(x, out, "physical_flow_key", "flow:", get(line->source, "id"));
        prefixed_field(x, out, "event_key", "event:", get(line->source, "id"));
        if (get(line->source, "time_years")) copy_field(x, out, "event_time_years", get(line->source, "time_years"));
        else text_field(x, out, "event_time_years", "0");
        const char *kind = str(get(get(line->owner, "target"), "definition"));
        const char *rule = strcmp(kind, "DeliveredEnergy") == 0 ? "delivered_energy_absolute_interval_v1" :
            strcmp(kind, "TransportLegExtension") == 0 ? "transport_activity_v1" :
            strcmp(kind, "RefrigerantMovement") == 0 ? "refrigerant_emitted_mass_v1" :
            strcmp(kind, "WaterInputExtension") == 0 ? "water_absolute_interval_v1" :
            strcmp(kind, "ConstructionActivity") == 0 ? "construction_direct_activity_v1" : "treatment_input_mass_v1";
        text_field(x, out, "derivation_rule_id", rule);
    }
    put(x, out, "evidence_refs", evidence);
    if (interval) copy_field(x, out, "activity_interval", interval); else null_field(x, out, "activity_interval");
    if (line->allocation) {
        yyjson_mut_val *ref = obj(x); put(x, ref, "allocation_revision", pin_value(x, line->allocation));
        copy_field(x, ref, "branch_id", get(line->branch, "id")); put(x, out, "source_allocation_ref", ref);
    } else null_field(x, out, "source_allocation_ref");
    if (line->mapping) {
        put(x, out, "module_mapping_ref", pin_value(x, line->mapping));
        yyjson_val *event = resolve_entity(x, get(line->mapping, "event_ref"));
        if (x->status == BC_OK) {
            (void)yyjson_mut_obj_remove_key(out, "event_key");
            (void)yyjson_mut_obj_remove_key(out, "event_time_years");
            prefixed_field(x, out, "event_key", "lifecycle:", get(event, "id"));
            copy_field(x, out, "event_time_years", get(event, "time_years"));
        }
    } else null_field(x, out, "module_mapping_ref");
    if (x->status == BC_OK) {
        yyjson_mut_val *event_time = yyjson_mut_obj_get(out, "event_time_years");
        int comparison = 0;
        x->status = bc_decimal_compare_numbers(
            (BcStringView){yyjson_mut_get_str(event_time), yyjson_mut_get_len(event_time)},
            bc_json_string(get(get(get(x->core, "project_revision"), "reference_period"), "value")),
            &comparison, x->error);
        if (x->status == BC_OK && (comparison > 0 || (comparison == 0 && line->mapping)))
            (void)problem(x, BC_INVALID_INPUT, "LIFECYCLE_EVENT_OUTSIDE_PERIOD", "Selected contribution violates the project reference-period endpoint rule");
    }
    (void)line_identity(x, out, line->stable_key);
    if (x->status == BC_OK) {
        text_field(x, out, "stable_line_key", line->stable_key);
        char id[37]; (void)snprintf(id, sizeof(id), "%.8s-%.4s-8%.3s-a%.3s-%.12s", line->stable_key,
            line->stable_key + 8, line->stable_key + 13, line->stable_key + 17, line->stable_key + 20);
        text_field(x, out, "id", id);
    }
    bc_string_free(&activity); bc_string_free(&numerator); bc_string_free(&ratio);
    bc_string_free(&multiplier); bc_string_free(&result);
    return x->status;
}

static int life_line_compare(const void *left, const void *right) {
    const LifeLine *a = left, *b = right;
    int result = strcmp(a->stable_key, b->stable_key);
    const char *const keys[] = {"coverage_key", "report_set_id", "scope_id"};
    for (size_t i = 0; !result && i < 3; ++i) result = compare_text(get(a->cell, keys[i]), get(b->cell, keys[i]));
    if (!result) result = compare_text(get(get(a->cell, "reporting_module"), "module_id"),
                                      get(get(b->cell, "reporting_module"), "module_id"));
    return result;
}
static yyjson_mut_val *life_coverage(WholeLife *x, LifeLine *lines, size_t count) {
    yyjson_mut_val *coverage = obj(x), *cells = arr(x), *limitations = arr(x);
    text_field(x, coverage, "profile_completeness", "partial");
    text_field(x, coverage, "result_scope_label", "limited_lifecycle");
    for (size_t i = 0; i < count && x->status == BC_OK; ++i) {
        yyjson_mut_val *cell = clone(x, lines[i].cell);
        text_field(x, cell, "state", lines[i].line ? "calculated_generic" : "missing");
        text_field(x, cell, "reason", lines[i].line ? "Accepted deterministic contribution from the exact frozen source."
                                                   : "No selected numeric owner supplies this expected contribution.");
        null_field(x, cell, "rule_id");
        if (lines[i].line) {
            yyjson_mut_val *refs = yyjson_mut_obj_get(lines[i].line, "evidence_refs");
            put(x, cell, "evidence_refs", yyjson_mut_val_mut_copy(x->doc, refs));
        } else put(x, cell, "evidence_refs", arr(x));
        push(x, cells, cell);
    }
    push(x, limitations, yyjson_mut_strcpy(x->doc,
        "Selected frozen lifecycle contributions; full methodology-profile completeness is not established."));
    put(x, coverage, "cells", cells); put(x, coverage, "limitations", limitations); return coverage;
}
static yyjson_mut_val *normalization(WholeLife *x, yyjson_val *report, const BcString *total) {
    yyjson_val *ref = get(report, "normalization_area_ref");
    if (!present(ref)) return x->status == BC_OK ? yyjson_mut_null(x->doc) : NULL;
    yyjson_val *area = resolve_entity(x, ref), *period = get(get(x->core, "project_revision"), "reference_period");
    if (!area || !is(get(area, "review_state"), "accepted") || !is(get(get(area, "value"), "state"), "known") ||
        !is(get(get(area, "value"), "unit_id"), "m2") || number_sign(x, get(get(area, "value"), "value")) <= 0 ||
        !is(get(get(period, "unit"), "unit_id"), "year")) {
        (void)problem(x, BC_INVALID_INPUT, "NORMALIZATION_AREA_UNAVAILABLE", "Normalization requires the pinned accepted positive m2 area and project period in years");
        return NULL;
    }
    BcString denominator = {0}, value = {0};
    (void)copy_decimal(x, get(get(area, "value"), "value"), &denominator);
    if (is(get(report, "normalization_time_basis"), "per_year")) {
        BcString product = {0};
        if (x->status == BC_OK)
            (void)math(x, BC_DECIMAL_MULTIPLY, view(&denominator), bc_json_string(get(period, "value")), &product);
        bc_string_free(&denominator); denominator = product;
    }
    if (x->status == BC_OK) (void)math(x, BC_DECIMAL_DIVIDE, view(total), view(&denominator), &value);
    yyjson_mut_val *out = obj(x); copy_field(x, out, "area_ref", ref);
    copy_field(x, out, "time_basis", get(report, "normalization_time_basis"));
    copy_field(x, out, "period_years", get(period, "value"));
    if (x->status == BC_OK) text_field(x, out, "total_per_m2", value.data);
    bc_string_free(&denominator); bc_string_free(&value); return out;
}
static yyjson_mut_val *life_totals(WholeLife *x, LifeLine *lines, size_t count) {
    yyjson_mut_val *totals = arr(x); yyjson_val *reports = get(x->plan, "report_sets");
    OrderedLifeValue *ordered = ordered_life_values(x, reports, "report_set_id");
    for (size_t i = 0; i < yyjson_arr_size(reports) && x->status == BC_OK; ++i) {
        yyjson_val *report = ordered[i].value;
        BcString sum = {0}; zero(x, &sum);
        for (size_t j = 0; j < count && x->status == BC_OK; ++j) {
            if (!lines[j].line || !eq(get(lines[j].cell, "report_set_id"), get(report, "report_set_id"))) continue;
            yyjson_mut_val *value = yyjson_mut_obj_get(lines[j].line, "result_kgco2e");
            accumulate(x, &sum, (BcStringView){yyjson_mut_get_str(value), yyjson_mut_get_len(value)}, false);
        }
        yyjson_mut_val *total = obj(x); copy_field(x, total, "report_set_id", get(report, "report_set_id"));
        if (x->status == BC_OK) text_field(x, total, "known_total_kgco2e", sum.data);
        bool complete = false;
        yyjson_val *flags = x->completeness.reports.doc
            ? yyjson_doc_get_root(x->completeness.reports.doc) : NULL;
        for (size_t j = 0; j < yyjson_arr_size(flags); ++j) {
            yyjson_val *flag = yyjson_arr_get(flags, j);
            if (eq(get(flag, "report_set_id"), get(report, "report_set_id")))
                complete = yyjson_get_bool(get(flag, "complete_for_profile"));
        }
        bool_field(x, total, "complete_for_profile", complete);
        put(x, total, "normalization", normalization(x, report, &sum)); push(x, totals, total);
        bc_string_free(&sum);
    }
    bc_free(x->a, ordered);
    return totals;
}
static BcStatus build_life_snapshot(WholeLife *x, LifeLine *lines, size_t count, BcJson *snapshot) {
    for (size_t i = 0; i < count && x->status == BC_OK; ++i) (void)build_life_line(x, lines + i);
    if (x->status != BC_OK) return x->status;
    /* Preserve plan order for this trusted numeric result vector. Neither an
       HTTP body nor the declaration may assert that a number was computed. */
    bool *calculated = bc_alloc(x->a, count ? count * sizeof(*calculated) : 1);
    if (!calculated) return no_memory(x);
    for (size_t i = 0; i < count; ++i) calculated[i] = lines[i].line != NULL;
    x->status = bc_completeness_evaluate(x->a, x->schemas, x->bundle, calculated, count,
        &x->limits, &x->diagnostics, &x->completeness, x->error);
    bc_free(x->a, calculated);
    if (x->status != BC_OK) return x->status;
    qsort(lines, count, sizeof(*lines), life_line_compare);
    for (size_t i = 1; i < count; ++i)
        if (lines[i].line && lines[i - 1].line && strcmp(lines[i].stable_key, lines[i - 1].stable_key) == 0)
            return problem(x, BC_INVALID_INPUT, "DUPLICATE_LEDGER_LINE", "Extended semantic line identity is duplicated");
    if (!yyjson_get_bool(get(x->plan, "allow_partial")) && !x->completeness.complete)
        return problem(x, BC_CAPABILITY_UNAVAILABLE, "PROFILE_COVERAGE_INCOMPLETE", "This selected-contribution engine does not establish full profile completeness");
    yyjson_mut_val *root = obj(x); yyjson_mut_doc_set_root(x->doc, root);
    text_field(x, root, "id", x->metadata->snapshot_id);
    copy_field(x, root, "workspace_id", get(x->bundle, "workspace_id"));
    copy_field(x, root, "project_id", get(x->bundle, "project_id"));
    text_field(x, root, "created_at", x->metadata->created_at);
    text_field(x, root, "created_by", x->metadata->created_by);
    text_field(x, root, "engine_version", x->completeness.enabled
        ? "bc-native-whole-life/0.2.0+inventory-completeness-v1"
        : "bc-native-whole-life/0.1.0+buildspec-decimal-status-v1");
    text_field(x, root, "engine_capability", "whole_life_inputs_v0_3");
    copy_field(x, root, "input_bundle", x->bundle);
    yyjson_val *base = get(x->bundle, "base_calculation_snapshot");
    yyjson_mut_val *base_ref = obj(x); copy_field(x, base_ref, "id", get(base, "id"));
    copy_field(x, base_ref, "result_hash", get(base, "result_hash")); put(x, root, "base_result_ref", base_ref);
    yyjson_mut_val *ledger = arr(x);
    for (size_t i = 0; i < count; ++i)
        if (lines[i].line) { push(x, ledger, lines[i].line); ++x->diagnostics.line_count; }
    put(x, root, "lines", ledger);
    put(x, root, "coverage", x->completeness.enabled
        ? clone(x, yyjson_doc_get_root(x->completeness.coverage.doc))
        : life_coverage(x, lines, count));
    put(x, root, "report_totals", life_totals(x, lines, count));
    text_field(x, root, "state", x->completeness.complete ? "current" : "partial");
    bool_field(x, root, "immutable", true);
    yyjson_mut_val *guard = obj(x);
    put(x, guard, "expected_scenario_revision", pin_value(x, get(x->bundle, "scenario_revision")));
    text_field(x, guard, "job_id", x->metadata->job_id);
    char fence[32]; (void)snprintf(fence, sizeof(fence), "%" PRIu64, x->metadata->worker_fencing_token);
    if (x->status == BC_OK) put(x, guard, "worker_fencing_token", yyjson_mut_rawcpy(x->doc, fence));
    text_field(x, guard, "publication_policy", "compare_and_swap_current_scenario_and_active_fence");
    put(x, root, "publication_guard", guard);
    yyjson_mut_val *assessment = obj(x); text_field(x, assessment, "id", x->metadata->assessment_revision_id);
    text_field(x, assessment, "content_hash", x->metadata->assessment_revision_hash);
    put(x, root, "assessment_revision_ref", assessment); text_field(x, root, "published_at", x->metadata->created_at);
    char hash[65]; (void)mutable_hash(x, root, "result", hash); text_field(x, root, "result_hash", hash);
    if (x->status != BC_OK) return x->status;
    yyjson_alc a = {x->a->allocate, x->a->resize, x->a->release, x->a->context};
    yyjson_doc *result = yyjson_mut_doc_imut_copy(x->doc, &a);
    if (!result) return no_memory(x);
    x->status = bc_schema_validate(x->schemas, "whole_life", "ExtendedCalculationSnapshot", yyjson_doc_get_root(result), x->error);
    if (x->status == BC_OK) *snapshot = (BcJson){result, x->a}; else yyjson_doc_free(result);
    return x->status;
}
BcStatus bc_calculate_whole_life_ex(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                                    const BcCalculationMetadata *metadata, const BcCalculationLimits *limits,
                                    BcCalculationDiagnostics *diagnostics, BcJson *snapshot, BcError *error) {
    if (snapshot) *snapshot = (BcJson){0};
    if (diagnostics) *diagnostics = (BcCalculationDiagnostics){0};
    if (!allocator || !registry || !bundle || !snapshot || !metadata || !metadata->snapshot_id ||
        !metadata->created_at || !metadata->created_by || !metadata->job_id || !metadata->worker_fencing_token ||
        !metadata->assessment_revision_id || !metadata->assessment_revision_hash)
        return bc_error(error, BC_INVALID_INPUT, "CALCULATION_ARGUMENT", "", "Frozen input, output and publication metadata are required");
    WholeLife x = {.a = allocator, .schemas = registry, .bundle = bundle, .metadata = metadata,
                   .limits = limits ? *limits : bc_calculation_limits(), .error = error};
    yyjson_alc a = {allocator->allocate, allocator->resize, allocator->release, allocator->context};
    x.doc = yyjson_mut_doc_new(&a);
    if (!x.doc) (void)no_memory(&x);
    if (x.status == BC_OK) (void)initial_validation(&x);
    if (x.status == BC_OK) (void)validate_entities(&x);
    if (x.status == BC_OK) (void)validate_plan(&x);
    LifeLine *lines = NULL; size_t count = 0;
    if (x.status == BC_OK) (void)prepare_life_lines(&x, &lines, &count);
    if (x.status == BC_OK) {
        BcWaterCycleLimits water = bc_water_cycle_limits();
        water.step = water_cycle_step;
        water.step_context = &x;
        x.status = bc_water_cycle_validate_bundle(allocator, registry, bundle, &water, NULL, error);
    }
    if (x.status == BC_OK) x.status = bc_pv_numeric_validate_bundle(allocator, registry, bundle, water_cycle_step, &x, NULL, error);
    if (x.status == BC_OK) (void)validate_water_energy_overlap(&x, lines, count);
    if (x.status == BC_OK) (void)build_life_snapshot(&x, lines, count, snapshot);
    if (diagnostics) *diagnostics = x.diagnostics;
    bc_free(allocator, lines); bc_completeness_result_free(&x.completeness);
    yyjson_mut_doc_free(x.doc); return x.status;
}
BcStatus bc_calculate_whole_life(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                                 const BcCalculationMetadata *metadata, BcJson *snapshot, BcError *error) {
    return bc_calculate_whole_life_ex(allocator, registry, bundle, metadata, NULL, NULL, snapshot, error);
}

static int report_id_compare(const void *left, const void *right) {
    const BcStringView *a = left, *b = right;
    size_t n = a->len < b->len ? a->len : b->len;
    int order = n ? memcmp(a->data, b->data, n) : 0;
    return order ? order : (a->len > b->len) - (a->len < b->len);
}
BcStatus bc_whole_life_validate_report_sets(BcAllocator *a, yyjson_val *plan,
                                             yyjson_val *selection, BcError *error) {
    if (!a || !yyjson_is_obj(plan) || !yyjson_is_arr(get(plan, "report_sets")))
        return bc_error(error, BC_INVALID_INPUT, "REPORT_SELECTION_ARGUMENT", "report_set_ids",
                        "An allocator and exact frozen calculation plan are required");
    if (!selection)
        return BC_OK;
    if (!yyjson_is_arr(selection) || !yyjson_arr_size(selection))
        return bc_error(error, BC_INVALID_INPUT, "REPORT_SELECTION_INVALID", "report_set_ids",
                        "Explicit report selection must be a nonempty array");
    yyjson_val *reports = get(plan, "report_sets");
    size_t count = yyjson_arr_size(reports), requested = yyjson_arr_size(selection), bytes = 0;
    if (!count || count > 10000 || requested > 10000 ||
        !bc_size_multiply(count + requested, sizeof(BcStringView), &bytes))
        return bc_error(error, BC_RESOURCE_LIMIT, "REPORT_SELECTION_LIMIT", "report_set_ids",
                        "Report selection exceeds the finite 10000 identity budget");
    BcStringView *ids = bc_alloc(a, bytes);
    if (!ids)
        return bc_error(error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "report_set_ids",
                        "Report identity allocation failed");
    BcStatus status = BC_OK;
    yyjson_arr_iter iterator = yyjson_arr_iter_with(reports);
    for (size_t i = 0; i < count; i++) {
        ids[i] = bc_json_string(get(yyjson_arr_iter_next(&iterator), "report_set_id"));
        if (!ids[i].data || !ids[i].len)
            status = bc_error(error, BC_INVALID_INPUT, "REPORT_SELECTION_INVALID", "report_set_ids",
                              "Frozen report identities must be nonempty strings");
    }
    iterator = yyjson_arr_iter_with(selection);
    for (size_t i = 0; i < requested; i++) {
        ids[count + i] = bc_json_string(yyjson_arr_iter_next(&iterator));
        if (!ids[count + i].data || !ids[count + i].len)
            status = bc_error(error, BC_INVALID_INPUT, "REPORT_SELECTION_INVALID", "report_set_ids",
                              "Requested report identities must be nonempty strings");
    }
    if (status == BC_OK) {
        qsort(ids, count, sizeof(*ids), report_id_compare);
        qsort(ids + count, requested, sizeof(*ids), report_id_compare);
        for (size_t i = 1; i < count && status == BC_OK; i++)
            if (!report_id_compare(ids + i - 1, ids + i))
                status = bc_error(error, BC_INVALID_INPUT, "DUPLICATE_REPORT_SET", "report_sets",
                                  "Frozen plan report identities must be unique");
        for (size_t i = 0; i < requested && status == BC_OK; i++) {
            if (i && !report_id_compare(ids + count + i - 1, ids + count + i))
                status = bc_error(error, BC_INVALID_INPUT, "DUPLICATE_REPORT_SELECTION", "report_set_ids",
                                  "Requested report identities must be unique");
            else if (!bsearch(ids + count + i, ids, count, sizeof(*ids), report_id_compare))
                status = bc_error(error, BC_INVALID_INPUT, "UNKNOWN_REPORT_SET", "report_set_ids",
                                  "Requested report identity is absent from the frozen plan");
        }
        /* Frozen EXT0.3 requires a total for every plan report set and coverage
         * for every plan cell. A subset cannot be emitted by changing only the
         * output, and the request must never rewrite the immutable plan. */
        if (status == BC_OK && requested != count)
            status = bc_error(error, BC_CAPABILITY_UNAVAILABLE, "EXT_REPORT_SUBSET_UNAVAILABLE",
                              "report_set_ids", "EXT0.3 results require the complete frozen plan report set");
    }
    bc_free(a, ids);
    return status;
}
BcStatus bc_calculate_whole_life_selected_ex(BcAllocator *a, BcSchemaRegistry *registry,
                                             yyjson_val *bundle, yyjson_val *selection,
                                             const BcCalculationMetadata *metadata,
                                             const BcCalculationLimits *limits,
                                             BcCalculationDiagnostics *diagnostics,
                                             BcJson *out, BcError *error) {
    if (out) *out = (BcJson){0};
    if (diagnostics) *diagnostics = (BcCalculationDiagnostics){0};
    BcStatus status = bc_whole_life_validate_report_sets(a, get(bundle, "calculation_plan"),
                                                       selection, error);
    if (status == BC_OK)
        status = bc_calculate_whole_life_ex(a, registry, bundle, metadata, limits,
                                           diagnostics, out, error);
    return status;
}
