#include "calculations.h"
#include "scenario_store.h"
#include "epd_source_sets.h"
#include "bc/average_replacements_v2_sources.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
typedef struct {
    const BcApiRequest *request;
    BcError failure;
} EnqueueBudget;
static bool enqueue_cancelled(void *context) {
    EnqueueBudget *budget=context;uint64_t remaining=0;
    return bc_api_deadline_remaining(budget->request,&remaining,&budget->failure)!=BC_OK;
}
static BcStatus enqueue_budget_check(EnqueueBudget *budget,BcError *e) {
    uint64_t remaining=0;BcError failure={0};
    BcStatus status=bc_api_deadline_remaining(budget->request,&remaining,&failure);
    if(status==BC_OK&&budget->failure.status!=BC_OK){failure=budget->failure;status=failure.status;}
    if(status!=BC_OK&&e)*e=failure;
    return status;
}
static BcStatus enqueue_cpu_allowance(BcStore *s,EnqueueBudget *budget,BcError *e) {
    if(!s||!s->authorized||!s->in_transaction)return bc_api_error(e,BC_INVALID_INPUT,"DB_AUTHORIZATION_REQUIRED");
    uint64_t remaining=0;BcStatus status=bc_api_deadline_remaining(budget->request,&remaining,e);
    if(status!=BC_OK)return status;
    if(!remaining||remaining>120000)return bc_api_error(e,BC_INTERNAL_ERROR,"REQUEST_BUDGET_INVALID");
    char value[32];(void)snprintf(value,sizeof(value),"%" PRIu64 "ms",remaining);
    PGresult *r=NULL;
    /* PostgreSQL sees CPU-only assembly as client idle. Grant only this
     * transaction's remaining request time; preserve any pre-existing active
     * transaction timer and the ordinary statement/lock/session policies. */
    status=bc_api_db_query(s,
        "SELECT set_config('idle_in_transaction_session_timeout',$1,true),"
        "CASE WHEN current_setting('transaction_timeout')='0' "
        "THEN set_config('transaction_timeout',$1,true) ELSE current_setting('transaction_timeout') END",
        1,(const char *[]){value},&r,e);
    PQclear(r);return status;
}
static BcStatus head(BcStore *s, const char *id, BcJson *out, char project[37],
                     unsigned char **retained_bytes, size_t *retained_length, BcError *e) {
    if (retained_bytes)
        *retained_bytes = NULL;
    if (retained_length)
        *retained_length = 0;
    const char *p[] = {s->workspace, id};
    PGresult *r = NULL;
    BcStatus status = bc_api_db_query(
        s,
        "SELECT r.raw_bytes,h.project_id::text FROM carbon.heads h JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,"
        "h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid AND "
        "h.namespace='base' AND h.slot_kind='scenario' AND h.slot_id=$2::uuid ORDER BY h.project_id LIMIT 2",
        2, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
    if (status == BC_OK) {
        (void)snprintf(project, 37, "%s", PQgetvalue(r, 0, 1));
        size_t size = 0;
        unsigned char *bytes = PQunescapeBytea((unsigned char *)PQgetvalue(r, 0, 0), &size);
        status = bytes ? bc_calculation_private_parse(&bc_system_allocator, (char *)bytes, size, out, e)
                       : bc_api_error(e, BC_OUT_OF_MEMORY, "SCENARIO_MEMORY");
        if (status == BC_OK && retained_bytes && retained_length) {
            *retained_bytes = bytes;
            *retained_length = size;
        } else
            PQfreemem(bytes);
    }
    PQclear(r);
    return status;
}
static BcStatus lock_project(BcStore *s, const char *project, BcError *e) {
    const char *p[] = {s->workspace, project};
    PGresult *r = NULL;
    BcStatus status =
        bc_api_db_query(s,
                        "SELECT 1 FROM carbon.heads h JOIN carbon.projects p "
                        "ON(p.workspace_id,p.id)=(h.workspace_id,h.project_id) WHERE h.workspace_id=$1::uuid "
                        "AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='project' AND "
                        "h.slot_id=$2::uuid AND NOT p.archived FOR UPDATE OF h",
                        2, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(r);
    return status;
}
BcStatus bc_api_calculation_enqueue(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                    const BcApiRequest *req, const char *scenario_id, yyjson_val *body,
                                    BcApiResponse *out, BcError *e) {
    BcApiRequest bounded={0};
    BcStatus status=bc_api_request_bound_deadline(req,&bounded,e);
    req=&bounded;EnqueueBudget budget={.request=req};
    if(status==BC_OK)status=bc_schema_validate(schemas, "base", "CalculationRequest", body, e);
    char request_hash[65] = {0};
    bool replayed = false;
    if (status == BC_OK)
        status =
            bc_api_replay(s, req, "enqueueCalculation", scenario_id, body, request_hash, &replayed, out, e);
    if (status == BC_OK && replayed) {
        BcJson old = {0};
        status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &old, e);
        if (status == BC_OK)
            status = bc_calculation_job_access(s, text(yyjson_doc_get_root(old.doc), "job_id"), e);
        if (status == BC_OK) {
            yyjson_mut_doc *replay_doc = yyjson_mut_doc_new(NULL);
            yyjson_mut_val *replay_root =
                replay_doc ? yyjson_val_mut_copy(replay_doc, yyjson_doc_get_root(old.doc)) : NULL;
            bool ok = replay_root && yyjson_mut_obj_put(replay_root, yyjson_mut_str(replay_doc, "replayed"),
                                                        yyjson_mut_bool(replay_doc, true));
            if (replay_doc)
                yyjson_mut_doc_set_root(replay_doc, replay_root);
            BcString replay_bytes = {0};
            status = ok ? bc_api_serialize(replay_doc, &replay_bytes, e)
                        : bc_api_error(e, BC_OUT_OF_MEMORY, "REPLAY_MEMORY");
            if (status == BC_OK) {
                bc_string_free(&out->body);
                out->body = replay_bytes;
            }
            yyjson_mut_doc_free(replay_doc);
        }
        bc_json_free(&old);
        return status;
    }
    if (status == BC_OK && (!cfg->artifacts || !bc_api_identifier(scenario_id)))
        status = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    char project[37] = {0};
    BcJson scenario = {0}, project_record = {0}, bundle = {0}, async = {0},epd_facts={0};
    unsigned char *scenario_bytes = NULL;
    size_t scenario_length = 0;
    BcDomainGraph graph = {0};
    BcStoredScenarioSources sources = {0};
    BcAverageV2EnqueueContext *prepared_average_v2 = NULL;
    BcAverageV2ReadContext *prepared_reader = NULL;
    if(status==BC_OK)status=enqueue_cpu_allowance(s,&budget,e);
    if (status == BC_OK)
        status = head(s, scenario_id, &scenario, project, NULL, NULL, e);
    if (status == BC_OK)
        status = lock_project(s, project, e);
    if (status == BC_OK) {
        bc_json_free(&scenario);
        status = head(s, scenario_id, &scenario, project, &scenario_bytes, &scenario_length, e);
    }
    yyjson_val *sc = yyjson_doc_get_root(scenario.doc);
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", text(sc, "content_hash"));
    if (status == BC_OK && !req->if_match)
        status = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (status == BC_OK && strcmp(req->if_match, etag))
        status = bc_api_error(e, BC_CONFLICT, "STALE_SCENARIO");
    if (status == BC_OK && strcmp(text(body, "scenario_revision_id"), text(sc, "id")))
        status = bc_api_error(e, BC_CONFLICT, "SCENARIO_REVISION_MISMATCH");
    yyjson_val *project_pin = yyjson_obj_get(sc, "base_project_revision");
    BcRecordRef pref = {"base", "Project", text(project_pin, "id"), text(project_pin, "content_hash"),
                        "record"};
    BcString raw = {0};
    if (status == BC_OK)
        status = bc_store_record_get(s, project, &pref, &raw, e);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, &project_record, e);
    bc_string_free(&raw);
    const char *lock[] = {s->workspace};
    PGresult *r = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(s, "SELECT pg_try_advisory_xact_lock(hashtextextended($1::text,1840911))", 1,
                                 lock, &r, e);
    if (status == BC_OK && strcmp(PQgetvalue(r, 0, 0), "t"))
        status = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "WORKSPACE_HEAVY_JOB_BUSY");
    PQclear(r);
    BcRecordRef sref = {"base", "ScenarioRevision", text(sc, "id"), text(sc, "content_hash"), "record"};
    bool borrowed_scenario = false;
    if (status == BC_OK)
        status = bc_domain_graph_load_current_v2_scenario(s, schemas, project,
            yyjson_doc_get_root(project_record.doc), &sref, &scenario,
            (BcStringView){(const char *)scenario_bytes, scenario_length}, &borrowed_scenario, &graph, e);
    /* JSON parsing owns its DOM independently. Exact original stored bytes are
     * needed only for the borrowed-root check; the Scenario DOM outlives graph. */
    PQfreemem(scenario_bytes);
    scenario_bytes = NULL;
    if (status == BC_OK && !borrowed_scenario)
        status = bc_domain_graph_load_revision(s, schemas, project, yyjson_doc_get_root(project_record.doc),
                                               &sref, &graph, e);
    if (status == BC_OK)
        status =
            bc_api_scenario_sources(cfg, &graph, yyjson_doc_get_root(project_record.doc), sc, &sources, e);
    char ids[5][37], now[32];
    for (size_t i = 0; status == BC_OK && i < 5; i++)
        status = bc_api_new_id(ids[i], e);
    if (status == BC_OK && !bc_api_timestamp(now))
        status = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcScenarioMetadata metadata = {ids[0], now, s->subject, "carbon-c17-0.2.0"};
    if(status==BC_OK)status=bc_api_epd_source_facts(cfg,s,schemas,project,&sources.sources,&epd_facts,e);
    if(status==BC_OK)status=enqueue_budget_check(&budget,e);
    BcScenarioLimits limits=bc_scenario_limits();limits.cancelled=enqueue_cancelled;limits.cancellation_context=&budget;
    if (status == BC_OK && borrowed_scenario && sources.average_v2_application && sources.average_v2_reader)
        limits.max_reference_checks = 8000000u;
    if (status == BC_OK)
        status = bc_scenario_build_base_with_epd_sources(&bc_system_allocator, schemas, &sources.sources, &metadata, &limits,
                                        yyjson_doc_get_root(epd_facts.doc),NULL,&bundle, e);
    /* Canonicalization and the independent frozen validator have no scenario
     * callback. Never persist their result after this same absolute deadline. */
    BcStatus deadline_status=enqueue_budget_check(&budget,e);
    if(deadline_status!=BC_OK)status=deadline_status;
    if (status == BC_OK && borrowed_scenario && sources.average_v2_application && sources.average_v2_reader)
        status = bc_average_v2_sources_enqueue_prepare(s, schemas, cfg->artifacts, project,
            sources.average_v2_reader, sources.average_v2_application,
            yyjson_doc_get_root(sources.average_v2_binding_refs.doc), yyjson_doc_get_root(bundle.doc),
            &prepared_average_v2, e);
    if (status == BC_OK && prepared_average_v2) {
        /* The generated bundle owns its immutable DOM. The capability borrows
         * only the independently owned native Reader; the Application is no
         * longer used after its exact bundle gate. Release the source graph
         * before serialization/queue staging opens additional private bytes. */
        prepared_reader = sources.average_v2_reader;
        sources.average_v2_reader = NULL;
        bc_api_scenario_sources_free(&sources);
        bc_domain_graph_free(&graph);
        bc_json_free(&scenario);
        bc_json_free(&project_record);
        bc_json_free(&epd_facts);
    }
    BcJobsConfig jobs = {.database_connection = cfg->database_connection,
                         .workspace_id = cfg->workspace_id,
                         .artifacts = cfg->artifacts,
                         .max_attempts = cfg->max_job_attempts ? cfg->max_job_attempts : 3};
    BcCalculationJobMetadata fixed = {ids[1], ids[2], ids[3], ids[4], now, s->subject};
    if(status==BC_OK)status=enqueue_budget_check(&budget,e);
    if (status == BC_OK)
        status = bc_calculation_jobs_enqueue_prepared(s, schemas, &jobs, project, req->idempotency_key, body,
            yyjson_doc_get_root(bundle.doc), &fixed, prepared_average_v2, &async, e);
    deadline_status=enqueue_budget_check(&budget,e);
    if(deadline_status!=BC_OK)status=deadline_status;
    if (status == BC_OK)
        status = bc_api_json_response(schemas, "AsyncOperation", &async, 202, out, e);
    if (status == BC_OK)
        status =
            bc_store_idempotency_finish(s, "enqueueCalculation", scenario_id, req->idempotency_key,
                                        request_hash, 202, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", ids[1]);
    }
    bc_average_v2_sources_enqueue_context_free(prepared_average_v2);
    bc_average_v2_store_bindings_close(prepared_reader);
    bc_api_scenario_sources_free(&sources);
    bc_domain_graph_free(&graph);
    PQfreemem(scenario_bytes);
    bc_json_free(&scenario);
    bc_json_free(&project_record);
    bc_json_free(&bundle);
    bc_json_free(&async);
    bc_json_free(&epd_facts);
    return status;
}
BcStatus bc_api_calculation_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                 const BcApiRequest *req, const char *id, bool lines, BcApiResponse *out,
                                 BcError *e) {
    BcStatus family_status = bc_calculation_snapshot_require_namespace(s, id, "base", e);
    if (family_status != BC_OK)
        return family_status;
    if (!lines) {
        if (req->query_count)
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
        char hash[65];
        BcStatus status =
            bc_calculation_snapshot_open(s, cfg->artifacts, id, &out->artifact_fd, &out->artifact_length,
                                         hash, out->authorized_project, e);
        if (status == BC_OK) {
            out->has_artifact_fd = true;
            out->status = 200;
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
            strcpy(out->content_type, "application/json");
        }
        return status;
    }
    const char *report = NULL, *scope = NULL, *module = NULL;
    for (size_t i = 0; i < req->query_count; i++) {
        const BcApiQuery *q = &req->queries[i];
        if (!strcmp(q->name, "report_set_id")) {
            if (report)
                return bc_api_error(e, BC_INVALID_INPUT, "DUPLICATE_QUERY");
            report = q->value;
        } else if (!strcmp(q->name, "scope_id")) {
            if (scope)
                return bc_api_error(e, BC_INVALID_INPUT, "DUPLICATE_QUERY");
            scope = q->value;
        } else if (!strcmp(q->name, "module_id")) {
            if (module)
                return bc_api_error(e, BC_INVALID_INPUT, "DUPLICATE_QUERY");
            module = q->value;
        } else if (strcmp(q->name, "cursor") && strcmp(q->name, "limit"))
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    }
    BcJson page = {0};
    BcStatus status = bc_calculation_snapshot_lines(
        s, schemas, id, req->cursor, req->limit ? req->limit : 100, report, scope, module, &page, e);
    if (status == BC_OK)
        status = bc_api_json_response(schemas, "CalculationLinePage", &page, 200, out, e);
    if (status == BC_OK)
        status = bc_calculation_snapshot_access(s, id, out->authorized_project, e);
    bc_json_free(&page);
    return status;
}
BcStatus bc_api_calculation_worker_once(const BcWorkerConfig *cfg, bool *worked, BcError *e) {
    return bc_calculation_worker_once(cfg, worked, e);
}
