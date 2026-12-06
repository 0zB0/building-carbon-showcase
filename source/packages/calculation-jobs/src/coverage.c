#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *const kinds[] = {"cells", "excluded_scope_ids", "limitations"};
static bool valid_kind(const char *kind) {
    return kind && (!strcmp(kind, kinds[0]) || !strcmp(kind, kinds[1]) || !strcmp(kind, kinds[2]));
}
static bool stop(const BcWorkerConfig *c, atomic_bool *stopped) {
    return (c->stop && atomic_load(c->stop)) || (stopped && atomic_load(stopped));
}
BcStatus cj_coverage_stage(BcStore *s, const BcWorkerConfig *cfg, const BcClaimedJob *job,
                           yyjson_val *snapshot, atomic_bool *stopped, BcError *e) {
    BcStatus status = BC_OK;
    yyjson_val *coverage = yyjson_obj_get(snapshot, "coverage");
    for (size_t k = 0; k < 3 && status == BC_OK; k++) {
        yyjson_val *array = yyjson_obj_get(coverage, kinds[k]);
        if (!array && !strcmp(cj_text(snapshot, "engine_capability"), "whole_life_inputs_v0_3") &&
            !strcmp(kinds[k], "excluded_scope_ids"))
            continue;
        if (!yyjson_is_arr(array) || yyjson_arr_size(array) > 1000000)
            return cj_error(e, BC_RESOURCE_LIMIT, "CALCULATION_COVERAGE_ITEM_LIMIT");
        yyjson_arr_iter it = yyjson_arr_iter_with(array);
        yyjson_val *item;
        size_t index = 0;
        bool transaction = false;
        while (status == BC_OK && (item = yyjson_arr_iter_next(&it))) {
            if (stop(cfg, stopped)) {
                status = cj_error(e, BC_CANCELLED, "WORKER_STOPPED");
                break;
            }
            if (index % 128 == 0) {
                status = cj_actor_begin(s, job, e);
                if (status == BC_OK) {
                    transaction = true;
                    status = bc_store_job_fence(s, job, e);
                }
                if (status == BC_OK)
                    status = cj_sources_acl(s, job->project, job->id, e);
            }
            BcString bytes = {0};
            char hash[65], ordinal[32];
            if (status == BC_OK)
                status = cj_bytes(s->allocator, item, 4194304, &bytes, e);
            if (status == BC_OK)
                status = bc_sha256(bytes.data, bytes.len, hash, e);
            (void)snprintf(ordinal, sizeof(ordinal), "%zu", index);
            const char *p[] = {job->workspace, job->project, job->id,    cj_text(snapshot, "id"),
                               kinds[k],       ordinal,      bytes.data, hash};
            int lengths[] = {0, 0, 0, 0, 0, 0, (int)bytes.len, 0}, formats[] = {0, 0, 0, 0, 0, 0, 1, 0};
            PGresult *r = NULL;
            if (status == BC_OK)
                status = cj_sql(s,
                                "INSERT INTO "
                                "carbon.calculation_coverage_items(workspace_id,project_id,job_id,snapshot_"
                                "id,kind,ordinal,raw,raw_sha256) "
                                "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,$6::int,$7::bytea,$8) ON "
                                "CONFLICT DO NOTHING RETURNING ordinal",
                                8, p, lengths, formats, &r, e);
            bool inserted = status == BC_OK && PQntuples(r) == 1;
            PQclear(r);
            r = NULL;
            if (status == BC_OK && !inserted) {
                status =
                    cj_sql(s,
                           "SELECT 1 FROM carbon.calculation_coverage_items WHERE workspace_id=$1::uuid AND "
                           "project_id=$2::uuid AND job_id=$3::uuid AND snapshot_id=$4::uuid AND kind=$5 AND "
                           "ordinal=$6::int AND raw_sha256=$7",
                           7, (const char *[]){p[0], p[1], p[2], p[3], p[4], p[5], hash}, NULL, NULL, &r, e);
                if (status == BC_OK && PQntuples(r) != 1)
                    status = cj_error(e, BC_CONFLICT, "CALCULATION_COVERAGE_RETRY_CONFLICT");
                PQclear(r);
            }
            bc_string_free(&bytes);
            index++;
            if (status == BC_OK && index % 128 == 0) {
                status = bc_store_commit(s, e);
                transaction = false;
            }
        }
        if (transaction) {
            if (status == BC_OK)
                status = bc_store_commit(s, e);
            else
                bc_store_rollback(s);
        }
    }
    return status;
}
BcStatus cj_coverage_count(BcStore *s, const BcClaimedJob *job, yyjson_val *snapshot, BcError *e) {
    const char *p[] = {job->workspace, job->project, cj_text(snapshot, "id")};
    PGresult *r = NULL;
    BcStatus status =
        cj_sql(s,
               "SELECT (SELECT count(*) FROM carbon.calculation_lines WHERE workspace_id=$1::uuid AND "
               "project_id=$2::uuid AND snapshot_id=$3::uuid)::text,(SELECT count(*) FROM "
               "carbon.calculation_coverage_items WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
               "snapshot_id=$3::uuid AND kind='cells')::text,(SELECT count(*) FROM "
               "carbon.calculation_coverage_items WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
               "snapshot_id=$3::uuid AND kind='excluded_scope_ids')::text,(SELECT count(*) FROM "
               "carbon.calculation_coverage_items WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
               "snapshot_id=$3::uuid AND kind='limitations')::text",
               3, p, NULL, NULL, &r, e);
    size_t counts[] = {
        yyjson_arr_size(yyjson_obj_get(snapshot, "lines")),
        yyjson_arr_size(yyjson_obj_get(yyjson_obj_get(snapshot, "coverage"), "cells")),
        yyjson_arr_size(yyjson_obj_get(yyjson_obj_get(snapshot, "coverage"), "excluded_scope_ids")),
        yyjson_arr_size(yyjson_obj_get(yyjson_obj_get(snapshot, "coverage"), "limitations"))};
    for (int i = 0; status == BC_OK && i < 4; i++)
        if (strtoull(PQgetvalue(r, 0, i), NULL, 10) != (unsigned long long)counts[i])
            status = cj_error(e, BC_CONFLICT, "CALCULATION_STAGED_COUNT_MISMATCH");
    PQclear(r);
    return status;
}
static BcStatus binding(BcStore *s, const char *id, const char *hash, const char *kind, char out[65],
                        BcError *e) {
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    BcJson j = {0};
    BcString bytes = {0};
    bool ok = v && cj_string(d, v, "snapshot_id", id) && cj_string(d, v, "result_hash", hash) &&
              cj_string(d, v, "kind", kind);
    BcStatus status =
        ok ? cj_freeze(s->allocator, d, v, 4096, &j, e) : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status =
            bc_canonical_encode(s->allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(j.doc), NULL, &bytes, e);
    if (status == BC_OK)
        status = bc_sha256(bytes.data, bytes.len, out, e);
    bc_string_free(&bytes);
    bc_json_free(&j);
    yyjson_mut_doc_free(d);
    return status;
}
BcStatus bc_calculation_snapshot_coverage(BcStore *s, BcSchemaRegistry *schemas, const char *id,
                                          const char *kind, const char *cursor, size_t limit, BcJson *out,
                                          BcError *e) {
    *out = (BcJson){0};
    if (!valid_kind(kind) || !limit || limit > 200)
        return cj_error(e, BC_INVALID_INPUT, "CALCULATION_COVERAGE_QUERY_INVALID");
    PGresult *snapshot = NULL;
    char project[37], bound[65] = {0};
    BcStatus status = cj_snapshot_row(s, id, &snapshot, project, e);
    if (status == BC_OK && strcmp(PQgetvalue(snapshot, 0, 8), "base"))
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_NAMESPACE_MISMATCH");
    const char *hash = status == BC_OK ? PQgetvalue(snapshot, 0, 4) : "";
    if (status == BC_OK)
        status = binding(s, id, hash, kind, bound, e);
    int after = -1;
    if (status == BC_OK)
        status =
            cj_cursor(cursor, "cov1", hash, bound, 1000000, &after, e, "CALCULATION_COVERAGE_CURSOR_INVALID");
    char offset[16], count[16];
    (void)snprintf(offset, sizeof(offset), "%d", after);
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *p[] = {s->workspace, project, id, kind, offset, count};
    PGresult *rows = NULL, *total = NULL;
    if (status == BC_OK)
        status = cj_sql(s,
                        "SELECT ordinal::text,raw FROM carbon.calculation_coverage_items WHERE "
                        "workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid AND kind=$4 "
                        "AND ordinal>$5::int ORDER BY ordinal LIMIT $6::int",
                        6, p, NULL, NULL, &rows, e);
    if (status == BC_OK)
        status = cj_sql(s,
                        "SELECT count(*)::text FROM carbon.calculation_coverage_items WHERE "
                        "workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid AND kind=$4",
                        4, p, NULL, NULL, &total, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && items && cj_string(d, root, "snapshot_id", id) &&
              cj_string(d, root, "result_hash", hash) && cj_string(d, root, "kind", kind) &&
              yyjson_mut_obj_add_val(d, root, "items", items);
    if (status == BC_OK)
        ok = ok &&
             yyjson_mut_obj_add_uint(d, root, "total_items", strtoull(PQgetvalue(total, 0, 0), NULL, 10));
    for (int i = 0; status == BC_OK && i < PQntuples(rows) && (size_t)i < limit; i++) {
        BcJson item = {0};
        status = cj_bytea(s, rows, i, 1, &item, e);
        yyjson_val *v = yyjson_doc_get_root(item.doc);
        if (status == BC_OK && !strcmp(kind, "cells"))
            status = bc_schema_validate(schemas, "base", "CoverageCell", v, e);
        else if (status == BC_OK && !strcmp(kind, "excluded_scope_ids"))
            status = bc_schema_validate(schemas, "base", "Id", v, e);
        else if (status == BC_OK && !yyjson_is_str(v))
            status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_LIMITATION_INVALID");
        if (status == BC_OK)
            ok = ok && yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, v));
        bc_json_free(&item);
    }
    if (status == BC_OK && (size_t)PQntuples(rows) > limit) {
        char next[180];
        (void)snprintf(next, sizeof(next), "cov1:%s:%s:%s", hash, bound, PQgetvalue(rows, (int)limit - 1, 0));
        ok = ok && cj_string(d, root, "next_cursor", next);
    } else if (status == BC_OK)
        ok = ok && yyjson_mut_obj_add_null(d, root, "next_cursor");
    if (status == BC_OK)
        status = ok ? cj_freeze(s->allocator, d, root, 4194304, out, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    PQclear(rows);
    PQclear(total);
    PQclear(snapshot);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
