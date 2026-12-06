#define _POSIX_C_SOURCE 200809L
#include "report_store.h"
#include <errno.h>
#include <fcntl.h>
#include <openssl/rand.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    const BcWorkerConfig *config;
    const BcClaimedJob *job;
    atomic_bool stopped;
    bool done;
    pthread_mutex_t mutex;
    pthread_cond_t wake;
} ReportHeartbeat;
static bool cancelled(void *context) {
    ReportHeartbeat *h = context;
    return atomic_load(&h->stopped) || (h->config->stop && atomic_load(h->config->stop));
}
static BcStatus actor_begin(BcStore *s, const BcClaimedJob *j, BcError *e) {
    BcActorScope actor = {j->workspace, j->issuer, j->subject};
    return bc_store_begin(s, &actor, BC_ROLE_EDITOR, e);
}
static void *heartbeat(void *context) {
    ReportHeartbeat *h = context;
    BcStore s = {0};
    BcError e = {0};
    BcStatus st = bc_store_open(&bc_system_allocator, h->config->jobs.database_connection, &s, &e);
    while (st == BC_OK) {
        pthread_mutex_lock(&h->mutex);
        struct timespec until;
        bool valid = clock_gettime(CLOCK_REALTIME, &until) == 0;
        if (valid)
            until.tv_sec += (time_t)h->config->jobs.heartbeat_seconds;
        int waited = 0;
        while (valid && !h->done && waited == 0)
            waited = pthread_cond_timedwait(&h->wake, &h->mutex, &until);
        bool done = h->done;
        pthread_mutex_unlock(&h->mutex);
        if (done)
            break;
        if (!valid || (waited && waited != ETIMEDOUT) || cancelled(h)) {
            atomic_store(&h->stopped, true);
            break;
        }
        st = actor_begin(&s, h->job, &e);
        char project[37];
        if (st == BC_OK)
            st = bc_api_report_job_access(&s, h->job->id, project, &e);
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
static BcStatus self_hash(BcAllocator *a, char hash[65], BcError *e) {
    int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    struct stat st;
    BcStatus status = BC_OK;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 1 || st.st_size > 128 * 1024 * 1024)
        status = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_PREPARATION_BUILD_UNAVAILABLE");
    char *p = status == BC_OK ? bc_alloc(a, (size_t)st.st_size) : NULL;
    if (status == BC_OK && !p)
        status = bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    size_t used = 0;
    while (status == BC_OK && used < (size_t)st.st_size) {
        ssize_t n = read(fd, p + used, (size_t)st.st_size - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            status = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_PREPARATION_BUILD_UNAVAILABLE");
            break;
        }
        used += (size_t)n;
    }
    if (status == BC_OK)
        status = bc_sha256(p, used, hash, e);
    bc_free(a, p);
    if (fd >= 0)
        (void)close(fd);
    return status;
}
static void failure(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *j, BcStatus status,
                    const BcError *original) {
    bc_store_rollback(s);
    bool retry =
        status == BC_OUT_OF_MEMORY || status == BC_STORAGE_FAILURE || status == BC_CAPABILITY_UNAVAILABLE ||
        (status == BC_RESOURCE_LIMIT &&
         (!strcmp(original->code, "PDF_SPOOL_BUSY") || !strcmp(original->code, "PDF_SPOOL_CAPACITY"))) ||
        (status == BC_CONFLICT && !strcmp(original->code, "DB_RETRY_TRANSACTION")) ||
        (status == BC_CANCELLED && c->stop && atomic_load(c->stop));
    uint64_t upper = c->jobs.retry_base_ms;
    for (int64_t i = 1; i < j->generation && upper < c->jobs.retry_max_ms; i++)
        upper *= 2;
    if (upper > c->jobs.retry_max_ms)
        upper = c->jobs.retry_max_ms;
    unsigned random = 0;
    if (RAND_bytes((unsigned char *)&random, sizeof(random)) != 1)
        random = 0;
    int delay = upper ? (int)(random % (unsigned)(upper + 1)) : 0;
    BcError ignored = {0};
    if (actor_begin(s, j, &ignored) == BC_OK) {
        if (bc_store_job_fail(s, j, original->code[0] ? original->code : "REPORT_FAILED",
                              retry                                             ? "transient"
                              : !strcmp(original->code, "SOURCE_ACCESS_DENIED") ? "access"
                                                                                : "permanent",
                              retry, delay, &ignored) == BC_OK)
            (void)bc_store_commit(s, &ignored);
        else
            bc_store_rollback(s);
    }
}
static BcStatus load(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *j, BcJson *request,
                     BcJson *metadata, BcJson *snapshot, BcJson *source_metadata, RwCustody *custody,
                     BcSchemaRegistry *schemas, BcError *e) {
    BcStatus st = actor_begin(s, j, e);
    if (st == BC_OK)
        st = bc_store_job_check(s, j, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = rw_job_row(s, j->id, &r, e);
    if (st == BC_OK && strcmp(PQgetvalue(r, 0, 0), j->project))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_SCOPE_INTEGRITY");
    if (st == BC_OK)
        st = bc_api_bytea_json(r, 0, 4, request, e);
    if (st == BC_OK)
        st = bc_api_bytea_json(r, 0, 5, metadata, e);
    yyjson_val *m = yyjson_doc_get_root(metadata->doc);
    BcJson payload = {0};
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, j->payload.data, j->payload.len, NULL, &payload, e);
    if (st == BC_OK &&
        (!bc_json_equal(m, yyjson_doc_get_root(payload.doc)) || yyjson_obj_size(m) != 10 ||
         strcmp(rw_text(m, "schema"), "report-job-v1") || strcmp(rw_text(m, "job_id"), j->id) ||
         strcmp(rw_text(m, "report_id"), PQgetvalue(r, 0, 3)) ||
         strcmp(rw_text(m, "snapshot_id"), PQgetvalue(r, 0, 1)) ||
         strcmp(rw_text(m, "result_hash"), PQgetvalue(r, 0, 2)) ||
         strcmp(rw_text(m, "snapshot_artifact_hash"), PQgetvalue(r, 0, 7)) ||
         strcmp(rw_text(m, "namespace"), PQgetvalue(r, 0, 6)) ||
         strcmp(rw_text(m, "created_by"), j->subject) ||
         !bc_report_origin_valid(rw_text(m, "public_base_url"))))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_JOB_BINDING");
    int fd = -1;
    uint64_t size = 0;
    char result[65], project[37];
    if (st == BC_OK)
        st = bc_calculation_snapshot_open(s, c->jobs.artifacts, rw_text(m, "snapshot_id"), &fd, &size, result,
                                          project, e);
    if (st == BC_OK && (strcmp(result, rw_text(m, "result_hash")) || strcmp(project, j->project) || !size ||
                        size > BC_CALCULATION_JOB_ARTIFACT_BYTES))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_SNAPSHOT_INTEGRITY");
    if (st == BC_OK)
        st = rw_source_files(s, c->jobs.artifacts, rw_text(m, "snapshot_id"), e);
    PGresult *source_rows = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "SELECT "
            "coalesce(jsonb_agg(jsonb_build_object('artifact_id',a.id::text,'content_hash',a.sha256,'media_"
            "type',a.media_type,'redistribution',a.redistribution) ORDER BY a.id),'[]'::jsonb)::text FROM "
            "carbon.calculation_snapshots c JOIN carbon.calculation_job_sources x "
            "ON(x.workspace_id,x.project_id,x.job_id)=(c.workspace_id,c.project_id,c.job_id) JOIN "
            "carbon.artifacts a "
            "ON(a.workspace_id,a.project_id,a.id,a.sha256)=(x.workspace_id,x.project_id,x.artifact_id,x."
            "sha256) WHERE c.workspace_id=$1::uuid AND c.snapshot_id=$2::uuid",
            2, (const char *[]){j->workspace, rw_text(m, "snapshot_id")}, &source_rows, e);
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, PQgetvalue(source_rows, 0, 0),
                           (size_t)PQgetlength(source_rows, 0, 0), NULL, source_metadata, e);
    PQclear(source_rows);
    if (st == BC_OK)
        st = bc_store_job_fence(s, j, e);
    if (st == BC_OK)
        st = bc_store_job_progress(s, j, "loading", 0, 0, e);
    if (st == BC_OK)
        st = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    void *map = MAP_FAILED;
    if (st == BC_OK) {
        map = mmap(NULL, (size_t)size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map == MAP_FAILED)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_SNAPSHOT_READ");
    }
    if (st == BC_OK)
        st = bc_calculation_private_parse(s->allocator, map, (size_t)size, snapshot, e);
    if (map != MAP_FAILED)
        (void)munmap(map, (size_t)size);
    if (fd >= 0)
        (void)close(fd);
    yyjson_val *v = yyjson_doc_get_root(snapshot->doc);
    if (st == BC_OK && (strcmp(rw_text(v, "id"), rw_text(m, "snapshot_id")) ||
                        strcmp(rw_text(v, "result_hash"), rw_text(m, "result_hash")) ||
                        strcmp(rw_text(v, "workspace_id"), j->workspace)))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_SNAPSHOT_INTEGRITY");
    PQclear(r);
    bc_json_free(&payload);
    if (st == BC_OK) st = actor_begin(s,j,e);
    if (st == BC_OK) st = bc_store_job_check(s,j,e);
    if (st == BC_OK) st = rw_custody_prepare(s,schemas,c->jobs.artifacts,j->project,v,rw_text(m,"snapshot_artifact_hash"),yyjson_doc_get_root(request->doc),custody,e);
    if (st == BC_OK) st = bc_store_job_fence(s,j,e);
    if (st == BC_OK) st = bc_store_commit(s,e); else bc_store_rollback(s);
    return st;
}
static BcStatus generated_state(BcStore *s, BcSchemaRegistry *schemas, yyjson_val *m, yyjson_val *request,
                                RwReportOutput *outputs, size_t count, BcJson *state, BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *array = d ? yyjson_mut_arr(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, root);
    bool ok = root && array && bc_api_put_string(d, root, "id", rw_text(m, "report_id")) &&
              bc_api_put_string(d, root, "workspace_id", s->workspace) &&
              bc_api_copy_member(d, root, "created_at", m) && bc_api_copy_member(d, root, "created_by", m) &&
              bc_api_copy_member(d, root, "snapshot_id", m) &&
              bc_api_put_string(d, root, "snapshot_result_hash", rw_text(m, "result_hash")) &&
              bc_api_copy_member(d, root, "purpose", request) &&
              bc_api_copy_member(d, root, "template_revision", request) &&
              bc_api_put_string(d, root, "status", "generated") &&
              yyjson_mut_obj_add_uint(d, root, "state_version", 1) &&
              yyjson_mut_obj_add_null(d, root, "approved_assessment_revision") &&
              yyjson_mut_obj_add_val(d, root, "artifacts", array);
    for (size_t i = 0; ok && i < count; i++) {
        yyjson_mut_val *v = yyjson_mut_obj(d);
        char url[400];
        int n = snprintf(url, sizeof(url), "%s/api/v1/artifacts/%s/content", rw_text(m, "public_base_url"),
                         outputs[i].id);
        ok = n > 0 && (size_t)n < sizeof(url) && v && bc_api_put_string(d, v, "artifact_id", outputs[i].id) &&
             bc_api_put_string(d, v, "format", outputs[i].format) &&
             bc_api_put_string(d, v, "artifact_hash", outputs[i].artifact.sha256) &&
             bc_api_put_string(d, v, "download_url", url) && yyjson_mut_arr_append(array, v);
    }
    BcStatus st =
        ok ? rw_seal_state(s->allocator, d, state, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "PublishedReport", yyjson_doc_get_root(state->doc), e);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus publication_manifest(BcStore *s, yyjson_val *m, const BcReportPrepared *prepared,
                                     const BcPdfResult *pdf, RwReportOutput *outputs, size_t count,
                                     yyjson_val *custody_descriptor, bool captured_v2,
                                     BcJson *manifest, BcError *e) {
    BcJson preparation = {0};
    BcStatus st = rw_manifest_parse(s->allocator, prepared->manifest_json.data,
                                    prepared->manifest_json.len, captured_v2, &preparation, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *r = d ? yyjson_mut_obj(d) : NULL, *array = d ? yyjson_mut_arr(d) : NULL,
                   *renderer = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, r);
    bool ok = r && array && renderer && bc_api_put_string(d, r, "schema", "report-publication-v1") &&
              bc_api_put_string(d, r, "status", "generated") && bc_api_copy_member(d, r, "report_id", m) &&
              bc_api_copy_member(d, r, "snapshot_id", m) && bc_api_copy_member(d, r, "result_hash", m) &&
              bc_api_copy_member(d, r, "snapshot_artifact_hash", m) &&
              bc_api_put_string(d, r, "preparation_manifest_sha256", prepared->manifest_hash) &&
              bc_api_put_string(d, r, "html_sha256", prepared->html_hash) &&
              yyjson_mut_obj_add_val(d, r, "preparation",
                                     yyjson_val_mut_copy(d, yyjson_doc_get_root(preparation.doc))) &&
              yyjson_mut_obj_add_bool(d, r, "portable_replay_complete", prepared->portable_replay_complete) &&
              bc_api_put_string(d, r, "source_attachments", "not_included_in_individual_exports") &&
              yyjson_mut_obj_add_val(d,r,"approval_custody_artifact",yyjson_val_mut_copy(d,custody_descriptor)) &&
              yyjson_mut_obj_add_val(d, r, "artifacts", array);
    if (prepared->pdf_requested)
        ok = ok && bc_api_put_string(d, renderer, "status", "rendered") &&
             bc_api_put_string(d, renderer, "binary_sha256", pdf->renderer_binary_sha256) &&
             bc_api_put_string(d, renderer, "chromium_version", pdf->chromium_version) &&
             bc_api_put_string(d, renderer, "html_sha256", pdf->html_sha256) &&
             bc_api_put_string(d, renderer, "pdf_sha256", pdf->pdf_sha256);
    else
        ok = ok && bc_api_put_string(d, renderer, "status", "not_requested");
    ok = ok && yyjson_mut_obj_add_val(d, r, "pdf_renderer", renderer);
    for (size_t i = 0; ok && i < count; i++) {
        yyjson_mut_val *v = yyjson_mut_obj(d);
        ok = v && bc_api_put_string(d, v, "artifact_id", outputs[i].id) &&
             bc_api_put_string(d, v, "format", outputs[i].format) &&
             bc_api_put_string(d, v, "sha256", outputs[i].artifact.sha256) &&
             yyjson_mut_obj_add_uint(d, v, "byte_length", outputs[i].artifact.byte_length) &&
             yyjson_mut_arr_append(array, v);
    }
    if (st == BC_OK)
        st = ok ? rw_manifest_freeze(s->allocator, d, captured_v2, manifest, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    yyjson_mut_doc_free(d);
    bc_json_free(&preparation);
    return st;
}
static BcStatus custody_descriptor(BcStore *s,BcSchemaRegistry *schemas,yyjson_val *m,const RwCustody *custody,
                                   const char *id,const BcArtifact *artifact,BcJson *out,BcError *e) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL,*pin=d?yyjson_mut_obj(d):NULL;
    if(d)yyjson_mut_doc_set_root(d,v);
    char url[400];int n=snprintf(url,sizeof(url),"%s/api/v1/artifacts/%s/content",rw_text(m,"public_base_url"),id);
    bool ok=v&&pin&&n>0&&(size_t)n<sizeof(url)&&bc_api_put_string(d,v,"artifact_id",id)&&
        bc_api_put_string(d,v,"sha256",artifact->sha256)&&yyjson_mut_obj_add_uint(d,v,"byte_length",artifact->byte_length)&&
        bc_api_put_string(d,v,"media_type",RW_CUSTODY_MEDIA)&&bc_api_put_string(d,pin,"id",rw_text(yyjson_doc_get_root(custody->document.doc),"id"))&&
        bc_api_put_string(d,pin,"content_hash",custody->document_hash)&&yyjson_mut_obj_add_val(d,v,"document_revision",pin)&&
        bc_api_put_string(d,v,"export_hash",custody->export_hash)&&yyjson_mut_obj_add_bool(d,v,"complete_captured_records",custody->complete)&&
        bc_api_put_string(d,v,"receipt_disclosure",custody->disclose_records?"exact_record":"reference_only")&&
        bc_api_put_string(d,v,"download_url",url);
    BcStatus st=ok?rw_freeze(s->allocator,d,65536,out,e):bc_api_error(e,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    if(st==BC_OK)st=bc_schema_validate(schemas,"export_rt","ArtifactRef",yyjson_doc_get_root(out->doc),e);
    yyjson_mut_doc_free(d);return st;
}
static BcStatus publish(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *j, BcSchemaRegistry *schemas,
                        yyjson_val *request, yyjson_val *m, yyjson_val *snapshot,const RwCustody *custody,const BcReportPrepared *prepared,
                        const BcPdfResult *pdf, ReportHeartbeat *h, BcError *e) {
    RwReportOutput outputs[3] = {0};
    size_t count = 0;
    if (prepared->pdf_requested)
        outputs[count++] = (RwReportOutput){
            .format = "pdf", .media = "application/pdf", .bytes = {pdf->pdf.data, pdf->pdf.len}};
    if (prepared->csv.data)
        outputs[count++] = (RwReportOutput){
            .format = "csv", .media = "text/csv", .bytes = {prepared->csv.data, prepared->csv.len}};
    if (prepared->portable_json.data)
        outputs[count++] =
            (RwReportOutput){.format = "portable_json",
                             .media = "application/json",
                             .bytes = {prepared->portable_json.data, prepared->portable_json.len}};
    BcStatus st = count ? BC_OK : bc_api_error(e, BC_INTERNAL_ERROR, "REPORT_OUTPUTS_EMPTY");
    char custody_id[37]={0};BcArtifact custody_artifact={0};BcJson custody_ref={0};
    if(st==BC_OK)st=bc_api_new_id(custody_id,e);
    if(st==BC_OK)st=bc_artifact_put(c->jobs.artifacts,custody->export_bytes.data,custody->export_bytes.len,&custody_artifact,e);
    if(st==BC_OK)st=custody_descriptor(s,schemas,m,custody,custody_id,&custody_artifact,&custody_ref,e);
    for (size_t i = 0; st == BC_OK && i < count; i++) {
        if (cancelled(h)) {
            st = bc_api_error(e, BC_CANCELLED, "WORKER_STOPPED");
            break;
        }
        st = bc_api_new_id(outputs[i].id, e);
        if (st == BC_OK)
            st = bc_artifact_put(c->jobs.artifacts, outputs[i].bytes.data, outputs[i].bytes.len,
                                 &outputs[i].artifact, e);
    }
    BcJson manifest = {0}, state = {0}, index = {0};
    BcString manifest_bytes = {0}, state_bytes = {0}, index_bytes = {0}, result_bytes = {0};
    BcArtifact manifest_artifact = {0};
    BcArtifact bundle_artifact = {0};
    char bundle_unavailable[64] = {0};
    const bool captured_v2 = custody->average_v2_capture.doc != NULL;
    if (st == BC_OK)
        st = publication_manifest(s, m, prepared, pdf, outputs, count,
                                  yyjson_doc_get_root(custody_ref.doc), captured_v2, &manifest, e);
    if (st == BC_OK)
        st = rw_bytes(s->allocator, yyjson_doc_get_root(manifest.doc),
                       rw_manifest_json_limits(captured_v2).max_bytes, &manifest_bytes, e);
    if (st == BC_OK)
        st = bc_artifact_put(c->jobs.artifacts, manifest_bytes.data, manifest_bytes.len, &manifest_artifact,
                             e);
    if (st == BC_OK) {
        st = rw_bundle_prepare(s, c, j, m, prepared, (BcStringView){manifest_bytes.data, manifest_bytes.len},
                               outputs, count, custody,custody_id,&custody_artifact,cancelled, h, &bundle_artifact, e);
        if (st == BC_RESOURCE_LIMIT && !strcmp(e->code, "REPORT_BUNDLE_LIMIT")) {
            (void)snprintf(bundle_unavailable, sizeof(bundle_unavailable), "%s", e->code);
            memset(e, 0, sizeof(*e));
            st = BC_OK;
        }
    }
    if (st == BC_OK && c->observe)
        c->observe(c->observe_context, BC_WORKER_ARTIFACT_DURABLE);
    if (st == BC_OK && c->observe)
        c->observe(c->observe_context, BC_WORKER_BEFORE_COMMIT);
    if (st == BC_OK && cancelled(h))
        st = bc_api_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (st == BC_OK)
        st = actor_begin(s, j, e);
    if (st == BC_OK)
        st = rw_lock_project(s, j->project, e);
    if (st == BC_OK)
        st = bc_store_job_check(s, j, e);
    char project[37];
    if (st == BC_OK)
        st = bc_api_report_job_access(s, j->id, project, e);
    if (st == BC_OK)
        st = rw_source_files(s, c->jobs.artifacts, rw_text(m, "snapshot_id"), e);
    if (st == BC_OK)
        st = generated_state(s, schemas, m, request, outputs, count, &state, e);
    if (st == BC_OK)
        st = rw_bytes(s->allocator, yyjson_doc_get_root(state.doc), RW_STATE_BYTES, &state_bytes, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *r = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, r);
    bool ok = r && bc_api_put_string(d, r, "id", rw_text(m, "report_id")) &&
              bc_api_put_string(d, r, "workspace_id", j->workspace) &&
              bc_api_put_string(d, r, "project_id", j->project) && bc_api_copy_member(d, r, "job_id", m) &&
              bc_api_copy_member(d, r, "snapshot_id", m) && bc_api_copy_member(d, r, "result_hash", m) &&
              bc_api_put_string(d, r, "manifest_sha256", manifest_artifact.sha256) &&
              yyjson_mut_obj_add_val(d,r,"approval_custody_artifact",yyjson_val_mut_copy(d,yyjson_doc_get_root(custody_ref.doc))) &&
              yyjson_mut_obj_add_uint(d, r, "manifest_length", manifest_artifact.byte_length);
    char index_hash[65];
    if (st == BC_OK)
        st = ok ? rw_freeze(s->allocator, d, 65536, &index, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(index.doc), "record",
                                 index_hash, e);
    if (st == BC_OK && !bc_api_put_string(d, r, "content_hash", index_hash))
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    bc_json_free(&index);
    if (st == BC_OK)
        st = rw_freeze(s->allocator, d, 65536, &index, e);
    if (st == BC_OK)
        st = rw_bytes(s->allocator, yyjson_doc_get_root(index.doc), 65536, &index_bytes, e);
    BcRecordRef ref = {"base", "ReportPublicationIndex", rw_text(m, "report_id"), index_hash, "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, j->project, &ref, (BcStringView){index_bytes.data, index_bytes.len}, e);
    if(st==BC_OK)st=rw_custody_publish(s,schemas,c->jobs.artifacts,j->project,snapshot,rw_text(m,"snapshot_artifact_hash"),request,custody,&ref,custody_id,&custody_artifact,e);
    char manifest_length[32], bundle_length[32];
    (void)snprintf(bundle_length, sizeof(bundle_length), "%llu",
                   (unsigned long long)bundle_artifact.byte_length);
    (void)snprintf(manifest_length, sizeof(manifest_length), "%llu",
                   (unsigned long long)manifest_artifact.byte_length);
    const char *p[] = {j->workspace,
                       j->project,
                       ref.id,
                       j->id,
                       rw_text(m, "snapshot_id"),
                       rw_text(m, "result_hash"),
                       rw_text(yyjson_doc_get_root(state.doc), "state_hash"),
                       state_bytes.data,
                       rw_text(m, "created_at"),
                       manifest_artifact.sha256,
                       manifest_length,
                       bundle_artifact.sha256[0] ? bundle_artifact.sha256 : NULL,
                       bundle_artifact.sha256[0] ? bundle_length : NULL,
                       bundle_unavailable[0] ? bundle_unavailable : NULL};
    PGresult *row = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
                             "INSERT INTO "
                             "carbon.report_states(workspace_id,project_id,id,job_id,snapshot_id,result_hash,"
                             "state_hash,state_version,raw,created_at,manifest_sha256,manifest_length,bundle_"
                             "sha256,bundle_length,bundle_unavailable_code) "
                             "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6,$7,1,convert_to($8::"
                             "text,'UTF8'),$9::timestamptz,$10,$11::bigint,$12,$13::bigint,$14) RETURNING id",
                             14, p, &row, e);
    PQclear(row);
    row = NULL;
    for (size_t i = 0; st == BC_OK && i < count; i++) {
        char length[32];
        (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)outputs[i].artifact.byte_length);
        const char *a[] = {j->workspace,  j->project,        ref.id,
                           outputs[i].id, outputs[i].format, outputs[i].artifact.sha256,
                           length,        outputs[i].media};
        const char *descriptor[] = {
            j->workspace, j->project,      ref.id, outputs[i].id, outputs[i].artifact.sha256,
            length,       outputs[i].media};
        st = bc_api_db_query(s,
                             "INSERT INTO "
                             "carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,"
                             "visibility,redistribution,parent_namespace,parent_kind,parent_id) "
                             "VALUES($1::uuid,$2::uuid,$4::uuid,$5,$6::bigint,$7,'workspace_members','"
                             "reference_only','base','ReportPublicationIndex',$3::uuid) RETURNING id",
                             7, descriptor, &row, e);
        PQclear(row);
        row = NULL;
        if (st == BC_OK)
            st = bc_api_db_query(
                s,
                "INSERT INTO "
                "carbon.report_artifacts(workspace_id,project_id,report_id,artifact_id,format,sha256,byte_"
                "length) VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,$6,$7::bigint) RETURNING artifact_id",
                7, a, &row, e);
        PQclear(row);
        row = NULL;
    }
    if (st == BC_OK)
        st = rw_history(s, j->project, ref.id, yyjson_doc_get_root(state.doc), "generated", NULL, e);
    if (st == BC_OK)
        st = rw_event(s, j->project, ref.id, rw_text(yyjson_doc_get_root(state.doc), "state_hash"),
                      state_bytes.data, "generated", e);
    yyjson_mut_doc_free(d);
    d = yyjson_mut_doc_new(NULL);
    r = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, r);
    ok = r && bc_api_put_string(d, r, "resource_type", "report") &&
         bc_api_put_string(d, r, "resource_id", ref.id) &&
         bc_api_put_string(d, r, "content_hash", rw_text(yyjson_doc_get_root(state.doc), "state_hash"));
    BcJson result = {0};
    if (st == BC_OK)
        st = ok ? rw_freeze(s->allocator, d, 65536, &result, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    if (st == BC_OK)
        st = rw_bytes(s->allocator, yyjson_doc_get_root(result.doc), 65536, &result_bytes, e);
    if (st == BC_OK && cancelled(h))
        st = bc_api_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (st == BC_OK)
        st = bc_store_job_fence(s, j, e);
    if (st == BC_OK)
        st = bc_store_job_progress(s, j, "published", (int64_t)count, (int64_t)count, e);
    if (st == BC_OK)
        st = bc_store_job_finish(s, j, (BcStringView){result_bytes.data, result_bytes.len}, e);
    if (st == BC_OK)
        st = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    if (st == BC_OK && c->observe)
        c->observe(c->observe_context, BC_WORKER_COMMITTED);
    yyjson_mut_doc_free(d);
    bc_json_free(&result);
    bc_json_free(&index);
    bc_json_free(&manifest);
    bc_json_free(&state);
    bc_string_free(&result_bytes);
    bc_string_free(&index_bytes);
    bc_string_free(&manifest_bytes);
    bc_string_free(&state_bytes);
    bc_json_free(&custody_ref);
    return st;
}
BcStatus bc_api_report_worker_once(const BcWorkerConfig *config, bool *worked, BcError *e) {
    BcError local = {0};
    if (!e)
        e = &local;
    if (worked)
        *worked = false;
    if (!config || !worked || !config->jobs.database_connection ||
        !bc_api_identifier(config->jobs.workspace_id) || !config->jobs.artifacts ||
        !bc_api_identifier(config->owner_id) || config->jobs.lease_seconds < 3 ||
        config->jobs.lease_seconds > 3600 || config->jobs.heartbeat_seconds < 1 ||
        config->jobs.heartbeat_seconds > 60 ||
        config->jobs.heartbeat_seconds > config->jobs.lease_seconds / 3 || config->jobs.max_attempts < 1 ||
        config->jobs.max_attempts > 20 || config->jobs.retry_base_ms > config->jobs.retry_max_ms ||
        config->jobs.retry_max_ms > 60000)
        return bc_api_error(e, BC_INVALID_INPUT, "REPORT_WORKER_CONFIGURATION");
    if (config->stop && atomic_load(config->stop))
        return BC_OK;
    BcAllocator *a = config->allocator ? config->allocator : &bc_system_allocator;
    BcStore s = {0};
    BcClaimedJob job = {0};
    bool available = false, locked = false, found = false;
    BcJson request = {0}, metadata = {0}, snapshot = {0}, source_metadata = {0};
    BcReportPrepared prepared = {0};
    RwCustody custody={0};
    BcPdfResult pdf = {0};
    BcSchemaRegistry *schemas = NULL;
    BcStatus st = bc_store_open(a, config->jobs.database_connection, &s, e);
    if (st == BC_OK)
        st = bc_store_jobs_available(&s, config->jobs.workspace_id, "report", &available, e);
    if (st == BC_OK && available) {
        PGresult *r =
            PQexecParams(s.connection, "SELECT pg_try_advisory_lock(hashtextextended($1::text,1840911))", 1,
                         NULL, (const char *[]){config->jobs.workspace_id}, NULL, NULL, 0);
        if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "WORKER_LOCK_FAILED");
        else
            locked = !strcmp(PQgetvalue(r, 0, 0), "t");
        PQclear(r);
    }
    size_t reaped = 0;
    if (st == BC_OK && locked)
        st = bc_store_jobs_reap(&s, config->jobs.workspace_id, 100, &reaped, e);
    if (st == BC_OK && locked)
        st = bc_store_claim_kind(&s, config->jobs.workspace_id, "report", config->owner_id,
                                 (int)config->jobs.lease_seconds, &job, &found, e);
    if (st != BC_OK || !found)
        goto done;
    *worked = true;
    if (config->observe)
        config->observe(config->observe_context, BC_WORKER_CLAIMED);
    ReportHeartbeat h = {.config = config, .job = &job};
    atomic_init(&h.stopped, false);
    bool mutex = false, condition = false, started = false;
    pthread_t thread;
    st = bc_schema_registry_create(a, &schemas, e);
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
        st = load(&s, config, &job, &request, &metadata, &snapshot, &source_metadata, &custody,schemas,e);
    yyjson_val *m = yyjson_doc_get_root(metadata.doc);
    char build_hash[65];
    if (st == BC_OK)
        st = self_hash(a, build_hash, e);
    BcReportMetadata fixed = {rw_text(m, "report_id"),
                              rw_text(m, "created_at"),
                              rw_text(m, "created_by"),
                              BC_REPORT_STATIC_TEMPLATE_V1,
                              build_hash,
                              rw_text(m, "snapshot_artifact_hash")};
    BcReportLimits limits = bc_report_limits();
    limits.max_output_bytes = 256u * 1024u * 1024u;
    limits.max_total_output_bytes = 768u * 1024u * 1024u;
    limits.cancelled = cancelled;
    limits.cancellation_context = &h;
    BcReportContext report_context = {
        .source_artifacts = yyjson_doc_get_root(source_metadata.doc),
        .average_replacement_capture_v2 = yyjson_doc_get_root(custody.average_v2_capture.doc),
        .average_replacement_rows_v2 = yyjson_doc_get_root(custody.average_v2_rows.doc)};
    if (report_context.average_replacement_capture_v2)
        limits.max_lines = !strcmp(rw_text(m, "namespace"), "base") ? 20000 : 30000;
    /* The private document already rechecked the exact index/capture, source
     * ACL and bytes. Select only this snapshot's captured period receipt;
     * an inherited BASE capture cannot substitute for the EXT companion. */
    yyjson_val *receipts=yyjson_obj_get(yyjson_doc_get_root(custody.document.doc),"receipts");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(receipts);i++) {
        yyjson_val *item=yyjson_arr_get(receipts,i),*record=yyjson_obj_get(item,"record");
        if(strcmp(rw_text(item,"namespace"),"base")||strcmp(rw_text(item,"kind"),"AverageReplacementSnapshotCapture")||
            strcmp(rw_text(record,"snapshot_id"),rw_text(yyjson_doc_get_root(snapshot.doc),"id")))continue;
        if(report_context.average_replacement_capture)st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_AVERAGE_CAPTURE_AMBIGUOUS");
        else report_context.average_replacement_capture=record;
    }
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(receipts);i++) {
        yyjson_val *item=yyjson_arr_get(receipts,i),*record=yyjson_obj_get(item,"record");
        if(strcmp(rw_text(item,"namespace"),"base")||strcmp(rw_text(item,"kind"),"PvNumericSnapshotCapture")||
            strcmp(rw_text(record,"snapshot_id"),rw_text(yyjson_doc_get_root(snapshot.doc),"id")))continue;
        if(report_context.pv_numeric_capture)st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_PV_CAPTURE_AMBIGUOUS");
        else report_context.pv_numeric_capture=record;
    }
    if (st == BC_OK)
        st = bc_report_prepare(
            a, schemas, !strcmp(rw_text(m, "namespace"), "base") ? BC_REPORT_BASE : BC_REPORT_WHOLE_LIFE,
            yyjson_doc_get_root(request.doc), yyjson_doc_get_root(snapshot.doc), &report_context, &fixed,
            &limits, NULL, &prepared, e);
    bc_json_free(&source_metadata);
    if (st == BC_OK && prepared.pdf_requested)
        st = bc_pdf_exchange(a, config->report_spool_root,
                             (BcStringView){prepared.html.data, prepared.html.len}, &h.stopped, &pdf, e);
    if (st == BC_OK && cancelled(&h))
        st = bc_api_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (st == BC_OK && config->observe)
        config->observe(config->observe_context, BC_WORKER_PREPARED);
    if (st == BC_OK)
        st = publish(&s, config, &job, schemas, yyjson_doc_get_root(request.doc), m, yyjson_doc_get_root(snapshot.doc), &custody,&prepared, &pdf, &h, e);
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
        failure(&s, config, &job, st, &original);
        *e = original;
    }
done:
    bc_json_free(&snapshot);
    bc_json_free(&source_metadata);
    bc_json_free(&request);
    bc_json_free(&metadata);
    bc_report_prepared_free(&prepared);
    rw_custody_free(&custody);
    bc_pdf_result_free(&pdf);
    bc_schema_registry_free(schemas);
    bc_claimed_job_free(&job);
    bc_store_close(&s);
    return st;
}
