#define _POSIX_C_SOURCE 200809L
#include "ifc_replacement_imports.h"
#include "bc/base_import_jobs.h"
#include "bc/multipart.h"
#include "whole_life_internal.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *s = yyjson_obj_get(v, key);
    return yyjson_is_str(s) && !memchr(yyjson_get_str(s), 0, yyjson_get_len(s)) ? yyjson_get_str(s) : "";
}
static BcStatus replay(BcStore *s, BcApiResponse *out, BcError *e) {
    BcJson prior = {0};
    BcStatus st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &prior, e);
    const char *id = text(yyjson_doc_get_root(prior.doc), "job_id");
    if (st == BC_OK)
        st = bc_base_import_job_access(s, id, e);
    if (st == BC_OK)
        st = bc_api_job_access(s, id, out->authorized_project, e);
    if (st == BC_OK)
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", id);
    bc_json_free(&prior);
    return st;
}
static BcStatus previous_model(BcStore *s, const char *project, yyjson_val *current, yyjson_val *model,
                               BcError *e) {
    PGresult *rows = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "SELECT e.target_namespace,e.target_kind,e.target_id::text,e.target_hash "
        "FROM carbon.record_edges e "
        "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace='base' AND "
        "e.source_kind='Project' "
        "AND e.source_id=$3::uuid AND e.source_hash=$4 AND e.relation='active_model'",
        4, (const char *[]){s->workspace, project, text(current, "id"), text(current, "content_hash")}, &rows,
        e);
    /* The authoritative edge is exact to this Project. The model head's slot
     * layout is checked by the normal replacement capture, not guessed here. */
    if (st == BC_OK && (PQntuples(rows) != 1 || strcmp(PQgetvalue(rows, 0, 0), "base") ||
                        strcmp(PQgetvalue(rows, 0, 1), "ModelRevision") ||
                        strcmp(PQgetvalue(rows, 0, 2), text(model, "id")) ||
                        strcmp(PQgetvalue(rows, 0, 3), text(model, "content_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "IFC_PREVIOUS_MODEL_CHANGED");
    PQclear(rows);
    return st;
}
BcStatus bc_api_ifc_replacement_import(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                       const BcApiRequest *req, const char *project, BcApiResponse *out,
                                       BcError *e) {
    if (!cfg || !cfg->artifacts || !req || req->query_count || !bc_api_identifier(project))
        return bc_api_error(e, BC_INVALID_INPUT, "IFC_REPLACEMENT_IMPORT_ARGUMENT");
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    BcFileOptionsMultipart form = {0};
    if (st == BC_OK)
        st = bc_file_options_multipart(req->content_type, req->body, "application/octet-stream",
                                       BC_BASE_IMPORT_SOURCE_BYTES, &form, e);
    BcJson options = {0}, fingerprint = {0}, current = {0}, input = {0}, operation = {0};
    BcArtifact artifact = {0};
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, form.options.data, form.options.len, NULL, &options, e);
    yyjson_val *ov = yyjson_doc_get_root(options.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "ifc_rt", "ReplacementImportOptions", ov, e);
    if (st == BC_OK)
        st = bc_sha256(form.file.data, form.file.len, artifact.sha256, e);
    artifact.byte_length = form.file.len;
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    bool ok = v && bc_api_put_string(d, v, "source_sha256", artifact.sha256) &&
              yyjson_mut_obj_add_uint(d, v, "source_length", artifact.byte_length) &&
              yyjson_mut_obj_add_val(d, v, "options", yyjson_val_mut_copy(d, ov));
    if (st == BC_OK)
        st = ok ? wl_freeze(d, &fingerprint, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "IFC_REPLACEMENT_MEMORY");
    char request_hash[65] = {0};
    bool repeated = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "prepareIfcReplacementImport", req->path,
                           yyjson_doc_get_root(fingerprint.doc), request_hash, &repeated, out, e);
    if (st == BC_OK && repeated) {
        st = replay(s, out, e);
        goto done;
    }
    if (st == BC_OK)
        st = bc_api_project_guard(s, req, project, true, &current, e);
    yyjson_val *before = yyjson_doc_get_root(current.doc),
               *expected = yyjson_obj_get(ov, "expected_project_revision");
    if (st == BC_OK && (strcmp(text(before, "id"), text(expected, "id")) ||
                        strcmp(text(before, "content_hash"), text(expected, "content_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "STALE_PROJECT");
    if (st == BC_OK)
        st = previous_model(s, project, before, yyjson_obj_get(ov, "previous_model_revision"), e);
    char ids[5][37] = {{0}}, now[32] = {0}, expires[32] = {0};
    for (size_t i = 0; st == BC_OK && i < 5; ++i)
        st = bc_api_new_id(ids[i], e);
    time_t stamp = time(NULL);
    struct tm utc;
    if (st == BC_OK &&
        (stamp == (time_t)-1 || !bc_api_timestamp(now) || !gmtime_r(&(time_t){stamp + 3600}, &utc) ||
         !strftime(expires, sizeof(expires), "%Y-%m-%dT%H:%M:%SZ", &utc)))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (st == BC_OK)
        st = bc_artifact_put(cfg->artifacts, form.file.data, form.file.len, &artifact, e);
    v = d ? yyjson_mut_obj(d) : NULL;
    yyjson_mut_val *sources = d ? yyjson_mut_arr(d) : NULL, *source = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    ok = v && sources && source && bc_api_put_string(d, v, "import_kind", "ifc") &&
         bc_api_copy_member(d, v, "external_processing", ov) && bc_api_copy_member(d, v, "reason", ov) &&
         bc_api_put_string(d, v, "previous_model_revision_id",
                           text(yyjson_obj_get(ov, "previous_model_revision"), "id")) &&
         bc_api_put_string(d, source, "kind", "stored_artifact") &&
         bc_api_put_string(d, source, "artifact_id", ids[4]) &&
         bc_api_put_string(d, source, "content_hash", artifact.sha256) &&
         yyjson_mut_arr_append(sources, source) && yyjson_mut_obj_add_val(d, v, "sources", sources);
    if (st == BC_OK)
        st = ok ? wl_freeze(d, &input, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "IFC_REPLACEMENT_MEMORY");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "ImportRequest", yyjson_doc_get_root(input.doc), e);
    bool zip = form.file.len >= 4 && !memcmp(form.file.data, "PK\003\004", 4);
    BcBaseImportSource descriptor = {.artifact_id = ids[4],
                                     .artifact = artifact,
                                     .media_type = zip ? "application/zip" : "application/x-step",
                                     .uploaded = true};
    BcJobsConfig jobs = {.database_connection = cfg->database_connection,
                         .workspace_id = cfg->workspace_id,
                         .artifacts = cfg->artifacts,
                         .max_attempts = cfg->max_job_attempts ? cfg->max_job_attempts : 3};
    BcBaseImportMetadata metadata = {ids[0], ids[1], ids[2], ids[3], now, s->subject, expires};
    if (st == BC_OK)
        st = bc_base_import_enqueue(s, schemas, &jobs, project, req->idempotency_key, before,
                                    yyjson_doc_get_root(input.doc), &descriptor, 1, &metadata, &operation, e);
    if (st == BC_OK)
        st = bc_api_json_response(schemas, "AsyncOperation", &operation, 202, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "prepareIfcReplacementImport", req->path, req->idempotency_key,
                                         request_hash, 202, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", ids[1]);
    }
done:
    yyjson_mut_doc_free(d);
    bc_json_free(&options);
    bc_json_free(&fingerprint);
    bc_json_free(&current);
    bc_json_free(&input);
    bc_json_free(&operation);
    return st;
}
