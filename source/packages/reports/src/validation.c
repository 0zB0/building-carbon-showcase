#include "internal.h"
#include <stdio.h>

static bool entity_key(Rp *r, const char *definition, const char *id, char key[256], size_t *length) {
    if (r->status != BC_OK)
        return false;
    int n = snprintf(key, 256, "%s:%s", definition, id);
    if (n < 1 || n >= 256) {
        (void)rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_ENTITY_KEY_LIMIT", "origin",
                      "Typed source identity exceeds its finite protocol key limit");
        return false;
    }
    *length = (size_t)n;
    return true;
}
yyjson_val *rp_entity(Rp *r, yyjson_val *definition, yyjson_val *id) {
    char key[256];
    size_t length = 0;
    if (!entity_key(r, rp_text(definition), rp_text(id), key, &length))
        return NULL;
    return rp_find_key(r, &r->entities, (BcStringView){key, length});
}
BcStatus rp_entities(Rp *r, yyjson_val *payload) {
    static const char *const kinds[][2] = {{"contexts", "ProjectContext"},
                                           {"areas", "AreaRevision"},
                                           {"factors", "FactorRevision"},
                                           {"conversions", "PhysicalConversion"},
                                           {"construction_activities", "ConstructionActivity"},
                                           {"models", "OperationalModelRevision"},
                                           {"buildings", "BuildingDescription"},
                                           {"zones", "Zone"},
                                           {"envelope", "EnvelopeElement"},
                                           {"use_schedules", "UseSchedule"},
                                           {"climate", "ClimateInput"},
                                           {"systems", "TechnicalSystem"},
                                           {"equipment", "EquipmentInstance"},
                                           {"refrigerant_inventories", "RefrigerantInventory"},
                                           {"refrigerant_movements", "RefrigerantMovement"},
                                           {"demands", "EnergyDemand"},
                                           {"delivered", "DeliveredEnergy"},
                                           {"intensities", "EnergyIntensity"},
                                           {"demand_conversions", "DemandConversion"},
                                           {"energy_balances", "EnergyBalance"},
                                           {"water_inputs", "WaterInputExtension"},
                                           {"events", "LifecycleEventExtension"},
                                           {"declared_aggregations", "DeclaredEventAggregation"},
                                           {"treatment_flows", "TreatmentFlow"},
                                           {"shipments", "Shipment"},
                                           {"legs", "TransportLegExtension"},
                                           {"reviews", "InputReviewDecision"},
                                           {"rules", "MappingRule"}};
    for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds) && rp_step(r); ++i) {
        yyjson_arr_iter it = yyjson_arr_iter_with(rp_get(payload, kinds[i][0]));
        yyjson_val *value;
        while ((value = yyjson_arr_iter_next(&it)) && r->status == BC_OK) {
            char key[256];
            size_t length = 0;
            if (!entity_key(r, kinds[i][1], rp_text(rp_get(value, "id")), key, &length))
                break;
            yyjson_mut_val *name = yyjson_mut_strncpy(r->doc, key, length);
            if (!name) {
                (void)rp_oom(r);
                break;
            }
            (void)rp_index_append(r, &r->entities, value, "id");
            if (r->status == BC_OK)
                r->entities.entries[r->entities.count - 1].key =
                    (BcStringView){yyjson_mut_get_str(name), length};
        }
    }
    return r->status;
}

static BcStatus digest(Rp *r, yyjson_val *value, BcCanonicalProfile profile, const char *kind,
                       const char *member) {
    if (!rp_step(r))
        return r->status;
    char hash[65];
    r->status = bc_canonical_digest_ex(r->a, profile, value, kind, BC_CALCULATION_PRIVATE_CANONICAL_BYTES,
                                       hash, r->error);
    if (r->status == BC_OK && !rp_is(rp_get(value, member), hash))
        (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_SEAL_MISMATCH", member,
                      "Frozen report input does not match its exact canonical seal");
    return r->status;
}
static BcStatus remember(Rp *r, yyjson_val *value, BcCanonicalProfile profile, const char *collection) {
    if (!rp_step(r))
        return r->status;
    if (r->record_count >= r->limits.max_records)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_RECORD_LIMIT", "",
                       "Frozen report record collection exceeds its finite limit");
    if (r->record_count == r->record_capacity) {
        size_t n = r->record_capacity ? r->record_capacity * 2 : 128, bytes = 0;
        if (n < r->record_capacity || n > r->limits.max_records)
            n = r->limits.max_records;
        if (!bc_size_multiply(n, sizeof(RpRecord), &bytes))
            return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_SIZE_OVERFLOW", "",
                           "Frozen record table size overflow");
        void *p = bc_resize(r->a, r->records, r->record_capacity * sizeof(RpRecord), bytes);
        if (!p)
            return rp_oom(r);
        r->records = p;
        r->record_capacity = n;
    }
    r->records[r->record_count++] = (RpRecord){value, profile, collection, false};
    return r->status;
}
BcStatus rp_record_seals(Rp *r, yyjson_val *value, BcCanonicalProfile profile, const char *collection,
                         size_t depth) {
    if (!rp_step(r))
        return r->status;
    if (depth > 64)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_DEPTH_LIMIT", "",
                       "Frozen report input exceeds the finite nesting limit");
    if (yyjson_is_obj(value)) {
        if (rp_get(value, "state_hash"))
            (void)digest(r, value, profile, "state", "state_hash");
        if (rp_get(value, "id") && rp_get(value, "content_hash") && yyjson_obj_size(value) > 2) {
            if (rp_get(value, "workspace_id") &&
                !rp_equal(rp_get(value, "workspace_id"), rp_get(r->snapshot, "workspace_id")))
                return rp_fail(r, BC_INVALID_INPUT, "REPORT_WORKSPACE_MISMATCH", collection,
                               "Frozen record belongs to another workspace");
            if (rp_get(value, "project_id") &&
                !rp_equal(rp_get(value, "project_id"), rp_get(r->base, "project_id")))
                return rp_fail(r, BC_INVALID_INPUT, "REPORT_PROJECT_MISMATCH", collection,
                               "Frozen record belongs to another project");
            (void)digest(r, value, profile, "record", "content_hash");
            if (r->status == BC_OK)
                (void)remember(r, value, profile, collection);
        }
        yyjson_obj_iter it = yyjson_obj_iter_with(value);
        yyjson_val *key;
        size_t leaves=0;
        while ((key = yyjson_obj_iter_next(&it)) && r->status == BC_OK) {
            BcCanonicalProfile child = profile;
            if (profile == BC_CANONICAL_WHOLE_LIFE &&
                (rp_is(key, "base_bundle") || rp_is(key, "base_calculation_snapshot") ||
                 rp_is(key, "base_support_records")))
                child = BC_CANONICAL_BASE;
            yyjson_val *item=yyjson_obj_iter_get_val(key);
            if(depth>=64 || yyjson_is_obj(item) || yyjson_is_arr(item))
                (void)rp_record_seals(r,item,child,rp_text(key),depth+1);
            else if((leaves++%64)==0 && !rp_step(r))break;
        }
    } else if (yyjson_is_arr(value)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(value);
        yyjson_val *row;size_t leaves=0;
        while ((row = yyjson_arr_iter_next(&it)) && r->status == BC_OK) {
            if(depth>=64 || yyjson_is_obj(row) || yyjson_is_arr(row))
                (void)rp_record_seals(r,row,profile,collection,depth+1);
            else if((leaves++%64)==0 && !rp_step(r))break;
        }
    }
    return r->status;
}
static int record_order(const void *a, const void *b) {
    const RpRecord *x = a, *y = b;
    if (x->profile != y->profile)
        return (x->profile > y->profile) - (x->profile < y->profile);
    int order =
        rp_view_order(bc_json_string(rp_get(x->record, "id")), bc_json_string(rp_get(y->record, "id")));
    return order ? order : strcmp(x->collection, y->collection);
}
static BcStatus records_sort(Rp *r) {
    if (r->status != BC_OK)
        return r->status;
    if (r->record_count)
        qsort(r->records, r->record_count, sizeof(RpRecord), record_order);
    size_t used = 0;
    for (size_t i = 0; i < r->record_count && rp_step(r); ++i) {
        RpRecord *row = &r->records[i];
        if (used && r->records[used - 1].profile == row->profile &&
            rp_equal(rp_get(r->records[used - 1].record, "id"), rp_get(row->record, "id"))) {
            if (!rp_equal(rp_get(r->records[used - 1].record, "content_hash"),
                          rp_get(row->record, "content_hash")))
                return rp_fail(r, BC_INVALID_INPUT, "REPORT_IMMUTABLE_ID_CONFLICT", "",
                               "One immutable source identity has different frozen contents");
        } else
            r->records[used++] = *row;
    }
    r->record_count = used;
    r->diagnostics.records = used;
    return r->status;
}
static BcStatus metadata(Rp *r) {
    if (strcmp(r->metadata->template_revision, BC_REPORT_STATIC_TEMPLATE_V1))
        return rp_fail(r, BC_CAPABILITY_UNAVAILABLE, "REPORT_TEMPLATE_UNSUPPORTED", "template_revision",
                       "This serializer implements only carbon-report-v1");
    if (strlen(r->metadata->created_by) > 200 || !*r->metadata->created_by ||
        strlen(r->metadata->template_revision) > 200 || !*r->metadata->template_revision)
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_METADATA_INVALID", "",
                       "Caller actor and fixed template identity exceed the metadata policy");
    yyjson_mut_val *value = rp_object(r);
    (void)rp_word(r, value, "id", r->metadata->report_id);
    (void)rp_word(r, value, "created_at", r->metadata->created_at);
    (void)rp_word(r, value, "build_hash", r->metadata->renderer_build_hash);
    (void)rp_word(r, value, "source_hash", r->metadata->snapshot_artifact_hash);
    BcString bytes = {0};
    BcJson doc = {0};
    (void)rp_json_mutable(r, value, &bytes);
    if (r->status == BC_OK)
        r->status = bc_json_parse(r->a, bytes.data, bytes.len, NULL, &doc, r->error);
    bc_string_free(&bytes);
    static const char *const fields[][2] = {
        {"id", "Id"}, {"created_at", "UtcTimestamp"}, {"build_hash", "Hash"}, {"source_hash", "Hash"}};
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields) && rp_step(r); ++i)
        r->status = bc_schema_validate(r->schemas, "base", fields[i][1],
                                       rp_get(yyjson_doc_get_root(doc.doc), fields[i][0]), r->error);
    bc_json_free(&doc);
    if (r->status == BC_OK && !rp_is(rp_get(r->request, "template_revision"), r->metadata->template_revision))
        (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_TEMPLATE_PIN_MISMATCH", "template_revision",
                      "Request does not select the fixed server template revision");
    return r->status;
}
static BcStatus elements(Rp *r) {
    if (r->context.element_revisions && !yyjson_is_arr(r->context.element_revisions))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_CONTEXT_INVALID", "element_revisions",
                       "Supplemental elements must be a borrowed strict array");
    RpIndex scopes = {0};
    (void)rp_index(r, rp_get(r->scope, "included_scope_ids"), "", &scopes);
    yyjson_arr_iter it = yyjson_arr_iter_with(r->context.element_revisions);
    yyjson_val *element;
    while ((element = yyjson_arr_iter_next(&it)) && rp_step(r)) {
        r->status = bc_schema_validate(r->schemas, "base", "ElementRevision", element, r->error);
        yyjson_val *model = rp_get(r->base, "active_model_revision");
        if (r->status == BC_OK && (!rp_equal(rp_get(element, "model_revision"), model) ||
                                   !rp_find(r, &scopes, rp_get(element, "id"))))
            (void)rp_fail(
                r, BC_INVALID_INPUT, "REPORT_ELEMENT_MODEL_MISMATCH", "element_revisions",
                "Supplemental element is not bound to the exact active model and included physical scope");
        if (r->status == BC_OK)
            (void)rp_record_seals(r, element, BC_CANONICAL_BASE, "element_revisions", 0);
        if (r->status == BC_OK)
            (void)rp_index_append(r, &r->elements, element, "id");
    }
    bc_free(r->a, scopes.entries);
    return rp_index_sort(r, &r->elements);
}
BcStatus rp_validate(Rp *r) {
    if (!rp_step(r))
        return r->status;
    r->status = bc_schema_validate(r->schemas, "base", "ReportRequest", r->request, r->error);
    if (r->status == BC_OK)
        (void)metadata(r);
    const bool base = r->family == BC_REPORT_BASE;
    if (rp_step(r))
        r->status = bc_schema_validate_ex(r->schemas, base ? "base" : "whole_life",
                                          base ? "CalculationSnapshot" : "ExtendedCalculationSnapshot",
                                          r->snapshot, BC_CALCULATION_PRIVATE_SCHEMA_STEPS, r->error);
    if (r->status != BC_OK)
        return r->status;
    if (!rp_equal(rp_get(r->request, "snapshot_result_hash"), rp_get(r->snapshot, "result_hash")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_RESULT_PIN_MISMATCH", "snapshot_result_hash",
                       "Report request does not pin the exact supplied immutable result");
    r->bundle = rp_get(r->snapshot, "input_bundle");
    r->base = base ? r->bundle : rp_get(r->bundle, "base_bundle");
    r->profile = rp_get(r->base, "methodology_profile");
    r->registry = rp_get(r->profile, "module_registry");
    r->project = rp_get(r->base, "project_revision");
    r->scope = rp_get(r->base, "assessment_scope");
    if (!rp_equal(rp_get(r->snapshot, "workspace_id"), rp_get(r->bundle, "workspace_id")) ||
        !rp_equal(rp_get(r->snapshot, "workspace_id"), rp_get(r->base, "workspace_id")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_WORKSPACE_MISMATCH", "",
                       "Snapshot and frozen bundle workspaces differ");
    if (!base && (!rp_equal(rp_get(r->snapshot, "project_id"), rp_get(r->bundle, "project_id")) ||
                  !rp_equal(rp_get(r->bundle, "project_id"), rp_get(r->base, "project_id"))))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_PROJECT_MISMATCH", "",
                       "Snapshot and frozen bundle projects differ");
    (void)digest(r, r->snapshot, base ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE, "result", "result_hash");
    (void)digest(r, r->base, BC_CANONICAL_BASE, "input", "input_hash");
    if (!base) {
        (void)digest(r, r->bundle, BC_CANONICAL_WHOLE_LIFE, "input", "input_hash");
        yyjson_val *source = rp_get(r->bundle, "base_calculation_snapshot"),
                   *pin = rp_get(r->snapshot, "base_result_ref");
        (void)digest(r, source, BC_CANONICAL_BASE, "result", "result_hash");
        (void)digest(r, rp_get(source, "input_bundle"), BC_CANONICAL_BASE, "input", "input_hash");
        if (r->status == BC_OK &&
            (!rp_equal(rp_get(pin, "id"), rp_get(source, "id")) ||
             !rp_equal(rp_get(pin, "result_hash"), rp_get(source, "result_hash")) ||
             !rp_equal(rp_get(rp_get(source, "input_bundle"), "input_hash"), rp_get(r->base, "input_hash"))))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_BASE_RESULT_PIN_MISMATCH", "base_result_ref",
                          "Extension does not bind the exact embedded base input and result");
        (void)rp_index(r, rp_get(source, "lines"), "stable_line_key", &r->base_lines);
    }
    (void)rp_record_seals(r, r->snapshot, base ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE, "snapshot", 0);
    static const struct {
        const char *collection;
        size_t offset;
    } indices[] = {{"factor_observations", offsetof(Rp, base_factors)},
                   {"evidence", offsetof(Rp, evidence)},
                   {"physical_flows", offsetof(Rp, flows)},
                   {"lifecycle_events", offsetof(Rp, events)},
                   {"material_uses", offsetof(Rp, materials)},
                   {"conversions", offsetof(Rp, conversions)}};
    for (size_t i = 0; i < sizeof(indices) / sizeof(*indices) && r->status == BC_OK; ++i)
        (void)rp_index(r, rp_get(r->base, indices[i].collection), "id",
                       (RpIndex *)((unsigned char *)r + indices[i].offset));
    (void)rp_index(r, rp_get(r->profile, "report_sets"), "report_set_id", &r->reports);
    (void)rp_index(r, rp_get(r->registry, "modules"), "module_id", &r->modules);
    (void)rp_index(r, rp_get(r->scope, "included_scope_ids"), "", &r->scopes);
    if (!base) {
        (void)rp_index(r, rp_get(rp_get(r->bundle, "calculation_plan"), "report_sets"), "report_set_id",
                       &r->plan_reports);
        yyjson_arr_iter supports = yyjson_arr_iter_with(rp_get(r->bundle, "base_support_records"));
        yyjson_val *support;
        while ((support = yyjson_arr_iter_next(&supports)) && rp_step(r)) {
            const char *definition = rp_text(rp_get(support, "definition"));
            yyjson_val *record = rp_get(support, "record");
            r->status = bc_schema_validate_ex(r->schemas, "base", definition, record,
                                              BC_CALCULATION_PRIVATE_SCHEMA_STEPS, r->error);
            if (rp_is(rp_get(support, "definition"), "Evidence"))
                (void)rp_index_append(r, &r->evidence, record, "id");
            else if (rp_is(rp_get(support, "definition"), "ImpactObservation"))
                (void)rp_index_append(r, &r->base_factors, record, "id");
        }
        (void)rp_index_sort(r, &r->evidence);
        (void)rp_index_sort(r, &r->base_factors);
        yyjson_arr_iter resources = yyjson_arr_iter_with(rp_get(r->bundle, "resource_revisions"));
        yyjson_val *resource;
        while ((resource = yyjson_arr_iter_next(&resources)) && rp_step(r)) {
            (void)rp_entities(r, rp_get(resource, "payload"));
            yyjson_arr_iter factors = yyjson_arr_iter_with(rp_get(rp_get(resource, "payload"), "factors"));
            yyjson_val *factor;
            while ((factor = yyjson_arr_iter_next(&factors)) && r->status == BC_OK)
                (void)rp_index_append(r, &r->ext_factors, factor, "id");
            yyjson_arr_iter areas = yyjson_arr_iter_with(rp_get(rp_get(resource, "payload"), "areas"));
            yyjson_val *area;
            while ((area = yyjson_arr_iter_next(&areas)) && r->status == BC_OK)
                (void)rp_index_append(r, &r->areas, area, "id");
        }
        (void)rp_index_sort(r, &r->ext_factors);
        (void)rp_index_sort(r, &r->areas);
        (void)rp_index_sort(r, &r->entities);
    }
    (void)elements(r);
    (void)records_sort(r);
    yyjson_arr_iter formats = yyjson_arr_iter_with(rp_get(r->request, "formats"));
    yyjson_val *format;
    while ((format = yyjson_arr_iter_next(&formats)) && rp_step(r)) {
        r->csv_requested |= rp_is(format, "csv");
        r->portable_requested |= rp_is(format, "portable_json");
        r->pdf_requested |= rp_is(format, "pdf");
    }
    return r->status;
}
