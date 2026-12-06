#include "bc/pv_numeric_sources.h"
#include "../../calculation-jobs/src/internal.h"
#include "bc/whole_life.h"
#include "bc/whole_life_jobs.h"
#include "bc/operational_model_sources.h"
#include "bc/declared_maintenance_sources.h"
#include "bc/average_replacement_sources.h"
#include "../../calculation-jobs/src/average_dispatch.h"
#include "../../calculation-jobs/src/water_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
BcStatus bc_whole_life_jobs_enqueue(BcStore *s, BcSchemaRegistry *schemas, const BcJobsConfig *cfg,
                                    const char *project, const char *key, yyjson_val *request,
                                    yyjson_val *bundle, const BcCalculationJobMetadata *m, BcJson *out,
                                    BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || s->role != BC_ROLE_EDITOR || !cfg || !cfg->artifacts || !m || !out ||
        !cj_id(project) || !cj_id(m->job_id) || !cj_id(m->snapshot_id) || !cj_id(m->assessment_id) ||
        !cj_id(m->assessment_revision_id) || !m->created_at || !m->created_by ||
        strcmp(m->created_by, s->subject) || !key || !*key || strlen(key) > 200)
        return cj_error(e, BC_INVALID_INPUT, "EXT_CALCULATION_JOB_ARGUMENT");
    BcStatus st = bc_schema_validate(schemas, "whole_life", "ExtendedCalculationRequest", request, e);
    if (st == BC_OK)
        st = bc_schema_validate_ex(schemas, "whole_life", "ExtensionInputBundle", bundle,
                                   BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e);
    yyjson_val *scenario = get(bundle, "scenario_revision"),
               *expected = get(request, "expected_scenario_revision"),
               *input = get(request, "input_bundle_ref");
    if (st == BC_OK && (strcmp(cj_text(bundle, "workspace_id"), s->workspace) ||
                        strcmp(cj_text(bundle, "project_id"), project) ||
                        strcmp(cj_text(bundle, "purpose"), "calculation_input") ||
                        strcmp(cj_text(scenario, "id"), cj_text(expected, "id")) ||
                        strcmp(cj_text(scenario, "content_hash"), cj_text(expected, "content_hash")) ||
                        strcmp(cj_text(bundle, "id"), cj_text(input, "id")) ||
                        strcmp(cj_text(bundle, "input_hash"), cj_text(input, "input_hash"))))
        st = cj_error(e, BC_INVALID_INPUT, "EXT_CALCULATION_SCOPE_BINDING");
    if (st == BC_OK)
        st = bc_whole_life_validate_report_sets(s->allocator, get(bundle, "calculation_plan"),
                                                get(request, "report_set_ids"), e);
    PGresult *r = NULL;
    const char *pin[] = {s->workspace, project, cj_text(scenario, "scenario_id"), cj_text(scenario, "id"),
                         cj_text(scenario, "content_hash")};
    if (st == BC_OK)
        st = cj_sql(
            s,
            "SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
            "namespace='whole_life' AND slot_kind='scenario' AND slot_id=$3::uuid AND "
            "record_kind='ExtensionScenarioRevision' AND record_id=$4::uuid AND content_hash=$5 FOR UPDATE",
            5, pin, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = cj_error(e, BC_CONFLICT, "STALE_SCENARIO");
    PQclear(r);
    r = NULL;
    BcJson operational_context = {0};
    if (st == BC_OK)
        st = bc_operational_sources_check(s, schemas, cfg->artifacts, project, bundle,
                                           NULL, &operational_context, e);
    bc_json_free(&operational_context);
    BcJson pv_numeric_context={0};
    if(st==BC_OK)st=bc_pv_numeric_sources_check(s,schemas,cfg->artifacts,project,bundle,NULL,&pv_numeric_context,e);
    bc_json_free(&pv_numeric_context);
    BcJson epd_capture={0};
    if(st==BC_OK)st=cj_epd_capture(s,schemas,cfg->artifacts,project,bundle,m,&epd_capture,e);
    BcJson maintenance_capture={0};
    if(st==BC_OK)st=bc_declared_maintenance_sources_enqueue(s,schemas,cfg->artifacts,project,bundle,m,&maintenance_capture,e);
    BcJson average_bindings={0},average_v2_selector={0};bool average_v2_handled=false;
    if(st==BC_OK)st=bc_average_v2_sources_enqueue(s,schemas,cfg->artifacts,project,bundle,
        m->job_id,m->created_at,m->created_by,&average_v2_selector,&average_v2_handled,e);
    if(st==BC_OK&&!average_v2_handled)st=bc_average_replacement_sources_enqueue(s,schemas,cfg->artifacts,project,bundle,m,&average_bindings,e);
    BcJson water_context={0};
    if(st==BC_OK)st=bc_water_cycle_sources_check(s,schemas,cfg->artifacts,project,bundle,NULL,&water_context,e);
    BcArtifact artifact = {0};
    if (st == BC_OK)
        st =
            cj_sql(s,
                   "SELECT sha256,byte_length::text FROM carbon.whole_life_inputs WHERE "
                   "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND input_hash=$4 AND "
                   "scenario_revision_id=$5::uuid AND scenario_hash=$6 AND purpose='calculation_input'",
                   6,
                   (const char *[]){s->workspace, project, cj_text(input, "id"), cj_text(input, "input_hash"),
                                    cj_text(scenario, "id"), cj_text(scenario, "content_hash")},
                   NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = cj_error(e, BC_INVALID_INPUT, "EXT_INPUT_BUNDLE_NOT_FOUND");
    if (st == BC_OK) {
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", PQgetvalue(r, 0, 0));
        artifact.byte_length = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
        if (!artifact.byte_length || artifact.byte_length > BC_CALCULATION_JOB_ARTIFACT_BYTES)
            st = cj_error(e, BC_RESOURCE_LIMIT, "EXT_INPUT_BYTE_LIMIT");
    }
    PQclear(r);
    r = NULL;
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *metadata = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && metadata && cj_string(d, v, "bundle_version", "whole-life-calculation-job-v1") &&
              cj_string(d, v, "input_sha256", artifact.sha256) &&
              yyjson_mut_obj_add_uint(d, v, "input_length", artifact.byte_length) &&
              cj_copy(d, v, "request", request) && cj_string(d, metadata, "job_id", m->job_id) &&
              cj_string(d, metadata, "snapshot_id", m->snapshot_id) &&
              cj_string(d, metadata, "assessment_id", m->assessment_id) &&
              cj_string(d, metadata, "assessment_revision_id", m->assessment_revision_id) &&
              cj_string(d, metadata, "created_at", m->created_at) &&
              cj_string(d, metadata, "created_by", m->created_by) &&
              yyjson_mut_obj_add_val(d, v, "metadata", metadata);
    yyjson_mut_val *epd_ref=d?yyjson_mut_obj(d):NULL;yyjson_val *epd_value=yyjson_doc_get_root(epd_capture.doc);
    ok=ok&&epd_ref&&cj_copy(d,epd_ref,"id",get(epd_value,"id"))&&cj_copy(d,epd_ref,"content_hash",get(epd_value,"content_hash"))&&yyjson_mut_obj_add_val(d,metadata,"epd_source_capture",epd_ref);
    if(maintenance_capture.doc){yyjson_mut_val *ref=d?yyjson_mut_obj(d):NULL;yyjson_val *value=yyjson_doc_get_root(maintenance_capture.doc);
        ok=ok&&ref&&cj_copy(d,ref,"id",get(value,"id"))&&cj_copy(d,ref,"content_hash",get(value,"content_hash"))&&yyjson_mut_obj_add_val(d,metadata,"declared_maintenance_capture",ref);}
    if(yyjson_arr_size(yyjson_doc_get_root(average_bindings.doc)))
        ok=ok&&cj_copy(d,metadata,"average_replacement_bindings",yyjson_doc_get_root(average_bindings.doc));
    if(average_v2_handled)
        ok=ok&&yyjson_is_obj(yyjson_doc_get_root(average_v2_selector.doc))&&
            cj_copy(d,metadata,"average_replacement_bindings_v2",yyjson_doc_get_root(average_v2_selector.doc));
    if(water_context.doc)
        ok=ok&&cj_copy(d,metadata,"water_cycle_source_context",yyjson_doc_get_root(water_context.doc));
    BcJson payload = {0};
    BcString raw = {0};
    if (st == BC_OK)
        st = ok ? cj_freeze(s->allocator, d, v, 65536, &payload, e)
                : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = cj_bytes(s->allocator, yyjson_doc_get_root(payload.doc), 65536, &raw, e);
    if(st==BC_OK)st=bc_declared_maintenance_sources_current(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(payload.doc),bundle,e);
    if(st==BC_OK)st=cj_average_sources_current(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(payload.doc),bundle,e);
    if(st==BC_OK)st=cj_water_sources_current(s,schemas,cfg->artifacts,project,
        yyjson_doc_get_root(payload.doc),bundle,NULL,e);
    if (st == BC_OK)
        st = bc_store_enqueue(s, project, m->job_id, "whole_life_calculation",
                              (BcStringView){raw.data, raw.len}, cj_text(bundle, "input_hash"),
                              (int)(cfg->max_attempts ? cfg->max_attempts : 3), e);
    bc_string_free(&raw);
    yyjson_mut_doc_free(d);
    if (st == BC_OK)
        st = cj_sql(s,
                    "UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND "
                    "project_id=$2::uuid AND id=$3::uuid",
                    4, (const char *[]){s->workspace, project, m->job_id, key}, NULL, NULL, &r, e);
    PQclear(r);
    r = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)artifact.byte_length);
    if (st == BC_OK)
        st = cj_sql(s,
                    "INSERT INTO "
                    "carbon.calculation_job_inputs(workspace_id,project_id,job_id,input_sha256,input_length,"
                    "input_hash,scenario_id,scenario_revision_id,scenario_hash,snapshot_id,assessment_id,"
                    "assessment_revision_id) "
                    "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,$7::uuid,$8::uuid,$9,$10::uuid,$11::"
                    "uuid,$12::uuid)",
                    12,
                    (const char *[]){s->workspace, project, m->job_id, artifact.sha256, length,
                                     cj_text(bundle, "input_hash"), cj_text(scenario, "scenario_id"),
                                     cj_text(scenario, "id"), cj_text(scenario, "content_hash"),
                                     m->snapshot_id, m->assessment_id, m->assessment_revision_id},
                    NULL, NULL, &r, e);
    PQclear(r);
    r = NULL;
    const char *p[] = {s->workspace, project, m->job_id, cj_text(input, "id")};
    if (st == BC_OK)
        st = cj_sql(
            s,
            "INSERT INTO carbon.calculation_job_sources(workspace_id,project_id,job_id,artifact_id,sha256) "
            "SELECT workspace_id,project_id,$3::uuid,artifact_id,sha256 FROM carbon.whole_life_input_sources "
            "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND input_id=$4::uuid",
            4, p, NULL, NULL, &r, e);
    PQclear(r);
    r = NULL;
    if(st==BC_OK)st=cj_epd_sources(s,project,m->job_id,epd_value,e);
    if(st==BC_OK&&average_v2_handled)st=bc_average_v2_sources_attach(s,schemas,cfg->artifacts,
        project,m->job_id,yyjson_doc_get_root(average_v2_selector.doc),e);
    if(st==BC_OK)st=cj_physical_sources(s,cfg->artifacts,project,m->job_id,bundle,e);
    if (st == BC_OK)
        st = cj_sql(s,
                    "INSERT INTO "
                    "carbon.calculation_job_reviews(workspace_id,project_id,job_id,subject_namespace,subject_"
                    "kind,subject_id,review_namespace,review_kind,review_id,review_hash) SELECT "
                    "workspace_id,project_id,$3::uuid,subject_namespace,subject_kind,subject_id,review_"
                    "namespace,review_kind,review_id,review_hash FROM carbon.whole_life_input_reviews WHERE "
                    "workspace_id=$1::uuid AND project_id=$2::uuid AND input_id=$4::uuid",
                    4, p, NULL, NULL, &r, e);
    PQclear(r);
    if (st == BC_OK)
        st = cj_sources_verify(s, cfg->artifacts, project, m->job_id, e);
    if (st == BC_OK)
        st = cj_reviews_current(s, project, m->job_id, e);
    if(st==BC_OK&&maintenance_capture.doc)st=bc_declared_maintenance_capture_check(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(maintenance_capture.doc),get(bundle,"base_bundle"),e);
    if(st==BC_OK)st=cj_average_sources_current(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(payload.doc),bundle,e);
    if(st==BC_OK)st=cj_water_sources_current(s,schemas,cfg->artifacts,project,
        yyjson_doc_get_root(payload.doc),bundle,NULL,e);
    BcJobsRequest read = {.operation = BC_JOB_READ, .job_id = m->job_id};
    BcJobsResponse result = {0};
    if (st == BC_OK)
        st = bc_jobs_handle(s, schemas, &read, &result, e);
    if (st == BC_OK) {
        *out = result.body;
        result.body = (BcJson){0};
    }
    bc_jobs_response_free(&result);
    bc_json_free(&epd_capture);
    bc_json_free(&maintenance_capture);
    bc_json_free(&average_bindings);
    bc_json_free(&average_v2_selector);
    bc_json_free(&water_context);
    bc_json_free(&payload);
    return st;
}
BcStatus bc_whole_life_calculation_worker_once(const BcWorkerConfig *config, bool *worked, BcError *e) {
    return bc_calculation_worker_once_for(config, "whole_life_inputs_0_3", worked, e);
}
