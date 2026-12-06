#include "bc/quantity_import.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static const char *query(const BcApiRequest *request, const char *key) {
    for (size_t i = 0; i < request->query_count; i++)
        if (!strcmp(request->queries[i].name, key))
            return request->queries[i].value;
    return NULL;
}
static bool pin(yyjson_mut_doc *d, yyjson_mut_val *root, const char *key, const char *id, const char *hash) {
    if (!id || !hash)
        return yyjson_mut_obj_add_null(d, root, key);
    yyjson_mut_val *ref = yyjson_mut_obj(d);
    return ref && bc_api_put_string(d, ref, "id", id) && bc_api_put_string(d, ref, "content_hash", hash) &&
           yyjson_mut_obj_add_val(d, root, key, ref);
}
static BcStatus resource(BcStore *store, BcSchemaRegistry *schemas, const char *project, yyjson_val *intent,
                         yyjson_mut_doc *d, yyjson_mut_val **result, BcError *error) {
    char hash[65], job_project[37];
    BcStatus status = bc_quantity_hash(&bc_system_allocator, intent, "content_hash", hash, error);
    if (status == BC_OK &&
        ((yyjson_obj_size(intent) != 9 && yyjson_obj_size(intent) != 11) ||
         strcmp(hash, text(intent, "content_hash")) || strcmp(project, text(intent, "project_id")) ||
         strcmp(store->workspace, text(intent, "workspace_id"))))
        status = bc_api_error(error, BC_STORAGE_FAILURE, "IMPORT_INTENT_INTEGRITY");
    if (status == BC_OK)
        status = bc_api_job_access(store, text(intent, "job_id"), job_project, error);
    if (status == BC_OK && strcmp(project, job_project))
        status = bc_api_error(error, BC_INVALID_INPUT, "IMPORT_SCOPE_MISMATCH");
    const char *p[] = {store->workspace, project, text(intent, "id"), text(intent, "job_id")};
    PGresult *r = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            store,
            "SELECT "
            "j.status,q.preview_hash,q.expires_at<clock_timestamp(),q.committable,c.receipt_id::text,c."
            "receipt_hash "
            "FROM carbon.jobs j LEFT JOIN carbon.quantity_prepares q ON "
            "(q.workspace_id,q.project_id,q.job_id,q.import_id)=(j.workspace_id,j.project_id,j.id,$3::uuid) "
            "LEFT JOIN carbon.quantity_commit_receipts c ON(c.workspace_id,c.project_id,c.import_id)="
            "(q.workspace_id,q.project_id,q.import_id) "
            "WHERE j.workspace_id=$1::uuid AND j.project_id=$2::uuid AND j.id=$4::uuid",
            4, p, &r, error);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(error, BC_STORAGE_FAILURE, "IMPORT_JOB_NOT_FOUND");
    if (status == BC_OK) {
        const char *state = PQgetvalue(r, 0, 0);
        if (!strcmp(state, "running"))
            state = "preparing";
        if (!strcmp(state, "succeeded")) {
            if (PQgetisnull(r, 0, 1))
                status = bc_api_error(error, BC_STORAGE_FAILURE, "IMPORT_PREVIEW_NOT_FOUND");
            state = !PQgetisnull(r, 0, 4)               ? "committed"
                    : !strcmp(PQgetvalue(r, 0, 2), "t") ? "expired"
                    : !strcmp(PQgetvalue(r, 0, 3), "t") ? "ready"
                                                        : "blocked";
        }
        yyjson_mut_val *root = yyjson_mut_obj(d);
        bool ok = root && bc_api_copy_member(d, root, "id", intent) &&
                  bc_api_copy_member(d, root, "workspace_id", intent) &&
                  bc_api_copy_member(d, root, "project_id", intent) &&
                  bc_api_copy_member(d, root, "source_inventory_id", intent) &&
                  bc_api_copy_member(d, root, "job_id", intent) &&
                  bc_api_copy_member(d, root, "request_hash", intent) &&
                  bc_api_copy_member(d, root, "created_at", intent) &&
                  bc_api_put_string(d, root, "state", state) &&
                  pin(d, root, "preview_ref", PQgetisnull(r, 0, 1) ? NULL : text(intent, "id"),
                      PQgetisnull(r, 0, 1) ? NULL : PQgetvalue(r, 0, 1)) &&
                  pin(d, root, "receipt_ref", PQgetisnull(r, 0, 4) ? NULL : PQgetvalue(r, 0, 4),
                      PQgetisnull(r, 0, 5) ? NULL : PQgetvalue(r, 0, 5));
        if (status == BC_OK && !ok)
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_READ_MEMORY");
        if (status == BC_OK)
            *result = root;
    }
    PQclear(r);
    (void)schemas;
    return status;
}
BcStatus bc_api_quantity_import_read(BcStore *store, BcSchemaRegistry *schemas, const BcApiRequest *request,
                                     const char *project, const char *id, BcApiResponse *out,
                                     BcError *error) {
    if (!project) {
        BcJson intent = {0};
        char scoped_project[37];
        BcStatus status =
            bc_api_record_lookup(store, "quantity", "ImportIntent", id, &intent, scoped_project, error);
        yyjson_mut_doc *d = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
        yyjson_mut_val *v = NULL;
        if (status == BC_OK && !d)
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_READ_MEMORY");
        if (status == BC_OK)
            status = resource(store, schemas, scoped_project, yyjson_doc_get_root(intent.doc), d, &v, error);
        if (status == BC_OK) {
            yyjson_mut_doc_set_root(d, v);
            status = bc_api_mut_response_for(schemas, "quantity", "ImportResource", d, 200, out, error);
        }
        if (status == BC_OK)
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", scoped_project);
        yyjson_mut_doc_free(d);
        bc_json_free(&intent);
        return status;
    }
    const char *inventory = query(request, "source_inventory_id");
    if (request->limit > 200 || (request->cursor && !bc_api_identifier(request->cursor)) ||
        (inventory && !bc_api_identifier(inventory)))
        return bc_api_error(error, BC_INVALID_INPUT, "CURSOR_OR_PAGE_LIMIT_INVALID");
    BcJson current = {0};
    BcStatus status = bc_api_get_project(store, project, &current, error);
    bc_json_free(&current);
    size_t limit = request->limit ? request->limit : 50;
    char count[8];
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *p[] = {store->workspace, project,       request->cursor, count,
                       inventory,        store->issuer, store->subject};
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            store,
            "WITH grants AS MATERIALIZED (SELECT artifact_id FROM carbon.artifact_grants "
            "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$6 AND actor_sub=$7 "
            "AND active FOR SHARE) SELECT r.id::text,r.raw_bytes FROM carbon.records r "
            "JOIN carbon.jobs j ON (j.workspace_id,j.project_id,j.id)="
            "(r.workspace_id,r.project_id,(r.projection->>'job_id')::uuid) "
            "LEFT JOIN carbon.quantity_prepares q ON (q.workspace_id,q.project_id,q.job_id)="
            "(j.workspace_id,j.project_id,j.id) "
            "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid "
            "AND r.namespace='quantity' AND r.kind='ImportIntent' AND ($3::uuid IS NULL OR r.id>$3::uuid) "
            "AND ($5::text IS NULL OR r.projection->>'source_inventory_id'=$5) "
            "AND EXISTS(SELECT 1 FROM carbon.job_artifacts f JOIN carbon.artifacts a ON "
            "(a.workspace_id,a.project_id,a.sha256,a.byte_length)=(f.workspace_id,f.project_id,f.sha256,f."
            "byte_length) "
            "WHERE (f.workspace_id,f.project_id,f.job_id)=(j.workspace_id,j.project_id,j.id) AND "
            "f.role='source' "
            "AND a.id=COALESCE((r.projection->>'source_artifact_id')::uuid,q.source_artifact_id) "
            "AND a.sha256=COALESCE(r.projection->>'source_hash',q.source_hash) AND "
            "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id))) "
            "AND NOT EXISTS(SELECT 1 FROM carbon.job_artifacts f WHERE "
            "(f.workspace_id,f.project_id,f.job_id)=(j.workspace_id,j.project_id,j.id) AND f.role='source' "
            "AND NOT EXISTS(SELECT 1 FROM carbon.artifacts a WHERE a.workspace_id=f.workspace_id "
            "AND a.project_id=f.project_id AND a.sha256=f.sha256 AND a.byte_length=f.byte_length "
            "AND (a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE "
            "g.artifact_id=a.id)))) "
            "AND octet_length(r.raw_bytes)<=65536 ORDER BY r.id LIMIT $4::integer",
            7, p, &rows, error);
    yyjson_mut_doc *d = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    if (status == BC_OK && (!d || !root || !items))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_READ_MEMORY");
    if (d)
        yyjson_mut_doc_set_root(d, root);
    size_t available = status == BC_OK ? (size_t)PQntuples(rows) : 0,
           included = available > limit ? limit : available;
    for (size_t i = 0; status == BC_OK && i < included; i++) {
        BcJson intent = {0};
        yyjson_mut_val *item = NULL;
        status = bc_api_bytea_json(rows, (int)i, 1, &intent, error);
        if (status == BC_OK)
            status = resource(store, schemas, project, yyjson_doc_get_root(intent.doc), d, &item, error);
        if (status == BC_OK && !yyjson_mut_arr_append(items, item))
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_READ_MEMORY");
        bc_json_free(&intent);
    }
    BcJson page = {0};
    BcString raw = {0};
    char hash[65];
    if (status == BC_OK) {
        bool ok = yyjson_mut_obj_add_val(d, root, "items", items) &&
                  yyjson_mut_obj_add_val(d, root, "next_cursor",
                                         available > limit
                                             ? yyjson_mut_strcpy(d, PQgetvalue(rows, (int)included - 1, 0))
                                             : yyjson_mut_null(d));
        status = ok ? bc_api_serialize(d, &raw, error)
                    : bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_READ_MEMORY");
    }
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, &page, error);
    if (status == BC_OK)
        status = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(page.doc), NULL, hash, error);
    if (status == BC_OK && !bc_api_put_string(d, root, "list_snapshot_token", hash))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "IMPORT_READ_MEMORY");
    if (status == BC_OK)
        status = bc_api_mut_response_for(schemas, "quantity", "ImportPage", d, 200, out, error);
    if (status == BC_OK) {
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    bc_json_free(&page);
    bc_string_free(&raw);
    PQclear(rows);
    yyjson_mut_doc_free(d);
    return status;
}
BcStatus bc_api_quantity_inventory_revisions(BcStore *store, BcSchemaRegistry *schemas,
                                             const BcApiRequest *request, const char *inventory,
                                             BcApiResponse *out, BcError *error) {
    if (!bc_api_identifier(inventory) || request->limit > 200 ||
        (request->cursor && !bc_api_identifier(request->cursor)))
        return bc_api_error(error, BC_INVALID_INPUT, "CURSOR_OR_PAGE_LIMIT_INVALID");
    BcJson definition = {0};
    char project[37];
    BcStatus status = bc_api_record_lookup(store, "quantity", "InventoryDefinition", inventory, &definition,
                                           project, error);
    bc_json_free(&definition);
    size_t limit = request->limit ? request->limit : 50;
    char count[8];
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *p[] = {store->workspace, project, inventory, request->cursor, count};
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            store,
            "SELECT r.id::text,r.content_hash,octet_length(r.raw_bytes) FROM carbon.records r "
            "JOIN carbon.quantity_prepares q ON "
            "(q.workspace_id,q.project_id,q.inventory_id,q.inventory_hash)="
            "(r.workspace_id,r.project_id,r.id,r.content_hash) "
            "JOIN carbon.quantity_commit_receipts c ON(c.workspace_id,c.project_id,c.import_id)="
            "(q.workspace_id,q.project_id,q.import_id) "
            "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='quantity' "
            "AND r.kind='InventoryRevision' AND q.source_inventory_id=$3::uuid "
            "AND ($4::uuid IS NULL OR r.id>$4::uuid) ORDER BY r.id LIMIT $5::integer",
            5, p, &rows, error);
    size_t available = status == BC_OK ? (size_t)PQntuples(rows) : 0, included = 0, bytes = 0;
    /* A page can end before its item limit when whole immutable revisions are
     * large. A single revision must fit the unchanged 16 MiB response policy. */
    while (status == BC_OK && included < available && included < limit) {
        unsigned long long n = strtoull(PQgetvalue(rows, (int)included, 2), NULL, 10);
        if (n > 16u * 1024u * 1024u - 4096u) {
            status = bc_api_error(error, BC_RESOURCE_LIMIT, "INVENTORY_REVISION_RESPONSE_LIMIT");
            break;
        }
        if (n > 16u * 1024u * 1024u - 4096u - bytes)
            break;
        bytes += (size_t)n;
        included++;
    }
    yyjson_mut_doc *d = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    if (status == BC_OK && (!d || !root || !items))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_PAGE_MEMORY");
    if (d)
        yyjson_mut_doc_set_root(d, root);
    for (size_t i = 0; status == BC_OK && i < included; i++) {
        const char *id = PQgetvalue(rows, (int)i, 0), *expected = PQgetvalue(rows, (int)i, 1);
        BcRecordRef ref = {"quantity", "InventoryRevision", id, expected, "content_hash"};
        BcString raw = {0};
        BcJson record = {0};
        status = bc_api_quantity_record_access(store, project, "InventoryRevision", id, error);
        if (status == BC_OK)
            status = bc_store_record_get(store, project, &ref, &raw, error);
        if (status == BC_OK)
            status = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, &record, error);
        char hash[65];
        if (status == BC_OK)
            status = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(record.doc), "content_hash",
                                      hash, error);
        if (status == BC_OK && strcmp(hash, expected))
            status = bc_api_error(error, BC_STORAGE_FAILURE, "INVENTORY_REVISION_INTEGRITY");
        if (status == BC_OK &&
            !yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, yyjson_doc_get_root(record.doc))))
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_PAGE_MEMORY");
        bc_json_free(&record);
        bc_string_free(&raw);
    }
    BcString raw = {0};
    BcJson preimage = {0};
    char hash[65];
    if (status == BC_OK) {
        bool ok = yyjson_mut_obj_add_val(d, root, "items", items) &&
                  (included < available
                       ? bc_api_put_string(d, root, "next_cursor", PQgetvalue(rows, (int)included - 1, 0))
                       : yyjson_mut_obj_add_null(d, root, "next_cursor"));
        status = ok ? bc_api_serialize(d, &raw, error)
                    : bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_PAGE_MEMORY");
    }
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, &preimage, error);
    if (status == BC_OK)
        status = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(preimage.doc), NULL, hash, error);
    if (status == BC_OK && !bc_api_put_string(d, root, "list_snapshot_token", hash))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_PAGE_MEMORY");
    if (status == BC_OK)
        status = bc_api_mut_response_for(schemas, "quantity", "InventoryRevisionPage", d, 200, out, error);
    if (status == BC_OK) {
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    bc_string_free(&raw);
    bc_json_free(&preimage);
    yyjson_mut_doc_free(d);
    PQclear(rows);
    return status;
}
