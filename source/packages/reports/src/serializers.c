#include "internal.h"

static bool text_needs_neutralization(BcStringView text) {
    size_t i = 0;
    while (i < text.len &&
           (text.data[i] == ' ' || text.data[i] == '\t' || text.data[i] == '\r' || text.data[i] == '\n')) {
        if (text.data[i] != ' ')
            return true;
        ++i;
    }
    return i < text.len &&
           (text.data[i] == '=' || text.data[i] == '+' || text.data[i] == '-' || text.data[i] == '@');
}
static BcStatus csv_cell(RpBuffer *buffer, BcStringView value, bool numeric) {
    Rp *r = buffer->report;
    if (!rp_step(r))
        return r->status;
    if (numeric && value.len && !bc_decimal_is_canonical(value.data, value.len))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_CSV_NUMERIC_INVALID", "",
                       "CSV numeric cell is not an exact canonical decimal");
    (void)rp_literal(buffer, "\"");
    if (!numeric && text_needs_neutralization(value)) {
        (void)rp_literal(buffer, "'");
        ++r->diagnostics.neutralized_csv_cells;
    }
    size_t first = 0;
    for (size_t i = 0; i < value.len && r->status == BC_OK; ++i)
        if (value.data[i] == '"') {
            (void)rp_append(buffer, value.data + first, i - first);
            (void)rp_literal(buffer, "\"\"");
            first = i + 1;
        }
    (void)rp_append(buffer, value.data ? value.data + first : "", value.len - first);
    return rp_literal(buffer, "\"");
}
yyjson_mut_val *rp_factor_units(Rp *r, const RpLine *line) {
    if (!line->factor_allowed)
        return r->status == BC_OK ? yyjson_mut_null(r->doc) : NULL;
    yyjson_mut_val *units = rp_object(r);
    (void)rp_value(r, units, "numerator_unit_id", line->factor_numerator);
    (void)rp_value(r, units, "reference_unit_id", line->factor_unit);
    return units;
}
static BcStatus evidence_ids(Rp *r, RpLine *line, BcString *out) {
    RpIndex ids = {0};
    yyjson_arr_iter it = yyjson_arr_iter_with(line->evidence);
    yyjson_val *value;
    while ((value = yyjson_arr_iter_next(&it)) && r->status == BC_OK)
        (void)rp_index_append(
            r, &ids, r->family == BC_REPORT_BASE ? value : rp_get(rp_get(value, "revision"), "id"), "");
    (void)rp_index_sort(r, &ids);
    yyjson_mut_val *array = rp_array(r);
    for (size_t i = 0; i < ids.count && rp_step(r); ++i)
        (void)rp_push(r, array, rp_copy(r, ids.entries[i].value));
    (void)rp_json_mutable(r, array, out);
    bc_free(r->a, ids.entries);
    return r->status;
}
BcStatus rp_csv(Rp *r, BcString *out) {
    *out = (BcString){0};
    RpBuffer buffer = {.report = r};
    static const char *const names[] = {"snapshot_id",       "result_hash",
                                        "input_hash",        "stable_line_key",
                                        "report_set_id",     "module_id",
                                        "physical_flow_key", "event_key",
                                        "event_time_years",  "coverage_key",
                                        "activity",          "activity_unit",
                                        "factor_value",      "factor_reference_amount",
                                        "factor_unit",       "method_revision_id",
                                        "indicator_id",      "result_kgco2e",
                                        "value_state",       "evidence_refs"};
    static const char *const period_names[]={"temporal_attribution","period_start_years","period_end_years",
        "physical_anchor_time_years","replacement_count","process_scope","normative"};
    static const char *const pv_names[]={"pv_allocation_scope","pv_interval_start","pv_interval_end","pv_net_output_kwh","pv_self_consumption_kwh","pv_export_kwh","pv_total_net_output_kgco2e","pv_self_consumption_kgco2e","pv_positive_outside_export_kgco2e","pv_export_contributes_to_ledger","pv_normative"};
    const bool pv=r->pv_numeric_view.doc!=NULL;
    const size_t legacy_columns=sizeof(names)/sizeof(*names);
    const bool periods=r->average_periods.count>0;
    const size_t period_columns=periods?sizeof(period_names)/sizeof(*period_names):0;
    const size_t columns=legacy_columns+period_columns+(pv?sizeof(pv_names)/sizeof(*pv_names):0);
    (void)rp_literal(&buffer, "\xef\xbb\xbf");
    for (size_t i = 0; i < columns; ++i) {
        if (i)
            (void)rp_literal(&buffer, ",");
        const char *name=i<legacy_columns?names[i]:i<legacy_columns+period_columns?period_names[i-legacy_columns]:pv_names[i-legacy_columns-period_columns];
        (void)csv_cell(&buffer, (BcStringView){name,strlen(name)}, false);
    }
    (void)rp_literal(&buffer, "\r\n");
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i) {
        RpLine *line = &r->lines[i];
        yyjson_val *value = line->value;
        yyjson_val *fields[] = {
            rp_get(r->snapshot, "id"),
            rp_get(r->snapshot, "result_hash"),
            rp_get(r->bundle, "input_hash"),
            rp_get(value, "stable_line_key"),
            rp_get(value, "report_set_id"),
            line->module,
            rp_get(value, r->family == BC_REPORT_BASE ? "physical_flow_id" : "physical_flow_key"),
            rp_get(value, r->family == BC_REPORT_BASE ? "event_id" : "event_key"),
            line->period_attribution?NULL:rp_get(value, "event_time_years"),
            rp_get(value, "coverage_key"),
            line->activity,
            line->activity_unit,
            line->factor_allowed ? line->factor_value : NULL,
            line->factor_allowed ? line->factor_amount : NULL,
            line->factor_allowed ? line->factor_unit : NULL,
            rp_get(value, "method_revision_id"),
            rp_get(value, "indicator_id"),
            rp_get(value, "result_kgco2e")};
        BcString refs = {0}, units = {0};
        (void)evidence_ids(r, line, &refs);
        if (line->factor_allowed)
            (void)rp_json_mutable(r, rp_factor_units(r, line), &units);
        for (size_t column = 0; column < columns; ++column) {
            if (column)
                (void)rp_literal(&buffer, ",");
            BcStringView cell = column == 14 ? (BcStringView){units.data, units.len}
                                : column < sizeof(fields) / sizeof(*fields) ? bc_json_string(fields[column])
                                : column == 18                              ? (BcStringView){"known", 5}
                                               : (BcStringView){refs.data, refs.len};
            bool numeric = column == 8 || column == 10 || column == 12 || column == 13 || column == 17;
            if(column>=legacy_columns&&column<legacy_columns+period_columns) {
                size_t extra=column-legacy_columns;
                cell=(BcStringView){0};numeric=extra>=1&&extra<=4;
                if(line->period_attribution) {
                    if(extra==0)cell=bc_json_string(rp_get(line->period_attribution,"semantics"));
                    else if(extra<6)cell=bc_json_string(rp_get(line->period_attribution,period_names[extra]));
                    else cell=(BcStringView){"false",5};
                }else if(extra==0)cell=(BcStringView){"retained_source_time",20};
            }
            if(column>=legacy_columns+period_columns) {
                size_t extra=column-legacy_columns-period_columns;cell=(BcStringView){0};numeric=extra>=3&&extra<=8;
                yyjson_val *a=line->pv_allocation;
                if(a) {
                    if(extra==0)cell=(BcStringView){"positive_outside_boundary_allocation_not_D_or_D2_credit",sizeof("positive_outside_boundary_allocation_not_D_or_D2_credit")-1};
                    else if(extra<3)cell=bc_json_string(rp_get(rp_get(a,"interval"),extra==1?"start":"end"));
                    else if(extra<9){const char *pv_fields[]={"net_output_kwh","self_consumption_kwh","export_kwh","total_net_output_kgco2e","self_consumption_kgco2e","outside_export_kgco2e"};cell=bc_json_string(rp_get(a,pv_fields[extra-3]));}
                    else cell=(BcStringView){"false",5};
                }
            }
            (void)csv_cell(&buffer, cell, numeric);
        }
        bc_string_free(&refs);
        bc_string_free(&units);
        (void)rp_literal(&buffer, "\r\n");
    }
    if (r->status == BC_OK)
        *out = (BcString){buffer.data, buffer.len, r->a};
    else
        bc_free(r->a, buffer.data);
    return r->status;
}
static yyjson_mut_val *pin(Rp *r, yyjson_val *value) {
    yyjson_mut_val *ref = rp_object(r);
    (void)rp_value(r, ref, "id", rp_get(value, "id"));
    (void)rp_value(r, ref, "content_hash", rp_get(value, "content_hash"));
    return ref;
}
yyjson_mut_val *rp_source_pin(Rp *r) {
    yyjson_mut_val *source = rp_object(r);
    (void)rp_word(r, source, "namespace", r->family == BC_REPORT_BASE ? "base" : "whole_life");
    (void)rp_value(r, source, "snapshot_id", rp_get(r->snapshot, "id"));
    (void)rp_value(r, source, "result_hash", rp_get(r->snapshot, "result_hash"));
    (void)rp_value(r, source, "input_hash", rp_get(r->bundle, "input_hash"));
    (void)rp_word(r, source, "artifact_hash", r->metadata->snapshot_artifact_hash);
    (void)rp_value(r, source, "workspace_id", rp_get(r->snapshot, "workspace_id"));
    (void)rp_value(r, source, "project_id", rp_get(r->base, "project_id"));
    (void)rp_put(r, source, "project_revision", pin(r, r->project));
    (void)rp_put(r, source, "methodology_profile", pin(r, r->profile));
    (void)rp_put(r, source, "scenario_revision", pin(r, rp_get(r->bundle, "scenario_revision")));
    yyjson_val *base_scenario = rp_get(r->base, "scenario_revision");
    (void)rp_put(r, source, "base_scenario_revision", pin(r, base_scenario));
    (void)rp_value(r, source, "dataset_revision_refs", rp_get(base_scenario, "dataset_revision_refs"));
    (void)rp_value(r, source, "base_resource_revision_refs", rp_get(base_scenario, "resource_revision_refs"));
    if (r->family != BC_REPORT_BASE) {
        (void)rp_value(r, source, "base_result_ref", rp_get(r->snapshot, "base_result_ref"));
        (void)rp_put(r, source, "policy", pin(r, rp_get(r->bundle, "policy")));
        yyjson_mut_val *resources = rp_array(r);
        yyjson_arr_iter it = yyjson_arr_iter_with(rp_get(r->bundle, "resource_revisions"));
        yyjson_val *resource;
        while ((resource = yyjson_arr_iter_next(&it)) && rp_step(r)) {
            yyjson_mut_val *ref = rp_object(r);
            (void)rp_value(r, ref, "resource_type", rp_get(resource, "resource_type"));
            (void)rp_put(r, ref, "revision", pin(r, resource));
            (void)rp_push(r, resources, ref);
        }
        (void)rp_put(r, source, "extension_resource_revision_refs", resources);
    }
    return source;
}
yyjson_mut_val *rp_locator(Rp *r, yyjson_val *evidence) {
    yyjson_mut_val *proof = rp_object(r);
    (void)rp_put(r, proof, "evidence_revision", pin(r, evidence));
    (void)rp_value(r, proof, "source_document_id", rp_get(evidence, "source_document_id"));
    (void)rp_value(r, proof, "source_content_hash", rp_get(evidence, "source_content_hash"));
    yyjson_val *locator = rp_get(evidence, "locator");
    bool allowed = rp_is(rp_get(r->request, "source_distribution"), "allowed_sources_only") &&
                   rp_evidence_allowed(r, rp_get(evidence, "id"));
    if (allowed)
        (void)rp_value(r, proof, "locator", locator);
    else {
        static const char *const safe[] = {
            "kind",   "page",  "page_number",  "rect", "bounding_box", "ifc_global_id", "ifc_step_id", "row",
            "column", "sheet", "json_pointer", "url",  "uri"};
        yyjson_mut_val *reference = rp_object(r);
        for (size_t i = 0; i < sizeof(safe) / sizeof(*safe); ++i)
            if (rp_get(locator, safe[i]))
                (void)rp_value(r, reference, safe[i], rp_get(locator, safe[i]));
        (void)rp_put(r, proof, "locator", reference);
        (void)rp_bool(r, proof, "locator_text_omitted", true);
    }
    return proof;
}
static BcStatus account_json(Rp *r, BcString *bytes) {
    if (r->status == BC_OK && bytes->len > r->limits.max_total_output_bytes - r->total_bytes)
        (void)rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_OUTPUT_LIMIT", "",
                      "Report JSON exceeds the finite combined output limit");
    if (r->status == BC_OK)
        r->total_bytes += bytes->len;
    else
        bc_string_free(bytes);
    return r->status;
}
static yyjson_mut_val *projected_line(Rp *r, RpLine *line) {
    yyjson_mut_val *row = rp_object(r);
    yyjson_val *value = line->value;
    static const char *const fields[] = {"stable_line_key", "report_set_id",      "event_time_years",
                                         "coverage_key",    "method_revision_id", "indicator_id",
                                         "result_kgco2e"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
        (void)rp_value(r, row, fields[i],line->period_attribution&&!strcmp(fields[i],"event_time_years")?
            NULL:rp_get(value,fields[i]));
    if(line->period_attribution)(void)rp_value(r,row,"period_attribution",line->period_attribution);
    (void)rp_word(r, row, "source_line_digest", line->hash);
    (void)rp_word(r, row, "representation", "project-result-projection");
    (void)rp_value(r, row, "physical_flow_key",
                   rp_get(value, r->family == BC_REPORT_BASE ? "physical_flow_id" : "physical_flow_key"));
    (void)rp_value(r, row, "event_key",
                   rp_get(value, r->family == BC_REPORT_BASE ? "event_id" : "event_key"));
    (void)rp_value(r, row, "activity", line->activity);
    (void)rp_value(r, row, "activity_unit", line->activity_unit);
    (void)rp_value(r, row, "module_id", line->module);
    (void)rp_word(r, row, "value_state", "known");
    (void)rp_bool(r, row, "factor_fields_disclosed", line->factor_allowed);
    (void)rp_value(r, row, "factor_value", line->factor_allowed ? line->factor_value : NULL);
    (void)rp_value(r, row, "factor_reference_amount", line->factor_allowed ? line->factor_amount : NULL);
    (void)rp_put(r, row, "factor_unit", rp_factor_units(r, line));
    if (r->family == BC_REPORT_BASE) {
        yyjson_mut_val *factor = rp_object(r);
        (void)rp_word(r, factor, "namespace", "base");
        (void)rp_word(r, factor, "definition", "ImpactObservation");
        (void)rp_put(r, factor, "revision", pin(r, line->factor));
        (void)rp_put(r, row, "factor_ref", factor);
        (void)rp_value(r, row, "evidence_ids", line->evidence);
        yyjson_mut_val *conversions = rp_array(r);
        yyjson_arr_iter it = yyjson_arr_iter_with(rp_get(value, "conversion_steps"));
        yyjson_val *step;
        while ((step = yyjson_arr_iter_next(&it)) && rp_step(r)) {
            yyjson_val *record = rp_find(r, &r->conversions, rp_get(step, "conversion_observation_id"));
            (void)rp_push(r, conversions, pin(r, record));
        }
        (void)rp_put(r, row, "conversion_refs", conversions);
    } else {
        (void)rp_value(r, row, "factor_ref", rp_get(value, "factor"));
        (void)rp_value(r, row, "evidence_refs", line->evidence);
        (void)rp_value(r, row, "origin", rp_get(value, "origin"));
        (void)rp_value(r, row, "activity_interval", rp_get(value, "activity_interval"));
        (void)rp_value(r, row, "source_allocation_ref", rp_get(value, "source_allocation_ref"));
        (void)rp_value(r, row, "module_mapping_ref", rp_get(value, "module_mapping_ref"));
    }
    return row;
}
BcStatus rp_portable(Rp *r, BcString *out, bool *complete) {
    *out = (BcString){0};
    *complete = false;
    if (r->full_export_allowed) {
        if(r->average_periods.count||r->pv_numeric_view.doc) {
            yyjson_mut_val *envelope=rp_object(r);
            (void)rp_word(r,envelope,"kind",r->pv_numeric_view.doc?"portable-pv-net-delivery-report-v1":"portable-average-period-report-v1");
            (void)rp_value(r,envelope,"snapshot",r->snapshot);
            if(r->average_periods.count)(void)rp_value(r,envelope,"period_attribution",yyjson_doc_get_root(r->average_period_view.doc));
            if(r->pv_numeric_view.doc)(void)rp_value(r,envelope,"pv_net_delivery_allocation",yyjson_doc_get_root(r->pv_numeric_view.doc));
            (void)rp_bool(r,envelope,"requires_approval_custody",true);
            (void)rp_json_mutable(r,envelope,out);
        }else (void)rp_json_value(r, r->snapshot,
            r->family == BC_REPORT_BASE ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE, out);
        (void)account_json(r, out);
        *complete = r->status == BC_OK;
        return r->status;
    }
    yyjson_mut_val *root = rp_object(r), *lines = rp_array(r), *records = rp_array(r),
                   *references = rp_array(r), *locators = rp_array(r);
    (void)rp_word(r, root, "kind", "portable-report-reference-projection-v1");
    (void)rp_word(r, root, "report_id", r->metadata->report_id);
    (void)rp_put(r, root, "source_snapshot", rp_source_pin(r));
    (void)rp_bool(r, root, "replay_complete", false);
    (void)rp_word(r, root, "limitation",
                  "This is an explicit project-result/reference projection. Original snapshot/record hashes "
                  "identify retained sources; they do not seal this redacted projection. Independent replay "
                  "requires authorized access to omitted exact records and source data.");
    (void)rp_value(r, root, "coverage", rp_get(r->snapshot, "coverage"));
    (void)rp_value(r, root, "report_totals", rp_get(r->snapshot, "report_totals"));
    (void)rp_value(r, root, "project_revision", r->project);
    (void)rp_value(r, root, "methodology_profile", r->profile);
    if(r->average_periods.count) {
        (void)rp_value(r,root,"period_attribution",yyjson_doc_get_root(r->average_period_view.doc));
        (void)rp_bool(r,root,"requires_approval_custody",true);
    }
    if(r->pv_numeric_view.doc){(void)rp_value(r,root,"pv_net_delivery_allocation",yyjson_doc_get_root(r->pv_numeric_view.doc));(void)rp_bool(r,root,"requires_approval_custody",true);}
    if (r->family != BC_REPORT_BASE)
        (void)rp_value(r, root, "policy", rp_get(r->bundle, "policy"));
    for (size_t i = 0; i < r->line_count && rp_step(r); ++i)
        (void)rp_push(r, lines, projected_line(r, &r->lines[i]));
    for (size_t i = 0; i < r->record_count && rp_step(r); ++i) {
        RpRecord *record = &r->records[i];
        yyjson_mut_val *reference = pin(r, record->record);
        (void)rp_word(r, reference, "namespace",
                      record->profile == BC_CANONICAL_BASE ? "base" : "whole_life");
        (void)rp_word(r, reference, "source_collection", record->collection);
        (void)rp_word(r, reference, "representation",
                      record->allowed ? "exact_record_included" : "reference_only");
        (void)rp_push(r, references, reference);
        if (record->allowed) {
            yyjson_mut_val *body = rp_object(r);
            (void)rp_word(r, body, "namespace", record->profile == BC_CANONICAL_BASE ? "base" : "whole_life");
            (void)rp_value(r, body, "record", record->record);
            (void)rp_push(r, records, body);
        }
    }
    for (size_t i = 0; i < r->evidence.count && rp_step(r); ++i)
        (void)rp_push(r, locators, rp_locator(r, r->evidence.entries[i].value));
    (void)rp_put(r, root, "ledger", lines);
    (void)rp_put(r, root, "record_refs", references);
    (void)rp_put(r, root, "exported_records", records);
    (void)rp_put(r, root, "evidence_locators", locators);
    (void)rp_json_mutable(r, root, out);
    (void)account_json(r, out);
    if (r->status == BC_OK)
        (void)rp_diagnostic(r, "PORTABLE_REFERENCE_PROJECTION",
                            "Portable output preserves original pins and explicit results but omits "
                            "restricted/original-source text records; standalone replay is not guaranteed.",
                            1);
    return r->status;
}
static void artifact(Rp *r, yyjson_mut_val *array, const char *name, const char *format, const char *role,
                     const char *media_type, const BcString *bytes, const char *hash) {
    if (!bytes->data || r->status != BC_OK)
        return;
    yyjson_mut_val *row = rp_object(r);
    (void)rp_word(r, row, "name", name);
    (void)rp_word(r, row, "format", format);
    (void)rp_word(r, row, "role", role);
    (void)rp_word(r, row, "media_type", media_type);
    (void)rp_word(r, row, "sha256", hash);
    (void)rp_uint(r, row, "length", bytes->len);
    (void)rp_push(r, array, row);
}
BcStatus rp_manifest(Rp *r, BcReportPrepared *out) {
    yyjson_mut_val *manifest = rp_object(r), *artifacts = rp_array(r), *csv = rp_object(r);
    (void)rp_word(r, manifest, "kind", "native-report-preparation-manifest-v1");
    (void)rp_word(r, manifest, "report_id", r->metadata->report_id);
    (void)rp_word(r, manifest, "created_at", r->metadata->created_at);
    (void)rp_word(r, manifest, "created_by", r->metadata->created_by);
    (void)rp_word(r, manifest, "state", "prepared_not_published");
    (void)rp_value(r, manifest, "request", r->request);
    (void)rp_word(r, manifest, "template_revision", r->metadata->template_revision);
    (void)rp_word(r, manifest, "renderer_build_hash", r->metadata->renderer_build_hash);
    (void)rp_word(r, manifest, "preparation_build_hash", r->metadata->renderer_build_hash);
    (void)rp_word(r, manifest, "build_hash_role", "native_preparation_worker_executable_sha256");
    (void)rp_put(r, manifest, "source_snapshot", rp_source_pin(r));
    (void)rp_bool(r, manifest, "new_lca_performed", false);
    (void)rp_bool(r, manifest, "original_source_files_embedded", false);
    (void)rp_bool(r, manifest, "portable_replay_complete", out->portable_replay_complete);
    (void)rp_word(r, manifest, "portable_representation",
                  !out->portable_json.data        ? "not_requested"
                  : r->pv_numeric_view.doc        ? "pv_net_delivery_allocation_envelope_or_reference_projection"
                  : r->average_periods_v2         ? "period_attributed_v2_reference_projection"
                  : r->average_periods.count      ? (out->portable_replay_complete?
                        "period_attributed_frozen_snapshot_envelope":"period_attributed_reference_projection")
                  : out->portable_replay_complete ? "exact_frozen_snapshot"
                                                  : "explicit_reference_projection");
    if(r->average_periods.count)
        (void)rp_value(r,manifest,"period_attribution",yyjson_doc_get_root(r->average_period_view.doc));
    (void)rp_word(r, manifest, "pdf_state",
                  r->pdf_requested ? "isolated_renderer_required" : "not_requested");
    (void)rp_word(r, manifest, "source_attachment_state",
                  yyjson_mut_arr_size(r->attachment_plan) ? "authorized_copy_required" : "references_only");
    (void)rp_word(r, manifest, "integrity_rule",
                  "Artifact hashes cover exact bytes. This manifest does not contain its own digest; its "
                  "separately returned SHA-256 binds these manifest bytes. Source snapshot seals are "
                  "distinct from redacted projection and artifact byte hashes.");
    artifact(r, artifacts, "report.html", "internal_html", "isolated_renderer_input",
             "text/html; charset=utf-8", &out->html, out->html_hash);
    if(r->pv_numeric_view.doc)(void)rp_value(r,manifest,"pv_net_delivery_allocation",yyjson_doc_get_root(r->pv_numeric_view.doc));
    artifact(r, artifacts, "ledger.csv", "csv", "requested_export", "text/csv; charset=utf-8", &out->csv,
             out->csv_hash);
    artifact(r, artifacts, "portable.json", "portable_json", "requested_export", "application/json",
             &out->portable_json, out->portable_json_hash);
    (void)rp_put(r, manifest, "artifacts", artifacts);
    (void)rp_put(r, manifest, "source_rights", r->rights_rows);
    (void)rp_put(r, manifest, "source_attachment_plan", r->attachment_plan);
    (void)rp_value(r, manifest, "coverage", rp_get(r->snapshot, "coverage"));
    (void)rp_value(r, manifest, "report_totals", rp_get(r->snapshot, "report_totals"));
    (void)rp_word(r, csv, "format", r->pv_numeric_view.doc ? "ledger-csv-v1+pv-net-delivery-allocation-v1" : r->average_periods_v2 ? "ledger-csv-v1+average-period-v2" : r->average_periods.count?
        "ledger-csv-v1+average-period-v1":"ledger-csv-v1");
    (void)rp_word(r, csv, "text_neutralization", "csv-text-neutralization-v1");
    (void)rp_word(r, csv, "factor_unit_definition",
                  "Canonical JSON object with numerator_unit_id and reference_unit_id. factor_value "
                  "is the original numerator amount per factor_reference_amount of the original "
                  "reference unit. result_kgco2e preserves the existing normalized ledger result. "
                  "No new factor conversion is performed.");
    (void)rp_word(r, csv, "absent_value",
                  "Empty cell; missing/restricted source fields are diagnosed and are not numeric zero.");
    (void)rp_uint(r, csv, "neutralized_text_cells", r->diagnostics.neutralized_csv_cells);
    (void)rp_uint(r, csv, "restricted_factor_lines", r->diagnostics.restricted_factor_lines);
    (void)rp_put(r, manifest, "csv_policy", csv);
    (void)rp_put(r, manifest, "diagnostics", r->diagnostic_rows);
    (void)rp_json_mutable(r, manifest, &out->manifest_json);
    (void)account_json(r, &out->manifest_json);
    if (r->status == BC_OK)
        r->status = bc_sha256(out->manifest_json.data, out->manifest_json.len, out->manifest_hash, r->error);
    return r->status;
}
