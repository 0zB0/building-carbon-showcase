#include "internal.h"
#include "bc/average_v2_period.h"
#include <stdio.h>

static bool equal_pin(yyjson_val *left, yyjson_val *right) {
    return rp_equal(rp_get(left, "id"), rp_get(right, "id")) &&
           rp_equal(rp_get(left, "content_hash"), rp_get(right, "content_hash"));
}

BcStatus rp_prepare_average_periods_v2(Rp *r) {
    yyjson_val *capture = r->context.average_replacement_capture_v2,
               *rows = r->context.average_replacement_rows_v2;
    if (!capture || !yyjson_is_arr(rows) || r->context.average_replacement_capture)
        return rp_fail(r, BC_STORAGE_FAILURE, "REPORT_AVERAGE_V2_CAPTURE_REQUIRED", "period_attribution",
                       "Version2 period sources require their exact capture and complete attribution rows");
    r->status = bc_schema_validate(r->schemas, "average_v2_rt", "SnapshotCaptureIndex", capture, r->error);
    char hash[65];
    if (r->status == BC_OK)
        r->status = bc_canonical_digest_ex(r->a, BC_CANONICAL_BASE, capture, "record",
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, r->error);
    yyjson_val *pin = rp_get(capture, "snapshot");
    if (r->status == BC_OK &&
        (!rp_is(rp_get(capture, "content_hash"), hash) ||
         !rp_equal(rp_get(capture, "workspace_id"), rp_get(r->base, "workspace_id")) ||
         !rp_equal(rp_get(capture, "project_id"), rp_get(r->base, "project_id")) ||
         !rp_is(rp_get(pin, "namespace"), r->family == BC_REPORT_BASE ? "base" : "whole_life") ||
         !rp_equal(rp_get(pin, "id"), rp_get(r->snapshot, "id")) ||
         !rp_equal(rp_get(pin, "input_hash"), rp_get(r->bundle, "input_hash")) ||
         !rp_equal(rp_get(pin, "result_hash"), rp_get(r->snapshot, "result_hash"))))
        return rp_fail(r, BC_STORAGE_FAILURE, "REPORT_AVERAGE_V2_CAPTURE_PIN", "period_attribution",
                       "Period capture must identify the exact report snapshot and its immutable seals");
    BcString row_bytes = {0};
    if (r->status == BC_OK)
        r->status = bc_canonical_encode_ex(r->a, BC_CANONICAL_JSON, rows, "",
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &row_bytes, r->error);
    if (r->status == BC_OK) r->status = bc_sha256(row_bytes.data, row_bytes.len, hash, r->error);
    bc_string_free(&row_bytes);
    if (r->status == BC_OK && !rp_is(rp_get(capture, "complete_attribution_hash"), hash))
        return rp_fail(r, BC_STORAGE_FAILURE, "REPORT_AVERAGE_V2_ROWS_HASH", "period_attribution",
                       "Report rows differ from the complete captured attribution digest");
    BcString count = {0};
    if (r->status == BC_OK)
        r->status = bc_canonical_encode(r->a, BC_CANONICAL_JSON, rp_get(capture, "attribution_count"),
                                        "", &count, r->error);
    char expected_count[32];
    int written = snprintf(expected_count, sizeof(expected_count), "%zu", yyjson_arr_size(rows));
    if (r->status == BC_OK && (written < 1 || (size_t)written >= sizeof(expected_count) ||
        count.len != (size_t)written || memcmp(count.data, expected_count, count.len)))
        (void)rp_fail(r, BC_STORAGE_FAILURE, "REPORT_AVERAGE_V2_ROWS_COUNT", "period_attribution",
                      "Complete attribution count differs from the captured count");
    bc_string_free(&count);
    for (size_t i = 0; i < yyjson_arr_size(rows) && rp_step(r); ++i) {
        yyjson_val *row = yyjson_arr_get(rows, i);
        r->status = bc_schema_validate(r->schemas, "average_v2_rt", "PeriodAttributionRow", row, r->error);
        if (r->status == BC_OK &&
            !rp_equal(rp_get(row, "period_end_years"), rp_get(rp_get(r->project, "reference_period"), "value")))
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_AVERAGE_V2_PERIOD", "period_attribution",
                          "Attribution period must match the frozen project reference period");
    }
    if (r->status == BC_OK) (void)rp_index(r, rows, "stable_line_key", &r->average_periods);
    if (r->status == BC_OK && r->average_periods.count != yyjson_arr_size(rows))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_AVERAGE_V2_DUPLICATE", "period_attribution",
                       "Each captured period row must own one unique retained ledger line");
    size_t matched = 0;
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i) {
        RpLine *line = &r->lines[i];
        line->period_attribution = rp_find(r, &r->average_periods, rp_get(line->value, "stable_line_key"));
        if (line->period_attribution) {
            yyjson_val *row = line->period_attribution;
            if (!rp_is(line->module, "B4") ||
                !rp_equal(rp_get(row, "report_set_id"), rp_get(line->value, "report_set_id")) ||
                !equal_pin(rp_get(row, "derived_factor_revision"), line->factor) ||
                !rp_is(rp_get(line->factor, "rule_id"), BC_AVERAGE_V2_COUNT))
                return rp_fail(r, BC_INVALID_INPUT, "REPORT_AVERAGE_V2_LINE", "period_attribution",
                               "Attribution must own the exact B4 line and its selected native derived factor");
            ++matched;
        } else if (rp_is(rp_get(line->factor, "rule_id"), BC_AVERAGE_V2_COUNT))
            return rp_fail(r, BC_STORAGE_FAILURE, "REPORT_AVERAGE_V2_LINE_REQUIRED", "period_attribution",
                           "A period-average factor cannot be displayed as an installation-time event");
    }
    if (r->status == BC_OK && matched != r->average_periods.count)
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_AVERAGE_V2_LINE_MISSING", "period_attribution",
                       "Every captured attribution must occur in the retained report ledger exactly once");
    if (r->status == BC_OK) {
        yyjson_mut_val *view = rp_object(r), *revision = rp_object(r);
        (void)rp_word(r, view, "contract_version", "0.2.0");
        (void)rp_value(r, view, "snapshot", pin);
        (void)rp_value(r, revision, "id", rp_get(capture, "id"));
        (void)rp_value(r, revision, "content_hash", rp_get(capture, "content_hash"));
        (void)rp_put(r, view, "capture_revision", revision);
        (void)rp_value(r, view, "complete_attribution_hash", rp_get(capture, "complete_attribution_hash"));
        (void)rp_value(r, view, "attributions", rows);
        (void)rp_word(r, view, "native_source_custody", "referenced_external_snapshot_artifacts");
        yyjson_alc a = {r->a->allocate, r->a->resize, r->a->release, r->a->context};
        if (r->status == BC_OK) {
            r->average_period_view.doc = yyjson_mut_val_imut_copy(view, &a);
            r->average_period_view.allocator = r->a;
            if (!r->average_period_view.doc) (void)rp_oom(r);
        }
        r->average_periods_v2 = true;
        /* Native source contexts are separately permissioned artifacts. A
         * distributable visible snapshot alone does not make their replay
         * package complete. No source rights are inferred from report rights. */
        r->full_export_allowed = false;
        (void)rp_diagnostic(r, "AVERAGE_V2_EXTERNAL_SOURCE_CUSTODY",
            "Nonnormative replacement production over the whole reference period; installation at zero "
            "is provenance, not a replacement date. Complete native source replay additionally requires "
            "authorized original files and shared custody artifacts referenced by the captured index.", matched);
    }
    return r->status;
}
