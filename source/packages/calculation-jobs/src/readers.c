#include "bc/pv_numeric_sources.h"
#include "internal.h"
#include "bc/operational_model_sources.h"
#include "bc/declared_maintenance_sources.h"
#include "bc/average_replacement_sources.h"
#include "average_dispatch.h"
#include "water_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
BcStatus bc_calculation_job_access(BcStore *s, const char *id, BcError *e) {
    if (!cj_id(id))
        return cj_error(e, BC_INVALID_INPUT, "JOB_ID_INVALID");
    const char *p[] = {s->workspace, id};
    PGresult *r = NULL;
    BcStatus status = cj_sql(s,
                             "SELECT project_id::text FROM carbon.calculation_job_inputs WHERE "
                             "workspace_id=$1::uuid AND job_id=$2::uuid ORDER BY project_id LIMIT 2",
                             2, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_JOB_NOT_FOUND");
    char project[37] = {0};
    if (status == BC_OK)
        (void)snprintf(project, sizeof(project), "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    if (status == BC_OK)
        status = cj_sources_acl(s, project, id, e);
    return status;
}
BcStatus cj_snapshot_row(BcStore *s, const char *id, PGresult **out, char project[37], BcError *e) {
    *out = NULL;
    if (!cj_id(id))
        return cj_error(e, BC_INVALID_INPUT, "SNAPSHOT_ID_INVALID");
    const char *p[] = {s->workspace, id};
    BcStatus status = cj_sql(s,
                             "SELECT "
                             "project_id::text,job_id::text,artifact_sha256,artifact_length::text,result_"
                             "hash,summary,assessment_revision_id::text,assessment_hash,COALESCE(to_jsonb(c)-"
                             ">>'namespace','base'),line_count::text FROM carbon.calculation_snapshots c WHERE "
                             "workspace_id=$1::uuid AND snapshot_id=$2::uuid ORDER BY project_id LIMIT 2",
                             2, p, NULL, NULL, out, e);
    if (status == BC_OK && PQntuples(*out) != 1)
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    if (status == BC_OK) {
        (void)snprintf(project, 37, "%s", PQgetvalue(*out, 0, 0));
        status = cj_sources_acl(s, project, PQgetvalue(*out, 0, 1), e);
    }
    if (status != BC_OK) {
        PQclear(*out);
        *out = NULL;
    }
    return status;
}
BcStatus bc_calculation_snapshot_require_namespace(BcStore *s, const char *id, const char *namespace_name,
                                                   BcError *e) {
    if (!namespace_name ||
        (strcmp(namespace_name, "base") && strcmp(namespace_name, "whole_life_inputs_0_3")))
        return cj_error(e, BC_INVALID_INPUT, "CALCULATION_NAMESPACE_INVALID");
    PGresult *r = NULL;
    char project[37];
    BcStatus status = cj_snapshot_row(s, id, &r, project, e);
    if (status == BC_OK && strcmp(PQgetvalue(r, 0, 8), namespace_name))
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_NAMESPACE_MISMATCH");
    PQclear(r);
    return status;
}
BcStatus bc_calculation_snapshot_access(BcStore *s, const char *id, char project[37], BcError *e) {
    PGresult *r = NULL;
    BcStatus status = cj_snapshot_row(s, id, &r, project, e);
    PQclear(r);
    return status;
}
static BcStatus snapshot_memory_admission(BcStore *s, BcError *e) {
    PGresult *row = NULL;
    BcStatus status = cj_sql(s,
        "SELECT pg_try_advisory_xact_lock(hashtextextended($1::text,1840911))::text",
        1, (const char *[]){s->workspace}, NULL, NULL, &row, e);
    if (status == BC_OK &&
        (PQntuples(row) != 1 || PQgetisnull(row, 0, 0) || strcmp(PQgetvalue(row, 0, 0), "true")))
        status = cj_error(e, BC_CAPABILITY_UNAVAILABLE, "WORKSPACE_HEAVY_OPERATION_BUSY");
    PQclear(row);
    return status;
}
BcStatus bc_calculation_snapshot_open(BcStore *s, BcArtifactStore *artifacts, const char *id, int *fd,
                                      uint64_t *length, char result[65], char project[37], BcError *e) {
    if (!fd || !length || !result || !project || !artifacts)
        return cj_error(e, BC_INVALID_INPUT, "SNAPSHOT_OPEN_ARGUMENT");
    *fd = -1;
    *length = 0;
    PGresult *r = NULL;
    BcStatus status = cj_snapshot_row(s, id, &r, project, e);
    BcArtifact a = {0};
    /* Source ACL/not-found precedence remains unchanged. Acquire the existing
     * workspace lane before any PV/maintenance/legacy guard can deserialize a
     * complete input or snapshot; later V2/Water gates are too late for those
     * earlier readers. A verified artifact streams by FD after the transaction. */
    if (status == BC_OK)
        status = snapshot_memory_admission(s, e);
    if (status == BC_OK) {
        BcSchemaRegistry *schemas = NULL;
        BcJson source_checks = {0};
        status = bc_schema_registry_create(s->allocator, &schemas, e);
        if (status == BC_OK && !strcmp(PQgetvalue(r, 0, 8), "whole_life_inputs_0_3"))
            status = bc_operational_sources_snapshot(s, schemas, artifacts, id, &source_checks, e);
        bc_json_free(&source_checks);
        if(status==BC_OK&&!strcmp(PQgetvalue(r,0,8),"whole_life_inputs_0_3"))status=bc_pv_numeric_sources_snapshot(s,schemas,artifacts,id,&source_checks,e);
        bc_json_free(&source_checks);
        if (status == BC_OK)
            status = bc_declared_maintenance_sources_snapshot_guard(s, schemas, artifacts, id, e);
        if (status == BC_OK)
            status = cj_average_snapshot_guard(s, schemas, artifacts, id, e);
        if (status == BC_OK && !strcmp(PQgetvalue(r, 0, 8), "whole_life_inputs_0_3")) {
            BcJson water_view = {0};
            status = bc_water_cycle_sources_snapshot(s, schemas, artifacts, id,
                PQgetvalue(r, 0, 4), &water_view, e);
            bc_json_free(&water_view);
        }
        bc_schema_registry_free(schemas);
    }
    if (status == BC_OK) {
        (void)snprintf(a.sha256, sizeof(a.sha256), "%s", PQgetvalue(r, 0, 2));
        a.byte_length = strtoull(PQgetvalue(r, 0, 3), NULL, 10);
        if (!a.byte_length || a.byte_length > BC_CALCULATION_JOB_ARTIFACT_BYTES)
            status = cj_error(e, BC_RESOURCE_LIMIT, "CALCULATION_ARTIFACT_LIMIT");
    }
    if (status == BC_OK)
        status = bc_artifact_open_verified(artifacts, &a, fd, e);
    if (status == BC_OK) {
        *length = a.byte_length;
        (void)snprintf(result, 65, "%s", PQgetvalue(r, 0, 4));
    }
    PQclear(r);
    return status;
}
static bool raw_integer_matches(yyjson_val *value, const char *text) {
    BcStringView number = bc_json_number(value);
    return number.data && text && number.len == strlen(text) &&
           !memcmp(number.data, text, number.len);
}
static BcStatus line_cursor_bound(BcStore *, BcSchemaRegistry *, const char *, const char *,
                                  const char *, const char *, unsigned *, BcError *);
BcStatus bc_calculation_snapshot_summary(BcStore *s, const char *id, BcJson *out, BcError *e) {
    *out = (BcJson){0};
    PGresult *r = NULL;
    char project[37];
    BcStatus status = cj_snapshot_row(s, id, &r, project, e);
    if (status == BC_OK && strcmp(PQgetvalue(r, 0, 8), "base"))
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_NAMESPACE_MISMATCH");
    unsigned bound = 10000;
    if (status == BC_OK)
        status = line_cursor_bound(s, NULL, project, id, "base", PQgetvalue(r, 0, 9), &bound, e);
    if (status == BC_OK)
        status = cj_bytea(s, r, 0, 5, out, e);
    yyjson_val *line_count = yyjson_obj_get(yyjson_doc_get_root(out->doc), "line_count");
    if (status == BC_OK && !raw_integer_matches(line_count, PQgetvalue(r, 0, 9)))
        status = cj_error(e, BC_STORAGE_FAILURE, "CALCULATION_SUMMARY_INTEGRITY");
    if (status != BC_OK)
        bc_json_free(out);
    PQclear(r);
    return status;
}
static BcStatus filter_hash(BcStore *s, const char *id, const char *result, const char *report,
                            const char *scope, const char *module, char out[65], BcError *e) {
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    BcJson j = {0};
    bool ok = v && cj_string(d, v, "snapshot_id", id) && cj_string(d, v, "result_hash", result) &&
              cj_string(d, v, "report_set_id", report) && cj_string(d, v, "scope_id", scope) &&
              cj_string(d, v, "module_id", module);
    BcStatus status =
        ok ? cj_freeze(s->allocator, d, v, 4096, &j, e) : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    BcString canonical = {0};
    if (status == BC_OK)
        status = bc_canonical_encode(s->allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(j.doc), NULL,
                                     &canonical, e);
    if (status == BC_OK)
        status = bc_sha256(canonical.data, canonical.len, out, e);
    bc_string_free(&canonical);
    bc_json_free(&j);
    yyjson_mut_doc_free(d);
    return status;
}
static BcStatus line_cursor_bound(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                  const char *id, const char *namespace_name, const char *count_text,
                                  unsigned *bound, BcError *e) {
    *bound = 10000;
    size_t count = 0;
    if (!count_text || !*count_text)
        return cj_error(e, BC_STORAGE_FAILURE, "CALCULATION_LINE_COUNT_INVALID");
    for (const char *at = count_text; *at; ++at) {
        unsigned char digit = (unsigned char)*at;
        if (digit < '0' || digit > '9' || count > (30000u - (size_t)(digit - '0')) / 10u)
            return cj_error(e, BC_RESOURCE_LIMIT, "CALCULATION_LINE_LIMIT");
        count = count * 10u + (size_t)(digit - '0');
    }
    if (count <= 10000)
        return BC_OK;
    bool base = !strcmp(namespace_name, "base");
    if (count > (base ? 20000u : 30000u))
        return cj_error(e, BC_RESOURCE_LIMIT, "CALCULATION_LINE_LIMIT");
    const char *record_namespace = base ? "base" : "whole_life";
    /* metadata_projection deliberately excludes these nested fields. Read the
     * exact immutable index/capture bytes and validate their seals and scope;
     * neither a current Project profile nor a serialized marker grants capacity. */
    PGresult *rows = NULL;
    BcStatus status = cj_sql(s,
        "SELECT c.input_hash,c.result_hash,c.job_id::text,c.index_hash,c.artifact_sha256,"
        "c.artifact_length::text,CASE WHEN octet_length(i.raw_bytes)<=1048576 THEN i.raw_bytes END,"
        "a.id::text,a.content_hash,CASE WHEN octet_length(a.raw_bytes)<=16777216 THEN a.raw_bytes END "
        "FROM carbon.calculation_snapshots c JOIN carbon.records i ON "
        "i.workspace_id=c.workspace_id AND i.project_id=c.project_id AND i.namespace=$4 "
        "AND i.kind=$5 AND i.id=c.snapshot_id AND i.content_hash=c.index_hash "
        "JOIN carbon.record_edges e ON e.workspace_id=c.workspace_id AND e.project_id=c.project_id "
        "AND e.source_namespace=i.namespace AND e.source_kind=i.kind AND e.source_id=i.id "
        "AND e.source_hash=i.content_hash AND e.relation='average_replacement_capture_v2' "
        "JOIN carbon.records a ON a.workspace_id=e.workspace_id AND a.project_id=e.project_id "
        "AND a.namespace=e.target_namespace AND a.kind=e.target_kind AND a.id=e.target_id "
        "AND a.content_hash=e.target_hash "
        "WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.snapshot_id=$3::uuid "
        "AND COALESCE(to_jsonb(c)->>'namespace','base')=$6 AND c.line_count=$7::int "
        "AND a.namespace='base' AND a.kind='AverageReplacementSnapshotCaptureIndexV2' "
        "AND(SELECT count(*) FROM carbon.record_edges x WHERE x.workspace_id=c.workspace_id "
        "AND x.project_id=c.project_id AND x.source_namespace=i.namespace AND x.source_kind=i.kind "
        "AND x.source_id=i.id AND x.source_hash=i.content_hash "
        "AND x.relation='average_replacement_capture_v2')=1 LIMIT 2",
        7, (const char *[]){s->workspace, project, id, record_namespace,
            base ? "CalculationSnapshotIndex" : "ExtendedCalculationSnapshotIndex",
            namespace_name, count_text}, NULL, NULL, &rows, e);
    if (status == BC_OK && (PQntuples(rows) != 1 || PQgetisnull(rows, 0, 6) || PQgetisnull(rows, 0, 9)))
        status = cj_error(e, BC_RESOURCE_LIMIT, "CALCULATION_LINE_LIMIT");
    BcJson index = {0}, capture = {0};
    BcSchemaRegistry *owned = NULL;
    if (status == BC_OK)
        status = cj_bytea(s, rows, 0, 6, &index, e);
    if (status == BC_OK)
        status = cj_bytea(s, rows, 0, 9, &capture, e);
    if (status == BC_OK && !schemas) {
        status = bc_schema_registry_create(s->allocator, &owned, e);
        schemas = owned;
    }
    if (status == BC_OK)
        status = bc_schema_validate_ex(schemas, "average_v2_rt", "SnapshotCaptureIndex",
                    yyjson_doc_get_root(capture.doc), BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e);
    yyjson_val *i = yyjson_doc_get_root(index.doc), *a = yyjson_doc_get_root(capture.doc);
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest_ex(s->allocator, base ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE,
                    i, "record", BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, e);
    if (status == BC_OK &&
        (strcmp(hash, PQgetvalue(rows, 0, 3)) || strcmp(cj_text(i, "content_hash"), hash) ||
         strcmp(cj_text(i, "id"), id) || strcmp(cj_text(i, "workspace_id"), s->workspace) ||
         strcmp(cj_text(i, "project_id"), project) || strcmp(cj_text(i, "job_id"), PQgetvalue(rows, 0, 2)) ||
         strcmp(cj_text(i, "input_hash"), PQgetvalue(rows, 0, 0)) ||
         strcmp(cj_text(i, "result_hash"), PQgetvalue(rows, 0, 1)) ||
         strcmp(cj_text(yyjson_obj_get(i, "artifact"), "sha256"), PQgetvalue(rows, 0, 4)) ||
         !raw_integer_matches(yyjson_obj_get(yyjson_obj_get(i, "artifact"), "byte_length"),
                              PQgetvalue(rows, 0, 5))))
        status = cj_error(e, BC_STORAGE_FAILURE, "CALCULATION_LARGE_INDEX_INTEGRITY");
    if (status == BC_OK)
        status = bc_canonical_digest_ex(s->allocator, BC_CANONICAL_BASE, a, "record",
                    BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, e);
    yyjson_val *snapshot = yyjson_obj_get(a, "snapshot");
    if (status == BC_OK &&
        (strcmp(hash, PQgetvalue(rows, 0, 8)) || strcmp(cj_text(a, "content_hash"), hash) ||
         strcmp(cj_text(a, "id"), PQgetvalue(rows, 0, 7)) ||
         strcmp(cj_text(a, "workspace_id"), s->workspace) || strcmp(cj_text(a, "project_id"), project) ||
         strcmp(cj_text(snapshot, "namespace"), record_namespace) || strcmp(cj_text(snapshot, "id"), id) ||
         strcmp(cj_text(snapshot, "input_hash"), PQgetvalue(rows, 0, 0)) ||
         strcmp(cj_text(snapshot, "result_hash"), PQgetvalue(rows, 0, 1))))
        status = cj_error(e, BC_STORAGE_FAILURE, "CALCULATION_LARGE_CAPTURE_INTEGRITY");
    if (status == BC_OK)
        *bound = (unsigned)count;
    bc_schema_registry_free(owned);
    bc_json_free(&capture);
    bc_json_free(&index);
    PQclear(rows);
    return status;
}
BcStatus bc_calculation_snapshot_lines_for(BcStore *s, BcSchemaRegistry *schemas, const char *id,
                                           const char *namespace_name, const char *cursor, size_t limit,
                                           const char *report, const char *scope, const char *module,
                                           BcJson *out, BcError *e) {
    *out = (BcJson){0};
    if (!namespace_name ||
        (strcmp(namespace_name, "base") && strcmp(namespace_name, "whole_life_inputs_0_3")))
        return cj_error(e, BC_INVALID_INPUT, "CALCULATION_NAMESPACE_INVALID");
    report = report ? report : "";
    scope = scope ? scope : "";
    module = module ? module : "";
    if (!limit || limit > 200 || strlen(report) > 200 || strlen(module) > 200 || (*scope && !cj_id(scope)))
        return cj_error(e, BC_INVALID_INPUT, "CALCULATION_LINE_FILTER_INVALID");
    PGresult *snapshot = NULL;
    char project[37], bound[65] = {0};
    BcStatus status = cj_snapshot_row(s, id, &snapshot, project, e);
    if (status == BC_OK && strcmp(PQgetvalue(snapshot, 0, 8), namespace_name))
        status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_NAMESPACE_MISMATCH");
    const char *hash = status == BC_OK ? PQgetvalue(snapshot, 0, 4) : "";
    if (status == BC_OK)
        status = filter_hash(s, id, hash, report, scope, module, bound, e);
    int after = -1;
    unsigned cursor_bound = 10000;
    if (status == BC_OK)
        status = line_cursor_bound(s, schemas, project, id, namespace_name, PQgetvalue(snapshot, 0, 9),
                                   &cursor_bound, e);
    if (status == BC_OK)
        status = cj_cursor(cursor, "calc1", hash, bound, cursor_bound, &after, e, "CALCULATION_CURSOR_INVALID");
    char offset[16], count[16];
    (void)snprintf(offset, sizeof(offset), "%d", after);
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *p[] = {s->workspace, project, id, offset, report, scope, module, count};
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = cj_sql(s,
                        "SELECT ordinal::text,raw FROM carbon.calculation_lines WHERE workspace_id=$1::uuid "
                        "AND project_id=$2::uuid AND snapshot_id=$3::uuid AND ordinal>$4::int AND ($5='' OR "
                        "report_set_id=$5) AND ($6='' OR scope_id=CAST(NULLIF($6,'') AS uuid)) AND ($7='' OR "
                        "module_id=$7) ORDER BY ordinal LIMIT $8::int",
                        8, p, NULL, NULL, &rows, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && items && cj_string(d, root, "snapshot_id", id) &&
              cj_string(d, root, "result_hash", hash) && yyjson_mut_obj_add_val(d, root, "items", items);
    for (int i = 0; status == BC_OK && i < PQntuples(rows) && (size_t)i < limit; i++) {
        BcJson j = {0};
        status = cj_bytea(s, rows, i, 1, &j, e);
        if (status == BC_OK)
            ok = ok && yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, yyjson_doc_get_root(j.doc)));
        bc_json_free(&j);
    }
    if (status == BC_OK && (size_t)PQntuples(rows) > limit) {
        char next[170];
        (void)snprintf(next, sizeof(next), "calc1:%s:%s:%s", hash, bound,
                       PQgetvalue(rows, (int)limit - 1, 0));
        ok = ok && cj_string(d, root, "next_cursor", next);
    } else if (status == BC_OK)
        ok = ok && yyjson_mut_obj_add_null(d, root, "next_cursor");
    if (status == BC_OK)
        status = ok ? cj_freeze(s->allocator, d, root, 4194304, out, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status =
            bc_schema_validate(schemas, !strcmp(namespace_name, "base") ? "base" : "whole_life",
                               !strcmp(namespace_name, "base") ? "CalculationLinePage" : "ExtendedLinePage",
                               yyjson_doc_get_root(out->doc), e);
    yyjson_mut_doc_free(d);
    PQclear(rows);
    PQclear(snapshot);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus bc_calculation_assessment_read(BcStore *s, BcSchemaRegistry *schemas, const char *id, BcJson *out,
                                        char project[37], BcError *e) {
    *out = (BcJson){0};
    if (!cj_id(id))
        return cj_error(e, BC_INVALID_INPUT, "ASSESSMENT_ID_INVALID");
    const char *p[] = {s->workspace, id};
    PGresult *r = NULL;
    BcStatus status = cj_sql(s,
                             "SELECT c.project_id::text,c.job_id::text,c.assessment_hash,a.raw FROM "
                             "carbon.calculation_snapshots c JOIN carbon.assessment_states a "
                             "ON(a.workspace_id,a.project_id,a.assessment_revision_id)=(c.workspace_id,c."
                             "project_id,c.assessment_revision_id) WHERE c.workspace_id=$1::uuid AND "
                             "c.assessment_revision_id=$2::uuid ORDER BY c.project_id LIMIT 2",
                             2, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = cj_error(e, BC_INVALID_INPUT, "ASSESSMENT_NOT_FOUND");
    if (status == BC_OK) {
        (void)snprintf(project, 37, "%s", PQgetvalue(r, 0, 0));
        status = cj_sources_acl(s, project, PQgetvalue(r, 0, 1), e);
    }
    BcString raw = {0};
    BcJson revision = {0}, state = {0};
    if (status == BC_OK) {
        BcRecordRef ref = {"base", "AssessmentRevision", id, PQgetvalue(r, 0, 2), "record"};
        status = bc_store_record_get(s, project, &ref, &raw, e);
    }
    if (status == BC_OK)
        status = bc_json_parse(s->allocator, raw.data, raw.len, NULL, &revision, e);
    if (status == BC_OK)
        status = cj_bytea(s, r, 0, 3, &state, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    bool ok = root && cj_copy(d, root, "assessment_revision", yyjson_doc_get_root(revision.doc)) &&
              cj_copy(d, root, "workflow", yyjson_doc_get_root(state.doc));
    if (status == BC_OK)
        status = ok ? cj_freeze(s->allocator, d, root, 4194304, out, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status =
            bc_schema_validate(schemas, "base", "AssessmentRevisionView", yyjson_doc_get_root(out->doc), e);
    bc_string_free(&raw);
    bc_json_free(&revision);
    bc_json_free(&state);
    yyjson_mut_doc_free(d);
    PQclear(r);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}

BcStatus bc_calculation_snapshot_lines(BcStore *s, BcSchemaRegistry *schemas, const char *id,
                                       const char *cursor, size_t limit, const char *report,
                                       const char *scope, const char *module, BcJson *out, BcError *e) {
    return bc_calculation_snapshot_lines_for(s, schemas, id, "base", cursor, limit, report, scope, module,
                                             out, e);
}

BcStatus bc_calculation_assessment_require_namespace(BcStore *s, const char *id, const char *namespace_name,
                                                     BcError *e) {
    if (!cj_id(id) || !namespace_name ||
        (strcmp(namespace_name, "base") && strcmp(namespace_name, "whole_life_inputs_0_3")))
        return cj_error(e, BC_INVALID_INPUT, "ASSESSMENT_NAMESPACE_ARGUMENT");
    PGresult *r = NULL;
    BcStatus st =
        cj_sql(s,
               "SELECT snapshot_id::text FROM carbon.calculation_snapshots c WHERE workspace_id=$1::uuid AND "
               "assessment_revision_id=$2::uuid ORDER BY project_id LIMIT 2",
               2, (const char *[]){s->workspace, id}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = cj_error(e, BC_INVALID_INPUT, "ASSESSMENT_NOT_FOUND");
    if (st == BC_OK)
        st = bc_calculation_snapshot_require_namespace(s, PQgetvalue(r, 0, 0), namespace_name, e);
    PQclear(r);
    return st;
}
