#define _POSIX_C_SOURCE 200809L
#include "bc/archive.h"
#include "report_store.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
static const char *extension(const char *mime) {
    return !strcmp(mime, "application/pdf")                                  ? "pdf"
           : !strcmp(mime, "application/json")                               ? "json"
           : !strcmp(mime, "text/csv")                                       ? "csv"
           : (!strcmp(mime, "application/xml") || !strcmp(mime, "text/xml")) ? "xml"
           : !strcmp(mime, "text/plain")                                     ? "txt"
                                                                             : "bin";
}
static const char *output_name(const char *format) {
    return !strcmp(format, "pdf") ? "report.pdf" : !strcmp(format, "csv") ? "ledger.csv" : "portable.json";
}
BcStatus rw_bundle_prepare(BcStore *s, const BcWorkerConfig *c, const BcClaimedJob *job, yyjson_val *metadata,
                           const BcReportPrepared *prepared, BcStringView report_manifest,
                           const RwReportOutput *outputs, size_t count, const RwCustody *custody,
                           const char *custody_id, const BcArtifact *custody_artifact, bool (*cancelled)(void *),
                           void *context, BcArtifact *out, BcError *e) {
    *out = (BcArtifact){0};
    BcActorScope actor = {job->workspace, job->issuer, job->subject};
    BcStatus st = bc_store_begin(s, &actor, BC_ROLE_EDITOR, e);
    char project[37];
    if (st == BC_OK)
        st = bc_api_report_job_access(s, job->id, project, e);
    BcJson prep = {0};
    if (st == BC_OK)
        st = rw_manifest_parse(s->allocator, prepared->manifest_json.data, prepared->manifest_json.len,
                               custody->average_v2_capture.doc != NULL, &prep, e);
    yyjson_val *plan = yyjson_obj_get(yyjson_doc_get_root(prep.doc), "source_attachment_plan");
    if (st == BC_OK && (!yyjson_is_arr(plan) || yyjson_arr_size(plan) > 20000))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "REPORT_BUNDLE_LIMIT");
    char id[37] = {0}, name[80] = {0};
    int fd = -1;
    BcZip *zip = NULL;
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK) {
        (void)snprintf(name, sizeof(name), "report-zip-%s.tmp", id);
        fd = openat(c->jobs.artifacts->staging_fd, name, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                    0600);
        if (fd < 0)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_BUNDLE_STAGING_FAILED");
        else if (unlinkat(c->jobs.artifacts->staging_fd, name, 0)) {
            (void)close(fd);
            fd = -1;
            st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_BUNDLE_STAGING_FAILED");
        }
    }
    if (st == BC_OK)
        st = custody->average_v2_capture.doc
                 ? bc_zip_create_average_v2(s->allocator, fd, cancelled, context, &zip, e)
                 : bc_zip_create(s->allocator, fd, cancelled, context, &zip, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *entries = d ? yyjson_mut_arr(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, root);
    char manifest_hash[65] = {0};
    if (st == BC_OK)
        st = bc_sha256(report_manifest.data, report_manifest.len, manifest_hash, e);
    bool ok = root && entries && bc_api_put_string(d, root, "schema", "report-bundle-v1") &&
              bc_api_put_string(d, root, "state", "complete") &&
              bc_api_copy_member(d, root, "report_id", metadata) &&
              bc_api_copy_member(d, root, "snapshot_id", metadata) &&
              bc_api_copy_member(d, root, "result_hash", metadata) &&
              bc_api_put_string(d, root, "report_manifest_sha256", manifest_hash) &&
              bc_api_put_string(
                  d, root, "source_distribution",
                  rw_text(yyjson_obj_get(yyjson_doc_get_root(prep.doc), "request"), "source_distribution")) &&
              yyjson_mut_obj_add_val(d, root, "entries", entries);
    for (size_t i = 0; st == BC_OK && i < count; i++) {
        const char *path = output_name(outputs[i].format);
        st = bc_zip_add_bytes(zip, path, outputs[i].bytes, e);
        yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
        ok = ok && v && bc_api_put_string(d, v, "path", path) &&
             bc_api_put_string(d, v, "sha256", outputs[i].artifact.sha256) &&
             yyjson_mut_obj_add_uint(d, v, "byte_length", outputs[i].artifact.byte_length) &&
             bc_api_put_string(d, v, "artifact_id", outputs[i].id) && yyjson_mut_arr_append(entries, v);
    }
    if (st == BC_OK)
        st = bc_zip_add_bytes(zip, "report-manifest.json", report_manifest, e);
    if (st == BC_OK)
        st = bc_zip_add_bytes(zip, "approval-custody.json", (BcStringView){custody->export_bytes.data,custody->export_bytes.len}, e);
    if (st == BC_OK) {
        yyjson_mut_val *v=yyjson_mut_obj(d);
        ok=ok&&v&&bc_api_put_string(d,v,"path","approval-custody.json")&&
            bc_api_put_string(d,v,"artifact_id",custody_id)&&bc_api_put_string(d,v,"sha256",custody_artifact->sha256)&&
            yyjson_mut_obj_add_uint(d,v,"byte_length",custody_artifact->byte_length)&&
            bc_api_put_string(d,v,"media_type",RW_CUSTODY_MEDIA)&&yyjson_mut_arr_append(entries,v);
    }
    for (size_t i = 0; st == BC_OK && i < yyjson_arr_size(plan); i++) {
        yyjson_val *v = yyjson_arr_get(plan, i);
        const char *source_id = rw_text(v, "artifact_id"), *hash = rw_text(v, "content_hash");
        if (!bc_api_identifier(source_id) || strlen(hash) != 64) {
            st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_BUNDLE_SOURCE_PIN_INVALID");
            break;
        }
        PGresult *r = NULL;
        st = bc_api_db_query(
            s,
            "SELECT a.byte_length::text,a.media_type FROM carbon.calculation_snapshots c JOIN "
            "carbon.calculation_job_sources x "
            "ON(x.workspace_id,x.project_id,x.job_id)=(c.workspace_id,c.project_id,c.job_id) JOIN "
            "carbon.artifacts a "
            "ON(a.workspace_id,a.project_id,a.id,a.sha256)=(x.workspace_id,x.project_id,x.artifact_id,x."
            "sha256) WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.snapshot_id=$5::uuid AND "
            "a.id=$3::uuid AND a.sha256=$4 AND a.redistribution='allowed'",
            5,
            (const char *[]){job->workspace, job->project, source_id, hash, rw_text(metadata, "snapshot_id")},
            &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
        BcArtifact source = {0};
        int source_fd = -1;
        char path[100];
        if (st == BC_OK) {
            (void)snprintf(source.sha256, 65, "%s", hash);
            source.byte_length = strtoull(PQgetvalue(r, 0, 0), NULL, 10);
            (void)snprintf(path, sizeof(path), "sources/%s.%s", source_id, extension(PQgetvalue(r, 0, 1)));
            st = bc_artifact_open_verified(c->jobs.artifacts, &source, &source_fd, e);
        }
        if (st == BC_OK)
            st = bc_zip_add_fd(zip, path, source_fd, source.byte_length, e);
        if (source_fd >= 0)
            (void)close(source_fd);
        yyjson_mut_val *item = d ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK)
            ok = ok && item && bc_api_put_string(d, item, "path", path) &&
                 bc_api_put_string(d, item, "artifact_id", source_id) &&
                 bc_api_put_string(d, item, "sha256", hash) &&
                 bc_api_put_string(d, item, "redistribution", "allowed") &&
                 yyjson_mut_obj_add_uint(d, item, "byte_length", source.byte_length) &&
                 yyjson_mut_arr_append(entries, item);
        PQclear(r);
    }
    BcJson index = {0};
    BcString index_bytes = {0};
    if (st == BC_OK)
        st = ok ? rw_freeze(s->allocator, d, RW_MANIFEST_BYTES, &index, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_BUNDLE_MEMORY");
    if (st == BC_OK)
        st = rw_bytes(s->allocator, yyjson_doc_get_root(index.doc), RW_MANIFEST_BYTES, &index_bytes, e);
    if (st == BC_OK)
        st = bc_zip_add_bytes(zip, "bundle-manifest.json", (BcStringView){index_bytes.data, index_bytes.len},
                              e);
    uint64_t size = 0;
    if (st == BC_OK)
        st = bc_zip_finish(zip, &size, e);
    bc_zip_free(zip);
    zip = NULL;
    void *mapped = MAP_FAILED;
    if (st == BC_OK) {
        mapped = mmap(NULL, (size_t)size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_BUNDLE_READ_FAILED");
    }
    if (st == BC_OK)
        st = bc_artifact_put(c->jobs.artifacts, mapped, (size_t)size, out, e);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)size);
    if (fd >= 0)
        (void)close(fd);
    if (st == BC_OK)
        st = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    bc_json_free(&prep);
    bc_json_free(&index);
    bc_string_free(&index_bytes);
    yyjson_mut_doc_free(d);
    if (st != BC_OK)
        *out = (BcArtifact){0};
    return st;
}
