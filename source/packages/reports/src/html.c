#include "internal.h"

static void row(RpBuffer *b, const char *label, yyjson_val *value) {
    (void)rp_literal(b, "<tr><th scope=\"row\">");
    (void)rp_literal(b, label);
    (void)rp_literal(b, "</th><td>");
    (void)rp_html_value(b, value);
    (void)rp_literal(b, "</td></tr>");
}
static void cell(RpBuffer *b, yyjson_val *value) {
    (void)rp_literal(b, "<td>");
    (void)rp_html_value(b, value);
    (void)rp_literal(b, "</td>");
}
static void literal_cell(RpBuffer *b, const char *value) {
    (void)rp_literal(b, "<td>");
    (void)rp_html_text(b, (BcStringView){value, strlen(value)});
    (void)rp_literal(b, "</td>");
}
static void mutable_pre(RpBuffer *b, yyjson_mut_val *value) {
    BcString json = {0};
    (void)rp_json_mutable(b->report, value, &json);
    (void)rp_literal(b, "<pre>");
    (void)rp_html_text(b, (BcStringView){json.data, json.len});
    (void)rp_literal(b, "</pre>");
    bc_string_free(&json);
}
static BcStringView category(RpLine *line) {
    return line->element ? bc_json_string(rp_get(line->element, "ifc_class"))
                         : (BcStringView){"unclassified", 12};
}
static int common_order(RpLine *a, RpLine *b) {
    return rp_view_order(bc_json_string(rp_get(a->value, "report_set_id")),
                         bc_json_string(rp_get(b->value, "report_set_id")));
}
static int by_module(const void *a, const void *b) {
    RpLine *x = *(RpLine *const *)a, *y = *(RpLine *const *)b;
    int order = common_order(x, y);
    if (!order)
        order = rp_view_order(bc_json_string(x->module), bc_json_string(y->module));
    return order ? order
                 : rp_view_order(bc_json_string(rp_get(x->value, "stable_line_key")),
                                 bc_json_string(rp_get(y->value, "stable_line_key")));
}
static int by_category(const void *a, const void *b) {
    RpLine *x = *(RpLine *const *)a, *y = *(RpLine *const *)b;
    int order = common_order(x, y);
    if (!order)
        order = rp_view_order(category(x), category(y));
    return order ? order
                 : rp_view_order(bc_json_string(rp_get(x->value, "stable_line_key")),
                                 bc_json_string(rp_get(y->value, "stable_line_key")));
}
static void breakdown(RpBuffer *b, bool modules) {
    Rp *r = b->report;
    size_t bytes = 0;
    if (!bc_size_multiply(r->line_count, sizeof(RpLine *), &bytes)) {
        (void)rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_SIZE_OVERFLOW", "", "Breakdown table size overflow");
        return;
    }
    RpLine **ordered = bc_alloc(r->a, bytes ? bytes : 1);
    if (!ordered) {
        (void)rp_oom(r);
        return;
    }
    for (size_t i = 0; i < r->line_count; ++i)
        ordered[i] = &r->lines[i];
    qsort(ordered, r->line_count, sizeof(*ordered), modules ? by_module : by_category);
    (void)rp_literal(b, modules ? "<h2>Reporting modules</h2>" : "<h2>Element categories</h2>");
    (void)rp_literal(b, "<table><thead><tr><th>Report set</th><th>Category / module</th><th>Known "
                        "contribution [kgCO₂e]</th><th>Ledger rows</th></tr></thead><tbody>");
    for (size_t first = 0; first < r->line_count && rp_step(r);) {
        size_t end = first + 1;
        while (end < r->line_count && !common_order(ordered[first], ordered[end]) &&
               (modules ? rp_equal(ordered[first]->module, ordered[end]->module)
                        : !rp_view_order(category(ordered[first]), category(ordered[end]))))
            ++end;
        BcString sum = {0};
        for (size_t i = first; i < end && r->status == BC_OK; ++i)
            (void)rp_add(r, &sum, rp_get(ordered[i]->value, "result_kgco2e"));
        (void)rp_literal(b, "<tr>");
        cell(b, rp_get(ordered[first]->value, "report_set_id"));
        (void)rp_literal(b, "<td>");
        (void)rp_html_text(b, modules ? bc_json_string(ordered[first]->module) : category(ordered[first]));
        (void)rp_literal(b, "</td>");
        literal_cell(b, sum.data ? sum.data : "0");
        yyjson_mut_val *count = rp_integer(r, end - first);
        BcString count_json = {0};
        (void)rp_json_mutable(r, count, &count_json);
        literal_cell(b, count_json.data ? count_json.data : "");
        bc_string_free(&count_json);
        (void)rp_literal(b, "</tr>");
        bc_string_free(&sum);
        first = end;
    }
    (void)rp_literal(b, "</tbody></table><p>These views aggregate the same original ledger rows. Report sets "
                        "are kept separate; aggregate modules are not split into invented components.</p>");
    bc_free(r->a, ordered);
}
static yyjson_val *coverage_module(yyjson_val *cell_value) {
    yyjson_val *ref = rp_get(cell_value, "module");
    return ref ? ref : rp_get(cell_value, "reporting_module");
}
static int coverage_order(const void *a, const void *b) {
    yyjson_val *x = *(yyjson_val *const *)a, *y = *(yyjson_val *const *)b;
    yyjson_val *xm = coverage_module(x), *ym = coverage_module(y);
    int order =
        rp_view_order(bc_json_string(rp_get(x, "report_set_id")), bc_json_string(rp_get(y, "report_set_id")));
    if (!order)
        order = rp_view_order(bc_json_string(rp_get(xm, "registry_revision_id")),
                              bc_json_string(rp_get(ym, "registry_revision_id")));
    if (!order)
        order =
            rp_view_order(bc_json_string(rp_get(xm, "module_id")), bc_json_string(rp_get(ym, "module_id")));
    if (!order)
        order = rp_view_order(bc_json_string(rp_get(x, "state")), bc_json_string(rp_get(y, "state")));
    return order;
}
static void coverage(RpBuffer *b) {
    Rp *r = b->report;
    yyjson_val *source = rp_get(r->snapshot, "coverage"), *array = rp_get(source, "cells");
    size_t count = yyjson_arr_size(array), bytes = 0;
    if (count > r->limits.max_records || !bc_size_multiply(count, sizeof(yyjson_val *), &bytes)) {
        (void)rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_RECORD_LIMIT", "coverage",
                      "Coverage table exceeds its finite record limit");
        return;
    }
    yyjson_val **ordered = bc_alloc(r->a, bytes ? bytes : 1);
    if (!ordered) {
        (void)rp_oom(r);
        return;
    }
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    for (size_t i = 0; i < count; ++i)
        ordered[i] = yyjson_arr_iter_next(&it);
    qsort(ordered, count, sizeof(*ordered), coverage_order);
    (void)rp_literal(
        b, "<h2>Missing, excluded and known processes</h2><p>Counts below preserve every source coverage "
           "cell, grouped by report set, module registry, module and state. Exact physical scope IDs, "
           "reasons and evidence remain in the companion integrity manifest. Missing, blocked, excluded and "
           "not-applicable cells are never numeric zero.</p><p>Exact reporting registry: <code>");
    (void)rp_html_value(b, rp_get(r->registry, "id"));
    (void)rp_literal(b, "</code></p><table><thead><tr><th>Coverage scope</th><th>Module</th><th>State</th>"
                        "<th>Cell count</th></tr></thead><tbody>");
    for (size_t first = 0; first < count && rp_step(r);) {
        size_t end = first + 1;
        while (end < count && !coverage_order(&ordered[first], &ordered[end]))
            ++end;
        yyjson_val *value = ordered[first], *module = coverage_module(value);
        (void)rp_literal(b, "<tr>");
        if (rp_get(value, "report_set_id"))
            cell(b, rp_get(value, "report_set_id"));
        else
            literal_cell(b, "Frozen assessment input");
        cell(b, rp_get(module, "module_id"));
        cell(b, rp_get(value, "state"));
        BcString number = {0};
        yyjson_mut_val *n = rp_integer(r, end - first);
        (void)rp_json_mutable(r, n, &number);
        literal_cell(b, number.data ? number.data : "");
        bc_string_free(&number);
        (void)rp_literal(b, "</tr>");
        first = end;
    }
    (void)rp_literal(b, "</tbody></table><h3>Source limitations</h3><pre>");
    (void)rp_html_value(b, rp_get(source, "limitations"));
    (void)rp_literal(b, "</pre>");
    bc_free(r->a, ordered);
}
static void contributions(RpBuffer *b) {
    Rp *r = b->report;
    RpLine *largest[10] = {0};
    size_t used = 0;
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i) {
        BcStringView value = bc_json_string(rp_get(r->lines[i].value, "result_kgco2e"));
        if (value.len && value.data[0] == '-') {
            ++value.data;
            --value.len;
        }
        size_t position = 0;
        for (; position < used && rp_step(r); ++position) {
            BcStringView other = bc_json_string(rp_get(largest[position]->value, "result_kgco2e"));
            if (other.len && other.data[0] == '-') {
                ++other.data;
                --other.len;
            }
            int order = 0;
            r->status = bc_decimal_compare_numbers(value, other, &order, r->error);
            if (r->status != BC_OK || order > 0)
                break;
        }
        if (position < 10 && r->status == BC_OK) {
            if (used < 10)
                ++used;
            for (size_t j = used - 1; j > position; --j)
                largest[j] = largest[j - 1];
            largest[position] = &r->lines[i];
        }
    }
    (void)rp_literal(b,
                     "<h2>Largest known contributions by absolute magnitude</h2><table><thead><tr><th>Report "
                     "set</th><th>Module</th><th>Activity</th><th>Activity unit</th><th>Contribution "
                     "[kgCO₂e]</th><th>Stable line key</th></tr></thead><tbody>");
    for (size_t i = 0; i < used && rp_step(r); ++i) {
        RpLine *line = largest[i];
        (void)rp_literal(b, "<tr>");
        cell(b, rp_get(line->value, "report_set_id"));
        cell(b, line->module);
        cell(b, line->activity);
        cell(b, line->activity_unit);
        cell(b, rp_get(line->value, "result_kgco2e"));
        cell(b, rp_get(line->value, "stable_line_key"));
        (void)rp_literal(b, "</tr>");
    }
    (void)rp_literal(
        b,
        "</tbody></table><p>Signs are preserved. A negative contribution is a declared signed result, not an "
        "automatic cross-boundary credit. D, D1 and D2 remain in their actual pinned reporting views.</p>");
}
static void ledger(RpBuffer *b) {
    Rp *r = b->report;
    if(r->average_periods.count)
        (void)rp_literal(b,"<h2>Quantity, factor, method and period proof</h2>"
            "<p>Period-average B4 rows cover the entire stated reference period; they are not replacement "
            "occurrences at installation year zero. That installation is physical source provenance only. "
            "This explicit nonnormative convention covers replacement production only. Replacement dates, "
            "future terminal-instance history, complete standard B4 and whole-life coverage are not asserted.</p>"
            "<table><thead><tr><th>Report / module</th><th>Activity / unit</th><th>Factor value / "
            "reference amount / unit</th><th>Result [kgCO₂e]</th><th>Time basis [years]</th></tr></thead><tbody>");
    else (void)rp_literal(
        b, "<h2>Quantity, factor, method and event proof</h2><p>Activity and unit are shown before "
           "conversion to climate impact. Event time and interval describe replacement, operational or "
           "terminal contributions exactly as retained in the source ledger. Factor reference amount/unit "
           "are original source values; absent licensed fields are references, not "
           "zero.</p><table><thead><tr><th>Report / module</th><th>Activity / unit</th><th>Factor value / "
           "reference amount / unit</th><th>Result [kgCO₂e]</th><th>Event time "
           "[years]</th></tr></thead><tbody>");
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i) {
        RpLine *line = &r->lines[i];
        yyjson_val *value = line->value;
        (void)rp_literal(b, "<tr><td>");
        (void)rp_html_value(b, rp_get(value, "report_set_id"));
        (void)rp_literal(b, " / ");
        (void)rp_html_value(b, line->module);
        (void)rp_literal(b, "</td><td>");
        (void)rp_html_value(b, line->activity);
        (void)rp_literal(b, " ");
        (void)rp_html_value(b, line->activity_unit);
        (void)rp_literal(b, "</td><td>");
        if (line->factor_allowed) {
            (void)rp_html_value(b, line->factor_value);
            (void)rp_literal(b, " ");
            (void)rp_html_value(b, line->factor_numerator);
            (void)rp_literal(b, " / ");
            (void)rp_html_value(b, line->factor_amount);
            (void)rp_literal(b, " ");
            (void)rp_html_value(b, line->factor_unit);
        } else
            (void)rp_literal(b, "Reference only: source rights do not permit these factor fields.");
        (void)rp_literal(b, "</td>");
        cell(b, rp_get(value, "result_kgco2e"));
        if(line->period_attribution) {
            (void)rp_literal(b,"<td>Whole period [");
            (void)rp_html_value(b,rp_get(line->period_attribution,"period_start_years"));
            (void)rp_literal(b,", ");
            (void)rp_html_value(b,rp_get(line->period_attribution,"period_end_years"));
            (void)rp_literal(b,"] years; aggregate without a modelled replacement date. "
                "Installation at 0 years is provenance only.</td>");
        }else cell(b, rp_get(value, "event_time_years"));
        (void)rp_literal(b, "</tr>");
    }
    (void)rp_literal(b, "</tbody></table><h2>Detailed ledger provenance</h2><p>Full identities and original "
                        "source context are set out below, separately from the compact numeric ledger.</p>");
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i) {
        RpLine *line = &r->lines[i];
        yyjson_val *value = line->value;
        (void)rp_literal(b, "<section><h3>Proof for ");
        (void)rp_html_value(b, rp_get(value, "report_set_id"));
        (void)rp_literal(b, " / ");
        (void)rp_html_value(b, line->module);
        if(line->period_attribution) {
            (void)rp_literal(b,"</h3><p>Whole-period replacement-production aggregate [");
            (void)rp_html_value(b,rp_get(line->period_attribution,"period_start_years"));
            (void)rp_literal(b,", ");
            (void)rp_html_value(b,rp_get(line->period_attribution,"period_end_years"));
            (void)rp_literal(b,"] years. Average replacement count: ");
            (void)rp_html_value(b,rp_get(line->period_attribution,"replacement_count"));
            (void)rp_literal(b,". This is a nonnormative production-only period aggregate, not an event at "
                "year zero. The original installation is provenance; no future terminal history is modelled.</p><h3>Source pins");
        }
        (void)rp_literal(b, "</h3><p>Method / indicator: ");
        (void)rp_html_value(b, rp_get(value, "method_revision_id"));
        (void)rp_literal(b, " / ");
        (void)rp_html_value(b, rp_get(value, "indicator_id"));
        (void)rp_literal(b, "</p><p>Stable line key: <code>");
        (void)rp_html_value(b, rp_get(value, "stable_line_key"));
        (void)rp_literal(b, "</code><br>Source factor: ");
        (void)rp_html_value(b, rp_get(line->factor, "id"));
        (void)rp_literal(b, "<br>Evidence: ");
        (void)rp_html_value(b, line->evidence);
        if (r->family == BC_REPORT_WHOLE_LIFE) {
            (void)rp_literal(b, "<br>Interval: ");
            (void)rp_html_value(b, rp_get(value, "activity_interval"));
            (void)rp_literal(b, "<br>Source allocation: ");
            (void)rp_html_value(b, rp_get(value, "source_allocation_ref"));
            (void)rp_literal(b, "<br>Origin: ");
            (void)rp_html_value(b, rp_get(value, "origin"));
            (void)rp_literal(b, "</p>");
            if (line->origin && rp_disclosable(r, line->origin, 0)) {
                static const char *const source_fields[] = {
                    "quantity",          "value",          "mass",
                    "input_mass",        "output_mass",    "activity",
                    "schedule",          "event_type",     "time_years",
                    "affected_fraction", "stage_fraction", "processing_yield",
                    "energy_basis",      "source_kind",    "conversion_ref",
                    "resource_path",     "flow_refs"};
                yyjson_mut_val *source = rp_object(r);
                for (size_t j = 0; j < sizeof(source_fields) / sizeof(*source_fields) && r->status == BC_OK;
                     ++j) {
                    yyjson_val *source_value = rp_get(line->origin, source_fields[j]);
                    if (source_value)
                        (void)rp_value(r, source, source_fields[j], source_value);
                }
                (void)rp_literal(
                    b, "<p>Original source quantity / lifecycle context (before impact conversion):</p>");
                mutable_pre(b, source);
            } else
                (void)rp_literal(b, "<p>Original source context: reference only under source rights.</p>");
        } else {
            yyjson_arr_iter it = yyjson_arr_iter_with(rp_get(value, "conversion_steps"));
            yyjson_val *step;
            while ((step = yyjson_arr_iter_next(&it)) && rp_step(r)) {
                yyjson_val *record = rp_find(r, &r->conversions, rp_get(step, "conversion_observation_id"));
                (void)rp_literal(b, "<br>Conversion: ");
                (void)rp_html_value(b, rp_get(record, "id"));
                if (rp_disclosable(r, record, 0)) {
                    (void)rp_literal(b, " ");
                    (void)rp_html_value(b, step);
                } else
                    (void)rp_literal(b, " (reference only)");
            }
        }
        if (r->family == BC_REPORT_BASE)
            (void)rp_literal(b, "</p>");
        (void)rp_literal(b, "</section>");
    }
}
static void lifecycle(RpBuffer *b) {
    Rp *r = b->report;
    (void)rp_literal(b, "<h2>Frozen lifecycle event inventory</h2><p>These are the original frozen event "
                        "and schedule records. An event reference does not assert that all of its processes "
                        "have numeric coverage. Original timing, affected fractions and replacement rules "
                        "are retained; this report does not expand or reschedule events.</p>");
    for (size_t i = 0; i < r->events.count && rp_step(r); ++i) {
        yyjson_val *record = r->events.entries[i].value;
        (void)rp_literal(b, "<h3>Base event ");
        (void)rp_html_value(b, rp_get(record, "id"));
        (void)rp_literal(b, "</h3>");
        if (rp_disclosable(r, record, 0)) {
            BcString source = {0};
            (void)rp_json_value(r, record, BC_CANONICAL_BASE, &source);
            (void)rp_literal(b, "<pre>");
            (void)rp_html_text(b, (BcStringView){source.data, source.len});
            (void)rp_literal(b, "</pre>");
            bc_string_free(&source);
        } else
            (void)rp_literal(b, "<p>Reference only under source redistribution rights.</p>");
    }
    for (size_t i = 0; i < r->entities.count && rp_step(r); ++i) {
        RpEntry *entry = &r->entities.entries[i];
        static const char *const kinds[] = {"LifecycleEventExtension:", "DeclaredEventAggregation:"};
        bool selected = false;
        for (size_t j = 0; j < sizeof(kinds) / sizeof(*kinds); ++j)
            selected |=
                entry->key.len >= strlen(kinds[j]) && !memcmp(entry->key.data, kinds[j], strlen(kinds[j]));
        if (!selected)
            continue;
        (void)rp_literal(b, "<h3>Extension event / aggregation ");
        (void)rp_html_value(b, rp_get(entry->value, "id"));
        (void)rp_literal(b, "</h3>");
        if (rp_disclosable(r, entry->value, 0)) {
            BcString source = {0};
            (void)rp_json_value(r, entry->value, BC_CANONICAL_WHOLE_LIFE, &source);
            (void)rp_literal(b, "<pre>");
            (void)rp_html_text(b, (BcStringView){source.data, source.len});
            (void)rp_literal(b, "</pre>");
            bc_string_free(&source);
        } else
            (void)rp_literal(b, "<p>Reference only under source redistribution rights.</p>");
    }
}
BcStatus rp_html(Rp *r, BcString *out) {
    *out = (BcString){0};
    RpBuffer b = {.report = r};
    (void)rp_literal(
        &b, "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta "
            "http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; script-src 'none'; "
            "connect-src 'none'; "
            "style-src 'unsafe-inline'; img-src data:; font-src 'none'; frame-src 'none'; object-src 'none'; "
            "base-uri 'none'; form-action 'none'\"><meta name=\"referrer\" "
            "content=\"no-referrer\"><title>Building carbon — draft immutable "
            "result</"
            "title><style>@page{size:A4;margin:14mm}body{font-family:sans-serif;color:#17252d;font-size:10pt;"
            "line-height:1.35;overflow-wrap:anywhere}h1{font-size:22pt}h2{font-size:15pt;margin-top:1.5em}h3{"
            "font-size:12pt}"
            "h2,h3{break-after:avoid}table{"
            "border-collapse:collapse;width:100%;margin:.7em 0;table-layout:fixed}th,td{border:1px solid "
            "#bbc9cf;padding:5px;text-align:left;vertical-align:top;overflow-wrap:anywhere}th{background:#"
            "edf3f5}thead{display:table-header-group}tr{break-inside:avoid}pre,code{font-family:monospace;"
            "white-space:pre-wrap;overflow-wrap:anywhere;font-size:8pt}.result{break-inside:avoid;border-left:5px solid "
            "#315b73;padding:8px;background:#edf3f5}.notice{border:1px solid "
            "#8e6432;padding:8px}small{font-size:8pt}</style></head><body><h1>Draft report — immutable "
            "carbon result</h1><p>Generated draft. Issuance requires the separate assessment of this exact "
            "result and scope.</p><h2>Project and responsibility</h2><table><tbody>");
    row(&b, "Project", rp_get(r->project, "name"));
    row(&b, "Project ID", rp_get(r->base, "project_id"));
    row(&b, "Assessment purpose", rp_get(r->project, "assessment_purpose"));
    row(&b, "Assessment stage", rp_get(r->project, "assessment_stage"));
    row(&b, "Report purpose", rp_get(r->request, "purpose"));
    yyjson_val *location = rp_get(r->project, "location"), *location_label = rp_get(location, "label");
    (void)rp_literal(&b, "<tr><th scope=\"row\">Location</th><td>");
    if (yyjson_is_str(location_label) && yyjson_get_len(location_label)) {
        (void)rp_html_value(&b, location_label);
        (void)rp_literal(&b, " (");
        (void)rp_html_value(&b, rp_get(location, "country"));
        (void)rp_literal(&b, ")");
    } else
        (void)rp_html_value(&b, rp_get(location, "country"));
    (void)rp_literal(&b, "</td></tr>");
    (void)rp_literal(&b, "<tr><th scope=\"row\">Report date</th>");
    literal_cell(&b, r->metadata->created_at);
    (void)rp_literal(&b, "</tr><tr><th scope=\"row\">Report author</th>");
    literal_cell(&b, r->metadata->created_by);
    (void)rp_literal(&b, "</tr>");
    row(&b, "Source calculation actor", rp_get(r->snapshot, "created_by"));
    row(&b, "Functional equivalent", rp_get(r->project, "functional_equivalent"));
    row(&b, "Assessment scope functional equivalent", rp_get(r->scope, "functional_equivalent"));
    yyjson_val *period = rp_get(r->project, "reference_period");
    (void)rp_literal(&b, "<tr><th scope=\"row\">Reference period</th><td>");
    (void)rp_html_value(&b, rp_get(period, "value"));
    (void)rp_literal(&b, " ");
    (void)rp_html_value(&b, rp_get(rp_get(period, "unit"), "unit_id"));
    (void)rp_literal(&b, "</td></tr>");
    row(&b, "Assessment start year", rp_get(r->project, "assessment_start_year"));
    row(&b, "Area definition", rp_get(r->scope, "area_definition"));
    row(&b, "Methodology profile", rp_get(r->profile, "id"));
    row(&b, "Profile version", rp_get(r->profile, "version"));
    (void)rp_literal(&b, "<tr><th scope=\"row\">Profile normative compliance declaration</th>");
    literal_cell(&b, yyjson_get_bool(rp_get(r->profile, "normative_compliance_claim"))
                         ? "Declared by the pinned methodology profile"
                         : "Not declared by the pinned methodology profile");
    (void)rp_literal(&b, "</tr>");
    row(&b, "Source result state", rp_get(r->snapshot, "state"));
    (void)rp_literal(&b, "</tbody></table><h2>Declared result scope</h2><p class=\"notice\">Known subtotals "
                         "cover only the named source report sets. Missing processes and exclusions below "
                         "remain visible. A known subtotal of zero does not establish that an undeclared "
                         "process is zero. Separate reporting views are not added together.</p>");
    if(r->pv_numeric_view.doc) {
        (void)rp_literal(&b,"<h2>PV net-delivered operational allocation</h2><p class=\"notice\">Only self-consumption contributes to B6. Export is a positive allocation outside the building boundary, not a D/D2 credit or grid displacement. The factor is explicitly per net delivered kWh with non-storage losses included. Equipment/materials, storage and grid imports are outside this source scope. This is a nonnormative project convention.</p>");
        yyjson_arr_iter allocations=yyjson_arr_iter_with(rp_get(yyjson_doc_get_root(r->pv_numeric_view.doc),"allocations"));yyjson_val *a;
        while((a=yyjson_arr_iter_next(&allocations))&&rp_step(r)) {
            (void)rp_literal(&b,"<table><tbody>");row(&b,"Interval start",rp_get(rp_get(a,"interval"),"start"));row(&b,"Interval end",rp_get(rp_get(a,"interval"),"end"));
            row(&b,"Net delivered output [kWh]",rp_get(a,"net_output_kwh"));row(&b,"Self-consumption [kWh]",rp_get(a,"self_consumption_kwh"));row(&b,"Export [kWh]",rp_get(a,"export_kwh"));row(&b,"Non-storage losses [kWh]",rp_get(a,"non_storage_losses_kwh"));
            row(&b,"B6 self-consumption [kgCO2e]",rp_get(a,"self_consumption_kgco2e"));row(&b,"Positive outside-boundary export allocation [kgCO2e; excluded from building totals]",rp_get(a,"outside_export_kgco2e"));row(&b,"Total net-output allocation [kgCO2e; not an additional ledger total]",rp_get(a,"total_net_output_kgco2e"));
            (void)rp_literal(&b,"</tbody></table>");
        }
    }
    yyjson_val *coverage_value = rp_get(r->snapshot, "coverage");
    yyjson_arr_iter totals = yyjson_arr_iter_with(rp_get(r->snapshot, "report_totals"));
    yyjson_val *total;
    while ((total = yyjson_arr_iter_next(&totals)) && rp_step(r)) {
        bool complete =
            yyjson_get_bool(rp_get(total, r->family == BC_REPORT_BASE ? "complete" : "complete_for_profile"));
        (void)rp_literal(&b, "<section class=\"result\"><h3>");
        (void)rp_html_value(&b, rp_get(total, "report_set_id"));
        (void)rp_literal(&b, "</h3><p><strong>");
        (void)rp_literal(&b, complete ? "Complete contribution in the declared report scope: "
                                      : "Known subtotal in incomplete report scope: ");
        (void)rp_html_value(&b, rp_get(total, "known_total_kgco2e"));
        (void)rp_literal(&b, " kgCO₂e</strong></p><p>Source coverage: ");
        (void)rp_html_value(&b, rp_get(coverage_value, r->family == BC_REPORT_BASE ? "completeness"
                                                                                   : "profile_completeness"));
        if (r->family == BC_REPORT_WHOLE_LIFE) {
            (void)rp_literal(&b, "; source scope label: ");
            (void)rp_html_value(&b, rp_get(coverage_value, "result_scope_label"));
        }
        (void)rp_literal(&b, "</p>");
        yyjson_val *normal = rp_get(total, "normalization");
        if (normal && !yyjson_is_null(normal)) {
            (void)rp_literal(&b, "<p>Existing pinned normalization: ");
            (void)rp_html_value(&b, rp_get(normal, "total_per_m2"));
            (void)rp_literal(&b, rp_is(rp_get(normal, "time_basis"), "per_year") ? " kgCO₂e/(m²·year)"
                                                                                 : " kgCO₂e/m²");
            (void)rp_literal(&b, "; time basis: ");
            (void)rp_html_value(&b, rp_get(normal, "time_basis"));
            (void)rp_literal(&b, "; period [years]: ");
            (void)rp_html_value(&b, rp_get(normal, "period_years"));
            (void)rp_literal(&b, "; area pin: ");
            (void)rp_html_value(&b, rp_get(normal, "area_ref"));
            (void)rp_literal(&b, "</p>");
        }
        (void)rp_literal(&b, "</section>");
    }
    coverage(&b);
    breakdown(&b, true);
    breakdown(&b, false);
    contributions(&b);
    ledger(&b);
    lifecycle(&b);
    (void)rp_literal(
        &b, "<h2>Evidence locator appendix</h2><p>References preserve document identity and content hash. "
            "Original source files are not embedded here. License-restricted text remains external; source "
            "attachment plans require separately authorized byte-verified copying.</p>");
    for (size_t i = 0; i < r->evidence.count && rp_step(r); ++i)
        mutable_pre(&b, rp_locator(r, r->evidence.entries[i].value));
    (void)rp_literal(&b, "<h2>Exact source and rendering provenance</h2>");
    mutable_pre(&b, rp_source_pin(r));
    (void)rp_literal(&b, "<table><tbody><tr><th scope=\"row\">Template revision</th>");
    literal_cell(&b, r->metadata->template_revision);
    (void)rp_literal(&b, "</tr><tr><th scope=\"row\">Native preparation build</th>");
    literal_cell(&b, r->metadata->renderer_build_hash);
    (void)rp_literal(&b, "</tr></tbody></table><h2>Export limitations</h2>");
    mutable_pre(&b, r->diagnostic_rows);
    (void)rp_literal(&b, "<p>No new LCA, source acceptance, library refresh or assessment issuance is "
                         "performed by this export.</p></body></html>");
    if (r->status == BC_OK)
        *out = (BcString){b.data, b.len, r->a};
    else
        bc_free(r->a, b.data);
    return r->status;
}
