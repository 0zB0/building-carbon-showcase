#define _POSIX_C_SOURCE 200809L
#include "bc/multipart.h"
#include "whole_life_import_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static BcStatus slot(BcStore *s, BcSchemaRegistry *schemas, const char *project, yyjson_val *options,
                     BcError *e) {
    const char *type = wl_text(options, "resource_type");
    BcApiRequest req = {.method = "GET"};
    BcApiResponse out = {0};
    BcStatus st = !strcmp(type, "mapping_rules")
                      ? bc_api_mapping_resource_slot(s, schemas, &req, project, type, NULL, &out, e)
                      : bc_api_whole_life_resource_slot(s, schemas, &req, project, type, NULL, &out, e);
    BcJson current = {0};
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, out.body.data, out.body.len, NULL, &current, e);
    if (st == BC_OK && strcmp(wl_text(yyjson_doc_get_root(current.doc), "slot_etag"),
                              wl_text(options, "expected_slot_etag")))
        st = bc_api_error(e, BC_CONFLICT, "STALE_RESOURCE_SLOT");
    bc_api_response_free(&out);
    bc_json_free(&current);
    return st;
}
static BcStatus base_pin(BcStore *s, const char *project, yyjson_val *options, char snapshot[37],
                         BcError *e) {
    yyjson_val *base = wl_get(options, "base_pin"), *revision = wl_get(base, "scenario_revision_ref");
    PGresult *r = NULL;
    BcStatus st =
        wl_sql(s,
               "SELECT snapshot_id::text FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
               "project_id=$2::uuid AND namespace='base' AND scenario_revision_id=$3::uuid AND "
               "scenario_hash=$4 AND input_hash=$5 ORDER BY snapshot_id LIMIT 1",
               5,
               (const char *[]){s->workspace, project, wl_text(revision, "id"),
                                wl_text(revision, "content_hash"), wl_text(base, "base_input_hash")},
               &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_BASE_PIN_UNRESOLVED");
    if (st == BC_OK)
        (void)snprintf(snapshot, 37, "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    char actual[37];
    if (st == BC_OK)
        st = bc_calculation_snapshot_access(s, snapshot, actual, e);
    if (st == BC_OK && strcmp(actual, project))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_IMPORT_BASE_SCOPE");
    return st;
}
static BcStatus replay_prepare(BcStore *s, BcApiResponse *out, BcError *e) {
    BcJson job = {0};
    BcStatus st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &job, e);
    const char *id = wl_text(yyjson_doc_get_root(job.doc), "id");
    if (st == BC_OK)
        st = bc_whole_life_import_job_access(s, id, e);
    if (st == BC_OK)
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/whole-life-inputs/0.3.0/jobs/%s", id);
    bc_json_free(&job);
    return st;
}
BcStatus bc_api_whole_life_import_prepare(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                                          const BcApiRequest *req, const char *project, BcApiResponse *out,
                                          BcError *e) {
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK && (!c->artifacts || !bc_api_identifier(project) || req->query_count))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_REQUEST_INVALID");
    size_t maximum = c->max_upload_bytes ? c->max_upload_bytes : 16777216;
    if (st == BC_OK && req->body.len > maximum)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "UPLOAD_TOO_LARGE");
    BcFileOptionsMultipart form = {0};
    if (st == BC_OK)
        st = bc_file_options_multipart(req->content_type, req->body, "application/json",
                                       BC_WHOLE_LIFE_IMPORT_BYTES, &form, e);
    BcJson options = {0}, fingerprint = {0}, current = {0};
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, form.options.data, form.options.len, NULL, &options, e);
    yyjson_val *ov = yyjson_doc_get_root(options.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionImportOptions", ov, e);
    if (st == BC_OK && strcmp(wl_text(ov, "format_id"), "canonical_extension_json"))
        st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ADAPTER_UNAVAILABLE");
    if (st == BC_OK && strcmp(wl_text(ov, "external_processing"), "forbidden"))
        st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "EXTERNAL_PROCESSING_DISABLED");
    BcArtifact source = {0};
    if (st == BC_OK)
        st = bc_sha256(form.file.data, form.file.len, source.sha256, e);
    source.byte_length = form.file.len;
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && bc_api_put_string(d, v, "source_sha256", source.sha256) &&
              yyjson_mut_obj_add_uint(d, v, "source_length", source.byte_length) &&
              yyjson_mut_obj_add_val(d, v, "options", yyjson_val_mut_copy(d, ov));
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? wl_freeze(d, &fingerprint, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    char request_hash[65] = {0};
    bool replay = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "prepareWholeLifeImport", project, yyjson_doc_get_root(fingerprint.doc),
                           request_hash, &replay, out, e);
    if (st == BC_OK && replay) {
        st = replay_prepare(s, out, e);
        goto done;
    }
    if (st == BC_OK)
        st = wl_project_lock(s, project, &current, e);
    char base[37] = {0};
    if (st == BC_OK)
        st = base_pin(s, project, ov, base, e);
    if (st == BC_OK)
        st = slot(s, schemas, project, ov, e);
    char ids[3][37] = {{0}}, now[32] = {0}, expires[32] = {0};
    for (size_t k = 0; st == BC_OK && k < 3; k++)
        st = bc_api_new_id(ids[k], e);
    time_t clock = time(NULL);
    struct tm utc;
    if (st == BC_OK &&
        (clock == (time_t)-1 || !bc_api_timestamp(now) || !gmtime_r(&(time_t){clock + 3600}, &utc) ||
         !strftime(expires, sizeof(expires), "%Y-%m-%dT%H:%M:%SZ", &utc)))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    char payload[200];
    int n = snprintf(payload, sizeof(payload),
                     "{\"version\":\"whole-life-import-prepare-v1\",\"id\":\"%s\",\"job_id\":\"%s\"}", ids[0],
                     ids[1]);
    if (st == BC_OK && (n < 0 || (size_t)n >= sizeof(payload)))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "EXT_IMPORT_PAYLOAD_LIMIT");
    if (st == BC_OK)
        st = bc_artifact_put(c->artifacts, form.file.data, form.file.len, &source, e);
    if (st == BC_OK)
        st = bc_store_enqueue(s, project, ids[1], "whole_life_import_prepare",
                              (BcStringView){payload, (size_t)n}, request_hash,
                              (int)(c->max_job_attempts ? c->max_job_attempts : 3), e);
    PGresult *r = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)source.byte_length);
    if (st == BC_OK)
        st = wl_sql(
            s,
            "INSERT INTO "
            "carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,parent_namespace,"
            "parent_kind,parent_id) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,'application/json','base','Project',$6::uuid)",
            6,
            (const char *[]){s->workspace, project, ids[2], source.sha256, length,
                             wl_text(yyjson_doc_get_root(current.doc), "id")},
            &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = wl_sql(
            s,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5)",
            5, (const char *[]){s->workspace, project, ids[2], s->issuer, s->subject}, &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK) {
        int lengths[14] = {0}, formats[14] = {0};
        lengths[9] = (int)form.options.len;
        formats[9] = 1;
        const char *values[] = {
            s->workspace, project,       ids[0],    ids[1],    wl_text(ov, "resource_type"),
            ids[2],       source.sha256, length,    base,      form.options.data,
            now,          expires,       s->issuer, s->subject};
        r = PQexecParams(
            s->connection,
            "INSERT INTO "
            "carbon.whole_life_imports(workspace_id,project_id,id,job_id,resource_type,artifact_id,source_"
            "sha256,source_length,base_snapshot_id,options,created_at,expires_at,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,$6::uuid,$7,$8::bigint,$9::uuid,$10::bytea,$11::"
            "timestamptz,$12::timestamptz,$13,$14)",
            14, NULL, values, lengths, formats, 0);
        if (!r || PQresultStatus(r) != PGRES_COMMAND_OK)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_IMPORT_INTENT_WRITE");
        PQclear(r);
        r = NULL;
    }
    if (st == BC_OK)
        st = wl_sql(s,
                    "UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND "
                    "project_id=$2::uuid AND id=$3::uuid",
                    4, (const char *[]){s->workspace, project, ids[1], req->idempotency_key}, &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st =
            wl_sql(s,
                   "INSERT INTO carbon.job_artifacts(workspace_id,project_id,job_id,role,sha256,byte_length) "
                   "VALUES($1::uuid,$2::uuid,$3::uuid,'source',$4,$5::bigint)",
                   5, (const char *[]){s->workspace, project, ids[1], source.sha256, length}, &r, e);
    PQclear(r);
    BcJobsResponse job = {0};
    BcJobsRequest jr = {.operation = BC_JOB_READ, .job_id = ids[1]};
    if (st == BC_OK)
        st = bc_jobs_handle(s, schemas, &jr, &job, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "whole_life", "ExtensionJob", &job.body, 202, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "prepareWholeLifeImport", project, req->idempotency_key,
                                         request_hash, 202, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/whole-life-inputs/0.3.0/jobs/%s", ids[1]);
    }
    bc_jobs_response_free(&job);
done:
    bc_json_free(&current);
    bc_json_free(&fingerprint);
    bc_json_free(&options);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus bc_api_whole_life_import_preview(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                                          const BcApiRequest *req, const char *id, BcApiResponse *out,
                                          BcError *e) {
    if (req->query_count || !c->artifacts)
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_REQUEST_INVALID");
    WliIntent i = {0};
    BcJson preview = {0}, view = {0};
    BcStatus st = wli_preview_read(c, s, schemas, id, &i, &preview, e);
    yyjson_mut_doc *d = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, yyjson_doc_get_root(preview.doc)) : NULL;
    if (st == BC_OK && (i.committed || i.expired)) {
        if (!v || !yyjson_mut_obj_put(v, yyjson_mut_str(d, "state"),
                                      yyjson_mut_str(d, i.committed ? "committed" : "expired")))
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        if (d)
            yyjson_mut_doc_set_root(d, v);
        if (st == BC_OK)
            st = wl_seal(d, "preview_hash", "preview", &view, e);
    } else if (st == BC_OK) {
        view = preview;
        preview = (BcJson){0};
    }
    if (st == BC_OK)
        st = wl_response(schemas, "ExtensionImportPreview", &view, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", i.project);
    yyjson_mut_doc_free(d);
    bc_json_free(&view);
    bc_json_free(&preview);
    wli_free(&i);
    return st;
}
BcStatus bc_api_whole_life_import_commit(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                                         const BcApiRequest *req, const char *id, yyjson_val *body,
                                         BcApiResponse *out, BcError *e) {
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ImportCommitRequest", body, e);
    char hash[65];
    bool replay = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "commitWholeLifeImport", id, body, hash, &replay, out, e);
    if (st == BC_OK && replay) {
        BcJson record = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &record, e);
        yyjson_val *v = yyjson_doc_get_root(record.doc);
        WliIntent i = {0};
        if (st == BC_OK)
            st = wli_load(s, id, &i, e);
        if (st == BC_OK)
            st = wli_access(s, id, &i, e);
        BcRecordRef ref = {"whole_life", "ExtensionResourceRevision", wl_text(v, "id"),
                           wl_text(v, "content_hash"), "record"};
        if (st == BC_OK)
            st = bc_api_whole_life_record_access(s, i.project, &ref, e);
        wli_free(&i);
        bc_json_free(&record);
        return st;
    }
    if (st == BC_OK && (!c->artifacts || req->query_count))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_REQUEST_INVALID");
    if (st == BC_OK)
        st = bc_api_heavy_guard(s, e);
    WliIntent i = {0};
    BcJson preview = {0}, current = {0};
    if (st == BC_OK)
        st = wli_preview_read(c, s, schemas, id, &i, &preview, e);
    if (st == BC_OK)
        st = wl_project_lock(s, i.project, &current, e);
    yyjson_val *pv = yyjson_doc_get_root(preview.doc), *options = yyjson_doc_get_root(i.options.doc);
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", wl_text(options, "expected_slot_etag"));
    if (st == BC_OK && (i.expired || i.committed || strcmp(wl_text(pv, "state"), "prepared")))
        st = bc_api_error(e, BC_CONFLICT,
                          i.expired     ? "EXT_IMPORT_EXPIRED"
                          : i.committed ? "EXT_IMPORT_ALREADY_COMMITTED"
                                        : "EXT_IMPORT_BLOCKED");
    if (st == BC_OK && (strcmp(wl_text(body, "expected_preview_hash"), i.preview_hash) ||
                        strcmp(wl_text(body, "accepted_candidate_hash"), i.candidate_hash) ||
                        strcmp(wl_text(body, "expected_slot_etag"), wl_text(options, "expected_slot_etag"))))
        st = bc_api_error(e, BC_CONFLICT, "EXT_IMPORT_PIN_MISMATCH");
    if (st == BC_OK && (!req->if_match || strcmp(req->if_match, etag)))
        st = bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
    BcApiRequest nested = *req;
    nested.idempotency_key = id;
    if (st == BC_OK)
        st = wli_candidate_write(s, schemas, &nested, i.project, options, wl_get(pv, "candidate"), out, e);
    BcJson record = {0};
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &record, e);
    yyjson_val *v = yyjson_doc_get_root(record.doc);
    PGresult *r = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)i.source.byte_length);
    if (st == BC_OK)
        st =
            wl_sql(s,
                   "INSERT INTO "
                   "carbon.whole_life_record_sources(workspace_id,project_id,record_kind,record_id,record_"
                   "hash,artifact_id,sha256,byte_length) "
                   "VALUES($1::uuid,$2::uuid,'ExtensionResourceRevision',$3::uuid,$4,$5::uuid,$6,$7::bigint)",
                   7,
                   (const char *[]){s->workspace, i.project, wl_text(v, "id"), wl_text(v, "content_hash"),
                                    i.source_id, i.source.sha256, length},
                   &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = wl_sql(
            s,
            "INSERT INTO "
            "carbon.whole_life_import_commits(workspace_id,project_id,id,resource_id,resource_hash,committed_"
            "at) VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,statement_timestamp())",
            5, (const char *[]){s->workspace, i.project, id, wl_text(v, "id"), wl_text(v, "content_hash")},
            &r, e);
    PQclear(r);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "commitWholeLifeImport", id, req->idempotency_key, hash, 201,
                                         (BcStringView){out->body.data, out->body.len}, e);
    bc_json_free(&record);
    bc_json_free(&current);
    bc_json_free(&preview);
    wli_free(&i);
    return st;
}
