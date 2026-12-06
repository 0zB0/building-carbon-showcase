#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include "ifc_replacement_internal.h"
#include <errno.h>
#include <openssl/rand.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct {
    const BcWorkerConfig *config;
    const BcClaimedJob *job;
    const char *import;
    atomic_bool stopped;
    bool done;
    pthread_mutex_t mutex;
    pthread_cond_t wake;
} Heartbeat;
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
        if (!valid || (wait && wait != ETIMEDOUT) || bi_stopped(h->config, &h->stopped)) {
            atomic_store(&h->stopped, true);
            break;
        }
        status = bi_actor(&s, h->job, &e);
        if (status == BC_OK)
            status = bi_sources_acl(&s, h->job->project, h->import, &e);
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
    if (!c || !c->jobs.database_connection || !bi_id(c->jobs.workspace_id) || !c->jobs.artifacts ||
        !bi_id(c->owner_id) || c->jobs.lease_seconds < 3 || c->jobs.lease_seconds > 3600 ||
        c->jobs.heartbeat_seconds < 1 || c->jobs.heartbeat_seconds > 60 ||
        c->jobs.heartbeat_seconds > c->jobs.lease_seconds / 3 || c->jobs.max_attempts < 1 ||
        c->jobs.max_attempts > 20 || c->jobs.retry_base_ms > c->jobs.retry_max_ms ||
        c->jobs.retry_max_ms > 60000)
        return bi_error(e, BC_INVALID_INPUT, "IMPORT_WORKER_CONFIGURATION");
    return BC_OK;
}
static BcStatus claim(BcStore *s, const BcWorkerConfig *c, BcClaimedJob *j, bool *found, BcError *e) {
    /* The same heavy-job session lock is held for both selection and claim. */
    PGresult *r =
        PQexecParams(s->connection,
                     "SELECT kind FROM carbon.jobs j WHERE workspace_id=$1::uuid AND kind "
                     "IN('import_prepare','import_commit') AND attempts<max_attempts AND ((status='queued' "
                     "AND next_attempt_at<=clock_timestamp()) OR(status='running' AND "
                     "lease_until<=clock_timestamp())) AND EXISTS(SELECT 1 FROM carbon.memberships m WHERE "
                     "m.workspace_id=j.workspace_id AND m.actor_iss=j.actor_iss AND m.actor_sub=j.actor_sub "
                     "AND m.active AND 'editor'=ANY(m.roles)) ORDER BY next_attempt_at,created_at,id LIMIT 1",
                     1, NULL, (const char *[]){c->jobs.workspace_id}, NULL, NULL, 0);
    BcStatus status = BC_OK;
    char kind[20] = {0};
    if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
        status = bi_error(e, BC_STORAGE_FAILURE, "DATABASE_UNAVAILABLE");
    else if (PQntuples(r))
        (void)snprintf(kind, sizeof(kind), "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    if (status == BC_OK && kind[0])
        status = bc_store_claim_kind(s, c->jobs.workspace_id, kind, c->owner_id, (int)c->jobs.lease_seconds,
                                     j, found, e);
    return status;
}
static BcStatus load(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *j, BcJson *payload,
                     char import[37], BcError *e) {
    BcStatus status = bc_json_parse(s->allocator, j->payload.data, j->payload.len, NULL, payload, e);
    yyjson_val *v = yyjson_doc_get_root(payload->doc), *m = yyjson_obj_get(v, "metadata");
    bool prepare = !strcmp(j->kind, "import_prepare");
    bool replacement = !prepare && !strcmp(bi_text(v, "bundle_version"), "ifc-replacement-commit-v1");
    const char *id = prepare ? bi_text(m, "import_id") : bi_text(v, "import_id");
    if (status == BC_OK &&
        (!yyjson_is_obj(v) || yyjson_obj_size(v) != (prepare ? 6u : replacement ? 8u : 7u) ||
         strcmp(bi_text(v, "bundle_version"), prepare ? "base-import-prepare-v1" : replacement ? "ifc-replacement-commit-v1" : "base-import-commit-v1") ||
         strcmp(bi_text(v, "workspace_id"), j->workspace) || strcmp(bi_text(v, "project_id"), j->project) ||
         strcmp(bi_text(m, "job_id"), j->id) || !bi_id(id)))
        status = bi_error(e, BC_INVALID_INPUT, "IMPORT_JOB_PAYLOAD");
    if (status == BC_OK)
        (void)snprintf(import, 37, "%s", id);
    if (status == BC_OK)
        status = bi_actor(s, j, e);
    if (status == BC_OK)
        status = bc_store_job_fence(s, j, e);
    PGresult *r = NULL;
    const char *p[] = {j->workspace, j->project, import, j->id};
    if (status == BC_OK)
        status = bi_sql(
            s,
            prepare
                ? "SELECT "
                  "i.dataset_id::text,i.prepared_revision_id::text,i.project_revision_id::text,i.project_"
                  "hash FROM carbon.base_import_intents i WHERE i.workspace_id=$1::uuid AND "
                  "i.project_id=$2::uuid AND i.import_id=$3::uuid AND i.prepare_job_id=$4::uuid"
                : "SELECT c.accepted_revision_id::text,c.project_revision_id::text,to_char(c.committed_at AT "
                  "TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') FROM carbon.base_import_commits c WHERE "
                  "c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.import_id=$3::uuid AND "
                  "c.job_id=$4::uuid",
            4, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_INVALID_INPUT, "IMPORT_JOB_BINDING_MISSING");
    if (status == BC_OK && prepare) {
        yyjson_val *pin = yyjson_obj_get(v, "project_revision");
        if (strcmp(PQgetvalue(r, 0, 0), bi_text(m, "dataset_id")) ||
            strcmp(PQgetvalue(r, 0, 1), bi_text(m, "prepared_revision_id")) ||
            strcmp(PQgetvalue(r, 0, 2), bi_text(pin, "id")) ||
            strcmp(PQgetvalue(r, 0, 3), bi_text(pin, "content_hash")) ||
            strcmp(bi_text(m, "created_by"), j->subject))
            status = bi_error(e, BC_INVALID_INPUT, "IMPORT_JOB_BINDING_MISMATCH");
    }
    if (status == BC_OK && !prepare &&
        (strcmp(PQgetvalue(r, 0, 0), bi_text(m, "accepted_revision_id")) ||
         strcmp(PQgetvalue(r, 0, 1), bi_text(m, "project_revision_id")) ||
         strcmp(PQgetvalue(r, 0, 2), bi_text(m, "committed_at"))))
        status = bi_error(e, BC_INVALID_INPUT, "IMPORT_JOB_BINDING_MISMATCH");
    PQclear(r);
    if (status == BC_OK)
        status = bi_sources_verify(s, c->jobs.artifacts, j->project, import, e);
    if (status == BC_OK)
        status = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    return status;
}
static int backoff(const BcWorkerConfig *c, const BcClaimedJob *j) {
    uint64_t max = c->jobs.retry_base_ms;
    for (int64_t i = 1; i < j->generation && max < c->jobs.retry_max_ms; i++)
        max *= 2;
    if (max > c->jobs.retry_max_ms)
        max = c->jobs.retry_max_ms;
    unsigned random = 0;
    if (RAND_bytes((unsigned char *)&random, sizeof(random)) != 1)
        return (int)c->jobs.retry_base_ms;
    return max ? (int)(random % (unsigned)(max + 1)) : 0;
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
    bc_store_rollback(s);
    if (bi_actor(s, j, &ignored) == BC_OK) {
        if (bc_store_job_fail(s, j, original->code[0] ? original->code : "IMPORT_FAILED", type, retry,
                              backoff(c, j), &ignored) == BC_OK)
            (void)bc_store_commit(s, &ignored);
        else
            bc_store_rollback(s);
    }
}
BcStatus bc_base_import_worker_once(const BcWorkerConfig *c, bool *worked, BcError *e) {
    BcError local = {0};
    if (!e)
        e = &local;
    if (worked)
        *worked = false;
    BcStatus status = configure(c, e);
    if (status != BC_OK || !worked)
        return status == BC_OK ? bi_error(e, BC_INVALID_INPUT, "WORKER_ARGUMENT") : status;
    if (c->stop && atomic_load(c->stop))
        return BC_OK;
    BcStore s = {0};
    BcClaimedJob j = {0};
    BcJson payload = {0};
    BcSchemaRegistry *schemas = NULL;
    bool locked = false, found = false;
    BcAllocator *a = c->allocator ? c->allocator : &bc_system_allocator;
    status = bc_store_open(a, c->jobs.database_connection, &s, e);
    bool prepare_available = false, commit_available = false;
    if (status == BC_OK)
        status = bc_store_jobs_available(&s, c->jobs.workspace_id, "import_prepare", &prepare_available, e);
    if (status == BC_OK && !prepare_available)
        status = bc_store_jobs_available(&s, c->jobs.workspace_id, "import_commit", &commit_available, e);
    if (status == BC_OK && (prepare_available || commit_available)) {
        PGresult *r =
            PQexecParams(s.connection, "SELECT pg_try_advisory_lock(hashtextextended($1::text,1840911))", 1,
                         NULL, (const char *[]){c->jobs.workspace_id}, NULL, NULL, 0);
        if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
            status = bi_error(e, BC_STORAGE_FAILURE, "WORKER_LOCK_FAILED");
        else
            locked = !strcmp(PQgetvalue(r, 0, 0), "t");
        PQclear(r);
    }
    size_t reaped = 0;
    if (status == BC_OK && locked)
        status = bc_store_jobs_reap(&s, c->jobs.workspace_id, 100, &reaped, e);
    if (status == BC_OK && locked)
        status = claim(&s, c, &j, &found, e);
    if (status != BC_OK || !found)
        goto done;
    *worked = true;
    if (c->observe)
        c->observe(c->observe_context, BC_WORKER_CLAIMED);
    status = bc_schema_registry_create(a, &schemas, e);
    char import[37] = {0};
    if (status == BC_OK)
        status = load(&s, c, &j, &payload, import, e);
    Heartbeat h = {.config = c, .job = &j, .import = import};
    atomic_init(&h.stopped, false);
    pthread_t thread;
    bool mutex = false, condition = false, started = false;
    if (status == BC_OK) {
        mutex = pthread_mutex_init(&h.mutex, NULL) == 0;
        if (!mutex)
            status = bi_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (status == BC_OK) {
        condition = pthread_cond_init(&h.wake, NULL) == 0;
        if (!condition)
            status = bi_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (status == BC_OK) {
        started = pthread_create(&thread, NULL, heartbeat, &h) == 0;
        if (!started)
            status = bi_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (status == BC_OK)
        status = !strcmp(j.kind, "import_prepare")
                     ? bi_prepare(&s, schemas, c, &j, yyjson_doc_get_root(payload.doc), &h.stopped, e)
                     : !strcmp(bi_text(yyjson_doc_get_root(payload.doc), "bundle_version"), "ifc-replacement-commit-v1")
                         ? ir_commit_worker(&s, schemas, c, &j, yyjson_doc_get_root(payload.doc), &h.stopped, e)
                         : bi_commit(&s, schemas, c, &j, yyjson_doc_get_root(payload.doc), &h.stopped, e);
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
        failure(&s, c, &j, status, &original);
        *e = original;
    }
done:
    bc_json_free(&payload);
    bc_schema_registry_free(schemas);
    bc_claimed_job_free(&j);
    bc_store_close(&s);
    return status;
}
