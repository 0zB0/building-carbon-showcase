#include "review_context.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    const BcApiRequest *request;
    BcStatus status;
    BcError error;
} ReviewDeadline;
static const char *text(yyjson_val *value, const char *key) {
    const char *result = yyjson_get_str(yyjson_obj_get(value, key));
    return result ? result : "";
}
static bool cancelled(void *value) {
    ReviewDeadline *deadline = value;
    uint64_t remaining = 0;
    if (deadline->status == BC_OK)
        deadline->status = bc_api_deadline_remaining(deadline->request, &remaining, &deadline->error);
    return deadline->status != BC_OK;
}
static BcStatus after(BcStatus status, ReviewDeadline *deadline, BcError *error) {
    if (deadline->status != BC_OK || (status == BC_OK && cancelled(deadline))) {
        if (error)
            *error = deadline->error;
        return deadline->status;
    }
    return status;
}
BcStatus bc_api_review(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                       const BcApiRequest *input, const char *id, yyjson_val *body, BcApiResponse *out,
                       BcError *error) {
    BcStatus status = bc_schema_validate(schemas, "base", "ReviewRequest", body, error);
    const char *scope = NULL, *kind = bc_api_review_kind(text(body, "subject_type"), &scope);
    yyjson_val *pin = yyjson_obj_get(body, "subject_revision");
    if (status == BC_OK &&
        (!kind || strcmp(scope, text(body, "approval_scope")) || strcmp(id, text(pin, "id")) ||
         strcmp(text(body, "reviewed_content_hash"), text(pin, "content_hash"))))
        status = bc_api_error(error, BC_INVALID_INPUT, "REVIEW_SUBJECT_BINDING");
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(input, &request, error);
    ReviewDeadline deadline = {.request = &request, .status = BC_OK};
    BcScenarioLimits limits = bc_scenario_limits();
    limits.cancelled = cancelled;
    limits.cancellation_context = &deadline;
    char request_hash[65] = {0};
    bool repeated = false;
    if (status == BC_OK)
        status = bc_api_replay(store, &request, "reviewEvidence", request.path, body, request_hash, &repeated,
                               out, error);
    if (status == BC_OK)
        status = bc_api_heavy_guard(store, error);
    if (status == BC_OK && repeated) {
        BcJson decision = {0};
        char digest[65] = {0};
        status = bc_json_parse(store->allocator, out->body.data, out->body.len, NULL, &decision, error);
        yyjson_val *value = yyjson_doc_get_root(decision.doc);
        if (status == BC_OK)
            status = bc_schema_validate(schemas, "base", "ReviewDecision", value, error);
        if (status == BC_OK)
            status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", digest, error);
        PGresult *rows = NULL;
        if (status == BC_OK)
            status = bc_api_db_query(
                store,
                "SELECT project_id::text FROM carbon.records WHERE workspace_id=$1::uuid "
                "AND namespace='base' AND kind='ReviewDecision' AND id=$2::uuid AND content_hash=$3 LIMIT 2",
                3, (const char *[]){store->workspace, text(value, "id"), digest}, &rows, error);
        if (status == BC_OK && PQntuples(rows) != 1)
            status = bc_api_error(error, BC_STORAGE_FAILURE, "REVIEW_RECEIPT_SCOPE_UNRESOLVED");
        yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *ref = doc ? yyjson_mut_obj(doc) : NULL;
        if (doc)
            yyjson_mut_doc_set_root(doc, ref);
        BcString raw = {0};
        BcJson revision = {0};
        if (status == BC_OK && (!ref || !bc_api_put_string(doc, ref, "id", text(value, "id")) ||
                                !bc_api_put_string(doc, ref, "content_hash", digest)))
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
        if (status == BC_OK)
            status = bc_api_serialize(doc, &raw, error);
        if (status == BC_OK)
            status = bc_json_parse(store->allocator, raw.data, raw.len, NULL, &revision, error);
        if (status == BC_OK)
            status = bc_api_review_historical(config, store, schemas, PQgetvalue(rows, 0, 0), &limits,
                                              yyjson_doc_get_root(revision.doc), value, error);
        if (status == BC_OK) {
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s",
                           PQgetvalue(rows, 0, 0));
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", digest);
        }
        bc_json_free(&revision);
        bc_string_free(&raw);
        yyjson_mut_doc_free(doc);
        PQclear(rows);
        bc_json_free(&decision);
        return after(status, &deadline, error);
    }
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", text(pin, "content_hash"));
    if (status == BC_OK && (!request.if_match || !request.if_match[0]))
        status = bc_api_error(error, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (status == BC_OK && strcmp(request.if_match, etag))
        status = bc_api_error(error, BC_CONFLICT, "IF_MATCH_FAILED");
    PGresult *rows = NULL;
    char project[37] = {0};
    if (status == BC_OK)
        status = bc_api_db_query(store,
                                 "SELECT project_id::text FROM carbon.records WHERE workspace_id=$1::uuid "
                                 "AND namespace='base' AND kind=$2 AND id=$3::uuid AND content_hash=$4 ORDER "
                                 "BY project_id LIMIT 2",
                                 4, (const char *[]){store->workspace, kind, id, text(pin, "content_hash")},
                                 &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bc_api_error(error, PQntuples(rows) ? BC_CONFLICT : BC_INVALID_INPUT,
                              PQntuples(rows) ? "REVIEW_SUBJECT_AMBIGUOUS" : "REVIEW_SUBJECT_NOT_FOUND");
    if (status == BC_OK) {
        (void)snprintf(project, sizeof(project), "%s", PQgetvalue(rows, 0, 0));
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(store,
                                 "SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid "
                                 "AND project_id=$2::uuid AND namespace='base' AND slot_kind='project' AND "
                                 "slot_id=$2::uuid FOR UPDATE",
                                 2, (const char *[]){store->workspace, project}, &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bc_api_error(error, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(rows);
    BcJson current = {0}, decision = {0};
    BcDomainGraph graph = {0};
    BcApiReviewContext *context = NULL;
    if (status == BC_OK)
        status = bc_api_get_project(store, project, &current, error);
    if (status == BC_OK)
        status =
            bc_domain_graph_load(store, schemas, project, yyjson_doc_get_root(current.doc), &graph, error);
    if (status == BC_OK)
        status =
            bc_api_review_context_create(config, store, schemas, project, &graph, &limits, &context, error);
    char review_id[37] = {0}, now[32] = {0}, digest[65] = {0};
    if (status == BC_OK)
        status = bc_api_new_id(review_id, error);
    if (status == BC_OK && !bc_api_timestamp(now))
        status = bc_api_error(error, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcApiReviewMetadata metadata = {review_id, now, store->subject};
    if (status == BC_OK)
        status = bc_api_review_context_prepare(context, body, &metadata, &decision, error);
    if (status == BC_OK)
        status = bc_api_review_context_publish(context, body, yyjson_doc_get_root(decision.doc), false, NULL,
                                               digest, error);
    status = after(status, &deadline, error);
    if (status == BC_OK)
        status = bc_api_json_response(schemas, "ReviewDecision", &decision, 201, out, error);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(store, "reviewEvidence", request.path, request.idempotency_key,
                                             request_hash, 201, (BcStringView){out->body.data, out->body.len},
                                             error);
    if (status == BC_OK)
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", digest);
    bc_api_review_context_free(context);
    bc_domain_graph_free(&graph);
    bc_json_free(&current);
    bc_json_free(&decision);
    return status;
}
