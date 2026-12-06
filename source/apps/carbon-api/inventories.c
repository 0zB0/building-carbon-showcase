#include "bc/jobs.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *text(yyjson_val *v, const char *key) {
    return yyjson_get_str(yyjson_obj_get(v, key));
}
static BcStatus slot_response(BcSchemaRegistry *schemas, BcJson *slot, unsigned status, BcApiResponse *out,
                              BcError *error) {
    BcStatus result =
        bc_api_json_response_for(schemas, "quantity", "InventorySlot", slot, status, out, error);
    if (result == BC_OK) {
        yyjson_val *value = yyjson_doc_get_root(slot->doc);
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", text(value, "slot_etag"));
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s",
                       text(value, "project_id"));
    }
    return result;
}
static BcStatus create_inventory(BcStore *store, BcSchemaRegistry *schemas, const BcApiRequest *request,
                                 const char *project, yyjson_val *body, BcApiResponse *out, BcError *error) {
    BcStatus status = bc_schema_validate(schemas, "quantity", "InventoryCreate", body, error);
    char request_hash[65], id[37], dataset_id[37], created_at[32], hash[65];
    bool replayed = false;
    if (status == BC_OK)
        status = bc_api_replay(store, request, "createQuantityInventory", project, body, request_hash,
                               &replayed, out, error);
    if (status == BC_OK && replayed) {
        BcJson saved = {0};
        status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &saved, error);
        if (status == BC_OK) {
            bc_string_free(&out->body);
            status = slot_response(schemas, &saved, out->status, out, error);
        }
        bc_json_free(&saved);
        return status;
    }
    BcJson current = {0}, sealed = {0}, slot = {0};
    BcString bytes = {0};
    yyjson_mut_doc *doc = NULL;
    if (status == BC_OK)
        status = bc_api_project_guard(store, request, project, true, &current, error);
    if (status == BC_OK)
        status = bc_api_new_id(id, error);
    if (status == BC_OK)
        status = bc_api_new_id(dataset_id, error);
    if (status == BC_OK && !bc_api_timestamp(created_at))
        status = bc_api_error(error, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (status == BC_OK && !(doc = yyjson_mut_doc_new(NULL)))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_MEMORY");
    if (status == BC_OK) {
        yyjson_mut_val *root = yyjson_mut_obj(doc);
        yyjson_mut_doc_set_root(doc, root);
        bool ok = root && bc_api_put_string(doc, root, "id", id) &&
                  bc_api_put_string(doc, root, "workspace_id", store->workspace) &&
                  bc_api_put_string(doc, root, "project_id", project) &&
                  bc_api_put_string(doc, root, "dataset_id", dataset_id) &&
                  bc_api_put_string(doc, root, "created_at", created_at) &&
                  bc_api_put_string(doc, root, "created_by", store->subject) &&
                  bc_api_copy_member(doc, root, "display_name", body) &&
                  bc_api_copy_member(doc, root, "physical_scope_description", body);
        status = ok ? bc_api_serialize(doc, &bytes, error)
                    : bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_MEMORY");
    }
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &sealed, error);
    if (status == BC_OK)
        status = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(sealed.doc), "content_hash", hash,
                                  error);
    if (status == BC_OK && !bc_api_put_string(doc, yyjson_mut_doc_get_root(doc), "content_hash", hash))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_MEMORY");
    bc_string_free(&bytes);
    if (status == BC_OK)
        status = bc_api_serialize(doc, &bytes, error);
    BcRecordRef ref = {"quantity", "InventoryDefinition", id, hash, "content_hash"};
    BcSlot head = {"quantity", "inventory_definition", id};
    if (status == BC_OK)
        status = bc_store_record_put(store, project, &ref, (BcStringView){bytes.data, bytes.len}, error);
    if (status == BC_OK)
        status = bc_store_head_cas(store, project, &head, NULL, &ref, error);
    if (status == BC_OK)
        status = bc_api_project_advance(store, schemas, project, &current, error);
    if (status == BC_OK)
        status = bc_jobs_inventory_slot(store, schemas, project, id, &slot, error);
    if (status == BC_OK)
        status = slot_response(schemas, &slot, 201, out, error);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(store, "createQuantityInventory", project,
                                             request->idempotency_key, request_hash, 201,
                                             (BcStringView){out->body.data, out->body.len}, error);
    if (status == BC_OK)
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/quantity-imports/0.2.0/inventories/%s", id);
    yyjson_mut_doc_free(doc);
    bc_string_free(&bytes);
    bc_json_free(&sealed);
    bc_json_free(&slot);
    bc_json_free(&current);
    return status;
}
static BcStatus list_inventories(BcStore *store, BcSchemaRegistry *schemas, const BcApiRequest *request,
                                 const char *project, BcApiResponse *out, BcError *error) {
    if (request->limit > 200 || (request->cursor && !bc_api_identifier(request->cursor)))
        return bc_api_error(error, BC_INVALID_INPUT, "CURSOR_OR_PAGE_LIMIT_INVALID");
    size_t limit = request->limit ? request->limit : 50;
    char count[8];
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *parameters[] = {store->workspace, project, request->cursor, count};
    PGresult *lock = NULL, *rows = NULL;
    BcStatus status = bc_api_db_query(
        store,
        "SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='base' AND slot_kind='project' AND slot_id=$2::uuid FOR SHARE",
        2, parameters, &lock, error);
    if (status == BC_OK && PQntuples(lock) != 1)
        status = bc_api_error(error, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(lock);
    if (status == BC_OK)
        status = bc_api_db_query(
            store,
            "SELECT slot_id::text FROM carbon.heads WHERE workspace_id=$1::uuid AND "
            "project_id=$2::uuid AND namespace='quantity' AND slot_kind='inventory_definition' "
            "AND ($3::uuid IS NULL OR slot_id>$3::uuid) ORDER BY slot_id LIMIT $4::integer",
            4, parameters, &rows, error);
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    if (status == BC_OK && !doc)
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_MEMORY");
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *items = doc ? yyjson_mut_arr(doc) : NULL;
    bool ok = root && items;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    size_t available = status == BC_OK ? (size_t)PQntuples(rows) : 0;
    size_t included = available > limit ? limit : available;
    for (size_t i = 0; status == BC_OK && i < included; i++) {
        BcJson slot = {0};
        status = bc_jobs_inventory_slot(store, schemas, project, PQgetvalue(rows, (int)i, 0), &slot, error);
        if (status == BC_OK)
            ok = ok && yyjson_mut_arr_add_val(items, yyjson_val_mut_copy(doc, yyjson_doc_get_root(slot.doc)));
        bc_json_free(&slot);
    }
    if (status == BC_OK) {
        ok = ok && yyjson_mut_obj_add_val(doc, root, "items", items) &&
             yyjson_mut_obj_add_val(doc, root, "next_cursor",
                                    available > limit
                                        ? yyjson_mut_strcpy(doc, PQgetvalue(rows, (int)included - 1, 0))
                                        : yyjson_mut_null(doc));
        BcString bytes = {0};
        BcJson parsed = {0};
        char hash[65];
        status = ok ? bc_api_serialize(doc, &bytes, error)
                    : bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_MEMORY");
        if (status == BC_OK)
            status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &parsed, error);
        if (status == BC_OK)
            status =
                bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(parsed.doc), NULL, hash, error);
        if (status == BC_OK && !bc_api_put_string(doc, root, "list_snapshot_token", hash))
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "INVENTORY_MEMORY");
        if (status == BC_OK)
            status = bc_api_mut_response_for(schemas, "quantity", "InventoryPage", doc, 200, out, error);
        if (status == BC_OK)
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
        bc_json_free(&parsed);
        bc_string_free(&bytes);
    }
    PQclear(rows);
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_api_inventory(BcStore *store, BcSchemaRegistry *schemas, const BcApiRequest *request,
                          const char *project, const char *inventory, yyjson_val *body, BcApiResponse *out,
                          BcError *error) {
    if (project && !bc_api_identifier(project))
        return bc_api_error(error, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    if (project)
        return !strcmp(request->method, "POST")
                   ? create_inventory(store, schemas, request, project, body, out, error)
                   : list_inventories(store, schemas, request, project, out, error);
    if (!bc_api_identifier(inventory))
        return bc_api_error(error, BC_INVALID_INPUT, "INVENTORY_NOT_FOUND");
    const char *parameters[] = {store->workspace, inventory};
    PGresult *target = NULL;
    BcStatus status =
        bc_api_db_query(store,
                        "SELECT project_id::text FROM carbon.heads WHERE workspace_id=$1::uuid AND "
                        "namespace='quantity' AND slot_kind='inventory_definition' AND slot_id=$2::uuid "
                        "ORDER BY project_id LIMIT 2",
                        2, parameters, &target, error);
    if (status == BC_OK && PQntuples(target) != 1)
        status = bc_api_error(error, PQntuples(target) ? BC_CONFLICT : BC_INVALID_INPUT,
                              PQntuples(target) ? "INVENTORY_SCOPE_AMBIGUOUS" : "INVENTORY_NOT_FOUND");
    BcJson slot = {0};
    if (status == BC_OK)
        status = bc_jobs_inventory_slot(store, schemas, PQgetvalue(target, 0, 0), inventory, &slot, error);
    if (status == BC_OK)
        status = slot_response(schemas, &slot, 200, out, error);
    PQclear(target);
    bc_json_free(&slot);
    return status;
}
