#include "internal.h"
#include "ifc_replacement_internal.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

BcStatus bi_error(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Source import could not be completed");
}
const char *bi_text(yyjson_val *v, const char *key) {
    yyjson_val *s = yyjson_obj_get(v, key);
    return yyjson_is_str(s) && !memchr(yyjson_get_str(s), 0, yyjson_get_len(s)) ? yyjson_get_str(s) : "";
}
bool bi_id(const char *s) {
    if (!s || strlen(s) != 36)
        return false;
    for (size_t i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-')
                return false;
        } else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    }
    return true;
}
bool bi_hash(const char *s) {
    if (!s || strlen(s) != 64)
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    return true;
}
BcStatus bi_sql(BcStore *s, const char *sql, int n, const char *const *p, const int *lengths,
                const int *formats, PGresult **out, BcError *e) {
    *out = NULL;
    if (!s || !s->authorized || !s->in_transaction)
        return bi_error(e, BC_INVALID_INPUT, "DB_AUTHORIZATION_REQUIRED");
    PGresult *r = PQexecParams(s->connection, sql, n, NULL, p, lengths, formats, 0);
    if (!r || (PQresultStatus(r) != PGRES_TUPLES_OK && PQresultStatus(r) != PGRES_COMMAND_OK)) {
        const char *state = r ? PQresultErrorField(r, PG_DIAG_SQLSTATE) : NULL;
        bool retry = state && (!strcmp(state, "40001") || !strcmp(state, "40P01") || !strcmp(state, "55P03"));
        PQclear(r);
        return bi_error(e, retry ? BC_CONFLICT : BC_STORAGE_FAILURE,
                        retry ? "DB_RETRY_TRANSACTION" : "DATABASE_UNAVAILABLE");
    }
    *out = r;
    return BC_OK;
}
yyjson_mut_doc *bi_doc(BcAllocator *a) {
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    return yyjson_mut_doc_new(&alc);
}
bool bi_string(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, const char *s) {
    return s && yyjson_mut_obj_add_strcpy(d, v, key, s);
}
bool bi_copy(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, yyjson_val *s) {
    return s && yyjson_mut_obj_add_val(d, v, key, yyjson_val_mut_copy(d, s));
}
BcStatus bi_bytes(BcAllocator *a, yyjson_val *v, size_t limit, BcString *out, BcError *e) {
    *out = (BcString){0};
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    size_t n = 0;
    char *bytes = yyjson_val_write_opts(v, 0, &alc, &n, NULL);
    if (!bytes)
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (n > limit) {
        bc_free(a, bytes);
        return bi_error(e, BC_RESOURCE_LIMIT, "IMPORT_DOCUMENT_LIMIT");
    }
    *out = (BcString){bytes, n, a};
    return BC_OK;
}
BcStatus bi_freeze(BcAllocator *a, yyjson_mut_doc *d, yyjson_mut_val *v, size_t limit, BcJson *out,
                   BcError *e) {
    *out = (BcJson){0};
    if (!d || !v)
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_set_root(d, v);
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    size_t n = 0;
    char *bytes = yyjson_mut_write_opts(d, 0, &alc, &n, NULL);
    if (!bytes)
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    BcJsonLimits limits = bc_json_limits();
    limits.max_bytes = limit;
    BcStatus status = bc_json_parse(a, bytes, n, &limits, out, e);
    bc_free(a, bytes);
    return status;
}
BcStatus bi_seal(BcAllocator *a, yyjson_mut_doc *d, yyjson_mut_val *v, const char *member,
                 const char *projection, BcJson *out, BcError *e) {
    BcJson tmp = {0};
    char hash[65];
    BcStatus status = bi_freeze(a, d, v, BC_BASE_IMPORT_SOURCE_BYTES, &tmp, e);
    if (status == BC_OK)
        status = bc_canonical_digest(a, BC_CANONICAL_BASE, yyjson_doc_get_root(tmp.doc), projection, hash, e);
    bc_json_free(&tmp);
    if (status == BC_OK && !yyjson_mut_obj_put(v, yyjson_mut_str(d, member), yyjson_mut_strcpy(d, hash)))
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bi_freeze(a, d, v, BC_BASE_IMPORT_SOURCE_BYTES, out, e);
    return status;
}
BcStatus bi_bytea(BcStore *s, PGresult *r, int row, int col, BcJson *out, BcError *e) {
    size_t n = 0;
    unsigned char *b = PQunescapeBytea((unsigned char *)PQgetvalue(r, row, col), &n);
    if (!b)
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    BcStatus status = bc_json_parse(s->allocator, (char *)b, n, NULL, out, e);
    PQfreemem(b);
    return status;
}
BcStatus bi_record(BcStore *s, const char *project, const char *kind, yyjson_val *v, const char *projection,
                   BcError *e) {
    const char *member = !strcmp(projection, "preview") ? "preview_hash" : "content_hash";
    BcRecordRef ref = {"base", kind, bi_text(v, "id"), bi_text(v, member), projection};
    BcString bytes = {0};
    BcStatus status = bi_bytes(s->allocator, v, BC_BASE_IMPORT_SOURCE_BYTES, &bytes, e);
    if (status == BC_OK)
        status = bc_store_record_put(s, project, &ref, (BcStringView){bytes.data, bytes.len}, e);
    bc_string_free(&bytes);
    return status;
}
BcStatus bi_lock_project(BcStore *s, const char *project, BcError *e) {
    const char *p[] = {s->workspace, project};
    PGresult *r = NULL;
    BcStatus status =
        bi_sql(s,
               "SELECT 1 FROM carbon.heads h JOIN carbon.projects p "
               "ON(p.workspace_id,p.id)=(h.workspace_id,h.project_id) WHERE h.workspace_id=$1::uuid AND "
               "h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='project' AND "
               "h.slot_id=$2::uuid AND NOT p.archived FOR UPDATE OF h",
               2, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(r);
    return status;
}
BcStatus bi_project(BcStore *s, const char *project, BcJson *out, BcError *e) {
    BcSlot slot = {"base", "project", project};
    BcString raw = {0};
    BcStatus status = bc_store_head_get(s, project, &slot, &raw, e);
    if (status == BC_OK)
        status = bc_json_parse(s->allocator, raw.data, raw.len, NULL, out, e);
    bc_string_free(&raw);
    return status;
}
BcStatus bi_actor(BcStore *s, const BcClaimedJob *j, BcError *e) {
    BcActorScope actor = {j->workspace, j->issuer, j->subject};
    return bc_store_begin(s, &actor, BC_ROLE_EDITOR, e);
}
BcStatus bi_sources_acl(BcStore *s, const char *project, const char *import, BcError *e) {
    const char *p[] = {s->workspace, project, import, s->issuer, s->subject};
    PGresult *r = NULL;
    BcStatus status = bi_sql(
        s,
        "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$4 AND actor_sub=$5 AND active FOR "
        "SHARE), pinned AS MATERIALIZED(SELECT a.id,a.sha256,a.byte_length,a.visibility FROM "
        "carbon.artifacts a "
        "JOIN carbon.base_import_sources x "
        "ON(a.workspace_id,a.project_id,a.id)=(x.workspace_id,x.project_id,x.artifact_id) "
        "WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.import_id=$3::uuid FOR SHARE OF a) "
        "SELECT count(*),count(*) FILTER(WHERE a.sha256=x.sha256 AND a.byte_length=x.byte_length AND "
        "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id))) FROM "
        "carbon.base_import_sources x LEFT JOIN pinned a ON a.id=x.artifact_id WHERE "
        "x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.import_id=$3::uuid",
        5, p, NULL, NULL, &r, e);
    if (status == BC_OK &&
        (!strcmp(PQgetvalue(r, 0, 0), "0") || strcmp(PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1))))
        status = bi_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    PQclear(r);
    if (status == BC_OK)
        status = bi_epd_contexts_access(s, project, import, e);
    if (status == BC_OK)
        status = bi_ifc_replacement_access(s, NULL, project, import, e);
    return status;
}
BcStatus bi_sources_verify(BcStore *s, BcArtifactStore *fs, const char *project, const char *import,
                           BcError *e) {
    BcStatus status = bi_sources_acl(s, project, import, e);
    PGresult *r = NULL;
    const char *p[] = {s->workspace, project, import};
    if (status == BC_OK)
        status =
            bi_sql(s,
                   "SELECT sha256,byte_length::text FROM carbon.base_import_sources WHERE "
                   "workspace_id=$1::uuid AND project_id=$2::uuid AND import_id=$3::uuid ORDER BY ordinal",
                   3, p, NULL, NULL, &r, e);
    for (int i = 0; status == BC_OK && i < PQntuples(r); i++) {
        BcArtifact a = {0};
        (void)snprintf(a.sha256, sizeof(a.sha256), "%s", PQgetvalue(r, i, 0));
        a.byte_length = strtoull(PQgetvalue(r, i, 1), NULL, 10);
        int fd = -1;
        status = bc_artifact_open_verified(fs, &a, &fd, e);
        if (fd >= 0)
            (void)close(fd);
    }
    PQclear(r);
    if (status == BC_OK)
        status = bi_ifc_replacement_access(s, fs, project, import, e);
    return status;
}
BcStatus bi_async(BcStore *s, BcSchemaRegistry *schemas, const char *job, const char *operation, BcJson *out,
                  BcError *e) {
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    char url[80], events[90];
    (void)snprintf(url, sizeof(url), "/api/v1/jobs/%s", job);
    (void)snprintf(events, sizeof(events), "%s/events", url);
    bool ok = v && bi_string(d, v, "job_id", job) && bi_string(d, v, "operation", operation) &&
              bi_string(d, v, "state", "queued") && bi_string(d, v, "job_url", url) &&
              bi_string(d, v, "events_url", events) && yyjson_mut_obj_add_bool(d, v, "replayed", false);
    BcStatus status = ok ? bi_freeze(s->allocator, d, v, 65536, out, e)
                         : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "AsyncOperation", yyjson_doc_get_root(out->doc), e);
    yyjson_mut_doc_free(d);
    return status;
}
BcStatus bi_uuid(const char *ns, const char *name, char out[37], BcError *e) {
    if (!bi_id(ns) || !name || strlen(name) > 4096)
        return bi_error(e, BC_INVALID_INPUT, "IMPORT_RECORD_ID");
    unsigned char id[16], digest[20];
    size_t n = 0;
    unsigned x = 0;
    for (const char *p = ns; *p; p++)
        if (*p != '-') {
            unsigned value = *p >= 'a' ? (unsigned)(*p - 'a' + 10) : (unsigned)(*p - '0');
            x = (x << 4) | value;
            if (++n % 2 == 0)
                id[n / 2 - 1] = (unsigned char)x;
        }
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx)
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    unsigned length = 0;
    bool ok = EVP_DigestInit_ex(ctx, EVP_sha1(), NULL) == 1 && EVP_DigestUpdate(ctx, id, sizeof(id)) == 1 &&
              EVP_DigestUpdate(ctx, name, strlen(name)) == 1 &&
              EVP_DigestFinal_ex(ctx, digest, &length) == 1 && length == 20;
    EVP_MD_CTX_free(ctx);
    if (!ok)
        return bi_error(e, BC_CAPABILITY_UNAVAILABLE, "UUID_V5_UNAVAILABLE");
    digest[6] = (unsigned char)((digest[6] & 15u) | 80u);
    digest[8] = (unsigned char)((digest[8] & 63u) | 128u);
    static const char hex[] = "0123456789abcdef";
    size_t o = 0;
    for (size_t i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            out[o++] = '-';
        out[o++] = hex[digest[i] >> 4];
        out[o++] = hex[digest[i] & 15u];
    }
    out[o] = 0;
    return BC_OK;
}
BcStatus bi_issue(yyjson_mut_doc *d, yyjson_mut_val *issues, const char *code, const char *severity,
                  const char *path, const char *detail, const char *action, BcError *e) {
    yyjson_mut_val *v = yyjson_mut_obj(d);
    return v && bi_string(d, v, "code", code) && bi_string(d, v, "severity", severity) &&
                   bi_string(d, v, "path", path) && bi_string(d, v, "detail", detail) &&
                   bi_string(d, v, "allowed_next_action", action) && yyjson_mut_arr_append(issues, v)
               ? BC_OK
               : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
}
bool bi_stopped(const BcWorkerConfig *c, atomic_bool *stopped) {
    return (c->stop && atomic_load(c->stop)) || (stopped && atomic_load(stopped));
}
