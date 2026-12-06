#include "internal.h"
#include "bc/average_replacements.h"
#include "bc/average_v2_period.h"

static yyjson_val *target_id(yyjson_val *target) {
    yyjson_val *id = rp_get(target, "id");
    return id ? id : rp_get(rp_get(target, "revision"), "id");
}
static BcStatus decimal_value(Rp *r, yyjson_val *value) {
    BcStringView text = bc_json_string(value);
    if (text.len > 1024)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_DECIMAL_LIMIT", "lines",
                       "Report decimal exceeds the finite native lexical policy");
    if (!bc_decimal_is_canonical(text.data, text.len))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_DECIMAL_INVALID", "lines",
                       "Report preserves only canonical finite decimal strings");
    return r->status;
}
static BcStatus stable_key(Rp *r, yyjson_val *line) {
    yyjson_mut_val *key = rp_array(r);
    if (r->family == BC_REPORT_BASE) {
        static const char *const fields[] = {"physical_flow_id",     "event_id",           "scope_id",
                                             "material_use_id",      "coverage_key",       "report_set_id",
                                             "reporting_module_id",  "method_revision_id", "indicator_id",
                                             "factor_observation_id"};
        for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
            (void)rp_push(r, key, rp_copy(r, rp_get(line, fields[i])));
    } else {
        static const char *const paths[][3] = {{"origin", "namespace", NULL},
                                               {"origin", "target", "definition"},
                                               {"origin", "target", "@id"},
                                               {"physical_flow_key", NULL, NULL},
                                               {"event_key", NULL, NULL},
                                               {"event_time_years", NULL, NULL},
                                               {"coverage_key", NULL, NULL},
                                               {"report_set_id", NULL, NULL},
                                               {"reporting_module", "registry_revision_id", NULL},
                                               {"reporting_module", "module_id", NULL},
                                               {"factor", "namespace", NULL},
                                               {"factor", "target", "@id"},
                                               {"method_revision_id", NULL, NULL},
                                               {"indicator_id", NULL, NULL},
                                               {"source_allocation_ref", NULL, NULL},
                                               {"activity_interval", NULL, NULL},
                                               {"module_mapping_ref", NULL, NULL}};
        for (size_t i = 0; i < sizeof(paths) / sizeof(*paths); ++i) {
            yyjson_val *value = line;
            for (size_t j = 0; j < 3 && paths[i][j]; ++j)
                value = !strcmp(paths[i][j], "@id") ? target_id(value) : rp_get(value, paths[i][j]);
            (void)rp_push(r, key, rp_copy(r, value));
        }
    }
    char hash[65];
    (void)rp_digest_mutable(r, key, r->family == BC_REPORT_BASE ? BC_CANONICAL_JSON : BC_CANONICAL_WHOLE_LIFE,
                            NULL, hash);
    if (r->status == BC_OK && !rp_is(rp_get(line, "stable_line_key"), hash))
        (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_STABLE_KEY_MISMATCH", "stable_line_key",
                      "Source ledger line violates its frozen stable identity recipe");
    return r->status;
}
static int line_order(const void *a, const void *b) {
    return rp_view_order(bc_json_string(rp_get(((const RpLine *)a)->value, "stable_line_key")),
                         bc_json_string(rp_get(((const RpLine *)b)->value, "stable_line_key")));
}
static BcStatus module_in_report(Rp *r, yyjson_val *definition, yyjson_val *registry, yyjson_val *id) {
    if (!rp_equal(registry, rp_get(r->registry, "id")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_MODULE_REGISTRY_MISMATCH", "lines",
                       "Ledger reporting module belongs to a different frozen registry");
    yyjson_val *module = rp_find(r, &r->modules, id);
    if (!module && r->status == BC_OK)
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_MODULE_UNRESOLVED", "lines",
                       "Ledger reporting module cannot be resolved");
    yyjson_arr_iter atoms = yyjson_arr_iter_with(rp_get(module, "atomic_module_ids"));
    yyjson_val *atom;
    while ((atom = yyjson_arr_iter_next(&atoms)) && rp_step(r)) {
        bool found = false;
        yyjson_arr_iter refs = yyjson_arr_iter_with(rp_get(definition, "module_refs"));
        yyjson_val *ref;
        while ((ref = yyjson_arr_iter_next(&refs)) && rp_step(r)) {
            if (!rp_equal(rp_get(ref, "registry_revision_id"), registry))
                continue;
            yyjson_val *candidate = rp_find(r, &r->modules, rp_get(ref, "module_id"));
            yyjson_arr_iter covered = yyjson_arr_iter_with(rp_get(candidate, "atomic_module_ids"));
            yyjson_val *value;
            while ((value = yyjson_arr_iter_next(&covered)) && rp_step(r))
                found |= rp_equal(value, atom);
            if (found)
                break;
        }
        if (!found && r->status == BC_OK)
            return rp_fail(r, BC_INVALID_INPUT, "REPORT_LINE_OUTSIDE_REPORT", "report_set_id",
                           "Ledger contribution lies outside its pinned profile report boundary");
    }
    return r->status;
}
static BcStatus base_line(Rp *r, RpLine *line) {
    yyjson_val *value = line->value;
    line->factor = rp_find(r, &r->base_factors, rp_get(value, "factor_observation_id"));
    line->flow = rp_find(r, &r->flows, rp_get(value, "physical_flow_id"));
    line->event = rp_find(r, &r->events, rp_get(value, "event_id"));
    line->scope = rp_get(value, "scope_id");
    if (!rp_find(r, &r->scopes, line->scope) && r->status == BC_OK)
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_LINE_OUTSIDE_SCOPE", "lines",
                       "Numeric ledger contribution is not in the exact frozen included physical scope");
    if (r->status == BC_OK && (!line->factor || !line->flow || !line->event))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_LINE_SOURCE_UNRESOLVED", "lines",
                       "Numeric source line cannot resolve its exact factor, flow or event");
    if (r->status == BC_OK &&
        (!rp_equal(rp_get(value, "workspace_id"), rp_get(r->snapshot, "workspace_id")) ||
         !rp_equal(line->scope, rp_get(line->flow, "scope_id")) ||
         !rp_equal(line->scope, rp_get(line->event, "physical_scope_id"))))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_LINE_SCOPE_MISMATCH", "lines",
                       "Ledger source does not bind its workspace and physical event scope");
    line->activity = rp_get(rp_get(value, "activity"), "value");
    line->activity_unit = rp_get(rp_get(rp_get(value, "activity"), "unit"), "unit_id");
    line->module = rp_get(value, "reporting_module_id");
    line->evidence = rp_get(value, "evidence_ids");
    line->factor_value = rp_get(line->factor, "value");
    line->factor_amount = rp_get(rp_get(line->factor, "reference_basis"), "quantity");
    line->factor_unit = rp_get(rp_get(rp_get(line->factor, "reference_basis"), "unit"), "unit_id");
    line->factor_numerator = rp_get(rp_get(line->factor, "numerator_unit"), "unit_id");
    if (r->status == BC_OK && !rp_equal(rp_get(rp_get(value, "activity"), "unit"),
                                        rp_get(rp_get(line->factor, "reference_basis"), "unit")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_ACTIVITY_UNIT_MISMATCH", "activity",
                       "Ledger activity does not preserve its exact factor reference unit");
    (void)rp_citations_allowed(r, line->evidence, false);
    yyjson_arr_iter steps = yyjson_arr_iter_with(rp_get(value, "conversion_steps"));
    yyjson_val *step;
    while ((step = yyjson_arr_iter_next(&steps)) && rp_step(r))
        if (!rp_find(r, &r->conversions, rp_get(step, "conversion_observation_id")) && r->status == BC_OK)
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_CONVERSION_UNRESOLVED", "conversion_steps",
                          "Conversion proof is absent from the exact frozen input");
    line->factor_allowed = rp_factor_allowed(r, line->factor, false);
    return r->status;
}
static BcStatus extension_line(Rp *r, RpLine *line) {
    yyjson_val *value = line->value, *ref = rp_get(value, "factor"), *target = rp_get(ref, "target");
    bool base = rp_is(rp_get(ref, "namespace"), "base");
    if ((base && !rp_is(rp_get(target, "definition"), "ImpactObservation")) ||
        (!base && (!rp_is(rp_get(ref, "namespace"), "extension") ||
                   !rp_is(rp_get(target, "definition"), "FactorRevision"))))
        return rp_fail(
            r, BC_CAPABILITY_UNAVAILABLE, "REPORT_FACTOR_REFERENCE_UNSUPPORTED", "factor",
            "Ledger factor reference is not a supported exact base observation or extension factor");
    line->factor = rp_find(r, base ? &r->base_factors : &r->ext_factors, target_id(target));
    if (!line->factor && r->status == BC_OK)
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_FACTOR_UNRESOLVED", "factor",
                       "Ledger factor is absent from the exact frozen source collection");
    if (r->status == BC_OK && base &&
        !rp_equal(rp_get(line->factor, "content_hash"), rp_get(rp_get(target, "revision"), "content_hash")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_FACTOR_PIN_MISMATCH", "factor",
                       "Ledger factor does not bind the exact base revision hash");
    line->activity = rp_get(value, "activity_value");
    line->activity_unit = rp_get(value, "activity_unit_id");
    line->module = rp_get(rp_get(value, "reporting_module"), "module_id");
    line->evidence = rp_get(value, "evidence_refs");
    line->factor_value =
        base ? rp_get(line->factor, "value") : rp_get(rp_get(line->factor, "value"), "value");
    line->factor_amount = base ? rp_get(rp_get(line->factor, "reference_basis"), "quantity")
                               : rp_get(rp_get(line->factor, "reference_quantity"), "value");
    line->factor_unit = base ? rp_get(rp_get(rp_get(line->factor, "reference_basis"), "unit"), "unit_id")
                             : rp_get(rp_get(line->factor, "reference_quantity"), "unit_id");
    line->factor_numerator = base ? rp_get(rp_get(line->factor, "numerator_unit"), "unit_id")
                                  : rp_get(rp_get(line->factor, "value"), "unit_id");
    if (r->status == BC_OK && !rp_equal(line->activity_unit, line->factor_unit))
        return rp_fail(
            r, BC_INVALID_INPUT, "REPORT_ACTIVITY_UNIT_MISMATCH", "activity_unit_id",
            "Ledger activity unit differs from its original pinned factor reference quantity unit");
    (void)rp_citations_allowed(r, line->evidence, true);
    yyjson_val *base_key = rp_get(value, "source_base_line_key");
    if (base_key && !yyjson_is_null(base_key)) {
        yyjson_val *source = rp_find(r, &r->base_lines, base_key);
        if (r->status == BC_OK &&
            (!source || !rp_equal(rp_get(source, "result_kgco2e"), rp_get(value, "result_kgco2e"))))
            return rp_fail(r, BC_INVALID_INPUT, "REPORT_BASE_LINE_TRANSFER_MISMATCH", "source_base_line_key",
                           "Transferred contribution does not preserve the exact embedded base line result");
        line->scope = rp_get(source, "scope_id");
    }
    line->factor_allowed = rp_factor_allowed(r, line->factor, !base);
    yyjson_val *origin = rp_get(value, "origin"), *origin_target = rp_get(origin, "target");
    if (rp_is(rp_get(origin, "namespace"), "extension"))
        line->origin = rp_entity(r, rp_get(origin_target, "definition"), target_id(origin_target));
    else if (rp_is(rp_get(origin, "namespace"), "base") &&
             rp_is(rp_get(origin_target, "definition"), "MaterialUseRevision")) {
        line->origin = rp_find(r, &r->materials, target_id(origin_target));
        if (r->status == BC_OK && line->origin &&
            !rp_equal(rp_get(line->origin, "content_hash"),
                      rp_get(rp_get(origin_target, "revision"), "content_hash")))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_ORIGIN_PIN_MISMATCH", "origin",
                          "Transferred base material origin differs from its frozen revision hash");
    }
    if (!line->origin && r->status == BC_OK)
        (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_ORIGIN_UNRESOLVED", "origin",
                      "Source activity origin is absent from its exact frozen typed source collection");
    return r->status;
}
typedef struct {
    yyjson_val *record;
    BcString sum;
} Total;
static int total_order(const void *a, const void *b) {
    return rp_view_order(bc_json_string(rp_get(((const Total *)a)->record, "report_set_id")),
                         bc_json_string(rp_get(((const Total *)b)->record, "report_set_id")));
}
typedef struct {
    char value[65];
} CoverageIdentity;
static int identity_order(const void *a, const void *b) {
    return strcmp(((const CoverageIdentity *)a)->value, ((const CoverageIdentity *)b)->value);
}
static BcStatus coverage_identities(Rp *r, yyjson_val *array, CoverageIdentity **out, size_t *count) {
    *out = NULL;
    *count = yyjson_arr_size(array);
    size_t bytes = 0;
    if (*count > r->limits.max_records || !bc_size_multiply(*count, sizeof(CoverageIdentity), &bytes))
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_RECORD_LIMIT", "coverage",
                       "Coverage identities exceed the finite report record limit");
    *out = bc_alloc(r->a, bytes ? bytes : 1);
    if (!*out)
        return rp_oom(r);
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *value;
    size_t position = 0;
    static const char *const fields[] = {"coverage_key", "scope_id", "reporting_module", "report_set_id"};
    while ((value = yyjson_arr_iter_next(&it)) && rp_step(r)) {
        yyjson_mut_val *key = rp_object(r);
        for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
            (void)rp_value(r, key, fields[i], rp_get(value, fields[i]));
        (void)rp_digest_mutable(r, key, BC_CANONICAL_JSON, NULL, (*out)[position++].value);
    }
    if (r->status == BC_OK && *count)
        qsort(*out, *count, sizeof(CoverageIdentity), identity_order);
    for (size_t i = 1; i < *count && rp_step(r); ++i)
        if (!identity_order(&(*out)[i - 1], &(*out)[i]))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_DUPLICATE", "coverage",
                          "Source coverage repeats an exact physical/reporting identity");
    return r->status;
}
typedef struct {
    char key[65];
    yyjson_val *cell;
    size_t line_count;
} CoverageLink;
static int link_order(const void *a, const void *b) {
    return strcmp(((const CoverageLink *)a)->key, ((const CoverageLink *)b)->key);
}
static BcStatus link_key(Rp *r, yyjson_val *value, char key[65]) {
    yyjson_mut_val *identity = rp_object(r);
    static const char *const fields[] = {"coverage_key", "report_set_id", "reporting_module"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
        (void)rp_value(r, identity, fields[i], rp_get(value, fields[i]));
    return rp_digest_mutable(r, identity, BC_CANONICAL_JSON, NULL, key);
}
static bool computed(yyjson_val *cell_value) {
    yyjson_val *state = rp_get(cell_value, "state");
    return rp_is(state, "calculated_specific") || rp_is(state, "calculated_generic") ||
           rp_is(state, "assumed");
}
static BcStatus extension_coverage_links(Rp *r, yyjson_val *cells) {
    size_t count = yyjson_arr_size(cells), bytes = 0;
    if (!bc_size_multiply(count, sizeof(CoverageLink), &bytes))
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_SIZE_OVERFLOW", "coverage",
                       "Coverage linkage size overflow");
    CoverageLink *links = bc_alloc(r->a, bytes ? bytes : 1);
    if (!links)
        return rp_oom(r);
    memset(links, 0, bytes);
    yyjson_arr_iter it = yyjson_arr_iter_with(cells);
    for (size_t i = 0; i < count && rp_step(r); ++i) {
        links[i].cell = yyjson_arr_iter_next(&it);
        (void)link_key(r, links[i].cell, links[i].key);
    }
    if (r->status == BC_OK)
        qsort(links, count, sizeof(CoverageLink), link_order);
    for (size_t i = 1; i < count && rp_step(r); ++i)
        if (!link_order(&links[i - 1], &links[i]))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_LINK_AMBIGUOUS", "coverage",
                          "One coverage/report/module identity resolves to multiple physical coverage cells");
    RpIndex owners = {0};
    yyjson_val *source_owners = rp_get(rp_get(r->bundle, "calculation_plan"), "process_owners");
    (void)rp_index(r, source_owners, "coverage_key", &owners);
    if (r->status == BC_OK && owners.count != yyjson_arr_size(source_owners))
        (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_OWNER_DUPLICATE", "process_owners",
                      "Frozen calculation plan repeats a physical process owner");
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i) {
        RpLine *line = &r->lines[i];
        CoverageLink key = {0};
        (void)link_key(r, line->value, key.key);
        CoverageLink *match =
            r->status == BC_OK ? bsearch(&key, links, count, sizeof(CoverageLink), link_order) : NULL;
        if (r->status == BC_OK && (!match || !computed(match->cell) ||
                                   (line->scope && !rp_equal(line->scope, rp_get(match->cell, "scope_id")))))
            (void)rp_fail(
                r, BC_INVALID_INPUT, "REPORT_LEDGER_COVERAGE_MISMATCH", "lines",
                "Numeric line does not bind exactly one computed source coverage cell in its physical scope");
        if (match)
            ++match->line_count;
        yyjson_val *owner = rp_find(r, &owners, rp_get(line->value, "coverage_key"));
        if (r->status == BC_OK &&
            (!owner || !rp_equal(rp_get(owner, "owner"), rp_get(line->value, "origin"))))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_LEDGER_OWNER_MISMATCH", "origin",
                          "Numeric line origin differs from its exact frozen process owner");
    }
    for (size_t i = 0; i < count && rp_step(r); ++i)
        if (computed(links[i].cell) && !links[i].line_count)
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COMPUTED_COVERAGE_WITHOUT_LINE", "coverage",
                          "Computed source coverage has no preserved numeric ledger contribution");
    bc_free(r->a, owners.entries);
    bc_free(r->a, links);
    return r->status;
}
static BcStatus verify_coverage(Rp *r) {
    yyjson_val *source = rp_get(r->snapshot, "coverage"), *cells = rp_get(source, "cells");
    bool base = r->family == BC_REPORT_BASE;
    bool complete = rp_is(rp_get(source, base ? "completeness" : "profile_completeness"), "complete");
    if (yyjson_arr_size(cells) > r->limits.max_records)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_RECORD_LIMIT", "coverage",
                       "Frozen coverage exceeds the finite report record limit");
    RpIndex scopes = {0};
    if (base) {
        for (size_t i = 0; i < r->scopes.count && r->status == BC_OK; ++i)
            (void)rp_index_append(r, &scopes, r->scopes.entries[i].value, "");
        yyjson_arr_iter excluded = yyjson_arr_iter_with(rp_get(r->scope, "excluded_scopes"));
        yyjson_val *value;
        while ((value = yyjson_arr_iter_next(&excluded)) && r->status == BC_OK)
            (void)rp_index_append(r, &scopes, rp_get(value, "scope_id"), "");
        (void)rp_index_sort(r, &scopes);
    }
    yyjson_arr_iter it = yyjson_arr_iter_with(cells);
    yyjson_val *cell_value;
    while ((cell_value = yyjson_arr_iter_next(&it)) && rp_step(r)) {
        yyjson_val *state = rp_get(cell_value, "state");
        if (complete && (rp_is(state, "missing") || rp_is(state, "blocked")))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_CLAIM_INVALID", "coverage",
                          "Complete source coverage contains missing or blocked processes");
        yyjson_val *module = rp_get(cell_value, base ? "module" : "reporting_module");
        if (r->status == BC_OK &&
            (!rp_equal(rp_get(module, "registry_revision_id"), rp_get(r->registry, "id")) ||
             !rp_find(r, &r->modules, rp_get(module, "module_id"))))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_MODULE_UNRESOLVED", "coverage",
                          "Source coverage module is outside the exact frozen registry");
        if (base && !rp_find(r, &scopes, rp_get(cell_value, "scope_id")) && r->status == BC_OK)
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_SCOPE_MISMATCH", "coverage",
                          "Source coverage names a physical scope absent from the frozen assessment");
        (void)rp_citations_allowed(r, rp_get(cell_value, base ? "evidence_ids" : "evidence_refs"), !base);
    }
    bc_free(r->a, scopes.entries);
    if (!base && r->status == BC_OK) {
        CoverageIdentity *actual = NULL, *expected = NULL;
        size_t actual_count = 0, expected_count = 0;
        (void)coverage_identities(r, cells, &actual, &actual_count);
        (void)coverage_identities(r, rp_get(rp_get(r->bundle, "calculation_plan"), "required_coverage"),
                                  &expected, &expected_count);
        if (r->status == BC_OK && actual_count != expected_count)
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_PLAN_MISMATCH", "coverage",
                          "Source coverage does not contain the exact frozen required inventory");
        for (size_t i = 0; i < actual_count && rp_step(r); ++i)
            if (identity_order(&actual[i], &expected[i]))
                (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_PLAN_MISMATCH", "coverage",
                              "Source coverage differs from the exact required physical/report/module keys");
        bc_free(r->a, actual);
        bc_free(r->a, expected);
        if (r->status == BC_OK)
            (void)extension_coverage_links(r, cells);
        if (rp_is(rp_get(source, "result_scope_label"), "whole_life")) {
            if (!complete)
                (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_CLAIM_INVALID", "coverage",
                              "Whole-life source label conflicts with partial profile coverage");
            for (size_t i = 0; i < r->plan_reports.count && rp_step(r); ++i)
                if (!yyjson_get_bool(rp_get(r->plan_reports.entries[i].value, "whole_life_scope_allowed")))
                    (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_CLAIM_INVALID", "coverage",
                                  "Frozen report plan does not permit a whole-life result label");
        }
    }
    return r->status;
}
static BcStatus normalization(Rp *r, yyjson_val *total) {
    if (r->family == BC_REPORT_BASE || !rp_step(r))
        return r->status;
    yyjson_val *report = rp_find(r, &r->plan_reports, rp_get(total, "report_set_id"));
    yyjson_val *expected_area = rp_get(report, "normalization_area_ref"),
               *normal = rp_get(total, "normalization");
    if (yyjson_is_null(expected_area)) {
        if (!yyjson_is_null(normal))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_NORMALIZATION_PIN_MISMATCH", "normalization",
                          "Source metric introduces an unrequested normalization area");
        return r->status;
    }
    if (!yyjson_is_obj(normal) || !rp_equal(rp_get(normal, "area_ref"), expected_area) ||
        !rp_equal(rp_get(normal, "time_basis"), rp_get(report, "normalization_time_basis")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_NORMALIZATION_PIN_MISMATCH", "normalization",
                       "Source metric does not preserve the exact requested area and time basis");
    yyjson_val *period = rp_get(r->project, "reference_period");
    if (!rp_is(rp_get(rp_get(period, "unit"), "unit_id"), "year") ||
        !rp_equal(rp_get(period, "value"), rp_get(normal, "period_years")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_NORMALIZATION_PERIOD_MISMATCH", "normalization",
                       "Source metric has a different exact reference period");
    yyjson_val *area = rp_find(r, &r->areas, rp_get(expected_area, "id")), *quantity = rp_get(area, "value");
    if (r->status == BC_OK &&
        (!area || !rp_is(rp_get(area, "review_state"), "accepted") ||
         !rp_is(rp_get(quantity, "state"), "known") || !rp_is(rp_get(quantity, "unit_id"), "m2")))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_NORMALIZATION_AREA_UNAVAILABLE", "normalization",
                       "Pinned area is not an accepted known square-metre value");
    int sign = 0;
    if (r->status == BC_OK)
        r->status = bc_decimal_compare_numbers(bc_json_string(rp_get(quantity, "value")),
                                               (BcStringView){"0", 1}, &sign, r->error);
    if (r->status == BC_OK && sign <= 0)
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_NORMALIZATION_AREA_UNAVAILABLE", "normalization",
                       "Pinned normalization area must be positive");
    BcString denominator = {0}, expected = {0};
    BcStringView basis = bc_json_string(rp_get(quantity, "value"));
    if (rp_is(rp_get(normal, "time_basis"), "per_year")) {
        (void)rp_calculate(r, BC_DECIMAL_MULTIPLY, basis, bc_json_string(rp_get(normal, "period_years")),
                           &denominator);
        basis = (BcStringView){denominator.data, denominator.len};
    }
    (void)rp_calculate(r, BC_DECIMAL_DIVIDE, bc_json_string(rp_get(total, "known_total_kgco2e")), basis,
                       &expected);
    if (r->status == BC_OK && !rp_is(rp_get(normal, "total_per_m2"), expected.data))
        (void)rp_fail(
            r, BC_INVALID_INPUT, "REPORT_NORMALIZATION_VALUE_MISMATCH", "normalization",
            "Existing normalized metric differs from its exact frozen ledger total and denominator pins");
    bc_string_free(&denominator);
    bc_string_free(&expected);
    return r->status;
}
static BcStatus totals(Rp *r) {
    size_t count = yyjson_arr_size(rp_get(r->snapshot, "report_totals")), bytes = 0;
    if (r->family != BC_REPORT_BASE && count != r->plan_reports.count)
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_TOTAL_PLAN_MISMATCH", "report_totals",
                       "Extension totals do not contain the complete exact frozen report plan");
    if (count > r->limits.max_records || !bc_size_multiply(count, sizeof(Total), &bytes))
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_RECORD_LIMIT", "report_totals",
                       "Report total collection exceeds its finite record limit");
    Total *rows = bc_alloc(r->a, bytes ? bytes : 1);
    if (!rows)
        return rp_oom(r);
    memset(rows, 0, bytes);
    yyjson_arr_iter it = yyjson_arr_iter_with(rp_get(r->snapshot, "report_totals"));
    for (size_t i = 0; i < count; ++i)
        rows[i].record = yyjson_arr_iter_next(&it);
    qsort(rows, count, sizeof(Total), total_order);
    for (size_t i = 0; i < count && rp_step(r); ++i) {
        if (i && !total_order(&rows[i - 1], &rows[i]))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_TOTAL_DUPLICATE", "report_totals",
                          "Report set occurs more than once in the pinned result");
        yyjson_val *id = rp_get(rows[i].record, "report_set_id");
        yyjson_val *definition = rp_find(r, r->family == BC_REPORT_BASE ? &r->reports : &r->plan_reports, id);
        if (!definition && r->status == BC_OK)
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_SET_UNRESOLVED", "report_totals",
                          "Requested result report set is absent from the exact frozen profile/plan");
        (void)decimal_value(r, rp_get(rows[i].record, "known_total_kgco2e"));
    }
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i) {
        yyjson_val *id = rp_get(r->lines[i].value, "report_set_id");
        BcStringView key = bc_json_string(id);
        size_t lo = 0, hi = count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (rp_view_order(bc_json_string(rp_get(rows[mid].record, "report_set_id")), key) < 0)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo == count || !rp_equal(rp_get(rows[lo].record, "report_set_id"), id))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_LINE_WITHOUT_TOTAL", "lines",
                          "Ledger line has no corresponding pinned report total");
        else
            (void)rp_add(r, &rows[lo].sum, rp_get(r->lines[i].value, "result_kgco2e"));
    }
    for (size_t i = 0; i < count && rp_step(r); ++i) {
        const char *sum = rows[i].sum.data ? rows[i].sum.data : "0";
        if (!rp_is(rp_get(rows[i].record, "known_total_kgco2e"), sum))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_LEDGER_TOTAL_MISMATCH", "report_totals",
                          "Pinned report total differs from its original stable-order ledger sum");
        bool complete = yyjson_get_bool(
            rp_get(rows[i].record, r->family == BC_REPORT_BASE ? "complete" : "complete_for_profile"));
        yyjson_val *coverage = rp_get(r->snapshot, "coverage");
        if (complete &&
            !rp_is(rp_get(coverage, r->family == BC_REPORT_BASE ? "completeness" : "profile_completeness"),
                   "complete"))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_COVERAGE_CLAIM_INVALID", "report_totals",
                          "Complete report total conflicts with partial source coverage");
        (void)normalization(r, rows[i].record);
    }
    for (size_t i = 0; i < count; ++i)
        bc_string_free(&rows[i].sum);
    bc_free(r->a, rows);
    return r->status;
}
BcStatus rp_prepare_lines(Rp *r) {
    size_t count = yyjson_arr_size(rp_get(r->snapshot, "lines")), bytes = 0;
    if (count > r->limits.max_lines || !bc_size_multiply(count, sizeof(RpLine), &bytes))
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_LINE_LIMIT", "lines",
                       "Report ledger exceeds its finite line limit");
    r->lines = bc_alloc(r->a, bytes ? bytes : 1);
    if (!r->lines)
        return rp_oom(r);
    memset(r->lines, 0, bytes);
    yyjson_arr_iter it = yyjson_arr_iter_with(rp_get(r->snapshot, "lines"));
    for (size_t i = 0; i < count && rp_step(r); ++i) {
        RpLine *line = &r->lines[r->line_count++];
        line->value = yyjson_arr_iter_next(&it);
        (void)stable_key(r, line->value);
        if (r->status == BC_OK)
            r->status = bc_canonical_digest_ex(
                r->a, r->family == BC_REPORT_BASE ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE, line->value,
                "record", BC_CALCULATION_PRIVATE_CANONICAL_BYTES, line->hash, r->error);
        if (r->status == BC_OK) {
            if (r->family == BC_REPORT_BASE)
                (void)base_line(r, line);
            else
                (void)extension_line(r, line);
        }
        if (r->status != BC_OK)
            break;
        yyjson_val *method = rp_get(line->factor, "method");
        if (!rp_equal(rp_get(line->value, "method_revision_id"), rp_get(method, "method_revision_id")) ||
            !rp_equal(rp_get(line->value, "indicator_id"), rp_get(line->factor, "indicator_id")))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_LINE_METHOD_MISMATCH", "lines",
                          "Ledger method/indicator differs from its exact pinned factor");
        yyjson_val *report = rp_find(r, r->family == BC_REPORT_BASE ? &r->reports : &r->plan_reports,
                                     rp_get(line->value, "report_set_id"));
        if (!report && r->status == BC_OK)
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_SET_UNRESOLVED", "report_set_id",
                          "Ledger report set cannot be resolved");
        if (r->family != BC_REPORT_BASE)
            report = rp_find(r, &r->reports, rp_get(report, "profile_report_set_id"));
        yyjson_val *registry = r->family == BC_REPORT_BASE
                                   ? rp_get(line->value, "module_registry_revision_id")
                                   : rp_get(rp_get(line->value, "reporting_module"), "registry_revision_id");
        (void)module_in_report(r, report, registry, line->module);
        (void)decimal_value(r, line->activity);
        (void)decimal_value(r, rp_get(line->value, "result_kgco2e"));
        (void)decimal_value(r, line->factor_value);
        (void)decimal_value(r, line->factor_amount);
        if (line->scope)
            line->element = rp_find(r, &r->elements, line->scope);
        if (!line->element)
            ++r->diagnostics.unclassified_lines;
        if (!line->factor_allowed)
            ++r->diagnostics.restricted_factor_lines;
    }
    if (r->line_count)
        qsort(r->lines, r->line_count, sizeof(RpLine), line_order);
    for (size_t i = 1; i < r->line_count && rp_step(r); ++i)
        if (!line_order(&r->lines[i - 1], &r->lines[i]))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_STABLE_KEY_DUPLICATE", "lines",
                          "Report ledger contains duplicate stable identities");
    if (r->status == BC_OK)
        (void)verify_coverage(r);
    if (r->status == BC_OK)
        (void)totals(r);
    r->diagnostics.lines = r->line_count;
    if (r->diagnostics.unclassified_lines)
        (void)rp_diagnostic(r, "ELEMENT_CATEGORY_UNAVAILABLE",
                            "No exact included ElementRevision/model pin supplies a category for these "
                            "lines; category remains unclassified.",
                            r->diagnostics.unclassified_lines);
    if (r->diagnostics.restricted_factor_lines)
        (void)rp_diagnostic(r, "FACTOR_REFERENCE_ONLY",
                            "Licensed or unknown-rights factor bytes/numeric source fields are references "
                            "only; original project results remain explicit.",
                            r->diagnostics.restricted_factor_lines);
    return r->status;
}
static bool average_factor(Rp *r,yyjson_val *factor) {
    if(rp_is(rp_get(factor,"rule_id"),BC_AVERAGE_REPLACEMENT_COUNT))return true;
    yyjson_val *conditions=rp_get(rp_get(factor,"reference_basis"),"conditions");
    for(size_t i=0;i<yyjson_arr_size(conditions)&&rp_step(r);i++)
        if(rp_is(rp_get(yyjson_arr_get(conditions,i),"property_namespace"),BC_AVERAGE_REPLACEMENT_NAMESPACE))return true;
    return false;
}
BcStatus rp_prepare_average_periods(Rp *r) {
    BcAverageV2Limits limits = bc_average_v2_limits();
    limits.max_reference_checks = r->limits.max_reference_checks;
    limits.cancelled = r->limits.cancelled;
    limits.cancellation_context = r->limits.cancellation_context;
    bool required_v2 = false;
    if (r->status == BC_OK)
        r->status = bc_average_v2_period_required(r->a, r->base, &limits, &required_v2, r->error);
    if (r->status != BC_OK) return r->status;
    if (required_v2 || r->context.average_replacement_capture_v2 || r->context.average_replacement_rows_v2)
        return rp_prepare_average_periods_v2(r);
    yyjson_val *capture=r->context.average_replacement_capture;
    if((!capture||yyjson_is_null(capture))&&!bc_average_replacement_capture_required(r->base))return r->status;
    if(!rp_step(r))return r->status;
    r->status=bc_average_replacement_period_view(r->a,r->schemas,capture,r->snapshot,
        &r->average_period_view,r->error);
    if(r->status!=BC_OK)return r->status;
    yyjson_val *rows=rp_get(yyjson_doc_get_root(r->average_period_view.doc),"attributions");
    (void)rp_index(r,rows,"stable_line_key",&r->average_periods);
    if(r->status==BC_OK&&r->average_periods.count!=yyjson_arr_size(rows))
        (void)rp_fail(r,BC_INVALID_INPUT,"REPORT_AVERAGE_PERIOD_DUPLICATE","attributions",
            "One whole-period contribution needs one exact line attribution");
    size_t matched=0;
    for(size_t i=0;i<r->line_count&&rp_step(r);i++) {
        RpLine *line=&r->lines[i];
        line->period_attribution=rp_find(r,&r->average_periods,rp_get(line->value,"stable_line_key"));
        if(line->period_attribution) {
            if(!rp_equal(rp_get(line->period_attribution,"report_set_id"),rp_get(line->value,"report_set_id"))||
               !rp_is(line->module,"B4")||!average_factor(r,line->factor))
                (void)rp_fail(r,BC_INVALID_INPUT,"REPORT_AVERAGE_PERIOD_LINE","attributions",
                    "Period attribution must identify its exact selected B4 source line");
            matched++;
        }else if(average_factor(r,line->factor))
            (void)rp_fail(r,BC_STORAGE_FAILURE,"REPORT_AVERAGE_PERIOD_REQUIRED","attributions",
                "An average source must not be rendered as a time-zero replacement occurrence");
    }
    if(r->status==BC_OK&&matched!=r->average_periods.count)
        (void)rp_fail(r,BC_INVALID_INPUT,"REPORT_AVERAGE_PERIOD_LINE_MISSING","attributions",
            "Captured period attribution has no unique retained report line");
    if(r->status==BC_OK&&matched)
        (void)rp_diagnostic(r,"AVERAGE_PERIOD_PRODUCTION_ONLY",
            "Nonnormative replacement-production aggregate over the entire reference period. "
            "Installation at year zero is physical provenance, not a B4 occurrence. "
            "Replacement dates and future terminal-instance history are not modelled; "
            "this does not establish complete standard B4 or whole-life coverage.",matched);
    return r->status;
}
