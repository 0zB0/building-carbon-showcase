#include "bc/pv_numeric_sources.h"
#include "internal.h"
#include "bc/transport_allocations.h"
#include "bc/operational_model_sources.h"
#include "bc/declared_maintenance_sources.h"
#include "bc/average_replacement_sources.h"
#include "average_dispatch.h"
#include "water_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static yyjson_val *get(yyjson_val *v, const char *k) {
    return yyjson_obj_get(v, k);
}
static bool stopping(const BcWorkerConfig *c, atomic_bool *stopped) {
    return (c->stop && atomic_load(c->stop)) || (stopped && atomic_load(stopped));
}
static yyjson_mut_val *pin(yyjson_mut_doc *d, yyjson_val *v) {
    yyjson_mut_val *p = yyjson_mut_obj(d);
    return p && cj_copy(d, p, "id", get(v, "id")) && cj_copy(d, p, "content_hash", get(v, "content_hash"))
               ? p
               : NULL;
}
static BcStatus assessment(BcStore *s, const BcClaimedJob *job, BcSchemaRegistry *schemas,
                           yyjson_val *payload, yyjson_val *bundle, yyjson_val *snapshot, BcJson *revision,
                           BcJson *state, BcError *e) {
    yyjson_val *m = get(payload, "metadata");
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *ref = d ? yyjson_mut_obj(d) : NULL,
                   *scenario = d ? pin(d, get(bundle, "scenario_revision")) : NULL;
    bool ok = root && ref && scenario && cj_string(d, root, "id", cj_text(m, "assessment_revision_id")) &&
              cj_string(d, root, "workspace_id", job->workspace) &&
              cj_copy(d, root, "created_at", get(m, "created_at")) &&
              cj_copy(d, root, "created_by", get(m, "created_by")) &&
              cj_copy(d, root, "assessment_id", get(m, "assessment_id")) &&
              yyjson_mut_obj_add_uint(d, root, "version", 1) &&
              yyjson_mut_obj_add_bool(d, root, "immutable", true) &&
              cj_copy(d, ref, "snapshot_id", get(snapshot, "id")) &&
              cj_copy(d, ref, "result_hash", get(snapshot, "result_hash")) &&
              cj_copy(d, ref, "input_hash", get(bundle, "input_hash")) &&
              yyjson_mut_obj_add_val(d, ref, "scenario_revision", scenario) &&
              yyjson_mut_obj_add_val(d, root, "snapshot", ref);
    if (d)
        yyjson_mut_doc_set_root(d, root);
    BcStatus status = ok ? cj_seal(s->allocator, d, "content_hash", "record", revision, e)
                         : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status =
            bc_schema_validate(schemas, "base", "AssessmentRevision", yyjson_doc_get_root(revision->doc), e);
    yyjson_mut_doc_free(d);
    d = cj_doc(s->allocator);
    root = d ? yyjson_mut_obj(d) : NULL;
    yyjson_mut_val *p = d ? pin(d, yyjson_doc_get_root(revision->doc)) : NULL;
    ok = root && p && yyjson_mut_obj_add_val(d, root, "assessment_revision", p) &&
         cj_string(d, root, "workspace_id", job->workspace) && cj_string(d, root, "state", "draft") &&
         yyjson_mut_obj_add_uint(d, root, "state_version", 1) &&
         yyjson_mut_obj_add_val(d, root, "latest_review_decision_ids", yyjson_mut_arr(d)) &&
         cj_copy(d, root, "updated_at", get(m, "created_at"));
    if (d)
        yyjson_mut_doc_set_root(d, root);
    if (status == BC_OK)
        status = ok ? cj_seal(s->allocator, d, "state_hash", "state", state, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "AssessmentState", yyjson_doc_get_root(state->doc), e);
    yyjson_mut_doc_free(d);
    return status;
}
static bool whole_life(yyjson_val *snapshot) {
    return !strcmp(cj_text(snapshot, "engine_capability"), "whole_life_inputs_v0_3");
}
static const char *line_scope(yyjson_val *snapshot, yyjson_val *line) {
    if (!whole_life(snapshot))
        return cj_text(line, "scope_id");
    yyjson_val *module = get(line, "reporting_module");
    const char *found = NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(
        get(get(get(snapshot, "input_bundle"), "calculation_plan"), "required_coverage"));
    yyjson_val *cell;
    while ((cell = yyjson_arr_iter_next(&it))) {
        yyjson_val *reported = get(cell, "reporting_module");
        if (!strcmp(cj_text(cell, "coverage_key"), cj_text(line, "coverage_key")) &&
            !strcmp(cj_text(cell, "report_set_id"), cj_text(line, "report_set_id")) &&
            !strcmp(cj_text(reported, "registry_revision_id"), cj_text(module, "registry_revision_id")) &&
            !strcmp(cj_text(reported, "module_id"), cj_text(module, "module_id"))) {
            if (found)
                return "";
            found = cj_text(cell, "scope_id");
        }
    }
    return found ? found : "";
}
static BcStatus stage_lines(BcStore *s, const BcWorkerConfig *cfg, const BcClaimedJob *job,
                            yyjson_val *snapshot, atomic_bool *stopped, BcError *e) {
    yyjson_arr_iter it = yyjson_arr_iter_with(get(snapshot, "lines"));
    yyjson_val *line;
    size_t index = 0;
    yyjson_val *input = get(snapshot, "input_bundle"),
               *base = whole_life(snapshot) ? get(input, "base_bundle") : input;
    size_t line_limit = bc_average_v2_profile(get(base, "methodology_profile"))
                            ? (whole_life(snapshot) ? 30000u : 20000u) : 10000u;
    BcStatus status = yyjson_arr_size(get(snapshot, "lines")) <= line_limit
                          ? BC_OK
                          : cj_error(e, BC_RESOURCE_LIMIT, "CALCULATION_LINE_LIMIT");
    bool transaction = false;
    while (status == BC_OK && (line = yyjson_arr_iter_next(&it))) {
        if (stopping(cfg, stopped)) {
            status = cj_error(e, BC_CANCELLED, "WORKER_STOPPED");
            break;
        }
        if (index % 128 == 0) {
            status = cj_actor_begin(s, job, e);
            if (status == BC_OK) {
                transaction = true;
                status = bc_store_job_fence(s, job, e);
            }
            if (status == BC_OK)
                status = cj_sources_acl(s, job->project, job->id, e);
        }
        const char *scope = line_scope(snapshot, line);
        if (status == BC_OK && !cj_id(scope))
            status = cj_error(e, BC_INVALID_INPUT, "EXT_LEDGER_SCOPE_UNRESOLVED");
        BcString bytes = {0};
        char raw_hash[65], ordinal[32];
        if (status == BC_OK)
            status = cj_bytes(s->allocator, line, 131072, &bytes, e);
        if (status == BC_OK)
            status = bc_sha256(bytes.data, bytes.len, raw_hash, e);
        (void)snprintf(ordinal, sizeof(ordinal), "%zu", index);
        const char *p[] = {job->workspace,
                           job->project,
                           job->id,
                           cj_text(snapshot, "id"),
                           ordinal,
                           cj_text(line, "stable_line_key"),
                           cj_text(line, "report_set_id"),
                           scope,
                           whole_life(snapshot) ? cj_text(get(line, "reporting_module"), "module_id")
                                                : cj_text(line, "reporting_module_id"),
                           bytes.data,
                           raw_hash};
        int lengths[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, (int)bytes.len, 0},
            formats[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0};
        PGresult *r = NULL;
        if (status == BC_OK)
            status = cj_sql(s,
                            "INSERT INTO "
                            "carbon.calculation_lines(workspace_id,project_id,job_id,snapshot_id,ordinal,"
                            "stable_line_key,report_set_id,scope_id,module_id,raw,raw_sha256) "
                            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::int,$6,$7,$8::uuid,$9,$10::bytea,"
                            "$11) ON CONFLICT DO NOTHING RETURNING ordinal",
                            11, p, lengths, formats, &r, e);
        bool added = status == BC_OK && PQntuples(r) == 1;
        PQclear(r);
        r = NULL;
        if (status == BC_OK && !added) {
            status = cj_sql(
                s,
                "SELECT 1 FROM carbon.calculation_lines WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                "AND job_id=$3::uuid AND snapshot_id=$4::uuid AND ordinal=$5::int AND raw_sha256=$6",
                6,
                (const char *[]){job->workspace, job->project, job->id, cj_text(snapshot, "id"), ordinal,
                                 raw_hash},
                NULL, NULL, &r, e);
            if (status == BC_OK && PQntuples(r) != 1)
                status = cj_error(e, BC_CONFLICT, "CALCULATION_LINE_RETRY_CONFLICT");
            PQclear(r);
        }
        bc_string_free(&bytes);
        index++;
        if (status == BC_OK && index % 128 == 0) {
            status = bc_store_commit(s, e);
            transaction = false;
        }
    }
    if (transaction) {
        if (status == BC_OK)
            status = bc_store_commit(s, e);
        else
            bc_store_rollback(s);
    }
    return status;
}
static BcStatus summary(BcStore *s, yyjson_val *snapshot, yyjson_val *bundle, bool current, BcJson *out,
                        BcError *e) {
    if (whole_life(snapshot)) {
        yyjson_mut_doc *d = cj_doc(s->allocator);
        yyjson_mut_val *r = d ? yyjson_mut_obj(d) : NULL, *coverage = d ? yyjson_mut_obj(d) : NULL;
        bool ok = r && coverage;
        const char *keys[] = {"id",
                              "workspace_id",
                              "created_at",
                              "created_by",
                              "state",
                              "immutable",
                              "result_hash",
                              "published_at",
                              "assessment_revision_ref",
                              "report_totals",
                              "engine_capability"};
        for (size_t i = 0; ok && i < sizeof(keys) / sizeof(keys[0]); i++)
            ok = cj_copy(d, r, keys[i], get(snapshot, keys[i]));
        yyjson_val *c = get(snapshot, "coverage");
        ok = ok && cj_copy(d, r, "project_id", get(bundle, "project_id")) &&
             cj_copy(d, r, "input_hash", get(bundle, "input_hash")) &&
             yyjson_mut_obj_add_val(d, r, "scenario_revision", pin(d, get(bundle, "scenario_revision"))) &&
             yyjson_mut_obj_add_bool(d, r, "newer_changes_available", !current) &&
             yyjson_mut_obj_add_uint(d, r, "line_count", yyjson_arr_size(get(snapshot, "lines"))) &&
             cj_copy(d, coverage, "profile_completeness", get(c, "profile_completeness")) &&
             cj_copy(d, coverage, "result_scope_label", get(c, "result_scope_label")) &&
             yyjson_mut_obj_add_uint(d, coverage, "coverage_cell_count", yyjson_arr_size(get(c, "cells"))) &&
             yyjson_mut_obj_add_uint(d, coverage, "limitation_count",
                                     yyjson_arr_size(get(c, "limitations"))) &&
             yyjson_mut_obj_add_val(d, r, "coverage", coverage);
        BcStatus status = ok ? cj_freeze(s->allocator, d, r, 1048576, out, e)
                             : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
        return status;
    }

    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *r = d ? yyjson_mut_obj(d) : NULL, *coverage = d ? yyjson_mut_obj(d) : NULL;
    bool ok = r && coverage;
    const char *keys[] = {"id",           "workspace_id",
                          "created_at",   "created_by",
                          "state",        "newer_changes_available",
                          "immutable",    "result_hash",
                          "published_at", "assessment_revision_ref",
                          "report_totals"};
    for (size_t i = 0; ok && i < sizeof(keys) / sizeof(keys[0]); i++)
        ok = cj_copy(d, r, keys[i], get(snapshot, keys[i]));
    yyjson_val *c = get(snapshot, "coverage");
    const char *counts[] = {"completeness", "element_count", "material_use_count", "unknown_mass_count"};
    for (size_t i = 0; ok && i < 4; i++)
        ok = cj_copy(d, coverage, counts[i], get(c, counts[i]));
    ok = ok && cj_copy(d, r, "project_id", get(bundle, "project_id")) &&
         cj_copy(d, r, "input_hash", get(bundle, "input_hash")) &&
         yyjson_mut_obj_add_val(d, r, "scenario_revision", pin(d, get(bundle, "scenario_revision"))) &&
         yyjson_mut_obj_add_uint(d, r, "line_count", yyjson_arr_size(get(snapshot, "lines"))) &&
         yyjson_mut_obj_add_uint(d, coverage, "coverage_cell_count", yyjson_arr_size(get(c, "cells"))) &&
         yyjson_mut_obj_add_uint(d, coverage, "excluded_scope_count",
                                 yyjson_arr_size(get(c, "excluded_scope_ids"))) &&
         yyjson_mut_obj_add_uint(d, coverage, "limitation_count", yyjson_arr_size(get(c, "limitations"))) &&
         yyjson_mut_obj_add_val(d, r, "coverage", coverage);
    BcStatus status = ok ? cj_freeze(s->allocator, d, r, 1048576, out, e)
                         : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return status;
}
static BcStatus save_snapshot(BcStore *s, const BcWorkerConfig *cfg, const BcClaimedJob *job,
                              yyjson_val *snapshot, BcArtifact *artifact, atomic_bool *stopped, BcError *e) {
    if (stopping(cfg, stopped))
        return cj_error(e, BC_CANCELLED, "WORKER_STOPPED");
    BcString bytes = {0};
    BcStatus status = cj_bytes(s->allocator, snapshot, BC_CALCULATION_JOB_ARTIFACT_BYTES, &bytes, e);
    if (status == BC_OK)
        status = bc_artifact_put(cfg->jobs.artifacts, bytes.data, bytes.len, artifact, e);
    bc_string_free(&bytes);
    (void)job;
    return status;
}
BcStatus cj_publish(BcStore *s, const BcWorkerConfig *cfg, const BcClaimedJob *job, BcSchemaRegistry *schemas,
                    yyjson_val *payload, yyjson_val *bundle, yyjson_val *snapshot, atomic_bool *stopped,
                    BcError *e) {
    BcJson revision = {0}, state = {0}, header = {0}, index = {0};
    BcArtifact artifact = {0};
    bool ext = whole_life(snapshot);
    const char *namespace_name = ext ? "whole_life" : "base";
    BcStatus status = assessment(s, job, schemas, payload, bundle, snapshot, &revision, &state, e);
    yyjson_val *a = yyjson_doc_get_root(revision.doc);
    /* The generated snapshot owns its normal values. This replacement borrows the
     * exact sealed assessment hash until bytes have been durably written below. */
    if (status == BC_OK && !yyjson_set_str(get(get(snapshot, "assessment_revision_ref"), "content_hash"),
                                           cj_text(a, "content_hash")))
        status = cj_error(e, BC_INTERNAL_ERROR, "ASSESSMENT_LINK_FAILED");
    char verify[65];
    if (status == BC_OK)
        status = bc_canonical_digest_ex(s->allocator, ext ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE,
                                        snapshot, "result", BC_CALCULATION_JOB_ARTIFACT_BYTES, verify, e);
    if (status == BC_OK && strcmp(verify, cj_text(snapshot, "result_hash")))
        status = cj_error(e, BC_INTERNAL_ERROR, "ASSESSMENT_LINK_RESULT_CHANGED");
    if (status == BC_OK)
        status = bc_schema_validate_ex(schemas, ext ? "whole_life" : "base",
                                       ext ? "ExtendedCalculationSnapshot" : "CalculationSnapshot", snapshot,
                                       BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e);
    if (status == BC_OK)
        status = save_snapshot(s, cfg, job, snapshot, &artifact, stopped, e);
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_ARTIFACT_DURABLE);
    if (status == BC_OK)
        status = stage_lines(s, cfg, job, snapshot, stopped, e);
    if (status == BC_OK)
        status = cj_coverage_stage(s, cfg, job, snapshot, stopped, e);
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_BEFORE_COMMIT);
    if (status == BC_OK && stopping(cfg, stopped))
        status = cj_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (status == BC_OK)
        status = cj_actor_begin(s, job, e);
    if (status == BC_OK)
        status = cj_lock_project(s, job->project, e);
    if (status == BC_OK)
        /* Source/capture work is preparatory and remains transaction-private.
         * Its own heartbeat must be able to renew this exact generation. The
         * mandatory locking fence below still precedes progress/finish/commit. */
        status = bc_store_job_check(s, job, e);
    if (status == BC_OK)
        status = cj_sources_acl(s, job->project, job->id, e);
    if (status == BC_OK)
        status = cj_reviews_current(s, job->project, job->id, e);
    if(status==BC_OK)status=cj_epd_current(s,schemas,cfg->jobs.artifacts,job->project,payload,bundle,e);
    if(status==BC_OK)status=bc_declared_maintenance_sources_current(s,schemas,cfg->jobs.artifacts,
        job->project,payload,bundle,e);
    if(status==BC_OK)status=cj_average_sources_current(s,schemas,cfg->jobs.artifacts,
        job->project,payload,bundle,e);
    if(status==BC_OK)status=cj_water_sources_current(s,schemas,cfg->jobs.artifacts,
        job->project,payload,bundle,stopped,e);
    if (status == BC_OK)
        status = cj_sources_verify(s, cfg->jobs.artifacts, job->project, job->id, e);
    if (status == BC_OK)
        status = cj_coverage_count(s, job, snapshot, e);
    yyjson_val *scenario = get(bundle, "scenario_revision");
    const char *p[] = {job->workspace,
                       job->project,
                       cj_text(scenario, "scenario_id"),
                       cj_text(scenario, "id"),
                       cj_text(scenario, "content_hash"),
                       job->id,
                       namespace_name,
                       ext ? "ExtensionScenarioRevision" : "ScenarioRevision"};
    PGresult *r = NULL;
    if (status == BC_OK)
        status = cj_sql(s,
                        "SELECT EXISTS(SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND "
                        "project_id=$2::uuid AND namespace=$7 AND slot_kind='scenario' AND slot_id=$3::uuid "
                        "AND record_kind=$8 AND record_id=$4::uuid AND content_hash=$5) AND NOT "
                        "EXISTS(SELECT 1 FROM carbon.heads h JOIN carbon.calculation_snapshots c "
                        "ON(c.workspace_id,c.project_id,c.snapshot_id)=(h.workspace_id,h.project_id,h.record_"
                        "id) JOIN carbon.jobs old "
                        "ON(old.workspace_id,old.project_id,old.id)=(c.workspace_id,c.project_id,c.job_id) "
                        "JOIN carbon.jobs own ON own.workspace_id=$1::uuid AND own.project_id=$2::uuid AND "
                        "own.id=$6::uuid WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND "
                        "h.namespace=$7 AND h.slot_kind='calculation' AND h.slot_id=$3::uuid AND "
                        "(old.created_at,old.id)>(own.created_at,own.id))",
                        8, p, NULL, NULL, &r, e);
    bool current = status == BC_OK && !strcmp(PQgetvalue(r, 0, 0), "t");
    PQclear(r);
    r = NULL;
    if (status == BC_OK && !current && !ext) {
        (void)yyjson_set_bool(get(snapshot, "newer_changes_available"), true);
        status = save_snapshot(s, cfg, job, snapshot, &artifact, stopped, e);
    }
    if (status == BC_OK)
        status = summary(s, snapshot, bundle, current, &header, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *blob = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        v && blob && cj_copy(d, v, "id", get(snapshot, "id")) &&
        cj_string(d, v, "workspace_id", job->workspace) && cj_string(d, v, "project_id", job->project) &&
        cj_copy(d, v, "created_at", get(snapshot, "created_at")) &&
        cj_copy(d, v, "created_by", get(snapshot, "created_by")) && cj_string(d, v, "job_id", job->id) &&
        cj_copy(d, v, "scenario_id", get(scenario, "scenario_id")) &&
        yyjson_mut_obj_add_val(d, v, "scenario_revision", pin(d, scenario)) &&
        cj_copy(d, v, "result_hash", get(snapshot, "result_hash")) &&
        cj_copy(d, v, "input_hash", get(bundle, "input_hash")) &&
        cj_copy(d, v, "assessment_revision_ref", get(snapshot, "assessment_revision_ref")) &&
        cj_string(d, blob, "sha256", artifact.sha256) &&
        yyjson_mut_obj_add_uint(d, blob, "byte_length", artifact.byte_length) &&
        yyjson_mut_obj_add_val(d, v, "artifact", blob);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (status == BC_OK)
        status = ok ? cj_seal(s->allocator, d, "content_hash", "record", &index, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    /* Index metadata has no family-specific collection projection; nevertheless
     * seal with the exact namespace's recipe before its immutable store write. */
    if (status == BC_OK && ext) {
        BcJson temp = {0};
        yyjson_mut_obj_remove_key(v, "content_hash");
        status = cj_freeze(s->allocator, d, v, 1048576, &temp, e);
        char hash[65];
        if (status == BC_OK)
            status = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(temp.doc),
                                         "record", hash, e);
        bc_json_free(&temp);
        if (status == BC_OK && !cj_string(d, v, "content_hash", hash))
            status = cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        if (status == BC_OK) {
            bc_json_free(&index);
            status = cj_freeze(s->allocator, d, v, 1048576, &index, e);
        }
    }

    if (status == BC_OK)
        status = cj_record(s, job->project, "AssessmentRevision", a, e);
    if (status == BC_OK && !ext)
        status = cj_record(s, job->project, "CalculationSnapshotIndex", yyjson_doc_get_root(index.doc), e);
    if (status == BC_OK && ext) {
        BcString raw = {0};
        yyjson_val *idx = yyjson_doc_get_root(index.doc);
        status = cj_bytes(s->allocator, idx, 1048576, &raw, e);
        BcRecordRef ref = {"whole_life", "ExtendedCalculationSnapshotIndex", cj_text(idx, "id"),
                           cj_text(idx, "content_hash"), "record"};
        if (status == BC_OK)
            status = bc_store_record_put(s, job->project, &ref, (BcStringView){raw.data, raw.len}, e);
        bc_string_free(&raw);
    }

    BcRecordRef ar = {"base", "AssessmentRevision", cj_text(a, "id"), cj_text(a, "content_hash"), "record"},
                ir = {namespace_name, ext ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex",
                      cj_text(snapshot, "id"), cj_text(yyjson_doc_get_root(index.doc), "content_hash"),
                      "record"},
                sr = {namespace_name, ext ? "ExtensionScenarioRevision" : "ScenarioRevision",
                      cj_text(scenario, "id"), cj_text(scenario, "content_hash"), "record"};
    if (status == BC_OK)
        status = bc_store_link(s, job->project, &ir, "assessment", &ar, e);
    yyjson_val *epd_pin=get(get(payload,"metadata"),"epd_source_capture");
    if(status==BC_OK&&epd_pin){BcRecordRef epd_ref={"base","EpdSourceCapture",cj_text(epd_pin,"id"),cj_text(epd_pin,"content_hash"),"record"};status=bc_store_link(s,job->project,&ir,"epd_source_capture",&epd_ref,e);}
    if (status == BC_OK)
        status = bc_store_link(s, job->project, &ir, "input_scenario", &sr, e);
    if (status == BC_OK)
        status = bc_declared_maintenance_sources_publish(s, schemas, cfg->jobs.artifacts,
            job->project, payload, bundle, snapshot, &ir, stopped, e);
    if (status == BC_OK)
        status = cj_average_sources_publish(s, schemas, cfg->jobs.artifacts,
            job->project, payload, bundle, snapshot, &ir, stopped, e);
    if (status == BC_OK && ext)
        status = bc_water_cycle_sources_publish(s, schemas, cfg->jobs.artifacts,
            job->project, bundle, snapshot, &ir, stopped, e);
    if (status == BC_OK && ext)
        status = bc_operational_sources_publish(s, schemas, cfg->jobs.artifacts, job->project,
                                                 bundle, snapshot, &ir, stopped, e);
    if(status==BC_OK&&ext)status=bc_pv_numeric_sources_publish(s,schemas,cfg->jobs.artifacts,job->project,
        bundle,snapshot,&ir,stopped,e);
    if (status == BC_OK && ext)
        status = bc_transport_allocation_publish(s, cfg, job, schemas, bundle, snapshot,
                                                  yyjson_doc_get_root(index.doc), stopped, e);
    BcString state_bytes = {0}, header_bytes = {0};
    if (status == BC_OK)
        status = cj_bytes(s->allocator, yyjson_doc_get_root(state.doc), 1048576, &state_bytes, e);
    if (status == BC_OK)
        status = cj_bytes(s->allocator, yyjson_doc_get_root(header.doc), 1048576, &header_bytes, e);
    const char *sp[] = {job->workspace, job->project, ar.id,
                        cj_text(yyjson_doc_get_root(state.doc), "state_hash"), state_bytes.data};
    int sl[] = {0, 0, 0, 0, (int)state_bytes.len}, sf[] = {0, 0, 0, 0, 1};
    if (status == BC_OK)
        status = cj_sql(s,
                        "INSERT INTO "
                        "carbon.assessment_states(workspace_id,project_id,assessment_revision_id,state_hash,"
                        "raw) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bytea)",
                        5, sp, sl, sf, &r, e);
    PQclear(r);
    r = NULL;
    char length[32], count[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)artifact.byte_length);
    (void)snprintf(count, sizeof(count), "%zu", yyjson_arr_size(get(snapshot, "lines")));
    const char *cp[] = {job->workspace,
                        job->project,
                        ir.id,
                        job->id,
                        p[2],
                        p[3],
                        p[4],
                        cj_text(bundle, "input_hash"),
                        cj_text(snapshot, "result_hash"),
                        artifact.sha256,
                        length,
                        ir.hash,
                        ar.id,
                        ar.hash,
                        count,
                        current ? "true" : "false",
                        header_bytes.data,
                        ext ? "whole_life_inputs_0_3" : "base"};
    int cl[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, (int)header_bytes.len, 0},
        cf[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0};
    if (status == BC_OK)
        status = cj_sql(
            s,
            ext ? "INSERT INTO "
                  "carbon.calculation_snapshots(workspace_id,project_id,snapshot_id,job_id,scenario_id,"
                  "scenario_revision_id,scenario_hash,input_hash,result_hash,artifact_sha256,artifact_length,"
                  "index_hash,assessment_revision_id,assessment_hash,line_count,current_at_publish,summary,"
                  "namespace) "
                  "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6::uuid,$7,$8,$9,$10,$11::bigint,$12,"
                  "$13::uuid,$14,$15::int,$16::bool,$17::bytea,$18)"
                : "INSERT INTO "
                  "carbon.calculation_snapshots(workspace_id,project_id,snapshot_id,job_id,scenario_id,"
                  "scenario_revision_id,scenario_hash,input_hash,result_hash,artifact_sha256,artifact_length,"
                  "index_hash,assessment_revision_id,assessment_hash,line_count,current_at_publish,summary) "
                  "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6::uuid,$7,$8,$9,$10,$11::bigint,$12,"
                  "$13::uuid,$14,$15::int,$16::bool,$17::bytea)",
            ext ? 18 : 17, cp, cl, cf, &r, e);
    PQclear(r);
    r = NULL;
    if (status == BC_OK && current) {
        const char *hp[] = {job->workspace, job->project, p[2], namespace_name};
        status = cj_sql(s,
                        "SELECT record_kind,record_id::text,content_hash FROM carbon.heads WHERE "
                        "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$4 AND "
                        "slot_kind='calculation' AND slot_id=$3::uuid FOR UPDATE",
                        4, hp, NULL, NULL, &r, e);
        BcRecordRef old = {0};
        bool exists = status == BC_OK && PQntuples(r) == 1;
        if (exists)
            old = (BcRecordRef){namespace_name, PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1), PQgetvalue(r, 0, 2),
                                "record"};
        BcSlot slot = {namespace_name, "calculation", p[2]};
        if (status == BC_OK)
            status = bc_store_head_cas(s, job->project, &slot, exists ? &old : NULL, &ir, e);
        PQclear(r);
        r = NULL;
    }
    yyjson_mut_doc_free(d);
    d = cj_doc(s->allocator);
    v = d ? yyjson_mut_obj(d) : NULL;
    BcJson result = {0};
    BcString result_bytes = {0};
    ok = v && cj_string(d, v, "resource_type", ext ? "whole_life_calculation" : "calculation_snapshot") &&
         cj_string(d, v, "resource_id", ir.id) &&
         cj_string(d, v, "content_hash", cj_text(snapshot, "result_hash"));
    if (status == BC_OK)
        status = ok ? cj_freeze(s->allocator, d, v, 65536, &result, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = cj_bytes(s->allocator, yyjson_doc_get_root(result.doc), 65536, &result_bytes, e);
    if (status == BC_OK)
        status = bc_store_job_fence(s, job, e);
    if (status == BC_OK && stopping(cfg, stopped))
        status = cj_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (status == BC_OK)
        status = bc_store_job_progress(s, job, "published", (int64_t)yyjson_arr_size(get(snapshot, "lines")),
                                       (int64_t)yyjson_arr_size(get(snapshot, "lines")), e);
    if (status == BC_OK)
        status = bc_store_job_finish(s, job, (BcStringView){result_bytes.data, result_bytes.len}, e);
    if (status == BC_OK)
        status = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_COMMITTED);
    bc_string_free(&result_bytes);
    bc_json_free(&result);
    bc_string_free(&state_bytes);
    bc_string_free(&header_bytes);
    bc_json_free(&revision);
    bc_json_free(&state);
    bc_json_free(&header);
    bc_json_free(&index);
    yyjson_mut_doc_free(d);
    return status;
}
