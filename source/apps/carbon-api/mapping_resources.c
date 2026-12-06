#include "domain_store.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Frozen EXT mapping_rules resource adapter. Rule status never grants a
 * MappingDecision approval; the separate mapping commit checks current roles,
 * source closure and exact ReviewDecision publication. */
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static BcStatus freeze(yyjson_mut_doc *doc, BcJson *out, BcError *e) {
    BcString bytes = {0};
    BcStatus status = bc_api_serialize(doc, &bytes, e);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, out, e);
    bc_string_free(&bytes);
    return status;
}
static BcStatus resource_get(BcStore *s, const char *project, BcJson *out, bool *found, BcError *e) {
    const char *p[] = {s->workspace, project};
    PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(s,
        "SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r ON "
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='whole_life' "
        "AND h.slot_kind='resource.mapping_rules' AND h.slot_id=$2::uuid "
        "AND r.kind='ExtensionResourceRevision' AND octet_length(r.raw_bytes)<=16777216", 2, p, &rows, e);
    *found = status == BC_OK && PQntuples(rows) == 1;
    if (*found) status = bc_api_bytea_json(rows, 0, 0, out, e);
    PQclear(rows);
    return status;
}
static BcStatus project_lock(BcStore *s, const char *project, BcJson *out, BcError *e) {
    const char *p[] = {s->workspace, project};
    PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(s,
        "SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='base' AND slot_kind='project' AND slot_id=$2::uuid FOR UPDATE", 2, p, &rows, e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(rows);
    if (status == BC_OK) status = bc_api_get_project(s, project, out, e);
    if (status == BC_OK && strcmp(text(yyjson_doc_get_root(out->doc), "status"), "active"))
        status = bc_api_error(e, BC_CONFLICT, "PROJECT_NOT_ACTIVE");
    return status;
}
static yyjson_mut_val *pin(yyjson_mut_doc *doc, yyjson_val *record) {
    if (!record) return yyjson_mut_null(doc);
    yyjson_mut_val *value = yyjson_mut_obj(doc);
    if (!value || !bc_api_copy_member(doc, value, "id", record) ||
        !bc_api_copy_member(doc, value, "content_hash", record)) return NULL;
    return value;
}
static BcStatus slot(BcSchemaRegistry *schemas, const char *project, yyjson_val *record,
                     BcApiResponse *out, BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_RESOURCE_MEMORY");
    /* Exact empty-slot projection in frozen build_fixtures.py. Nonempty slots
     * use the same projection with the exact immutable RevisionRef as current. */
    yyjson_mut_val *projection = yyjson_mut_obj(doc);
    bool ok = projection && bc_api_put_string(doc, projection, "project", project) &&
        bc_api_put_string(doc, projection, "slot", "mapping_rules") &&
        yyjson_mut_obj_add_val(doc, projection, "current", pin(doc, record));
    yyjson_mut_doc_set_root(doc, projection);
    BcJson json = {0}; char hash[65];
    BcStatus status = ok ? freeze(doc, &json, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_RESOURCE_MEMORY");
    if (status == BC_OK) status = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE,
        yyjson_doc_get_root(json.doc), "record", hash, e);
    bc_json_free(&json);
    yyjson_mut_val *root = yyjson_mut_obj(doc), *current = NULL;
    if (record) {
        current = yyjson_mut_obj(doc);
        ok = current && bc_api_put_string(doc, current, "resource_type", "mapping_rules") &&
            yyjson_mut_obj_add_val(doc, current, "revision", pin(doc, record));
    } else current = yyjson_mut_null(doc);
    ok = ok && root && current && bc_api_put_string(doc, root, "project_id", project) &&
        bc_api_put_string(doc, root, "resource_type", "mapping_rules") &&
        yyjson_mut_obj_add_val(doc, root, "current_revision", current) &&
        (status != BC_OK || bc_api_put_string(doc, root, "slot_etag", hash));
    yyjson_mut_doc_set_root(doc, root);
    if (status == BC_OK) status = ok ? bc_api_mut_response_for(schemas, "whole_life", "ResourceSlot", doc, 200, out, e)
        : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_RESOURCE_MEMORY");
    if (status == BC_OK) (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus access(BcStore *s, const char *project, yyjson_val *record, BcError *e) {
    if (!record) return BC_OK;
    BcRecordRef ref = {"whole_life", "ExtensionResourceRevision", text(record, "id"), text(record, "content_hash"), "record"};
    return bc_api_scenario_record_access(s, project, &ref, e);
}
static BcStatus rule_target(BcDomainGraph *graph, yyjson_val *rule, const char *field,
                            const char *kind, const BcRecordRef *source, bool publish, BcError *e) {
    yyjson_val *ref = yyjson_obj_get(rule, field);
    const BcDomainEntry *target = bc_domain_graph_find(graph, "base", kind, text(ref, "id"));
    if (!target || strcmp(target->hash, text(ref, "content_hash")))
        return bc_api_error(e, BC_INVALID_INPUT, "MAPPING_RULE_TARGET_UNRESOLVED");
    if (!publish) return BC_OK;
    BcRecordRef dependency = {"base", kind, text(target->value, "id"), target->hash, "record"};
    return bc_store_link(graph->store, graph->project_id, source, field, &dependency, e);
}
static int compare_ids(const void *left, const void *right) {
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}
static BcStatus rules(BcDomainGraph *graph, yyjson_val *payload, const BcRecordRef *resource,
                      bool publish, BcError *e) {
    yyjson_val *items = yyjson_obj_get(payload, "rules");
    if (yyjson_arr_size(items) > 10000) return bc_api_error(e, BC_RESOURCE_LIMIT, "MAPPING_RULE_LIMIT");
    if (!publish) {
        size_t count = yyjson_arr_size(items);
        const char **ids = malloc((count ? count : 1) * sizeof(*ids));
        if (!ids) return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_RESOURCE_MEMORY");
        for (size_t i = 0; i < count; i++) ids[i] = text(yyjson_arr_get(items, i), "id");
        qsort(ids, count, sizeof(*ids), compare_ids);
        bool duplicate = false;
        for (size_t i = 1; i < count; i++) if (!strcmp(ids[i - 1], ids[i])) duplicate = true;
        free(ids);
        if (duplicate) return bc_api_error(e, BC_INVALID_INPUT, "MAPPING_RULE_DUPLICATE_ID");
    }
    size_t i, n; yyjson_val *rule;
    yyjson_arr_foreach(items, i, n, rule) {
        BcStatus status = BC_OK;
        if (!publish) status = bc_domain_graph_add(graph, "base", "MappingRule", rule, true, false, e);
        BcRecordRef source = {"base", "MappingRule", text(rule, "id"), text(rule, "content_hash"), "record"};
        const char *scope = text(rule, "scope"), *scope_id = text(rule, "scope_id");
        if (status == BC_OK && !strcmp(scope, "material_use_override") &&
            !bc_domain_graph_find(graph, "base", "MaterialUseRevision", scope_id))
            status = bc_api_error(e, BC_INVALID_INPUT, "MAPPING_RULE_SCOPE_UNRESOLVED");
        if (status == BC_OK && ((!strcmp(scope, "project") && strcmp(scope_id, graph->project_id)) ||
            ((!strcmp(scope, "workspace") || !strcmp(scope, "confirmed_general") || !strcmp(scope, "search_candidate")) &&
             strcmp(scope_id, graph->store->workspace))))
            status = bc_api_error(e, BC_INVALID_INPUT, "MAPPING_RULE_SCOPE_MISMATCH");
        if (status == BC_OK) status = rule_target(graph, rule, "target_product_revision", "ProductRevision", &source, publish, e);
        if (status == BC_OK) status = rule_target(graph, rule, "application_requirements_revision", "ApplicationRequirementSet", &source, publish, e);
        if (status == BC_OK && publish && !strcmp(scope, "material_use_override")) {
            const BcDomainEntry *material = bc_domain_graph_find(graph, "base", "MaterialUseRevision", scope_id);
            BcRecordRef target = {"base", "MaterialUseRevision", scope_id, material->hash, "record"};
            status = bc_store_link(graph->store, graph->project_id, &source, "scope_material", &target, e);
        }
        if (status == BC_OK && publish) status = bc_store_link(graph->store, graph->project_id, resource, "rule", &source, e);
        if (status != BC_OK) return status;
    }
    return BC_OK;
}
static BcStatus version(yyjson_val *record, uint64_t *next, BcError *e) {
    *next = 1;
    if (!record) return BC_OK;
    BcStringView raw = bc_json_number(yyjson_obj_get(record, "version"));
    char value[32];
    if (!raw.data || !raw.len || raw.len >= sizeof(value)) return bc_api_error(e, BC_STORAGE_FAILURE, "EXT_RESOURCE_VERSION_INVALID");
    memcpy(value, raw.data, raw.len); value[raw.len] = 0;
    errno = 0; char *end = NULL; unsigned long long old = strtoull(value, &end, 10);
    if (errno || !end || *end || !old || old >= 9007199254740991ULL)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_RESOURCE_VERSION_LIMIT");
    *next = (uint64_t)old + 1; return BC_OK;
}
BcStatus bc_api_mapping_resource_revision(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *request,
                                          const char *id, BcApiResponse *out, BcError *e) {
    (void)request;
    if (!bc_api_identifier(id)) return bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_NOT_FOUND");
    BcJson record = {0}; char project[37];
    BcStatus status = bc_api_record_lookup(s, "whole_life", "ExtensionResourceRevision", id, &record, project, e);
    yyjson_val *value = yyjson_doc_get_root(record.doc);
    if (status == BC_OK && strcmp(text(value, "resource_type"), "mapping_rules"))
        status = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "EXT_RESOURCE_TYPE_UNAVAILABLE");
    if (status == BC_OK) status = access(s, project, value, e);
    if (status == BC_OK) status = bc_api_json_response_for(schemas, "whole_life", "ExtensionResourceRevision", &record, 200, out, e);
    if (status == BC_OK) (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&record); return status;
}
BcStatus bc_api_mapping_resource_slot(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *request,
                                      const char *project, const char *type, yyjson_val *body,
                                      BcApiResponse *out, BcError *e) {
    if (!bc_api_identifier(project)) return bc_api_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    if (strcmp(type, "mapping_rules")) return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "EXT_RESOURCE_TYPE_UNAVAILABLE");
    bool writing = !strcmp(request->method, "PUT"), found = false, replayed = false;
    BcStatus status = writing ? bc_store_require_role(s, BC_ROLE_EDITOR, e) : BC_OK;
    if (status == BC_OK && writing) status = bc_schema_validate(schemas, "whole_life", "ResourceWriteRequest", body, e);
    yyjson_val *replacement = yyjson_obj_get(body, "replacement");
    if (status == BC_OK && writing && strcmp(text(replacement, "resource_type"), type))
        status = bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_TYPE_MISMATCH");
    char request_hash[65];
    if (status == BC_OK && writing) status = bc_api_replay(s, request, "putWholeLifeResource", request->path, body, request_hash, &replayed, out, e);
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    if (status != BC_OK) return status;
    if (replayed) {
        BcJson result = {0};
        status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &result, e);
        if (status == BC_OK) status = access(s, project, yyjson_doc_get_root(result.doc), e);
        bc_json_free(&result); return status;
    }
    BcJson current = {0}, old = {0}; BcApiResponse before = {0};
    status = writing ? project_lock(s, project, &current, e) : bc_api_get_project(s, project, &current, e);
    if (status == BC_OK) status = resource_get(s, project, &old, &found, e);
    yyjson_val *old_value = old.doc ? yyjson_doc_get_root(old.doc) : NULL;
    if (status == BC_OK) status = access(s, project, old_value, e);
    if (status == BC_OK) status = slot(schemas, project, old_value, writing ? &before : out, e);
    yyjson_val *expected = yyjson_obj_get(body, "expected_current_revision");
    if (status == BC_OK && writing && (!request->if_match || !request->if_match[0]))
        status = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (status == BC_OK && writing) {
        char expected_etag[68]; (void)snprintf(expected_etag, sizeof(expected_etag), "\"%s\"", text(body, "expected_slot_etag"));
        if (strcmp(request->if_match, expected_etag) || strcmp(request->if_match, before.etag))
            status = bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
        else if ((found && (!yyjson_is_obj(expected) || strcmp(text(expected, "id"), text(old_value, "id")) ||
            strcmp(text(expected, "content_hash"), text(old_value, "content_hash")))) || (!found && !yyjson_is_null(expected)))
            status = bc_api_error(e, BC_CONFLICT, "RESOURCE_PREVIOUS_REVISION_MISMATCH");
    }
    BcDomainGraph graph = {0}; yyjson_mut_doc *doc = NULL; BcJson sealed = {0};
    char id[37] = {0}, now[32], hash[65]; uint64_t next_version = 1;
    if (status == BC_OK && writing) status = bc_domain_graph_load(s, schemas, project, yyjson_doc_get_root(current.doc), &graph, e);
    if (status == BC_OK && writing) status = rules(&graph, yyjson_obj_get(replacement, "payload"), NULL, false, e);
    if (status == BC_OK && writing) status = version(old_value, &next_version, e);
    if (status == BC_OK && writing) status = bc_api_new_id(id, e);
    if (status == BC_OK && writing && !bc_api_timestamp(now)) status = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (status == BC_OK && writing) {
        doc = yyjson_mut_doc_new(NULL); yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
        bool ok = root && bc_api_put_string(doc, root, "id", id) && bc_api_put_string(doc, root, "workspace_id", s->workspace) &&
            bc_api_put_string(doc, root, "project_id", project) && bc_api_put_string(doc, root, "created_at", now) &&
            bc_api_put_string(doc, root, "created_by", s->subject) && bc_api_put_string(doc, root, "resource_type", type) &&
            yyjson_mut_obj_add_uint(doc, root, "version", next_version) && yyjson_mut_obj_add_bool(doc, root, "immutable", true) &&
            yyjson_mut_obj_add_val(doc, root, "parent_revision", pin(doc, old_value)) && bc_api_copy_member(doc, root, "payload", replacement);
        if (doc) yyjson_mut_doc_set_root(doc, root);
        status = ok ? freeze(doc, &sealed, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_RESOURCE_MEMORY");
        if (status == BC_OK) status = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(sealed.doc), "record", hash, e);
        if (status == BC_OK && !bc_api_put_string(doc, root, "content_hash", hash)) status = bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_RESOURCE_MEMORY");
        if (status == BC_OK) status = bc_api_mut_response_for(schemas, "whole_life", "ExtensionResourceRevision", doc, 201, out, e);
    }
    BcRecordRef ref = {"whole_life", "ExtensionResourceRevision", id, hash, "record"};
    if (status == BC_OK && writing) status = bc_store_record_put(s, project, &ref, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK && writing) status = bc_domain_graph_publish(&graph, NULL, e);
    if (status == BC_OK && writing) status = rules(&graph, yyjson_obj_get(replacement, "payload"), &ref, true, e);
    if (status == BC_OK && writing) {
        BcSlot head = {"whole_life", "resource.mapping_rules", project};
        BcRecordRef previous = {"whole_life", "ExtensionResourceRevision", text(old_value, "id"), text(old_value, "content_hash"), "record"};
        status = bc_store_head_cas(s, project, &head, found ? &previous : NULL, &ref, e);
    }
    if (status == BC_OK && writing) status = bc_api_project_advance(s, schemas, project, &current, e);
    if (status == BC_OK && writing) status = bc_api_scenario_record_access(s, project, &ref, e);
    if (status == BC_OK && writing) status = bc_store_idempotency_finish(s, "putWholeLifeResource", request->path,
        request->idempotency_key, request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK) (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&sealed); yyjson_mut_doc_free(doc); bc_domain_graph_free(&graph);
    bc_api_response_free(&before); bc_json_free(&old); bc_json_free(&current); return status;
}
