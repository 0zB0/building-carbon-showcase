#define _POSIX_C_SOURCE 200809L
#include "whole_life_import_internal.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef struct {
    const BcWorkerConfig *config;
    const BcClaimedJob *job;
    const char *id;
    atomic_bool stopped;
    bool done;
    pthread_mutex_t mutex;
    pthread_cond_t wake;
} WliHeartbeat;
static BcStatus actor(BcStore *s, const BcClaimedJob *j, BcError *e) {
    BcActorScope scope = {j->workspace, j->issuer, j->subject};
    return bc_store_begin(s, &scope, BC_ROLE_EDITOR, e);
}
static bool stopped(const BcWorkerConfig *c, const atomic_bool *local) {
    return (c->stop && atomic_load(c->stop)) || (local && atomic_load(local));
}
static void *heartbeat(void *context) {
    WliHeartbeat *h = context;
    BcStore s = {0};
    BcError e = {0};
    BcStatus st = bc_store_open(&bc_system_allocator, h->config->jobs.database_connection, &s, &e);
    while (st == BC_OK) {
        pthread_mutex_lock(&h->mutex);
        struct timespec until;
        bool clock = clock_gettime(CLOCK_REALTIME, &until) == 0;
        if (clock)
            until.tv_sec += (time_t)h->config->jobs.heartbeat_seconds;
        int wait = 0;
        while (clock && !h->done && !wait)
            wait = pthread_cond_timedwait(&h->wake, &h->mutex, &until);
        bool done = h->done;
        pthread_mutex_unlock(&h->mutex);
        if (done)
            break;
        if (!clock || (wait && wait != ETIMEDOUT) || stopped(h->config, &h->stopped)) {
            atomic_store(&h->stopped, true);
            break;
        }
        st = actor(&s, h->job, &e);
        if (st == BC_OK)
            st = bc_whole_life_import_job_access(&s, h->job->id, &e);
        if (st == BC_OK)
            st = bc_store_heartbeat(&s, h->job, (int)h->config->jobs.lease_seconds, &e);
        if (st == BC_OK)
            st = bc_store_commit(&s, &e);
        else
            bc_store_rollback(&s);
    }
    if (st != BC_OK)
        atomic_store(&h->stopped, true);
    bc_store_close(&s);
    return NULL;
}
static BcStatus configuration(const BcWorkerConfig *c, BcError *e) {
    if (!c || !c->jobs.database_connection || !bc_api_identifier(c->jobs.workspace_id) ||
        !bc_api_identifier(c->owner_id) || !c->jobs.artifacts || c->jobs.lease_seconds < 3 ||
        c->jobs.lease_seconds > 3600 || c->jobs.heartbeat_seconds < 1 || c->jobs.heartbeat_seconds > 60 ||
        c->jobs.heartbeat_seconds > c->jobs.lease_seconds / 3 || c->jobs.max_attempts < 1 ||
        c->jobs.max_attempts > 20 || c->jobs.retry_base_ms > c->jobs.retry_max_ms ||
        c->jobs.retry_max_ms > 60000)
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_WORKER_CONFIGURATION");
    return BC_OK;
}
static void failure(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *j, BcStatus st,
                    const BcError *original) {
    bool retry = st == BC_OUT_OF_MEMORY || st == BC_STORAGE_FAILURE ||
                 (st == BC_CONFLICT && !strcmp(original->code, "DB_RETRY_TRANSACTION")) ||
                 (st == BC_CANCELLED && c->stop && atomic_load(c->stop));
    uint64_t delay = c->jobs.retry_base_ms;
    for (int64_t k = 1; k < j->generation && delay < c->jobs.retry_max_ms; k++)
        delay *= 2;
    if (delay > c->jobs.retry_max_ms)
        delay = c->jobs.retry_max_ms;
    bc_store_rollback(s);
    BcError ignored = {0};
    if (actor(s, j, &ignored) == BC_OK) {
        if (bc_store_job_fail(s, j, original->code[0] ? original->code : "EXT_IMPORT_FAILED",
                              retry                                             ? "transient"
                              : !strcmp(original->code, "SOURCE_ACCESS_DENIED") ? "access"
                              : st == BC_RESOURCE_LIMIT                         ? "limit"
                                                                                : "permanent",
                              retry, (int)delay, &ignored) == BC_OK)
            (void)bc_store_commit(s, &ignored);
        else
            bc_store_rollback(s);
    }
}
static BcStatus blocked(BcSchemaRegistry *schemas, BcJson *preview, const BcError *original, BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, yyjson_doc_get_root(preview->doc)) : NULL,
                   *issue = d ? yyjson_mut_obj(d) : NULL, *issues = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && issue && issues &&
              yyjson_mut_obj_put(v, yyjson_mut_str(d, "state"), yyjson_mut_str(d, "blocked")) &&
              bc_api_put_string(d, issue, "code",
                                original->code[0] ? original->code : "EXT_IMPORT_CANDIDATE_BLOCKED") &&
              bc_api_put_string(d, issue, "severity", "blocking") &&
              bc_api_put_string(d, issue, "path", original->path) &&
              bc_api_put_string(d, issue, "detail",
                                "Exact candidate references or current review requirements are unresolved") &&
              bc_api_put_string(d, issue, "allowed_next_action",
                                "Correct the canonical source and prepare a new import") &&
              yyjson_mut_arr_append(issues, issue) &&
              yyjson_mut_obj_put(v, yyjson_mut_str(d, "issues"), issues);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    BcJson replacement = {0};
    BcStatus st = ok ? wl_seal(d, "preview_hash", "preview", &replacement, e)
                     : bc_api_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionImportPreview",
                                yyjson_doc_get_root(replacement.doc), e);
    if (st == BC_OK) {
        bc_json_free(preview);
        *preview = replacement;
        replacement = (BcJson){0};
    }
    bc_json_free(&replacement);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus prepare(BcStore *s, BcSchemaRegistry *schemas, const BcWorkerConfig *c, const BcClaimedJob *j,
                        const char *id, WliIntent *intent, atomic_bool *stop, BcError *e) {
    BcString source = {0};
    BcJson preview = {0};
    char candidate_hash[65];
    BcStatus st =
        bc_artifact_read(c->jobs.artifacts, &intent->source, BC_WHOLE_LIFE_IMPORT_BYTES, &source, e);
    BcWholeLifeImportMetadata m = {id, intent->project, intent->source_id, intent->source.sha256,
                                   intent->expires};
    if (st == BC_OK && stopped(c, stop))
        st = bc_api_error(e, BC_CANCELLED, "EXT_IMPORT_CANCELLED");
    if (st == BC_OK)
        st = bc_whole_life_import_prepare(s->allocator, schemas, (BcStringView){source.data, source.len},
                                          yyjson_doc_get_root(intent->options.doc), &m, &preview,
                                          candidate_hash, e);
    bc_string_free(&source);
    if (st == BC_OK && c->observe)
        c->observe(c->observe_context, BC_WORKER_PREPARED);
    if (st == BC_OK)
        st = actor(s, j, e);
    if (st == BC_OK)
        st = wli_access(s, id, intent, e);
    BcJson project = {0};
    if (st == BC_OK)
        st = wl_project_lock(s, intent->project, &project, e);
    PGresult *sources = NULL;
    if (st == BC_OK) {
        BcStatus checked = wli_validate_candidate(
            s, schemas, id, intent, wl_get(yyjson_doc_get_root(preview.doc), "candidate"), &sources, e);
        if (checked != BC_OK) {
            BcError original = *e;
            bool semantic = (checked == BC_INVALID_INPUT || checked == BC_CONFLICT ||
                             checked == BC_CAPABILITY_UNAVAILABLE) &&
                            strcmp(original.code, "SOURCE_ACCESS_DENIED") &&
                            strncmp(original.code, "DB_", 3) && strcmp(original.code, "DB_RETRY_TRANSACTION");
            st = semantic ? blocked(schemas, &preview, &original, e) : checked;
        }
    }
    /* The validation SAVEPOINT has been rolled back. Release its locks before
     * filesystem work so heartbeat/cancellation use their own live connection. */
    if (st == BC_OK)
        st = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    BcString raw = {0};
    BcArtifact artifact = {0};
    if (st == BC_OK) {
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        if (d)
            yyjson_mut_doc_set_root(d, yyjson_val_mut_copy(d, yyjson_doc_get_root(preview.doc)));
        st = d ? bc_api_serialize(d, &raw, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
    }
    if (st == BC_OK && raw.len > BC_WHOLE_LIFE_PREVIEW_BYTES)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_IMPORT_PREVIEW_LIMIT");
    if (st == BC_OK && stopped(c, stop))
        st = bc_api_error(e, BC_CANCELLED, "EXT_IMPORT_CANCELLED");
    if (st == BC_OK)
        st = bc_artifact_put(c->jobs.artifacts, raw.data, raw.len, &artifact, e);
    if (st == BC_OK && c->observe)
        c->observe(c->observe_context, BC_WORKER_ARTIFACT_DURABLE);
    if (st == BC_OK && c->observe)
        c->observe(c->observe_context, BC_WORKER_BEFORE_COMMIT);
    if (st == BC_OK && stopped(c, stop))
        st = bc_api_error(e, BC_CANCELLED, "EXT_IMPORT_CANCELLED");
    if (st == BC_OK)
        st = actor(s, j, e);
    bc_json_free(&project);
    if (st == BC_OK)
        st = wl_project_lock(s, intent->project, &project, e);
    PGresult *r = NULL;
    char length[32], issues[24];
    yyjson_val *pv = yyjson_doc_get_root(preview.doc);
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)artifact.byte_length);
    (void)snprintf(issues, sizeof(issues), "%zu", yyjson_arr_size(wl_get(pv, "issues")));
    if (st == BC_OK)
        st = wli_store_sources(s, intent->project, id, sources, e);
    PQclear(sources);
    if (st == BC_OK)
        st = wli_access(s, id, intent, e);
    if (st == BC_OK)
        st = wl_sql(
            s,
            "INSERT INTO "
            "carbon.whole_life_import_prepares(workspace_id,project_id,id,preview_hash,candidate_hash,sha256,"
            "byte_length,issue_count) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5,$6,$7::bigint,$8::int)",
            8,
            (const char *[]){s->workspace, intent->project, id, wl_text(pv, "preview_hash"), candidate_hash,
                             artifact.sha256, length, issues},
            &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK && stopped(c, stop))
        st = bc_api_error(e, BC_CANCELLED, "EXT_IMPORT_CANCELLED");
    if (st == BC_OK)
        st = bc_store_job_fence(s, j, e);
    char result[240];
    int n = snprintf(
        result, sizeof(result),
        "{\"resource_type\":\"whole_life_import_preview\",\"resource_id\":\"%s\",\"content_hash\":\"%s\"}",
        id, wl_text(pv, "preview_hash"));
    if (st == BC_OK && (n < 0 || (size_t)n >= sizeof(result)))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "EXT_IMPORT_RESULT_LIMIT");
    if (st == BC_OK)
        st = wl_sql(s,
                    "WITH a AS(INSERT INTO "
                    "carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,operation,target_id,"
                    "content_hash) VALUES($1::uuid,$2::uuid,$3,$4,'whole_life_import.prepared',$5,$6)) "
                    "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
                    "VALUES($1::uuid,$2::uuid,'whole_life_import.prepared',$5::uuid,convert_to(jsonb_build_"
                    "object('id',$5::text,'preview_hash',$6::text)::text,'UTF8'))",
                    6,
                    (const char *[]){s->workspace, intent->project, s->issuer, s->subject, id,
                                     wl_text(pv, "preview_hash")},
                    &r, e);
    PQclear(r);
    if (st == BC_OK)
        st = bc_store_job_finish(s, j, (BcStringView){result, (size_t)n}, e);
    if (st == BC_OK)
        st = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    if (st == BC_OK && c->observe)
        c->observe(c->observe_context, BC_WORKER_COMMITTED);
    bc_json_free(&project);
    bc_json_free(&preview);
    bc_string_free(&raw);
    return st;
}
BcStatus bc_whole_life_import_worker_once(const BcWorkerConfig *c, bool *worked, BcError *e) {
    BcError local = {0};
    if (!e)
        e = &local;
    if (worked)
        *worked = false;
    BcStatus st = configuration(c, e);
    if (st != BC_OK || !worked)
        return st == BC_OK ? bc_api_error(e, BC_INVALID_INPUT, "WORKER_ARGUMENT") : st;
    if (stopped(c, NULL))
        return BC_OK;
    BcStore s = {0};
    BcClaimedJob j = {0};
    BcJson payload = {0};
    BcSchemaRegistry *schemas = NULL;
    WliIntent intent = {0};
    bool available = false, locked = false, found = false;
    st =
        bc_store_open(c->allocator ? c->allocator : &bc_system_allocator, c->jobs.database_connection, &s, e);
    if (st == BC_OK)
        st = bc_store_jobs_available(&s, c->jobs.workspace_id, "whole_life_import_prepare", &available, e);
    if (st == BC_OK && available) {
        PGresult *r =
            PQexecParams(s.connection, "SELECT pg_try_advisory_lock(hashtextextended($1::text,1840911))", 1,
                         NULL, (const char *[]){c->jobs.workspace_id}, NULL, NULL, 0);
        if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "WORKER_LOCK_FAILED");
        else
            locked = !strcmp(PQgetvalue(r, 0, 0), "t");
        PQclear(r);
    }
    size_t reaped = 0;
    if (st == BC_OK && locked)
        st = bc_store_jobs_reap(&s, c->jobs.workspace_id, 100, &reaped, e);
    if (st == BC_OK && locked)
        st = bc_store_claim_kind(&s, c->jobs.workspace_id, "whole_life_import_prepare", c->owner_id,
                                 (int)c->jobs.lease_seconds, &j, &found, e);
    if (st != BC_OK || !found)
        goto done;
    *worked = true;
    if (c->observe)
        c->observe(c->observe_context, BC_WORKER_CLAIMED);
    st = bc_json_parse(s.allocator, j.payload.data, j.payload.len, NULL, &payload, e);
    yyjson_val *v = yyjson_doc_get_root(payload.doc);
    const char *id = wl_text(v, "id");
    if (st == BC_OK &&
        (yyjson_obj_size(v) != 3 || strcmp(wl_text(v, "version"), "whole-life-import-prepare-v1") ||
         strcmp(wl_text(v, "job_id"), j.id) || !bc_api_identifier(id)))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_JOB_PAYLOAD");
    if (st == BC_OK)
        st = actor(&s, &j, e);
    if (st == BC_OK)
        st = bc_store_job_fence(&s, &j, e);
    if (st == BC_OK)
        st = wli_load(&s, id, &intent, e);
    if (st == BC_OK && (strcmp(intent.job, j.id) || strcmp(intent.project, j.project) || intent.expired))
        st = bc_api_error(e, BC_CONFLICT, "EXT_IMPORT_EXPIRED_OR_SCOPE");
    if (st == BC_OK)
        st = wli_access(&s, id, &intent, e);
    if (st == BC_OK)
        st = bc_store_commit(&s, e);
    else
        bc_store_rollback(&s);
    if (st == BC_OK)
        st = bc_schema_registry_create(s.allocator, &schemas, e);
    WliHeartbeat h = {.config = c, .job = &j, .id = id};
    atomic_init(&h.stopped, false);
    pthread_t thread;
    bool mutex = false, condition = false, started = false;
    if (st == BC_OK) {
        mutex = pthread_mutex_init(&h.mutex, NULL) == 0;
        if (!mutex)
            st = bc_api_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (st == BC_OK) {
        condition = pthread_cond_init(&h.wake, NULL) == 0;
        if (!condition)
            st = bc_api_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (st == BC_OK) {
        started = pthread_create(&thread, NULL, heartbeat, &h) == 0;
        if (!started)
            st = bc_api_error(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED");
    }
    if (st == BC_OK)
        st = prepare(&s, schemas, c, &j, id, &intent, &h.stopped, e);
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
    if (st != BC_OK) {
        BcError original = *e;
        failure(&s, c, &j, st, &original);
        *e = original;
    }
done:
    wli_free(&intent);
    bc_schema_registry_free(schemas);
    bc_json_free(&payload);
    bc_claimed_job_free(&j);
    bc_store_close(&s);
    return st;
}
