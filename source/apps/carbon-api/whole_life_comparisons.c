#define _POSIX_C_SOURCE 200809L
#include "whole_life_comparisons.h"
#include "bc/whole_life_comparison.h"
#include "whole_life_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
static BcStatus source_access(BcStore *s, const char *id, char project[37], BcError *e) {
    BcStatus st = bc_calculation_snapshot_require_namespace(s, id, "whole_life_inputs_0_3", e);
    if (st == BC_OK)
        st = bc_calculation_snapshot_access(s, id, project, e);
    return st;
}
static BcStatus source(const BcApiConfig *c, BcStore *s, yyjson_val *pin, BcJson *out, char project[37],
                       BcError *e) {
    const char *id = wl_text(pin, "id");
    BcStatus st = source_access(s, id, project, e);
    int fd = -1;
    uint64_t n = 0;
    char actual[65];
    if (st == BC_OK)
        st = bc_calculation_snapshot_open(s, c->artifacts, id, &fd, &n, actual, project, e);
    if (st == BC_OK && strcmp(actual, wl_text(pin, "result_hash")))
        st = bc_api_error(e, BC_CONFLICT, "EXT_COMPARISON_PIN_MISMATCH");
    if (st == BC_OK && (!n || n > BC_CALCULATION_PRIVATE_CANONICAL_BYTES))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_COMPARISON_SOURCE_LIMIT");
    void *map = MAP_FAILED;
    if (st == BC_OK) {
        map = mmap(NULL, (size_t)n, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map == MAP_FAILED)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_COMPARISON_SOURCE_READ");
    }
    if (st == BC_OK)
        st = bc_calculation_private_parse(s->allocator, map, (size_t)n, out, e);
    if (map != MAP_FAILED)
        (void)munmap(map, (size_t)n);
    if (fd >= 0)
        (void)close(fd);
    return st;
}
static BcStatus saved(const BcApiConfig *c, BcStore *s, const char *id, unsigned code, BcApiResponse *out,
                      BcError *e) {
    PGresult *r = NULL;
    BcStatus st = wl_sql(
        s,
        "SELECT "
        "baseline_project_id::text,baseline_snapshot_id::text,baseline_result_hash,alternative_project_id::"
        "text,alternative_snapshot_id::text,alternative_result_hash,content_hash,sha256,byte_length::text "
        "FROM carbon.whole_life_comparisons WHERE workspace_id=$1::uuid AND id=$2::uuid",
        2, (const char *[]){s->workspace, id}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_COMPARISON_NOT_FOUND");
    for (int side = 0; st == BC_OK && side < 2; side++) {
        char project[37];
        st = source_access(s, PQgetvalue(r, 0, side * 3 + 1), project, e);
        if (st == BC_OK && strcmp(project, PQgetvalue(r, 0, side * 3)))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_COMPARISON_SOURCE_SCOPE");
        PGresult *pin = NULL;
        if (st == BC_OK)
            st = wl_sql(s,
                        "SELECT 1 FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
                        "project_id=$2::uuid AND snapshot_id=$3::uuid AND result_hash=$4 AND "
                        "namespace='whole_life_inputs_0_3'",
                        4,
                        (const char *[]){s->workspace, project, PQgetvalue(r, 0, side * 3 + 1),
                                         PQgetvalue(r, 0, side * 3 + 2)},
                        &pin, e);
        if (st == BC_OK && PQntuples(pin) != 1)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_COMPARISON_SOURCE_INTEGRITY");
        PQclear(pin);
    }
    bc_api_response_free(out);
    if (st == BC_OK) {
        BcArtifact artifact = {0};
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", PQgetvalue(r, 0, 7));
        artifact.byte_length = strtoull(PQgetvalue(r, 0, 8), NULL, 10);
        st = c->artifacts ? bc_artifact_open_verified(c->artifacts, &artifact, &out->artifact_fd, e)
                          : bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
        if (st == BC_OK) {
            out->has_artifact_fd = true;
            out->artifact_length = artifact.byte_length;
            out->status = code;
            strcpy(out->content_type, "application/json");
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", PQgetvalue(r, 0, 6));
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s",
                           PQgetvalue(r, 0, 0));
            (void)snprintf(out->location, sizeof(out->location),
                           "/api/v1/extensions/whole-life-inputs/0.3.0/comparisons/%s", id);
        }
    }
    PQclear(r);
    return st;
}
BcStatus bc_api_whole_life_comparison_read(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                                           const BcApiRequest *req, const char *id, BcApiResponse *out,
                                           BcError *e) {
    (void)schemas;
    if (!bc_api_identifier(id) || req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_COMPARISON_REQUEST_INVALID");
    return saved(c, s, id, 200, out, e);
}
BcStatus bc_api_whole_life_compare(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas,
                                   const BcApiRequest *req, yyjson_val *body, BcApiResponse *out,
                                   BcError *e) {
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK && req->query_count)
        st = bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtendedComparisonRequest", body, e);
    char hash[65];
    bool replay = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "compareWholeLifeCalculations", "workspace", body, hash, &replay, out, e);
    if (st == BC_OK && replay) {
        BcJson receipt = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &receipt, e);
        char id[37] = {0};
        if (st == BC_OK && !bc_api_identifier(wl_text(yyjson_doc_get_root(receipt.doc), "id")))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_COMPARISON_RECEIPT_INTEGRITY");
        if (st == BC_OK)
            (void)snprintf(id, sizeof(id), "%s", wl_text(yyjson_doc_get_root(receipt.doc), "id"));
        bc_json_free(&receipt);
        if (st == BC_OK)
            st = saved(c, s, id, 201, out, e);
        return st;
    }
    if (st == BC_OK && !c->artifacts)
        st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    if (st == BC_OK)
        st = bc_api_heavy_guard(s, e);
    BcJson snapshots[2] = {{0}}, comparison = {0};
    char projects[2][37] = {{0}};
    yyjson_val *pins[] = {wl_get(body, "baseline"), wl_get(body, "alternative")};
    for (size_t k = 0; st == BC_OK && k < 2; k++)
        st = source(c, s, pins[k], &snapshots[k], projects[k], e);
    char id[37] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (st == BC_OK)
        st = bc_whole_life_compare(s->allocator, schemas, id, body, yyjson_doc_get_root(snapshots[0].doc),
                                   yyjson_doc_get_root(snapshots[1].doc), NULL, &comparison, e);
    BcString bytes = {0};
    yyjson_val *v = yyjson_doc_get_root(comparison.doc);
    BcArtifact artifact = {0};
    if (st == BC_OK) {
        size_t n = 0;
        char *raw = yyjson_val_write(v, 0, &n);
        if (!raw)
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        else if (n > 33554432) {
            free(raw);
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_COMPARISON_OUTPUT_LIMIT");
        } else
            bytes = (BcString){raw, n, &bc_system_allocator};
    }
    if (st == BC_OK)
        st = bc_artifact_put(c->artifacts, bytes.data, bytes.len, &artifact, e);
    PGresult *r = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)artifact.byte_length);
    if (st == BC_OK)
        st = wl_sql(s,
                    "INSERT INTO "
                    "carbon.whole_life_comparisons(workspace_id,id,baseline_project_id,baseline_snapshot_id,"
                    "baseline_result_hash,alternative_project_id,alternative_snapshot_id,alternative_result_"
                    "hash,content_hash,sha256,byte_length,created_at,actor_iss,actor_sub) "
                    "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,$6::uuid,$7::uuid,$8,$9,$10,$11::bigint,$"
                    "12::timestamptz,$13,$14)",
                    14,
                    (const char *[]){s->workspace, id, projects[0], wl_text(pins[0], "id"),
                                     wl_text(pins[0], "result_hash"), projects[1], wl_text(pins[1], "id"),
                                     wl_text(pins[1], "result_hash"), wl_text(v, "content_hash"),
                                     artifact.sha256, length, now, s->issuer, s->subject},
                    &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = wl_sql(s,
                    "WITH a AS(INSERT INTO "
                    "carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,operation,target_id,"
                    "content_hash) VALUES($1::uuid,$2::uuid,$3,$4,'whole_life_comparison.created',$5,$6)) "
                    "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
                    "VALUES($1::uuid,$2::uuid,'whole_life_comparison.created',$5::uuid,convert_to(jsonb_"
                    "build_object('id',$5::text,'content_hash',$6::text)::text,'UTF8'))",
                    6,
                    (const char *[]){s->workspace, projects[0], s->issuer, s->subject, id,
                                     wl_text(v, "content_hash")},
                    &r, e);
    PQclear(r);
    char receipt[100];
    int n = snprintf(receipt, sizeof(receipt), "{\"id\":\"%s\"}", id);
    if (st == BC_OK && (n < 0 || (size_t)n >= sizeof(receipt)))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "EXT_COMPARISON_RECEIPT_LIMIT");
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "compareWholeLifeCalculations", "workspace", req->idempotency_key,
                                         hash, 201, (BcStringView){receipt, (size_t)n}, e);
    if (st == BC_OK)
        st = saved(c, s, id, 201, out, e);
    bc_string_free(&bytes);
    bc_json_free(&comparison);
    for (size_t k = 0; k < 2; k++)
        bc_json_free(&snapshots[k]);
    return st;
}
