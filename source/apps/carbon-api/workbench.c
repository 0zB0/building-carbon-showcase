#include "workbench.h"
#include <stdio.h>
#include <string.h>

#define WB_STATE_MEDIA "application/vnd.building-carbon.workbench+json"
#define WB_STATE_BYTES (8u * 1024u * 1024u)

static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *x = yyjson_obj_get(v, key);
    return yyjson_is_str(x) && !memchr(yyjson_get_str(x), 0, yyjson_get_len(x))
               ? yyjson_get_str(x) : "";
}
static bool hash(const char *s) {
    return strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64;
}
static BcStatus response(yyjson_mut_doc *d, const char *project, unsigned status,
                         BcApiResponse *out, BcError *e) {
    BcStatus st = bc_api_serialize(d, &out->body, e);
    if (st == BC_OK) {
        out->status = status;
        (void)snprintf(out->content_type, sizeof(out->content_type), "application/json");
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    return st;
}
/* Keep archive/delete transitions serialized with writes without advancing the
 * calculation project revision for autosaves of preparatory UI state. */
static BcStatus project_access(BcStore *s, const BcApiRequest *req, const char *project,
                               bool write, BcJson *current, BcError *e) {
    BcStatus st = bc_api_get_project(s, project, current, e);
    if (st != BC_OK || !write) return st;
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", text(yyjson_doc_get_root(current->doc), "content_hash"));
    BcApiRequest guard = *req;
    guard.if_match = etag;
    bc_json_free(current);
    return bc_api_project_guard(s, &guard, project, true, current, e);
}
static BcStatus put_artifact(const BcApiConfig *cfg, BcStore *s, const char *project,
                             const char *parent, const char *media, BcStringView raw,
                             char id[37], BcArtifact *artifact, BcError *e) {
    BcStatus st = bc_api_new_id(id, e);
    if (st == BC_OK) st = bc_artifact_put(cfg->artifacts, raw.data, raw.len, artifact, e);
    char length[32];
    (void)snprintf(length, sizeof(length), "%zu", raw.len);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
            "INSERT INTO carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,"
            "parent_namespace,parent_kind,parent_id) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,"
            "$6,'base','Project',$7::uuid) RETURNING 1", 7,
            (const char *[]){s->workspace, project, id, artifact->sha256, length, media, parent}, &r, e);
    PQclear(r); r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING 1", 5,
            (const char *[]){s->workspace, project, id, s->issuer, s->subject}, &r, e);
    PQclear(r);
    return st;
}
static bool valid_source(const BcApiRequest *req) {
    const char *type = req->content_type;
    if (!type || !req->body.len || req->body.len > 16u * 1024u * 1024u) return false;
    if (!strcmp(type, "application/pdf"))
        return req->body.len >= 5 && !memcmp(req->body.data, "%PDF-", 5);
    if (!strcmp(type, "application/vnd.ms-excel")) {
        const unsigned char magic[] = {0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
        return req->body.len >= sizeof(magic) && !memcmp(req->body.data, magic, sizeof(magic));
    }
    if (!strcmp(type, "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"))
        return req->body.len >= 4 && !memcmp(req->body.data, "PK\003\004", 4);
    if (!strcmp(type, "text/csv")) return !memchr(req->body.data, 0, req->body.len);
    /* Preserve an original IFC for a staged variant. No geometry, quantities or
     * material interpretation is accepted by this source-only endpoint. */
    if (!strcmp(type, "application/x-step"))
        return req->body.len >= 13 && !memcmp(req->body.data, "ISO-10303-21;", 12) &&
               !memchr(req->body.data, 0, req->body.len);
    if (!strcmp(type, WB_STATE_MEDIA)) {
        if (req->body.len > WB_STATE_BYTES) return false;
        /* Opaque draft JSON may contain PDF coordinates and spreadsheet decimal
         * numbers. It is never interpreted as a canonical calculation record. */
        yyjson_doc *d = yyjson_read(req->body.data, req->body.len, 0);
        bool ok = d && yyjson_is_obj(yyjson_doc_get_root(d));
        yyjson_doc_free(d);
        return ok;
    }
    return false;
}
static BcStatus upload(const BcApiConfig *cfg, BcStore *s, const BcApiRequest *req,
                        const char *project, BcApiResponse *out, BcError *e) {
    if (!valid_source(req)) return bc_api_error(e, BC_INVALID_INPUT, "WORKBENCH_SOURCE_INVALID");
    char sha[65] = {0}, request_hash[65] = {0};
    BcStatus st = bc_sha256(req->body.data, req->body.len, sha, e);
    yyjson_mut_doc *fingerprint = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *fv = fingerprint ? yyjson_mut_obj(fingerprint) : NULL;
    if (fingerprint) yyjson_mut_doc_set_root(fingerprint, fv);
    bool ok = fv && bc_api_put_string(fingerprint, fv, "sha256", sha) &&
        bc_api_put_string(fingerprint, fv, "media_type", req->content_type) &&
        yyjson_mut_obj_add_uint(fingerprint, fv, "byte_length", req->body.len);
    BcString fp_bytes = {0}; BcJson fp = {0}, current = {0};
    if (st == BC_OK) st = ok ? bc_api_serialize(fingerprint, &fp_bytes, e)
                             : bc_api_error(e, BC_OUT_OF_MEMORY, "WORKBENCH_MEMORY");
    if (st == BC_OK) st = bc_json_parse(s->allocator, fp_bytes.data, fp_bytes.len, NULL, &fp, e);
    if (st == BC_OK) st = project_access(s, req, project, true, &current, e);
    bool replay = false;
    if (st == BC_OK) st = bc_api_replay(s, req, "uploadWorkbenchSource", req->path,
        yyjson_doc_get_root(fp.doc), request_hash, &replay, out, e);
    if (st == BC_OK && !replay) {
        char id[37] = {0}; BcArtifact artifact = {0};
        /* Same original in the same project and actor is reused even with a new
         * request key. Never grant access to another actor's private artifact. */
        PGresult *r = NULL;
        st = bc_api_db_query(s,
            "SELECT a.id::text FROM carbon.artifacts a WHERE a.workspace_id=$1::uuid AND "
            "a.project_id=$2::uuid AND a.sha256=$3 AND a.media_type=$4 AND EXISTS(SELECT 1 FROM "
            "carbon.artifact_grants g WHERE g.workspace_id=a.workspace_id AND g.project_id=a.project_id "
            "AND g.artifact_id=a.id AND g.actor_iss=$5 AND g.actor_sub=$6 AND g.active) ORDER BY a.id LIMIT 1",
            6, (const char *[]){s->workspace, project, sha, req->content_type, s->issuer, s->subject}, &r, e);
        if (st == BC_OK && PQntuples(r) == 1) {
            (void)snprintf(id, sizeof(id), "%s", PQgetvalue(r, 0, 0));
            (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", sha);
            artifact.byte_length = req->body.len;
        }
        PQclear(r);
        if (st == BC_OK && !*id) st = put_artifact(cfg, s, project,
            text(yyjson_doc_get_root(current.doc), "id"), req->content_type, req->body, id, &artifact, e);
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *refs = d ? yyjson_mut_arr(d) : NULL,
                       *ref = d ? yyjson_mut_obj(d) : NULL;
        if (d) yyjson_mut_doc_set_root(d, v);
        ok = v && refs && ref && bc_api_put_string(d, ref, "artifact_id", id) &&
            bc_api_put_string(d, ref, "content_hash", artifact.sha256) &&
            bc_api_put_string(d, ref, "media_type", req->content_type) &&
            yyjson_mut_obj_add_uint(d, ref, "byte_length", artifact.byte_length) &&
            yyjson_mut_arr_append(refs, ref) && yyjson_mut_obj_add_val(d, v, "artifacts", refs) &&
            bc_api_put_string(d, v, "project_id", project);
        if (st == BC_OK) st = ok ? response(d, project, 201, out, e)
                                 : bc_api_error(e, BC_OUT_OF_MEMORY, "WORKBENCH_MEMORY");
        if (st == BC_OK) st = bc_store_idempotency_finish(s, "uploadWorkbenchSource", req->path,
            req->idempotency_key, request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
        yyjson_mut_doc_free(d);
    }
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&current); bc_json_free(&fp); bc_string_free(&fp_bytes); yyjson_mut_doc_free(fingerprint);
    return st;
}
static BcStatus state_access(BcStore *s, const char *project, yyjson_val *v, BcError *e) {
    yyjson_val *artifacts = yyjson_obj_get(v, "artifacts"), *state = yyjson_obj_get(v, "state_artifact");
    if (!yyjson_is_arr(artifacts) || yyjson_arr_size(artifacts) > 256 ||
        !bc_api_identifier(text(state, "artifact_id")) || !hash(text(state, "content_hash")))
        return bc_api_error(e, BC_INVALID_INPUT, "WORKBENCH_REFS_INVALID");
    bool found = false; size_t i, n; yyjson_val *ref;
    yyjson_arr_foreach(artifacts, i, n, ref) {
        if (!bc_api_identifier(text(ref, "artifact_id")) || !hash(text(ref, "content_hash")))
            return bc_api_error(e, BC_INVALID_INPUT, "WORKBENCH_REFS_INVALID");
        if (!strcmp(text(ref, "artifact_id"), text(state, "artifact_id")) &&
            !strcmp(text(ref, "content_hash"), text(state, "content_hash"))) found = true;
    }
    if (!found) return bc_api_error(e, BC_INVALID_INPUT, "WORKBENCH_STATE_REF_REQUIRED");
    BcStatus st = bc_api_artifact_refs_access(s, project, artifacts, e);
    PGresult *r = NULL;
    if (st == BC_OK) st = bc_api_db_query(s,
        "SELECT 1 FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "id=$3::uuid AND sha256=$4 AND media_type=$5 AND byte_length<=8388608", 5,
        (const char *[]){s->workspace, project, text(state, "artifact_id"), text(state, "content_hash"), WB_STATE_MEDIA}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1) st = bc_api_error(e, BC_INVALID_INPUT, "WORKBENCH_STATE_MEDIA_INVALID");
    PQclear(r);
    return st;
}
BcStatus bc_api_workbench(const BcApiConfig *cfg, BcStore *s, const BcApiRequest *req,
                           const char *project, yyjson_val *body, BcApiResponse *out, BcError *e) {
    if (!cfg || !cfg->artifacts || !bc_api_identifier(project) || req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "WORKBENCH_ARGUMENT");
    if (!strcmp(req->method, "POST")) return upload(cfg, s, req, project, out, e);
    bool write = !strcmp(req->method, "PUT");
    BcJson current = {0};
    BcStatus st = project_access(s, req, project, write, &current, e);
    if (st != BC_OK) { bc_json_free(&current); return st; }
    BcSlot slot = {"epd_rt", "workbench", project};
    if (!write) {
        BcString bytes = {0};
        if (st == BC_OK) st = bc_store_head_get(s, project, &slot, &bytes, e);
        yyjson_mut_doc *d = NULL;
        if (st != BC_OK && !strcmp(e->code, "HEAD_NOT_FOUND")) {
            memset(e, 0, sizeof(*e)); st = BC_OK;
            d = yyjson_mut_doc_new(NULL);
            yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
            if (d) yyjson_mut_doc_set_root(d, v);
            if (!(v && bc_api_put_string(d, v, "project_id", project) &&
                yyjson_mut_obj_add_null(d, v, "id") && yyjson_mut_obj_add_null(d, v, "content_hash") &&
                yyjson_mut_obj_add_null(d, v, "state_artifact") &&
                yyjson_mut_obj_add_val(d, v, "artifacts", yyjson_mut_arr(d))))
                st = bc_api_error(e, BC_OUT_OF_MEMORY, "WORKBENCH_MEMORY");
        } else if (st == BC_OK) {
            BcJson saved = {0};
            st = bc_json_parse(s->allocator, bytes.data, bytes.len, NULL, &saved, e);
            if (st == BC_OK) st = state_access(s, project, yyjson_doc_get_root(saved.doc), e);
            if (st == BC_OK) d = yyjson_doc_mut_copy(saved.doc, NULL);
            bc_json_free(&saved);
            if (st == BC_OK && !d) st = bc_api_error(e, BC_OUT_OF_MEMORY, "WORKBENCH_MEMORY");
        }
        if (st == BC_OK) st = response(d, project, 200, out, e);
        yyjson_mut_doc_free(d); bc_string_free(&bytes); bc_json_free(&current);
        return st;
    }
    yyjson_val *previous = yyjson_obj_get(body, "previous");
    if (st == BC_OK && (!yyjson_is_obj(body) || yyjson_obj_size(body) != 3 ||
        (!yyjson_is_null(previous) && (!yyjson_is_obj(previous) || yyjson_obj_size(previous) != 2 ||
            !bc_api_identifier(text(previous, "id")) || !hash(text(previous, "content_hash"))))))
        st = bc_api_error(e, BC_INVALID_INPUT, "WORKBENCH_STATE_INVALID");
    if (st == BC_OK) st = state_access(s, project, body, e);
    bool replay = false; char request_hash[65] = {0};
    if (st == BC_OK) st = bc_api_replay(s, req, "saveWorkbenchState", req->path, body,
                                      request_hash, &replay, out, e);
    if (st == BC_OK && !replay) {
        char id[37] = {0}, digest[65] = {0}, now[32] = {0};
        st = bc_api_new_id(id, e);
        if (st == BC_OK && !bc_api_timestamp(now)) st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
        if (d) yyjson_mut_doc_set_root(d, v);
        bool ok = v && bc_api_put_string(d, v, "id", id) &&
            bc_api_put_string(d, v, "project_id", project) && bc_api_put_string(d, v, "workspace_id", s->workspace) &&
            bc_api_put_string(d, v, "created_at", now) && bc_api_put_string(d, v, "created_by", s->subject) &&
            yyjson_mut_obj_add_true(d, v, "candidate_only") &&
            bc_api_copy_member(d, v, "state_artifact", body) && bc_api_copy_member(d, v, "artifacts", body);
        if (st == BC_OK) st = ok ? bc_api_seal(d, digest, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "WORKBENCH_MEMORY");
        BcString bytes = {0};
        if (st == BC_OK) st = bc_api_serialize(d, &bytes, e);
        BcRecordRef next = {"epd_rt", "WorkbenchSnapshot", id, digest, "record"};
        BcRecordRef expected = {"epd_rt", "WorkbenchSnapshot", text(previous, "id"), text(previous, "content_hash"), "record"};
        if (st == BC_OK) st = bc_store_record_put(s, project, &next, (BcStringView){bytes.data, bytes.len}, e);
        if (st == BC_OK) st = bc_store_head_cas(s, project, &slot, yyjson_is_null(previous) ? NULL : &expected, &next, e);
        if (st == BC_OK) st = response(d, project, 200, out, e);
        if (st == BC_OK) st = bc_store_idempotency_finish(s, "saveWorkbenchState", req->path,
            req->idempotency_key, request_hash, 200, (BcStringView){out->body.data, out->body.len}, e);
        bc_string_free(&bytes); yyjson_mut_doc_free(d);
    }
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&current);
    return st;
}
