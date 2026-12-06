#include "epd_contexts.h"
#include "internal.h"
#include <stdio.h>
#include <string.h>

static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *value = yyjson_obj_get(v, key);
    return yyjson_is_str(value) && !memchr(yyjson_get_str(value), 0, yyjson_get_len(value))
               ? yyjson_get_str(value)
               : "";
}
static BcStatus replay_access(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas, BcApiResponse *out,
                              BcError *e) {
    BcJson previous = {0};
    BcStatus st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &previous, e);
    yyjson_val *v = yyjson_doc_get_root(previous.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "ContextDetails", v, e);
    if (st == BC_OK)
        st = bc_epd_context_access(s, schemas, c->artifacts, text(yyjson_obj_get(v, "context"), "id"),
                                   out->authorized_project, e);
    if (st == BC_OK) {
        (void)snprintf(out->etag, sizeof(out->etag), "%s", text(v, "review_etag"));
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/epd/0.1.0/contexts/%s",
                       text(yyjson_obj_get(v, "context"), "id"));
    }
    bc_json_free(&previous);
    return st;
}
static BcStatus response(BcSchemaRegistry *schemas, BcJson *details, unsigned code, BcApiResponse *out,
                         BcError *e) {
    BcStatus st = bc_api_json_response_for(schemas, "epd_rt", "ContextDetails", details, code, out, e);
    if (st == BC_OK) {
        yyjson_val *v = yyjson_doc_get_root(details->doc);
        (void)snprintf(out->etag, sizeof(out->etag), "%s", text(v, "review_etag"));
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/epd/0.1.0/contexts/%s",
                       text(yyjson_obj_get(v, "context"), "id"));
    }
    return st;
}
BcStatus bc_api_epd_contexts(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                             const BcApiRequest *req, const char *project_id, yyjson_val *body,
                             BcApiResponse *out, BcError *e) {
    if (!c || !c->artifacts || !schemas || !req || !out || !bc_api_identifier(project_id))
        return bc_api_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_ARGUMENT");
    bool writing = !strcmp(req->method, "POST");
    if (!writing && strcmp(req->method, "GET"))
        return bc_api_error(e, BC_INVALID_INPUT, "EPD_METHOD_UNSUPPORTED");
    const char *source_id = NULL;
    for (size_t i = 0; i < req->query_count; i++) {
        const char *key = req->queries[i].name;
        if (writing || (strcmp(key, "cursor") && strcmp(key, "limit") && strcmp(key, "source_artifact_id")))
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
        if (!strcmp(key, "source_artifact_id"))
            source_id = req->queries[i].value;
    }
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project_id);
    if (!writing) {
        BcJson page = {0};
        BcStatus st = bc_epd_context_list(s, schemas, c->artifacts, project_id, req->limit ? req->limit : 20,
                                          req->cursor, source_id, &page, e);
        if (st == BC_OK)
            st = bc_api_json_response_for(schemas, "epd_rt", "ContextPage", &page, 200, out, e);
        bc_json_free(&page);
        return st;
    }
    BcStatus st = bc_schema_validate(schemas, "epd_rt", "ContextInput", body, e);
    char request_hash[65];
    bool repeated = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "createEpdNormalizationContext", req->path, body, request_hash, &repeated,
                           out, e);
    if (st == BC_OK && repeated)
        return replay_access(c, s, schemas, out, e);
    BcJson current = {0}, context = {0}, details = {0};
    if (st == BC_OK)
        st = bc_api_project_guard(s, req, project_id, true, &current, e);
    char id[37] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcEpdContextMetadata metadata = {id, now};
    if (st == BC_OK)
        st = bc_epd_context_create(s, schemas, c->artifacts, project_id, body, &metadata, &context, e);
    if (st == BC_OK)
        st = bc_epd_context_details(s, schemas, c->artifacts, id, &details, out->authorized_project, e);
    if (st == BC_OK)
        st = response(schemas, &details, 201, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "createEpdNormalizationContext", req->path, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    bc_json_free(&current);
    bc_json_free(&context);
    bc_json_free(&details);
    return st;
}
BcStatus bc_api_epd_context(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                            const BcApiRequest *req, const char *id, BcApiResponse *out, BcError *e) {
    if (!c || !c->artifacts || !schemas || !req || !out || req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_ARGUMENT");
    BcJson details = {0};
    BcStatus st = bc_epd_context_details(s, schemas, c->artifacts, id, &details, out->authorized_project, e);
    if (st == BC_OK)
        st = response(schemas, &details, 200, out, e);
    bc_json_free(&details);
    return st;
}
BcStatus bc_api_epd_context_review(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                                   const BcApiRequest *req, const char *id, yyjson_val *body,
                                   BcApiResponse *out, BcError *e) {
    if (!c || !c->artifacts || !schemas || !req || !out || req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "EPD_REVIEW_ARGUMENT");
    BcStatus st = bc_schema_validate(schemas, "epd_rt", "ReviewInput", body, e);
    char request_hash[65];
    bool repeated = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "reviewEpdNormalizationContext", req->path, body, request_hash, &repeated,
                           out, e);
    if (st == BC_OK && repeated)
        return replay_access(c, s, schemas, out, e);
    char expected[65] = {0}, id_new[37] = {0}, now[32] = {0};
    if (st == BC_OK && (!req->if_match || strlen(req->if_match) != 66 || req->if_match[0] != '"' ||
                        req->if_match[65] != '"'))
        st = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (st == BC_OK)
        memcpy(expected, req->if_match + 1, 64);
    if (st == BC_OK)
        st = bc_api_new_id(id_new, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcEpdContextMetadata metadata = {id_new, now};
    BcJson review = {0}, current = {0}, details = {0};
    if (st == BC_OK)
        st = bc_epd_context_review(s, schemas, c->artifacts, id, body, expected, &metadata, &review, e);
    if (st == BC_OK) {
        yyjson_val *v = yyjson_doc_get_root(review.doc);
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", text(v, "project_id"));
        st = bc_api_get_project(s, out->authorized_project, &current, e);
    }
    /* Every accepted/rejected interpretation change advances the Project under
     * the same lock. A UI's old Project If-Match cannot enqueue a new context. */
    if (st == BC_OK)
        st = bc_api_project_advance(s, schemas, out->authorized_project, &current, e);
    if (st == BC_OK)
        st = bc_epd_context_details(s, schemas, c->artifacts, id, &details, out->authorized_project, e);
    if (st == BC_OK)
        st = response(schemas, &details, 201, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "reviewEpdNormalizationContext", req->path, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    bc_json_free(&review);
    bc_json_free(&current);
    bc_json_free(&details);
    return st;
}
