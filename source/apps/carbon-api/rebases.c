#define _POSIX_C_SOURCE 200809L
#include "rebases.h"
#include "bc/quantity_rebase.h"
#include "scenario_store.h"
#include "scenario_subjects.h"
#include "epd_source_sets.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define REBASE_INPUT_BYTES (128u * 1024u * 1024u)
#define REBASE_DATASETS 10000u
static yyjson_val *get(yyjson_val *v, const char *k) {
    return yyjson_obj_get(v, k);
}
static const char *text(yyjson_val *v, const char *k) {
    const char *s = yyjson_get_str(get(v, k));
    return s ? s : "";
}
static bool pinned(yyjson_val *p, yyjson_val *v) {
    return bc_json_equal(get(p, "id"), get(v, "id")) &&
           bc_json_equal(get(p, "content_hash"), get(v, "content_hash"));
}
static BcStatus failure(BcError *e, BcStatus s, const char *code) {
    return bc_api_error(e, s, code);
}
static BcRecordRef record(const char *ns, const char *kind, yyjson_val *v) {
    bool preview = !strcmp(kind, "RebasePreview");
    return (BcRecordRef){ns, kind, text(v, "id"), text(v, preview ? "preview_hash" : "content_hash"),
                         !strcmp(ns, "quantity") ? (preview ? "preview_hash" : "content_hash") : "record"};
}
static BcStatus freeze(yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcString b = {0};
    BcStatus s = bc_api_serialize(d, &b, e);
    if (s == BC_OK && b.len > REBASE_INPUT_BYTES)
        s = failure(e, BC_RESOURCE_LIMIT, "REBASE_CONTEXT_BYTE_LIMIT");
    if (s == BC_OK)
        s = bc_calculation_private_parse(&bc_system_allocator, b.data, b.len, out, e);
    bc_string_free(&b);
    return s;
}
static BcStatus put_record(BcStore *s, const char *project, const char *ns, const char *kind, yyjson_val *v,
                           BcError *e) {
    BcRecordRef ref = record(ns, kind, v);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *copy = d ? yyjson_val_mut_copy(d, v) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, copy);
    BcString bytes = {0};
    BcStatus st = copy ? bc_api_serialize(d, &bytes, e) : failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    BcJsonLimits limits = bc_calculation_private_json_limits();
    if (st == BC_OK)
        st = bc_store_record_put_ex(s, project, &ref, (BcStringView){bytes.data, bytes.len}, &limits,
                                    BC_CALCULATION_PRIVATE_CANONICAL_BYTES, e);
    bc_string_free(&bytes);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus read_record(BcStore *s, const char *project, const char *ns, const char *kind, yyjson_val *p,
                            BcJson *out, BcError *e) {
    BcRecordRef ref = {ns, kind, text(p, "id"), text(p, "content_hash"), "content_hash"};
    BcString raw = {0};
    BcStatus st = bc_store_record_get(s, project, &ref, &raw, e);
    if (st == BC_OK)
        st = bc_calculation_private_parse(&bc_system_allocator, raw.data, raw.len, out, e);
    bc_string_free(&raw);
    return st;
}
static BcStatus head(BcStore *s, const char *project, const char *ns, const char *kind, const char *id,
                     BcJson *out, BcError *e) {
    BcSlot slot = {ns, kind, id};
    BcString raw = {0};
    BcStatus st = bc_store_head_get(s, project, &slot, &raw, e);
    if (st == BC_OK)
        st = bc_calculation_private_parse(&bc_system_allocator, raw.data, raw.len, out, e);
    bc_string_free(&raw);
    return st;
}
static BcStatus lock_project(BcStore *s, const char *project, BcError *e) {
    PGresult *r = NULL;
    BcStatus st =
        bc_api_db_query(s,
                        "SELECT h.record_id FROM carbon.heads h JOIN carbon.projects p "
                        "ON(p.workspace_id,p.id)=(h.workspace_id,h.project_id) "
                        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND "
                        "h.slot_kind='project' AND h.slot_id=$2::uuid AND NOT p.archived FOR UPDATE OF h",
                        2, (const char *[]){s->workspace, project}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = failure(e, BC_CONFLICT, "REBASE_PROJECT_NOT_ACTIVE");
    PQclear(r);
    return st;
}
static BcStatus source_files(const BcApiConfig *cfg, BcStore *s, const char *project, yyjson_val *manifest,
                             BcError *e) {
    yyjson_val *refs = get(manifest, "artifacts");
    BcStatus st = bc_api_artifact_refs_access(s, project, refs, e);
    yyjson_arr_iter it = yyjson_arr_iter_with(refs);
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        PGresult *r = NULL;
        st = bc_api_db_query(
            s,
            "SELECT byte_length::text FROM carbon.artifacts WHERE workspace_id=$1::uuid AND "
            "project_id=$2::uuid AND id=$3::uuid AND sha256=$4",
            4, (const char *[]){s->workspace, project, text(v, "artifact_id"), text(v, "content_hash")}, &r,
            e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = failure(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
        BcArtifact a = {0};
        int fd = -1;
        if (st == BC_OK) {
            snprintf(a.sha256, sizeof(a.sha256), "%s", text(v, "content_hash"));
            a.byte_length = strtoull(PQgetvalue(r, 0, 0), NULL, 10);
            st = cfg->artifacts ? bc_artifact_open_verified(cfg->artifacts, &a, &fd, e)
                                : failure(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
        }
        if (fd >= 0)
            close(fd);
        PQclear(r);
    }
    return st;
}
static const char closure[] =
    "WITH RECURSIVE dependencies(namespace,kind,id,content_hash) AS(SELECT namespace,kind,id,content_hash "
    "FROM carbon.records "
    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='quantity' AND kind=$3 AND "
    "id=$4::uuid AND content_hash=$5 UNION "
    "SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN "
    "dependencies d ON "
    "(d.namespace,d.kind,d.id,d.content_hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) "
    "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid) ";
static BcStatus access_record(const BcApiConfig *cfg, BcStore *s, const char *project, const char *kind,
                              yyjson_val *v, BcError *e) {
    BcRecordRef ref = record("quantity", kind, v);
    BcStatus st = bc_api_scenario_record_access(s, project, &ref, e);
    char sql[2200];
    int n = snprintf(sql, sizeof(sql),
                     "%s SELECT r.raw_bytes FROM dependencies d JOIN carbon.records r ON "
                     "(r.namespace,r.kind,r.id,r.content_hash)=(d.namespace,d.kind,d.id,d.content_hash) "
                     "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' AND "
                     "r.kind='DatasetManifest' LIMIT 10001",
                     closure);
    if (n < 0 || (size_t)n >= sizeof(sql))
        return failure(e, BC_INTERNAL_ERROR, "REBASE_QUERY_LIMIT");
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s, sql, 5, (const char *[]){s->workspace, project, kind, ref.id, ref.hash}, &r,
                             e);
    if (st == BC_OK && PQntuples(r) > 10000)
        st = failure(e, BC_RESOURCE_LIMIT, "REBASE_DATASET_LIMIT");
    for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
        BcJson m = {0};
        st = bc_api_generated_bytea_json(r, i, 0, &m, e);
        if (st == BC_OK)
            st = source_files(cfg, s, project, yyjson_doc_get_root(m.doc), e);
        bc_json_free(&m);
    }
    PQclear(r);
    return st;
}
/* A bounded scalar JSONB projection intentionally omits nested artifact refs.
 * Capture an immutable authorization index from authoritative raw dependencies,
 * including source-only CSV uploads that have no Evidence row. Discovery can
 * then filter exact ID/SHA/length grants before pagination without raw payloads. */
static BcStatus index_sources(const BcApiConfig *cfg, BcStore *s, const char *project,
                              const BcRecordRef *root_ref, BcError *e) {
    char sql[2400];
    int length = snprintf(sql, sizeof(sql),
                          "%s SELECT r.kind,r.raw_bytes FROM dependencies d JOIN carbon.records r ON "
                          "(r.namespace,r.kind,r.id,r.content_hash)=(d.namespace,d.kind,d.id,d.content_hash) "
                          "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' "
                          "AND r.kind IN('DatasetManifest','Evidence') LIMIT 160001",
                          closure);
    if (length < 0 || (size_t)length >= sizeof(sql))
        return failure(e, BC_INTERNAL_ERROR, "REBASE_QUERY_LIMIT");
    PGresult *rows = NULL;
    BcStatus st = bc_api_db_query(
        s, sql, 5, (const char *[]){s->workspace, project, root_ref->kind, root_ref->id, root_ref->hash},
        &rows, e);
    if (st == BC_OK && PQntuples(rows) > 160000)
        st = failure(e, BC_RESOURCE_LIMIT, "REBASE_SOURCE_INDEX_LIMIT");
    yyjson_mut_doc *d = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *refs = d ? yyjson_mut_arr(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, refs);
    if (st == BC_OK && !refs)
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    for (int i = 0; st == BC_OK && i < PQntuples(rows); i++) {
        BcJson j = {0};
        st = bc_api_generated_bytea_json(rows, i, 1, &j, e);
        yyjson_val *v = yyjson_doc_get_root(j.doc);
        if (st == BC_OK && !strcmp(PQgetvalue(rows, i, 0), "Evidence")) {
            yyjson_mut_val *ref = yyjson_mut_obj(d);
            if (!ref || !bc_api_put_string(d, ref, "artifact_id", text(v, "source_document_id")) ||
                !bc_api_put_string(d, ref, "content_hash", text(v, "source_content_hash")) ||
                !yyjson_mut_arr_append(refs, ref))
                st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
        } else if (st == BC_OK) {
            yyjson_arr_iter it = yyjson_arr_iter_with(get(v, "artifacts"));
            yyjson_val *ref;
            while ((ref = yyjson_arr_iter_next(&it))) {
                yyjson_mut_val *copy = yyjson_mut_obj(d);
                if (!copy || !bc_api_copy_member(d, copy, "artifact_id", ref) ||
                    !bc_api_copy_member(d, copy, "content_hash", ref) || !yyjson_mut_arr_append(refs, copy)) {
                    st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
                    break;
                }
            }
        }
        bc_json_free(&j);
    }
    PQclear(rows);
    rows = NULL;
    BcString raw = {0};
    if (st == BC_OK)
        st = bc_api_serialize(d, &raw, e);
    if (st == BC_OK && raw.len > REBASE_INPUT_BYTES)
        st = failure(e, BC_RESOURCE_LIMIT, "REBASE_SOURCE_INDEX_LIMIT");
    if (st == BC_OK)
        st = bc_api_db_query(s,
                             "SELECT COALESCE(jsonb_agg(v ORDER BY v->>'artifact_id'),'[]'::jsonb)::text "
                             "FROM(SELECT DISTINCT jsonb_build_object('artifact_id',artifact_id,"
                             "'content_hash',content_hash) AS v FROM jsonb_to_recordset($1::jsonb) "
                             "AS x(artifact_id uuid,content_hash text)) unique_refs",
                             1, (const char *[]){raw.data}, &rows, e);
    BcJson unique = {0}, manifest = {0};
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, PQgetvalue(rows, 0, 0), (size_t)PQgetlength(rows, 0, 0),
                           NULL, &unique, e);
    PQclear(rows);
    rows = NULL;
    size_t count = yyjson_arr_size(yyjson_doc_get_root(unique.doc));
    if (st == BC_OK && (!count || count > 20000))
        st = failure(e, BC_RESOURCE_LIMIT, "REBASE_SOURCE_INDEX_LIMIT");
    yyjson_mut_doc *md = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *mv = md ? yyjson_mut_obj(md) : NULL;
    if (md)
        yyjson_mut_doc_set_root(md, mv);
    if (st == BC_OK &&
        (!mv || !yyjson_mut_obj_add_val(md, mv, "artifacts",
                                        yyjson_val_mut_copy(md, yyjson_doc_get_root(unique.doc)))))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    if (st == BC_OK)
        st = freeze(md, &manifest, e);
    if (st == BC_OK)
        st = source_files(cfg, s, project, yyjson_doc_get_root(manifest.doc), e);
    bc_string_free(&raw);
    if (st == BC_OK) {
        yyjson_mut_doc_set_root(d, yyjson_val_mut_copy(d, yyjson_doc_get_root(unique.doc)));
        st = bc_api_serialize(d, &raw, e);
    }
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "INSERT INTO carbon.quantity_rebase_sources(workspace_id,project_id,rebase_id,artifact_id,"
            "sha256,byte_length) SELECT $1::uuid,$2::uuid,$3::uuid,a.id,a.sha256,a.byte_length FROM "
            "jsonb_to_recordset($4::jsonb) x(artifact_id uuid,content_hash text) JOIN carbon.artifacts a "
            "ON(a.workspace_id,a.project_id,a.id,a.sha256)=($1::uuid,$2::uuid,x.artifact_id,x.content_hash) "
            "RETURNING artifact_id",
            4, (const char *[]){s->workspace, project, root_ref->id, raw.data}, &rows, e);
    if (st == BC_OK && (size_t)PQntuples(rows) != count)
        st = failure(e, BC_STORAGE_FAILURE, "REBASE_SOURCE_INDEX_INTEGRITY");
    PQclear(rows);
    bc_string_free(&raw);
    bc_json_free(&unique);
    bc_json_free(&manifest);
    yyjson_mut_doc_free(d);
    yyjson_mut_doc_free(md);
    return st;
}
typedef struct {
    BcJson parent, current, prior_support, support, resources, bridges,epd_facts;
    BcDomainGraph parent_graph, proposed_graph;
    BcStoredScenarioSources before, after;
    BcQuantityRebaseContext pure;
} Context;
static void context_free(Context *c) {
    bc_api_scenario_sources_free(&c->before);
    bc_api_scenario_sources_free(&c->after);
    bc_domain_graph_free(&c->proposed_graph);
    bc_domain_graph_free(&c->parent_graph);
    bc_json_free(&c->parent);
    bc_json_free(&c->current);
    bc_json_free(&c->prior_support);
    bc_json_free(&c->support);
    bc_json_free(&c->resources);
    bc_json_free(&c->bridges);
    bc_json_free(&c->epd_facts);
}
static BcStatus publication(const BcApiConfig *cfg, BcStore *s, const char *project,
                            yyjson_val *inventory_pin, BcJson *inventory, BcJson *prepared, BcJson *support,
                            size_t *budget, BcError *e) {
    BcJson descriptor = {0};
    BcStatus st = bc_jobs_quantity_previous(s, project, inventory_pin, inventory, &descriptor, e);
    BcArtifact artifact = {0};
    BcString bytes = {0};
    yyjson_val *desc = yyjson_doc_get_root(descriptor.doc);
    if (st == BC_OK) {
        snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", text(desc, "sha256"));
        BcStringView number = bc_json_number(get(desc, "byte_length"));
        char raw[32];
        if (number.len >= sizeof(raw))
            st = failure(e, BC_STORAGE_FAILURE, "REBASE_PUBLICATION_DESCRIPTOR");
        else {
            memcpy(raw, number.data, number.len);
            raw[number.len] = 0;
            artifact.byte_length = strtoull(raw, NULL, 10);
        }
    }
    if (st == BC_OK && (artifact.byte_length > REBASE_INPUT_BYTES - *budget))
        st = failure(e, BC_RESOURCE_LIMIT, "REBASE_CONTEXT_BYTE_LIMIT");
    if (st == BC_OK) {
        *budget += (size_t)artifact.byte_length;
        st = bc_artifact_read(cfg->artifacts, &artifact, 64u * 1024u * 1024u, &bytes, e);
    }
    if (st == BC_OK)
        st = bc_calculation_private_parse(&bc_system_allocator, bytes.data, bytes.len, prepared, e);
    yyjson_val *pub = get(yyjson_doc_get_root(prepared->doc), "publication");
    char hash[65];
    if (st == BC_OK)
        st = bc_quantity_hash(&bc_system_allocator, pub, NULL, hash, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "SELECT publication_hash FROM carbon.quantity_prepares WHERE workspace_id=$1::uuid AND "
            "project_id=$2::uuid AND inventory_id=$3::uuid AND inventory_hash=$4",
            4,
            (const char *[]){s->workspace, project, text(inventory_pin, "id"),
                             text(inventory_pin, "content_hash")},
            &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || strcmp(hash, PQgetvalue(r, 0, 0))))
        st = failure(e, BC_STORAGE_FAILURE, "REBASE_PUBLICATION_INTEGRITY");
    PQclear(r);
    if (st == BC_OK)
        st = read_record(s, project, "quantity", "SupportContext",
                         get(yyjson_doc_get_root(inventory->doc), "support_context_ref"), support, e);
    if (st == BC_OK)
        st = source_files(cfg, s, project, get(pub, "dataset_manifest"), e);
    bc_json_free(&descriptor);
    bc_string_free(&bytes);
    return st;
}
typedef struct {
    const char *dataset_id;
    yyjson_val *reference, *manifest;
} Dataset;
static int dataset_order(const void *a, const void *b) {
    return strcmp(((const Dataset *)a)->dataset_id, ((const Dataset *)b)->dataset_id);
}
static BcStatus context_load(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                             const char *project, const char *scenario, yyjson_val *request, Context *c,
                             BcError *e) {
    BcStatus st = lock_project(s, project, e);
    if (st == BC_OK)
        st = head(s, project, "base", "project", project, &c->current, e);
    if (st == BC_OK)
        st = head(s, project, "base", "scenario", scenario, &c->parent, e);
    yyjson_val *parent = yyjson_doc_get_root(c->parent.doc), *current = yyjson_doc_get_root(c->current.doc),
               *target = get(request, "target_state");
    if (st == BC_OK && (!pinned(get(request, "expected_scenario_revision_ref"), parent) ||
                        !pinned(get(request, "expected_project_revision_ref"), current)))
        st = failure(e, BC_CONFLICT, "REBASE_HEAD_CHANGED");
    if (st == BC_OK)
        st = head(s, project, "quantity", "support_context", project, &c->support, e);
    yyjson_val *old_project = get(parent, "base_project_revision");
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "SELECT r.raw_bytes FROM carbon.records r JOIN carbon.record_edges e ON "
            "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
            "(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash) "
            "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='quantity' "
            "AND r.kind='SupportContext' AND e.target_namespace='base' AND e.target_kind='Project' "
            "AND e.target_id=$3::uuid AND e.target_hash=$4 LIMIT 2",
            4,
            (const char *[]){s->workspace, project, text(old_project, "id"),
                             text(old_project, "content_hash")},
            &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = failure(e, BC_CONFLICT, "REBASE_PARENT_SUPPORT_NOT_FOUND");
    if (st == BC_OK)
        st = bc_api_bytea_json(r, 0, 0, &c->prior_support, e);
    PQclear(r);
    BcRecordRef parent_ref = record("base", "ScenarioRevision", parent);
    if (st == BC_OK)
        st = bc_domain_graph_load_revision(s, schemas, project,
                                           get(yyjson_doc_get_root(c->prior_support.doc), "project_revision"),
                                           &parent_ref, &c->parent_graph, e);
    if (st == BC_OK)
        st = bc_domain_graph_load(s, schemas, project, current, &c->proposed_graph, e);
    for (size_t i = 0; st == BC_OK && i < c->parent_graph.count; i++) {
        const BcDomainEntry *entry = &c->parent_graph.entries[i];
        st = bc_domain_graph_add(&c->proposed_graph, entry->namespace_name, entry->kind, entry->value, false,
                                 entry->library, e);
    }
    if (st == BC_OK)
        st = bc_api_scenario_sources(cfg, &c->parent_graph,
                                     get(yyjson_doc_get_root(c->prior_support.doc), "project_revision"),
                                     parent, &c->before, e);
    if (st == BC_OK)
        st = bc_api_scenario_sources(cfg, &c->proposed_graph, current, NULL, &c->after, e);
    if(st==BC_OK)st=bc_api_epd_source_facts(cfg,s,schemas,project,&c->after.sources,&c->epd_facts,e);
    yyjson_mut_doc *resources = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL,
                   *bridges = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *resource_array = resources ? yyjson_mut_arr(resources) : NULL,
                   *bridge_array = bridges ? yyjson_mut_arr(bridges) : NULL;
    if (resources)
        yyjson_mut_doc_set_root(resources, resource_array);
    if (bridges)
        yyjson_mut_doc_set_root(bridges, bridge_array);
    if (st == BC_OK && (!resource_array || !bridge_array))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    yyjson_arr_iter it = yyjson_arr_iter_with(get(parent, "resource_revision_refs"));
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        const BcDomainEntry *entry = bc_domain_graph_find(&c->parent_graph, "base", "RevisionedResource",
                                                          text(get(v, "revision"), "id"));
        if (!entry || !pinned(get(v, "revision"), entry->value))
            st = failure(e, BC_CONFLICT, "REBASE_RESOURCE_PIN");
        else if (!yyjson_mut_arr_append(resource_array, yyjson_val_mut_copy(resources, entry->value)))
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    }
    size_t n = yyjson_arr_size(get(target, "dataset_revision_refs"));
    Dataset *datasets = NULL;
    if (st == BC_OK && n > REBASE_DATASETS)
        st = failure(e, BC_RESOURCE_LIMIT, "REBASE_DATASET_LIMIT");
    if (st == BC_OK) {
        datasets = calloc(n ? n : 1, sizeof(*datasets));
        if (!datasets)
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    }
    for (size_t i = 0; st == BC_OK && i < n; i++) {
        yyjson_val *ref = yyjson_arr_get(get(target, "dataset_revision_refs"), i);
        const BcDomainEntry *entry =
            bc_domain_graph_find(&c->proposed_graph, "base", "DatasetManifest", text(ref, "id"));
        if (!entry || !pinned(ref, entry->value))
            st = failure(e, BC_CONFLICT, "REBASE_DATASET_PIN");
        else
            datasets[i] = (Dataset){text(entry->value, "dataset_id"), ref, entry->value};
    }
    if (st == BC_OK)
        qsort(datasets, n, sizeof(*datasets), dataset_order);
    for (size_t i = 1; st == BC_OK && i < n; i++)
        if (!strcmp(datasets[i - 1].dataset_id, datasets[i].dataset_id))
            st = failure(e, BC_CONFLICT, "REBASE_DATASET_IDENTITY");
    size_t budget = 0;
    it = yyjson_arr_iter_with(get(parent, "dataset_revision_refs"));
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        const BcDomainEntry *entry =
            bc_domain_graph_find(&c->parent_graph, "base", "DatasetManifest", text(v, "id"));
        if (!entry || !pinned(v, entry->value)) {
            st = failure(e, BC_CONFLICT, "REBASE_PARENT_DATASET_PIN");
            break;
        }
        Dataset key = {text(entry->value, "dataset_id"), NULL, NULL},
                *next = bsearch(&key, datasets, n, sizeof(*datasets), dataset_order);
        if (!next) {
            st = failure(e, BC_CONFLICT, "REBASE_OTHER_DATASET_LOST");
            break;
        }
        if (bc_json_equal(v, next->reference))
            continue;
        const char *p[] = {s->workspace,
                           project,
                           text(v, "id"),
                           text(v, "content_hash"),
                           text(next->reference, "id"),
                           text(next->reference, "content_hash")};
        st = bc_api_db_query(
            s,
            "SELECT a.inventory_id::text,a.inventory_hash,b.inventory_id::text,b.inventory_hash FROM "
            "carbon.quantity_prepares a JOIN carbon.quantity_commit_receipts ac "
            "USING(workspace_id,project_id,import_id) "
            "JOIN carbon.quantity_prepares b "
            "ON(b.workspace_id,b.project_id,b.source_inventory_id,b.dataset_id)=(a.workspace_id,a.project_id,"
            "a.source_inventory_id,a.dataset_id) JOIN carbon.quantity_commit_receipts bc "
            "ON(bc.workspace_id,bc.project_id,bc.import_id)=(b.workspace_id,b.project_id,b.import_id) "
            "WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.dataset_revision_id=$3::uuid AND "
            "a.dataset_hash=$4 AND b.dataset_revision_id=$5::uuid AND b.dataset_hash=$6 LIMIT 2",
            6, p, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = failure(e, BC_CONFLICT, "REBASE_COMMITTED_BRIDGE_NOT_FOUND");
        yyjson_mut_val *old_pin = yyjson_mut_obj(bridges), *new_pin = yyjson_mut_obj(bridges);
        bool ok = old_pin && new_pin;
        if (st == BC_OK)
            ok = ok && bc_api_put_string(bridges, old_pin, "id", PQgetvalue(r, 0, 0)) &&
                 bc_api_put_string(bridges, old_pin, "content_hash", PQgetvalue(r, 0, 1)) &&
                 bc_api_put_string(bridges, new_pin, "id", PQgetvalue(r, 0, 2)) &&
                 bc_api_put_string(bridges, new_pin, "content_hash", PQgetvalue(r, 0, 3));
        if (st == BC_OK && !ok)
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
        PQclear(r);
        r = NULL;
        yyjson_doc *old_pin_doc = st == BC_OK ? yyjson_mut_val_imut_copy(old_pin, NULL) : NULL,
                   *new_pin_doc = st == BC_OK ? yyjson_mut_val_imut_copy(new_pin, NULL) : NULL;
        if (st == BC_OK && (!old_pin_doc || !new_pin_doc))
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
        BcJson old_inventory = {0}, new_inventory = {0}, before = {0}, after = {0}, before_support = {0},
               after_support = {0}, slot = {0};
        if (st == BC_OK)
            st = publication(cfg, s, project, yyjson_doc_get_root(old_pin_doc), &old_inventory, &before,
                             &before_support, &budget, e);
        if (st == BC_OK)
            st = publication(cfg, s, project, yyjson_doc_get_root(new_pin_doc), &new_inventory, &after,
                             &after_support, &budget, e);
        if (st == BC_OK)
            st = bc_jobs_inventory_slot(s, schemas, project,
                                        text(yyjson_doc_get_root(new_inventory.doc), "source_inventory_id"),
                                        &slot, e);
        yyjson_mut_val *b = st == BC_OK ? yyjson_mut_obj(bridges) : NULL;
        if (st == BC_OK &&
            (!b ||
             !yyjson_mut_obj_add_val(bridges, b, "previous_inventory",
                                     yyjson_val_mut_copy(bridges, yyjson_doc_get_root(old_inventory.doc))) ||
             !yyjson_mut_obj_add_val(bridges, b, "inventory_revision",
                                     yyjson_val_mut_copy(bridges, yyjson_doc_get_root(new_inventory.doc))) ||
             !yyjson_mut_obj_add_val(
                 bridges, b, "previous_publication",
                 yyjson_val_mut_copy(bridges, get(yyjson_doc_get_root(before.doc), "publication"))) ||
             !yyjson_mut_obj_add_val(
                 bridges, b, "publication",
                 yyjson_val_mut_copy(bridges, get(yyjson_doc_get_root(after.doc), "publication"))) ||
             !yyjson_mut_obj_add_val(bridges, b, "previous_support_context",
                                     yyjson_val_mut_copy(bridges, yyjson_doc_get_root(before_support.doc))) ||
             !yyjson_mut_obj_add_val(bridges, b, "publication_support_context",
                                     yyjson_val_mut_copy(bridges, yyjson_doc_get_root(after_support.doc))) ||
             !yyjson_mut_obj_add_val(bridges, b, "current_inventory_slot",
                                     yyjson_val_mut_copy(bridges, yyjson_doc_get_root(slot.doc))) ||
             !yyjson_mut_arr_append(bridge_array, b)))
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
        bc_json_free(&old_inventory);
        bc_json_free(&new_inventory);
        bc_json_free(&before);
        bc_json_free(&after);
        bc_json_free(&before_support);
        bc_json_free(&after_support);
        bc_json_free(&slot);
        yyjson_doc_free(old_pin_doc);
        yyjson_doc_free(new_pin_doc);
    }
    if (st == BC_OK)
        st = freeze(resources, &c->resources, e);
    if (st == BC_OK)
        st = freeze(bridges, &c->bridges, e);
    if (st == BC_OK)
        c->pure = (BcQuantityRebaseContext){
            parent, yyjson_doc_get_root(c->prior_support.doc), yyjson_doc_get_root(c->support.doc),
            yyjson_doc_get_root(c->resources.doc), yyjson_doc_get_root(c->bridges.doc)};
    free(datasets);
    yyjson_mut_doc_free(resources);
    yyjson_mut_doc_free(bridges);
    return st;
}

static BcStatus root_links(BcStore *s, const char *project, const BcRecordRef *from, Context *context,
                           yyjson_val *target, BcError *e) {
    yyjson_val *parent = yyjson_doc_get_root(context->parent.doc),
               *current = yyjson_doc_get_root(context->current.doc);
    BcRecordRef old = record("base", "ScenarioRevision", parent), pr = record("base", "Project", current);
    BcStatus st = bc_store_link(s, project, from, "rebase_parent", &old, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, from, "project", &pr, e);
    const char *groups[] = {"dataset_revision_refs", "resource_revision_refs"};
    for (size_t g = 0; st == BC_OK && g < 2; g++) {
        yyjson_arr_iter it = yyjson_arr_iter_with(get(target, groups[g]));
        yyjson_val *v;
        while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
            yyjson_val *p = g ? get(v, "revision") : v;
            BcRecordRef ref = {"base", g ? "RevisionedResource" : "DatasetManifest", text(p, "id"),
                               text(p, "content_hash"), "record"};
            st = bc_store_link(s, project, from, g ? "resource" : "dataset", &ref, e);
        }
    }
    return st;
}
static BcStatus replay_response(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                const char *project, const char *kind, BcApiResponse *out, BcError *e) {
    BcJson j = {0};
    BcStatus st = bc_calculation_private_parse(&bc_system_allocator, out->body.data, out->body.len, &j, e);
    if (st == BC_OK)
        st = access_record(cfg, s, project, kind, yyjson_doc_get_root(j.doc), e);
    if (st == BC_OK) {
        bc_string_free(&out->body);
        st = !strcmp(kind, "RebaseReceipt")
                 ? bc_api_generated_response_for(schemas, "quantity", kind, &j, 201, out, e)
                 : bc_api_json_response_for(schemas, "quantity", kind, &j, 201, out, e);
    }
    if (st == BC_OK)
        snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&j);
    return st;
}
BcStatus bc_api_rebase_preview(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                               const BcApiRequest *req, const char *project, const char *scenario,
                               yyjson_val *body, BcApiResponse *out, BcError *e) {
    if (!cfg || !cfg->artifacts)
        return failure(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    BcStatus st = bc_schema_validate(schemas, "quantity", "RebasePreviewRequest", body, e);
    char request_hash[65];
    bool replayed = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "previewQuantityProvenanceRebase", req->path, body, request_hash,
                           &replayed, out, e);
    if (st == BC_OK && replayed)
        return replay_response(cfg, s, schemas, project, "RebasePreview", out, e);
    if (st == BC_OK)
        st = bc_api_heavy_guard(s, e);
    Context context = {0};
    if (st == BC_OK)
        st = context_load(cfg, s, schemas, project, scenario, body, &context, e);
    yyjson_val *parent = yyjson_doc_get_root(context.parent.doc);
    char etag[68];
    snprintf(etag, sizeof(etag), "\"%s\"", text(parent, "content_hash"));
    if (st == BC_OK && !req->if_match)
        st = failure(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (st == BC_OK && strcmp(req->if_match, etag))
        st = failure(e, BC_CONFLICT, "IF_MATCH_FAILED");
    char id[37], now[32], expires[32];
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    time_t expiry = time(NULL) + 900;
    struct tm utc;
    if (st == BC_OK && (!bc_api_timestamp(now) || !gmtime_r(&expiry, &utc) ||
                        !strftime(expires, sizeof(expires), "%Y-%m-%dT%H:%M:%SZ", &utc)))
        st = failure(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcJson preview = {0};
    BcQuantityRebaseMetadata metadata = {id, now, s->subject, expires};
    if (st == BC_OK)
        st = bc_quantity_rebase_preview(&bc_system_allocator, schemas, body, &context.pure, &metadata,
                                        &preview, e);
    yyjson_val *v = yyjson_doc_get_root(preview.doc);
    BcRecordRef ref = record("quantity", "RebasePreview", v);
    if (st == BC_OK)
        st = put_record(s, project, "quantity", "RebasePreview", v, e);
    if (st == BC_OK)
        st = root_links(s, project, &ref, &context, get(body, "target_state"), e);
    BcJson epd_capture={0};
    if(st==BC_OK)st=bc_api_epd_source_capture(cfg,s,schemas,project,&context.after.sources,yyjson_doc_get_root(context.epd_facts.doc),id,now,&epd_capture,e);
    if(st==BC_OK)st=bc_epd_source_capture_link(s,project,&ref,yyjson_doc_get_root(epd_capture.doc),e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "INSERT INTO "
            "carbon.quantity_rebases(workspace_id,project_id,id,scenario_id,preview_hash,request_hash,"
            "created_at,expires_at,committable) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,$6,$7::timestamptz,$8::timestamptz,$9::boolean) "
            "RETURNING id",
            9,
            (const char *[]){s->workspace, project, id, scenario, ref.hash, request_hash, now, expires,
                             yyjson_is_true(get(v, "committable")) ? "true" : "false"},
            &r, e);
    PQclear(r);
    if (st == BC_OK)
        st = index_sources(cfg, s, project, &ref, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "quantity", "RebasePreview", &preview, 201, out, e);
    if (st == BC_OK)
        st =
            bc_store_idempotency_finish(s, "previewQuantityProvenanceRebase", req->path, req->idempotency_key,
                                        request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK) {
        snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        snprintf(out->location, sizeof(out->location),
                 "/api/v1/extensions/quantity-imports/0.2.0/rebase-previews/%s", id);
    }
    bc_json_free(&preview);
    bc_json_free(&epd_capture);
    context_free(&context);
    return st;
}
static BcStatus unexpired(BcStore *s, const char *project, const char *id, BcError *e) {
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "SELECT expires_at>clock_timestamp(),EXISTS(SELECT 1 FROM carbon.quantity_rebase_receipts c "
        "WHERE(c.workspace_id,c.project_id,c.rebase_id)=(p.workspace_id,p.project_id,p.id)) FROM "
        "carbon.quantity_rebases p WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid",
        3, (const char *[]){s->workspace, project, id}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = failure(e, BC_INVALID_INPUT, "REBASE_NOT_FOUND");
    if (st == BC_OK && strcmp(PQgetvalue(r, 0, 0), "t"))
        st = failure(e, BC_CONFLICT, "REBASE_EXPIRED");
    if (st == BC_OK && !strcmp(PQgetvalue(r, 0, 1), "t"))
        st = failure(e, BC_CONFLICT, "REBASE_ALREADY_COMMITTED");
    PQclear(r);
    return st;
}
BcStatus bc_api_rebase_commit(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                              const BcApiRequest *req, const char *id, yyjson_val *body, BcApiResponse *out,
                              BcError *e) {
    if (!cfg || !cfg->artifacts)
        return failure(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    BcStatus st = bc_schema_validate(schemas, "quantity", "RebaseCommitCommand", body, e);
    char project[37], request_hash[65];
    BcJson preview = {0};
    if (st == BC_OK)
        st = bc_api_record_lookup(s, "quantity", "RebasePreview", id, &preview, project, e);
    yyjson_val *v = yyjson_doc_get_root(preview.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "quantity", "RebasePreview", v, e);
    if (st == BC_OK)
        st = access_record(cfg, s, project, "RebasePreview", v, e);
    bool replayed = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "commitQuantityProvenanceRebase", id, body, request_hash, &replayed, out,
                           e);
    if (st == BC_OK && replayed) {
        st = replay_response(cfg, s, schemas, project, "RebaseReceipt", out, e);
        bc_json_free(&preview);
        return st;
    }
    if (st == BC_OK)
        st = bc_api_heavy_guard(s, e);
    char etag[68];
    snprintf(etag, sizeof(etag), "\"%s\"", text(v, "preview_hash"));
    if (st == BC_OK && !req->if_match)
        st = failure(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (st == BC_OK && strcmp(req->if_match, etag))
        st = failure(e, BC_CONFLICT, "IF_MATCH_FAILED");
    if (st == BC_OK &&
        (strcmp(text(body, "expected_preview_hash"), text(v, "preview_hash")) ||
         strcmp(text(body, "expected_target_state_hash"), text(v, "target_state_hash")) ||
         !bc_json_equal(get(body, "expected_project_revision_ref"),
                        get(v, "expected_project_revision_ref")) ||
         !bc_json_equal(get(body, "expected_scenario_revision_ref"), get(v, "parent_revision_ref")) ||
         !yyjson_is_true(get(v, "committable"))))
        st = failure(e, BC_CONFLICT, "REBASE_COMMIT_PIN");
    yyjson_mut_doc *request_doc = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *request_value = request_doc ? yyjson_mut_obj(request_doc) : NULL;
    if (request_doc)
        yyjson_mut_doc_set_root(request_doc, request_value);
    if (st == BC_OK &&
        (!request_value ||
         !bc_api_copy_member(request_doc, request_value, "expected_project_revision_ref", v) ||
         !yyjson_mut_obj_add_val(request_doc, request_value, "expected_scenario_revision_ref",
                                 yyjson_val_mut_copy(request_doc, get(v, "parent_revision_ref"))) ||
         !bc_api_copy_member(request_doc, request_value, "target_state", v) ||
         !bc_api_copy_member(request_doc, request_value, "reason", v)))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    BcJson request = {0};
    if (st == BC_OK)
        st = freeze(request_doc, &request, e);
    Context context = {0};
    if (st == BC_OK)
        st = context_load(cfg, s, schemas, project, text(v, "scenario_id"), yyjson_doc_get_root(request.doc),
                          &context, e);
    BcJson epd_capture={0},old_epd_capture={0};bool epd_found=false;
    BcRecordRef epd_preview_ref=record("quantity","RebasePreview",v);
    if(st==BC_OK)st=bc_epd_source_capture_read(s,schemas,cfg->artifacts,project,&epd_preview_ref,&old_epd_capture,&epd_found,e);
    if(st==BC_OK&&epd_found)st=bc_epd_source_capture_check(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(old_epd_capture.doc),e);
    if(st==BC_OK&&!epd_found&&yyjson_arr_size(yyjson_doc_get_root(context.epd_facts.doc)))st=failure(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_REQUIRED");
    if (st == BC_OK)
        st = unexpired(s, project, id, e);
    BcQuantityRebaseMetadata old_metadata = {text(v, "id"), text(v, "created_at"), text(v, "created_by"),
                                             text(v, "expires_at")};
    BcJson fresh = {0};
    if (st == BC_OK)
        st = bc_quantity_rebase_preview(&bc_system_allocator, schemas, yyjson_doc_get_root(request.doc),
                                        &context.pure, &old_metadata, &fresh, e);
    if (st == BC_OK && !bc_json_equal(v, yyjson_doc_get_root(fresh.doc)))
        st = failure(e, BC_CONFLICT, "REBASE_PREVIEW_CHANGED");
    char revision_id[37], receipt_id[37], now[32];
    if (st == BC_OK)
        st = bc_api_new_id(revision_id, e);
    if (st == BC_OK)
        st = bc_api_new_id(receipt_id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = failure(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcScenarioCommandMetadata metadata = {revision_id,           text(v, "scenario_id"), id, now, s->subject,
                                          text(v, "expires_at"), "carbon-c17-0.2.0"};
    BcScenarioCommandContext command_context = {&context.before.sources, &context.after.sources, now, NULL, yyjson_doc_get_root(context.epd_facts.doc)};
    BcScenarioLimits limits = bc_scenario_limits();
    limits.max_records = 320000u;
    limits.max_reference_checks = 8000000u;
    BcJson revision = {0};
    if (st == BC_OK)
        st = bc_scenario_command_rebase(&bc_system_allocator, schemas, get(v, "target_state"),
                                        text(v, "preview_hash"), &command_context, &metadata, &limits,
                                        &revision, e);
    yyjson_val *next = yyjson_doc_get_root(revision.doc);
    BcRecordRef next_ref = record("base", "ScenarioRevision", next),
                parent_ref = record("base", "ScenarioRevision", yyjson_doc_get_root(context.parent.doc));
    if (st == BC_OK)
        st = put_record(s, project, "base", "ScenarioRevision", next, e);
    if (st == BC_OK)
        st = root_links(s, project, &next_ref, &context, get(v, "target_state"), e);
    if(st==BC_OK)st=bc_api_epd_source_capture(cfg,s,schemas,project,&context.after.sources,yyjson_doc_get_root(context.epd_facts.doc),revision_id,now,&epd_capture,e);
    if(st==BC_OK)st=bc_epd_source_capture_link(s,project,&next_ref,yyjson_doc_get_root(epd_capture.doc),e);
    if (st == BC_OK)
        st = bc_api_scenario_summary_store(s, schemas, project, next, e);
    if (st == BC_OK)
        st = bc_api_scenario_subjects_index(s, project, next, &context.proposed_graph, &context.parent_graph,
                                            e);
    if (st == BC_OK)
        st = unexpired(s, project, id, e);
    BcSlot scenario_head = {"base", "scenario", text(v, "scenario_id")};
    if (st == BC_OK)
        st = bc_store_head_cas(s, project, &scenario_head, &parent_ref, &next_ref, e);
    yyjson_mut_doc *receipt_doc = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *receipt_value = receipt_doc ? yyjson_mut_obj(receipt_doc) : NULL;
    if (receipt_doc)
        yyjson_mut_doc_set_root(receipt_doc, receipt_value);
    yyjson_mut_val *preview_pin = receipt_doc ? yyjson_mut_obj(receipt_doc) : NULL;
    if (st == BC_OK &&
        (!preview_pin || !bc_api_copy_member(receipt_doc, preview_pin, "id", v) ||
         !bc_api_put_string(receipt_doc, preview_pin, "content_hash", text(v, "preview_hash")) ||
         !receipt_value || !bc_api_put_string(receipt_doc, receipt_value, "id", receipt_id) ||
         !bc_api_copy_member(receipt_doc, receipt_value, "workspace_id", v) ||
         !bc_api_copy_member(receipt_doc, receipt_value, "project_id", v) ||
         !yyjson_mut_obj_add_bool(receipt_doc, receipt_value, "immutable", true) ||
         !bc_api_copy_member(receipt_doc, receipt_value, "scenario_id", v) ||
         !yyjson_mut_obj_add_val(receipt_doc, receipt_value, "preview_ref", preview_pin) ||
         !yyjson_mut_obj_add_val(receipt_doc, receipt_value, "project_revision_ref",
                                 yyjson_val_mut_copy(receipt_doc, get(v, "expected_project_revision_ref"))) ||
         !yyjson_mut_obj_add_val(receipt_doc, receipt_value, "scenario_revision",
                                 yyjson_val_mut_copy(receipt_doc, next)) ||
         !bc_api_copy_member(receipt_doc, receipt_value, "reason", body) ||
         !bc_api_put_string(receipt_doc, receipt_value, "committed_by", s->subject) ||
         !bc_api_put_string(receipt_doc, receipt_value, "committed_at", now)))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    BcJson receipt = {0};
    if (st == BC_OK)
        st = freeze(receipt_doc, &receipt, e);
    char receipt_hash[65];
    if (st == BC_OK)
        st = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(receipt.doc), "content_hash",
                              receipt_hash, e);
    if (st == BC_OK && !bc_api_put_string(receipt_doc, receipt_value, "content_hash", receipt_hash))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    if (st == BC_OK) {
        bc_json_free(&receipt);
        st = freeze(receipt_doc, &receipt, e);
    }
    yyjson_val *receipt_root = yyjson_doc_get_root(receipt.doc);
    BcRecordRef receipt_ref = record("quantity", "RebaseReceipt", receipt_root),
                preview_ref = record("quantity", "RebasePreview", v);
    if (st == BC_OK)
        st = bc_schema_validate_ex(schemas, "quantity", "RebaseReceipt", receipt_root,
                                   BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e);
    if (st == BC_OK)
        st = put_record(s, project, "quantity", "RebaseReceipt", receipt_root, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, &receipt_ref, "scenario", &next_ref, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, &receipt_ref, "preview", &preview_ref, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "INSERT INTO "
            "carbon.quantity_rebase_receipts(workspace_id,project_id,rebase_id,receipt_id,receipt_hash) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5) RETURNING receipt_id",
            5, (const char *[]){s->workspace, project, id, receipt_id, receipt_hash}, &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = bc_api_generated_response_for(schemas, "quantity", "RebaseReceipt", &receipt, 201, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "commitQuantityProvenanceRebase", id, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "WITH a AS(INSERT INTO "
            "carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,operation,target_id,content_"
            "hash) VALUES($1::uuid,$2::uuid,$6,$7,'quantity.rebase',$3,$4)) INSERT INTO "
            "carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
            "VALUES($1::uuid,$2::uuid,'quantity.rebased',$3::uuid,convert_to($5::text,'UTF8')) RETURNING "
            "sequence",
            7,
            (const char *[]){s->workspace, project, id, receipt_hash, out->body.data, s->issuer, s->subject},
            &r, e);
    PQclear(r);
    if (st == BC_OK) {
        snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        snprintf(out->location, sizeof(out->location),
                 "/api/v1/extensions/quantity-imports/0.2.0/rebase-commits/%s", receipt_id);
    }
    yyjson_mut_doc_free(request_doc);
    yyjson_mut_doc_free(receipt_doc);
    bc_json_free(&request);
    bc_json_free(&preview);
    bc_json_free(&fresh);
    bc_json_free(&revision);
    bc_json_free(&receipt);
    bc_json_free(&epd_capture);bc_json_free(&old_epd_capture);
    context_free(&context);
    return st;
}

static yyjson_mut_val *resource_value(yyjson_mut_doc *d, BcStore *s, const char *project, PGresult *rows,
                                      int row) {
    yyjson_mut_val *v = yyjson_mut_obj(d), *preview = yyjson_mut_obj(d),
                   *receipt = PQgetisnull(rows, row, 5) ? yyjson_mut_null(d) : yyjson_mut_obj(d);
    const char *state = !PQgetisnull(rows, row, 5)                  ? "committed"
                        : !strcmp(PQgetvalue(rows, row, 7), "t")    ? "expired"
                        : !strcmp(PQgetvalue(rows, row, 8), "true") ? "ready"
                                                                    : "blocked";
    bool ok = v && preview && receipt && bc_api_put_string(d, v, "id", PQgetvalue(rows, row, 0)) &&
              bc_api_put_string(d, v, "workspace_id", s->workspace) &&
              bc_api_put_string(d, v, "project_id", project) &&
              bc_api_put_string(d, v, "scenario_id", PQgetvalue(rows, row, 1)) &&
              bc_api_put_string(d, preview, "id", PQgetvalue(rows, row, 0)) &&
              bc_api_put_string(d, preview, "content_hash", PQgetvalue(rows, row, 2)) &&
              yyjson_mut_obj_add_val(d, v, "preview_ref", preview) &&
              bc_api_put_string(d, v, "request_hash", PQgetvalue(rows, row, 3)) &&
              bc_api_put_string(d, v, "created_at", PQgetvalue(rows, row, 4)) &&
              bc_api_put_string(d, v, "state", state);
    if (ok && !PQgetisnull(rows, row, 5))
        ok = bc_api_put_string(d, receipt, "id", PQgetvalue(rows, row, 5)) &&
             bc_api_put_string(d, receipt, "content_hash", PQgetvalue(rows, row, 6));
    return ok && yyjson_mut_obj_add_val(d, v, "receipt_ref", receipt) ? v : NULL;
}
static const char metadata_columns[] =
    "q.id::text,q.scenario_id::text,q.preview_hash,q.request_hash,to_char(q.created_at AT TIME ZONE "
    "'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'),"
    "c.receipt_id::text,c.receipt_hash,q.expires_at<=clock_timestamp(),q.committable::text ";
static const char metadata_from[] =
    "FROM carbon.quantity_rebases q JOIN carbon.records p "
    "ON(p.workspace_id,p.project_id,p.namespace,p.kind,p.id,p.content_hash)="
    "(q.workspace_id,q.project_id,'quantity','RebasePreview',q.id,q.preview_hash) LEFT JOIN "
    "carbon.quantity_rebase_receipts c "
    "ON(c.workspace_id,c.project_id,c.rebase_id)=(q.workspace_id,q.project_id,q.id) ";
BcStatus bc_api_rebase_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                            const BcApiRequest *req, const char *kind, const char *id, BcApiResponse *out,
                            BcError *e) {
    (void)req;
    bool resource = !strcmp(kind, "RebaseResource");
    const char *stored_kind = resource ? "RebasePreview" : kind;
    BcJson j = {0};
    char project[37];
    BcStatus st = bc_api_record_lookup(s, "quantity", stored_kind, id, &j, project, e);
    if (st == BC_OK)
        st = access_record(cfg, s, project, stored_kind, yyjson_doc_get_root(j.doc), e);
    PGresult *rows = NULL;
    yyjson_mut_doc *d = NULL;
    BcJson answer = {0};
    if (st == BC_OK && resource) {
        char sql[1800];
        int n =
            snprintf(sql, sizeof(sql),
                     "SELECT %s %s WHERE q.workspace_id=$1::uuid AND q.project_id=$2::uuid AND q.id=$3::uuid",
                     metadata_columns, metadata_from);
        if (n < 0 || (size_t)n >= sizeof(sql))
            st = failure(e, BC_INTERNAL_ERROR, "REBASE_QUERY_LIMIT");
        if (st == BC_OK)
            st = bc_api_db_query(s, sql, 3, (const char *[]){s->workspace, project, id}, &rows, e);
        if (st == BC_OK && PQntuples(rows) != 1)
            st = failure(e, BC_INVALID_INPUT, "REBASE_NOT_FOUND");
        if (st == BC_OK) {
            d = yyjson_mut_doc_new(NULL);
            yyjson_mut_val *v = d ? resource_value(d, s, project, rows, 0) : NULL;
            if (d)
                yyjson_mut_doc_set_root(d, v);
            st = v ? freeze(d, &answer, e) : failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
        }
    }
    if (st == BC_OK)
        st = !strcmp(kind, "RebaseReceipt")
                 ? bc_api_generated_response_for(schemas, "quantity", kind, &j, 200, out, e)
                 : bc_api_json_response_for(schemas, "quantity", kind, resource ? &answer : &j, 200, out, e);
    if (st == BC_OK && resource) {
        char hash[65];
        st = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(answer.doc), NULL, hash, e);
        if (st == BC_OK)
            snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
    }
    if (st == BC_OK)
        snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    yyjson_mut_doc_free(d);
    PQclear(rows);
    bc_json_free(&answer);
    bc_json_free(&j);
    return st;
}
static const char *query_value(const BcApiRequest *req, const char *key) {
    for (size_t i = 0; i < req->query_count; i++)
        if (!strcmp(req->queries[i].name, key))
            return req->queries[i].value;
    return NULL;
}
BcStatus bc_api_rebases(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                        const BcApiRequest *req, const char *project, BcApiResponse *out, BcError *e) {
    (void)cfg;
    const char *scenario = query_value(req, "scenario_id");
    if (req->limit > 200 || (scenario && !bc_api_identifier(scenario)))
        return failure(e, BC_INVALID_INPUT, "REBASE_PAGE_FILTER");
    BcJson current = {0};
    BcStatus st = bc_api_get_project(s, project, &current, e);
    bc_json_free(&current);
    char sql[6500];
    int count = snprintf(
        sql, sizeof(sql),
        "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$3 AND actor_sub=$4 AND active FOR "
        "SHARE) "
        "SELECT %s %s WHERE q.workspace_id=$1::uuid AND q.project_id=$2::uuid AND ($5::uuid IS NULL OR "
        "q.scenario_id=$5::uuid) "
        "AND EXISTS(SELECT 1 FROM carbon.quantity_rebase_sources f "
        "WHERE(f.workspace_id,f.project_id,f.rebase_id)=(q.workspace_id,q.project_id,q.id)) "
        "AND NOT EXISTS(SELECT 1 FROM carbon.quantity_rebase_sources f LEFT JOIN carbon.artifacts a ON "
        "(a.workspace_id,a.project_id,a.id,a.sha256,a.byte_length)=(f.workspace_id,f.project_id,f.artifact_"
        "id,f.sha256,f.byte_length) "
        "WHERE(f.workspace_id,f.project_id,f.rebase_id)=(q.workspace_id,q.project_id,q.id) AND(a.id IS NULL "
        "OR NOT(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE "
        "g.artifact_id=a.id)))) "
        "ORDER BY q.created_at DESC,q.id DESC LIMIT 10001",
        metadata_columns, metadata_from);
    if (count < 0 || (size_t)count >= sizeof(sql))
        return failure(e, BC_INTERNAL_ERROR, "REBASE_QUERY_LIMIT");
    PGresult *rows = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s, sql, 5, (const char *[]){s->workspace, project, s->issuer, s->subject, scenario}, &rows, e);
    size_t n = st == BC_OK ? (size_t)PQntuples(rows) : 0;
    if (n > 10000)
        st = failure(e, BC_RESOURCE_LIMIT, "REBASE_DISCOVERY_LIMIT");
    yyjson_mut_doc *d = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *all = d ? yyjson_mut_arr(d) : NULL, *token_root = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, token_root);
    if (st == BC_OK && (!all || !token_root))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    for (size_t i = 0; st == BC_OK && i < n; i++) {
        yyjson_mut_val *v = resource_value(d, s, project, rows, (int)i);
        if (!v || !yyjson_mut_arr_append(all, v))
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    }
    if (st == BC_OK && (!bc_api_put_string(d, token_root, "workspace", s->workspace) ||
                        !bc_api_put_string(d, token_root, "project", project) ||
                        !bc_api_put_string(d, token_root, "issuer", s->issuer) ||
                        !bc_api_put_string(d, token_root, "subject", s->subject) ||
                        !bc_api_put_string(d, token_root, "scenario", scenario ? scenario : "") ||
                        !yyjson_mut_obj_add_val(d, token_root, "items", all)))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    BcJson token_doc = {0};
    char token[65];
    if (st == BC_OK)
        st = freeze(d, &token_doc, e);
    if (st == BC_OK)
        st = bc_quantity_hash(&bc_system_allocator, yyjson_doc_get_root(token_doc.doc), NULL, token, e);
    size_t offset = 0;
    if (st == BC_OK && req->cursor) {
        const char *cursor = req->cursor;
        size_t length = strlen(cursor);
        if (length < 71 || length > 75 || strncmp(cursor, "qir1_", 5) || cursor[69] != '_' ||
            memcmp(cursor + 5, token, 64))
            st = failure(e, BC_CONFLICT, "REBASE_LIST_SNAPSHOT_CHANGED");
        else {
            const char *p = cursor + 70;
            for (; *p && st == BC_OK; p++) {
                if (*p < '0' || *p > '9' || offset > 10000)
                    st = failure(e, BC_INVALID_INPUT, "REBASE_CURSOR_INVALID");
                else
                    offset = offset * 10 + (size_t)(*p - '0');
            }
            if (!offset || offset >= n)
                st = failure(e, BC_INVALID_INPUT, "REBASE_CURSOR_INVALID");
        }
    }
    size_t limit = req->limit ? req->limit : 50, included = n > offset ? n - offset : 0;
    if (included > limit)
        included = limit;
    yyjson_mut_doc *page = st == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = page ? yyjson_mut_obj(page) : NULL, *items = page ? yyjson_mut_arr(page) : NULL;
    if (page)
        yyjson_mut_doc_set_root(page, root);
    if (st == BC_OK && (!root || !items))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    yyjson_val *values = get(yyjson_doc_get_root(token_doc.doc), "items");
    for (size_t i = 0; st == BC_OK && i < included; i++)
        if (!yyjson_mut_arr_append(items, yyjson_val_mut_copy(page, yyjson_arr_get(values, offset + i))))
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    if (st == BC_OK && (!yyjson_mut_obj_add_val(page, root, "items", items) ||
                        !bc_api_put_string(page, root, "list_snapshot_token", token)))
        st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    if (st == BC_OK) {
        if (offset + included < n) {
            char cursor[96];
            int cursor_length = snprintf(cursor, sizeof(cursor), "qir1_%s_%zu", token, offset + included);
            if (cursor_length < 0 || (size_t)cursor_length >= sizeof(cursor))
                st = failure(e, BC_INTERNAL_ERROR, "REBASE_CURSOR_ENCODING");
            if (st == BC_OK && !bc_api_put_string(page, root, "next_cursor", cursor))
                st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
        } else if (!yyjson_mut_obj_add_null(page, root, "next_cursor"))
            st = failure(e, BC_OUT_OF_MEMORY, "REBASE_MEMORY");
    }
    if (st == BC_OK)
        st = bc_api_mut_response_for(schemas, "quantity", "RebasePage", page, 200, out, e);
    if (st == BC_OK) {
        snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        snprintf(out->etag, sizeof(out->etag), "\"%s\"", token);
    }
    yyjson_mut_doc_free(d);
    yyjson_mut_doc_free(page);
    bc_json_free(&token_doc);
    PQclear(rows);
    return st;
}
