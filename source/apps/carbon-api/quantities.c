#define _POSIX_C_SOURCE 200809L
#include "bc/jobs.h"
#include "bc/multipart.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *text(yyjson_val *v, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(v, key));
    return value ? value : "";
}
BcStatus bc_api_quantity_record_access(BcStore *store, const char *project, const char *kind, const char *id,
                                       BcError *error) {
    if (strcmp(kind, "InventoryRevision") && strcmp(kind, "ImportPreview") && strcmp(kind, "ImportReceipt"))
        return BC_OK;
    const char *parameters[] = {store->workspace, project, kind, id};
    PGresult *record = NULL;
    BcStatus status = bc_api_db_query(
        store,
        "SELECT d.raw_bytes FROM carbon.quantity_prepares q JOIN carbon.records d ON "
        "(d.workspace_id,d.project_id,d.namespace,d.kind,d.id,d.content_hash)="
        "(q.workspace_id,q.project_id,'base','DatasetManifest',q.dataset_revision_id,q.dataset_hash) "
        "LEFT JOIN carbon.quantity_commit_receipts c ON (c.workspace_id,c.project_id,c.import_id)="
        "(q.workspace_id,q.project_id,q.import_id) "
        "WHERE q.workspace_id=$1::uuid AND q.project_id=$2::uuid AND "
        "(($3='InventoryRevision' AND q.inventory_id=$4::uuid) OR ($3='ImportPreview' AND "
        "q.import_id=$4::uuid) "
        "OR ($3='ImportReceipt' AND c.receipt_id=$4::uuid)) LIMIT 2",
        4, parameters, &record, error);
    if (status == BC_OK && PQntuples(record) != 1)
        status = bc_api_error(error, PQntuples(record) ? BC_CONFLICT : BC_INVALID_INPUT,
                              PQntuples(record) ? "QUANTITY_SOURCE_SCOPE_AMBIGUOUS" : "RECORD_NOT_FOUND");
    BcJson manifest = {0};
    if (status == BC_OK)
        status = bc_api_bytea_json(record, 0, 0, &manifest, error);
    if (status == BC_OK)
        status = bc_api_artifact_refs_access(
            store, project, yyjson_obj_get(yyjson_doc_get_root(manifest.doc), "artifacts"), error);
    PQclear(record);
    bc_json_free(&manifest);
    return status;
}
BcStatus bc_api_quantity_job_access(BcStore *s, const char *project, const char *job, BcError *e) {
    const char *p[] = {s->workspace, project, job, s->issuer, s->subject};
    PGresult *r = NULL;
    BcStatus status = bc_api_db_query(
        s,
        "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$4 AND actor_sub=$5 AND active FOR "
        "SHARE) "
        "SELECT 1 FROM carbon.jobs j LEFT JOIN carbon.records i ON i.workspace_id=j.workspace_id "
        "AND i.project_id=j.project_id AND i.namespace='quantity' AND i.kind='ImportIntent' "
        "AND i.projection->>'job_id'=j.id::text LEFT JOIN carbon.quantity_prepares q ON "
        "(q.workspace_id,q.project_id,q.job_id)=(j.workspace_id,j.project_id,j.id) "
        "JOIN carbon.job_artifacts f ON(f.workspace_id,f.project_id,f.job_id,f.role)="
        "(j.workspace_id,j.project_id,j.id,'source') JOIN carbon.artifacts a ON "
        "(a.workspace_id,a.project_id,a.sha256,a.byte_length)=(f.workspace_id,f.project_id,f.sha256,f.byte_"
        "length) "
        "AND a.id=COALESCE((i.projection->>'source_artifact_id')::uuid,q.source_artifact_id) "
        "AND a.sha256=COALESCE(i.projection->>'source_hash',q.source_hash) WHERE j.workspace_id=$1::uuid "
        "AND j.project_id=$2::uuid AND j.id=$3::uuid AND j.kind='quantity_prepare' AND "
        "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) LIMIT "
        "2",
        5, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    PQclear(r);
    return status;
}
static BcJobsConfig jobs_config(const BcApiConfig *config) {
    return (BcJobsConfig){.database_connection = config->database_connection,
                          .workspace_id = config->workspace_id,
                          .artifacts = config->artifacts,
                          .max_attempts = config->max_job_attempts ? config->max_job_attempts : 3};
}
static BcStatus match_slot(const BcApiRequest *request, yyjson_val *options, BcError *error) {
    if (!request->if_match || !*request->if_match)
        return bc_api_error(error, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", text(options, "expected_inventory_slot_etag"));
    return !strcmp(request->if_match, etag) ? BC_OK : bc_api_error(error, BC_CONFLICT, "IF_MATCH_FAILED");
}
static BcStatus publish_intent(BcStore *store, const char *project, yyjson_val *bundle, yyjson_val *operation,
                               BcError *error) {
    const char *job_id = text(operation, "job_id");
    const char *parameters[] = {store->workspace, project, job_id};
    PGresult *existing = NULL;
    BcStatus status = bc_api_db_query(
        store,
        "SELECT id FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='quantity' AND kind='ImportIntent' AND projection->>'job_id'=$3 LIMIT 2",
        3, parameters, &existing, error);
    int count = status == BC_OK ? PQntuples(existing) : 0;
    PQclear(existing);
    if (status != BC_OK)
        return status;
    if (yyjson_is_true(yyjson_obj_get(operation, "replayed")))
        return count == 1 ? BC_OK : bc_api_error(error, BC_STORAGE_FAILURE, "IMPORT_INTENT_NOT_FOUND");
    if (count)
        return bc_api_error(error, BC_CONFLICT, "IMPORT_INTENT_ALREADY_EXISTS");
    PGresult *job = NULL;
    status = bc_api_db_query(store,
                             "SELECT input_hash FROM carbon.jobs WHERE workspace_id=$1::uuid "
                             "AND project_id=$2::uuid AND id=$3::uuid",
                             3, parameters, &job, error);
    if (status == BC_OK && PQntuples(job) != 1)
        status = bc_api_error(error, BC_STORAGE_FAILURE, "JOB_NOT_FOUND");
    yyjson_val *metadata = yyjson_obj_get(bundle, "metadata"), *options = yyjson_obj_get(bundle, "options");
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    if (status == BC_OK && (!doc || !root))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_INTENT_MEMORY");
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    if (status == BC_OK) {
        bool ok =
            bc_api_put_string(doc, root, "id", text(metadata, "import_id")) &&
            bc_api_put_string(doc, root, "workspace_id", store->workspace) &&
            bc_api_put_string(doc, root, "project_id", project) &&
            bc_api_put_string(doc, root, "job_id", job_id) &&
            bc_api_put_string(doc, root, "source_inventory_id", text(options, "source_inventory_id")) &&
            bc_api_put_string(doc, root, "source_artifact_id", text(metadata, "source_artifact_id")) &&
            bc_api_put_string(doc, root, "source_hash", text(yyjson_obj_get(bundle, "source"), "sha256")) &&
            bc_api_put_string(doc, root, "created_at", text(metadata, "created_at")) &&
            bc_api_put_string(doc, root, "created_by", store->subject) &&
            bc_api_put_string(doc, root, "request_hash", PQgetvalue(job, 0, 0));
        if (!ok)
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_INTENT_MEMORY");
    }
    PQclear(job);
    BcString bytes = {0};
    BcJson parsed = {0};
    char hash[65];
    if (status == BC_OK)
        status = bc_api_serialize(doc, &bytes, error);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &parsed, error);
    if (status == BC_OK)
        status = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(parsed.doc), "content_hash", hash,
                                  error);
    if (status == BC_OK && !bc_api_put_string(doc, root, "content_hash", hash))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_INTENT_MEMORY");
    bc_string_free(&bytes);
    if (status == BC_OK)
        status = bc_api_serialize(doc, &bytes, error);
    BcRecordRef ref = {"quantity", "ImportIntent", text(metadata, "import_id"), hash, "content_hash"};
    BcSlot slot = {"quantity", "import", ref.id};
    if (status == BC_OK)
        status = bc_store_record_put(store, project, &ref, (BcStringView){bytes.data, bytes.len}, error);
    if (status == BC_OK)
        status = bc_store_head_cas(store, project, &slot, NULL, &ref, error);
    bc_json_free(&parsed);
    bc_string_free(&bytes);
    yyjson_mut_doc_free(doc);
    return status;
}

BcStatus bc_api_quantity_prepare(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                 const BcApiRequest *request, const char *project, BcApiResponse *out,
                                 BcError *error) {
    BcQuantityMultipart form = {0};
    BcStatus status = bc_quantity_multipart(request->content_type, request->body, &form, error);
    BcJson options = {0}, support = {0}, slot = {0}, previous = {0}, publication = {0};
    BcJson uploaded_rows = {0}, diagnostics = {0}, bundle = {0}, operation = {0};
    if (status == BC_OK)
        status =
            bc_json_parse(&bc_system_allocator, form.options.data, form.options.len, NULL, &options, error);
    yyjson_val *value = yyjson_doc_get_root(options.doc);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "quantity", "PrepareOptions", value, error);
    if (status == BC_OK)
        status = match_slot(request, value, error);
    if (status == BC_OK && !config->artifacts)
        status = bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    if (status == BC_OK)
        status = bc_quantity_csv_parse(&bc_system_allocator, schemas, form.file, NULL, &uploaded_rows, error);
    BcString raw_support = {0};
    yyjson_val *support_pin = yyjson_obj_get(value, "support_context_ref");
    BcRecordRef ref = {"quantity", "SupportContext", text(support_pin, "id"),
                       text(support_pin, "content_hash"), "content_hash"};
    if (status == BC_OK)
        status = bc_store_record_get(store, project, &ref, &raw_support, error);
    if (status == BC_OK)
        status =
            bc_json_parse(&bc_system_allocator, raw_support.data, raw_support.len, NULL, &support, error);
    if (status == BC_OK)
        status =
            bc_jobs_inventory_slot(store, schemas, project, text(value, "source_inventory_id"), &slot, error);
    if (status == BC_OK)
        status = bc_jobs_quantity_previous(store, project,
                                           yyjson_obj_get(value, "previous_inventory_revision_ref"),
                                           &previous, &publication, error);
    if (status == BC_OK)
        status = bc_jobs_quantity_dependencies(store, project, yyjson_doc_get_root(previous.doc),
                                               yyjson_doc_get_root(uploaded_rows.doc),
                                               text(value, "import_mode"), &diagnostics, error);
    BcArtifact source = {0};
    if (status == BC_OK)
        status = bc_artifact_put(config->artifacts, form.file.data, form.file.len, &source, error);
    char ids[5][37], created[32], expires[32];
    for (size_t i = 0; status == BC_OK && i < 5; i++)
        status = bc_api_new_id(ids[i], error);
    time_t expiration = time(NULL) + 3600;
    struct tm utc;
    if (status == BC_OK && (!bc_api_timestamp(created) || !gmtime_r(&expiration, &utc) ||
                            !strftime(expires, sizeof(expires), "%Y-%m-%dT%H:%M:%SZ", &utc)))
        status = bc_api_error(error, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcQuantityJobInput input = {.source = source,
                                .options = value,
                                .inventory_slot = yyjson_doc_get_root(slot.doc),
                                .support_context = yyjson_doc_get_root(support.doc),
                                .previous_inventory = yyjson_doc_get_root(previous.doc),
                                .previous_publication_ref = yyjson_doc_get_root(publication.doc),
                                .dependency_diagnostics = yyjson_doc_get_root(diagnostics.doc),
                                .metadata = {.import_id = ids[0],
                                             .job_id = ids[1],
                                             .inventory_revision_id = ids[2],
                                             .dataset_revision_id = ids[3],
                                             .source_artifact_id = ids[4],
                                             .created_at = created,
                                             .created_by = store->subject,
                                             .expires_at = expires,
                                             .source_role = "project_assumption"}};
    if (status == BC_OK)
        status = bc_jobs_quantity_bundle(&bc_system_allocator, &input, &bundle, error);
    BcJobsConfig jobs = jobs_config(config);
    if (status == BC_OK)
        status = bc_jobs_quantity_enqueue(store, &jobs, project, request->idempotency_key,
                                          yyjson_doc_get_root(bundle.doc), &operation, error);
    if (status == BC_OK)
        status = publish_intent(store, project, yyjson_doc_get_root(bundle.doc),
                                yyjson_doc_get_root(operation.doc), error);
    if (status == BC_OK)
        status = bc_api_json_response(schemas, "AsyncOperation", &operation, 202, out, error);
    if (status == BC_OK) {
        (void)snprintf(out->location, sizeof(out->location), "%s",
                       text(yyjson_doc_get_root(operation.doc), "job_url"));
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    bc_string_free(&raw_support);
    bc_json_free(&options);
    bc_json_free(&support);
    bc_json_free(&slot);
    bc_json_free(&previous);
    bc_json_free(&publication);
    bc_json_free(&uploaded_rows);
    bc_json_free(&diagnostics);
    bc_json_free(&bundle);
    bc_json_free(&operation);
    return status;
}
BcStatus bc_api_quantity_commit(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                const BcApiRequest *request, const char *import_id, yyjson_val *command,
                                BcApiResponse *out, BcError *error) {
    BcStatus status = bc_schema_validate(schemas, "quantity", "CommitCommand", command, error);
    if (status == BC_OK)
        status = match_slot(request, command, error);
    if (status == BC_OK && !config->artifacts)
        status = bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    BcJobsConfig jobs = jobs_config(config);
    BcJson receipt = {0};
    if (status == BC_OK)
        status = bc_jobs_quantity_commit(store, &jobs, schemas, import_id, request->idempotency_key, command,
                                         NULL, NULL, &receipt, error);
    if (status == BC_OK)
        status = bc_api_json_response_for(schemas, "quantity", "ImportReceipt", &receipt, 201, out, error);
    if (status == BC_OK) {
        yyjson_val *value = yyjson_doc_get_root(receipt.doc);
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s",
                       text(value, "project_id"));
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/quantity-imports/0.2.0/commits/%s", text(value, "id"));
    }
    bc_json_free(&receipt);
    return status;
}

BcStatus bc_api_quantity_support(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                                 BcApiResponse *out, BcError *error) {
    const char *parameters[] = {store->workspace, project};
    PGresult *lock = NULL;
    BcStatus status = bc_api_db_query(
        store,
        "SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='base' AND slot_kind='project' AND slot_id=$2::uuid FOR SHARE",
        2, parameters, &lock, error);
    if (status == BC_OK && PQntuples(lock) != 1)
        status = bc_api_error(error, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(lock);
    BcSlot head = {"quantity", "support_context", project};
    BcString bytes = {0};
    BcJson context = {0};
    if (status == BC_OK)
        status = bc_store_head_get(store, project, &head, &bytes, error);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &context, error);
    if (status == BC_OK)
        status = bc_quantity_support_validate(&bc_system_allocator, schemas, yyjson_doc_get_root(context.doc),
                                              error);
    if (status == BC_OK)
        status = bc_api_json_response_for(schemas, "quantity", "SupportContext", &context, 200, out, error);
    if (status == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_string_free(&bytes);
    bc_json_free(&context);
    return status;
}
