#include "bc/calculation.h"
#include "internal.h"
#include "reports.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char **ids;
    size_t count, capacity, nodes, max_nodes;
} References;
static BcStatus add(References *r, yyjson_val *v, BcError *e) {
    const char *id = yyjson_get_str(v);
    if (!id || yyjson_get_len(v) != 36 || !bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "RESPONSE_EVIDENCE_REFERENCE_INVALID");
    if (r->count >= 100000)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "RESPONSE_EVIDENCE_LIMIT");
    if (r->count == r->capacity) {
        size_t capacity = r->capacity ? r->capacity * 2 : 64;
        const char **ids = realloc(r->ids, capacity * sizeof(*ids));
        if (!ids)
            return bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_ACCESS_MEMORY");
        r->capacity = capacity;
        r->ids = ids;
    }
    r->ids[r->count++] = id;
    return BC_OK;
}
static BcStatus collect(References *r, yyjson_val *v, size_t depth, BcError *e) {
    if (depth > 64 || ++r->nodes > r->max_nodes)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "RESPONSE_ACCESS_COMPLEXITY");
    if (yyjson_is_obj(v)) {
        /* Only Evidence IDs belong to the Evidence lookup below. A typed URL
         * receipt also pins a source artifact and enforces its own fresh ACL;
         * its ID is an artifact ID, never an invented Evidence revision. */
        if (yyjson_obj_get(v, "source_document_id") && yyjson_obj_get(v, "source_content_hash") &&
            yyjson_obj_get(v, "locator") && yyjson_obj_get(v, "source_text") &&
            yyjson_obj_get(v, "supported_claim")) {
            BcStatus st = add(r, yyjson_obj_get(v, "id"), e);
            if (st != BC_OK)
                return st;
        }
        size_t i, n;
        yyjson_val *key, *child;
        yyjson_obj_foreach(v, i, n, key, child) {
            if (yyjson_equals_str(key, "evidence_ids")) {
                size_t j, count;
                yyjson_val *id;
                yyjson_arr_foreach(child, j, count, id) {
                    BcStatus st = add(r, id, e);
                    if (st != BC_OK)
                        return st;
                }
            }
            BcStatus st = collect(r, child, depth + 1, e);
            if (st != BC_OK)
                return st;
        }
    } else if (yyjson_is_arr(v)) {
        size_t i, n;
        yyjson_val *child;
        yyjson_arr_foreach(v, i, n, child) {
            BcStatus st = collect(r, child, depth + 1, e);
            if (st != BC_OK)
                return st;
        }
    }
    return BC_OK;
}
static int compare(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}
BcStatus bc_api_artifact_refs_access(BcStore *s, const char *project, yyjson_val *artifacts, BcError *e) {
    if (!bc_api_identifier(project) || !yyjson_is_arr(artifacts) || yyjson_arr_size(artifacts) > 20000)
        return bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ARTIFACT_REFS_INVALID");
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "SOURCE_ACCESS_MEMORY");
    yyjson_mut_val *array = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc, array);
    bool ok = array != NULL;
    yyjson_arr_iter iterator = yyjson_arr_iter_with(artifacts);
    yyjson_val *artifact;
    while (ok && (artifact = yyjson_arr_iter_next(&iterator))) {
        yyjson_mut_val *ref = yyjson_mut_obj(doc);
        ok = ref && bc_api_copy_member(doc, ref, "artifact_id", artifact) &&
             bc_api_copy_member(doc, ref, "content_hash", artifact) && yyjson_mut_arr_append(array, ref);
    }
    BcString bytes = {0};
    BcStatus status =
        ok ? bc_api_serialize(doc, &bytes, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "SOURCE_ACCESS_MEMORY");
    const char *p[] = {s->workspace, project, bytes.data, s->issuer, s->subject};
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            s,
            "WITH grants AS MATERIALIZED (SELECT artifact_id FROM carbon.artifact_grants WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$4 AND actor_sub=$5 AND active "
            "FOR SHARE), requested AS (SELECT DISTINCT artifact_id,content_hash FROM "
            "jsonb_to_recordset($3::jsonb) AS x(artifact_id uuid,content_hash text)) "
            "SELECT count(*),count(*) FILTER(WHERE a.id IS NOT NULL AND (a.visibility='workspace_members' "
            "OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id))) FROM requested r LEFT JOIN "
            "carbon.artifacts a ON a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND "
            "a.id=r.artifact_id AND a.sha256=r.content_hash",
            5, p, &rows, e);
    if (status == BC_OK && strcmp(PQgetvalue(rows, 0, 0), PQgetvalue(rows, 0, 1)))
        status = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    PQclear(rows);
    bc_string_free(&bytes);
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_api_response_access(BcStore *s, const BcApiResponse *out, BcError *e) {
    if (!out->body.data || strcmp(out->content_type, "application/json"))
        return BC_OK;
    BcJson json = {0};
    BcStatus st =
        out->generated_document
            ? bc_calculation_private_parse(&bc_system_allocator, out->body.data, out->body.len, &json, e)
            : bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &json, e);
    References refs = {.max_nodes = out->generated_document ? 12000000u : 1000000u};
    yyjson_val *root = yyjson_doc_get_root(json.doc);
    if (st == BC_OK && yyjson_is_obj(root) && yyjson_obj_get(root, "artifacts")) {
        if (yyjson_obj_get(root, "snapshot_result_hash") && yyjson_obj_get(root, "state_hash"))
            st = bc_api_report_response_access(s, root, e);
        else
            st =
                bc_api_artifact_refs_access(s, out->authorized_project, yyjson_obj_get(root, "artifacts"), e);
    }
    if (st == BC_OK)
        st = collect(&refs, yyjson_doc_get_root(json.doc), 0, e);
    if (st == BC_OK && refs.count && !bc_api_identifier(out->authorized_project))
        st = bc_api_error(e, BC_INVALID_INPUT, "RESPONSE_SCOPE_UNRESOLVED");
    char *ids = NULL;
    if (st == BC_OK && refs.count) {
        qsort(refs.ids, refs.count, sizeof(*refs.ids), compare);
        size_t count = 0;
        for (size_t i = 0; i < refs.count; i++)
            if (!i || strcmp(refs.ids[i], refs.ids[i - 1]))
                refs.ids[count++] = refs.ids[i];
        refs.count = count;
        if (count > 20000)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "RESPONSE_EVIDENCE_LIMIT");
        ids = st == BC_OK ? malloc(count * 37 + 2) : NULL;
        if (st == BC_OK && !ids)
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_ACCESS_MEMORY");
        if (st == BC_OK) {
            size_t used = 0;
            ids[used++] = '{';
            for (size_t i = 0; i < count; i++) {
                if (i)
                    ids[used++] = ',';
                memcpy(ids + used, refs.ids[i], 36);
                used += 36;
            }
            ids[used++] = '}';
            ids[used] = 0;
            const char *p[] = {s->workspace, out->authorized_project, ids, s->issuer, s->subject};
            PGresult *result = NULL;
            st = bc_api_db_query(
                s,
                "WITH grants AS MATERIALIZED (SELECT artifact_id FROM carbon.artifact_grants WHERE "
                "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$4 AND actor_sub=$5 AND active "
                "FOR SHARE) "
                "SELECT count(*) FROM carbon.records e JOIN carbon.artifacts a ON "
                "a.workspace_id=e.workspace_id AND a.project_id=e.project_id AND "
                "a.id=(e.projection->>'source_document_id')::uuid "
                "AND a.sha256=e.projection->>'source_content_hash' WHERE e.workspace_id=$1::uuid AND "
                "e.project_id=$2::uuid "
                "AND e.namespace='base' AND e.kind='Evidence' AND e.id=ANY($3::uuid[]) AND "
                "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE "
                "g.artifact_id=a.id))",
                5, p, &result, e);
            if (st == BC_OK &&
                (PQntuples(result) != 1 || strtoull(PQgetvalue(result, 0, 0), NULL, 10) != count))
                st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
            PQclear(result);
        }
    }
    free(ids);
    free(refs.ids);
    bc_json_free(&json);
    return st;
}
