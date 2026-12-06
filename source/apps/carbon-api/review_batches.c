#include "review_batches.h"
#include "bc/calculation.h"
#include "review_context.h"
#include <stdio.h>
#include <string.h>

#define REVIEW_BATCH_KIND "ReviewBatchReceipt"
#define REVIEW_BATCH_OPERATION "createReviewBatch"

typedef struct {
    const BcApiRequest *request;
    BcStatus status;
    BcError error;
} ReviewDeadline;

static yyjson_val *get(yyjson_val *value, const char *key) {
    return yyjson_obj_get(value, key);
}
static const char *text(yyjson_val *value, const char *key) {
    const char *result = yyjson_get_str(get(value, key));
    return result ? result : "";
}
static BcStatus fail(BcError *error, BcStatus status, const char *code) {
    return bc_api_error(error, status, code);
}
static BcStatus remaining(ReviewDeadline *deadline, BcError *error) {
    uint64_t milliseconds = 0;
    if (deadline->status == BC_OK)
        deadline->status = bc_api_deadline_remaining(deadline->request, &milliseconds, &deadline->error);
    if (deadline->status != BC_OK && error)
        *error = deadline->error;
    return deadline->status;
}
static bool cancelled(void *value) {
    return remaining(value, NULL) != BC_OK;
}
static BcStatus after(BcStatus status, ReviewDeadline *deadline, BcError *error) {
    if (deadline->status != BC_OK)
        return remaining(deadline, error);
    return status == BC_OK ? remaining(deadline, error) : status;
}
static BcScenarioLimits review_limits(ReviewDeadline *deadline) {
    BcScenarioLimits limits = bc_scenario_limits();
    limits.max_records = 160000;
    limits.max_reference_checks = 8000000;
    limits.cancelled = cancelled;
    limits.cancellation_context = deadline;
    return limits;
}
static bool same_pin(yyjson_val *left, yyjson_val *right) {
    return !strcmp(text(left, "id"), text(right, "id")) &&
           !strcmp(text(left, "content_hash"), text(right, "content_hash"));
}
static BcStatus arguments(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                          const BcApiRequest *request, const char *id, BcApiResponse *out, BcError *error) {
    if (!config || !store || !store->authorized || !schemas || !request || !out || !bc_api_identifier(id) ||
        request->query_count)
        return fail(error, BC_INVALID_INPUT, "REVIEW_BATCH_ARGUMENT");
    return BC_OK;
}
static BcStatus homogeneous(yyjson_val *items, bool receipt, BcError *error) {
    const char *kind = NULL;
    const char *ids[200];
    size_t count = 0;
    yyjson_arr_iter iterator = yyjson_arr_iter_with(items);
    yyjson_val *item;
    while ((item = yyjson_arr_iter_next(&iterator))) {
        yyjson_val *request = get(item, receipt ? "review_decision" : "request");
        const char *type = text(request, "subject_type");
        const char *id = receipt ? text(request, "subject_id") : text(get(request, "subject_revision"), "id");
        if (kind && strcmp(type, kind))
            return fail(error, BC_INVALID_INPUT, "REVIEW_BATCH_HOMOGENEOUS_REQUIRED");
        kind = type;
        for (size_t i = 0; i < count; i++)
            if (!strcmp(ids[i], id))
                return fail(error, BC_INVALID_INPUT, "REVIEW_BATCH_DUPLICATE_SUBJECT");
        if (count == 200)
            return fail(error, BC_RESOURCE_LIMIT, "REVIEW_BATCH_ITEM_LIMIT");
        ids[count++] = id;
    }
    return count ? BC_OK : fail(error, BC_INVALID_INPUT, "REVIEW_BATCH_EMPTY");
}
/* The optional Scenario is planning provenance, never a substitute for the
 * current source records that each ordinary review independently validates. */
static BcStatus scenario_pin(BcStore *store, BcSchemaRegistry *schemas, const char *project, yyjson_val *pin,
                             BcError *error) {
    if (yyjson_is_null(pin))
        return BC_OK;
    BcJson scenario = {0};
    char scoped[37] = {0};
    BcStatus status =
        bc_api_record_lookup(store, "base", "ScenarioRevision", text(pin, "id"), &scenario, scoped, error);
    yyjson_val *value = yyjson_doc_get_root(scenario.doc);
    if (status == BC_OK)
        status = bc_schema_validate_ex(schemas, "base", "ScenarioRevision", value,
                                       BC_CALCULATION_PRIVATE_SCHEMA_STEPS, error);
    if (status == BC_OK &&
        (strcmp(scoped, project) || strcmp(text(value, "project_id"), project) || !same_pin(pin, value)))
        status = fail(error, BC_CONFLICT, "REVIEW_BATCH_SCENARIO_BINDING");
    bc_json_free(&scenario);
    return status;
}
static BcStatus project_pin(BcStore *store, BcSchemaRegistry *schemas, const char *project, yyjson_val *pin,
                            BcError *error) {
    BcJson value = {0};
    char scoped[37] = {0};
    BcStatus status = bc_api_record_lookup(store, "base", "Project", text(pin, "id"), &value, scoped, error);
    yyjson_val *root = yyjson_doc_get_root(value.doc);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "Project", root, error);
    if (status == BC_OK && (strcmp(scoped, project) || strcmp(text(root, "workspace_id"), store->workspace) ||
                            !same_pin(root, pin)))
        status = fail(error, BC_STORAGE_FAILURE, "REVIEW_BATCH_PROJECT_BINDING");
    bc_json_free(&value);
    return status;
}
static BcStatus edge(BcStore *store, const char *project, const BcRecordRef *receipt, const char *relation,
                     const char *kind, yyjson_val *pin, bool write, BcError *error) {
    if (yyjson_is_null(pin))
        return BC_OK;
    BcRecordRef target = {"base", kind, text(pin, "id"), text(pin, "content_hash"), "record"};
    if (write)
        return bc_store_link(store, project, receipt, relation, &target, error);
    PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(
        store,
        "SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND source_namespace='base' AND source_kind='ReviewBatchReceipt' AND source_id=$3::uuid "
        "AND source_hash=$4 AND relation=$5 AND target_namespace='base' AND target_kind=$6 "
        "AND target_id=$7::uuid AND target_hash=$8",
        8,
        (const char *[]){store->workspace, project, receipt->id, receipt->hash, relation, kind, target.id,
                         target.hash},
        &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = fail(error, BC_STORAGE_FAILURE, "REVIEW_BATCH_RECEIPT_EDGE");
    PQclear(rows);
    return status;
}
static BcStatus receipt_edges(BcStore *store, const char *project, yyjson_val *value, bool write,
                              BcError *error) {
    BcRecordRef receipt = {"base", REVIEW_BATCH_KIND, text(value, "id"), text(value, "content_hash"),
                           "record"};
    BcStatus status =
        edge(store, project, &receipt, "project", "Project", get(value, "project_revision"), write, error);
    if (status == BC_OK)
        status = edge(store, project, &receipt, "scenario", "ScenarioRevision",
                      get(value, "scenario_revision"), write, error);
    yyjson_arr_iter iterator = yyjson_arr_iter_with(get(value, "items"));
    yyjson_val *item;
    while (status == BC_OK && (item = yyjson_arr_iter_next(&iterator)))
        status = edge(store, project, &receipt, "review", "ReviewDecision", get(item, "review_revision"),
                      write, error);
    return status;
}
static BcStatus validate_receipt(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                 const char *project, const BcScenarioLimits *limits, yyjson_val *value,
                                 BcError *error) {
    BcStatus status = bc_schema_validate(schemas, "review_batch_rt", "ReviewBatchReceipt", value, error);
    char digest[65] = {0};
    if (status == BC_OK)
        status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", digest, error);
    if (status == BC_OK &&
        (strcmp(text(value, "workspace_id"), store->workspace) ||
         strcmp(text(value, "project_id"), project) || strcmp(text(value, "content_hash"), digest)))
        status = fail(error, BC_STORAGE_FAILURE, "REVIEW_BATCH_RECEIPT_INTEGRITY");
    BcRecordRef ref = {"base", REVIEW_BATCH_KIND, text(value, "id"), digest, "record"};
    BcString stored = {0};
    BcJson actual = {0};
    if (status == BC_OK)
        status = bc_store_record_get(store, project, &ref, &stored, error);
    if (status == BC_OK)
        status = bc_json_parse(store->allocator, stored.data, stored.len, NULL, &actual, error);
    char stored_hash[65] = {0};
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "review_batch_rt", "ReviewBatchReceipt",
                                    yyjson_doc_get_root(actual.doc), error);
    if (status == BC_OK)
        status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(actual.doc),
                                     "record", stored_hash, error);
    if (status == BC_OK && strcmp(digest, stored_hash))
        status = fail(error, BC_STORAGE_FAILURE, "REVIEW_BATCH_RECEIPT_INTEGRITY");
    if (status == BC_OK)
        status = homogeneous(get(value, "items"), true, error);
    if (status == BC_OK)
        status = project_pin(store, schemas, project, get(value, "project_revision"), error);
    if (status == BC_OK)
        status = scenario_pin(store, schemas, project, get(value, "scenario_revision"), error);
    if (status == BC_OK)
        status = receipt_edges(store, project, value, false, error);
    if (status == BC_OK)
        status = bc_api_review_receipt_historical(config, store, schemas, project, limits,
                                                  get(value, "items"), error);
    bc_json_free(&actual);
    bc_string_free(&stored);
    return status;
}
static void response_metadata(BcApiResponse *out, const char *project, yyjson_val *value) {
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", text(value, "content_hash"));
    (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/review-batches/0.1.0/batches/%s",
                   text(value, "id"));
}
static BcStatus audit(BcStore *store, const char *project, yyjson_val *value, BcError *error) {
    PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(
        store,
        "WITH a AS(INSERT INTO carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,operation,"
        "target_id,content_hash)VALUES($1::uuid,$2::uuid,$3,$4,'createReviewBatch',$5,$6)RETURNING "
        "workspace_id,project_id)"
        "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload)SELECT "
        "workspace_id,project_id,"
        "'createReviewBatch',$5::uuid,convert_to(json_build_object('receipt_id',$5,'content_hash',$6)::text,'"
        "UTF8')"
        "FROM a RETURNING sequence",
        6,
        (const char *[]){store->workspace, project, store->issuer, store->subject, text(value, "id"),
                         text(value, "content_hash")},
        &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = fail(error, BC_STORAGE_FAILURE, "REVIEW_BATCH_AUDIT_FAILED");
    PQclear(rows);
    return status;
}
BcStatus bc_api_review_batch_create(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                    const BcApiRequest *input, const char *project, yyjson_val *body,
                                    BcApiResponse *out, BcError *error) {
    BcStatus status = arguments(config, store, schemas, input, project, out, error);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(input, &request, error);
    if (status == BC_OK)
        status = bc_store_require_role(store, BC_ROLE_REVIEWER, error);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "review_batch_rt", "ReviewBatchRequest", body, error);
    if (status == BC_OK)
        status = homogeneous(get(body, "items"), false, error);
    bool repeated = false;
    char request_hash[65] = {0};
    if (status == BC_OK)
        status = bc_api_replay(store, &request, REVIEW_BATCH_OPERATION, project, body, request_hash,
                               &repeated, out, error);
    ReviewDeadline deadline = {.request = &request, .status = BC_OK};
    BcScenarioLimits limits = review_limits(&deadline);
    if (status == BC_OK)
        status = bc_api_heavy_guard(store, error);
    if (status == BC_OK && repeated) {
        BcJson receipt = {0};
        status = bc_json_parse(store->allocator, out->body.data, out->body.len, NULL, &receipt, error);
        if (status == BC_OK)
            status = validate_receipt(config, store, schemas, project, &limits,
                                      yyjson_doc_get_root(receipt.doc), error);
        if (status == BC_OK)
            response_metadata(out, project, yyjson_doc_get_root(receipt.doc));
        bc_json_free(&receipt);
        return after(status, &deadline, error);
    }
    BcJson current = {0};
    if (status == BC_OK)
        status = bc_api_project_guard(store, &request, project, true, &current, error);
    if (status == BC_OK && !same_pin(get(body, "project_revision"), yyjson_doc_get_root(current.doc)))
        status = fail(error, BC_CONFLICT, "REVIEW_BATCH_PROJECT_BINDING");
    if (status == BC_OK)
        status = scenario_pin(store, schemas, project, get(body, "scenario_revision"), error);
    BcDomainGraph graph = {0};
    if (status == BC_OK)
        status =
            bc_domain_graph_load(store, schemas, project, yyjson_doc_get_root(current.doc), &graph, error);
    BcApiReviewContext *context = NULL;
    if (status == BC_OK)
        status =
            bc_api_review_context_create(config, store, schemas, project, &graph, &limits, &context, error);
    BcJson decisions[200] = {{0}};
    char hashes[200][65] = {{0}};
    size_t count = 0;
    yyjson_arr_iter iterator = yyjson_arr_iter_with(get(body, "items"));
    yyjson_val *item;
    char id[37] = {0}, now[32] = {0}, hash[65] = {0};
    if (status == BC_OK)
        status = bc_api_new_id(id, error);
    if (status == BC_OK && !bc_api_timestamp(now))
        status = fail(error, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    while (status == BC_OK && (item = yyjson_arr_iter_next(&iterator))) {
        char review_id[37];
        status = bc_api_new_id(review_id, error);
        BcApiReviewMetadata metadata = {review_id, now, store->subject};
        if (status == BC_OK)
            status = bc_api_review_context_prepare(context, get(item, "request"), &metadata,
                                                   &decisions[count], error);
        if (status == BC_OK)
            ++count;
    }
    status = after(status, &deadline, error);
    iterator = yyjson_arr_iter_with(get(body, "items"));
    size_t index = 0;
    while (status == BC_OK && (item = yyjson_arr_iter_next(&iterator))) {
        status = bc_api_review_context_publish(context, get(item, "request"),
                                               yyjson_doc_get_root(decisions[index].doc), true,
                                               get(item, "previous_review_revision"), hashes[index], error);
        ++index;
    }
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *items = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    bool ok = root && items;
    if (status == BC_OK) {
        ok = ok && bc_api_put_string(doc, root, "id", id) &&
             bc_api_put_string(doc, root, "workspace_id", store->workspace) &&
             bc_api_put_string(doc, root, "project_id", project) &&
             bc_api_put_string(doc, root, "created_at", now) &&
             bc_api_put_string(doc, root, "created_by", store->subject) &&
             bc_api_copy_member(doc, root, "project_revision", body) &&
             bc_api_copy_member(doc, root, "scenario_revision", body);
        for (size_t i = 0; ok && i < count; i++) {
            yyjson_val *decision = yyjson_doc_get_root(decisions[i].doc);
            yyjson_mut_val *entry = yyjson_mut_obj(doc), *pin = yyjson_mut_obj(doc);
            ok = entry && pin && bc_api_put_string(doc, pin, "id", text(decision, "id")) &&
                 bc_api_put_string(doc, pin, "content_hash", hashes[i]) &&
                 yyjson_mut_obj_add_val(doc, entry, "review_revision", pin) &&
                 yyjson_mut_obj_add_val(doc, entry, "review_decision", yyjson_val_mut_copy(doc, decision)) &&
                 yyjson_mut_arr_append(items, entry);
        }
        ok = ok && yyjson_mut_obj_add_val(doc, root, "items", items);
        status = ok ? bc_api_seal(doc, hash, error) : fail(error, BC_OUT_OF_MEMORY, "REVIEW_BATCH_MEMORY");
    }
    if (status == BC_OK)
        status =
            bc_api_mut_response_for(schemas, "review_batch_rt", "ReviewBatchReceipt", doc, 201, out, error);
    BcJson receipt = {0};
    if (status == BC_OK)
        status = bc_json_parse(store->allocator, out->body.data, out->body.len, NULL, &receipt, error);
    BcRecordRef ref = {"base", REVIEW_BATCH_KIND, id, hash, "record"};
    if (status == BC_OK)
        status =
            bc_store_record_put(store, project, &ref, (BcStringView){out->body.data, out->body.len}, error);
    if (status == BC_OK)
        status = receipt_edges(store, project, yyjson_doc_get_root(receipt.doc), true, error);
    if (status == BC_OK)
        status = audit(store, project, yyjson_doc_get_root(receipt.doc), error);
    status = after(status, &deadline, error);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(store, REVIEW_BATCH_OPERATION, project, request.idempotency_key,
                                             request_hash, 201, (BcStringView){out->body.data, out->body.len},
                                             error);
    if (status == BC_OK)
        response_metadata(out, project, yyjson_doc_get_root(receipt.doc));
    for (size_t i = 0; i < 200; i++)
        bc_json_free(&decisions[i]);
    bc_json_free(&receipt);
    yyjson_mut_doc_free(doc);
    bc_api_review_context_free(context);
    bc_domain_graph_free(&graph);
    bc_json_free(&current);
    return status;
}
BcStatus bc_api_review_batch_get(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                 const BcApiRequest *input, const char *id, BcApiResponse *out,
                                 BcError *error) {
    BcStatus status = arguments(config, store, schemas, input, id, out, error);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(input, &request, error);
    if (status == BC_OK)
        status = bc_store_require_role(store, store->role, error);
    if (status == BC_OK)
        status = bc_api_heavy_guard(store, error);
    BcJson receipt = {0};
    char project[37] = {0};
    if (status == BC_OK)
        status = bc_api_record_lookup(store, "base", REVIEW_BATCH_KIND, id, &receipt, project, error);
    ReviewDeadline deadline = {.request = &request, .status = BC_OK};
    BcScenarioLimits limits = review_limits(&deadline);
    if (status == BC_OK)
        status = validate_receipt(config, store, schemas, project, &limits, yyjson_doc_get_root(receipt.doc),
                                  error);
    status = after(status, &deadline, error);
    if (status == BC_OK)
        status = bc_api_json_response_for(schemas, "review_batch_rt", "ReviewBatchReceipt", &receipt, 200,
                                          out, error);
    if (status == BC_OK)
        response_metadata(out, project, yyjson_doc_get_root(receipt.doc));
    bc_json_free(&receipt);
    return status;
}
