#include "domain_store.h"
#include "bc/average_v2_application.h"
#include "bc/calculation.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Measured 10k inputs contain 70k+ distinct source records and 83 MiB of
 * canonical source bytes. These are finite private closure policies, separate
 * from the public 16 MiB request policy. Only one workspace heavy operation
 * may own these allocations at a time. */
#define GRAPH_RECORD_LIMIT 160000u
#define GRAPH_BYTE_LIMIT (160u * 1024u * 1024u)
#define GRAPH_BORROWED_SCENARIO_BYTES (64u * 1024u * 1024u)
#define GRAPH_INDEX_SIZE 524288u
#define GRAPH_REFERENCE_LIMIT 2000000u
static BcStatus graph_query(BcStore *store, const char *sql, int count, const char *const *parameters,
                            PGresult **result, BcError *error) {
    /* BYTEA is already raw binary. Avoid a second, 2x-sized hexadecimal copy of
     * an entire private source closure before parsing its records. */
    *result = PQexecParams(store->connection, sql, count, NULL, parameters, NULL, NULL, 1);
    if (!*result || PQresultStatus(*result) != PGRES_TUPLES_OK) {
        PQclear(*result);
        *result = NULL;
        return bc_api_error(error, BC_STORAGE_FAILURE, "DATABASE_UNAVAILABLE");
    }
    return BC_OK;
}
static BcStatus graph_json(PGresult *result, int row, int column, BcJson *out, BcError *error) {
    if (!result || PQfformat(result, column) != 1 || PQgetisnull(result, row, column))
        return bc_api_error(error, BC_STORAGE_FAILURE, "DOMAIN_RECORD_BYTES_INVALID");
    return bc_calculation_private_parse(&bc_system_allocator, PQgetvalue(result, row, column),
                                        (size_t)PQgetlength(result, row, column), out, error);
}
/* Immediately after actual10k QI publication, cold planner statistics estimated
 * one edge and put the complete project edge scan outside the recursive work
 * table: the exact source join became quadratic. Correlate the complete existing
 * source key before expansion. OFFSET 0 preserves indexed point lookups without
 * changing any relation/namespace/private-kind cutoff or increasing DB limits. */
static const char active_cte[] =
    "WITH RECURSIVE active(namespace,kind,id,content_hash) AS ("
    "SELECT namespace,record_kind,record_id,content_hash FROM carbon.heads "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
    "((namespace='base' AND (slot_kind='project' OR slot_kind='mapping' OR slot_kind LIKE 'resource.%')) OR "
    "(namespace='quantity' AND slot_kind='inventory') OR "
    "(namespace='whole_life' AND slot_kind='resource.mapping_rules')) UNION "
    "SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM active a "
    "CROSS JOIN LATERAL(SELECT target_namespace,target_kind,target_id,target_hash,relation "
    "FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
    "AND source_namespace=a.namespace AND source_kind=a.kind AND source_id=a.id "
    "AND source_hash=a.content_hash OFFSET 0) e WHERE e.relation NOT "
    "IN('library_identity_source','epd_source_capture','physical_source_snapshot','physical_preview_details',"
    "'maintenance_binding','maintenance_source_capture','average_replacement_binding','average_replacement_capture','average_replacement_capture_v2','water_cycle_binding','water_cycle_capture') "
    "AND e.relation NOT LIKE 'average_v2_binding.%' "
    "AND e.relation NOT LIKE 'physical_source_line.%' AND e.target_namespace NOT IN('ifc_rt','epd_rt') "
    "AND NOT(a.namespace='quantity' AND a.kind='SupportContext') AND NOT(a.namespace='base' AND "
    "a.kind IN('RecommendationRevision','ReviewDecision','SourceImportIntent','CalculationLine',"
    "'PhysicalPreviewDetails','TransportAllocationViewDetails','OperationalEnergySnapshotCapture','PvNumericSnapshotCapture',"
    "'DeclaredMaintenanceBinding','DeclaredMaintenanceCapture',"
    "'AverageReplacementSourceAnchor','AverageReplacementModelRevision','AverageReplacementCandidate',"
    "'AverageReplacementBinding','AverageReplacementSnapshotCapture',"
    "'AverageReplacementSourcePlanV2','AverageReplacementSourceAnchorV2','AverageReplacementRslWitnessV2',"
    "'AverageReplacementFactorModelV2','AverageReplacementCandidateV2','AverageReplacementBindingV2',"
    "'AverageReplacementSnapshotCaptureIndexV2','WaterCycleModelRevision','WaterCycleBinding','WaterCycleSnapshotCapture','ReviewBatchReceipt'))) ";
/* Review heads use (review.<subject definition>, subject UUID). Probe that
 * complete existing key for each active subject before reading its exact
 * record and subject edge. OFFSET 0 keeps this a correlated indexed lookup
 * even immediately after a bulk publication, when planner statistics still
 * estimate one record. A broad heads/records join can otherwise become a
 * quadratic nested loop before auto-analyze has observed the new dataset. */
static const char active_reviews_from[] =
    " FROM active a CROSS JOIN LATERAL(SELECT record_kind,record_id,content_hash FROM carbon.heads "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' "
    "AND slot_kind='review.'||a.kind AND slot_id=a.id OFFSET 0) h "
    "CROSS JOIN LATERAL(SELECT id,raw_bytes FROM carbon.records "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' "
    "AND kind=h.record_kind AND id=h.record_id AND content_hash=h.content_hash OFFSET 0) review "
    "CROSS JOIN LATERAL(SELECT 1 FROM carbon.record_edges "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' "
    "AND source_kind=h.record_kind AND source_id=h.record_id AND source_hash=h.content_hash "
    "AND relation='subject' AND(target_namespace,target_kind,target_id,target_hash)="
    "(a.namespace,a.kind,a.id,a.content_hash) OFFSET 0) edge";
static const char *string(yyjson_val *v, const char *key) {
    return yyjson_get_str(yyjson_obj_get(v, key));
}
static bool same(const char *a, const char *b) {
    return a && b && !strcmp(a, b);
}
static bool member_equals(yyjson_val *v, const char *key, const char *expected) {
    yyjson_val *member = yyjson_obj_get(v, key);
    return expected && yyjson_is_str(member) && yyjson_get_len(member) == strlen(expected) &&
           memcmp(yyjson_get_str(member), expected, yyjson_get_len(member)) == 0;
}
static BcRecordRef reference(const BcDomainEntry *v) {
    return (BcRecordRef){v->namespace_name, v->kind, string(v->value, "id"), v->hash, "record"};
}
static size_t slot_hash(const char *ns, const char *kind, const char *id) {
    uint64_t h = UINT64_C(14695981039346656037);
    const char *parts[] = {ns, kind, id};
    for (size_t i = 0; i < 3; i++) {
        for (const unsigned char *p = (const unsigned char *)parts[i]; *p; p++)
            h = (h ^ *p) * UINT64_C(1099511628211);
        h = (h ^ 0xffu) * UINT64_C(1099511628211);
    }
    return (size_t)(h & (GRAPH_INDEX_SIZE - 1u));
}
static size_t index_slot(const BcDomainGraph *g, const char *ns, const char *kind, const char *id) {
    size_t n = slot_hash(ns, kind, id);
    for (size_t i = 0; i < GRAPH_INDEX_SIZE; i++, n = (n + 1) & (GRAPH_INDEX_SIZE - 1u)) {
        if (!g->index[n])
            return n;
        const BcDomainEntry *entry = &g->entries[g->index[n] - 1];
        if (same(ns, entry->namespace_name) && same(kind, entry->kind) &&
            same(id, string(entry->value, "id")))
            return n;
    }
    return GRAPH_INDEX_SIZE;
}
const BcDomainEntry *bc_domain_graph_find(const BcDomainGraph *g, const char *ns, const char *kind,
                                          const char *id) {
    if (!g || !g->index || !ns || !kind || !id)
        return NULL;
    size_t n = index_slot(g, ns, kind, id);
    return n < GRAPH_INDEX_SIZE && g->index[n] ? &g->entries[g->index[n] - 1] : NULL;
}
void bc_domain_graph_free(BcDomainGraph *g) {
    if (!g)
        return;
    for (size_t i = 0; i < g->count; i++)
        bc_json_free(&g->entries[i].owned);
    free(g->entries);
    free(g->index);
    memset(g, 0, sizeof(*g));
}
BcStatus bc_domain_graph_add(BcDomainGraph *g, const char *ns, const char *kind, yyjson_val *v, bool proposed,
                             bool library, BcError *e) {
    if (!g || !ns || !kind || strlen(ns) >= 17 || strlen(kind) >= 101 || !yyjson_is_obj(v) ||
        !bc_api_identifier(string(v, "id")))
        return bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_RECORD_INVALID");
    BcStatus st = bc_schema_validate_ex(g->schemas, ns, kind, v, BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e);
    if (st != BC_OK)
        return st;
    if (!same(string(v, "workspace_id"), g->store->workspace) ||
        (yyjson_obj_get(v, "project_id") && !same(string(v, "project_id"), g->project_id)))
        return bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_SCOPE_MISMATCH");
    char hash[65];
    BcCanonicalProfile family = !strcmp(ns, "base")         ? BC_CANONICAL_BASE
                                : !strcmp(ns, "whole_life") ? BC_CANONICAL_WHOLE_LIFE
                                                            : BC_CANONICAL_QUANTITY;
    st = bc_canonical_digest_ex(&bc_system_allocator, family, v, "record",
                                BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, e);
    if (st != BC_OK)
        return st;
    if (yyjson_obj_get(v, "content_hash") && !same(hash, string(v, "content_hash")))
        return bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_HASH_MISMATCH");
    if (!g->index) {
        g->index = calloc(GRAPH_INDEX_SIZE, sizeof(*g->index));
        if (!g->index)
            return bc_api_error(e, BC_OUT_OF_MEMORY, "DOMAIN_MEMORY");
    }
    size_t n = index_slot(g, ns, kind, string(v, "id"));
    if (n == GRAPH_INDEX_SIZE)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "DOMAIN_INDEX_LIMIT");
    if (g->index[n]) {
        BcDomainEntry *old = &g->entries[g->index[n] - 1];
        if (strcmp(old->hash, hash))
            return bc_api_error(e, BC_CONFLICT, "DOMAIN_REVISION_IMMUTABLE");
        old->proposed = old->proposed || proposed;
        old->library = old->library || library;
        return BC_OK;
    }
    if (g->count >= GRAPH_RECORD_LIMIT)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "DOMAIN_RECORD_LIMIT");
    if (g->count == g->capacity) {
        size_t capacity = g->capacity ? g->capacity * 2 : 64;
        BcDomainEntry *entries = realloc(g->entries, capacity * sizeof(*entries));
        if (!entries)
            return bc_api_error(e, BC_OUT_OF_MEMORY, "DOMAIN_MEMORY");
        g->entries = entries;
        g->capacity = capacity;
    }
    BcDomainEntry *entry = &g->entries[g->count];
    memset(entry, 0, sizeof(*entry));
    strcpy(entry->namespace_name, ns);
    strcpy(entry->kind, kind);
    strcpy(entry->hash, hash);
    entry->value = v;
    entry->proposed = proposed;
    entry->library = library;
    g->index[n] = ++g->count;
    return BC_OK;
}
static BcStatus add_owned(BcDomainGraph *g, const char *ns, const char *kind, BcJson *json, bool library,
                          BcError *e) {
    const char *id = string(yyjson_doc_get_root(json->doc), "id");
    bool existing = bc_domain_graph_find(g, ns, kind, id) != NULL;
    BcStatus st = bc_domain_graph_add(g, ns, kind, yyjson_doc_get_root(json->doc), false, library, e);
    if (st == BC_OK && !existing) {
        size_t n = index_slot(g, ns, kind, id);
        g->entries[g->index[n] - 1].owned = *json;
        memset(json, 0, sizeof(*json));
    }
    return st;
}
static BcStatus profile_load(BcDomainGraph *g, yyjson_val *project, BcError *e) {
    const char *p[] = {g->store->workspace, string(project, "methodology_profile_revision_id")};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        g->store,
        "SELECT raw_bytes,content_hash FROM carbon.library_records WHERE workspace_id=$1::uuid "
        "AND namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid "
        "AND octet_length(raw_bytes)<=1048576",
        2, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_STORAGE_FAILURE, "PROFILE_NOT_AVAILABLE");
    BcJson json = {0};
    if (st == BC_OK)
        st = bc_api_bytea_json(r, 0, 0, &json, e);
    if (st == BC_OK)
        st = add_owned(g, "base", "MethodologyProfileRevision", &json, true, e);
    if (st == BC_OK) {
        const BcDomainEntry *profile = bc_domain_graph_find(g, "base", "MethodologyProfileRevision", p[1]);
        if (!profile || strcmp(profile->hash, PQgetvalue(r, 0, 1)))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "PROFILE_INTEGRITY_FAILED");
        else {
            yyjson_val *registry = yyjson_obj_get(profile->value, "module_registry");
            st = bc_domain_graph_add(g, "base", "ModuleRegistryRevision", registry, false, true, e);
        }
    }
    bc_json_free(&json);
    PQclear(r);
    return st;
}
static BcStatus borrowed_scenario(BcDomainGraph *g, yyjson_val *project, const BcRecordRef *root,
                                   yyjson_val *value, BcStringView stored_bytes, bool *handled,
                                   BcError *e) {
    BcStatus status = bc_domain_graph_add(g, "base", "Project", project, false, false, e);
    if (status == BC_OK)
        status = profile_load(g, project, e);
    const BcDomainEntry *profile = status == BC_OK
        ? bc_domain_graph_find(g, "base", "MethodologyProfileRevision",
                               string(project, "methodology_profile_revision_id")) : NULL;
    if (status == BC_OK && (!profile || !bc_average_v2_profile(profile->value)))
        return BC_OK;
    if (status == BC_OK)
        *handled = true;
    if (status == BC_OK && (!root || !root->namespace_name || !root->kind || !root->id || !root->hash ||
                           !root->hash_kind || strcmp(root->namespace_name, "base") ||
                           strcmp(root->kind, "ScenarioRevision") || strcmp(root->hash_kind, "record") ||
                           !same(root->id, string(value, "id")) ||
                           !same(root->hash, string(value, "content_hash")) ||
                           !same(string(project, "id"), string(yyjson_obj_get(value, "base_project_revision"), "id")) ||
                           !same(string(project, "content_hash"), string(yyjson_obj_get(value, "base_project_revision"), "content_hash")) ||
                           !same("current", string(value, "state"))))
        status = bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_BORROWED_SCENARIO_PIN");
    if (status == BC_OK && (!stored_bytes.data || !stored_bytes.len ||
                           stored_bytes.len > GRAPH_BORROWED_SCENARIO_BYTES))
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "DOMAIN_BORROWED_SCENARIO_LIMIT");
    if (status == BC_OK)
        status = bc_domain_graph_add(g, "base", "ScenarioRevision", value, false, false, e);
    char raw_hash[65] = {0};
    /* Hash original bytes from the same DB head read as the borrowed DOM.
     * Reserializing JSON here would assume stored ordering/escaping. */
    if (status == BC_OK)
        status = bc_sha256(stored_bytes.data, stored_bytes.len, raw_hash, e);
    const char *parameters[] = {g->store->workspace, g->project_id,
        root ? root->id : NULL, root ? root->hash : NULL, string(value, "scenario_id")};
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(g->store,
            "SELECT octet_length(r.raw_bytes)::text,pg_catalog.encode(pg_catalog.sha256(r.raw_bytes),'hex') "
            "FROM carbon.records r JOIN carbon.heads h ON "
            "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash)="
            "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) "
            "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' "
            "AND r.kind='ScenarioRevision' AND r.id=$3::uuid AND r.content_hash=$4 "
            "AND h.slot_kind='scenario' AND h.slot_id=$5::uuid", 5, parameters, &rows, e);
    if (status == BC_OK && (PQntuples(rows) != 1 ||
        strtoull(PQgetvalue(rows, 0, 0), NULL, 10) != (unsigned long long)stored_bytes.len ||
        strcmp(PQgetvalue(rows, 0, 1), raw_hash)))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "DOMAIN_BORROWED_SCENARIO_STORED_BYTES");
    PQclear(rows);
    return status;
}
static BcStatus graph_load(BcStore *store, BcSchemaRegistry *schemas, const char *project_id,
                           yyjson_val *project, const BcRecordRef *root, yyjson_val *borrowed,
                           BcStringView stored_bytes, bool *handled, BcDomainGraph *g, BcError *e) {
    memset(g, 0, sizeof(*g));
    g->store = store;
    g->schemas = schemas;
    g->project_id = project_id;
    BcStatus st = bc_api_heavy_guard(store, e);
    if (st != BC_OK) {
        bc_domain_graph_free(g);
        return st;
    }
    if (borrowed) {
        st = borrowed_scenario(g, project, root, borrowed, stored_bytes, handled, e);
        if (st != BC_OK || !*handled) {
            bc_domain_graph_free(g);
            return st;
        }
    }
    char sql[4096];
    const char *cte =
        root ? "WITH RECURSIVE active(namespace,kind,id,content_hash) AS ("
               "SELECT namespace,kind,id,content_hash FROM carbon.records WHERE workspace_id=$1::uuid "
               "AND project_id=$2::uuid AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 "
               "UNION "
               "SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM active a "
               "CROSS JOIN LATERAL(SELECT target_namespace,target_kind,target_id,target_hash,relation "
               "FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
               "AND source_namespace=a.namespace AND source_kind=a.kind AND source_id=a.id "
               "AND source_hash=a.content_hash OFFSET 0) e "
               "WHERE NOT(a.namespace='quantity' AND a.kind='SupportContext') "
               "AND NOT(a.namespace='base' AND a.kind "
               "IN('RecommendationRevision','ReviewDecision','SourceImportIntent','CalculationLine',"
               "'PhysicalPreviewDetails','TransportAllocationViewDetails','OperationalEnergySnapshotCapture','PvNumericSnapshotCapture',"
               "'DeclaredMaintenanceBinding','DeclaredMaintenanceCapture',"
               "'AverageReplacementSourceAnchor','AverageReplacementModelRevision','AverageReplacementCandidate',"
               "'AverageReplacementBinding','AverageReplacementSnapshotCapture',"
               "'AverageReplacementSourcePlanV2','AverageReplacementSourceAnchorV2','AverageReplacementRslWitnessV2',"
               "'AverageReplacementFactorModelV2','AverageReplacementCandidateV2','AverageReplacementBindingV2',"
               "'AverageReplacementSnapshotCaptureIndexV2','WaterCycleModelRevision','WaterCycleBinding','WaterCycleSnapshotCapture','ReviewBatchReceipt')) "
               "AND e.relation NOT LIKE 'average_v2_binding.%' "
               "AND e.relation NOT LIKE 'physical_source_line.%' AND e.target_namespace NOT IN('ifc_rt','epd_rt') AND e.relation NOT "
               "IN('library_identity_source','epd_source_capture','physical_source_snapshot','physical_preview_details',"
               "'maintenance_binding','maintenance_source_capture','average_replacement_binding','average_replacement_capture','average_replacement_capture_v2','water_cycle_binding','water_cycle_capture')) "
             : active_cte;
    (void)snprintf(
        sql, sizeof(sql),
        "%s SELECT count(*),COALESCE(sum(%s),0) "
        "FROM active a JOIN carbon.records r ON (r.namespace,r.kind,r.id,r.content_hash)="
        "(a.namespace,a.kind,a.id,a.content_hash) WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid",
        cte, borrowed ? "CASE WHEN (r.namespace,r.kind,r.id,r.content_hash)=($3,$4,$5::uuid,$6) "
                        "THEN 0 ELSE octet_length(r.raw_bytes) END"
                      : "octet_length(r.raw_bytes)");
    const char *p[] = {store->workspace,
                       project_id,
                       root ? root->namespace_name : NULL,
                       root ? root->kind : NULL,
                       root ? root->id : NULL,
                       root ? root->hash : NULL};
    size_t source_count = 0;
    PGresult *r = NULL;
    st = bc_api_db_query(store, sql, root ? 6 : 2, p, &r, e);
    if (st == BC_OK) {
        unsigned long long count = strtoull(PQgetvalue(r, 0, 0), NULL, 10);
        unsigned long long bytes = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
        if (count > GRAPH_RECORD_LIMIT || bytes > GRAPH_BYTE_LIMIT)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "DOMAIN_CLOSURE_LIMIT");
        else {
            g->byte_count = (size_t)bytes;
            source_count = (size_t)count;
        }
    }
    PQclear(r);
    r = NULL;
    /* Reviews are auxiliary records for subjects already in the selected
     * source closure. Following review->subject backwards would resurrect
     * superseded quantities/catalog entries into current input selection. */
    if (st == BC_OK) {
        (void)snprintf(sql, sizeof(sql),
                       "%s SELECT count(*),COALESCE(sum(octet_length(review.raw_bytes)),0)%s", cte,
                       active_reviews_from);
        st = bc_api_db_query(store, sql, root ? 6 : 2, p, &r, e);
        if (st == BC_OK && (strtoull(PQgetvalue(r, 0, 0), NULL, 10) > GRAPH_RECORD_LIMIT - source_count ||
                            strtoull(PQgetvalue(r, 0, 1), NULL, 10) > GRAPH_BYTE_LIMIT - g->byte_count))
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "DOMAIN_REVIEW_CLOSURE_LIMIT");
        PQclear(r);
        r = NULL;
    }
    if (st == BC_OK) {
        (void)snprintf(sql, sizeof(sql), "%s SELECT review.raw_bytes%s ORDER BY review.id", cte,
                       active_reviews_from);
        st = graph_query(store, sql, root ? 6 : 2, p, &r, e);
    }
    for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
        BcJson json = {0};
        st = graph_json(r, i, 0, &json, e);
        if (st == BC_OK)
            st = add_owned(g, "base", "ReviewDecision", &json, false, e);
        bc_json_free(&json);
    }
    PQclear(r);
    r = NULL;
    /* The resource writer locks the current project before loading. All writers
     * take that lock and compare the head, so roots cannot race this preflight. */
    if (st == BC_OK) {
        (void)snprintf(sql, sizeof(sql),
                       "%s SELECT r.namespace,r.kind,r.raw_bytes FROM active a "
                       "JOIN carbon.records r ON (r.namespace,r.kind,r.id,r.content_hash)="
                       "(a.namespace,a.kind,a.id,a.content_hash) WHERE r.workspace_id=$1::uuid AND "
                       "r.project_id=$2::uuid %s "
                       "ORDER BY r.namespace,r.kind,r.id",
                       cte, borrowed ? "AND NOT((r.namespace,r.kind,r.id,r.content_hash)=($3,$4,$5::uuid,$6))"
                                     : "");
        st = graph_query(store, sql, root ? 6 : 2, p, &r, e);
    }
    for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
        if (!strcmp(PQgetvalue(r, i, 0), "base") && (!strcmp(PQgetvalue(r, i, 1), "ReviewDecision") ||
                                                     !strcmp(PQgetvalue(r, i, 1), "SourceImportIntent")))
            continue; /* Current reviews are explicit; import intent is private provenance. */
        BcJson json = {0};
        st = graph_json(r, i, 2, &json, e);
        if (st == BC_OK)
            st = add_owned(g, PQgetvalue(r, i, 0), PQgetvalue(r, i, 1), &json, false, e);
        bc_json_free(&json);
    }
    PQclear(r);
    if (st == BC_OK)
        st = profile_load(g, project, e);
    if (st != BC_OK)
        bc_domain_graph_free(g);
    return st;
}
BcStatus bc_domain_graph_load(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                              yyjson_val *revision, BcDomainGraph *g, BcError *e) {
    return graph_load(s, schemas, project, revision, NULL, NULL, (BcStringView){0}, NULL, g, e);
}
BcStatus bc_domain_graph_load_revision(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                       yyjson_val *revision, const BcRecordRef *root, BcDomainGraph *g,
                                       BcError *e) {
    if (!root)
        return bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_REVISION_REQUIRED");
    return graph_load(s, schemas, project, revision, root, NULL, (BcStringView){0}, NULL, g, e);
}
BcStatus bc_domain_graph_load_current_v2_scenario(BcStore *s, BcSchemaRegistry *schemas,
                                                  const char *project, yyjson_val *revision,
                                                  const BcRecordRef *root, const BcJson *document,
                                                  BcStringView stored_bytes, bool *handled,
                                                  BcDomainGraph *g, BcError *e) {
    if (handled)
        *handled = false;
    if (!s || !s->authorized || !schemas || !project || !revision || !root || !document ||
        !document->doc || !handled || !g)
        return bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_BORROWED_SCENARIO_ARGUMENT");
    /* The full exact current root has its own existing 64 MiB policy and one
     * caller-owned DOM. All other source bytes retain the 160 MiB policy;
     * root cardinality, recursion and auxiliary review checks stay unchanged. */
    return graph_load(s, schemas, project, revision, root, yyjson_doc_get_root(document->doc),
                       stored_bytes, handled, g, e);
}
static BcStatus add_array(BcDomainGraph *g, const char *kind, yyjson_val *v, BcError *e) {
    size_t i, n;
    yyjson_val *record;
    yyjson_arr_foreach(v, i, n, record) {
        BcStatus st = bc_domain_graph_add(g, "base", kind, record, true, false, e);
        if (st != BC_OK)
            return st;
    }
    return BC_OK;
}
BcStatus bc_domain_payload_add(BcDomainGraph *g, const char *resource, yyjson_val *payload, BcError *e) {
    if (!strcmp(resource, "manual_catalog")) {
        const char *names[] = {"products", "declarations", "impacts", "evidence"};
        const char *kinds[] = {"ProductRevision", "DeclarationRevision", "ImpactObservation", "Evidence"};
        for (size_t i = 0; i < 4; i++) {
            BcStatus st = add_array(g, kinds[i], yyjson_obj_get(payload, names[i]), e);
            if (st != BC_OK)
                return st;
        }
        return BC_OK;
    }
    if (!strcmp(resource, "quantity_selections")) {
        BcStatus st = add_array(g, "QuantityObservation", yyjson_obj_get(payload, "observations"), e);
        return st == BC_OK ? add_array(g, "QuantitySelection", yyjson_obj_get(payload, "selections"), e) : st;
    }
    const char *names[] = {"assessment_scope", "application_requirements",
                           "transport_plan",   "lifecycle_plan",
                           "energy_inputs",    "water_inputs",
                           "biogenic_stocks",  "recommendation_revisions"};
    const char *kinds[] = {"AssessmentScope",     "ApplicationRequirementSet",
                           "TransportPlan",       "LifecyclePlan",
                           "EnergyInput",         "WaterInput",
                           "BiogenicStockRecord", "RecommendationRevision"};
    for (size_t i = 0; i < 8; i++) {
        if (strcmp(resource, names[i]))
            continue;
        BcStatus st = yyjson_is_arr(payload)
                          ? add_array(g, kinds[i], payload, e)
                          : bc_domain_graph_add(g, "base", kinds[i], payload, true, false, e);
        if (st == BC_OK && !strcmp(resource, "lifecycle_plan"))
            st = add_array(g, "LifecycleEvent", yyjson_obj_get(payload, "events"), e);
        return st;
    }
    return bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_TYPE_INVALID");
}
static BcStatus entry_put(BcDomainGraph *g, const BcDomainEntry *entry, BcError *e) {
    BcRecordRef ref = reference(entry);
    BcString bytes = {0};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "DOMAIN_MEMORY");
    yyjson_mut_doc_set_root(doc, yyjson_val_mut_copy(doc, entry->value));
    BcStatus st = bc_api_serialize(doc, &bytes, e);
    yyjson_mut_doc_free(doc);
    if (st == BC_OK && entry->proposed && !member_equals(entry->value, "created_by", g->store->subject)) {
        /* An old immutable record may be deliberately reused. A new record
         * never receives another actor's authorship from request JSON. */
        BcString old = {0};
        st = bc_store_record_get(g->store, g->project_id, &ref, &old, e);
        bc_string_free(&old);
        if (st != BC_OK)
            st = bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_AUTHOR_MISMATCH");
    }
    if (st == BC_OK)
        st = bc_store_record_put(g->store, g->project_id, &ref, (BcStringView){bytes.data, bytes.len}, e);
    bc_string_free(&bytes);
    return st;
}
static BcStatus dependency(BcDomainGraph *g, const BcRecordRef *source, const char *kind, const char *id,
                           const char *hash, const char *relation, BcError *e) {
    if (++g->dependency_count > GRAPH_REFERENCE_LIMIT)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "DOMAIN_REFERENCE_LIMIT");
    const BcDomainEntry *target = bc_domain_graph_find(g, "base", kind, id);
    if (!target || (hash && strcmp(hash, target->hash)))
        return bc_api_error(e, BC_INVALID_INPUT, "DOMAIN_REFERENCE_UNRESOLVED");
    BcRecordRef ref = reference(target);
    return bc_store_link(g->store, g->project_id, source, relation, &ref, e);
}
static BcStatus artifact_dependency(BcDomainGraph *g, yyjson_val *v, BcError *e) {
    const char *p[] = {g->store->workspace,
                       g->project_id,
                       string(v, "source_document_id"),
                       string(v, "source_content_hash"),
                       g->store->issuer,
                       g->store->subject};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        g->store,
        "SELECT 1 FROM carbon.artifacts a JOIN carbon.records p ON "
        "(p.workspace_id,p.project_id,p.namespace,p.kind,p.id)="
        "(a.workspace_id,a.project_id,a.parent_namespace,a.parent_kind,a.parent_id) "
        "WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 "
        "AND (a.visibility='workspace_members' OR EXISTS (SELECT 1 FROM carbon.artifact_grants g "
        "WHERE (g.workspace_id,g.project_id,g.artifact_id)=(a.workspace_id,a.project_id,a.id) "
        "AND g.actor_iss=$5 AND g.actor_sub=$6 AND g.active))",
        6, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EVIDENCE_ARTIFACT_UNRESOLVED");
    PQclear(r);
    return st;
}
static const char *dependency_kind(const char *field) {
    const char *fields[] = {"evidence_ids",
                            "quantity_observation_id",
                            "area_quantity_observation_id",
                            "material_use_id",
                            "affected_material_use_ids",
                            "declaration_revision_id",
                            "declaration_revision_ids",
                            "application_requirements_revision_id",
                            "factor_observation_id",
                            "factor_observation_ids",
                            "biogenic_impact_observation_ids",
                            "source_stock_record_id",
                            "counterparty_stock_record_id",
                            "element_revision_id",
                            "module_registry_revision_id",
                            "registry_revision_id",
                            "physical_flow_id",
                            "replacement_flow_ids",
                            "candidate_product_revision_ids",
                            "candidate_scenario_revision_ids",
                            "source_contribution_id"};
    const char *kinds[] = {"Evidence",
                           "QuantityObservation",
                           "QuantityObservation",
                           "MaterialUseRevision",
                           "MaterialUseRevision",
                           "DeclarationRevision",
                           "DeclarationRevision",
                           "ApplicationRequirementSet",
                           "ImpactObservation",
                           "ImpactObservation",
                           "ImpactObservation",
                           "BiogenicStockRecord",
                           "BiogenicStockRecord",
                           "ElementRevision",
                           "ModuleRegistryRevision",
                           "ModuleRegistryRevision",
                           "PhysicalFlow",
                           "PhysicalFlow",
                           "ProductRevision",
                           "ScenarioRevision",
                           "CalculationLine"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        if (!strcmp(field, fields[i]))
            return kinds[i];
    return NULL;
}
static BcStatus logical_variant(BcDomainGraph *g, const char *id, BcError *e) {
    bool found = false;
    for (size_t i = 0; i < g->count; i++)
        if (same(g->entries[i].kind, "ProductRevision") &&
            same(string(g->entries[i].value, "product_variant_id"), id))
            found = true;
    return found ? BC_OK : bc_api_error(e, BC_INVALID_INPUT, "PRODUCT_VARIANT_UNRESOLVED");
}
static BcStatus registry_reference(BcDomainGraph *g, yyjson_val *v, BcError *e) {
    const char *id = string(v, "registry_revision_id");
    if (!id || (!yyjson_obj_get(v, "unit_id") && !yyjson_obj_get(v, "module_id")))
        return BC_OK;
    const BcDomainEntry *registry = bc_domain_graph_find(g, "base", "ModuleRegistryRevision", id);
    if (!registry)
        return bc_api_error(e, BC_INVALID_INPUT, "REGISTRY_REFERENCE_UNRESOLVED");
    bool unit = yyjson_obj_get(v, "unit_id") != NULL, found = false;
    const char *field = unit ? "unit_id" : "module_id";
    yyjson_val *items = yyjson_obj_get(registry->value, unit ? "units" : "modules");
    size_t i, n;
    yyjson_val *item;
    yyjson_arr_foreach(items, i, n, item) {
        if (same(string(item, field), string(v, field))) {
            if (found || (unit && !same(string(item, "dimension"), string(v, "dimension"))))
                return bc_api_error(e, BC_INVALID_INPUT, "REGISTRY_REFERENCE_MISMATCH");
            found = true;
        }
    }
    return found ? BC_OK : bc_api_error(e, BC_INVALID_INPUT, "REGISTRY_VALUE_UNRESOLVED");
}
static BcStatus walk_dependencies(BcDomainGraph *g, const BcRecordRef *ref, yyjson_val *v, size_t depth,
                                  BcError *e) {
    if (depth > 64)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "DOMAIN_DEPTH_LIMIT");
    if (yyjson_is_arr(v)) {
        size_t i, n;
        yyjson_val *child;
        yyjson_arr_foreach(v, i, n, child) {
            BcStatus st = walk_dependencies(g, ref, child, depth + 1, e);
            if (st != BC_OK)
                return st;
        }
    } else if (yyjson_is_obj(v)) {
        BcStatus checked = registry_reference(g, v, e);
        if (checked != BC_OK)
            return checked;
        size_t i, n;
        yyjson_val *key, *child;
        yyjson_obj_foreach(v, i, n, key, child) {
            const char *field = yyjson_get_str(key), *kind = dependency_kind(field);
            BcStatus st = BC_OK;
            /* Only LifecyclePlan override targets are future server-derived
             * obligations. Their membership is resolved by the ordinary
             * scenario preview/commit and worker factory, under this plan hash. */
            if (g->physical_override_witness&&same(ref->kind,"LifecyclePlan")&&!strcmp(field,"replacement_flow_ids"))
                continue;
            if(g->physical_override_witness&&same(ref->kind,"LifecyclePlan")&&!strcmp(field,"source_contribution_id")){
                if(!bc_domain_graph_find(g,"base","CalculationLine",yyjson_get_str(child)))
                    return bc_api_error(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_LINE_UNRESOLVED");
                continue; /* Exact plan -> snapshot custody is published separately. */
            }
            if (kind && yyjson_is_str(child))
                st = dependency(g, ref, kind, yyjson_get_str(child), NULL, field, e);
            else if (kind && yyjson_is_arr(child)) {
                size_t j, count;
                yyjson_val *id;
                yyjson_arr_foreach(child, j, count, id) {
                    st = dependency(g, ref, kind, yyjson_get_str(id), NULL, field, e);
                    if (st != BC_OK)
                        break;
                }
            } else if (!strcmp(field, "product_revision"))
                st = dependency(g, ref, "ProductRevision", string(child, "id"), string(child, "content_hash"),
                                field, e);
            else if (!strcmp(field, "scenario_revision"))
                st = dependency(g, ref, "ScenarioRevision", string(child, "id"),
                                string(child, "content_hash"), field, e);
            else if (!strcmp(field, "product_variant_id"))
                st = logical_variant(g, yyjson_get_str(child), e);
            if (st == BC_OK)
                st = walk_dependencies(g, ref, child, depth + 1, e);
            if (st != BC_OK)
                return st;
        }
    }
    return BC_OK;
}
BcStatus bc_domain_graph_publish(BcDomainGraph *g, const BcRecordRef *resource, BcError *e) {
    for (size_t i = 0; i < g->count; i++) {
        const BcDomainEntry *entry = &g->entries[i];
        if (!entry->proposed && !entry->library)
            continue;
        BcStatus st = entry_put(g, entry, e);
        if (st != BC_OK)
            return st;
    }
    for (size_t i = 0; i < g->count; i++) {
        const BcDomainEntry *entry = &g->entries[i];
        if (!entry->proposed && !entry->library)
            continue;
        BcRecordRef ref = reference(entry);
        BcStatus st = resource ? bc_store_link(g->store, g->project_id, resource, "payload", &ref, e) : BC_OK;
        if (st == BC_OK && same(entry->kind, "Evidence"))
            st = artifact_dependency(g, entry->value, e);
        if (st == BC_OK)
            st = walk_dependencies(g, &ref, entry->value, 0, e);
        if (st != BC_OK)
            return st;
    }
    return BC_OK;
}
