#include "bc/whole_life_jobs.h"
#include "whole_life_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
BcStatus bc_api_whole_life_calculation_enqueue(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                               const BcApiRequest *req, const char *scenario_revision_id,
                                               yyjson_val *body, BcApiResponse *out, BcError *e) {
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtendedCalculationRequest", body, e);
    char request_hash[65] = {0};
    bool replayed = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "submitWholeLifeCalculation", scenario_revision_id, body, request_hash,
                           &replayed, out, e);
    if (st == BC_OK && replayed) {
        BcJson j = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &j, e);
        if (st == BC_OK)
            st = bc_calculation_job_access(s, wl_text(yyjson_doc_get_root(j.doc), "id"), e);
        if (st == BC_OK)
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s",
                           wl_text(yyjson_doc_get_root(j.doc), "project_id"));
        bc_json_free(&j);
        return st;
    }
    if (st != BC_OK)
        return st;
    if (!cfg || !cfg->artifacts)
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    BcJson scenario = {0}, current = {0}, bundle = {0}, job = {0};
    char project[37] = {0}, input_project[37] = {0};
    st = wl_lookup(s, "ExtensionScenarioRevision", scenario_revision_id, &scenario, project, e);
    if (st == BC_OK)
        st = wl_project_lock(s, project, &current, e);
    yyjson_val *sc = yyjson_doc_get_root(scenario.doc),
               *expected = wl_get(body, "expected_scenario_revision"),
               *input = wl_get(body, "input_bundle_ref");
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", wl_text(sc, "content_hash"));
    if (st == BC_OK && (!req->if_match || strcmp(req->if_match, etag) ||
                        strcmp(wl_text(expected, "id"), scenario_revision_id) ||
                        strcmp(wl_text(expected, "content_hash"), wl_text(sc, "content_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "STALE_SCENARIO");
    if (st == BC_OK)
        st = wl_access(s, project, "ExtensionScenarioRevision", sc, e);
    if (st == BC_OK)
        st = wl_input_access(s, wl_text(input, "id"), input_project, e);
    if (st == BC_OK && strcmp(project, input_project))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_INPUT_SCOPE_MISMATCH");
    if (st == BC_OK)
        st = bc_api_heavy_guard(s, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st =
            wl_sql(s,
                   "SELECT sha256,byte_length::text FROM carbon.whole_life_inputs WHERE "
                   "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND input_hash=$4 AND "
                   "scenario_revision_id=$5::uuid AND scenario_hash=$6 AND purpose='calculation_input'",
                   6,
                   (const char *[]){s->workspace, project, wl_text(input, "id"), wl_text(input, "input_hash"),
                                    scenario_revision_id, wl_text(sc, "content_hash")},
                   &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_INPUT_BUNDLE_NOT_FOUND");
    BcArtifact artifact = {0};
    if (st == BC_OK) {
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", PQgetvalue(r, 0, 0));
        artifact.byte_length = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
    }
    PQclear(r);
    BcString raw = {0};
    if (st == BC_OK)
        st = bc_artifact_read(cfg->artifacts, &artifact, BC_CALCULATION_JOB_ARTIFACT_BYTES, &raw, e);
    if (st == BC_OK)
        st = bc_calculation_private_parse(s->allocator, raw.data, raw.len, &bundle, e);
    bc_string_free(&raw);
    char ids[4][37] = {{0}}, now[32] = {0};
    for (size_t i = 0; st == BC_OK && i < 4; i++)
        st = bc_api_new_id(ids[i], e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcCalculationJobMetadata metadata = {ids[0], ids[1], ids[2], ids[3], now, s->subject};
    BcJobsConfig jobs = {.database_connection = cfg->database_connection,
                         .workspace_id = cfg->workspace_id,
                         .artifacts = cfg->artifacts,
                         .max_attempts = cfg->max_job_attempts ? cfg->max_job_attempts : 3};
    if (st == BC_OK)
        st = bc_whole_life_jobs_enqueue(s, schemas, &jobs, project, req->idempotency_key, body,
                                        yyjson_doc_get_root(bundle.doc), &metadata, &job, e);
    if (st == BC_OK)
        st = wl_response(schemas, "ExtensionJob", &job, 202, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "submitWholeLifeCalculation", scenario_revision_id,
                                         req->idempotency_key, request_hash, 202,
                                         (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/whole-life-inputs/0.3.0/jobs/%s", ids[0]);
    }
    bc_json_free(&scenario);
    bc_json_free(&current);
    bc_json_free(&bundle);
    bc_json_free(&job);
    return st;
}
BcStatus bc_api_whole_life_calculation_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                            const BcApiRequest *req, const char *id, bool lines,
                                            BcApiResponse *out, BcError *e) {
    BcStatus st = bc_calculation_snapshot_require_namespace(s, id, "whole_life_inputs_0_3", e);
    if (st != BC_OK)
        return st;
    const char *report = NULL, *expected = NULL;
    bool seen[4] = {false};
    for (size_t i = 0; i < req->query_count; i++) {
        const char *name = req->queries[i].name, *value = req->queries[i].value;
        size_t n;
        if (!lines)
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
        if (!strcmp(name, "report_set_id"))
            n = 0;
        else if (!strcmp(name, "result_hash"))
            n = 1;
        else if (!strcmp(name, "cursor"))
            n = 2;
        else if (!strcmp(name, "limit"))
            n = 3;
        else
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
        if (seen[n])
            return bc_api_error(e, BC_INVALID_INPUT, "DUPLICATE_QUERY");
        seen[n] = true;
        if (n == 0) {
            if (!value || !*value || strlen(value) > 100)
                return bc_api_error(e, BC_INVALID_INPUT, "REPORT_SET_FILTER_INVALID");
            report = value;
        } else if (n == 1) {
            if (!value || strlen(value) != 64)
                return bc_api_error(e, BC_INVALID_INPUT, "RESULT_HASH_INVALID");
            expected = value;
        }
    }
    if (expected) {
        PGresult *r = NULL;
        st = wl_sql(s,
                    "SELECT 1 FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
                    "snapshot_id=$2::uuid AND namespace='whole_life_inputs_0_3' AND result_hash=$3",
                    3, (const char *[]){s->workspace, id, expected}, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bc_api_error(e, BC_CONFLICT, "RESULT_HASH_MISMATCH");
        PQclear(r);
    }
    if (st != BC_OK)
        return st;
    if (!lines) {
        if (!cfg || !cfg->artifacts)
            return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
        char hash[65] = {0};
        st = bc_calculation_snapshot_open(s, cfg->artifacts, id, &out->artifact_fd, &out->artifact_length,
                                          hash, out->authorized_project, e);
        if (st == BC_OK) {
            out->has_artifact_fd = true;
            out->status = 200;
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
            strcpy(out->content_type, "application/json");
        }
        return st;
    }
    BcJson page = {0};
    st = bc_calculation_snapshot_lines_for(s, schemas, id, "whole_life_inputs_0_3", req->cursor,
                                           req->limit ? req->limit : 50, report, NULL, NULL, &page, e);
    if (st == BC_OK)
        st = wl_response(schemas, "ExtendedLinePage", &page, 200, out, e);
    if (st == BC_OK)
        st = bc_calculation_snapshot_access(s, id, out->authorized_project, e);
    bc_json_free(&page);
    return st;
}
