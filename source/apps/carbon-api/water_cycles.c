#define _POSIX_C_SOURCE 200809L
#include "water_cycles.h"
#include "bc/water_cycle_sources.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *f(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *text(yyjson_val *v, const char *key) {
    const char *p = yyjson_get_str(f(v, key));
    return p ? p : "";
}
static bool hash_string(const char *value) {
    if (!value || strlen(value) != 64)
        return false;
    for (size_t i = 0; i < 64; ++i)
        if (!((value[i] >= '0' && value[i] <= '9') || (value[i] >= 'a' && value[i] <= 'f')))
            return false;
    return true;
}
static BcStatus args(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                     const char *id, BcApiResponse *out, BcError *e) {
    return cfg && cfg->artifacts && s && schemas && req && req->path && out && bc_api_identifier(id)
               ? BC_OK
               : bc_api_error(e, BC_INVALID_INPUT, "WATER_CYCLE_ARGUMENT");
}
static BcStatus freeze(BcStore *s, yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcString bytes = {0};
    BcStatus st = bc_api_serialize(d, &bytes, e);
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, bytes.data, bytes.len, NULL, out, e);
    bc_string_free(&bytes);
    return st;
}
static BcStatus source_access(const BcApiConfig *cfg, BcStore *s, const char *project, yyjson_val *source,
                              BcError *e) {
    PGresult *r = NULL;
    const char *id = text(source, "artifact_id"), *sha = text(source, "sha256");
    BcStatus st = bc_api_identifier(id) && hash_string(sha)
                      ? BC_OK
                      : bc_api_error(e, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_PIN_INVALID");
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR "
            "SHARE) SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts a WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4 "
            "AND(visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) "
            "FOR SHARE OF a",
            6, (const char *[]){s->workspace, project, id, sha, s->issuer, s->subject}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    BcArtifact artifact = {0};
    if (st == BC_OK) {
        BcStringView length = bc_json_number(f(source, "byte_length"));
        if (length.len != strlen(PQgetvalue(r, 0, 0)) ||
            memcmp(length.data, PQgetvalue(r, 0, 0), length.len) ||
            strcmp(text(source, "media_type"), PQgetvalue(r, 0, 1)) ||
            strcmp(text(source, "redistribution"), PQgetvalue(r, 0, 2)))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "WATER_CYCLE_SOURCE_DESCRIPTOR_MISMATCH");
        artifact.byte_length = strtoull(PQgetvalue(r, 0, 0), NULL, 10);
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", sha);
    }
    BcString original = {0};
    if (st == BC_OK)
        st = bc_artifact_read(cfg->artifacts, &artifact, BC_WATER_CYCLE_SOURCE_BYTES, &original, e);
    bc_string_free(&original);
    PQclear(r);
    return st;
}
BcStatus bc_api_water_cycle_source_upload(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                          const BcApiRequest *req, const char *project, BcApiResponse *out,
                                          BcError *e) {
    BcStatus st = args(cfg, s, schemas, req, project, out, e);
    if (st != BC_OK)
        return st;
    st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK &&
        (req->query_count || !req->content_type ||
         (strcmp(req->content_type, BC_WATER_CYCLE_MEDIA) && strcmp(req->content_type, "application/json"))))
        st = bc_api_error(e, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_MEDIA_REQUIRED");
    if (st == BC_OK && (!req->body.len || req->body.len > BC_WATER_CYCLE_SOURCE_BYTES))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_SOURCE_BYTE_LIMIT");
    BcJson document = {0}, fingerprint = {0}, current = {0}, response = {0};
    char sha[65] = {0}, request_hash[65] = {0};
    bool replay = false;
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, req->body.data, req->body.len, NULL, &document, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "water_cycle_rt", "SourceDocument",
                                yyjson_doc_get_root(document.doc), e);
    if (st == BC_OK)
        st = bc_sha256(req->body.data, req->body.len, sha, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *fp = d ? yyjson_mut_obj(d) : NULL;
    bool ok = fp && bc_api_put_string(d, fp, "sha256", sha) &&
              yyjson_mut_obj_add_uint(d, fp, "byte_length", req->body.len) &&
              bc_api_put_string(d, fp, "media_type", BC_WATER_CYCLE_MEDIA);
    if (d)
        yyjson_mut_doc_set_root(d, fp);
    if (st == BC_OK)
        st = ok ? freeze(s, d, &fingerprint, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = bc_api_replay(s, req, "uploadWaterCycleSource", req->path, yyjson_doc_get_root(fingerprint.doc),
                           request_hash, &replay, out, e);
    if (st == BC_OK && replay) {
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &response, e);
        if (st == BC_OK)
            st = bc_schema_validate(schemas, "water_cycle_rt", "SourceArtifact",
                                    yyjson_doc_get_root(response.doc), e);
        if (st == BC_OK)
            st = source_access(cfg, s, project, yyjson_doc_get_root(response.doc), e);
        goto done;
    }
    if (st == BC_OK)
        st = bc_api_project_guard(s, req, project, true, &current, e);
    BcArtifact artifact = {0};
    char id[37] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK)
        st = bc_artifact_put(cfg->artifacts, req->body.data, req->body.len, &artifact, e);
    if (st == BC_OK && (artifact.byte_length != req->body.len || strcmp(artifact.sha256, sha)))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "WATER_CYCLE_UPLOAD_HASH_MISMATCH");
    PGresult *r = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%zu", req->body.len);
    if (st == BC_OK)
        st = bc_api_db_query(s,
                             "INSERT INTO "
                             "carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,"
                             "visibility,redistribution,parent_namespace,parent_kind,parent_id) "
                             "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,'restricted','unknown','"
                             "base','Project',$7::uuid) RETURNING 1",
                             7,
                             (const char *[]){s->workspace, project, id, sha, length, BC_WATER_CYCLE_MEDIA,
                                              text(yyjson_doc_get_root(current.doc), "id")},
                             &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING 1",
            5, (const char *[]){s->workspace, project, id, s->issuer, s->subject}, &r, e);
    PQclear(r);
    if (st == BC_OK)
        st = bc_api_project_advance(s, schemas, project, &current, e);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    ok = v && bc_api_put_string(d, v, "artifact_id", id) && bc_api_put_string(d, v, "sha256", sha) &&
         yyjson_mut_obj_add_uint(d, v, "byte_length", req->body.len) &&
         bc_api_put_string(d, v, "media_type", BC_WATER_CYCLE_MEDIA) &&
         bc_api_put_string(d, v, "redistribution", "unknown");
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? bc_api_mut_response_for(schemas, "water_cycle_rt", "SourceArtifact", d, 201, out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "uploadWaterCycleSource", req->path, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK)
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/artifacts/%s/content", id);
done:
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&response);
    bc_json_free(&current);
    bc_json_free(&fingerprint);
    bc_json_free(&document);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus response(BcSchemaRegistry *schemas, const char *kind, BcJson *value, unsigned status,
                         BcApiResponse *out, BcError *e) {
    BcStatus st = bc_api_json_response_for(
        schemas, !strcmp(kind, "InputAcceptanceReview") ? "whole_life_rt" : "water_cycle_rt", kind, value,
        status, out, e);
    yyjson_val *v = yyjson_doc_get_root(value->doc);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", text(v, "project_id"));
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", text(v, "content_hash"));
        if (strcmp(kind, "InputAcceptanceReview"))
            (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/water-cycles/0.1.0/%s/%s",
                           !strcmp(kind, "Binding") ? "bindings" : "models", text(v, "id"));
    }
    return st;
}
static BcStatus get(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                    const char *id, BcApiResponse *out, BcError *e, bool binding) {
    BcStatus st = args(cfg, s, schemas, req, id, out, e);
    if (st == BC_OK && req->query_count)
        st = bc_api_error(e, BC_INVALID_INPUT, "WATER_CYCLE_QUERY_UNSUPPORTED");
    BcJson value = {0};
    if (st == BC_OK)
        st = binding ? bc_water_cycle_binding_get(s, schemas, cfg->artifacts, id, &value, e)
                     : bc_water_cycle_model_get(s, schemas, cfg->artifacts, id, &value, e);
    if (st == BC_OK)
        st = response(schemas, binding ? "Binding" : "PreparedModel", &value, 200, out, e);
    bc_json_free(&value);
    return st;
}
BcStatus bc_api_water_cycle_model_get(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                      const BcApiRequest *req, const char *id, BcApiResponse *out,
                                      BcError *e) {
    return get(cfg, s, schemas, req, id, out, e, false);
}
BcStatus bc_api_water_cycle_binding_get(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                        const BcApiRequest *req, const char *id, BcApiResponse *out,
                                        BcError *e) {
    return get(cfg, s, schemas, req, id, out, e, true);
}
static BcStatus create(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                       const char *target, BcApiResponse *out, BcError *e, unsigned action) {
    BcStatus st = args(cfg, s, schemas, req, target, out, e);
    if (st != BC_OK)
        return st;
    if (req->query_count || !req->content_type || strcmp(req->content_type, "application/json"))
        return bc_api_error(e, BC_INVALID_INPUT, "WATER_CYCLE_JSON_REQUIRED");
    if (action != 1)
        st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK && action)
        st = bc_store_require_role(s, BC_ROLE_REVIEWER, e);
    BcJson input = {0}, old = {0}, current = {0}, value = {0}, model = {0};
    const char *input_kind = action == 0   ? "PrepareInput"
                             : action == 1 ? "ReviewInput"
                                           : "BindInput",
               *output_kind = action == 0   ? "PreparedModel"
                              : action == 1 ? "InputAcceptanceReview"
                                            : "Binding",
               *operation = action == 0   ? "prepareWaterCycleModel"
                            : action == 1 ? "reviewWaterCycleModel"
                                          : "bindWaterCycleModel";
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, req->body.data, req->body.len, NULL, &input, e);
    yyjson_val *body = yyjson_doc_get_root(input.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "water_cycle_rt", input_kind, body, e);
    char request_hash[65] = {0}, project[37] = {0};
    bool replay = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, operation, req->path, body, request_hash, &replay, out, e);
    if (st == BC_OK && action) {
        st = bc_water_cycle_model_get(s, schemas, cfg->artifacts, target, &model, e);
        if (st == BC_OK)
            (void)snprintf(project, sizeof(project), "%s",
                           text(yyjson_doc_get_root(model.doc), "project_id"));
    } else if (st == BC_OK)
        (void)snprintf(project, sizeof(project), "%s", target);
    if (st == BC_OK && replay) {
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &old, e);
        yyjson_val *ov = yyjson_doc_get_root(old.doc);
        if (st == BC_OK)
            st = bc_schema_validate(schemas, action == 1 ? "whole_life_rt" : "water_cycle_rt", output_kind,
                                    ov, e);
        if (st == BC_OK && action != 1)
            st = action == 2
                     ? bc_water_cycle_binding_get(s, schemas, cfg->artifacts, text(ov, "id"), &value, e)
                     : bc_water_cycle_model_get(s, schemas, cfg->artifacts, text(ov, "id"), &value, e);
        if (st == BC_OK && action == 1) {
            char found_project[37];
            st = bc_api_record_lookup(s, "whole_life", "InputAcceptanceReview", text(ov, "id"), &value,
                                      found_project, e);
            if (st == BC_OK && strcmp(found_project, project))
                st = bc_api_error(e, BC_STORAGE_FAILURE, "WATER_CYCLE_REVIEW_REPLAY_SCOPE");
        }
        yyjson_val *vv = yyjson_doc_get_root(value.doc);
        if (st == BC_OK && strcmp(text(vv, "content_hash"), text(ov, "content_hash")))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "WATER_CYCLE_REPLAY_PIN_MISMATCH");
        if (st == BC_OK) {
            unsigned replay_status = out->status;
            bc_api_response_free(out);
            st = response(schemas, output_kind, &value, replay_status, out, e);
        }
        goto done;
    }
    if (st == BC_OK)
        st = bc_api_project_guard(s, req, project, true, &current, e);
    yyjson_val *expected = f(body, "source_project"), *cv = yyjson_doc_get_root(current.doc);
    if (st == BC_OK && (strcmp(text(expected, "id"), text(cv, "id")) ||
                        strcmp(text(expected, "content_hash"), text(cv, "content_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "WATER_CYCLE_STALE_PROJECT");
    char id[37] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcWaterCycleMetadata metadata = {id, now, s->subject};
    if (st == BC_OK)
        st = action == 0 ? bc_water_cycle_model_prepare(s, schemas, cfg->artifacts, project, body, &metadata,
                                                        &value, e)
             : action == 1 ? bc_water_cycle_model_review(s, schemas, cfg->artifacts, project, target, body,
                                                         &metadata, &value, e)
                           : bc_water_cycle_bind(s, schemas, cfg->artifacts, project, target, body, &metadata,
                                                 &value, e);
    if (st == BC_OK)
        st = bc_api_project_advance(s, schemas, project, &current, e);
    if (st == BC_OK)
        st = response(schemas, output_kind, &value, 201, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, operation, req->path, req->idempotency_key, request_hash, 201,
                                         (BcStringView){out->body.data, out->body.len}, e);
done:
    bc_json_free(&model);
    bc_json_free(&value);
    bc_json_free(&current);
    bc_json_free(&old);
    bc_json_free(&input);
    return st;
}
BcStatus bc_api_water_cycle_prepare(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                    const BcApiRequest *req, const char *project, BcApiResponse *out,
                                    BcError *e) {
    return create(cfg, s, schemas, req, project, out, e, 0);
}
BcStatus bc_api_water_cycle_review(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                   const BcApiRequest *req, const char *id, BcApiResponse *out, BcError *e) {
    return create(cfg, s, schemas, req, id, out, e, 1);
}
BcStatus bc_api_water_cycle_bind(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                 const BcApiRequest *req, const char *id, BcApiResponse *out, BcError *e) {
    return create(cfg, s, schemas, req, id, out, e, 2);
}
BcStatus bc_api_water_cycle_source_checks(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                          const BcApiRequest *req, const char *id, BcApiResponse *out,
                                          BcError *e) {
    BcStatus st = args(cfg, s, schemas, req, id, out, e);
    const char *result = NULL;
    if (st == BC_OK && (req->query_count != 1 || strcmp(req->queries[0].name, "result_hash") ||
                        !hash_string(req->queries[0].value)))
        st = bc_api_error(e, BC_INVALID_INPUT, "WATER_CYCLE_RESULT_HASH_REQUIRED");
    if (st == BC_OK)
        result = req->queries[0].value;
    char project[37];
    if (st == BC_OK)
        st = bc_calculation_snapshot_access(s, id, project, e);
    BcJson value = {0};
    if (st == BC_OK)
        st = bc_water_cycle_sources_snapshot(s, schemas, cfg->artifacts, id, result, &value, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "water_cycle_rt", "SourceChecksView", &value, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&value);
    return st;
}
BcStatus bc_api_water_cycle_binding_sources(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                            const BcApiRequest *req, const char *id, BcApiResponse *out,
                                            BcError *e) {
    BcStatus st = args(cfg, s, schemas, req, id, out, e);
    if (st == BC_OK && req->query_count)
        st = bc_api_error(e, BC_INVALID_INPUT, "WATER_CYCLE_QUERY_UNSUPPORTED");
    BcJson value = {0};
    if (st == BC_OK)
        st = bc_water_cycle_binding_sources(s, schemas, cfg->artifacts, id, &value, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "water_cycle_rt", "BindingSources", &value, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s",
                       text(yyjson_doc_get_root(value.doc), "project_id"));
    bc_json_free(&value);
    return st;
}
