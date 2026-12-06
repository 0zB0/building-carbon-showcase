#define _POSIX_C_SOURCE 200809L
#include "recommendations.h"
#include "bc/calculation_jobs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static BcStatus exact_snapshot(BcStore *s, const char *project, yyjson_val *pin, BcError *e) {
    char scope[37];
    BcStatus st = bc_calculation_snapshot_access(s, text(pin, "snapshot_id"), scope, e);
    if (st == BC_OK && strcmp(scope, project))
        st = bc_api_error(e, BC_INVALID_INPUT, "RECOMMENDATION_SNAPSHOT_SCOPE_MISMATCH");
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
            "SELECT 1 FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
            "AND snapshot_id=$3::uuid AND result_hash=$4 AND input_hash=$5 AND scenario_revision_id=$6::uuid "
            "AND scenario_hash=$7 AND namespace='base'",
            7, (const char *[]){s->workspace, project, text(pin, "snapshot_id"), text(pin, "result_hash"),
                                 text(pin, "input_hash"), text(get(pin, "scenario_revision"), "id"),
                                 text(get(pin, "scenario_revision"), "content_hash")}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_SNAPSHOT_PIN_MISMATCH");
    PQclear(r);
    return st;
}
static BcStatus add_scenario(BcStore *s, BcSchemaRegistry *schemas, const char *project, const char *id,
                              const char *hash, BcDomainGraph *graph, BcError *e) {
    BcJson scenario = {0}, project_record = {0};
    char scope[37];
    BcStatus st = bc_api_record_lookup(s, "base", "ScenarioRevision", id, &scenario, scope, e);
    yyjson_val *v = yyjson_doc_get_root(scenario.doc);
    if (st == BC_OK && (strcmp(scope, project) || (hash && strcmp(text(v, "content_hash"), hash))))
        st = bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_SCENARIO_PIN_MISMATCH");
    BcRecordRef ref = {"base", "ScenarioRevision", id, text(v, "content_hash"), "record"};
    if (st == BC_OK)
        st = bc_api_scenario_record_access(s, project, &ref, e);
    if (st == BC_OK && graph) {
        yyjson_val *p = get(v, "base_project_revision");
        st = bc_api_record_lookup(s, "base", "Project", text(p, "id"), &project_record, scope, e);
        if (st == BC_OK && (strcmp(scope, project) ||
                            strcmp(text(yyjson_doc_get_root(project_record.doc), "content_hash"), text(p, "content_hash"))))
            st = bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_PROJECT_PIN_MISMATCH");
        BcDomainGraph history = {0};
        if (st == BC_OK)
            st = bc_domain_graph_load_revision(s, schemas, project, yyjson_doc_get_root(project_record.doc),
                                                &ref, &history, e);
        for (size_t i = 0; st == BC_OK && i < history.count; i++) {
            BcDomainEntry *entry = &history.entries[i];
            if (!strcmp(entry->kind, "ReviewDecision"))
                continue;
            bool existing = bc_domain_graph_find(graph, entry->namespace_name, entry->kind, text(entry->value, "id")) != NULL;
            st = bc_domain_graph_add(graph, entry->namespace_name, entry->kind, entry->value, false, entry->library, e);
            if (st == BC_OK && !existing && entry->owned.doc) {
                graph->entries[graph->count - 1].owned = entry->owned;
                entry->owned = (BcJson){0};
            }
        }
        bc_domain_graph_free(&history);
    }
    bc_json_free(&scenario);
    bc_json_free(&project_record);
    return st;
}
BcStatus bc_api_recommendation_resource_sources(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                                yyjson_val *payload, BcDomainGraph *graph, BcError *e) {
    BcStatus st = BC_OK;
    yyjson_arr_iter rows = yyjson_arr_iter_with(payload);
    yyjson_val *row;
    while (st == BC_OK && (row = yyjson_arr_iter_next(&rows))) {
        const char *sides[] = {"baseline_snapshot", "alternative_snapshot"};
        for (size_t side = 0; st == BC_OK && side < 2; side++) {
            yyjson_val *pin = get(row, sides[side]), *scenario = get(pin, "scenario_revision");
            st = exact_snapshot(s, project, pin, e);
            if (st == BC_OK)
                st = add_scenario(s, schemas, project, text(scenario, "id"), text(scenario, "content_hash"), graph, e);
        }
        yyjson_arr_iter candidates = yyjson_arr_iter_with(get(get(row, "search_scope"), "candidate_scenario_revision_ids"));
        yyjson_val *id;
        while (st == BC_OK && (id = yyjson_arr_iter_next(&candidates)))
            st = add_scenario(s, schemas, project, yyjson_get_str(id), NULL, graph, e);
        candidates = yyjson_arr_iter_with(get(get(row, "sensitivity"), "cases"));
        while (st == BC_OK && (id = yyjson_arr_iter_next(&candidates))) {
            yyjson_val *pin = get(id, "scenario_revision");
            st = add_scenario(s, schemas, project, text(pin, "id"), text(pin, "content_hash"), graph, e);
        }
    }
    return st;
}
static BcStatus snapshot_open(const BcApiConfig *cfg, BcStore *s, const char *project, yyjson_val *pin,
                               BcJson *out, BcError *e) {
    BcStatus st = exact_snapshot(s, project, pin, e);
    int fd = -1;
    uint64_t length = 0;
    char scope[37], hash[65];
    if (st == BC_OK)
        st = bc_calculation_snapshot_open(s, cfg->artifacts, text(pin, "snapshot_id"), &fd, &length, hash, scope, e);
    if (st == BC_OK && (!length || length > BC_CALCULATION_PRIVATE_CANONICAL_BYTES ||
                        strcmp(scope, project) || strcmp(hash, text(pin, "result_hash"))))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "RECOMMENDATION_SNAPSHOT_INTEGRITY");
    void *mapped = MAP_FAILED;
    if (st == BC_OK) {
        mapped = mmap(NULL, (size_t)length, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "RECOMMENDATION_SNAPSHOT_READ");
    }
    if (st == BC_OK)
        st = bc_calculation_private_parse(&bc_system_allocator, mapped, (size_t)length, out, e);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)length);
    if (fd >= 0)
        (void)close(fd);
    return st;
}
BcStatus bc_api_recommendation_links(BcStore *s, const char *project, yyjson_val *payload, BcError *e) {
    BcStatus st = BC_OK;
    yyjson_arr_iter it = yyjson_arr_iter_with(payload); yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        BcRecordRef from = {"base", "RecommendationRevision", text(v, "id"), text(v, "content_hash"), "record"};
        const char *sides[] = {"baseline_snapshot", "alternative_snapshot"};
        for (size_t side = 0; st == BC_OK && side < 2; side++) {
            yyjson_val *pin = get(v, sides[side]);
            st = exact_snapshot(s, project, pin, e);
            PGresult *r = NULL;
            if (st == BC_OK)
                st = bc_api_db_query(s,
                    "SELECT content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                    "AND namespace='base' AND kind='CalculationSnapshotIndex' AND id=$3::uuid",
                    3, (const char *[]){s->workspace, project, text(pin, "snapshot_id")}, &r, e);
            if (st == BC_OK && PQntuples(r) != 1)
                st = bc_api_error(e, BC_STORAGE_FAILURE, "RECOMMENDATION_SNAPSHOT_INDEX_INTEGRITY");
            if (st == BC_OK) {
                BcRecordRef to = {"base", "CalculationSnapshotIndex", text(pin, "snapshot_id"), PQgetvalue(r, 0, 0), "record"};
                st = bc_store_link(s, project, &from, sides[side], &to, e);
            }
            PQclear(r);
        }
        yyjson_arr_iter reviews = yyjson_arr_iter_with(get(get(v, "decision"), "review_decision_ids"));
        yyjson_val *review;
        while (st == BC_OK && (review = yyjson_arr_iter_next(&reviews))) {
            PGresult *r = NULL;
            st = bc_api_db_query(s,
                "SELECT content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                "AND namespace='base' AND kind='ReviewDecision' AND id=$3::uuid",
                3, (const char *[]){s->workspace, project, yyjson_get_str(review)}, &r, e);
            if (st == BC_OK && PQntuples(r) != 1)
                st = bc_api_error(e, BC_STORAGE_FAILURE, "RECOMMENDATION_REVIEW_INDEX_INTEGRITY");
            if (st == BC_OK) {
                BcRecordRef to = {"base", "ReviewDecision", yyjson_get_str(review), PQgetvalue(r, 0, 0), "record"};
                st = bc_store_link(s, project, &from, "decision_review", &to, e);
            }
            PQclear(r);
        }
    }
    return st;
}
static BcStatus current_reviews(BcStore *s, const char *project, yyjson_val *snapshot, BcError *e) {
    yyjson_arr_iter it = yyjson_arr_iter_with(get(get(snapshot, "input_bundle"), "review_decisions"));
    yyjson_val *v;
    BcStatus st = BC_OK;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        if (strcmp(text(v, "decision"), "accepted"))
            return bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_CURRENT_REVIEW_REQUIRED");
        char hash[65];
        st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, v, "record", hash, e);
        const char *subject = text(v, "subject_type");
        const char *kind = !strcmp(subject, "evidence_anchor") ? "Evidence"
                           : !strcmp(subject, "quantity_observation") ? "QuantityObservation"
                           : !strcmp(subject, "impact_observation") ? "ImpactObservation"
                           : !strcmp(subject, "mapping_decision") ? "MappingDecision" : "MethodologyProfileRevision";
        char slot[100];
        (void)snprintf(slot, sizeof(slot), "review.%s", kind);
        PGresult *r = NULL;
        if (st == BC_OK)
            st = bc_api_db_query(s,
                "SELECT 1 FROM carbon.heads h WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                "AND namespace='base' AND slot_kind=$3 AND slot_id=$4::uuid AND record_kind='ReviewDecision' "
                "AND record_id=$5::uuid AND content_hash=$6 FOR SHARE",
                6, (const char *[]){s->workspace, project, slot, text(v, "subject_id"), text(v, "id"), hash}, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_CURRENT_REVIEW_REQUIRED");
        PQclear(r);
    }
    return st;
}
void bc_api_recommendation_free(BcStoredRecommendation *v) {
    if (v) {
        bc_json_free(&v->baseline);
        bc_json_free(&v->alternative);
        bc_json_free(&v->accepted_resource);
        memset(v, 0, sizeof(*v));
    }
}
BcStatus bc_api_recommendation_load(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                    const char *project, yyjson_val *request, BcDomainGraph *graph,
                                    BcStoredRecommendation *out, BcError *e) {
    memset(out, 0, sizeof(*out));
    yyjson_val *pin = get(request, "source_recommendation_revision");
    if (!pin)
        return BC_OK;
    const BcDomainEntry *resource = NULL;
    for (size_t i = 0; i < graph->count; i++) {
        const BcDomainEntry *entry = &graph->entries[i];
        if (!strcmp(entry->kind, "RevisionedResource") &&
            !strcmp(text(entry->value, "resource_type"), "recommendation_revisions")) {
            PGresult *r = NULL;
            BcStatus st = bc_api_db_query(s,
                "SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
                "namespace='base' AND slot_kind='resource.recommendation_revisions' AND slot_id=$2::uuid "
                "AND record_id=$3::uuid AND content_hash=$4 FOR UPDATE",
                4, (const char *[]){s->workspace, project, text(entry->value, "id"), entry->hash}, &r, e);
            bool active = st == BC_OK && PQntuples(r) == 1;
            PQclear(r);
            if (st != BC_OK)
                return st;
            if (active)
                resource = entry;
        }
    }
    if (!resource)
        return bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_NOT_CURRENT");
    yyjson_val *selected = NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(resource->value, "payload"));
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (!strcmp(text(v, "id"), text(pin, "id")) && !strcmp(text(v, "content_hash"), text(pin, "content_hash"))) {
            if (selected)
                return bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_SOURCE_AMBIGUOUS");
            selected = v;
        }
    if (!selected)
        return bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_NOT_CURRENT");
    BcStatus st = bc_schema_validate(schemas, "base", "RecommendationRevision", selected, e);
    if (st == BC_OK)
        st = snapshot_open(cfg, s, project, get(selected, "baseline_snapshot"), &out->baseline, e);
    if (st == BC_OK)
        st = snapshot_open(cfg, s, project, get(selected, "alternative_snapshot"), &out->alternative, e);
    if (st == BC_OK)
        st = current_reviews(s, project, yyjson_doc_get_root(out->baseline.doc), e);
    if (st == BC_OK)
        st = current_reviews(s, project, yyjson_doc_get_root(out->alternative.doc), e);
    if (st == BC_OK)
        st = bc_api_new_id(out->accepted_id, e);
    if (st == BC_OK) {
        out->resource = resource->value;
        out->context = (BcRecommendationAcceptanceContext){selected, yyjson_doc_get_root(out->baseline.doc),
                                                           yyjson_doc_get_root(out->alternative.doc), out->accepted_id};
    }
    if (st != BC_OK)
        bc_api_recommendation_free(out);
    return st;
}
BcStatus bc_api_recommendation_publish(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                       BcJson *current, BcDomainGraph *graph, BcStoredRecommendation *loaded,
                                       yyjson_val *accepted, const BcRecordRef *scenario, BcError *e) {
    if (!accepted)
        return BC_OK;
    /* Resource input is borrowed from the graph, so build its new revision. */
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    if (!d)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RECOMMENDATION_MEMORY");
    yyjson_mut_val *root = yyjson_val_mut_copy(d, loaded->resource), *rows = yyjson_mut_arr(d), *previous = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, root);
    char id[37], hash[65];
    BcStatus st = bc_api_new_id(id, e);
    BcStringView raw_version = bc_json_number(get(loaded->resource, "version"));
    char version[24];
    uint64_t next = 0;
    if (st == BC_OK && (!raw_version.data || raw_version.len >= sizeof(version)))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "RECOMMENDATION_RESOURCE_VERSION_LIMIT");
    if (st == BC_OK) {
        memcpy(version, raw_version.data, raw_version.len);
        version[raw_version.len] = 0;
        unsigned long long n = strtoull(version, NULL, 10);
        if (n >= 9007199254740991ULL)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "RECOMMENDATION_RESOURCE_VERSION_LIMIT");
        next = (uint64_t)n + 1;
    }
    bool replaced = false, ok = root && rows && previous;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(loaded->resource, "payload"));
    yyjson_val *row;
    while ((row = yyjson_arr_iter_next(&it))) {
        bool chosen = !strcmp(text(row, "id"), text(loaded->context.revision, "id"));
        if (!strcmp(text(row, "recommendation_id"), text(accepted, "recommendation_id")) && !chosen)
            st = bc_api_error(e, BC_CONFLICT, "RECOMMENDATION_SOURCE_AMBIGUOUS");
        replaced |= chosen;
        ok = ok && yyjson_mut_arr_append(rows, yyjson_val_mut_copy(d, chosen ? accepted : row));
    }
    ok = ok && replaced && bc_api_put_string(d, previous, "id", text(loaded->resource, "id")) &&
         bc_api_put_string(d, previous, "content_hash", text(loaded->resource, "content_hash"));
    const char *keys[] = {"id", "created_at", "created_by", "version", "previous_revision", "payload", "content_hash"};
    for (size_t i = 0; root && i < sizeof(keys) / sizeof(keys[0]); i++)
        yyjson_mut_obj_remove_str(root, keys[i]);
    ok = ok && bc_api_put_string(d, root, "id", id) && bc_api_put_string(d, root, "created_at", text(accepted, "created_at")) &&
         bc_api_put_string(d, root, "created_by", s->subject) && yyjson_mut_obj_add_uint(d, root, "version", next) &&
         yyjson_mut_obj_add_val(d, root, "previous_revision", previous) && yyjson_mut_obj_add_val(d, root, "payload", rows);
    if (st == BC_OK)
        st = ok ? bc_api_seal(d, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "RECOMMENDATION_MEMORY");
    BcString raw = {0};
    if (st == BC_OK)
        st = bc_api_serialize(d, &raw, e);
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, &loaded->accepted_resource, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "RevisionedResource", yyjson_doc_get_root(loaded->accepted_resource.doc), e);
    BcRecordRef resource = {"base", "RevisionedResource", id, hash, "record"},
                recommendation = {"base", "RecommendationRevision", text(accepted, "id"), text(accepted, "content_hash"), "record"},
                source = {"base", "RecommendationRevision", text(loaded->context.revision, "id"), text(loaded->context.revision, "content_hash"), "record"},
                old = {"base", "RevisionedResource", text(loaded->resource, "id"), text(loaded->resource, "content_hash"), "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &resource, (BcStringView){raw.data, raw.len}, e);
    /* Acceptance has already finished numeric command assembly and indexing.
     * Resolve historical recommendation dependencies only for FK/provenance
     * publication; they cannot enter the evaluated source pool retroactively. */
    if (st == BC_OK)
        st = bc_api_recommendation_resource_sources(s, schemas, project,
                get(loaded->resource, "payload"), graph, e);
    if (st == BC_OK)
        st = bc_domain_payload_add(graph, "recommendation_revisions", get(yyjson_doc_get_root(loaded->accepted_resource.doc), "payload"), e);
    if (st == BC_OK)
        st = bc_domain_graph_publish(graph, &resource, e);
    if (st == BC_OK)
        st = bc_api_recommendation_links(s, project,
                get(yyjson_doc_get_root(loaded->accepted_resource.doc), "payload"), e);
    if (st == BC_OK)
        st = bc_store_link(s, project, &recommendation, "source_recommendation", &source, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, &recommendation, "created_scenario_revision", scenario, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, scenario, "source_recommendation", &source, e);
    BcSlot slot = {"base", "resource.recommendation_revisions", project};
    if (st == BC_OK)
        st = bc_store_head_cas(s, project, &slot, &old, &resource, e);
    if (st == BC_OK)
        st = bc_api_project_advance(s, schemas, project, current, e);
    bc_string_free(&raw);
    yyjson_mut_doc_free(d);
    return st;
}
