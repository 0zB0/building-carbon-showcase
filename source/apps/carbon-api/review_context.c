#include "review_context.h"
#include "epd_source_sets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const BcDomainEntry *entry;
} EvidenceEntry;
typedef struct {
    char id[37], hash[65];
} CheckedArtifact;
struct BcApiReviewContext {
    const BcApiConfig *config;
    BcStore *store;
    BcSchemaRegistry *schemas;
    const char *project;
    const BcDomainGraph *graph;
    BcScenarioLimits limits;
    BcScenarioRecord *records;
    BcScenarioReviewContext *native;
    BcJson artifacts, epd_facts;
    EvidenceEntry *evidence;
    size_t evidence_count, work;
    CheckedArtifact *checked;
    size_t checked_count, checked_capacity;
    bool exhausted, epd_loaded;
};
static const char *text(yyjson_val *value, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(value, key));
    return s ? s : "";
}
static yyjson_val *get(yyjson_val *value, const char *key) {
    return yyjson_obj_get(value, key);
}
static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return bc_api_error(e, status, code);
}
const char *bc_api_review_kind(const char *type, const char **scope) {
    static const char *const types[] = {"evidence_anchor", "quantity_observation", "impact_observation",
                                        "mapping_decision", "methodology_profile_revision"},
                             *const kinds[] = {"Evidence", "QuantityObservation", "ImpactObservation",
                                               "MappingDecision", "MethodologyProfileRevision"},
                             *const scopes[] = {"evidence_anchor", "quantity_value", "impact_value",
                                                "mapping", "methodology_profile"};
    for (size_t i = 0; i < 5; i++)
        if (type && !strcmp(type, types[i])) {
            *scope = scopes[i];
            return kinds[i];
        }
    return NULL;
}
static bool contains(yyjson_val *array, const char *value) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (yyjson_equals_str(v, value))
            return true;
    return false;
}
static bool hashes_equal(yyjson_val *a, yyjson_val *b) {
    if (yyjson_arr_size(a) != yyjson_arr_size(b))
        return false;
    yyjson_arr_iter it = yyjson_arr_iter_with(a);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (!contains(b, yyjson_get_str(v)))
            return false;
    return true;
}
static bool cancelled(void *value) {
    BcApiReviewContext *c = value;
    if (c->limits.cancelled && c->limits.cancelled(c->limits.cancellation_context))
        return true;
    if (c->work++ >= c->limits.max_reference_checks) {
        c->exhausted = true;
        return true;
    }
    return false;
}
static BcStatus step(BcApiReviewContext *c, BcError *e) {
    return !cancelled(c) ? BC_OK
                         : fail(e, c->exhausted ? BC_RESOURCE_LIMIT : BC_CANCELLED,
                                c->exhausted ? "REVIEW_REFERENCE_LIMIT" : "REVIEW_CANCELLED");
}
static int evidence_compare(const void *left, const void *right) {
    return strcmp(((const EvidenceEntry *)left)->entry->hash, ((const EvidenceEntry *)right)->entry->hash);
}
static const BcDomainEntry *evidence_hash(BcApiReviewContext *c, const char *hash) {
    size_t lo = 0, hi = c->evidence_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(c->evidence[mid].entry->hash, hash) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < c->evidence_count && !strcmp(c->evidence[lo].entry->hash, hash) ? c->evidence[lo].entry
                                                                                : NULL;
}
static uint64_t file_hash(const char *id) {
    uint64_t hash = UINT64_C(1469598103934665603);
    for (const unsigned char *p = (const unsigned char *)id; *p; p++)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    return hash;
}
static BcStatus file_cache(BcApiReviewContext *c, const char *id, const char *hash, bool *found, BcError *e) {
    *found = false;
    if (c->checked_capacity) {
        size_t slot = (size_t)file_hash(id) & (c->checked_capacity - 1);
        while (c->checked[slot].id[0]) {
            if (!strcmp(c->checked[slot].id, id)) {
                if (strcmp(c->checked[slot].hash, hash))
                    return fail(e, BC_INVALID_INPUT, "REVIEW_ARTIFACT_HASH_MISMATCH");
                *found = true;
                return BC_OK;
            }
            slot = (slot + 1) & (c->checked_capacity - 1);
        }
    }
    if (!c->checked_capacity || c->checked_count >= c->checked_capacity / 2) {
        size_t capacity = c->checked_capacity ? c->checked_capacity * 2 : 16;
        if (capacity > 131072)
            return fail(e, BC_RESOURCE_LIMIT, "REVIEW_ARTIFACT_LIMIT");
        CheckedArtifact *next = bc_alloc(c->store->allocator, capacity * sizeof(*next));
        if (!next)
            return fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
        memset(next, 0, capacity * sizeof(*next));
        for (size_t i = 0; i < c->checked_capacity; i++)
            if (c->checked[i].id[0]) {
                size_t slot = (size_t)file_hash(c->checked[i].id) & (capacity - 1);
                while (next[slot].id[0])
                    slot = (slot + 1) & (capacity - 1);
                next[slot] = c->checked[i];
            }
        bc_free(c->store->allocator, c->checked);
        c->checked = next;
        c->checked_capacity = capacity;
    }
    return BC_OK;
}
static BcStatus source_file(BcApiReviewContext *c, yyjson_val *evidence, BcError *e) {
    const char *id = text(evidence, "source_document_id"), *hash = text(evidence, "source_content_hash");
    BcStatus status = step(c, e);
    bool found = false;
    if (status == BC_OK)
        status = file_cache(c, id, hash, &found, e);
    if (status != BC_OK || found)
        return status;
    PGresult *scope = NULL;
    status =
        bc_api_db_query(c->store,
                        "SELECT 1 FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                        "AND id=$3::uuid AND sha256=$4",
                        4, (const char *[]){c->store->workspace, c->project, id, hash}, &scope, e);
    if (status == BC_OK && PQntuples(scope) != 1)
        status = fail(e, BC_INVALID_INPUT, "REVIEW_ARTIFACT_HASH_MISMATCH");
    PQclear(scope);
    BcApiResponse response = {0};
    if (status == BC_OK)
        status = bc_api_artifact_content(c->config, c->store, id, &response, e);
    char expected[68];
    (void)snprintf(expected, sizeof(expected), "\"%s\"", hash);
    if (status == BC_OK && strcmp(expected, response.etag))
        status = fail(e, BC_INVALID_INPUT, "REVIEW_ARTIFACT_HASH_MISMATCH");
    bc_api_response_free(&response);
    if (status == BC_OK) {
        size_t slot = (size_t)file_hash(id) & (c->checked_capacity - 1);
        while (c->checked[slot].id[0])
            slot = (slot + 1) & (c->checked_capacity - 1);
        (void)snprintf(c->checked[slot].id, sizeof(c->checked[slot].id), "%s", id);
        (void)snprintf(c->checked[slot].hash, sizeof(c->checked[slot].hash), "%s", hash);
        ++c->checked_count;
    }
    return status;
}
static BcStatus artifact_array(BcApiReviewContext *c, BcError *e) {
    PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(
        c->store,
        "SELECT a.id::text,a.sha256,a.media_type,a.redistribution FROM carbon.artifacts a WHERE "
        "a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND(a.visibility='workspace_members' OR "
        "EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)="
        "(a.workspace_id,a.project_id,a.id)AND g.actor_iss=$3 AND g.actor_sub=$4 AND g.active))ORDER BY a.id "
        "LIMIT 65537",
        4, (const char *[]){c->store->workspace, c->project, c->store->issuer, c->store->subject}, &rows, e);
    if (status == BC_OK && PQntuples(rows) > 65536)
        status = fail(e, BC_RESOURCE_LIMIT, "REVIEW_ARTIFACT_LIMIT");
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *array = doc ? yyjson_mut_arr(doc) : NULL;
    if (status == BC_OK && !array)
        status = fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    if (doc)
        yyjson_mut_doc_set_root(doc, array);
    for (int i = 0; status == BC_OK && i < PQntuples(rows); i++) {
        status = step(c, e);
        yyjson_mut_val *item = yyjson_mut_obj(doc);
        if (status == BC_OK &&
            (!item || !bc_api_put_string(doc, item, "artifact_id", PQgetvalue(rows, i, 0)) ||
             !bc_api_put_string(doc, item, "content_hash", PQgetvalue(rows, i, 1)) ||
             !bc_api_put_string(doc, item, "media_type", PQgetvalue(rows, i, 2)) ||
             !bc_api_put_string(doc, item, "redistribution", PQgetvalue(rows, i, 3)) ||
             !yyjson_mut_arr_append(array, item)))
            status = fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    }
    BcString bytes = {0};
    if (status == BC_OK)
        status = bc_api_serialize(doc, &bytes, e);
    if (status == BC_OK)
        status = bc_json_parse(c->store->allocator, bytes.data, bytes.len, NULL, &c->artifacts, e);
    bc_string_free(&bytes);
    yyjson_mut_doc_free(doc);
    PQclear(rows);
    return status;
}
void bc_api_review_context_free(BcApiReviewContext *c) {
    if (!c)
        return;
    BcAllocator *a = c->store->allocator;
    bc_scenario_review_context_free(c->native);
    bc_json_free(&c->artifacts);
    bc_json_free(&c->epd_facts);
    bc_free(a, c->records);
    bc_free(a, c->evidence);
    bc_free(a, c->checked);
    bc_free(a, c);
}
BcStatus bc_api_review_context_create(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                      const char *project, const BcDomainGraph *graph,
                                      const BcScenarioLimits *limits, BcApiReviewContext **out, BcError *e) {
    *out = NULL;
    if (!cfg || !store || !schemas || !project || !graph)
        return fail(e, BC_INVALID_INPUT, "REVIEW_CONTEXT_ARGUMENT");
    BcApiReviewContext *c = bc_alloc(store->allocator, sizeof(*c));
    if (!c)
        return fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    *c = (BcApiReviewContext){.config = cfg,
                              .store = store,
                              .schemas = schemas,
                              .project = project,
                              .graph = graph,
                              .limits = limits ? *limits : bc_scenario_limits()};
    BcStatus status =
        graph->count <= c->limits.max_records ? BC_OK : fail(e, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT");
    size_t bytes = 0;
    if (status == BC_OK && !bc_size_multiply(graph->count, sizeof(*c->records), &bytes))
        status = fail(e, BC_RESOURCE_LIMIT, "REVIEW_RECORD_LIMIT");
    if (status == BC_OK)
        c->records = bc_alloc(store->allocator, bytes ? bytes : 1);
    if (status == BC_OK && !c->records)
        status = fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    if (status == BC_OK && !bc_size_multiply(graph->count, sizeof(*c->evidence), &bytes))
        status = fail(e, BC_RESOURCE_LIMIT, "REVIEW_RECORD_LIMIT");
    if (status == BC_OK)
        c->evidence = bc_alloc(store->allocator, bytes ? bytes : 1);
    if (status == BC_OK && !c->evidence)
        status = fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    for (size_t i = 0; status == BC_OK && i < graph->count; i++) {
        status = step(c, e);
        c->records[i] = (BcScenarioRecord){graph->entries[i].kind, graph->entries[i].value};
        if (!strcmp(graph->entries[i].kind, "Evidence"))
            c->evidence[c->evidence_count++] = (EvidenceEntry){&graph->entries[i]};
    }
    if (status == BC_OK)
        qsort(c->evidence, c->evidence_count, sizeof(*c->evidence), evidence_compare);
    if (status == BC_OK)
        status = artifact_array(c, e);
    BcScenarioLimits native = c->limits;
    native.cancelled = cancelled;
    native.cancellation_context = c;
    if (status == BC_OK)
        status =
            bc_scenario_review_context_create(store->allocator, schemas, c->records, graph->count,
                                              yyjson_doc_get_root(c->artifacts.doc), &native, &c->native, e);
    if (status != BC_OK) {
        bc_api_review_context_free(c);
        return status;
    }
    *out = c;
    return BC_OK;
}
static BcStatus epd_selection(BcApiReviewContext *c, const BcDomainEntry *subject, BcError *e) {
    BcStatus status = BC_OK;
    if (!c->epd_loaded) {
        BcScenarioSources sources = {.records = c->records, .record_count = c->graph->count};
        status =
            bc_api_epd_source_facts(c->config, c->store, c->schemas, c->project, &sources, &c->epd_facts, e);
        c->epd_loaded = status == BC_OK;
    }
    const BcDomainEntry *declaration = bc_domain_graph_find(c->graph, "base", "DeclarationRevision",
                                                            text(subject->value, "declaration_revision_id"));
    bool associated = false, selected = false;
    if (status == BC_OK && declaration) {
        bool ignored = false;
        status = bc_epd_source_set_eligibility(c->store->allocator, c->schemas,
                                               yyjson_doc_get_root(c->epd_facts.doc), declaration->value,
                                               NULL, subject->value, &associated, &ignored, e);
    }
    for (size_t i = 0; status == BC_OK && i < c->graph->count; i++) {
        status = step(c, e);
        const BcDomainEntry *product = &c->graph->entries[i];
        if (strcmp(product->namespace_name, "base") || strcmp(product->kind, "ProductRevision") ||
            !bc_json_equal(get(product->value, "product_variant_id"),
                           get(subject->value, "product_variant_id")) ||
            !contains(get(product->value, "declaration_revision_ids"),
                      text(subject->value, "declaration_revision_id")))
            continue;
        bool linked = false, eligible = true;
        status = bc_epd_source_set_eligibility(
            c->store->allocator, c->schemas, yyjson_doc_get_root(c->epd_facts.doc),
            declaration ? declaration->value : NULL, product->value, subject->value, &linked, &eligible, e);
        associated = associated || linked;
        if (linked && eligible)
            selected = true;
    }
    return status == BC_OK && associated && !selected
               ? fail(e, BC_CONFLICT, "EPD_SOURCE_SET_OBSERVATION_NOT_SELECTED")
               : status;
}
BcStatus bc_api_review_context_prepare(BcApiReviewContext *c, yyjson_val *request,
                                       const BcApiReviewMetadata *m, BcJson *out, BcError *e) {
    *out = (BcJson){0};
    BcStatus status = step(c, e);
    if (status == BC_OK)
        status = bc_schema_validate(c->schemas, "base", "ReviewRequest", request, e);
    const char *scope = NULL, *kind = bc_api_review_kind(text(request, "subject_type"), &scope);
    yyjson_val *pin = get(request, "subject_revision");
    if (status == BC_OK && (!kind || strcmp(scope, text(request, "approval_scope")) ||
                            strcmp(text(request, "reviewed_content_hash"), text(pin, "content_hash"))))
        status = fail(e, BC_INVALID_INPUT, "REVIEW_SUBJECT_BINDING");
    const BcDomainEntry *subject =
        status == BC_OK ? bc_domain_graph_find(c->graph, "base", kind, text(pin, "id")) : NULL;
    if (status == BC_OK && (!subject || strcmp(subject->hash, text(pin, "content_hash")) ||
                            strcmp(subject->hash, text(request, "interpreted_value_hash"))))
        status = fail(e, BC_INVALID_INPUT, "REVIEW_INTERPRETATION_HASH_MISMATCH");
    yyjson_arr_iter fields = yyjson_arr_iter_with(get(request, "field_paths"));
    yyjson_val *field;
    while (status == BC_OK && (field = yyjson_arr_iter_next(&fields))) {
        status = step(c, e);
        const char *path = yyjson_get_str(field);
        if (status == BC_OK &&
            (memchr(path, 0, yyjson_get_len(field)) || !yyjson_ptr_get(subject->value, path)))
            status = fail(e, BC_INVALID_INPUT, "REVIEW_FIELD_PATH_INVALID");
    }
    BcJson dependencies = {0};
    if (status == BC_OK)
        status = bc_scenario_review_context_dependencies(c->native, kind, subject->value, &dependencies, e);
    if (c->exhausted)
        status = fail(e, BC_RESOURCE_LIMIT, "REVIEW_REFERENCE_LIMIT");
    yyjson_val *deps = yyjson_doc_get_root(dependencies.doc);
    if (status == BC_OK && !hashes_equal(deps, get(request, "dependency_hashes")))
        status = fail(e, BC_INVALID_INPUT, "REVIEW_DEPENDENCY_SET_MISMATCH");
    if (status == BC_OK && !strcmp(kind, "Evidence"))
        status = source_file(c, subject->value, e);
    yyjson_arr_iter hashes = yyjson_arr_iter_with(deps);
    yyjson_val *hash;
    while (status == BC_OK && (hash = yyjson_arr_iter_next(&hashes))) {
        const BcDomainEntry *evidence = evidence_hash(c, yyjson_get_str(hash));
        if (evidence)
            status = source_file(c, evidence->value, e);
    }
    if (status == BC_OK && !strcmp(kind, "ImpactObservation") &&
        !strcmp(text(request, "decision"), "accepted"))
        status = epd_selection(c, subject, e);
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *evidence = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    if (status == BC_OK && (!root || !evidence))
        status = fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    if (status == BC_OK) {
        bool ok = bc_api_put_string(doc, root, "id", m->id) &&
                  bc_api_put_string(doc, root, "workspace_id", c->store->workspace) &&
                  bc_api_put_string(doc, root, "created_at", m->created_at) &&
                  bc_api_put_string(doc, root, "created_by", m->created_by) &&
                  bc_api_put_string(doc, root, "subject_id", text(pin, "id")) &&
                  bc_api_put_string(doc, root, "subject_content_hash", subject->hash) &&
                  bc_api_put_string(doc, root, "reviewer_id", c->store->subject) &&
                  bc_api_put_string(doc, root, "reviewed_at", m->created_at);
        const char *keys[] = {
            "decision",       "field_paths", "reason", "subject_revision", "interpreted_value_hash",
            "approval_scope", "subject_type"};
        for (size_t i = 0; ok && i < sizeof(keys) / sizeof(*keys); i++)
            ok = bc_api_copy_member(doc, root, keys[i], request);
        ok = ok && yyjson_mut_obj_add_val(doc, root, "dependency_hashes", yyjson_val_mut_copy(doc, deps));
        if (!strcmp(kind, "Evidence"))
            ok = ok && yyjson_mut_arr_add_strcpy(doc, evidence, text(pin, "id"));
        else {
            hashes = yyjson_arr_iter_with(deps);
            while (ok && (hash = yyjson_arr_iter_next(&hashes))) {
                const BcDomainEntry *entry = evidence_hash(c, yyjson_get_str(hash));
                if (entry)
                    ok = yyjson_mut_arr_add_strcpy(doc, evidence, text(entry->value, "id"));
            }
            if (!yyjson_mut_arr_size(evidence))
                status = fail(e, BC_CAPABILITY_UNAVAILABLE, "PROFILE_REVIEW_EVIDENCE_REQUIRED");
        }
        ok = ok && yyjson_mut_obj_add_val(doc, root, "evidence_ids", evidence);
        if (status == BC_OK && !ok)
            status = fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    }
    BcString bytes = {0};
    if (status == BC_OK)
        status = bc_api_serialize(doc, &bytes, e);
    if (status == BC_OK)
        status = bc_json_parse(c->store->allocator, bytes.data, bytes.len, NULL, out, e);
    if (status == BC_OK)
        status = bc_schema_validate(c->schemas, "base", "ReviewDecision", yyjson_doc_get_root(out->doc), e);
    bc_string_free(&bytes);
    bc_json_free(&dependencies);
    yyjson_mut_doc_free(doc);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus bc_api_review_context_publish(BcApiReviewContext *c, yyjson_val *request, yyjson_val *decision,
                                       bool check_previous, yyjson_val *previous, char hash[65], BcError *e) {
    const char *scope = NULL, *kind = bc_api_review_kind(text(request, "subject_type"), &scope);
    (void)scope;
    BcStatus status = step(c, e);
    BcString raw = {0};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_val_mut_copy(doc, decision) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    if (status == BC_OK && !root)
        status = fail(e, BC_OUT_OF_MEMORY, "REVIEW_MEMORY");
    if (status == BC_OK)
        status = bc_canonical_digest(c->store->allocator, BC_CANONICAL_BASE, decision, "record", hash, e);
    if (status == BC_OK)
        status = bc_api_serialize(doc, &raw, e);
    BcRecordRef review = {"base", "ReviewDecision", text(decision, "id"), hash, "record"},
                subject = {"base", kind, text(decision, "subject_id"), text(decision, "subject_content_hash"),
                           "record"};
    if (status == BC_OK)
        status = bc_store_record_put(c->store, c->project, &review, (BcStringView){raw.data, raw.len}, e);
    if (status == BC_OK)
        status = bc_store_link(c->store, c->project, &review, "subject", &subject, e);
    char slot_kind[100];
    (void)snprintf(slot_kind, sizeof(slot_kind), "review.%s", kind ? kind : "");
    PGresult *rows = NULL;
    if (status == BC_OK && !check_previous)
        status = bc_api_db_query(c->store,
                                 "SELECT record_id::text,content_hash FROM carbon.heads WHERE "
                                 "workspace_id=$1::uuid AND project_id=$2::uuid "
                                 "AND namespace='base' AND slot_kind=$3 AND slot_id=$4::uuid",
                                 4, (const char *[]){c->store->workspace, c->project, slot_kind, subject.id},
                                 &rows, e);
    bool found = !check_previous && status == BC_OK && PQntuples(rows) == 1;
    BcRecordRef old = {"base", "ReviewDecision",
                       check_previous ? text(previous, "id")
                       : found        ? PQgetvalue(rows, 0, 0)
                                      : NULL,
                       check_previous ? text(previous, "content_hash")
                       : found        ? PQgetvalue(rows, 0, 1)
                                      : NULL,
                       "record"};
    BcSlot slot = {"base", slot_kind, subject.id};
    if (status == BC_OK)
        status = bc_store_head_cas(
            c->store, c->project, &slot,
            check_previous ? (yyjson_is_obj(previous) ? &old : NULL) : (found ? &old : NULL), &review, e);
    PQclear(rows);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus stored(BcApiReviewContext *c, const char *kind, const char *id, const char *hash, BcJson *out,
                       BcError *e) {
    *out = (BcJson){0};
    PGresult *rows = NULL;
    BcStatus status = step(c, e);
    if (status == BC_OK)
        status =
            bc_api_db_query(c->store,
                            "SELECT raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid "
                            "AND project_id=$2::uuid AND namespace='base' AND kind=$3 AND id=$4::uuid "
                            "AND($5::text IS NULL OR content_hash=$5) LIMIT 2",
                            5, (const char *[]){c->store->workspace, c->project, kind, id, hash}, &rows, e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = fail(e, BC_STORAGE_FAILURE, "REVIEW_RECEIPT_SOURCE_UNAVAILABLE");
    if (status == BC_OK)
        status = bc_api_bytea_json(rows, 0, 0, out, e);
    yyjson_val *value = yyjson_doc_get_root(out->doc);
    char actual[65];
    if (status == BC_OK)
        status = bc_schema_validate(c->schemas, "base", kind, value, e);
    if (status == BC_OK)
        status = bc_canonical_digest(c->store->allocator, BC_CANONICAL_BASE, value, "record", actual, e);
    if (status == BC_OK && (strcmp(actual, PQgetvalue(rows, 0, 1)) || strcmp(id, text(value, "id")) ||
                            strcmp(c->store->workspace, text(value, "workspace_id"))))
        status = fail(e, BC_STORAGE_FAILURE, "REVIEW_RECEIPT_SOURCE_INTEGRITY");
    PQclear(rows);
    return status;
}
static BcStatus historical(BcApiReviewContext *c, yyjson_val *ref, yyjson_val *decision, BcError *e) {
    BcJson actual = {0}, subject = {0};
    const char *scope = NULL, *kind = bc_api_review_kind(text(decision, "subject_type"), &scope);
    BcStatus status = kind ? BC_OK : fail(e, BC_INVALID_INPUT, "REVIEW_SUBJECT_BINDING");
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest(c->store->allocator, BC_CANONICAL_BASE, decision, "record", hash, e);
    if (status == BC_OK &&
        (strcmp(hash, text(ref, "content_hash")) || strcmp(text(ref, "id"), text(decision, "id"))))
        status = fail(e, BC_STORAGE_FAILURE, "REVIEW_RECEIPT_INTEGRITY");
    if (status == BC_OK)
        status = stored(c, "ReviewDecision", text(ref, "id"), hash, &actual, e);
    if (status == BC_OK)
        status = stored(c, kind, text(decision, "subject_id"), text(decision, "subject_content_hash"),
                        &subject, e);
    if (status == BC_OK &&
        (strcmp(scope, text(decision, "approval_scope")) ||
         strcmp(text(get(decision, "subject_revision"), "id"), text(decision, "subject_id")) ||
         strcmp(text(get(decision, "subject_revision"), "content_hash"),
                text(decision, "subject_content_hash")) ||
         strcmp(text(decision, "interpreted_value_hash"), text(decision, "subject_content_hash"))))
        status = fail(e, BC_STORAGE_FAILURE, "REVIEW_RECEIPT_INTEGRITY");
    PGresult *edge = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            c->store,
            "SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND source_namespace='base' AND source_kind='ReviewDecision' AND "
            "source_id=$3::uuid "
            "AND source_hash=$4 AND relation='subject' AND target_namespace='base' AND target_kind=$5 AND "
            "target_id=$6::uuid "
            "AND target_hash=$7",
            7,
            (const char *[]){c->store->workspace, c->project, text(ref, "id"), text(ref, "content_hash"),
                             kind, text(decision, "subject_id"), text(decision, "subject_content_hash")},
            &edge, e);
    if (status == BC_OK && PQntuples(edge) != 1)
        status = fail(e, BC_STORAGE_FAILURE, "REVIEW_RECEIPT_SUBJECT_EDGE");
    PQclear(edge);
    yyjson_arr_iter it = yyjson_arr_iter_with(get(decision, "evidence_ids"));
    yyjson_val *id;
    while (status == BC_OK && (id = yyjson_arr_iter_next(&it))) {
        BcJson evidence = {0};
        status = stored(c, "Evidence", yyjson_get_str(id), NULL, &evidence, e);
        yyjson_val *v = yyjson_doc_get_root(evidence.doc);
        if (status == BC_OK)
            status = bc_canonical_digest(c->store->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
        if (status == BC_OK &&
            (!strcmp(kind, "Evidence") ? (strcmp(yyjson_get_str(id), text(decision, "subject_id")) ||
                                          strcmp(hash, text(decision, "subject_content_hash")))
                                       : !contains(get(decision, "dependency_hashes"), hash)))
            status = fail(e, BC_STORAGE_FAILURE, "REVIEW_RECEIPT_EVIDENCE_BINDING");
        if (status == BC_OK)
            status = source_file(c, v, e);
        bc_json_free(&evidence);
    }
    bc_json_free(&actual);
    bc_json_free(&subject);
    return status;
}
BcStatus bc_api_review_historical(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                  const char *project, const BcScenarioLimits *limits, yyjson_val *ref,
                                  yyjson_val *decision, BcError *e) {
    BcApiReviewContext context = {.config = cfg,
                                  .store = store,
                                  .schemas = schemas,
                                  .project = project,
                                  .limits = limits ? *limits : bc_scenario_limits()};
    BcStatus status = historical(&context, ref, decision, e);
    bc_free(store->allocator, context.checked);
    return status;
}
BcStatus bc_api_review_receipt_historical(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                          const char *project, const BcScenarioLimits *limits,
                                          yyjson_val *items, BcError *e) {
    BcApiReviewContext context = {.config = cfg,
                                  .store = store,
                                  .schemas = schemas,
                                  .project = project,
                                  .limits = limits ? *limits : bc_scenario_limits()};
    yyjson_arr_iter it = yyjson_arr_iter_with(items);
    yyjson_val *item;
    BcStatus status = BC_OK;
    while (status == BC_OK && (item = yyjson_arr_iter_next(&it)))
        status = historical(&context, get(item, "review_revision"), get(item, "review_decision"), e);
    bc_free(store->allocator, context.checked);
    return status;
}
