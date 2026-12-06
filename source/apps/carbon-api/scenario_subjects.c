#include "scenario_subjects.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUBJECT_MAX_NODES 320000u
#define SUBJECT_PAGE_BYTES (4u * 1024u * 1024u)
#define SUBJECT_MARKER_BYTES 8192u
#define SUBJECT_BATCH 1000u

typedef struct {
    const char *wire, *definition;
    bool material_filter, variant_filter;
} SubjectKind;
static const SubjectKind subject_kinds[] = {
    {"material_use", "MaterialUseRevision", true, false},
    {"mapping_decision", "MappingDecision", true, false},
    {"product", "ProductRevision", false, true},
    {"impact", "ImpactObservation", false, true},
    {"quantity", "QuantityObservation", false, false},
    {"quantity_selection", "QuantitySelection", true, false},
    {"application_requirements", "ApplicationRequirementSet", false, false},
    {"evidence", "Evidence", false, false},
    {"declaration", "DeclarationRevision", false, false},
    {"mapping_rule", "MappingRule", false, false},
    {"methodology_profile", "MethodologyProfileRevision", false, false},
};
static yyjson_val *get(yyjson_val *value, const char *key) {
    return yyjson_obj_get(value, key);
}
static const char *text(yyjson_val *value, const char *key) {
    const char *s = yyjson_get_str(get(value, key));
    return s ? s : "";
}
static const char *query(const BcApiRequest *request, const char *key) {
    for (size_t i = 0; i < request->query_count; i++)
        if (!strcmp(request->queries[i].name, key))
            return request->queries[i].value;
    return NULL;
}
static bool hash_valid(const char *s) {
    if (!s || strlen(s) != 64)
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    return true;
}
static bool count_value(yyjson_val *value, size_t *out) {
    BcStringView raw = bc_json_number(value);
    size_t count = 0;
    if (!raw.len || raw.len > 6)
        return false;
    for (size_t i = 0; i < raw.len; i++) {
        if (raw.data[i] < '0' || raw.data[i] > '9')
            return false;
        count = count * 10 + (size_t)(raw.data[i] - '0');
    }
    if (count > SUBJECT_MAX_NODES)
        return false;
    *out = count;
    return true;
}
static BcStatus memory_error(BcError *error) {
    return bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_SUBJECT_MEMORY");
}
static bool copy(yyjson_mut_doc *doc, yyjson_mut_val *object, const char *key, yyjson_val *value) {
    return value && yyjson_mut_obj_add_val(doc, object, key, yyjson_val_mut_copy(doc, value));
}
static yyjson_mut_val *pin(yyjson_mut_doc *doc, const char *id, const char *hash) {
    yyjson_mut_val *value = yyjson_mut_obj(doc);
    return value && bc_api_put_string(doc, value, "id", id) &&
                   bc_api_put_string(doc, value, "content_hash", hash)
               ? value
               : NULL;
}
static BcStatus encode(yyjson_mut_doc *doc, BcString *raw, BcError *error) {
    return bc_api_serialize(doc, raw, error);
}
static BcStatus parse(BcStore *store, BcString *raw, size_t maximum, BcJson *out, BcError *error) {
    if (raw->len > maximum)
        return bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_SUBJECT_BYTE_LIMIT");
    BcJsonLimits limits = bc_json_limits();
    limits.max_bytes = maximum;
    return bc_json_parse(store->allocator, raw->data, raw->len, &limits, out, error);
}

/* This is an auxiliary index seal, not a new domain canonicalisation profile.
 * All components are validated ASCII typed identifiers. NUL separates fields. */
static BcStatus digest_begin(EVP_MD_CTX **out, BcError *error) {
    static const char prefix[] = "building-carbon:scenario-selected-source-index:v1";
    *out = EVP_MD_CTX_new();
    if (!*out)
        return memory_error(error);
    if (EVP_DigestInit_ex(*out, EVP_sha256(), NULL) != 1 ||
        EVP_DigestUpdate(*out, prefix, sizeof(prefix)) != 1)
        return bc_api_error(error, BC_INTERNAL_ERROR, "SCENARIO_SUBJECT_INDEX_DIGEST");
    return BC_OK;
}
static BcStatus digest_pin(EVP_MD_CTX *context, const char *ns, const char *kind,
                           const char *id, const char *hash, BcError *error) {
    const char *fields[] = {ns, kind, id, hash};
    for (size_t i = 0; i < 4; i++)
        if (EVP_DigestUpdate(context, fields[i], strlen(fields[i]) + 1) != 1)
            return bc_api_error(error, BC_INTERNAL_ERROR, "SCENARIO_SUBJECT_INDEX_DIGEST");
    return BC_OK;
}
static BcStatus digest_finish(EVP_MD_CTX *context, char out[65], BcError *error) {
    unsigned char bytes[32];
    unsigned length = 0;
    if (EVP_DigestFinal_ex(context, bytes, &length) != 1 || length != sizeof(bytes))
        return bc_api_error(error, BC_INTERNAL_ERROR, "SCENARIO_SUBJECT_INDEX_DIGEST");
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(bytes); i++) {
        out[i * 2] = hex[bytes[i] >> 4];
        out[i * 2 + 1] = hex[bytes[i] & 15];
    }
    out[64] = 0;
    return BC_OK;
}
static bool definition_valid(const char *value) {
    size_t length = value ? strlen(value) : 0;
    if (!length || length > 100)
        return false;
    for (size_t i = 0; i < length; i++)
        if (!((value[i] >= 'A' && value[i] <= 'Z') ||
              (value[i] >= 'a' && value[i] <= 'z') ||
              (i && value[i] >= '0' && value[i] <= '9') || (i && value[i] == '_')))
            return false;
    return true;
}
static BcStatus index_metadata(BcStore *store, const char *project, const BcRecordRef *scenario,
                                PGresult **out, BcError *error) {
    const char *parameters[] = {store->workspace, project, scenario->id, scenario->hash};
    return bc_api_db_query(store,
        "SELECT target_namespace,target_kind,target_id::text,target_hash FROM carbon.record_edges "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' "
        "AND source_kind='ScenarioRevision' AND source_id=$3::uuid AND source_hash=$4 "
        "AND relation='selected_subject' ORDER BY target_namespace COLLATE \"C\",target_kind COLLATE \"C\",target_id LIMIT 320001",
        4, parameters, out, error);
}
static BcStatus metadata_digest(PGresult *rows, char hash[65], BcError *error) {
    if (PQntuples(rows) > (int)SUBJECT_MAX_NODES)
        return bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_SUBJECT_INDEX_LIMIT");
    EVP_MD_CTX *digest = NULL;
    BcStatus status = digest_begin(&digest, error);
    for (int i = 0; status == BC_OK && i < PQntuples(rows); i++) {
        const char *ns = PQgetvalue(rows, i, 0), *kind = PQgetvalue(rows, i, 1),
                   *id = PQgetvalue(rows, i, 2), *seal = PQgetvalue(rows, i, 3);
        if (strcmp(ns, "base") || !definition_valid(kind) || !bc_api_identifier(id) || !hash_valid(seal))
            status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_INDEX_INTEGRITY");
        if (status == BC_OK)
            status = digest_pin(digest, ns, kind, id, seal, error);
    }
    if (status == BC_OK)
        status = digest_finish(digest, hash, error);
    EVP_MD_CTX_free(digest);
    return status;
}
static int by_identity(const void *left, const void *right) {
    const BcDomainEntry *a = *(const BcDomainEntry *const *)left,
                        *b = *(const BcDomainEntry *const *)right;
    int order = strcmp(text(a->value, "id"), text(b->value, "id"));
    if (!order)
        order = strcmp(a->kind, b->kind);
    return order ? order : strcmp(a->hash, b->hash);
}
static int by_type(const void *left, const void *right) {
    const BcDomainEntry *a = *(const BcDomainEntry *const *)left,
                        *b = *(const BcDomainEntry *const *)right;
    int order = strcmp(a->kind, b->kind);
    if (!order)
        order = strcmp(text(a->value, "id"), text(b->value, "id"));
    return order ? order : strcmp(a->hash, b->hash);
}
static BcStatus link_batch(BcStore *store, const char *project, const BcRecordRef *scenario,
                           const BcDomainEntry *const *entries, size_t count, BcError *error) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *array = doc ? yyjson_mut_arr(doc) : NULL;
    bool ok = array != NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, array);
    for (size_t i = 0; ok && i < count; i++) {
        yyjson_mut_val *item = yyjson_mut_obj(doc);
        ok = item && bc_api_put_string(doc, item, "kind", entries[i]->kind) &&
             bc_api_put_string(doc, item, "id", text(entries[i]->value, "id")) &&
             bc_api_put_string(doc, item, "hash", entries[i]->hash) && yyjson_mut_arr_append(array, item);
    }
    BcString raw = {0};
    BcStatus status = ok ? encode(doc, &raw, error) : memory_error(error);
    const char *parameters[] = {store->workspace, project, scenario->id, scenario->hash, raw.data};
    PGresult *result = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(store,
            "INSERT INTO carbon.record_edges(workspace_id,project_id,source_namespace,source_kind,"
            "source_id,source_hash,relation,target_namespace,target_kind,target_id,target_hash) "
            "SELECT $1::uuid,$2::uuid,'base','ScenarioRevision',$3::uuid,$4,'selected_subject','base',"
            "x.kind,x.id,x.hash FROM jsonb_to_recordset($5::jsonb) AS x(kind text,id uuid,hash text) "
            "ON CONFLICT DO NOTHING RETURNING source_id", 5, parameters, &result, error);
    PQclear(result);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_api_scenario_subjects_index(BcStore *store, const char *project, yyjson_val *scenario,
                                       const BcDomainGraph *proposed, const BcDomainGraph *parent,
                                       BcError *error) {
    yyjson_val *nodes = get(scenario, "dependency_nodes");
    size_t node_count = yyjson_arr_size(nodes), source_count = 0, selected_count = 0, unresolved = 0;
    if (!store || !proposed || !bc_api_identifier(project) || !yyjson_is_arr(nodes) ||
        !bc_api_identifier(text(scenario, "id")) || !hash_valid(text(scenario, "content_hash")) ||
        strcmp(text(scenario, "project_id"), project) ||
        strcmp(text(scenario, "workspace_id"), store->workspace) || node_count > SUBJECT_MAX_NODES ||
        proposed->count > SUBJECT_MAX_NODES || (parent && parent->count > SUBJECT_MAX_NODES))
        return bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_SUBJECT_INDEX_ARGUMENT");
    size_t capacity = proposed->count + (parent ? parent->count : 0);
    const BcDomainEntry **sources = bc_alloc(store->allocator, (capacity ? capacity : 1) * sizeof(*sources));
    const BcDomainEntry **selected = bc_alloc(store->allocator, (node_count ? node_count : 1) * sizeof(*selected));
    if (!sources || !selected) {
        bc_free(store->allocator, sources);
        bc_free(store->allocator, selected);
        return memory_error(error);
    }
    const BcDomainGraph *graphs[] = {proposed, parent};
    for (size_t i = 0; i < 2; i++)
        if (graphs[i])
            for (size_t j = 0; j < graphs[i]->count; j++)
                if (!strcmp(graphs[i]->entries[j].namespace_name, "base"))
                    sources[source_count++] = &graphs[i]->entries[j];
    qsort(sources, source_count, sizeof(*sources), by_identity);
    BcStatus status = BC_OK;
    for (size_t i = 0; status == BC_OK && i < node_count; i++) {
        yyjson_val *ref = get(yyjson_arr_get(nodes, i), "revision");
        const char *id = text(ref, "id"), *hash = text(ref, "content_hash");
        if (!bc_api_identifier(id) || !hash_valid(hash)) {
            status = bc_api_error(error, BC_INVALID_INPUT, "SCENARIO_SUBJECT_NODE_PIN");
            break;
        }
        size_t low = 0, high = source_count;
        while (low < high) {
            size_t middle = low + (high - low) / 2;
            if (strcmp(text(sources[middle]->value, "id"), id) < 0)
                low = middle + 1;
            else
                high = middle;
        }
        const BcDomainEntry *found = NULL;
        for (; low < source_count && !strcmp(text(sources[low]->value, "id"), id); low++)
            if (!strcmp(sources[low]->hash, hash)) {
                if (found && strcmp(found->kind, sources[low]->kind)) {
                    status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_IDENTITY_AMBIGUOUS");
                    break;
                }
                found = sources[low];
            }
        if (found && definition_valid(found->kind))
            selected[selected_count++] = found;
        else
            unresolved++;
    }
    qsort(selected, selected_count, sizeof(*selected), by_type);
    EVP_MD_CTX *digest = NULL;
    if (status == BC_OK)
        status = digest_begin(&digest, error);
    for (size_t i = 0; status == BC_OK && i < selected_count; i++) {
        if (i && !by_type(&selected[i - 1], &selected[i])) {
            status = bc_api_error(error, BC_INVALID_INPUT, "SCENARIO_SUBJECT_DUPLICATE_SOURCE");
            break;
        }
        status = digest_pin(digest, "base", selected[i]->kind, text(selected[i]->value, "id"), selected[i]->hash, error);
    }
    char expected[65], actual[65];
    if (status == BC_OK)
        status = digest_finish(digest, expected, error);
    EVP_MD_CTX_free(digest);
    BcRecordRef scenario_ref = {"base", "ScenarioRevision", text(scenario, "id"), text(scenario, "content_hash"), "record"};
    for (size_t i = 0; status == BC_OK && i < selected_count; i += SUBJECT_BATCH) {
        size_t count = selected_count - i;
        if (count > SUBJECT_BATCH)
            count = SUBJECT_BATCH;
        status = link_batch(store, project, &scenario_ref, selected + i, count, error);
    }
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = index_metadata(store, project, &scenario_ref, &rows, error);
    if (status == BC_OK)
        status = metadata_digest(rows, actual, error);
    if (status == BC_OK && ((size_t)PQntuples(rows) != selected_count || strcmp(actual, expected)))
        status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_INDEX_INTEGRITY");
    PQclear(rows);
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    bool ok = root && copy(doc, root, "id", get(scenario, "id")) &&
        copy(doc, root, "workspace_id", get(scenario, "workspace_id")) &&
        copy(doc, root, "project_id", get(scenario, "project_id")) &&
        copy(doc, root, "created_at", get(scenario, "created_at")) &&
        copy(doc, root, "created_by", get(scenario, "created_by")) &&
        bc_api_put_string(doc, root, "index_version", "scenario-selected-sources-v1") &&
        yyjson_mut_obj_add_val(doc, root, "scenario_revision", pin(doc, scenario_ref.id, scenario_ref.hash)) &&
        yyjson_mut_obj_add_uint(doc, root, "dependency_node_count", node_count) &&
        yyjson_mut_obj_add_uint(doc, root, "indexed_source_count", selected_count) &&
        yyjson_mut_obj_add_uint(doc, root, "unresolved_node_count", unresolved) &&
        bc_api_put_string(doc, root, "selected_source_hash", status == BC_OK ? expected : "");
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    char marker_hash[65];
    if (status == BC_OK)
        status = ok ? bc_api_seal(doc, marker_hash, error) : memory_error(error);
    BcString raw = {0};
    if (status == BC_OK)
        status = encode(doc, &raw, error);
    if (status == BC_OK && raw.len > SUBJECT_MARKER_BYTES)
        status = bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_SUBJECT_MARKER_LIMIT");
    BcRecordRef marker = {"base", "ScenarioSubjectIndex", scenario_ref.id, marker_hash, "record"};
    if (status == BC_OK)
        status = bc_store_record_put(store, project, &marker, (BcStringView){raw.data, raw.len}, error);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    bc_free(store->allocator, sources);
    bc_free(store->allocator, selected);
    return status;
}

static BcStatus record_read(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                            const BcRecordRef *ref, size_t expected, const char *definition,
                            BcJson *out, BcError *error) {
    BcString raw = {0};
    BcStatus status = bc_store_record_get(store, project, ref, &raw, error);
    if (status == BC_OK && raw.len != expected)
        status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_RECORD_LENGTH");
    if (status == BC_OK)
        status = parse(store, &raw, SUBJECT_PAGE_BYTES, out, error);
    bc_string_free(&raw);
    yyjson_val *record = yyjson_doc_get_root(out->doc);
    if (status == BC_OK && definition)
        status = bc_schema_validate(schemas, "base", definition, record, error);
    char actual[65];
    if (status == BC_OK)
        status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, record, "record", actual, error);
    if (status == BC_OK && (strcmp(actual, ref->hash) || strcmp(text(record, "id"), ref->id) ||
        strcmp(text(record, "workspace_id"), store->workspace) ||
        (get(record, "project_id") && strcmp(text(record, "project_id"), project))))
        status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_RECORD_INTEGRITY");
    if (status == BC_OK && get(record, "content_hash") && strcmp(text(record, "content_hash"), ref->hash))
        status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_RECORD_INTEGRITY");
    return status;
}
static BcStatus marker_read(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                            const BcRecordRef *scenario, BcJson *marker, BcError *error) {
    const char *parameters[] = {store->workspace, project, scenario->id};
    PGresult *meta = NULL;
    BcStatus status = bc_api_db_query(store,
        "SELECT content_hash,octet_length(raw_bytes)::text FROM carbon.records WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' "
        "AND kind='ScenarioSubjectIndex' AND id=$3::uuid", 3, parameters, &meta, error);
    if (status == BC_OK && PQntuples(meta) != 1)
        status = bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "SCENARIO_SUBJECT_INDEX_UNAVAILABLE");
    size_t length = status == BC_OK ? (size_t)strtoull(PQgetvalue(meta, 0, 1), NULL, 10) : 0;
    if (status == BC_OK && (!length || length > SUBJECT_MARKER_BYTES))
        status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_MARKER_INTEGRITY");
    BcRecordRef ref = {"base", "ScenarioSubjectIndex", scenario->id,
                       status == BC_OK ? PQgetvalue(meta, 0, 0) : "", "record"};
    if (status == BC_OK)
        status = record_read(store, schemas, project, &ref, length, NULL, marker, error);
    yyjson_val *root = yyjson_doc_get_root(marker->doc), *pin_value = get(root, "scenario_revision");
    size_t nodes = 0, records = 0, unresolved = 0;
    if (status == BC_OK && (yyjson_obj_size(root) != 12 ||
        strcmp(text(root, "index_version"), "scenario-selected-sources-v1") ||
        strcmp(text(pin_value, "id"), scenario->id) || strcmp(text(pin_value, "content_hash"), scenario->hash) ||
        !count_value(get(root, "dependency_node_count"), &nodes) ||
        !count_value(get(root, "indexed_source_count"), &records) ||
        !count_value(get(root, "unresolved_node_count"), &unresolved) || nodes != records + unresolved ||
        !hash_valid(text(root, "selected_source_hash"))))
        status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_MARKER_INTEGRITY");
    if (status == BC_OK && unresolved)
        status = bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "SCENARIO_SUBJECT_INDEX_UNSUPPORTED_NODE");
    PGresult *index = NULL;
    if (status == BC_OK)
        status = index_metadata(store, project, scenario, &index, error);
    char digest[65];
    if (status == BC_OK)
        status = metadata_digest(index, digest, error);
    if (status == BC_OK && ((size_t)PQntuples(index) != records ||
                            strcmp(digest, text(root, "selected_source_hash"))))
        status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_INDEX_INTEGRITY");
    PQclear(index);
    PQclear(meta);
    return status;
}
#define SUBJECT_FROM \
    " FROM carbon.record_edges e JOIN carbon.records r ON " \
    "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=" \
    "(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) "
#define SUBJECT_FILTER \
    " WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace='base' " \
    "AND e.source_kind='ScenarioRevision' AND e.source_id=$3::uuid AND e.source_hash=$4 " \
    "AND e.relation='selected_subject' AND e.target_namespace='base' AND e.target_kind=$5 " \
    "AND ($6::uuid IS NULL OR e.target_id=$6::uuid) AND ($7::uuid IS NULL OR " \
    "CASE WHEN $5='MaterialUseRevision' THEN e.target_id::text ELSE r.projection->>'material_use_id' END=$7::text) " \
    "AND ($8::uuid IS NULL OR r.projection->>'product_variant_id'=$8::text) "
static BcStatus list_token(BcStore *store, const char *project, const BcRecordRef *scenario,
                           yyjson_val *marker, const SubjectKind *kind, const char *record,
                           const char *material, const char *variant, char hash[65], BcError *error) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_arr(doc) : NULL;
    const char *values[] = {"scenario-subject-page-v1", store->workspace, store->issuer, store->subject,
        project, scenario->id, scenario->hash, text(marker, "content_hash"), kind->wire,
        record ? record : "", material ? material : "", variant ? variant : ""};
    bool ok = root != NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    for (size_t i = 0; ok && i < sizeof(values) / sizeof(*values); i++)
        ok = yyjson_mut_arr_add_strcpy(doc, root, values[i]);
    BcString raw = {0};
    BcStatus status = ok ? encode(doc, &raw, error) : memory_error(error);
    if (status == BC_OK)
        status = bc_sha256(raw.data, raw.len, hash, error);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus review_binding(const SubjectKind *kind, yyjson_val *review,
                               const BcRecordRef *subject, BcError *error) {
    const char *scope = !strcmp(kind->wire, "mapping_decision") ? "mapping" :
                        !strcmp(kind->wire, "impact") ? "impact_value" :
                        !strcmp(kind->wire, "quantity") ? "quantity_value" :
                        !strcmp(kind->wire, "evidence") ? "evidence_anchor" : "";
    const char *type = !strcmp(kind->wire, "mapping_decision") ? "mapping_decision" :
                       !strcmp(kind->wire, "impact") ? "impact_observation" :
                       !strcmp(kind->wire, "quantity") ? "quantity_observation" :
                       !strcmp(kind->wire, "evidence") ? "evidence_anchor" : "";
    yyjson_val *ref = get(review, "subject_revision");
    if (!*scope || strcmp(text(review, "subject_id"), subject->id) ||
        strcmp(text(review, "subject_content_hash"), subject->hash) ||
        strcmp(text(ref, "id"), subject->id) || strcmp(text(ref, "content_hash"), subject->hash) ||
        strcmp(text(review, "approval_scope"), scope) || strcmp(text(review, "subject_type"), type) ||
        strcmp(text(review, "interpreted_value_hash"), subject->hash))
        return bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_REVIEW_BINDING");
    return BC_OK;
}
BcStatus bc_api_ui_scenario_subjects(BcStore *store, BcSchemaRegistry *schemas,
                                    const BcApiRequest *request, const char *id, const char *kind_name,
                                    BcApiResponse *out, BcError *error) {
    const SubjectKind *kind = NULL;
    if (!kind_name)
        return bc_api_error(error, BC_INVALID_INPUT, "SCENARIO_SUBJECT_FILTER_INVALID");
    for (size_t i = 0; i < sizeof(subject_kinds) / sizeof(*subject_kinds); i++)
        if (!strcmp(kind_name, subject_kinds[i].wire))
            kind = &subject_kinds[i];
    const char *record = query(request, "record_id"), *material = query(request, "material_use_id"),
               *variant = query(request, "product_variant_id");
    if (!kind || !bc_api_identifier(id) || request->limit > 200 ||
        (record && !bc_api_identifier(record)) || (material && (!kind->material_filter || !bc_api_identifier(material))) ||
        (variant && (!kind->variant_filter || !bc_api_identifier(variant))))
        return bc_api_error(error, BC_INVALID_INPUT, "SCENARIO_SUBJECT_FILTER_INVALID");
    const char *lookup[] = {store->workspace, id};
    PGresult *header = NULL;
    BcStatus status = bc_api_db_query(store,
        "SELECT project_id::text,content_hash FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND namespace='base' AND kind='ScenarioRevision' AND id=$2::uuid ORDER BY project_id LIMIT 2",
        2, lookup, &header, error);
    if (status == BC_OK && PQntuples(header) != 1)
        status = bc_api_error(error, PQntuples(header) ? BC_CONFLICT : BC_INVALID_INPUT,
                              PQntuples(header) ? "SCENARIO_SCOPE_AMBIGUOUS" : "SCENARIO_NOT_FOUND");
    char project[37] = {0}, scenario_hash[65] = {0};
    if (status == BC_OK) {
        (void)snprintf(project, sizeof(project), "%s", PQgetvalue(header, 0, 0));
        (void)snprintf(scenario_hash, sizeof(scenario_hash), "%s", PQgetvalue(header, 0, 1));
    }
    PQclear(header);
    BcJson current = {0}, marker = {0};
    if (status == BC_OK)
        status = bc_api_get_project(store, project, &current, error);
    bc_json_free(&current);
    BcRecordRef scenario = {"base", "ScenarioRevision", id, scenario_hash, "record"};
    if (status == BC_OK)
        status = bc_api_scenario_record_access(store, project, &scenario, error);
    if (status == BC_OK)
        status = marker_read(store, schemas, project, &scenario, &marker, error);
    char token[65] = {0};
    if (status == BC_OK)
        status = list_token(store, project, &scenario, yyjson_doc_get_root(marker.doc), kind,
                            record, material, variant, token, error);
    char prefix[80];
    (void)snprintf(prefix, sizeof(prefix), "ssub1:%s:", token);
    const char *after = NULL;
    if (status == BC_OK && request->cursor) {
        size_t n = strlen(prefix);
        if (strlen(request->cursor) != n + 36 || strncmp(request->cursor, prefix, n) ||
            !bc_api_identifier(request->cursor + n))
            status = bc_api_error(error, BC_INVALID_INPUT, "SCENARIO_SUBJECT_CURSOR_INVALID");
        else
            after = request->cursor + n;
    }
    size_t limit = request->limit ? request->limit : 50;
    char fetch[8];
    (void)snprintf(fetch, sizeof(fetch), "%zu", limit + 1);
    const char *parameters[] = {store->workspace, project, id, scenario_hash,
        kind ? kind->definition : "", record, material, variant, after, fetch};
    PGresult *count = NULL, *metadata = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(store, "SELECT count(*)::text" SUBJECT_FROM SUBJECT_FILTER,
                                8, parameters, &count, error);
    if (status == BC_OK)
        status = bc_api_db_query(store,
            "SELECT e.target_id::text,e.target_hash,octet_length(r.raw_bytes)::text,"
            "h.record_id::text,h.content_hash,octet_length(v.raw_bytes)::text" SUBJECT_FROM
            "LEFT JOIN LATERAL (SELECT h.record_id,h.content_hash FROM carbon.heads h WHERE "
            "h.workspace_id=e.workspace_id AND h.project_id=e.project_id AND h.namespace='base' "
            "AND h.slot_kind='review.'||e.target_kind AND h.slot_id=e.target_id "
            "AND h.record_kind='ReviewDecision' FOR SHARE) h ON true "
            "LEFT JOIN carbon.records v ON (v.workspace_id,v.project_id,v.namespace,v.kind,v.id,v.content_hash)="
            "(e.workspace_id,e.project_id,'base','ReviewDecision',h.record_id,h.content_hash) "
            SUBJECT_FILTER "AND ($9::uuid IS NULL OR e.target_id>$9::uuid) ORDER BY e.target_id LIMIT $10::int",
            10, parameters, &metadata, error);
    size_t available = status == BC_OK ? (size_t)PQntuples(metadata) : 0, included = 0, budget = 4096;
    for (; status == BC_OK && included < available && included < limit; included++) {
        size_t body = (size_t)strtoull(PQgetvalue(metadata, (int)included, 2), NULL, 10), review = 0;
        if (!PQgetisnull(metadata, (int)included, 3)) {
            if (PQgetisnull(metadata, (int)included, 5)) {
                status = bc_api_error(error, BC_STORAGE_FAILURE, "SCENARIO_SUBJECT_REVIEW_MISSING");
                break;
            }
            review = (size_t)strtoull(PQgetvalue(metadata, (int)included, 5), NULL, 10);
        }
        if (!body || body > SUBJECT_PAGE_BYTES - 4096u - 1024u ||
            review > SUBJECT_PAGE_BYTES - 4096u - 1024u - body) {
            status = bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_SUBJECT_ITEM_LIMIT");
            break;
        }
        if (body + review + 1024 > SUBJECT_PAGE_BYTES - budget)
            break;
        budget += body + review + 1024;
    }
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *items = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    bool ok = root && items;
    if (status == BC_OK)
        ok = ok && yyjson_mut_obj_add_val(doc, root, "scenario_revision", pin(doc, id, scenario_hash)) &&
             bc_api_put_string(doc, root, "project_id", project) && bc_api_put_string(doc, root, "kind", kind_name) &&
             bc_api_put_string(doc, root, "list_snapshot_token", token) &&
             yyjson_mut_obj_add_uint(doc, root, "total_items", strtoull(PQgetvalue(count, 0, 0), NULL, 10)) &&
             yyjson_mut_obj_add_val(doc, root, "items", items);
    for (size_t i = 0; status == BC_OK && ok && i < included; i++) {
        BcRecordRef ref = {"base", kind->definition, PQgetvalue(metadata, (int)i, 0), PQgetvalue(metadata, (int)i, 1), "record"};
        BcJson value = {0}, review = {0};
        status = record_read(store, schemas, project, &ref,
            (size_t)strtoull(PQgetvalue(metadata, (int)i, 2), NULL, 10), kind->definition, &value, error);
        yyjson_mut_val *item = doc ? yyjson_mut_obj(doc) : NULL;
        if (status == BC_OK)
            ok = item && yyjson_mut_obj_add_val(doc, item, "revision", pin(doc, ref.id, ref.hash)) &&
                 copy(doc, item, "record", yyjson_doc_get_root(value.doc));
        if (status == BC_OK && ok && !PQgetisnull(metadata, (int)i, 3)) {
            BcRecordRef review_ref = {"base", "ReviewDecision", PQgetvalue(metadata, (int)i, 3), PQgetvalue(metadata, (int)i, 4), "record"};
            status = record_read(store, schemas, project, &review_ref,
                (size_t)strtoull(PQgetvalue(metadata, (int)i, 5), NULL, 10), "ReviewDecision", &review, error);
            if (status == BC_OK)
                status = review_binding(kind, yyjson_doc_get_root(review.doc), &ref, error);
            yyjson_mut_val *state = doc ? yyjson_mut_obj(doc) : NULL;
            if (status == BC_OK)
                ok = state && yyjson_mut_obj_add_val(doc, state, "review_revision", pin(doc, review_ref.id, review_ref.hash)) &&
                     copy(doc, state, "review_decision", yyjson_doc_get_root(review.doc)) &&
                     yyjson_mut_obj_add_bool(doc, state, "current_head", true) && yyjson_mut_obj_add_val(doc, item, "review", state);
        } else if (status == BC_OK && ok)
            ok = yyjson_mut_obj_add_null(doc, item, "review");
        if (status == BC_OK && ok)
            ok = yyjson_mut_arr_append(items, item);
        bc_json_free(&value);
        bc_json_free(&review);
    }
    if (status == BC_OK && ok && included < available && included) {
        char cursor[128];
        (void)snprintf(cursor, sizeof(cursor), "%s%s", prefix, PQgetvalue(metadata, (int)included - 1, 0));
        ok = bc_api_put_string(doc, root, "next_cursor", cursor);
    } else if (status == BC_OK && ok)
        ok = yyjson_mut_obj_add_null(doc, root, "next_cursor");
    if (status == BC_OK)
        status = ok ? bc_api_mut_response_for(schemas, "ui", "ScenarioSubjectPage", doc, 200, out, error) : memory_error(error);
    if (status == BC_OK && out->body.len > SUBJECT_PAGE_BYTES)
        status = bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_SUBJECT_BYTE_LIMIT");
    if (status == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    PQclear(count);
    PQclear(metadata);
    bc_json_free(&marker);
    yyjson_mut_doc_free(doc);
    return status;
}
