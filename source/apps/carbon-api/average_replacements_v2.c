#define _POSIX_C_SOURCE 200809L
#include "average_replacements_v2.h"
#include "average_v2_authority.h"
#include "bc/calculation_jobs.h"
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef enum { WRITE_PLAN, WRITE_MODEL, WRITE_BINDINGS } WriteKind;
typedef enum { READ_PLAN, READ_CANDIDATE, READ_BINDING } ReadKind;
typedef struct {
    const BcApiRequest *request;
    BcError *error;
    BcStatus status;
    BcError failure;
} Deadline;
typedef struct {
    BcJson value;
    char project[37];
    BcRecordRef ref;
} Record;

static yyjson_val *field(yyjson_val *value, const char *key) {
    return yyjson_obj_get(value, key);
}
static const char *text(yyjson_val *value, const char *key) {
    const char *result = yyjson_get_str(field(value, key));
    return result ? result : "";
}
static BcStatus failure(BcError *error, BcStatus status, const char *code) {
    return bc_api_error(error, status, code);
}
static bool same_pin(yyjson_val *left, yyjson_val *right) {
    return !strcmp(text(left, "id"), text(right, "id")) &&
           !strcmp(text(left, "content_hash"), text(right, "content_hash"));
}
static BcStatus remaining(const BcApiRequest *request, BcError *error) {
    uint64_t milliseconds = 0;
    return bc_api_deadline_remaining(request, &milliseconds, error);
}
static bool cancelled(void *context) {
    Deadline *deadline = context;
    if (deadline->status == BC_OK) {
        deadline->status = remaining(deadline->request, deadline->error);
        if (deadline->status != BC_OK && deadline->error)
            deadline->failure = *deadline->error;
    }
    return deadline->status != BC_OK;
}
/* Keep the native cancellation callback and all non-callback work on the same
 * absolute request deadline. An earlier ordinary error must remain an error. */
static BcStatus after_work(BcStatus status, Deadline *deadline) {
    if (deadline->status != BC_OK) {
        if (deadline->error)
            *deadline->error = deadline->failure;
        return deadline->status;
    }
    return status == BC_OK ? remaining(deadline->request, deadline->error) : status;
}
static BcAverageV2StoreLimits limits_for(Deadline *deadline) {
    BcAverageV2StoreLimits limits = bc_average_v2_store_limits();
    limits.pure.cancelled = cancelled;
    limits.pure.cancellation_context = deadline;
    limits.source.cancelled = cancelled;
    limits.source.cancellation_context = deadline;
    return limits;
}
static BcStatus arguments(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                          const BcApiRequest *request, const char *id, bool paged, BcApiResponse *out,
                          BcError *error) {
    if (!config || !config->artifacts || !store || !store->authorized || !schemas || !request || !out ||
        !bc_api_identifier(id) || (!paged && request->query_count) ||
        (request->query_count && !request->queries))
        return failure(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT");
    return BC_OK;
}
static BcStatus page_arguments(const BcApiRequest *request, const char **cursor, size_t *limit,
                               BcError *error) {
    bool seen_cursor = false, seen_limit = false;
    const char *query_cursor = NULL;
    size_t query_limit = 0;
    for (size_t i = 0; i < request->query_count; i++) {
        const char *name = request->queries[i].name, *value = request->queries[i].value;
        if (!name || !value)
            return failure(error, BC_INVALID_INPUT, "AVERAGE_V2_QUERY_INVALID");
        if (!strcmp(name, "cursor")) {
            if (seen_cursor)
                return failure(error, BC_INVALID_INPUT, "DUPLICATE_QUERY");
            seen_cursor = true;
            query_cursor = value;
        } else if (!strcmp(name, "limit")) {
            if (seen_limit)
                return failure(error, BC_INVALID_INPUT, "DUPLICATE_QUERY");
            seen_limit = true;
            if (!*value || strspn(value, "0123456789") != strlen(value))
                return failure(error, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
            errno = 0;
            char *end = NULL;
            unsigned long long parsed = strtoull(value, &end, 10);
            if (errno || !end || *end || parsed < 1 || parsed > 200)
                return failure(error, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
            query_limit = (size_t)parsed;
        } else
            return failure(error, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    }
    if (request->limit > 200 || (query_limit && request->limit && query_limit != request->limit))
        return failure(error, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
    if (query_cursor && request->cursor && strcmp(query_cursor, request->cursor))
        return failure(error, BC_INVALID_INPUT, "CURSOR_INVALID");
    *cursor = query_cursor ? query_cursor : request->cursor;
    *limit = query_limit ? query_limit : (request->limit ? request->limit : 50);
    if (*cursor && (!**cursor || strlen(*cursor) > 1024))
        return failure(error, BC_INVALID_INPUT, "CURSOR_INVALID");
    return BC_OK;
}
static BcStatus lookup(BcStore *store, const char *kind, const char *id, Record *out, BcError *error) {
    BcStatus status = bc_api_record_lookup(store, "base", kind, id, &out->value, out->project, error);
    yyjson_val *value = yyjson_doc_get_root(out->value.doc);
    if (status == BC_OK && (strcmp(text(value, "workspace_id"), store->workspace) ||
                            strcmp(text(value, "project_id"), out->project)))
        status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_RECORD_SCOPE");
    if (status == BC_OK)
        out->ref = (BcRecordRef){"base", kind, text(value, "id"), text(value, "content_hash"), "record"};
    return status;
}
static const char *record_kind(ReadKind kind) {
    return kind == READ_PLAN        ? BC_AVERAGE_V2_PLAN_KIND
           : kind == READ_CANDIDATE ? BC_AVERAGE_V2_CANDIDATE_KIND
                                    : BC_AVERAGE_V2_BINDING_KIND;
}
static const char *read_definition(ReadKind kind) {
    return kind == READ_PLAN ? "SourcePlanSummary" : kind == READ_CANDIDATE ? "Candidate" : "Binding";
}
static BcStatus read_exact(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                           const char *project, ReadKind kind, const BcRecordRef *ref,
                           const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    if (kind == READ_PLAN)
        return bc_average_v2_store_plan_summary(store, schemas, config->artifacts, project, ref, limits, out,
                                                error);
    if (kind == READ_CANDIDATE)
        return bc_average_v2_store_candidate_read(store, schemas, config->artifacts, project, ref, limits,
                                                  out, error);
    return bc_average_v2_store_binding_read(store, schemas, config->artifacts, project, ref, false, limits,
                                            out, error);
}
static BcStatus response(BcSchemaRegistry *schemas, const char *definition, BcJson *value, unsigned status,
                         BcApiResponse *out, BcError *error) {
    yyjson_val *root = yyjson_doc_get_root(value->doc);
    BcStatus result =
        bc_api_json_response_for(schemas, "average_v2_rt", definition, value, status, out, error);
    if (result != BC_OK)
        return result;
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", text(root, "project_id"));
    const char *collection = NULL, *id = text(root, "id");
    if (!strcmp(definition, "SourcePlanSummary")) {
        yyjson_val *ref = field(root, "source_plan_revision");
        collection = "source-plans";
        id = text(ref, "id");
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", text(ref, "content_hash"));
    } else if (!strcmp(definition, "Candidate"))
        collection = "candidates";
    else if (!strcmp(definition, "Binding"))
        collection = "bindings";
    if (!out->etag[0]) {
        char hash[65] = {0};
        result = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, root, "record", hash, error);
        if (result == BC_OK)
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
    }
    if (result == BC_OK && collection)
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/runtime/average-replacements/0.2.0/%s/%s", collection, id);
    return result;
}
static BcStatus canonical_equal(yyjson_val *left, yyjson_val *right, BcError *error) {
    char left_hash[65], right_hash[65];
    BcStatus status =
        bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, left, "record", left_hash, error);
    if (status == BC_OK)
        status =
            bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, right, "record", right_hash, error);
    if (status == BC_OK && strcmp(left_hash, right_hash))
        status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_REPLAY_INTEGRITY");
    return status;
}
static BcStatus audit(BcStore *store, const char *project, const char *operation, yyjson_val *value,
                      yyjson_val *reason, BcError *error) {
    yyjson_val *revision = field(value, "source_plan_revision");
    if (field(value, "id"))
        revision = value;
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_mut_val *revision_copy = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_mut_val *reason_copy = doc ? yyjson_val_mut_copy(doc, reason) : NULL;
    bool ok = root && revision_copy && reason_copy &&
              bc_api_put_string(doc, revision_copy, "id", text(revision, "id")) &&
              bc_api_put_string(doc, revision_copy, "content_hash", text(revision, "content_hash")) &&
              yyjson_mut_obj_add_val(doc, root, "revision", revision_copy) &&
              yyjson_mut_obj_add_val(doc, root, "reason", reason_copy);
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    BcString raw = {0};
    BcStatus status =
        ok ? bc_api_serialize(doc, &raw, error) : failure(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            store,
            "WITH a AS(INSERT INTO carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,"
            "operation,target_id,content_hash) VALUES($1::uuid,$2::uuid,$3,$4,$5,$6,$7) RETURNING "
            "workspace_id,project_id) "
            "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
            "SELECT workspace_id,project_id,$5,$6::uuid,convert_to($8::text,'UTF8') FROM a RETURNING "
            "sequence",
            8,
            (const char *[]){store->workspace, project, store->issuer, store->subject, operation,
                             text(revision, "id"), text(revision, "content_hash"), raw.data},
            &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_AUDIT_FAILED");
    PQclear(rows);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus binary_hash(const BcApiRequest *request, char hash[65], BcError *error) {
    int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    struct stat info = {0};
    BcStatus status = BC_OK;
    if (fd < 0 || fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 1 ||
        info.st_size > 128 * 1024 * 1024)
        status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_BUILD_UNAVAILABLE");
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    if (status == BC_OK && !context)
        status = failure(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    if (status == BC_OK && EVP_DigestInit_ex(context, EVP_sha256(), NULL) != 1)
        status = failure(error, BC_INTERNAL_ERROR, "AVERAGE_V2_BUILD_DIGEST");
    unsigned char buffer[32768], digest[EVP_MAX_MD_SIZE];
    uint64_t total = 0;
    while (status == BC_OK && total < (uint64_t)info.st_size) {
        status = remaining(request, error);
        if (status != BC_OK)
            break;
        ssize_t size = read(fd, buffer, sizeof(buffer));
        if (size < 0 && errno == EINTR)
            continue;
        if (size <= 0 || EVP_DigestUpdate(context, buffer, (size_t)size) != 1) {
            status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_BUILD_UNAVAILABLE");
            break;
        }
        total += (uint64_t)size;
    }
    unsigned int length = 0;
    if (status == BC_OK && (total != (uint64_t)info.st_size ||
                            EVP_DigestFinal_ex(context, digest, &length) != 1 || length != 32))
        status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_BUILD_UNAVAILABLE");
    if (status == BC_OK) {
        static const char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < 32; i++) {
            hash[2 * i] = hex[digest[i] >> 4];
            hash[2 * i + 1] = hex[digest[i] & 15u];
        }
        hash[64] = 0;
    }
    EVP_MD_CTX_free(context);
    if (fd >= 0)
        (void)close(fd);
    return status;
}

static BcStatus replay_read(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                            const BcApiRequest *request, const char *project, WriteKind kind,
                            BcApiResponse *out, BcError *error) {
    BcJson saved = {0}, actual = {0};
    BcStatus status = bc_json_parse(store->allocator, out->body.data, out->body.len, NULL, &saved, error);
    yyjson_val *value = yyjson_doc_get_root(saved.doc);
    const char *definition = kind == WRITE_PLAN    ? "SourcePlanSummary"
                             : kind == WRITE_MODEL ? "Candidate"
                                                   : "BindBatchReceipt";
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_v2_rt", definition, value, error);
    if (status == BC_OK &&
        (strcmp(text(value, "workspace_id"), store->workspace) || strcmp(text(value, "project_id"), project)))
        status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_REPLAY_SCOPE");
    Deadline deadline = {.request = request, .error = error, .status = BC_OK};
    BcAverageV2StoreLimits limits = limits_for(&deadline);
    if (status == BC_OK)
        status = bc_api_heavy_guard(store, error);
    if (status == BC_OK && kind != WRITE_BINDINGS) {
        yyjson_val *revision = kind == WRITE_PLAN ? field(value, "source_plan_revision") : value;
        ReadKind read_kind = kind == WRITE_PLAN ? READ_PLAN : READ_CANDIDATE;
        BcRecordRef ref = {"base", record_kind(read_kind), text(revision, "id"),
                           text(revision, "content_hash"), "record"};
        status = read_exact(config, store, schemas, project, read_kind, &ref, &limits, &actual, error);
        if (status == BC_OK)
            status = canonical_equal(value, yyjson_doc_get_root(actual.doc), error);
    } else if (status == BC_OK)
        status = bc_average_v2_store_batch_receipt_validate(store, schemas, config->artifacts, project, value,
                                                            &limits, error);
    status = after_work(status, &deadline);
    if (status == BC_OK) {
        BcApiResponse verified = {0};
        status = response(schemas, definition, &saved, out->status, &verified, error);
        if (status == BC_OK) {
            memcpy(out->authorized_project, verified.authorized_project, sizeof(out->authorized_project));
            memcpy(out->etag, verified.etag, sizeof(out->etag));
            memcpy(out->location, verified.location, sizeof(out->location));
        }
        bc_api_response_free(&verified);
    }
    bc_json_free(&actual);
    bc_json_free(&saved);
    return status;
}

static BcStatus handle_write(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                             const BcApiRequest *input, const char *id, yyjson_val *body, WriteKind kind,
                             BcApiResponse *out, BcError *error) {
    BcStatus status = arguments(config, store, schemas, input, id, false, out, error);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(input, &request, error);
    if (status == BC_OK)
        status = bc_store_require_role(store, BC_ROLE_EDITOR, error);
    if (status == BC_OK && kind == WRITE_BINDINGS)
        status = bc_store_require_role(store, BC_ROLE_REVIEWER, error);
    if (status == BC_OK && strlen(store->subject) > 200)
        status = failure(error, BC_INVALID_INPUT, "AVERAGE_V2_AUTHOR_LIMIT");
    const char *request_definition = kind == WRITE_PLAN    ? "SourcePlanPrepareRequest"
                                     : kind == WRITE_MODEL ? "ModelPrepareRequest"
                                                           : "BindBatchRequest";
    const char *response_definition = kind == WRITE_PLAN    ? "SourcePlanSummary"
                                      : kind == WRITE_MODEL ? "Candidate"
                                                            : "BindBatchReceipt";
    const char *operation = kind == WRITE_PLAN    ? "prepareAverageReplacementSourcePlanV2"
                            : kind == WRITE_MODEL ? "prepareAverageReplacementModelV2"
                                                  : "bindAverageReplacementsV2";
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_v2_rt", request_definition, body, error);
    if (status == BC_OK && kind == WRITE_MODEL && strcmp(id, text(field(body, "source_plan_revision"), "id")))
        status = failure(error, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_PLAN_PATH");
    char request_hash[65] = {0};
    bool repeated = false;
    if (status == BC_OK)
        status = bc_api_replay(store, &request, operation, id, body, request_hash, &repeated, out, error);
    Record plan = {0};
    const char *project = id;
    if (status == BC_OK && kind == WRITE_MODEL) {
        status = lookup(store, BC_AVERAGE_V2_PLAN_KIND, id, &plan, error);
        project = plan.project;
    }
    if (status == BC_OK && repeated) {
        status = replay_read(config, store, schemas, &request, project, kind, out, error);
        bc_json_free(&plan.value);
        return status;
    }
    BcJson current = {0}, value = {0};
    BcApiAverageV2Authority authority = {0};
    if (status == BC_OK)
        status = bc_api_heavy_guard(store, error);
    if (status == BC_OK)
        status = bc_api_project_guard(store, &request, project, true, &current, error);
    yyjson_val *current_project = yyjson_doc_get_root(current.doc);
    if (status == BC_OK && !same_pin(current_project, field(body, "project_revision")))
        status = failure(error, BC_CONFLICT, "AVERAGE_V2_PROJECT_PIN_CHANGED");
    if (status == BC_OK)
        status = bc_api_average_v2_authority_load(config, store, schemas, project, current_project,
                                                  &authority, error);
    Deadline deadline = {.request = &request, .error = error, .status = BC_OK};
    BcAverageV2StoreLimits limits = limits_for(&deadline);
    status = after_work(status, &deadline);
    char ids[7][37] = {{0}}, now[32] = {0}, binary[65] = {0};
    size_t id_count = kind == WRITE_PLAN ? 3 : kind == WRITE_MODEL ? 7 : 1;
    for (size_t i = 0; status == BC_OK && i < id_count; i++)
        status = bc_api_new_id(ids[i], error);
    if (status == BC_OK && !bc_api_timestamp(now))
        status = failure(error, BC_INTERNAL_ERROR, "AVERAGE_V2_TIMESTAMP");
    if (status == BC_OK && kind == WRITE_MODEL)
        status = binary_hash(&request, binary, error);
    if (status == BC_OK && kind == WRITE_PLAN) {
        BcAverageV2PlanMetadata metadata = {ids[0], ids[1], ids[2], now, store->subject};
        status = bc_average_v2_store_plan_prepare(store, schemas, config->artifacts, project,
                                                  &authority.sources.sources, body, &metadata, &limits,
                                                  &value, error);
        if (status == BC_OK)
            status = bc_api_average_v2_authority_publish(&authority, yyjson_doc_get_root(value.doc), error);
    } else if (status == BC_OK && kind == WRITE_MODEL) {
        BcAverageV2CandidateMetadata metadata = {ids[0], ids[1], ids[2], ids[3],         ids[4],
                                                 ids[5], ids[6], now,    store->subject, binary};
        status = bc_average_v2_store_model_prepare(store, schemas, config->artifacts, project,
                                                   &authority.sources.sources, body, &metadata, &limits,
                                                   &value, error);
    } else if (status == BC_OK) {
        BcAverageV2BatchMetadata metadata = {ids[0], now, store->subject};
        status = bc_average_v2_store_bind_batch(store, schemas, config->artifacts, project,
                                                &authority.sources.sources, body, &metadata, &limits, &value,
                                                error);
    }
    status = after_work(status, &deadline);
    const char *event = kind == WRITE_PLAN    ? "average_v2_source_plan_prepared"
                        : kind == WRITE_MODEL ? "average_v2_model_prepared"
                                              : "average_v2_bindings_bound";
    if (status == BC_OK)
        status = audit(store, project, event, yyjson_doc_get_root(value.doc), field(body, "reason"), error);
    if (status == BC_OK)
        status = response(schemas, response_definition, &value, 201, out, error);
    status = after_work(status, &deadline);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(store, operation, id, request.idempotency_key, request_hash, 201,
                                             (BcStringView){out->body.data, out->body.len}, error);
    bc_api_average_v2_authority_free(&authority);
    bc_json_free(&current);
    bc_json_free(&value);
    bc_json_free(&plan.value);
    return status;
}

BcStatus bc_api_average_v2_plan_prepare(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                        const BcApiRequest *request, const char *project, yyjson_val *body,
                                        BcApiResponse *out, BcError *error) {
    return handle_write(config, store, schemas, request, project, body, WRITE_PLAN, out, error);
}
BcStatus bc_api_average_v2_model_prepare(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                         const BcApiRequest *request, const char *plan, yyjson_val *body,
                                         BcApiResponse *out, BcError *error) {
    return handle_write(config, store, schemas, request, plan, body, WRITE_MODEL, out, error);
}
BcStatus bc_api_average_v2_bind_batch(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                      const BcApiRequest *request, const char *project, yyjson_val *body,
                                      BcApiResponse *out, BcError *error) {
    return handle_write(config, store, schemas, request, project, body, WRITE_BINDINGS, out, error);
}
static BcStatus handle_read(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                            const BcApiRequest *input, const char *id, ReadKind kind, bool paged,
                            BcApiResponse *out, BcError *error) {
    BcStatus status = arguments(config, store, schemas, input, id, paged, out, error);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(input, &request, error);
    const char *cursor = NULL;
    size_t limit = 0;
    if (status == BC_OK && paged)
        status = page_arguments(&request, &cursor, &limit, error);
    Record record = {0};
    BcJson value = {0};
    if (status == BC_OK)
        status = lookup(store, record_kind(kind), id, &record, error);
    if (status == BC_OK)
        status = bc_api_heavy_guard(store, error);
    Deadline deadline = {.request = &request, .error = error, .status = BC_OK};
    BcAverageV2StoreLimits limits = limits_for(&deadline);
    if (status == BC_OK)
        status = paged ? bc_average_v2_store_material_page(store, schemas, config->artifacts, record.project,
                                                           &record.ref, cursor, limit, &limits, &value, error)
                       : read_exact(config, store, schemas, record.project, kind, &record.ref, &limits,
                                    &value, error);
    status = after_work(status, &deadline);
    if (status == BC_OK)
        status =
            response(schemas, paged ? "SourceMaterialPage" : read_definition(kind), &value, 200, out, error);
    bc_json_free(&value);
    bc_json_free(&record.value);
    return status;
}
BcStatus bc_api_average_v2_plan_get(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                    const BcApiRequest *request, const char *id, BcApiResponse *out,
                                    BcError *error) {
    return handle_read(config, store, schemas, request, id, READ_PLAN, false, out, error);
}
BcStatus bc_api_average_v2_materials_get(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                         const BcApiRequest *request, const char *id, BcApiResponse *out,
                                         BcError *error) {
    return handle_read(config, store, schemas, request, id, READ_PLAN, true, out, error);
}
BcStatus bc_api_average_v2_candidate_get(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                         const BcApiRequest *request, const char *id, BcApiResponse *out,
                                         BcError *error) {
    return handle_read(config, store, schemas, request, id, READ_CANDIDATE, false, out, error);
}
BcStatus bc_api_average_v2_binding_get(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                       const BcApiRequest *request, const char *id, BcApiResponse *out,
                                       BcError *error) {
    return handle_read(config, store, schemas, request, id, READ_BINDING, false, out, error);
}

static BcStatus period(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                       const BcApiRequest *input, const char *id, bool paged, BcApiResponse *out,
                       BcError *error) {
    BcStatus status = arguments(config, store, schemas, input, id, paged, out, error);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(input, &request, error);
    const char *cursor = NULL;
    size_t limit = 0;
    if (status == BC_OK && paged)
        status = page_arguments(&request, &cursor, &limit, error);
    char project[37] = {0};
    if (status == BC_OK)
        status = bc_calculation_snapshot_access(store, id, project, error);
    PGresult *rows = NULL;
    if (status == BC_OK)
        status =
            bc_api_db_query(store,
                            "SELECT namespace,index_hash FROM carbon.calculation_snapshots WHERE "
                            "workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid LIMIT 2",
                            3, (const char *[]){store->workspace, project, id}, &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = failure(error, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    bool extended = status == BC_OK && !strcmp(PQgetvalue(rows, 0, 0), "whole_life_inputs_0_3");
    if (status == BC_OK && !extended && strcmp(PQgetvalue(rows, 0, 0), "base"))
        status = failure(error, BC_STORAGE_FAILURE, "AVERAGE_V2_SNAPSHOT_NAMESPACE");
    BcRecordRef index = {extended ? "whole_life" : "base",
                         extended ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex", id,
                         status == BC_OK ? PQgetvalue(rows, 0, 1) : "", "record"};
    Deadline deadline = {.request = &request, .error = error, .status = BC_OK};
    BcAverageV2StoreLimits limits = limits_for(&deadline);
    BcJson value = {0};
    if (status == BC_OK)
        status = paged ? bc_average_v2_store_period_rows(store, schemas, config->artifacts, project, &index,
                                                         cursor, limit, &limits, &value, error)
                       : bc_average_v2_store_period_summary(store, schemas, config->artifacts, project,
                                                            &index, &limits, &value, error);
    PQclear(rows);
    status = after_work(status, &deadline);
    if (status == BC_OK)
        status = response(schemas, paged ? "PeriodRows" : "PeriodSummary", &value, 200, out, error);
    bc_json_free(&value);
    return status;
}
BcStatus bc_api_average_v2_period_summary_get(const BcApiConfig *config, BcStore *store,
                                              BcSchemaRegistry *schemas, const BcApiRequest *request,
                                              const char *id, BcApiResponse *out, BcError *error) {
    return period(config, store, schemas, request, id, false, out, error);
}
BcStatus bc_api_average_v2_period_rows_get(const BcApiConfig *config, BcStore *store,
                                           BcSchemaRegistry *schemas, const BcApiRequest *request,
                                           const char *id, BcApiResponse *out, BcError *error) {
    return period(config, store, schemas, request, id, true, out, error);
}

BcStatus bc_api_average_v2_binding_progress_get(const BcApiConfig *config, BcStore *store,
                                                BcSchemaRegistry *schemas, const BcApiRequest *input,
                                                const char *id, BcApiResponse *out, BcError *error) {
    BcStatus status = arguments(config, store, schemas, input, id, true, out, error);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(input, &request, error);
    static const char *const names[] = {"cursor", "limit", "candidate_id", "lifecycle_resource_id",
                                        "lifecycle_resource_hash"};
    const char *values[5] = {0};
    bool seen[5] = {false};
    BcApiQuery paging[2];
    size_t paging_count = 0;
    for (size_t i = 0; status == BC_OK && i < request.query_count; i++) {
        size_t at = 5;
        if (!request.queries[i].name || !request.queries[i].value) {
            status = failure(error, BC_INVALID_INPUT, "AVERAGE_V2_QUERY_INVALID");
            break;
        }
        for (size_t j = 0; j < 5; j++)
            if (!strcmp(request.queries[i].name, names[j]))
                at = j;
        if (at == 5)
            status = failure(error, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
        else if (seen[at])
            status = failure(error, BC_INVALID_INPUT, "DUPLICATE_QUERY");
        else {
            seen[at] = true;
            values[at] = request.queries[i].value;
            if (at < 2)
                paging[paging_count++] = request.queries[i];
        }
    }
    if (status == BC_OK && values[2] && !bc_api_identifier(values[2]))
        status = failure(error, BC_INVALID_INPUT, "AVERAGE_V2_CANDIDATE_ARGUMENT");
    if (status == BC_OK && ((values[3] != NULL) != (values[4] != NULL)))
        status = failure(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_PIN_REQUIRED");
    if (status == BC_OK && values[3] &&
        (!bc_api_identifier(values[3]) || strlen(values[4]) != 64 ||
         strspn(values[4], "0123456789abcdef") != 64))
        status = failure(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_PIN_INVALID");
    BcApiRequest page_request = request;
    page_request.queries = paging;
    page_request.query_count = paging_count;
    const char *cursor = NULL;
    size_t limit = 0;
    if (status == BC_OK)
        status = page_arguments(&page_request, &cursor, &limit, error);
    Record plan = {0};
    BcJson value = {0};
    if (status == BC_OK)
        status = lookup(store, BC_AVERAGE_V2_PLAN_KIND, id, &plan, error);
    char observed_at[32] = {0};
    if (status == BC_OK && !bc_api_timestamp(observed_at))
        status = failure(error, BC_INTERNAL_ERROR, "AVERAGE_V2_TIMESTAMP");
    BcAverageV2ProgressQuery query = {cursor, values[2], values[3], values[4], observed_at, limit};
    Deadline deadline = {.request = &request, .error = error, .status = BC_OK};
    BcAverageV2StoreLimits limits = limits_for(&deadline);
    /* The owner currently reopens the native historical Plan/Binding closure
     * even for an empty observed page. Its small response is not a small read. */
    if (status == BC_OK)
        status = bc_api_heavy_guard(store, error);
    if (status == BC_OK)
        status = bc_average_v2_store_binding_progress(store, schemas, config->artifacts, plan.project,
                                                      &plan.ref, &query, &limits, &value, error);
    status = after_work(status, &deadline);
    if (status == BC_OK)
        status = response(schemas, "BindingProgressPage", &value, 200, out, error);
    bc_json_free(&value);
    bc_json_free(&plan.value);
    return status;
}
