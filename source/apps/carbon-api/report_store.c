#define _POSIX_C_SOURCE 200809L
#include "report_store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
const char *rw_text(yyjson_val *v, const char *k) {
    yyjson_val *x = yyjson_obj_get(v, k);
    const char *s = yyjson_get_str(x);
    return s && !memchr(s, 0, yyjson_get_len(x)) ? s : "";
}
bool bc_report_origin_valid(const char *s) {
    if (!s || strlen(s) > 255)
        return false;
    const char *host = NULL;
    bool local = false;
    if (!strncmp(s, "https://", 8))
        host = s + 8;
    else if (!strncmp(s, "http://127.0.0.1:", 17)) {
        host = s + 7;
        local = true;
    } else if (!strncmp(s, "http://localhost:", 17)) {
        host = s + 7;
        local = true;
    } else
        return false;
    if (!*host)
        return false;
    const char *colon = strchr(host, ':');
    size_t n = colon ? (size_t)(colon - host) : strlen(host);
    if (!n || n > 253 || host[0] == '.' || host[n - 1] == '.' || host[0] == '-' || host[n - 1] == '-')
        return false;
    for (size_t i = 0; i < n; i++)
        if (!((host[i] >= 'a' && host[i] <= 'z') || (host[i] >= '0' && host[i] <= '9') || host[i] == '.' ||
              host[i] == '-'))
            return false;
    if (colon) {
        const char *p = colon + 1;
        size_t len = strlen(p);
        unsigned port = 0;
        if (!len || len > 5 || p[0] == '0')
            return false;
        for (size_t i = 0; i < len; i++) {
            if (p[i] < '0' || p[i] > '9')
                return false;
            port = port * 10u + (unsigned)(p[i] - '0');
        }
        if (!port || port > 65535)
            return false;
    }
    return !local || colon != NULL;
}
BcStatus rw_bytes(BcAllocator *a, yyjson_val *v, size_t maximum, BcString *out, BcError *e) {
    *out = (BcString){0};
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    size_t n = 0;
    char *p = yyjson_val_write_opts(v, 0, &alc, &n, NULL);
    if (!p)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    if (!n || n > maximum) {
        bc_free(a, p);
        return bc_api_error(e, BC_RESOURCE_LIMIT, "REPORT_DOCUMENT_LIMIT");
    }
    *out = (BcString){p, n, a};
    return BC_OK;
}
BcStatus rw_freeze(BcAllocator *a, yyjson_mut_doc *d, size_t maximum, BcJson *out, BcError *e) {
    *out = (BcJson){0};
    if (!d)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    size_t n = 0;
    char *p = yyjson_mut_write_opts(d, 0, &alc, &n, NULL);
    if (!p)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    BcJsonLimits limits = bc_json_limits();
    limits.max_bytes = maximum;
    BcStatus st = bc_json_parse(a, p, n, &limits, out, e);
    bc_free(a, p);
    return st;
}
BcJsonLimits rw_manifest_json_limits(bool captured_v2) {
    BcJsonLimits limits = bc_json_limits();
    if (captured_v2) {
        limits.max_bytes = RW_AVERAGE_V2_MANIFEST_BYTES;
        limits.max_nodes = 4000000u;
    }
    return limits;
}
BcStatus rw_manifest_parse(BcAllocator *a, const char *raw, size_t length, bool captured_v2,
                           BcJson *out, BcError *e) {
    BcJsonLimits limits = rw_manifest_json_limits(captured_v2);
    return bc_json_parse(a, raw, length, &limits, out, e);
}
BcStatus rw_manifest_freeze(BcAllocator *a, yyjson_mut_doc *d, bool captured_v2,
                            BcJson *out, BcError *e) {
    *out = (BcJson){0};
    if (!d)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    size_t length = 0;
    char *raw = yyjson_mut_write_opts(d, 0, &alc, &length, NULL);
    if (!raw)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    BcStatus st = rw_manifest_parse(a, raw, length, captured_v2, out, e);
    bc_free(a, raw);
    return st;
}
BcStatus rw_snapshot_manifest_v2(BcStore *s, const char *snapshot, bool *captured_v2, BcError *e) {
    *captured_v2 = false;
    PGresult *rows = NULL;
    BcStatus st = bc_api_db_query(s,
        "SELECT r.id::text FROM carbon.calculation_snapshots c JOIN carbon.record_edges x ON "
        "(x.workspace_id,x.project_id,x.source_id,x.source_hash)="
        "(c.workspace_id,c.project_id,c.snapshot_id,c.index_hash) AND "
        "x.source_namespace=CASE WHEN c.namespace='base' THEN 'base' ELSE 'whole_life' END AND "
        "x.source_kind=CASE WHEN c.namespace='base' THEN 'CalculationSnapshotIndex' "
        "ELSE 'ExtendedCalculationSnapshotIndex' END AND "
        "x.relation='average_replacement_capture_v2' AND x.target_namespace='base' AND "
        "x.target_kind='AverageReplacementSnapshotCaptureIndexV2' LEFT JOIN carbon.records r ON "
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(x.workspace_id,x.project_id,x.target_namespace,x.target_kind,x.target_id,x.target_hash) "
        "WHERE c.workspace_id=$1::uuid AND c.snapshot_id=$2::uuid LIMIT 2",
        2, (const char *[]){s->workspace, snapshot}, &rows, e);
    if (st == BC_OK && (PQntuples(rows) > 1 || (PQntuples(rows) == 1 && PQgetisnull(rows, 0, 0))))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_MANIFEST_CAPTURE_BINDING");
    if (st == BC_OK)
        *captured_v2 = PQntuples(rows) == 1;
    PQclear(rows);
    return st;
}
BcStatus rw_seal_state(BcAllocator *a, yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcJson temp = {0};
    BcStatus st = rw_freeze(a, d, RW_STATE_BYTES, &temp, e);
    char hash[65];
    if (st == BC_OK)
        st = bc_canonical_digest(a, BC_CANONICAL_BASE, yyjson_doc_get_root(temp.doc), "state", hash, e);
    bc_json_free(&temp);
    if (st == BC_OK && !bc_api_put_string(d, yyjson_mut_doc_get_root(d), "state_hash", hash))
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    if (st == BC_OK)
        st = rw_freeze(a, d, RW_STATE_BYTES, out, e);
    return st;
}
BcStatus rw_lock_project(BcStore *s, const char *project, BcError *e) {
    const char *p[] = {s->workspace, project};
    PGresult *r = NULL;
    BcStatus st =
        bc_api_db_query(s,
                        "SELECT 1 FROM carbon.heads h JOIN carbon.projects p "
                        "ON(p.workspace_id,p.id)=(h.workspace_id,h.project_id) WHERE h.workspace_id=$1::uuid "
                        "AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='project' AND "
                        "h.slot_id=$2::uuid AND NOT p.archived FOR UPDATE OF h",
                        2, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_CONFLICT, "REPORT_PROJECT_NOT_ACTIVE");
    PQclear(r);
    return st;
}
BcStatus rw_snapshot_pin(BcStore *s, const char *id, bool ext, const char *expected, char project[37],
                         char sha[65], BcError *e) {
    BcStatus st = bc_calculation_snapshot_access(s, id, project, e);
    const char *p[] = {s->workspace, id};
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "SELECT result_hash,artifact_sha256,COALESCE(to_jsonb(c)->>'namespace','base') FROM "
            "carbon.calculation_snapshots c WHERE workspace_id=$1::uuid AND snapshot_id=$2::uuid",
            2, p, &r, e);
    if (st == BC_OK &&
        (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 2), ext ? "whole_life_inputs_0_3" : "base")))
        st = bc_api_error(e, BC_INVALID_INPUT, "REPORT_SNAPSHOT_NOT_FOUND");
    if (st == BC_OK && expected && strcmp(expected, PQgetvalue(r, 0, 0)))
        st = bc_api_error(e, BC_CONFLICT, "REPORT_RESULT_HASH_MISMATCH");
    if (st == BC_OK && sha)
        (void)snprintf(sha, 65, "%s", PQgetvalue(r, 0, 1));
    PQclear(r);
    return st;
}
BcStatus rw_job_row(BcStore *s, const char *id, PGresult **out, BcError *e) {
    *out = NULL;
    if (!bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "REPORT_JOB_NOT_FOUND");
    const char *p[] = {s->workspace, id};
    BcStatus st = bc_api_db_query(
        s,
        "SELECT "
        "i.project_id::text,i.snapshot_id::text,i.result_hash,i.report_id::text,i.request,i.metadata,"
        "COALESCE(to_jsonb(c)->>'namespace','base'),c.artifact_sha256 FROM carbon.report_job_inputs i JOIN "
        "carbon.calculation_snapshots c "
        "ON(c.workspace_id,c.project_id,c.snapshot_id)=(i.workspace_id,i.project_id,i.snapshot_id) WHERE "
        "i.workspace_id=$1::uuid AND i.job_id=$2::uuid ORDER BY i.project_id LIMIT 2",
        2, p, out, e);
    if (st == BC_OK && PQntuples(*out) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "REPORT_JOB_NOT_FOUND");
    char project[37];
    if (st == BC_OK)
        st = rw_snapshot_pin(s, PQgetvalue(*out, 0, 1), strcmp(PQgetvalue(*out, 0, 6), "base") != 0,
                             PQgetvalue(*out, 0, 2), project, NULL, e);
    if (st == BC_OK && strcmp(project, PQgetvalue(*out, 0, 0)))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_SCOPE_INTEGRITY");
    if (st != BC_OK) {
        PQclear(*out);
        *out = NULL;
    }
    return st;
}
BcStatus bc_api_report_job_access(BcStore *s, const char *id, char project[37], BcError *e) {
    PGresult *r = NULL;
    BcStatus st = rw_job_row(s, id, &r, e);
    if (st == BC_OK)
        (void)snprintf(project, 37, "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    return st;
}
BcStatus bc_api_report_access(BcStore *s, const char *id, char project[37], BcError *e) {
    if (!bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "REPORT_NOT_FOUND");
    const char *p[] = {s->workspace, id};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(s,
                                  "SELECT job_id::text FROM carbon.report_states WHERE workspace_id=$1::uuid "
                                  "AND id=$2::uuid ORDER BY project_id LIMIT 2",
                                  2, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "REPORT_NOT_FOUND");
    if (st == BC_OK)
        st = bc_api_report_job_access(s, PQgetvalue(r, 0, 0), project, e);
    PQclear(r);
    return st;
}
BcStatus bc_api_report_artifact_access(BcStore *s, BcArtifactStore *fs, const char *id, BcError *e) {
    const char *p[] = {s->workspace, id};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(s,
                                  "SELECT report_id::text FROM carbon.report_artifacts WHERE "
                                  "workspace_id=$1::uuid AND artifact_id=$2::uuid",
                                  2, p, &r, e);
    char project[37];
    if (st == BC_OK && PQntuples(r) == 1)
        st = bc_api_report_access(s, PQgetvalue(r, 0, 0), project, e);
    else if (st == BC_OK && PQntuples(r)==0)
        st = rw_custody_artifact_access(s,fs,id,e);
    else if (st == BC_OK)
        st = bc_api_error(e, BC_INVALID_INPUT, "ARTIFACT_NOT_FOUND");
    PQclear(r);
    return st;
}
BcStatus rw_source_files(BcStore *s, BcArtifactStore *fs, const char *snapshot, BcError *e) {
    const char *p[] = {s->workspace, snapshot};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "SELECT x.sha256,a.byte_length::text FROM carbon.calculation_snapshots c JOIN "
        "carbon.calculation_job_sources x "
        "ON(x.workspace_id,x.project_id,x.job_id)=(c.workspace_id,c.project_id,c.job_id) JOIN "
        "carbon.artifacts a "
        "ON(a.workspace_id,a.project_id,a.id,a.sha256)=(x.workspace_id,x.project_id,x.artifact_id,x.sha256) "
        "WHERE c.workspace_id=$1::uuid AND c.snapshot_id=$2::uuid ORDER BY x.artifact_id",
        2, p, &r, e);
    for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
        BcArtifact a = {0};
        (void)snprintf(a.sha256, 65, "%s", PQgetvalue(r, i, 0));
        a.byte_length = strtoull(PQgetvalue(r, i, 1), NULL, 10);
        int fd = -1;
        st = bc_artifact_open_verified(fs, &a, &fd, e);
        if (fd >= 0)
            (void)close(fd);
    }
    PQclear(r);
    return st;
}
BcStatus rw_current_reviews(BcStore *s, const char *snapshot, BcError *e) {
    const char *p[] = {s->workspace, snapshot};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "SELECT count(*),count(h.matched) FROM carbon.calculation_snapshots c JOIN "
        "carbon.calculation_job_reviews r "
        "ON(r.workspace_id,r.project_id,r.job_id)=(c.workspace_id,c.project_id,c.job_id) LEFT JOIN "
        "LATERAL(SELECT 1 AS matched FROM carbon.heads h WHERE h.workspace_id=r.workspace_id AND "
        "h.project_id=r.project_id AND h.namespace=COALESCE(to_jsonb(r)->>'review_namespace','base') AND "
        "h.slot_kind='review.'||r.subject_kind AND h.slot_id=r.subject_id AND "
        "h.record_kind=COALESCE(to_jsonb(r)->>'review_kind','ReviewDecision') AND h.record_id=r.review_id "
        "AND h.content_hash=r.review_hash LIMIT 1)h ON true WHERE c.workspace_id=$1::uuid AND "
        "c.snapshot_id=$2::uuid",
        2, p, &r, e);
    if (st == BC_OK && strcmp(PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1)))
        st = bc_api_error(e, BC_CONFLICT, "REPORT_INPUT_REVIEW_CHANGED");
    PQclear(r);
    return st;
}
BcStatus rw_history(BcStore *s, const char *project, const char *id, yyjson_val *state, const char *operation,
                    yyjson_val *command, BcError *e) {
    BcString raw = {0}, cmd = {0};
    BcStatus st = rw_bytes(s->allocator, state, RW_STATE_BYTES, &raw, e);
    if (st == BC_OK && command)
        st = rw_bytes(s->allocator, command, 1048576, &cmd, e);
    BcStringView version = bc_json_number(yyjson_obj_get(state, "state_version"));
    char num[32] = {0};
    if (st == BC_OK && (!version.len || version.len >= sizeof(num)))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_STATE_VERSION");
    if (st == BC_OK)
        memcpy(num, version.data, version.len);
    const char *p[] = {s->workspace, project,   id,         num,       rw_text(state, "state_hash"),
                       raw.data,     s->issuer, s->subject, operation, cmd.data};
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
                             "INSERT INTO "
                             "carbon.report_state_history(workspace_id,project_id,report_id,state_version,"
                             "state_hash,raw,actor_iss,actor_sub,operation,command) "
                             "VALUES($1::uuid,$2::uuid,$3::uuid,$4::bigint,$5,convert_to($6::text,'UTF8'),$7,"
                             "$8,$9,convert_to($10::text,'UTF8')) RETURNING state_hash",
                             10, p, &r, e);
    PQclear(r);
    bc_string_free(&raw);
    bc_string_free(&cmd);
    return st;
}
BcStatus rw_event(BcStore *s, const char *project, const char *id, const char *hash, const char *raw,
                  const char *operation, BcError *e) {
    const char *p[] = {s->workspace, project, id, hash, raw, s->issuer, s->subject, operation};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "WITH a AS(INSERT INTO "
        "carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,operation,target_id,content_hash) "
        "VALUES($1::uuid,$2::uuid,$6,$7,'report.'||$8,$3,$4)) INSERT INTO "
        "carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
        "VALUES($1::uuid,$2::uuid,'report.'||$8,$3::uuid,convert_to($5::text,'UTF8')) RETURNING sequence",
        8, p, &r, e);
    PQclear(r);
    return st;
}
BcStatus bc_api_report_response_access(BcStore *s, yyjson_val *v, BcError *e) {
    char project[37];
    const char *id = rw_text(v, "id");
    BcStatus st = bc_api_report_access(s, id, project, e);
    yyjson_val *array = yyjson_obj_get(v, "artifacts");
    if (st == BC_OK && (!yyjson_is_arr(array) || yyjson_arr_size(array) < 1 || yyjson_arr_size(array) > 3))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_ARTIFACT_INTEGRITY");
    for (size_t i = 0; st == BC_OK && i < yyjson_arr_size(array); i++) {
        yyjson_val *a = yyjson_arr_get(array, i);
        const char *p[] = {
            s->workspace,        project, id, rw_text(a, "artifact_id"), rw_text(a, "artifact_hash"),
            rw_text(a, "format")};
        if (!bc_api_identifier(p[3]))
            return bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_ARTIFACT_INTEGRITY");
        PGresult *r = NULL;
        st = bc_api_db_query(
            s,
            "SELECT 1 FROM carbon.report_artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
            "report_id=$3::uuid AND artifact_id=$4::uuid AND sha256=$5 AND format=$6",
            6, p, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_ARTIFACT_INTEGRITY");
        PQclear(r);
    }
    return st;
}
