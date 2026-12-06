#define _POSIX_C_SOURCE 200809L
#include "ifc_replacements.h"
#include "bc/ifc_replacement.h"
#include "internal.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct {
    const char *operation, *input, *output;
} Action;
static const Action actions[] = {
    {"createIfcReplacementPreview", "ReplacementPreviewInput", "ReplacementPreview"},
    {"proposeIfcIdentityMapping", "IdentityMappingInput", "IdentityMappingRevision"},
    {"confirmIfcIdentityMapping", "MappingConfirmInput", "IdentityMappingRevision"},
    {"commitIfcReplacement", "ReplacementCommitInput", "AsyncOperation"}};
static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *s = yyjson_obj_get(v, key);
    return yyjson_is_str(s) && !memchr(yyjson_get_str(s), 0, yyjson_get_len(s)) ? yyjson_get_str(s) : "";
}
static const char *value_hash(yyjson_val *v) {
    return yyjson_obj_get(v, "preview_hash") ? text(v, "preview_hash") : text(v, "content_hash");
}
static const Action *action(const char *operation) {
    for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); ++i)
        if (!strcmp(operation, actions[i].operation))
            return actions + i;
    return NULL;
}
static void headers(const char *definition, yyjson_val *v, BcApiResponse *out) {
    const char *path = !strcmp(definition, "ReplacementPreview")        ? "replacement-previews"
                       : !strcmp(definition, "IdentityMappingRevision") ? "identity-mappings"
                                                                        : "replacement-receipts";
    (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", value_hash(v));
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", text(v, "project_id"));
    (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/ifc/0.1.0/%s/%s", path,
                   text(v, "id"));
}
static BcStatus expected(const BcApiRequest *req, char hash[65], BcError *e) {
    if (!req->if_match || strlen(req->if_match) != 66 || req->if_match[0] != '"' || req->if_match[65] != '"')
        return bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    for (size_t i = 0; i < 64; ++i) {
        char c = req->if_match[i + 1];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_INVALID");
        hash[i] = c;
    }
    hash[64] = 0;
    return BC_OK;
}
static BcStatus metadata(BcIfcReplacementMetadata *m, char id[37], char now[32], char expires[32],
                         BcError *e) {
    BcStatus st = bc_api_new_id(id, e);
    time_t stamp = time(NULL);
    struct tm utc;
    if (st == BC_OK &&
        (stamp == (time_t)-1 || !bc_api_timestamp(now) || !gmtime_r(&(time_t){stamp + 3600}, &utc) ||
         !strftime(expires, 32, "%Y-%m-%dT%H:%M:%SZ", &utc)))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (st == BC_OK)
        *m = (BcIfcReplacementMetadata){id, now, expires};
    return st;
}
BcStatus bc_api_ifc_replacement_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                     const BcApiRequest *req, const char *definition, const char *id,
                                     BcApiResponse *out, BcError *e) {
    if (!cfg || !cfg->artifacts || !req || req->query_count || !bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "IFC_REPLACEMENT_READ_ARGUMENT");
    BcJson result = {0};
    BcStatus st = bc_ifc_replacement_get(s, schemas, cfg->artifacts, definition, id, &result,
                                         out->authorized_project, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "ifc_rt", definition, &result, 200, out, e);
    if (st == BC_OK)
        headers(definition, yyjson_doc_get_root(result.doc), out);
    bc_json_free(&result);
    return st;
}
static BcStatus repeated(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const Action *a,
                         yyjson_val *original_input, BcApiResponse *out, BcError *e) {
    BcJson old = {0}, verified = {0};
    BcStatus st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &old, e);
    yyjson_val *v = yyjson_doc_get_root(old.doc);
    bool async = !strcmp(a->output, "AsyncOperation");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, async ? "base" : "ifc_rt", a->output, v, e);
    if (async) {
        const char *id = text(v, "job_id");
        if (st == BC_OK)
            st = bc_base_import_job_access(s, id, e);
        if (st == BC_OK)
            st = bc_api_job_access(s, id, out->authorized_project, e);
        /* Reached only after bc_api_replay matched the exact validated
         * original command. Reauthorize its immutable mapping's captured
         * EPD/source custody alongside old/new import grants. Historical
         * replay must not resolve a newer programme status or transfer. */
        yyjson_val *mapping = yyjson_obj_get(original_input, "confirmed_mapping_revision");
        if (st == BC_OK && yyjson_is_obj(mapping)) {
            char project[37] = {0};
            st = bc_ifc_replacement_get(s, schemas, cfg->artifacts, "IdentityMappingRevision",
                                        text(mapping, "id"), &verified, project, e);
            yyjson_val *captured = yyjson_doc_get_root(verified.doc);
            if (st == BC_OK && (strcmp(project, out->authorized_project) ||
                                strcmp(text(mapping, "id"), text(captured, "id")) ||
                                strcmp(text(mapping, "content_hash"), value_hash(captured))))
                st = bc_api_error(e, BC_STORAGE_FAILURE, "IFC_REPLACEMENT_REPLAY_MAPPING_PIN");
        }
        yyjson_mut_doc *d = st == BC_OK ? yyjson_doc_mut_copy(old.doc, NULL) : NULL;
        if (st == BC_OK &&
            (!d || !yyjson_mut_obj_put(yyjson_mut_doc_get_root(d), yyjson_mut_str(d, "replayed"),
                                       yyjson_mut_bool(d, true))))
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "IFC_REPLACEMENT_MEMORY");
        if (st == BC_OK) {
            bc_string_free(&out->body);
            st = bc_api_mut_response(schemas, "AsyncOperation", d, 202, out, e);
        }
        if (st == BC_OK)
            (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", id);
        yyjson_mut_doc_free(d);
    } else {
        if (st == BC_OK)
            st = bc_ifc_replacement_get(s, schemas, cfg->artifacts, a->output, text(v, "id"), &verified,
                                        out->authorized_project, e);
        if (st == BC_OK && strcmp(value_hash(v), value_hash(yyjson_doc_get_root(verified.doc))))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "IFC_REPLACEMENT_REPLAY_PIN");
        if (st == BC_OK)
            headers(a->output, yyjson_doc_get_root(verified.doc), out);
    }
    bc_json_free(&old);
    bc_json_free(&verified);
    return st;
}
BcStatus bc_api_ifc_replacement_write(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                      const BcApiRequest *req, const char *operation, const char *target,
                                      yyjson_val *input, BcApiResponse *out, BcError *e) {
    const Action *a = operation ? action(operation) : NULL;
    if (!cfg || !cfg->artifacts || !req || req->query_count || !bc_api_identifier(target) || !a)
        return bc_api_error(e, BC_INVALID_INPUT, "IFC_REPLACEMENT_WRITE_ARGUMENT");
    bool commit = !strcmp(operation, "commitIfcReplacement"),
         confirm = !strcmp(operation, "confirmIfcIdentityMapping"),
         preview = !strcmp(operation, "createIfcReplacementPreview");
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK && (confirm || commit))
        st = bc_store_require_role(s, BC_ROLE_REVIEWER, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "ifc_rt", a->input, input, e);
    char match[65] = {0}, request_hash[65] = {0};
    bool replayed = false;
    if (st == BC_OK)
        st = expected(req, match, e);
    if (st == BC_OK)
        st = bc_api_replay(s, req, operation, req->path, input, request_hash, &replayed, out, e);
    if (st == BC_OK && replayed)
        return repeated(cfg, s, schemas, a, input, out, e);
    BcJson current = {0}, source = {0}, result = {0};
    if (st == BC_OK && preview)
        st = bc_api_project_guard(s, req, target, true, &current, e);
    if (st == BC_OK && preview) {
        yyjson_val *before = yyjson_doc_get_root(current.doc),
                   *pin = yyjson_obj_get(input, "expected_project_revision");
        if (strcmp(text(before, "id"), text(pin, "id")) ||
            strcmp(text(before, "content_hash"), text(pin, "content_hash")))
            st = bc_api_error(e, BC_CONFLICT, "STALE_PROJECT");
    }
    if (st == BC_OK && !preview)
        st = bc_ifc_replacement_get(s, schemas, cfg->artifacts,
                                    confirm ? "IdentityMappingRevision" : "ReplacementPreview", target,
                                    &source, out->authorized_project, e);
    if (st == BC_OK && !preview) {
        yyjson_val *v = yyjson_doc_get_root(source.doc);
        const char *hash =
            commit ? text(yyjson_obj_get(v, "source_project_revision"), "content_hash") : value_hash(v);
        if (strcmp(match, hash))
            st = bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
    }
    char id[37] = {0}, now[32] = {0}, expires[32] = {0};
    BcIfcReplacementMetadata m = {0};
    if (st == BC_OK)
        st = metadata(&m, id, now, expires, e);
    if (st == BC_OK && preview)
        st = bc_ifc_replacement_preview_create(s, schemas, cfg->artifacts, target, input, &m, &result, e);
    else if (st == BC_OK && confirm)
        st = bc_ifc_identity_mapping_confirm(s, schemas, cfg->artifacts, target, input, &m, &result, e);
    else if (st == BC_OK && !commit)
        st = bc_ifc_identity_mapping_create(s, schemas, cfg->artifacts, target, input, &m, &result, e);
    if (st == BC_OK && commit) {
        char accepted[37] = {0}, project[37] = {0};
        st = bc_api_new_id(accepted, e);
        if (st == BC_OK)
            st = bc_api_new_id(project, e);
        BcBaseImportCommitMetadata cm = {id, accepted, project, now};
        BcJobsConfig jobs = {.database_connection = cfg->database_connection,
                             .workspace_id = cfg->workspace_id,
                             .artifacts = cfg->artifacts,
                             .max_attempts = cfg->max_job_attempts ? cfg->max_job_attempts : 3};
        if (st == BC_OK)
            st = bc_ifc_replacement_commit_enqueue(s, schemas, &jobs, target, req->idempotency_key, match,
                                                   input, &cm, &result, e);
    }
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, commit ? "base" : "ifc_rt", a->output, &result,
                                      commit ? 202u : 201u, out, e);
    if (st == BC_OK && commit)
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/jobs/%s", id);
    else if (st == BC_OK)
        headers(a->output, yyjson_doc_get_root(result.doc), out);
    if (st == BC_OK)
        st =
            bc_store_idempotency_finish(s, operation, req->path, req->idempotency_key, request_hash,
                                        commit ? 202 : 201, (BcStringView){out->body.data, out->body.len}, e);
    bc_json_free(&current);
    bc_json_free(&source);
    bc_json_free(&result);
    return st;
}
