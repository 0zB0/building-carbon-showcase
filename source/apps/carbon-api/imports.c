#define _POSIX_C_SOURCE 200809L
#include "imports.h"
#include "internal.h"
#include "source_urls.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static BcJobsConfig jobs(const BcApiConfig *c) {
    return (BcJobsConfig){.database_connection = c->database_connection,
                          .workspace_id = c->workspace_id,
                          .artifacts = c->artifacts,
                          .max_attempts = c->max_job_attempts ? c->max_job_attempts : 3};
}
static BcStatus freeze(yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcString bytes = {0};
    BcStatus status = bc_api_serialize(d, &bytes, e);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, out, e);
    bc_string_free(&bytes);
    return status;
}
static BcStatus replay_access(BcStore *s, BcApiResponse *out, BcError *e) {
    BcJson old = {0};
    BcStatus status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &old, e);
    const char *job = text(yyjson_doc_get_root(old.doc), "job_id");
    if (status == BC_OK)
        status = bc_base_import_job_access(s, job, e);
    PGresult *r = NULL;
    const char *p[] = {s->workspace, job};
    if (status == BC_OK)
        status = bc_api_db_query(s,
                                 "SELECT project_id::text FROM carbon.jobs WHERE workspace_id=$1::uuid AND "
                                 "id=$2::uuid ORDER BY project_id LIMIT 2",
                                 2, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "JOB_NOT_FOUND");
    if (status == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", PQgetvalue(r, 0, 0));
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", job);
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, yyjson_doc_get_root(old.doc)) : NULL;
    bool ok = v && yyjson_mut_obj_put(v, yyjson_mut_str(d, "replayed"), yyjson_mut_bool(d, true));
    if (d)
        yyjson_mut_doc_set_root(d, v);
    BcString bytes = {0};
    if (status == BC_OK)
        status = ok ? bc_api_serialize(d, &bytes, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "REPLAY_MEMORY");
    if (status == BC_OK) {
        bc_string_free(&out->body);
        out->body = bytes;
        bytes = (BcString){0};
    }
    PQclear(r);
    bc_string_free(&bytes);
    bc_json_free(&old);
    yyjson_mut_doc_free(d);
    return status;
}
static BcStatus kind_policy(const char *kind, const char *external, BcError *e) {
    if (!strcmp(kind, "quantity_csv"))
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "USE_QUANTITY_IMPORT_0_2");
    if (strcmp(kind, "epd_pdf") && strcmp(kind, "openepd") && strcmp(kind, "ilcd_epd") &&
        strcmp(kind, "ifc") && strcmp(kind, "web"))
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "IMPORT_KIND_UNAVAILABLE");
    return strcmp(external, "forbidden")
               ? bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "EXTERNAL_PROCESSING_DISABLED")
               : BC_OK;
}
static BcStatus stored(BcStore *s, const char *project, yyjson_val *request, BcBaseImportSource sources[8],
                       char media[8][80], size_t *count, BcError *e) {
    yyjson_val *array = yyjson_obj_get(request, "sources");
    *count = yyjson_arr_size(array);
    if (!*count || *count > BC_BASE_IMPORT_MAX_FILES)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "IMPORT_SOURCE_LIMIT");
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    BcStatus status = BC_OK;
    for (size_t i = 0; status == BC_OK && i < *count; i++) {
        yyjson_val *v = yyjson_arr_iter_next(&it);
        const char *kind = text(v, "kind");
        if (!strcmp(kind, "remote_url"))
            continue; /* Resolved only after original fingerprint reservation and Project CAS. */
        if (strcmp(kind, "stored_artifact"))
            return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "STRUCTURED_SOURCE_PROFILE_UNAVAILABLE");
        const char *p[] = {s->workspace, project,   text(v, "artifact_id"), text(v, "content_hash"),
                           s->issuer,    s->subject};
        PGresult *r = NULL;
        status = bc_api_db_query(
            s,
            "SELECT a.sha256,a.byte_length::text,a.media_type FROM carbon.artifacts a WHERE "
            "a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 AND "
            "octet_length(a.media_type)<=79 AND (a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM "
            "carbon.artifact_grants g "
            "WHERE(g.workspace_id,g.project_id,g.artifact_id)=(a.workspace_id,a.project_id,a.id) AND "
            "g.actor_iss=$5 AND g.actor_sub=$6 AND g.active))",
            6, p, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
        if (status == BC_OK) {
            sources[i].artifact_id = text(v, "artifact_id");
            (void)snprintf(sources[i].artifact.sha256, sizeof(sources[i].artifact.sha256), "%s",
                           PQgetvalue(r, 0, 0));
            sources[i].artifact.byte_length = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
            (void)snprintf(media[i], 80, "%s", PQgetvalue(r, 0, 2));
            sources[i].media_type = media[i];
        }
        PQclear(r);
    }
    return status;
}
BcStatus bc_api_import_prepare(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                               const BcApiRequest *req, const char *project, BcApiResponse *out, BcError *e) {
    if (!c->artifacts)
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    if (req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    size_t maximum = c->max_upload_bytes ? c->max_upload_bytes : BC_BASE_IMPORT_SOURCE_BYTES;
    if (maximum > BC_BASE_IMPORT_SOURCE_BYTES)
        maximum = BC_BASE_IMPORT_SOURCE_BYTES;
    if (req->body.len > maximum)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "UPLOAD_TOO_LARGE");
    bool multipart = req->content_type && !strncasecmp(req->content_type, "multipart/form-data", 19);
    BcBaseImportMultipart form = {0};
    BcBaseImportSource sources[8] = {0};
    char media[8][80] = {{0}}, source_ids[8][37] = {{0}};
    size_t count = 0;
    BcJson input = {0}, fingerprint = {0}, current = {0}, operation = {0}, normalized = {0};
    BcJson source_receipts[8] = {0};
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    BcStatus status = d ? BC_OK : bc_api_error(e, BC_OUT_OF_MEMORY, "REQUEST_MEMORY");
    if (status == BC_OK && multipart) {
        status = bc_base_import_multipart(req->content_type, req->body, maximum, &form, e);
        count = form.file_count;
        if (status == BC_OK)
            status = kind_policy(form.import_kind, form.external_processing, e);
        yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *files = d ? yyjson_mut_arr(d) : NULL;
        bool ok = v && files && bc_api_put_string(d, v, "import_kind", form.import_kind) &&
                  bc_api_put_string(d, v, "external_processing", form.external_processing) &&
                  yyjson_mut_obj_add_strncpy(d, v, "reason", form.reason.data, form.reason.len) &&
                  yyjson_mut_obj_add_val(d, v, "files", files);
        for (size_t i = 0; status == BC_OK && i < count; i++) {
            status =
                bc_sha256(form.files[i].bytes.data, form.files[i].bytes.len, sources[i].artifact.sha256, e);
            sources[i].artifact.byte_length = form.files[i].bytes.len;
            sources[i].media_type = form.files[i].media_type;
            sources[i].uploaded = true;
            yyjson_mut_val *f = yyjson_mut_obj(d);
            ok = ok && f && bc_api_put_string(d, f, "sha256", sources[i].artifact.sha256) &&
                 yyjson_mut_obj_add_uint(d, f, "byte_length", sources[i].artifact.byte_length) &&
                 bc_api_put_string(d, f, "media_type", sources[i].media_type) &&
                 yyjson_mut_arr_append(files, f);
        }
        if (d)
            yyjson_mut_doc_set_root(d, v);
        if (status == BC_OK)
            status = ok ? freeze(d, &fingerprint, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "REQUEST_MEMORY");
    } else if (status == BC_OK) {
        if (!req->content_type || strncasecmp(req->content_type, "application/json", 16))
            status = bc_api_error(e, BC_INVALID_INPUT, "IMPORT_CONTENT_TYPE");
        if (status == BC_OK)
            status = bc_json_parse(&bc_system_allocator, req->body.data, req->body.len, NULL, &input, e);
        yyjson_val *v = yyjson_doc_get_root(input.doc);
        if (status == BC_OK)
            status = bc_schema_validate(schemas, "base", "ImportRequest", v, e);
        if (status == BC_OK)
            status = kind_policy(text(v, "import_kind"), text(v, "external_processing"), e);
    }
    char request_hash[65] = {0};
    bool replayed = false;
    if (status == BC_OK)
        status = bc_api_replay(s, req, "prepareImport", project,
                               yyjson_doc_get_root(multipart ? fingerprint.doc : input.doc), request_hash,
                               &replayed, out, e);
    if (status == BC_OK && replayed) {
        status = replay_access(s, out, e);
        goto done;
    }
    if (status == BC_OK)
        status = bc_api_project_guard(s, req, project, true, &current, e);
    if (status == BC_OK && !multipart)
        status = stored(s, project, yyjson_doc_get_root(input.doc), sources, media, &count, e);
    if (status == BC_OK && !multipart)
        status = bc_api_source_urls_resolve(c, s, schemas, project, yyjson_doc_get_root(input.doc), sources,
                                            media, source_ids, source_receipts, &normalized, e);
    if (status == BC_OK && multipart) {
        yyjson_mut_val *v = yyjson_mut_obj(d), *list = yyjson_mut_arr(d);
        bool ok = v && list && bc_api_put_string(d, v, "import_kind", form.import_kind) &&
                  bc_api_put_string(d, v, "external_processing", form.external_processing) &&
                  yyjson_mut_obj_add_strncpy(d, v, "reason", form.reason.data, form.reason.len) &&
                  yyjson_mut_obj_add_val(d, v, "sources", list);
        for (size_t i = 0; status == BC_OK && i < count; i++) {
            status = bc_api_new_id(source_ids[i], e);
            sources[i].artifact_id = source_ids[i];
            if (status == BC_OK)
                status = bc_artifact_put(c->artifacts, form.files[i].bytes.data, form.files[i].bytes.len,
                                         &sources[i].artifact, e);
            yyjson_mut_val *source = yyjson_mut_obj(d);
            ok = ok && source && bc_api_put_string(d, source, "kind", "stored_artifact") &&
                 bc_api_put_string(d, source, "artifact_id", sources[i].artifact_id) &&
                 bc_api_put_string(d, source, "content_hash", sources[i].artifact.sha256) &&
                 yyjson_mut_arr_append(list, source);
        }
        yyjson_mut_doc_set_root(d, v);
        if (status == BC_OK)
            status = ok ? freeze(d, &input, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "REQUEST_MEMORY");
    }
    char ids[4][37], now[32], expires[32];
    for (size_t i = 0; status == BC_OK && i < 4; i++)
        status = bc_api_new_id(ids[i], e);
    time_t expiration = time(NULL);
    struct tm utc;
    if (status == BC_OK && (expiration == (time_t)-1 || !bc_api_timestamp(now) ||
                            !gmtime_r(&(time_t){expiration + 3600}, &utc) ||
                            !strftime(expires, sizeof(expires), "%Y-%m-%dT%H:%M:%SZ", &utc)))
        status = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcBaseImportMetadata m = {ids[0], ids[1], ids[2], ids[3], now, s->subject, expires};
    BcJobsConfig config = jobs(c);
    if (status == BC_OK)
        status = bc_base_import_enqueue(s, schemas, &config, project, req->idempotency_key,
                                        yyjson_doc_get_root(current.doc),
                                        yyjson_doc_get_root(normalized.doc ? normalized.doc : input.doc),
                                        sources, count, &m, &operation, e);
    if (status == BC_OK)
        status = bc_api_source_urls_publish(s, schemas, project, ids[0], sources, count, source_receipts, e);
    if (status == BC_OK)
        status = bc_api_json_response(schemas, "AsyncOperation", &operation, 202, out, e);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(s, "prepareImport", project, req->idempotency_key, request_hash,
                                             202, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", ids[1]);
    }
done:
    bc_json_free(&input);
    bc_json_free(&fingerprint);
    bc_json_free(&current);
    bc_json_free(&operation);
    bc_json_free(&normalized);
    for (size_t i = 0; i < 8; ++i)
        bc_json_free(&source_receipts[i]);
    yyjson_mut_doc_free(d);
    return status;
}
BcStatus bc_api_import_commit(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                              const BcApiRequest *req, const char *import, yyjson_val *command,
                              BcApiResponse *out, BcError *e) {
    if (req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    BcStatus status = bc_schema_validate(schemas, "base", "CommitRequest", command, e);
    char request_hash[65] = {0};
    bool replayed = false;
    if (status == BC_OK)
        status = bc_api_replay(s, req, "commitImport", import, command, request_hash, &replayed, out, e);
    if (status == BC_OK && replayed)
        return replay_access(s, out, e);
    char expected[65] = {0};
    if (status == BC_OK && (!req->if_match || strlen(req->if_match) != 66 || req->if_match[0] != '"' ||
                            req->if_match[65] != '"'))
        status = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (status == BC_OK) {
        memcpy(expected, req->if_match + 1, 64);
        for (size_t i = 0; i < 64; i++)
            if (!((expected[i] >= 'a' && expected[i] <= 'f') || (expected[i] >= '0' && expected[i] <= '9')))
                status = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_INVALID");
    }
    char ids[3][37], now[32];
    for (size_t i = 0; status == BC_OK && i < 3; i++)
        status = bc_api_new_id(ids[i], e);
    if (status == BC_OK && !bc_api_timestamp(now))
        status = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcBaseImportCommitMetadata m = {ids[0], ids[1], ids[2], now};
    BcJobsConfig config = jobs(c);
    BcJson operation = {0};
    if (status == BC_OK)
        status = bc_base_import_commit_enqueue(s, schemas, &config, import, req->idempotency_key, expected,
                                               command, &m, &operation, e);
    if (status == BC_OK)
        status = bc_api_json_response(schemas, "AsyncOperation", &operation, 202, out, e);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(s, "commitImport", import, req->idempotency_key, request_hash,
                                             202, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK) {
        PGresult *r = NULL;
        const char *p[] = {s->workspace, import};
        status = bc_api_db_query(s,
                                 "SELECT project_id::text FROM carbon.base_import_intents WHERE "
                                 "workspace_id=$1::uuid AND import_id=$2::uuid ORDER BY project_id LIMIT 2",
                                 2, p, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = bc_api_error(e, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
        if (status == BC_OK) {
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s",
                           PQgetvalue(r, 0, 0));
            (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", ids[0]);
        }
        PQclear(r);
    }
    bc_json_free(&operation);
    return status;
}
BcStatus bc_api_import_preview(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                               const char *import, BcApiResponse *out, BcError *e) {
    if (req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    BcJson preview = {0};
    BcStatus status = bc_base_import_preview(s, schemas, import, &preview, out->authorized_project, e);
    if (status == BC_OK)
        status = bc_api_json_response(schemas, "ImportPreview", &preview, 200, out, e);
    if (status == BC_OK)
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"",
                       text(yyjson_doc_get_root(preview.doc), "preview_hash"));
    bc_json_free(&preview);
    return status;
}
