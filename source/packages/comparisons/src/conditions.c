#include "internal.h"
#include <stdio.h>

static bool same_field(Cp *c, yyjson_val *a, yyjson_val *b, const char *field) {
    yyjson_mut_val *left = cp_object(c), *right = cp_object(c);
    (void)cp_value(c, left, field, cp_field(a, field));
    (void)cp_value(c, right, field, cp_field(b, field));
    char x[65], y[65];
    (void)cp_hash_mutable(c, left, "record", x);
    (void)cp_hash_mutable(c, right, "record", y);
    return c->status == BC_OK && !strcmp(x, y);
}
static void check(Cp *c, const char *id, bool matched, const char *reason) {
    (void)cp_condition(c, id, matched ? "compatible" : "incompatible",
                       matched ? "Exact frozen comparison context agrees." : reason);
}
static yyjson_val *first_factor(Cp *c, unsigned side) {
    CpSide *s = &c->side[side];
    yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(s->snapshot, "lines"));
    yyjson_val *line;
    while ((line = yyjson_arr_iter_next(&it)) && cp_step(c))
        if (cp_equal(cp_field(line, "report_set_id"), cp_field(c->request, "report_set_id")))
            return cp_lookup(c, &s->factors, cp_field(line, "factor_observation_id"));
    return NULL;
}
static void strategy(Cp *c, CpSide *side) {
    bool found = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(side->profile, "rules"));
    yyjson_val *rule;
    while ((rule = yyjson_arr_iter_next(&it)) && cp_step(c))
        if (cp_is(cp_field(rule, "rule_kind"), "comparison")) {
            if (found) {
                (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_STRATEGY_AMBIGUOUS", "rules",
                              "Profile must name one supported exact comparison strategy");
                return;
            }
            found = true;
            if (!cp_is(cp_field(rule, "strategy_id"), "aligned_scope_positive_baseline_percent") ||
                !cp_is(cp_field(rule, "strategy_revision"), "1") ||
                yyjson_obj_size(cp_field(rule, "parameters"))) {
                (void)cp_fail(c, BC_CAPABILITY_UNAVAILABLE, "COMPARISON_STRATEGY_UNSUPPORTED", "rules",
                              "Frozen profile comparison strategy or parameters are unsupported");
                return;
            }
        }
    if (!found)
        (void)cp_fail(c, BC_CAPABILITY_UNAVAILABLE, "COMPARISON_STRATEGY_MISSING", "rules",
                      "Frozen profile has no explicit supported comparison strategy");
}
BcStatus cp_conditions(Cp *c) {
    CpSide *a = &c->side[0], *b = &c->side[1];
    yyjson_val *pa = cp_field(a->bundle, "project_revision"), *pb = cp_field(b->bundle, "project_revision"),
               *sa = cp_field(a->bundle, "assessment_scope"), *sb = cp_field(b->bundle, "assessment_scope");
    if (!cp_equal(cp_field(a->snapshot, "workspace_id"), cp_field(b->snapshot, "workspace_id")))
        return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_WORKSPACE_MISMATCH", "",
                       "Snapshots belong to different workspaces");
    if (!cp_equal(cp_field(a->bundle, "project_id"), cp_field(b->bundle, "project_id")))
        return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_PROJECT_MISMATCH", "",
                       "Snapshots belong to different projects");
    strategy(c, a);
    strategy(c, b);
    bool profile = cp_equal(cp_field(a->profile, "id"), cp_field(b->profile, "id")) &&
                   cp_equal(cp_field(a->profile, "content_hash"), cp_field(b->profile, "content_hash"));
    check(c, "comparison.methodology_profile", profile,
          "Different immutable methodology profiles do not establish an equivalent design saving.");
    c->methodology_change |= !profile;
    bool functional =
        cp_equal(cp_field(pa, "functional_equivalent"), cp_field(pb, "functional_equivalent")) &&
        cp_equal(cp_field(sa, "functional_equivalent"), cp_field(sb, "functional_equivalent"));
    check(c, "comparison.functional_equivalent", functional,
          "The frozen project or assessment functional equivalents differ.");
    c->methodology_change |= !functional;
    bool period = cp_equal(cp_field(pa, "reference_period"), cp_field(pb, "reference_period")) &&
                  cp_equal(cp_field(pa, "assessment_start_year"), cp_field(pb, "assessment_start_year"));
    check(c, "comparison.reference_period", period,
          "Reference period, unit or assessment start year differs.");
    c->methodology_change |= !period;
    bool boundary = cp_equal(cp_field(a->report, "role"), cp_field(b->report, "role")) &&
                    cp_bits_equal(a->report_atoms, b->report_atoms);
    check(c, "comparison.report_boundary", boundary,
          "Requested report sets have different module registries, module coverage or reporting roles.");
    c->methodology_change |= !boundary;
    bool area = cp_equal(cp_field(sa, "area_definition"), cp_field(sb, "area_definition"));
    check(
        c, "comparison.area_definition", area,
        "Area definitions differ; a shared kgCO2e unit does not establish the same service or denominator.");
    c->methodology_change |= !area;
    yyjson_val *area_a = cp_field(sa, "area_quantity_observation_id"),
               *area_b = cp_field(sb, "area_quantity_observation_id");
    if (area_a && area_b) {
        yyjson_val *qa = cp_lookup(c, &a->quantities, area_a), *qb = cp_lookup(c, &b->quantities, area_b);
        check(c, "comparison.area_quantity",
              qa && qb && cp_equal(cp_field(qa, "value"), cp_field(qb, "value")) &&
                  cp_equal(cp_field(qa, "unit"), cp_field(qb, "unit")),
              "Pinned area quantities or units differ or cannot be resolved.");
    } else if (area_a || area_b)
        (void)cp_condition(
            c, "comparison.area_quantity", "unknown",
            "Only one snapshot supplies a pinned area quantity; equivalence requires an explicit review.");
    yyjson_val *fa = first_factor(c, 0), *fb = first_factor(c, 1);
    if (fa && fb) {
        bool method = cp_equal(cp_field(fa, "method"), cp_field(fb, "method")) &&
                      cp_equal(cp_field(fa, "indicator_id"), cp_field(fb, "indicator_id"));
        check(c, "comparison.method_indicator", method,
              "Actual numeric methods or indicators differ in the requested report set.");
        c->methodology_change |= !method;
    } else if (fa || fb)
        (void)cp_condition(c, "comparison.method_indicator", "unknown",
                           "One requested report has no known numeric contribution to align.");
    if (!same_field(c, sa, sb, "excluded_scopes")) {
        (void)cp_condition(
            c, "comparison.exclusions", "unknown",
            "Assessment exclusions or their pinned rules differ; the known matched cut remains limited.");
        c->methodology_change = true;
    }
    bool datasets = same_field(c, cp_field(a->bundle, "scenario_revision"),
                               cp_field(b->bundle, "scenario_revision"), "dataset_revision_refs");
    (void)cp_condition(c, "comparison.dataset_revisions", "compatible",
                       datasets
                           ? "Exact frozen dataset revision pins agree."
                           : "Different exact dataset revision pins are retained in the source manifest; "
                             "only the checked physical and numeric cut is aligned.");
    for (unsigned side = 0; side < 2 && c->status == BC_OK; ++side) {
        yyjson_val *scenario = cp_field(c->side[side].bundle, "scenario_revision");
        yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(scenario, "dependency_nodes"));
        yyjson_val *node;
        bool stale = false;
        while ((node = yyjson_arr_iter_next(&it)) && cp_step(c))
            stale |= !cp_is(cp_field(node, "state"), "current");
        if (stale)
            (void)cp_condition(
                c, "comparison.dependencies", "unknown",
                "Frozen scenario contains a non-current dependency; no unconditional saving is established.");
    }
    if (c->status == BC_OK && !profile && c->incompatible)
        (void)cp_condition(c, "comparison.non_equivalent_totals", "incompatible",
                           "Required numeric fields retain separate requested source totals and their "
                           "unranked difference; they are not an equivalent-scope saving.");
    return c->status;
}
static yyjson_mut_val *requirements_projection(Cp *c, yyjson_val *record) {
    yyjson_mut_val *root = cp_object(c), *rows = cp_array(c);
    yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(record, "requirements"));
    yyjson_val *r;
    while ((r = yyjson_arr_iter_next(&it)) && cp_step(c)) {
        yyjson_mut_val *v = cp_object(c);
        yyjson_obj_iter object = yyjson_obj_iter_with(r);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&object)))
            if (!cp_is(key, "evidence_ids"))
                (void)cp_value(c, v, cp_text(key), yyjson_obj_iter_get_val(key));
        (void)cp_append(c, rows, v);
    }
    (void)cp_put(c, root, "requirements", rows);
    return root;
}
BcStatus cp_material_conditions(Cp *c, CpLine **lines, size_t count) {
    CpLine *one[2] = {NULL, NULL};
    for (size_t i = 0; i < count; ++i)
        if (lines[i]->use && !one[lines[i]->side])
            one[lines[i]->side] = lines[i];
    if (!one[0] || !one[1])
        return c->status;
    yyjson_val *req[2] = {NULL, NULL}, *quantity[2] = {NULL, NULL};
    for (unsigned i = 0; i < 2 && c->status == BC_OK; ++i) {
        CpSide *s = &c->side[i];
        req[i] =
            cp_lookup(c, &s->requirements, cp_field(one[i]->use, "application_requirements_revision_id"));
        yyjson_val *qid = cp_field(one[i]->flow, "quantity_observation_id");
        if (!qid)
            qid = cp_field(one[i]->use, "quantity_observation_id");
        quantity[i] = cp_lookup(c, &s->quantities, qid);
    }
    char left[65], right[65];
    (void)cp_hash_mutable(c, requirements_projection(c, req[0]), "record", left);
    (void)cp_hash_mutable(c, requirements_projection(c, req[1]), "record", right);
    char id[128];
    (void)snprintf(id, sizeof(id), "comparison.requirements.%s", cp_text(cp_field(one[0]->line, "scope_id")));
    check(c, id, req[0] && req[1] && !strcmp(left, right),
          "Application requirements differ within an aligned physical scope; function cannot be assumed "
          "equivalent.");
    bool same_product = cp_equal(cp_field(one[0]->factor, "product_variant_id"),
                                 cp_field(one[1]->factor, "product_variant_id"));
    c->design_change |= !same_product;
    if (quantity[0] && quantity[1]) {
        c->quantity_change |= !cp_equal(cp_field(quantity[0], "value"), cp_field(quantity[1], "value"));
        bool unit = cp_equal(cp_field(quantity[0], "unit"), cp_field(quantity[1], "unit"));
        if (!unit) {
            (void)snprintf(id, sizeof(id), "comparison.quantity_unit.%s",
                           cp_text(cp_field(one[0]->line, "scope_id")));
            check(c, id, false,
                  "Selected source quantity units differ; no cross-snapshot physical equivalence "
                  "conversion is inferred.");
            c->methodology_change = true;
        }
    }
    if (same_product)
        c->data_change |=
            !cp_equal(cp_field(one[0]->factor, "content_hash"), cp_field(one[1]->factor, "content_hash"));
    return c->status;
}
