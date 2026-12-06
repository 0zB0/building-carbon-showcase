#define _POSIX_C_SOURCE 200809L
#include "source_urls.h"
#include "bc/canonical.h"
#include "bc/source_retrieval.h"
#include "internal.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *s = yyjson_obj_get(v, key);
    return yyjson_is_str(s) && !memchr(yyjson_get_str(s), 0, yyjson_get_len(s)) ? yyjson_get_str(s) : "";
}
static double clock_now(void) {
    struct timespec value;
    return clock_gettime(CLOCK_MONOTONIC, &value) ? -1 : (double)value.tv_sec + (double)value.tv_nsec / 1e9;
}
static BcStatus freeze(yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcString bytes = {0};
    BcStatus st = bc_api_serialize(d, &bytes, e);
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, out, e);
    bc_string_free(&bytes);
    return st;
}
static BcStatus receipt(BcStore *s, BcSchemaRegistry *schemas, const char *project, const char *id,
                        yyjson_val *metadata, BcJson *out, BcError *e) {
    char now[32], hash[65];
    if (!bc_api_timestamp(now))
        return bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && bc_api_put_string(d, v, "id", id) &&
              bc_api_put_string(d, v, "workspace_id", s->workspace) &&
              bc_api_put_string(d, v, "project_id", project) && bc_api_put_string(d, v, "created_at", now) &&
              bc_api_put_string(d, v, "created_by", s->subject) &&
              bc_api_put_string(d, v, "source_document_id", id) &&
              bc_api_put_string(d, v, "source_content_hash", text(metadata, "sha256")) &&
              yyjson_mut_obj_add_val(d, v, "retrieval", yyjson_val_mut_copy(d, metadata));
    if (d)
        yyjson_mut_doc_set_root(d, v);
    BcStatus st = ok ? bc_api_seal(d, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "SOURCE_RECEIPT_MEMORY");
    if (st == BC_OK)
        st = freeze(d, out, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "source_rt", "Receipt", yyjson_doc_get_root(out->doc), e);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus bc_api_source_urls_resolve(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                    const char *project, yyjson_val *request, BcBaseImportSource sources[8],
                                    char media[8][80], char ids[8][37], BcJson receipts[8],
                                    BcJson *normalized, BcError *e) {
    yyjson_val *source_list = yyjson_obj_get(request, "sources");
    size_t count = yyjson_arr_size(source_list), total = 0;
    if (!count || count > 8 || !cfg->artifacts)
        return bc_api_error(e, BC_INVALID_INPUT, "SOURCE_URL_ARGUMENT");
    bool remote = false;
    for (size_t i = 0; i < count; ++i) {
        bool url = !strcmp(text(yyjson_arr_get(source_list, i), "kind"), "remote_url");
        remote = remote || url;
        if (!url) {
            if (!sources[i].artifact.byte_length ||
                sources[i].artifact.byte_length > BC_SOURCE_MAX_BYTES - total)
                return bc_api_error(e, BC_RESOURCE_LIMIT, "IMPORT_SOURCE_LIMIT");
            total += (size_t)sources[i].artifact.byte_length;
        }
    }
    if (!remote)
        return BC_OK;
    if (!cfg->source_fetcher_spool_root || !*cfg->source_fetcher_spool_root)
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_UNAVAILABLE");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_val_mut_copy(d, request) : NULL;
    yyjson_mut_val *list = root ? yyjson_mut_obj_get(root, "sources") : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, root);
    BcStatus st = list ? BC_OK : bc_api_error(e, BC_OUT_OF_MEMORY, "SOURCE_RECEIPT_MEMORY");
    double began = clock_now(), deadline = began + 20.;
    if (st == BC_OK && began < 0)
        st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CLOCK_UNAVAILABLE");
    for (size_t i = 0; st == BC_OK && i < count; ++i) {
        yyjson_val *source = yyjson_arr_get(source_list, i);
        if (strcmp(text(source, "kind"), "remote_url"))
            continue;
        double remaining = deadline - clock_now();
        if (remaining < 1. || total >= BC_SOURCE_MAX_BYTES) {
            st = bc_api_error(e, BC_RESOURCE_LIMIT,
                              remaining < 1. ? "SOURCE_RETRIEVAL_TIMEOUT" : "IMPORT_SOURCE_LIMIT");
            break;
        }
        BcSourceRetrievalConfig config = {cfg->source_fetcher_spool_root};
        BcSourceRetrievalLimits limits = {BC_SOURCE_MAX_BYTES - total, (unsigned)remaining, NULL};
        BcSourceRetrievalResult fetched = {0};
        st = bc_source_retrieve(s->allocator, schemas, &config, text(source, "url"), &limits, &fetched, e);
        yyjson_val *meta = yyjson_doc_get_root(fetched.metadata.doc);
        if (st == BC_OK && clock_now() > deadline)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "SOURCE_RETRIEVAL_TIMEOUT");
        const char *expected = text(source, "expected_hash"), *type = text(meta, "media_type");
        if (st == BC_OK && *expected && strcmp(expected, text(meta, "sha256")))
            st = bc_api_error(e, BC_CONFLICT, "SOURCE_EXPECTED_HASH_MISMATCH");
        if (st == BC_OK && (!*type || strlen(type) > 79))
            st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_MEDIA_TYPE_UNSUPPORTED");
        if (st == BC_OK)
            st = bc_api_new_id(ids[i], e);
        if (st == BC_OK)
            st = bc_artifact_put(cfg->artifacts, fetched.bytes.data, fetched.bytes.len, &sources[i].artifact,
                                 e);
        if (st == BC_OK) {
            (void)snprintf(media[i], 80, "%s", type);
            sources[i].artifact_id = ids[i];
            sources[i].media_type = media[i];
            sources[i].uploaded = true;
            total += fetched.bytes.len;
            st = receipt(s, schemas, project, ids[i], meta, &receipts[i], e);
        }
        yyjson_mut_val *stored = st == BC_OK ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK && !(stored && bc_api_put_string(d, stored, "kind", "stored_artifact") &&
                             bc_api_put_string(d, stored, "artifact_id", ids[i]) &&
                             bc_api_put_string(d, stored, "content_hash", sources[i].artifact.sha256) &&
                             yyjson_mut_arr_replace(list, i, stored)))
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "SOURCE_RECEIPT_MEMORY");
        bc_source_retrieval_result_free(&fetched);
    }
    if (st == BC_OK)
        st = freeze(d, normalized, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "ImportRequest", yyjson_doc_get_root(normalized->doc), e);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus bc_api_source_urls_publish(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                    const char *import, const BcBaseImportSource sources[8], size_t count,
                                    BcJson receipts[8], BcError *e) {
    BcJson intent = {0};
    char scope[37];
    BcStatus st = BC_OK;
    for (size_t i = 0; st == BC_OK && i < count; ++i) {
        if (receipts[i].doc)
            continue;
        PGresult *r = NULL;
        st = bc_api_db_query(s,
                             "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND "
                             "project_id=$2::uuid AND namespace='base' AND kind='SourceRetrievalReceipt' AND "
                             "id=$3::uuid LIMIT 2",
                             3, (const char *[]){s->workspace, project, sources[i].artifact_id}, &r, e);
        if (st == BC_OK && PQntuples(r) > 1)
            st = bc_api_error(e, BC_CONFLICT, "SOURCE_RECEIPT_AMBIGUOUS");
        if (st == BC_OK && PQntuples(r) == 1)
            st = bc_api_bytea_json(r, 0, 0, &receipts[i], e);
        PQclear(r);
    }
    if (st == BC_OK)
        st = bc_api_record_lookup(s, "base", "SourceImportIntent", import, &intent, scope, e);
    if (st == BC_OK && strcmp(scope, project))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "SOURCE_RECEIPT_PROJECT_MISMATCH");
    yyjson_val *input = yyjson_doc_get_root(intent.doc);
    BcRecordRef from = {"base", "SourceImportIntent", import, text(input, "content_hash"), "record"};
    for (size_t i = 0; st == BC_OK && i < count; ++i) {
        if (!receipts[i].doc)
            continue;
        yyjson_val *v = yyjson_doc_get_root(receipts[i].doc);
        st = bc_schema_validate(schemas, "source_rt", "Receipt", v, e);
        char hash[65];
        if (st == BC_OK)
            st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
        if (st == BC_OK &&
            (strcmp(hash, text(v, "content_hash")) || strcmp(text(v, "id"), sources[i].artifact_id) ||
             strcmp(text(v, "source_document_id"), sources[i].artifact_id) ||
             strcmp(text(v, "source_content_hash"), sources[i].artifact.sha256) ||
             strcmp(text(v, "workspace_id"), s->workspace) || strcmp(text(v, "project_id"), project)))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "SOURCE_RECEIPT_BINDING_INVALID");
        BcString bytes = {0};
        if (st == BC_OK)
            st = bc_canonical_encode(s->allocator, BC_CANONICAL_BASE, v, NULL, &bytes, e);
        BcRecordRef to = {"base", "SourceRetrievalReceipt", text(v, "id"), text(v, "content_hash"), "record"};
        if (st == BC_OK)
            st = bc_store_record_put(s, project, &to, (BcStringView){bytes.data, bytes.len}, e);
        if (st == BC_OK)
            st = bc_store_link(s, project, &from, "source_retrieval", &to, e);
        bc_string_free(&bytes);
    }
    bc_json_free(&intent);
    return st;
}
BcStatus bc_api_source_retrieval_get(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                     const BcApiRequest *req, const char *id, BcApiResponse *out,
                                     BcError *e) {
    if (req->query_count || !cfg->artifacts)
        return bc_api_error(e, BC_INVALID_INPUT, "SOURCE_RECEIPT_ARGUMENT");
    BcJson value = {0};
    char project[37];
    BcStatus st = bc_api_record_lookup(s, "base", "SourceRetrievalReceipt", id, &value, project, e);
    yyjson_val *v = yyjson_doc_get_root(value.doc), *meta = yyjson_obj_get(v, "retrieval");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "source_rt", "Receipt", v, e);
    if (st == BC_OK &&
        (strcmp(text(v, "workspace_id"), s->workspace) || strcmp(text(v, "project_id"), project) ||
         strcmp(text(v, "source_document_id"), id) || strcmp(text(v, "id"), id) ||
         strcmp(text(v, "source_content_hash"), text(meta, "sha256"))))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "SOURCE_RECEIPT_BINDING_INVALID");
    PGresult *rows = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "SELECT a.byte_length::text FROM carbon.artifacts a JOIN carbon.projects p ON "
            "(p.workspace_id,p.id)=(a.workspace_id,a.project_id) AND NOT p.archived WHERE "
            "a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 AND "
            "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE "
            "(g.workspace_id,g.project_id,g.artifact_id)=(a.workspace_id,a.project_id,a.id) AND "
            "g.actor_iss=$5 AND g.actor_sub=$6 AND g.active)) FOR SHARE OF a",
            6, (const char *[]){s->workspace, project, id, text(meta, "sha256"), s->issuer, s->subject},
            &rows, e);
    BcArtifact artifact = {0};
    BcStringView length = bc_json_number(yyjson_obj_get(meta, "byte_length"));
    if (st == BC_OK && (PQntuples(rows) != 1 || strlen(PQgetvalue(rows, 0, 0)) != length.len ||
                        memcmp(PQgetvalue(rows, 0, 0), length.data, length.len)))
        st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    if (st == BC_OK) {
        for (size_t i = 0; i < length.len; ++i)
            artifact.byte_length = artifact.byte_length * 10u + (unsigned)(length.data[i] - '0');
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", text(meta, "sha256"));
        int fd = -1;
        st = bc_artifact_open_verified(cfg->artifacts, &artifact, &fd, e);
        if (fd >= 0)
            (void)close(fd);
    }
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "source_rt", "Receipt", &value, 200, out, e);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", text(v, "content_hash"));
    }
    PQclear(rows);
    bc_json_free(&value);
    return st;
}
BcStatus bc_api_source_retrieval_capabilities(const BcApiConfig *cfg, BcSchemaRegistry *schemas,
                                              const BcApiRequest *req, BcApiResponse *out, BcError *e) {
    if (req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    /* Capability reflects an existing correctly owned socket. Actual request
     * rechecks peer credentials/deadlines and can still report a busy helper. */
    bool available = false;
    const char *root = cfg->source_fetcher_spool_root;
    char path[108];
    struct stat directory, entry;
    if (root && root[0] == '/' && strlen(root) <= 90 && !lstat(root, &directory) &&
        S_ISDIR(directory.st_mode) && directory.st_uid == geteuid() && (directory.st_mode & 0777) == 0700) {
        int n = snprintf(path, sizeof(path), "%s/fetch.sock", root);
        available = n > 0 && (size_t)n < sizeof(path) && !lstat(path, &entry) && S_ISSOCK(entry.st_mode) &&
                    entry.st_uid == geteuid() && (entry.st_mode & 0777) == 0600;
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *protocols = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && protocols && yyjson_mut_obj_add_bool(d, v, "available", available) &&
              yyjson_mut_obj_add_uint(d, v, "max_source_bytes", BC_SOURCE_MAX_BYTES) &&
              yyjson_mut_obj_add_uint(d, v, "max_redirects", 3) &&
              yyjson_mut_arr_add_str(d, protocols, "http") && yyjson_mut_arr_add_str(d, protocols, "https") &&
              yyjson_mut_obj_add_val(d, v, "protocols", protocols);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    BcStatus st = ok ? bc_api_mut_response_for(schemas, "source_rt", "Capabilities", d, 200, out, e)
                     : bc_api_error(e, BC_OUT_OF_MEMORY, "SOURCE_RECEIPT_MEMORY");
    yyjson_mut_doc_free(d);
    return st;
}
