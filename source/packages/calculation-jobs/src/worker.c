#define _POSIX_C_SOURCE 200809L
#include "bc/pv_numeric_sources.h"
#include "bc/whole_life.h"
#include "bc/operational_model_sources.h"
#include "bc/declared_maintenance_sources.h"
#include "bc/average_replacement_sources.h"
#include "average_dispatch.h"
#include "water_dispatch.h"
#include "internal.h"
#include <errno.h>
#include <openssl/rand.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef struct {
    const BcWorkerConfig *config;
    const BcClaimedJob *job;
    atomic_bool stopped;
    bool done;
    pthread_mutex_t mutex;
    pthread_cond_t wake;
} Heartbeat;
static bool cancelled(void *context) {
    Heartbeat *h = context;
    return atomic_load(&h->stopped) || (h->config->stop && atomic_load(h->config->stop));
}
static void *heartbeat(void *context) {
    Heartbeat *h = context;
    BcStore s = {0};
    BcError e = {0};
    BcStatus status = bc_store_open(&bc_system_allocator, h->config->jobs.database_connection, &s, &e);
    while (status == BC_OK) {
        pthread_mutex_lock(&h->mutex);
        struct timespec until;
        bool valid = clock_gettime(CLOCK_REALTIME, &until) == 0;
        if (valid)
            until.tv_sec += (time_t)h->config->jobs.heartbeat_seconds;
        int wait = 0;
        while (valid && !h->done && wait == 0)
            wait = pthread_cond_timedwait(&h->wake, &h->mutex, &until);
        bool done = h->done;
        pthread_mutex_unlock(&h->mutex);
        if (done)
            break;
        if (!valid || (wait && wait != ETIMEDOUT) || cancelled(h)) {
            atomic_store(&h->stopped, true);
            break;
        }
        status = cj_actor_begin(&s, h->job, &e);
        if (status == BC_OK)
            status = cj_sources_acl(&s, h->job->project, h->job->id, &e);
        if (status == BC_OK)
            status = cj_reviews_current(&s, h->job->project, h->job->id, &e);
        if (status == BC_OK)
            status = bc_store_heartbeat(&s, h->job, (int)h->config->jobs.lease_seconds, &e);
        if (status == BC_OK)
            status = bc_store_commit(&s, &e);
        else
            bc_store_rollback(&s);
    }
    if (status != BC_OK)
        atomic_store(&h->stopped, true);
    bc_store_close(&s);
    return NULL;
}
static BcStatus configure(const BcWorkerConfig *c, BcError *e) {
    if (!c || !c->jobs.database_connection || !cj_id(c->jobs.workspace_id) || !c->jobs.artifacts ||
        !cj_id(c->owner_id) || c->jobs.lease_seconds < 3 || c->jobs.lease_seconds > 3600 ||
        c->jobs.heartbeat_seconds < 1 || c->jobs.heartbeat_seconds > 60 ||
        c->jobs.heartbeat_seconds > c->jobs.lease_seconds / 3 || c->jobs.max_attempts < 1 ||
        c->jobs.max_attempts > 20 || c->jobs.retry_base_ms > c->jobs.retry_max_ms ||
        c->jobs.retry_max_ms > 60000)
        return cj_error(e, BC_INVALID_INPUT, "CALCULATION_WORKER_CONFIGURATION");
    return BC_OK;
}
static int backoff(const BcWorkerConfig *c, const BcClaimedJob *j) {
    uint64_t upper = c->jobs.retry_base_ms;
    for (int64_t i = 1; i < j->generation && upper < c->jobs.retry_max_ms; i++)
        upper *= 2;
    if (upper > c->jobs.retry_max_ms)
        upper = c->jobs.retry_max_ms;
    unsigned random = 0;
    if (RAND_bytes((unsigned char *)&random, sizeof(random)) != 1)
        return (int)c->jobs.retry_base_ms;
    return upper ? (int)(random % (unsigned)(upper + 1)) : 0;
}
static void failure(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *j, BcStatus status,
                    const BcError *original) {
    bool retry = status == BC_OUT_OF_MEMORY || status == BC_STORAGE_FAILURE ||
                 (status == BC_CONFLICT && !strcmp(original->code, "DB_RETRY_TRANSACTION")) ||
                 (status == BC_CANCELLED && c->stop && atomic_load(c->stop));
    const char *type = retry                                             ? "transient"
                       : !strcmp(original->code, "SOURCE_ACCESS_DENIED") ? "access"
                       : status == BC_RESOURCE_LIMIT                     ? "limit"
                                                                         : "permanent";
    BcError ignored = {0};
    if (cj_actor_begin(s, j, &ignored) == BC_OK) {
        if (bc_store_job_fail(s, j, original->code[0] ? original->code : "CALCULATION_FAILED", type, retry,
                              backoff(c, j), &ignored) == BC_OK)
            (void)bc_store_commit(s, &ignored);
        else
            bc_store_rollback(s);
    }
}
static BcStatus load(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *j, BcSchemaRegistry *schemas,BcJson *payload,
                     BcArtifact *artifact, BcError *e) {
    BcStatus status = bc_json_parse(s->allocator, j->payload.data, j->payload.len, NULL, payload, e);
    yyjson_val *v = yyjson_doc_get_root(payload->doc), *m = yyjson_obj_get(v, "metadata");
    if (status == BC_OK &&
        (!yyjson_is_obj(v) || yyjson_obj_size(v) != 5 ||
         strcmp(cj_text(v, "bundle_version"), !strcmp(j->kind, "whole_life_calculation")
                                                  ? "whole-life-calculation-job-v1"
                                                  : "calculation-job-v1") ||
         strcmp(cj_text(m, "job_id"), j->id) || strcmp(cj_text(m, "created_by"), j->subject) ||
         !cj_id(cj_text(m, "snapshot_id")) || !cj_id(cj_text(m, "assessment_id")) ||
         !cj_id(cj_text(m, "assessment_revision_id"))))
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_JOB_PAYLOAD");
    if (status == BC_OK)
        status = cj_actor_begin(s, j, e);
    if (status == BC_OK)
        status = bc_store_job_fence(s, j, e);
    if (status == BC_OK)
        status = cj_sources_acl(s, j->project, j->id, e);
    if (status == BC_OK)
        status = cj_reviews_current(s, j->project, j->id, e);
    if (status == BC_OK)
        status = cj_sources_verify(s, c->jobs.artifacts, j->project, j->id, e);
    if(status==BC_OK)status=cj_epd_current(s,schemas,c->jobs.artifacts,j->project,v,NULL,e);
    const char *p[] = {j->workspace, j->project, j->id};
    PGresult *r = NULL;
    if (status == BC_OK)
        status = cj_sql(
            s,
            "SELECT "
            "input_sha256,input_length::text,snapshot_id::text,assessment_id::text,assessment_"
            "revision_id::text,input_hash FROM carbon.calculation_job_inputs WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND job_id=$3::uuid",
            3, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_INPUT_NOT_FOUND");
    if (status == BC_OK) {
        (void)snprintf(artifact->sha256, sizeof(artifact->sha256), "%s", PQgetvalue(r, 0, 0));
        artifact->byte_length = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
        if (strcmp(artifact->sha256, cj_text(v, "input_sha256")) ||
            strcmp(PQgetvalue(r, 0, 2), cj_text(m, "snapshot_id")) ||
            strcmp(PQgetvalue(r, 0, 3), cj_text(m, "assessment_id")) ||
            strcmp(PQgetvalue(r, 0, 4), cj_text(m, "assessment_revision_id")) ||
            artifact->byte_length > BC_CALCULATION_JOB_ARTIFACT_BYTES)
            status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_PAYLOAD_BINDING");
        if (status == BC_OK && !strcmp(j->kind, "whole_life_calculation") &&
            strcmp(PQgetvalue(r, 0, 5),
                   cj_text(yyjson_obj_get(yyjson_obj_get(v, "request"), "input_bundle_ref"), "input_hash")))
            status = cj_error(e, BC_INVALID_INPUT, "EXT_CALCULATION_INPUT_BINDING");
    }
    PQclear(r);
    if (status == BC_OK)
        status = bc_store_job_progress(s, j, "loading", 0, 0, e);
    if (status == BC_OK)
        status = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    (void)c;
    return status;
}
BcStatus bc_calculation_worker_once_for(const BcWorkerConfig *config, const char *namespace_name,
                                        bool *worked, BcError *e) {
    bool whole_life = namespace_name && !strcmp(namespace_name, "whole_life_inputs_0_3");
    if (!namespace_name || (!whole_life && strcmp(namespace_name, "base")))
        return cj_error(e, BC_INVALID_INPUT, "CALCULATION_NAMESPACE_INVALID");
    const char *job_kind = whole_life ? "whole_life_calculation" : "calculation";
    BcError local = {0};
    if (!e)
        e = &local;
    if (worked)
        *worked = false;
    BcStatus status = configure(config, e);
    if (status != BC_OK || !worked)
        return status == BC_OK ? cj_error(e, BC_INVALID_INPUT, "WORKER_ARGUMENT") : status;
    if (config->stop && atomic_load(config->stop))
        return BC_OK;
    BcAllocator *a = config->allocator ? config->allocator : &bc_system_allocator;
    BcStore s = {0};
    BcClaimedJob j = {0};
    bool locked = false, found = false;
    BcJson payload = {0}, bundle = {0}, snapshot = {0};
    BcString bytes = {0};
    BcArtifact artifact = {0};
    BcSchemaRegistry *schemas = NULL;
    status = bc_store_open(a, config->jobs.database_connection, &s, e);
    bool available = false;
    if (status == BC_OK)
        status = bc_store_jobs_available(&s, config->jobs.workspace_id, job_kind, &available, e);
    if (status == BC_OK && available) {
        PGresult *r =
            PQexecParams(s.connection, "SELECT pg_try_advisory_lock(hashtextextended($1::text,1840911))", 1,
                         NULL, (const char *[]){config->jobs.workspace_id}, NULL, NULL, 0);
        if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
            status = cj_error(e, BC_STORAGE_FAILURE, "WORKER_LOCK_FAILED");
        else
            locked = !strcmp(PQgetvalue(r, 0, 0), "t");
        PQclear(r);
    }
    size_t reaped = 0;
    if (status == BC_OK && locked)
        status = bc_store_jobs_reap(&s, config->jobs.workspace_id, 100, &reaped, e);
    if (status == BC_OK && locked)
        status = bc_store_claim_kind(&s, config->jobs.workspace_id, job_kind, config->owner_id,
                                     (int)config->jobs.lease_seconds, &j, &found, e);
    if (status != BC_OK || !found)
        goto done;
    *worked = true;
    if (config->observe)
        config->observe(config->observe_context, BC_WORKER_CLAIMED);
    status = bc_schema_registry_create(a, &schemas, e);
    if (status == BC_OK)
        status = load(&s, config, &j, schemas,&payload, &artifact, e);
    Heartbeat h = {.config = config, .job = &j};
    atomic_init(&h.stopped, false);
    bool mutex = false, condition = false, started = false;
    pthread_t thread;
    if (status == BC_OK) {
        mutex = pthread_mutex_init(&h.mutex, NULL) == 0;
        if (!mutex)
            status = cj_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (status == BC_OK) {
        condition = pthread_cond_init(&h.wake, NULL) == 0;
        if (!condition)
            status = cj_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (status == BC_OK) {
        started = pthread_create(&thread, NULL, heartbeat, &h) == 0;
        if (!started)
            status = cj_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (status == BC_OK)
        status =
            bc_artifact_read(config->jobs.artifacts, &artifact, BC_CALCULATION_JOB_ARTIFACT_BYTES, &bytes, e);
    if (status == BC_OK)
        status = bc_calculation_private_parse(a, bytes.data, bytes.len, &bundle, e);
    bc_string_free(&bytes);
    yyjson_val *v = yyjson_doc_get_root(bundle.doc), *p = yyjson_doc_get_root(payload.doc),
               *m = yyjson_obj_get(p, "metadata");
    if (status == BC_OK &&
        (strcmp(cj_text(v, "workspace_id"), j.workspace) || strcmp(cj_text(v, "project_id"), j.project)))
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_SCOPE_MISMATCH");
    if(status==BC_OK)status=cj_actor_begin(&s,&j,e);
    /* Native source validation can span several heartbeat intervals. Keep the
     * exact ownership observation here without blocking lease renewal; take
     * the real row fence only after that work, immediately before commit. */
    if(status==BC_OK)status=bc_store_job_check(&s,&j,e);
    if(status==BC_OK)status=cj_epd_current(&s,schemas,config->jobs.artifacts,j.project,p,v,e);
    if(status==BC_OK)status=bc_declared_maintenance_sources_current(&s,schemas,config->jobs.artifacts,
        j.project,p,v,e);
    bool verified_average_v2 = false;
    if(status==BC_OK)status=cj_average_sources_current_protocol(&s,schemas,config->jobs.artifacts,
        j.project,p,v,&verified_average_v2,e);
    if(status==BC_OK)status=cj_water_sources_current(&s,schemas,config->jobs.artifacts,
        j.project,p,v,&h.stopped,e);
    BcJson operational_context = {0};
    if (status == BC_OK && whole_life)
        status = bc_operational_sources_check(&s, schemas, config->jobs.artifacts, j.project, v,
                                               &h.stopped, &operational_context, e);
    bc_json_free(&operational_context);
    BcJson pv_numeric_context={0};
    if(status==BC_OK&&whole_life)status=bc_pv_numeric_sources_check(&s,schemas,config->jobs.artifacts,j.project,v,&h.stopped,&pv_numeric_context,e);
    bc_json_free(&pv_numeric_context);
    if(status==BC_OK)status=bc_store_job_fence(&s,&j,e);
    if(status==BC_OK)status=bc_store_commit(&s,e);else bc_store_rollback(&s);
    BcCalculationMetadata metadata = {cj_text(m, "snapshot_id"),
                                      cj_text(m, "created_at"),
                                      cj_text(m, "created_by"),
                                      j.id,
                                      (uint64_t)j.generation,
                                      cj_text(m, "assessment_revision_id"),
                                      "0000000000000000000000000000000000000000000000000000000000000000"};
    BcCalculationLimits limits = bc_calculation_limits();
    /* The shared worker handles both namespaces. Only the exact selector and
     * successful native/current source gate admit the finite v2 line policy. */
    if (status == BC_OK && verified_average_v2) {
        limits.max_lines = whole_life ? 30000 : 20000;
        limits.max_reference_checks = 8000000u;
    }
    limits.cancelled = cancelled;
    limits.cancellation_context = &h;
    yyjson_val *request = yyjson_obj_get(p, "request");
    if (status == BC_OK && whole_life) {
        status = bc_schema_validate(schemas, "whole_life", "ExtendedCalculationRequest", request, e);
        yyjson_val *pin = yyjson_obj_get(request, "input_bundle_ref"),
                   *scenario = yyjson_obj_get(v, "scenario_revision"),
                   *expected = yyjson_obj_get(request, "expected_scenario_revision");
        if (status == BC_OK && (strcmp(cj_text(pin, "id"), cj_text(v, "id")) ||
                                strcmp(cj_text(pin, "input_hash"), cj_text(v, "input_hash")) ||
                                strcmp(cj_text(expected, "id"), cj_text(scenario, "id")) ||
                                strcmp(cj_text(expected, "content_hash"), cj_text(scenario, "content_hash"))))
            status = cj_error(e, BC_INVALID_INPUT, "EXT_CALCULATION_INPUT_BINDING");
        if (status == BC_OK)
            status =
                bc_calculate_whole_life_selected_ex(a, schemas, v, yyjson_obj_get(request, "report_set_ids"),
                                                    &metadata, &limits, NULL, &snapshot, e);
    } else if (status == BC_OK)
        status = bc_calculate_base_selected_ex(a, schemas, v, yyjson_obj_get(request, "report_set_ids"),
                                               &metadata, &limits, NULL, &snapshot, e);
    yyjson_val *result = yyjson_doc_get_root(snapshot.doc);
    if (status == BC_OK) {
        v = yyjson_obj_get(result, "input_bundle");
        bc_json_free(&bundle);
    }
    const char *state = cj_text(result, "state");
    yyjson_val *result_policy = whole_life ? yyjson_obj_get(v, "calculation_plan") : request;
    if (status == BC_OK &&
        ((!strcmp(state, "partial") && !yyjson_get_bool(yyjson_obj_get(result_policy, "allow_partial"))) ||
         (!strcmp(state, "conditional") &&
          !yyjson_get_bool(yyjson_obj_get(result_policy, "allow_conditional"))) ||
         !strcmp(state, "blocked")))
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_RESULT_POLICY_DENIED");
    if (status == BC_OK && cancelled(&h))
        status = cj_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (status == BC_OK && config->observe)
        config->observe(config->observe_context, BC_WORKER_PREPARED);
    if (status == BC_OK)
        status = cj_publish(&s, config, &j, schemas, p, v, result, &h.stopped, e);
    if (started) {
        pthread_mutex_lock(&h.mutex);
        h.done = true;
        pthread_cond_signal(&h.wake);
        pthread_mutex_unlock(&h.mutex);
        (void)pthread_join(thread, NULL);
    }
    if (condition)
        pthread_cond_destroy(&h.wake);
    if (mutex)
        pthread_mutex_destroy(&h.mutex);
    if (status != BC_OK) {
        BcError original = *e;
        failure(&s, config, &j, status, &original);
        *e = original;
    }
done:
    bc_string_free(&bytes);
    bc_json_free(&snapshot);
    bc_json_free(&bundle);
    bc_json_free(&payload);
    bc_schema_registry_free(schemas);
    bc_claimed_job_free(&j);
    bc_store_close(&s);
    return status;
}

BcStatus bc_calculation_worker_once(const BcWorkerConfig *config, bool *worked, BcError *error) {
    return bc_calculation_worker_once_for(config, "base", worked, error);
}
