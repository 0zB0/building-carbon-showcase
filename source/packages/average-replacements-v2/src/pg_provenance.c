#include "pg_internal.h"

/* The immutable index/source edges were published only after actual native
 * admission. Missing/ambiguous ancestry is unknown, never a negative capability
 * witness. The caller then verifies frozen bytes through its normal fallback. */
BcStatus v2pg_proven_legacy(V2Pg *p, const BcRecordRef *snapshot, yyjson_val *index, bool *legacy) {
    *legacy = false;
    BcRecordRef base = *snapshot;
    char base_id[37], base_hash[65];
    BcJson base_document = {0};
    yyjson_val *base_index = index;
    PGresult *rows = NULL;
    BcStatus status = BC_OK;
    if (!strcmp(snapshot->namespace_name, "whole_life") &&
        !strcmp(snapshot->kind, "ExtendedCalculationSnapshotIndex")) {
        status = v2pg_query(
            p,
            "SELECT b.snapshot_id::text,b.index_hash,b.input_hash,b.result_hash FROM "
            "carbon.whole_life_inputs i "
            "JOIN carbon.calculation_snapshots b ON(b.workspace_id,b.project_id,b.snapshot_id,b.result_hash)="
            "(i.workspace_id,i.project_id,i.base_snapshot_id,i.base_result_hash) WHERE "
            "i.workspace_id=$1::uuid "
            "AND i.project_id=$2::uuid AND i.input_hash=$3 AND i.scenario_revision_id=$4::uuid AND "
            "i.scenario_hash=$5 "
            "AND i.purpose='calculation_input' AND b.namespace='base' LIMIT 2",
            5,
            (const char *[]){p->workspace, p->project, as(af(index, "input_hash")),
                             as(af(af(index, "scenario_revision"), "id")),
                             as(af(af(index, "scenario_revision"), "content_hash"))},
            &rows);
        if (status == BC_OK && PQntuples(rows) != 1) {
            PQclear(rows);
            return BC_OK;
        }
        if (status == BC_OK) {
            (void)snprintf(base_id, sizeof(base_id), "%s", PQgetvalue(rows, 0, 0));
            (void)snprintf(base_hash, sizeof(base_hash), "%s", PQgetvalue(rows, 0, 1));
            base = (BcRecordRef){"base", "CalculationSnapshotIndex", base_id, base_hash, "record"};
            status = v2pg_get(p, &base, &base_document);
            base_index = yyjson_doc_get_root(base_document.doc);
            if (status == BC_OK && (!ai(af(base_index, "input_hash"), PQgetvalue(rows, 0, 2)) ||
                                    !ai(af(base_index, "result_hash"), PQgetvalue(rows, 0, 3))))
                status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_PROFILE_PROVENANCE");
        }
        PQclear(rows);
        rows = NULL;
    } else if (strcmp(snapshot->namespace_name, "base") || strcmp(snapshot->kind, "CalculationSnapshotIndex"))
        return BC_OK;
    yyjson_val *scenario = af(base_index, "scenario_revision");
    if (status == BC_OK &&
        (!yyjson_is_str(af(scenario, "id")) || !yyjson_is_str(af(scenario, "content_hash")))) {
        bc_json_free(&base_document);
        return BC_OK;
    }
    if (status == BC_OK)
        status = v2pg_query(
            p,
            "SELECT DISTINCT r.id::text,r.content_hash,CASE WHEN octet_length(r.raw_bytes)<=4194304 THEN "
            "r.raw_bytes ELSE NULL END "
            "FROM carbon.record_edges si JOIN carbon.record_edges sp "
            "ON(sp.workspace_id,sp.project_id,sp.source_namespace,sp.source_kind,sp.source_id,sp.source_hash)"
            "="
            "(si.workspace_id,si.project_id,si.target_namespace,si.target_kind,si.target_id,si.target_hash) "
            "JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
            "(sp.workspace_id,sp.project_id,sp.target_namespace,sp.target_kind,sp.target_id,sp.target_hash) "
            "WHERE si.workspace_id=$1::uuid AND si.project_id=$2::uuid AND si.source_namespace='base' "
            "AND si.source_kind='CalculationSnapshotIndex' AND si.source_id=$3::uuid AND si.source_hash=$4 "
            "AND si.relation='input_scenario' AND si.target_namespace='base' AND "
            "si.target_kind='ScenarioRevision' "
            "AND si.target_id=$5::uuid AND si.target_hash=$6 AND sp.target_namespace='base' "
            "AND sp.target_kind='MethodologyProfileRevision' LIMIT 65",
            6,
            (const char *[]){p->workspace, p->project, base.id, base.hash, as(af(scenario, "id")),
                             as(af(scenario, "content_hash"))},
            &rows);
    if (status == BC_OK && PQntuples(rows) > 0 && PQntuples(rows) < 65)
        *legacy = true;
    for (int i = 0; status == BC_OK && *legacy && i < PQntuples(rows); ++i) {
        if (PQgetisnull(rows, i, 2)) {
            *legacy = false;
            break;
        }
        BcJson profile = {0};
        status = v2pg_record_bytes(p, (size_t)PQgetlength(rows, i, 2));
        if (status == BC_OK)
            status = bc_json_parse(p->allocator, PQgetvalue(rows, i, 2), (size_t)PQgetlength(rows, i, 2),
                                   NULL, &profile, p->error);
        yyjson_val *value = yyjson_doc_get_root(profile.doc);
        if (status == BC_OK)
            status = bc_schema_validate(p->schemas, "base", "MethodologyProfileRevision", value, p->error);
        char hash[65];
        if (status == BC_OK)
            status = bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, value, "record", hash, p->error);
        if (status == BC_OK &&
            (strcmp(hash, PQgetvalue(rows, i, 1)) || !ai(af(value, "content_hash"), hash) ||
             !ai(af(value, "id"), PQgetvalue(rows, i, 0)) || !ai(af(value, "workspace_id"), p->workspace)))
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_PROFILE_PROVENANCE");
        yyjson_arr_iter it = yyjson_arr_iter_with(af(value, "rules"));
        yyjson_val *rule;
        while (status == BC_OK && (rule = yyjson_arr_iter_next(&it))) {
            status = v2pg_step(p);
            if ((ai(af(rule, "strategy_id"), BC_AVERAGE_V2_COUNT) ||
                 ai(af(rule, "strategy_id"), BC_AVERAGE_V2_SCHEDULE)) &&
                !ai(af(rule, "strategy_revision"), "1"))
                *legacy = false;
        }
        bc_json_free(&profile);
    }
    PQclear(rows);
    bc_json_free(&base_document);
    return status;
}
