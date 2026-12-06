#include "bc/support_context.h"
#include "internal.h"
#include <string.h>

static BcStatus parse_head(BcStore *s, const char *project, const BcSlot *slot, BcJson *out, BcError *e) {
    BcString bytes = {0};
    BcStatus status = bc_store_head_get(s, project, slot, &bytes, e);
    if (status == BC_OK)
        status = bc_json_parse(s->allocator, bytes.data, bytes.len, NULL, out, e);
    bc_string_free(&bytes);
    return status;
}
BcStatus bc_jobs_support_refresh(BcStore *s, BcSchemaRegistry *schemas, const char *project, BcError *e) {
    if (!s || !s->authorized || !s->in_transaction ||
        (s->role != BC_ROLE_EDITOR && s->role != BC_ROLE_REVIEWER) || !schemas)
        return jobs_error(e, BC_INVALID_INPUT, "DB_EDITOR_REQUIRED");
    BcStatus status = jobs_lock_project(s, project, e);
    const char *parameters[] = {s->workspace, project};
    PGresult *app = NULL;
    if (status == BC_OK)
        status = jobs_sql(s,
                          "SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid AND "
                          "project_id=$2::uuid AND namespace='base' AND "
                          "slot_kind='resource.application_requirements' AND slot_id=$2::uuid",
                          2, parameters, NULL, NULL, &app, e);
    bool available = status == BC_OK && PQntuples(app) == 1;
    PQclear(app);
    if (status != BC_OK || !available)
        return status;
    BcJson current = {0}, resource = {0}, profile = {0}, support = {0};
    BcSlot project_slot = {"base", "project", project};
    BcSlot app_slot = {"base", "resource.application_requirements", project};
    status = parse_head(s, project, &project_slot, &current, e);
    if (status == BC_OK)
        status = parse_head(s, project, &app_slot, &resource, e);
    yyjson_val *project_value = yyjson_doc_get_root(current.doc);
    yyjson_val *app_value = yyjson_doc_get_root(resource.doc);
    PGresult *old = NULL;
    if (status == BC_OK)
        status = jobs_sql(s,
                          "SELECT record_id::text,content_hash FROM carbon.heads WHERE "
                          "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='quantity' "
                          "AND slot_kind='support_context' AND slot_id=$2::uuid",
                          2, parameters, NULL, NULL, &old, e);
    char old_id[37] = {0}, old_hash[65] = {0};
    bool existed = status == BC_OK && PQntuples(old) == 1;
    if (existed) {
        memcpy(old_id, PQgetvalue(old, 0, 0), 37);
        memcpy(old_hash, PQgetvalue(old, 0, 1), 65);
    }
    PQclear(old);
    BcRecordRef previous = {"quantity", "SupportContext", old_id, old_hash, "content_hash"};
    BcString old_bytes = {0};
    BcJson old_context = {0};
    if (status == BC_OK && existed)
        status = bc_store_record_get(s, project, &previous, &old_bytes, e);
    if (status == BC_OK && existed)
        status = bc_json_parse(s->allocator, old_bytes.data, old_bytes.len, NULL, &old_context, e);
    if (status == BC_OK && existed &&
        jobs_pin(yyjson_obj_get(yyjson_doc_get_root(old_context.doc), "project_revision"), project_value))
        goto done;
    const char *profile_id = jobs_text(project_value, "methodology_profile_revision_id");
    const char *profile_parameters[] = {s->workspace, profile_id};
    PGresult *profile_row = NULL;
    if (status == BC_OK)
        status = jobs_sql(s,
                          "SELECT raw_bytes FROM carbon.library_records WHERE workspace_id=$1::uuid "
                          "AND namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid "
                          "AND octet_length(raw_bytes)<=16777216",
                          2, profile_parameters, NULL, NULL, &profile_row, e);
    if (status == BC_OK && PQntuples(profile_row) != 1)
        status = jobs_error(e, BC_INVALID_INPUT, "SUPPORT_PROFILE_NOT_FOUND");
    BcString profile_bytes = {0};
    if (status == BC_OK)
        status = jobs_bytea(s->allocator, profile_row, 0, 0, 16u * 1024u * 1024u, &profile_bytes, e);
    if (status == BC_OK)
        status = bc_json_parse(s->allocator, profile_bytes.data, profile_bytes.len, NULL, &profile, e);
    bc_string_free(&profile_bytes);
    PQclear(profile_row);
    char id[37], hash[65];
    if (status == BC_OK)
        status = jobs_new_id(id, e);
    yyjson_mut_doc *doc = status == BC_OK ? jobs_document(s->allocator) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    if (status == BC_OK && (!doc || !root))
        status = jobs_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_val *profile_value = yyjson_doc_get_root(profile.doc);
    yyjson_val *registry = yyjson_obj_get(profile_value, "module_registry");
    if (status == BC_OK) {
        bool ok = jobs_string(doc, root, "id", id) && jobs_string(doc, root, "workspace_id", s->workspace) &&
                  jobs_string(doc, root, "project_id", project) &&
                  yyjson_mut_obj_add_bool(doc, root, "immutable", true) &&
                  jobs_copy(doc, root, "project_revision", project_value) &&
                  jobs_copy(doc, root, "methodology_profile", profile_value) &&
                  jobs_copy(doc, root, "unit_registry", registry) &&
                  jobs_copy(doc, root, "application_requirements_resource", app_value);
        status = ok ? jobs_freeze(s->allocator, doc, root, 16u * 1024u * 1024u, &support, e)
                    : jobs_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    if (status == BC_OK)
        status = bc_quantity_hash(s->allocator, yyjson_doc_get_root(support.doc), "content_hash", hash, e);
    if (status == BC_OK && !jobs_string(doc, root, "content_hash", hash))
        status = jobs_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK) {
        bc_json_free(&support);
        status = jobs_freeze(s->allocator, doc, root, 16u * 1024u * 1024u, &support, e);
    }
    yyjson_val *support_value = yyjson_doc_get_root(support.doc);
    if (status == BC_OK)
        status = bc_quantity_support_validate(s->allocator, schemas, support_value, e);
    yyjson_val *targets[] = {project_value, profile_value, registry, app_value};
    const char *kinds[] = {"Project", "MethodologyProfileRevision", "ModuleRegistryRevision",
                           "RevisionedResource"};
    for (size_t i = 0; status == BC_OK && i < 4; i++)
        status = jobs_record(s, project, "base", kinds[i], targets[i], "content_hash", e);
    if (status == BC_OK)
        status = jobs_record(s, project, "quantity", "SupportContext", support_value, "content_hash", e);
    BcRecordRef next = {"quantity", "SupportContext", id, hash, "content_hash"};
    for (size_t i = 0; status == BC_OK && i < 4; i++) {
        BcRecordRef target = {"base", kinds[i], jobs_text(targets[i], "id"),
                              jobs_text(targets[i], "content_hash"), "record"};
        status = bc_store_link(s, project, &next, kinds[i], &target, e);
    }
    BcSlot context_slot = {"quantity", "support_context", project};
    if (status == BC_OK)
        status = bc_store_head_cas(s, project, &context_slot, existed ? &previous : NULL, &next, e);
    yyjson_mut_doc_free(doc);
done:
    bc_string_free(&old_bytes);
    bc_json_free(&old_context);
    bc_json_free(&current);
    bc_json_free(&resource);
    bc_json_free(&profile);
    bc_json_free(&support);
    return status;
}
