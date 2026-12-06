#include "whole_life_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
const char *wl_text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
yyjson_val *wl_get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
BcStatus wl_sql(BcStore *s, const char *sql, int n, const char *const *p, PGresult **out, BcError *e) {
    *out = PQexecParams(s->connection, sql, n, NULL, p, NULL, NULL, 0);
    if (!*out || (PQresultStatus(*out) != PGRES_TUPLES_OK && PQresultStatus(*out) != PGRES_COMMAND_OK)) {
        PQclear(*out);
        *out = NULL;
        return bc_api_error(e, BC_STORAGE_FAILURE, "EXT_STORE_UNAVAILABLE");
    }
    return BC_OK;
}
BcStatus wl_freeze(yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcString b = {0};
    BcStatus st = bc_api_serialize(d, &b, e);
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, b.data, b.len, NULL, out, e);
    bc_string_free(&b);
    return st;
}
BcStatus wl_seal(yyjson_mut_doc *d, const char *field, const char *kind, BcJson *out, BcError *e) {
    BcJson tmp = {0};
    char hash[65] = {0};
    BcStatus st = wl_freeze(d, &tmp, e);
    if (st == BC_OK)
        st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(tmp.doc),
                                 kind, hash, e);
    bc_json_free(&tmp);
    if (st == BC_OK && !bc_api_put_string(d, yyjson_mut_doc_get_root(d), field, hash))
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        st = wl_freeze(d, out, e);
    return st;
}
yyjson_mut_val *wl_pin(yyjson_mut_doc *d, yyjson_val *v) {
    if (!v)
        return yyjson_mut_null(d);
    yyjson_mut_val *p = yyjson_mut_obj(d);
    return p && bc_api_copy_member(d, p, "id", v) && bc_api_copy_member(d, p, "content_hash", v) ? p : NULL;
}
BcStatus wl_record(BcStore *s, const char *project, const char *kind, yyjson_val *v, const char *field,
                   BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    if (!d)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_mut_doc_set_root(d, yyjson_val_mut_copy(d, v));
    BcString b = {0};
    BcStatus st = bc_api_serialize(d, &b, e);
    BcRecordRef ref = {"whole_life", kind, wl_text(v, "id"), wl_text(v, field),
                       !strcmp(field, "preview_hash") ? "preview" : "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &ref, (BcStringView){b.data, b.len}, e);
    bc_string_free(&b);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus wl_exact(BcStore *s, const char *project, const char *ns, const char *kind, yyjson_val *pin,
                  BcJson *out, BcError *e) {
    if (!bc_api_identifier(wl_text(pin, "id")) || strlen(wl_text(pin, "content_hash")) != 64)
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_REFERENCE_PIN_INVALID");
    PGresult *r = NULL;
    BcStatus st = wl_sql(
        s,
        "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND octet_length(raw_bytes)<=16777216",
        6,
        (const char *[]){s->workspace, project, ns, kind, wl_text(pin, "id"), wl_text(pin, "content_hash")},
        &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REFERENCE_UNRESOLVED");
    if (st == BC_OK)
        st = bc_api_bytea_json(r, 0, 0, out, e);
    PQclear(r);
    return st;
}
BcStatus wl_lookup(BcStore *s, const char *kind, const char *id, BcJson *out, char project[37], BcError *e) {
    return bc_api_record_lookup(s, "whole_life", kind, id, out, project, e);
}
BcStatus wl_access(BcStore *s, const char *project, const char *kind, yyjson_val *v, BcError *e) {
    BcRecordRef ref = {"whole_life", kind, wl_text(v, "id"),
                       wl_text(v, !strcmp(kind, "ExtensionChangePreview") ? "preview_hash" : "content_hash"),
                       !strcmp(kind, "ExtensionChangePreview") ? "preview" : "record"};
    return bc_api_whole_life_record_access(s, project, &ref, e);
}
BcStatus wl_project_lock(BcStore *s, const char *project, BcJson *out, BcError *e) {
    PGresult *r = NULL;
    BcStatus st = wl_sql(s,
                         "SELECT 1 FROM carbon.heads h JOIN carbon.projects p "
                         "ON(p.workspace_id,p.id)=(h.workspace_id,h.project_id) WHERE "
                         "h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND "
                         "h.slot_kind='project' AND h.slot_id=$2::uuid AND NOT p.archived FOR UPDATE OF h",
                         2, (const char *[]){s->workspace, project}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_CONFLICT, "PROJECT_NOT_ACTIVE");
    PQclear(r);
    if (st == BC_OK && out)
        st = bc_api_get_project(s, project, out, e);
    return st;
}
BcStatus wl_response(BcSchemaRegistry *schemas, const char *definition, BcJson *j, unsigned status,
                     BcApiResponse *out, BcError *e) {
    return bc_api_json_response_for(schemas, "whole_life", definition, j, status, out, e);
}
BcStatus wl_state_sources(BcStore *s, yyjson_val *state, const char *project, BcJson *policy,
                          BcJson *resources, BcError *e) {
    BcStatus st =
        wl_exact(s, project, "whole_life", "ExtensionPolicy", wl_get(state, "policy_ref"), policy, e);
    if (st == BC_OK)
        st = wl_access(s, project, "ExtensionPolicy", yyjson_doc_get_root(policy->doc), e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *array = d ? yyjson_mut_arr(d) : NULL;
    bool ok = array != NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(wl_get(state, "resource_revision_refs"));
    yyjson_val *v;
    const char *seen[7];
    size_t count = 0;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        const char *type = wl_text(v, "resource_type");
        if (count >= 7) {
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_RESOURCE_PIN_LIMIT");
            break;
        }
        for (size_t i = 0; i < count; i++)
            if (!strcmp(seen[i], type))
                st = bc_api_error(e, BC_INVALID_INPUT, "DUPLICATE_RESOURCE_TYPE");
        if (st != BC_OK)
            break;
        seen[count++] = type;
        BcJson resource = {0};
        st = wl_exact(s, project, "whole_life", "ExtensionResourceRevision", wl_get(v, "revision"), &resource,
                      e);
        yyjson_val *r = yyjson_doc_get_root(resource.doc);
        if (st == BC_OK && strcmp(type, wl_text(r, "resource_type")))
            st = bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_TYPE_MISMATCH");
        if (st == BC_OK)
            st = wl_access(s, project, "ExtensionResourceRevision", r, e);
        if (st == BC_OK)
            ok = ok && yyjson_mut_arr_append(array, yyjson_val_mut_copy(d, r));
        bc_json_free(&resource);
    }
    if (d)
        yyjson_mut_doc_set_root(d, array);
    if (st == BC_OK)
        st = ok ? wl_freeze(d, resources, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_mut_doc_free(d);
    return st;
}
