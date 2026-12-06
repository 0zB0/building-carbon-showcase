#include "bc/calculation.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *str(yyjson_val *v, const char *key) {
    return yyjson_get_str(yyjson_obj_get(v, key));
}
static const char *query(const BcApiRequest *r, const char *key) {
    for (size_t i = 0; i < r->query_count; i++)
        if (!strcmp(r->queries[i].name, key))
            return r->queries[i].value;
    return NULL;
}
BcStatus bc_api_record_lookup(BcStore *s, const char *ns, const char *kind, const char *id, BcJson *json,
                              char project[37], BcError *e) {
    if (!bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "RECORD_NOT_FOUND");
    const char *p[] = {s->workspace, ns, kind, id};
    bool generated =
        (!strcmp(ns, "base") && (!strcmp(kind, "ScenarioRevision") || !strcmp(kind, "ChangePreview"))) ||
        (!strcmp(ns, "quantity") && !strcmp(kind, "RebaseReceipt"));
    PGresult *r = NULL;
    BcStatus st =
        bc_api_db_query(s,
                        "SELECT project_id,content_hash,octet_length(raw_bytes) FROM carbon.records "
                        "WHERE workspace_id=$1::uuid AND namespace=$2 AND kind=$3 AND id=$4::uuid ORDER BY "
                        "project_id LIMIT 2",
                        4, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, PQntuples(r) ? BC_CONFLICT : BC_INVALID_INPUT,
                          PQntuples(r) ? "RECORD_SCOPE_AMBIGUOUS" : "RECORD_NOT_FOUND");
    char hash[65] = {0};
    if (st == BC_OK && strtoull(PQgetvalue(r, 0, 2), NULL, 10) > (generated ? 256u : 16u) * 1024u * 1024u)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "RECORD_RESPONSE_LIMIT");
    if (st == BC_OK) {
        (void)snprintf(project, 37, "%s", PQgetvalue(r, 0, 0));
        (void)snprintf(hash, sizeof(hash), "%s", PQgetvalue(r, 0, 1));
    }
    PQclear(r);
    if (st == BC_OK && generated)
        st = bc_api_heavy_guard(s, e);
    BcString bytes = {0};
    BcRecordRef ref = {ns, kind, id, hash, "record"};
    if (st == BC_OK)
        st = bc_store_record_get(s, project, &ref, &bytes, e);
    if (st == BC_OK)
        st = generated ? bc_calculation_private_parse(&bc_system_allocator, bytes.data, bytes.len, json, e)
                       : bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, json, e);
    if (st == BC_OK) {
        yyjson_val *root = yyjson_doc_get_root(json->doc);
        const char *fields[] = {"content_hash", "state_hash", "result_hash", "preview_hash", "input_hash"};
        for (size_t i = 0; i < 5; i++) {
            yyjson_val *member = yyjson_obj_get(root, fields[i]);
            if (!member)
                continue;
            if (!yyjson_is_str(member) || yyjson_get_len(member) != 64 ||
                memcmp(yyjson_get_str(member), hash, 64))
                st = bc_api_error(e, BC_STORAGE_FAILURE, "RECORD_STORAGE_HASH_MISMATCH");
            break;
        }
    }
    /* Typed read handler validates the proper schema and hash profile. */
    bc_string_free(&bytes);
    return st;
}
BcStatus bc_api_record_page(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                            const char *project, const char *ns, const char *kind, const char *page_type,
                            BcApiResponse *out, BcError *e) {
    if (!bc_api_identifier(project))
        return bc_api_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    const char *scenario = query(req, "scenario_id");
    if ((req->cursor && !bc_api_identifier(req->cursor)) || (scenario && !bc_api_identifier(scenario)))
        return bc_api_error(e, BC_INVALID_INPUT, "CURSOR_OR_FILTER_INVALID");
    if (req->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
    size_t limit = req->limit ? req->limit : 50;
    bool generated = !strcmp(ns, "base") && !strcmp(kind, "ScenarioRevision");
    BcJson current = {0};
    BcStatus st = bc_api_get_project(s, project, &current, e);
    bc_json_free(&current);
    if (st == BC_OK && generated)
        st = bc_api_heavy_guard(s, e);
    char count[8];
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *p[] = {s->workspace, project, ns, kind, req->cursor, count, scenario};
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "SELECT id,content_hash,octet_length(raw_bytes) FROM carbon.records WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND namespace=$3 AND kind=$4 AND ($5::uuid IS NULL OR id>$5::uuid) "
            "AND ($7::text IS NULL OR projection->>'scenario_id'=$7) ORDER BY id LIMIT $6::integer",
            7, p, &r, e);
    int rows = st == BC_OK ? PQntuples(r) : 0;
    size_t available = (size_t)rows > limit ? limit : (size_t)rows, items = 0, bytes = 0;
    size_t budget = (generated ? 64u : 4u) * 1024u * 1024u - 4096u;
    for (; st == BC_OK && items < available; items++) {
        unsigned long long n = strtoull(PQgetvalue(r, (int)items, 2), NULL, 10);
        if (n > budget) {
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "PAGE_RESPONSE_LIMIT");
            break;
        }
        if (n > budget - bytes)
            break;
        bytes += (size_t)n;
    }
    yyjson_mut_doc *doc = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    if (st == BC_OK && !doc)
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *array = doc ? yyjson_mut_arr(doc) : NULL;
    bool ok = root && array;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    for (size_t i = 0; st == BC_OK && i < items; i++) {
        BcRecordRef ref = {ns, kind, PQgetvalue(r, (int)i, 0), PQgetvalue(r, (int)i, 1), "record"};
        BcString raw = {0};
        BcJson item = {0};
        if (!strcmp(ns, "base") && !strcmp(kind, "ScenarioRevision"))
            st = bc_api_scenario_record_access(s, project, &ref, e);
        if (st == BC_OK)
            st = bc_store_record_get(s, project, &ref, &raw, e);
        if (st == BC_OK)
            st = generated ? bc_calculation_private_parse(&bc_system_allocator, raw.data, raw.len, &item, e)
                           : bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, &item, e);
        if (st == BC_OK) {
            char hash[65];
            BcCanonicalProfile profile = !strcmp(ns, "base")         ? BC_CANONICAL_BASE
                                         : !strcmp(ns, "whole_life") ? BC_CANONICAL_WHOLE_LIFE
                                                                     : BC_CANONICAL_QUANTITY;
            st = bc_canonical_digest_ex(
                &bc_system_allocator, profile, yyjson_doc_get_root(item.doc), "record",
                generated ? BC_CALCULATION_PRIVATE_CANONICAL_BYTES : 32u * 1024u * 1024u, hash, e);
            if (st == BC_OK && (strcmp(hash, ref.hash) ||
                                (str(yyjson_doc_get_root(item.doc), "content_hash") &&
                                 strcmp(hash, str(yyjson_doc_get_root(item.doc), "content_hash")))))
                st = bc_api_error(e, BC_STORAGE_FAILURE, "PAGE_RECORD_INTEGRITY_FAILED");
        }
        if (st == BC_OK)
            ok = ok && yyjson_mut_arr_append(array, yyjson_val_mut_copy(doc, yyjson_doc_get_root(item.doc)));
        bc_json_free(&item);
        bc_string_free(&raw);
    }
    if (st == BC_OK) {
        ok = ok && yyjson_mut_obj_add_val(doc, root, "items", array);
        if ((size_t)rows > items)
            ok = ok && bc_api_put_string(doc, root, "next_cursor", PQgetvalue(r, (int)items - 1, 0));
        else
            ok = ok && yyjson_mut_obj_add_null(doc, root, "next_cursor");
        if (!ok)
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
        else if (!generated)
            st = bc_api_mut_response_for(schemas, ns, page_type, doc, 200, out, e);
        else {
            BcString raw = {0};
            BcJson page = {0};
            st = bc_api_serialize(doc, &raw, e);
            if (st == BC_OK)
                st = bc_calculation_private_parse(&bc_system_allocator, raw.data, raw.len, &page, e);
            if (st == BC_OK)
                st = bc_api_generated_response(schemas, page_type, &page, 200, out, e);
            bc_string_free(&raw);
            bc_json_free(&page);
        }
    }
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    yyjson_mut_doc_free(doc);
    PQclear(r);
    return st;
}
BcStatus bc_api_scenario_head(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                              const char *scenario_id, BcApiResponse *out, BcError *error) {
    BcSlot slot = {"base", "scenario", scenario_id};
    BcString bytes = {0};
    BcJson scenario = {0};
    BcStatus status = bc_store_head_get(store, project, &slot, &bytes, error);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &scenario, error);
    yyjson_val *value = yyjson_doc_get_root(scenario.doc);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "ScenarioRevision", value, error);
    BcRecordRef ref = {"base", "ScenarioRevision", str(value, "id"), str(value, "content_hash"), "record"};
    if (status == BC_OK)
        status = bc_api_scenario_record_access(store, project, &ref, error);
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *pin = doc ? yyjson_mut_obj(doc) : NULL;
    if (status == BC_OK && (!doc || !root || !pin))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_HEAD_MEMORY");
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    if (status == BC_OK) {
        bool ok = bc_api_put_string(doc, root, "workspace_id", store->workspace) &&
                  bc_api_put_string(doc, root, "project_id", project) &&
                  bc_api_put_string(doc, root, "scenario_id", scenario_id) &&
                  bc_api_copy_member(doc, pin, "id", value) &&
                  bc_api_copy_member(doc, pin, "content_hash", value) &&
                  yyjson_mut_obj_add_val(doc, root, "current_revision_ref", pin) &&
                  yyjson_mut_obj_add_val(doc, root, "current_version",
                                         yyjson_val_mut_copy(doc, yyjson_obj_get(value, "version")));
        status = ok ? bc_api_mut_response_for(schemas, "quantity", "CoreScenarioHead", doc, 200, out, error)
                    : bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_HEAD_MEMORY");
    }
    if (status == BC_OK) {
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", ref.hash);
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    yyjson_mut_doc_free(doc);
    bc_json_free(&scenario);
    bc_string_free(&bytes);
    return status;
}
static int reference_compare(const void *left, const void *right) {
    return strcmp(str(*(yyjson_val *const *)left, "id"), str(*(yyjson_val *const *)right, "id"));
}
static BcStatus section_check(yyjson_val *section, yyjson_val **refs, size_t count, BcError *e) {
    BcStringView raw = bc_json_number(yyjson_obj_get(section, "record_count"));
    char number[32];
    if (!raw.data || raw.len >= sizeof(number))
        return bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_COUNT_INVALID");
    memcpy(number, raw.data, raw.len);
    number[raw.len] = 0;
    if (strtoull(number, NULL, 10) != count)
        return bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_COUNT_MISMATCH");
    yyjson_val **sorted = malloc((count ? count : 1) * sizeof(*sorted));
    if (!sorted)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    if (count)
        memcpy(sorted, refs, count * sizeof(*sorted));
    qsort(sorted, count, sizeof(*sorted), reference_compare);
    BcStatus st = BC_OK;
    for (size_t i = 1; i < count; i++)
        if (!strcmp(str(sorted[i - 1], "id"), str(sorted[i], "id")))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_DUPLICATE_RECORD");
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    BcJson parsed = {0};
    BcString bytes = {0};
    if (st == BC_OK && !doc)
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    if (st == BC_OK) {
        yyjson_mut_val *root = yyjson_mut_obj(doc), *records = yyjson_mut_arr(doc);
        bool ok = root && records;
        yyjson_mut_doc_set_root(doc, root);
        for (size_t i = 0; i < count; i++)
            ok = ok && yyjson_mut_arr_append(records, yyjson_val_mut_copy(doc, sorted[i]));
        ok = ok && yyjson_mut_obj_add_val(doc, root, "records", records);
        st = ok ? bc_api_serialize(doc, &bytes, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    }
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &parsed, e);
    if (st == BC_OK) {
        char hash[65];
        st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(parsed.doc),
                                 "record", hash, e);
        if (st == BC_OK && strcmp(hash, str(section, "section_hash")))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_SECTION_HASH_MISMATCH");
    }
    free(sorted);
    yyjson_mut_doc_free(doc);
    bc_json_free(&parsed);
    bc_string_free(&bytes);
    return st;
}
BcStatus bc_api_dataset_records(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                const char *id, BcApiResponse *out, BcError *e) {
    const char *wanted = query(req, "kind");
    const char *names[] = {"model_revision", "element_revision", "material_use", "product",
                           "declaration",    "impact",           "evidence",     "quantity"};
    const char *kinds[] = {"ModelRevision",   "ElementRevision",     "MaterialUseRevision",
                           "ProductRevision", "DeclarationRevision", "ImpactObservation",
                           "Evidence",        "QuantityObservation"};
    const char *kind = NULL;
    for (size_t i = 0; wanted && i < 8; i++)
        if (!strcmp(wanted, names[i]))
            kind = kinds[i];
    if (!kind)
        return bc_api_error(e, BC_INVALID_INPUT, "DATASET_KIND_REQUIRED");
    if ((req->cursor && !bc_api_identifier(req->cursor)) || req->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "CURSOR_OR_PAGE_LIMIT_INVALID");
    size_t limit = req->limit ? req->limit : 50;
    BcJson manifest = {0};
    char project[37];
    BcStatus st = bc_api_record_lookup(s, "base", "DatasetManifest", id, &manifest, project, e);
    yyjson_val *root = manifest.doc ? yyjson_doc_get_root(manifest.doc) : NULL, *section = NULL;
    if (st == BC_OK)
        st = bc_api_artifact_refs_access(s, project, yyjson_obj_get(root, "artifacts"), e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "DatasetManifest", root, e);
    if (st == BC_OK) {
        char hash[65];
        st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, root, "record", hash, e);
        if (st == BC_OK && strcmp(hash, str(root, "content_hash")))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_INTEGRITY_FAILED");
    }
    size_t i, n;
    yyjson_val *candidate;
    yyjson_arr_foreach(yyjson_obj_get(root, "sections"), i, n,
                       candidate) if (!strcmp(str(candidate, "kind"), wanted)) {
        if (section)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_SECTION_DUPLICATE");
        section = candidate;
    }
    if (st == BC_OK && !section)
        st = bc_api_error(e, BC_INVALID_INPUT, "DATASET_SECTION_NOT_FOUND");
    size_t count = yyjson_arr_size(yyjson_obj_get(section, "record_refs"));
    yyjson_val **refs = st == BC_OK ? malloc((count ? count : 1) * sizeof(*refs)) : NULL;
    if (st == BC_OK && !refs)
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    size_t used = 0;
    yyjson_arr_foreach(yyjson_obj_get(section, "record_refs"), i, n, candidate) {
        if (refs)
            refs[used++] = candidate;
    }
    if (st == BC_OK)
        st = section_check(section, refs, count, e);
    /* Section order is frozen; cursor is the last exact revision ID. */
    size_t start = 0;
    if (st == BC_OK && req->cursor) {
        bool found = false;
        for (i = 0; i < count; i++)
            if (!strcmp(str(refs[i], "id"), req->cursor)) {
                start = i + 1;
                found = true;
                break;
            }
        if (!found)
            st = bc_api_error(e, BC_INVALID_INPUT, "DATASET_CURSOR_INVALID");
    }
    size_t end = count - start > limit ? start + limit : count, bytes = 0;
    /* Metadata preflight before fetching any potentially large record. */
    for (i = start; st == BC_OK && i < end; i++) {
        const char *p[] = {s->workspace, project, kind, str(refs[i], "id"), str(refs[i], "content_hash")};
        PGresult *r = NULL;
        st = bc_api_db_query(
            s,
            "SELECT octet_length(raw_bytes) FROM carbon.records WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND namespace='base' AND kind=$3 AND id=$4::uuid AND content_hash=$5",
            5, p, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_PIN_MISSING");
        if (st == BC_OK) {
            unsigned long long size = strtoull(PQgetvalue(r, 0, 0), NULL, 10);
            if (size > 4u * 1024u * 1024u - bytes)
                st = bc_api_error(e, BC_RESOURCE_LIMIT, "PAGE_RESPONSE_LIMIT");
            else
                bytes += (size_t)size;
        }
        PQclear(r);
    }
    yyjson_mut_doc *doc = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    if (st == BC_OK && !doc)
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    yyjson_mut_val *page = doc ? yyjson_mut_obj(doc) : NULL, *items = doc ? yyjson_mut_arr(doc) : NULL,
                   *pin = doc ? yyjson_mut_obj(doc) : NULL;
    bool ok = page && items && pin;
    if (doc)
        yyjson_mut_doc_set_root(doc, page);
    for (i = start; st == BC_OK && i < end; i++) {
        BcRecordRef ref = {"base", kind, str(refs[i], "id"), str(refs[i], "content_hash"), "record"};
        BcString raw = {0};
        BcJson item = {0};
        st = bc_store_record_get(s, project, &ref, &raw, e);
        if (st == BC_OK)
            st = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, &item, e);
        if (st == BC_OK) {
            char hash[65];
            st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(item.doc),
                                     "record", hash, e);
            if (st == BC_OK &&
                (strcmp(hash, ref.hash) || strcmp(hash, str(yyjson_doc_get_root(item.doc), "content_hash"))))
                st = bc_api_error(e, BC_STORAGE_FAILURE, "DATASET_RECORD_INTEGRITY_FAILED");
            if (st == BC_OK)
                ok = ok &&
                     yyjson_mut_arr_append(items, yyjson_val_mut_copy(doc, yyjson_doc_get_root(item.doc)));
        }
        bc_json_free(&item);
        bc_string_free(&raw);
    }
    if (st == BC_OK) {
        ok = ok && bc_api_put_string(doc, pin, "id", id) &&
             bc_api_put_string(doc, pin, "content_hash", str(root, "content_hash")) &&
             yyjson_mut_obj_add_val(doc, page, "dataset_revision_ref", pin) &&
             bc_api_put_string(doc, page, "kind", wanted) &&
             yyjson_mut_obj_add_val(doc, page, "items", items) &&
             bc_api_put_string(doc, page, "section_hash", str(section, "section_hash"));
        if (end < count)
            ok = ok && bc_api_put_string(doc, page, "next_cursor", str(refs[end - 1], "id"));
        else
            ok = ok && yyjson_mut_obj_add_null(doc, page, "next_cursor");
        st = ok ? bc_api_mut_response(schemas, "DatasetRecordsPage", doc, 200, out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    }
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", str(section, "section_hash"));
    }
    free(refs);
    yyjson_mut_doc_free(doc);
    bc_json_free(&manifest);
    return st;
}
