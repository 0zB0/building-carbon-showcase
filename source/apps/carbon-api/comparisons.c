#define _POSIX_C_SOURCE 200809L
#include "comparisons.h"
#include "bc/calculation_jobs.h"
#include "bc/comparisons.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define COMPARISON_BYTES (256u * 1024u * 1024u)
#define PAGE_BYTES (4u * 1024u * 1024u)
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static BcStatus command(BcStore *s, const char *sql, int n, const char *const *p, const int *lengths,
                        const int *formats, BcError *e) {
    PGresult *r = PQexecParams(s->connection, sql, n, NULL, p, lengths, formats, 0);
    BcStatus status = r && PQresultStatus(r) == PGRES_COMMAND_OK
                          ? BC_OK
                          : bc_api_error(e, BC_STORAGE_FAILURE, "DATABASE_UNAVAILABLE");
    PQclear(r);
    return status;
}
static BcStatus bytes(yyjson_val *v, size_t limit, BcString *out, BcError *e) {
    *out = (BcString){0};
    size_t n = 0;
    char *raw = yyjson_val_write(v, 0, &n);
    if (!raw)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "COMPARISON_MEMORY");
    if (n > limit) {
        free(raw);
        return bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_DOCUMENT_LIMIT");
    }
    *out = (BcString){raw, n, &bc_system_allocator};
    return BC_OK;
}
static BcStatus response_tag(BcApiResponse *out, BcError *e) {
    char hash[65];
    BcStatus status = bc_sha256(out->body.data, out->body.len, hash, e);
    if (status == BC_OK)
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
    return status;
}
static BcStatus snapshot(const BcApiConfig *cfg, BcStore *s, const char *id, BcJson *out, char project[37],
                         char result[65], BcError *e) {
    int fd = -1;
    uint64_t n = 0;
    BcStatus status = bc_calculation_snapshot_open(s, cfg->artifacts, id, &fd, &n, result, project, e);
    if (status == BC_OK && (!n || n > COMPARISON_BYTES))
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_SNAPSHOT_LIMIT");
    void *mapped = MAP_FAILED;
    if (status == BC_OK) {
        mapped = mmap(NULL, (size_t)n, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            status = bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_SNAPSHOT_READ");
    }
    if (status == BC_OK)
        status = bc_calculation_private_parse(&bc_system_allocator, mapped, (size_t)n, out, e);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)n);
    if (fd >= 0)
        (void)close(fd);
    yyjson_val *v = yyjson_doc_get_root(out->doc);
    if (status == BC_OK && (strcmp(text(v, "id"), id) || strcmp(text(v, "result_hash"), result) ||
                            strcmp(text(v, "workspace_id"), s->workspace)))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_SNAPSHOT_INTEGRITY");
    return status;
}
static BcStatus row_access(BcStore *s, const char *id, PGresult **out, BcError *e) {
    *out = NULL;
    if (!bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "COMPARISON_NOT_FOUND");
    const char *p[] = {s->workspace, id};
    BcStatus status = bc_api_db_query(
        s,
        "SELECT baseline_project_id::text,baseline_snapshot_id::text,baseline_result_hash,"
        "alternative_project_id::text,alternative_snapshot_id::text,alternative_result_hash,"
        "comparison_hash,diff_hash,artifact_sha256,artifact_length::text,diff_sha256,diff_length::text,"
        "summary,request_hash FROM carbon.comparison_snapshots WHERE workspace_id=$1::uuid AND id=$2::uuid",
        2, p, out, e);
    if (status == BC_OK && PQntuples(*out) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "COMPARISON_NOT_FOUND");
    for (int side = 0; status == BC_OK && side < 2; side++) {
        char project[37];
        status = bc_calculation_snapshot_access(s, PQgetvalue(*out, 0, side * 3 + 1), project, e);
        if (status == BC_OK && strcmp(project, PQgetvalue(*out, 0, side * 3)))
            status = bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_SOURCE_SCOPE");
        const char *pin[] = {s->workspace, project, PQgetvalue(*out, 0, side * 3 + 1),
                             PQgetvalue(*out, 0, side * 3 + 2)};
        PGresult *r = NULL;
        if (status == BC_OK)
            status = bc_api_db_query(s,
                                     "SELECT 1 FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid "
                                     "AND project_id=$2::uuid AND snapshot_id=$3::uuid AND result_hash=$4",
                                     4, pin, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_SOURCE_INTEGRITY");
        PQclear(r);
    }
    if (status != BC_OK) {
        PQclear(*out);
        *out = NULL;
    }
    return status;
}
static BcStatus saved_response(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const char *id,
                               const char *request_hash, const char *mode, unsigned code, BcApiResponse *out,
                               BcError *e) {
    PGresult *r = NULL;
    BcStatus status = row_access(s, id, &r, e);
    if (status == BC_OK && request_hash && strcmp(request_hash, PQgetvalue(r, 0, 13)))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_RECEIPT_INTEGRITY");
    bc_api_response_free(out);
    if (status == BC_OK && !strcmp(mode, "summary")) {
        BcJson summary = {0};
        status = bc_api_bytea_json(r, 0, 12, &summary, e);
        if (status == BC_OK)
            status = bc_api_json_response_for(schemas, "ui", "ComparisonSummary", &summary, code, out, e);
        if (status == BC_OK)
            status = response_tag(out, e);
        bc_json_free(&summary);
    } else if (status == BC_OK) {
        bool diff = !strcmp(mode, "diff");
        BcArtifact a = {0};
        (void)snprintf(a.sha256, sizeof(a.sha256), "%s", PQgetvalue(r, 0, diff ? 10 : 8));
        a.byte_length = strtoull(PQgetvalue(r, 0, diff ? 11 : 9), NULL, 10);
        status = cfg->artifacts ? bc_artifact_open_verified(cfg->artifacts, &a, &out->artifact_fd, e)
                                : bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
        if (status == BC_OK) {
            out->has_artifact_fd = true;
            out->artifact_length = a.byte_length;
            out->status = code;
            strcpy(out->content_type, "application/json");
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", PQgetvalue(r, 0, diff ? 7 : 6));
        }
    }
    if (status == BC_OK)
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/ui/0.1.0/comparisons/%s%s", id,
                       !strcmp(mode, "summary") ? ""
                       : !strcmp(mode, "diff")  ? "/diff"
                                                : "/full");
    PQclear(r);
    return status;
}
static const char *const item_kinds[] = {"coverage_alignment", "omitted_baseline_scope_ids",
                                         "omitted_alternative_scope_ids"};
static BcStatus summary(BcSchemaRegistry *schemas, const BcComparisonResult *result, BcJson *out,
                        BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    static const char *const keys[] = {"id",
                                       "workspace_id",
                                       "created_at",
                                       "created_by",
                                       "baseline_snapshot_id",
                                       "alternative_snapshot_id",
                                       "status",
                                       "condition_results",
                                       "baseline_known_kgco2e",
                                       "alternative_known_kgco2e",
                                       "delta_kgco2e",
                                       "percent_saving",
                                       "percent_saving_unavailable_reason",
                                       "delta_mode",
                                       "change_attribution",
                                       "attribution_reason",
                                       "report_set_id"};
    yyjson_val *full = yyjson_doc_get_root(result->comparison.doc);
    bool ok = v && bc_api_put_string(d, v, "comparison_hash", result->comparison_hash) &&
              bc_api_put_string(d, v, "diff_hash", result->diff_hash);
    for (size_t i = 0; ok && i < sizeof(keys) / sizeof(keys[0]); i++)
        if (yyjson_obj_get(full, keys[i]))
            ok = bc_api_copy_member(d, v, keys[i], full);
    const char *const count_keys[] = {"coverage_alignment_count", "omitted_baseline_scope_count",
                                      "omitted_alternative_scope_count"};
    for (size_t i = 0; ok && i < 3; i++)
        ok = yyjson_mut_obj_add_uint(d, v, count_keys[i],
                                     yyjson_arr_size(yyjson_obj_get(full, item_kinds[i])));
    BcString b = {0};
    BcStatus status =
        ok ? bc_api_serialize(d, &b, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "COMPARISON_MEMORY");
    if (status == BC_OK && b.len > 1048576)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_SUMMARY_LIMIT");
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, b.data, b.len, NULL, out, e);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "ui", "ComparisonSummary", yyjson_doc_get_root(out->doc), e);
    bc_string_free(&b);
    yyjson_mut_doc_free(d);
    return status;
}
static BcStatus stage_items(BcStore *s, const char *id, yyjson_val *full, BcError *e) {
    size_t total = 0;
    for (size_t kind = 0; kind < 3; kind++) {
        yyjson_val *items = yyjson_obj_get(full, item_kinds[kind]);
        total += yyjson_arr_size(items);
        if (total > 500000)
            return bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_ROW_LIMIT");
        yyjson_arr_iter it = yyjson_arr_iter_with(items);
        size_t ordinal = 0;
        while (yyjson_arr_iter_has_next(&it)) {
            yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
            yyjson_mut_val *batch = d ? yyjson_mut_arr(d) : NULL;
            if (d)
                yyjson_mut_doc_set_root(d, batch);
            BcStatus status = batch ? BC_OK : bc_api_error(e, BC_OUT_OF_MEMORY, "COMPARISON_MEMORY");
            size_t batch_bytes = 0;
            for (size_t n = 0; status == BC_OK && n < 64 && yyjson_arr_iter_has_next(&it); n++) {
                BcString raw = {0};
                status = bytes(yyjson_arr_iter_next(&it), PAGE_BYTES / 4, &raw, e);
                batch_bytes += raw.len;
                char hash[65];
                if (status == BC_OK && batch_bytes > PAGE_BYTES)
                    status = bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_BATCH_LIMIT");
                if (status == BC_OK)
                    status = bc_sha256(raw.data, raw.len, hash, e);
                yyjson_mut_val *row = status == BC_OK ? yyjson_mut_obj(d) : NULL;
                if (status == BC_OK &&
                    !(row && yyjson_mut_obj_add_uint(d, row, "ordinal", ordinal++) &&
                      bc_api_put_string(d, row, "raw", raw.data) &&
                      bc_api_put_string(d, row, "sha256", hash) && yyjson_mut_arr_append(batch, row)))
                    status = bc_api_error(e, BC_OUT_OF_MEMORY, "COMPARISON_MEMORY");
                bc_string_free(&raw);
            }
            BcString wire = {0};
            if (status == BC_OK)
                status = bc_api_serialize(d, &wire, e);
            const char *p[] = {s->workspace, id, item_kinds[kind], wire.data};
            if (status == BC_OK)
                status =
                    command(s,
                            "INSERT INTO "
                            "carbon.comparison_items(workspace_id,comparison_id,kind,ordinal,raw,raw_sha256) "
                            "SELECT $1::uuid,$2::uuid,$3,x.ordinal,convert_to(x.raw,'UTF8'),x.sha256 "
                            "FROM jsonb_to_recordset($4::jsonb) AS x(ordinal int,raw text,sha256 text)",
                            4, p, NULL, NULL, e);
            bc_string_free(&wire);
            yyjson_mut_doc_free(d);
            if (status != BC_OK)
                return status;
        }
    }
    return BC_OK;
}
BcStatus bc_api_compare(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                        const BcApiRequest *req, yyjson_val *body, bool ui, BcApiResponse *out, BcError *e) {
    BcStatus status = bc_schema_validate(schemas, "base", "ComparisonRequest", body, e);
    if (status == BC_OK && req->body.len > 65536)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_REQUEST_LIMIT");
    char projects[2][37] = {{0}}, pins[2][65] = {{0}};
    const char *ids[] = {text(body, "baseline_snapshot_id"), text(body, "alternative_snapshot_id")};
    for (size_t i = 0; status == BC_OK && i < 2; i++)
        status = bc_calculation_snapshot_access(s, ids[i], projects[i], e);
    char hash[65] = {0};
    bool replayed = false;
    if (status == BC_OK)
        status = bc_api_replay(s, req, "compareSnapshots", "workspace", body, hash, &replayed, out, e);
    if (status == BC_OK && replayed) {
        BcJson receipt = {0};
        status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &receipt, e);
        yyjson_val *r = yyjson_doc_get_root(receipt.doc);
        if (status == BC_OK && (yyjson_obj_size(r) != 2 || strcmp(text(r, "format"), "comparison-ref-v1") ||
                                !bc_api_identifier(text(r, "id"))))
            status = bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_RECEIPT_INTEGRITY");
        if (status == BC_OK)
            status =
                saved_response(cfg, s, schemas, text(r, "id"), hash, ui ? "summary" : "full", 201, out, e);
        bc_json_free(&receipt);
        return status;
    }
    if (status == BC_OK)
        status = cfg->artifacts ? bc_api_heavy_guard(s, e)
                                : bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    BcJson snapshots[2] = {{0}};
    bool same = !strcmp(ids[0], ids[1]);
    for (size_t i = 0; status == BC_OK && i < (same ? 1u : 2u); i++)
        status = snapshot(cfg, s, ids[i], &snapshots[i], projects[i], pins[i], e);
    if (same)
        (void)snprintf(pins[1], sizeof(pins[1]), "%s", pins[0]);
    char id[37] = {0}, now[32] = {0};
    if (status == BC_OK)
        status = bc_api_new_id(id, e);
    if (status == BC_OK && !bc_api_timestamp(now))
        status = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcComparisonMetadata metadata = {id, now, s->subject};
    BcComparisonResult result = {0};
    if (status == BC_OK)
        status = bc_compare_base_snapshots(
            &bc_system_allocator, schemas, body, yyjson_doc_get_root(snapshots[0].doc),
            yyjson_doc_get_root(snapshots[same ? 0 : 1].doc), &metadata, NULL, NULL, &result, e);
    for (size_t i = 0; i < 2; i++)
        bc_json_free(&snapshots[i]);
    BcArtifact artifacts[2] = {0};
    for (size_t i = 0; status == BC_OK && i < 2; i++) {
        BcString raw = {0};
        status = bytes(yyjson_doc_get_root(i ? result.diff.doc : result.comparison.doc), COMPARISON_BYTES,
                       &raw, e);
        if (status == BC_OK)
            status = bc_artifact_put(cfg->artifacts, raw.data, raw.len, &artifacts[i], e);
        bc_string_free(&raw);
    }
    BcJson index = {0};
    if (status == BC_OK)
        status = summary(schemas, &result, &index, e);
    BcString raw_summary = {0};
    if (status == BC_OK)
        status = bytes(yyjson_doc_get_root(index.doc), 1048576, &raw_summary, e);
    char lengths[2][32];
    for (size_t i = 0; i < 2; i++)
        (void)snprintf(lengths[i], sizeof(lengths[i]), "%" PRIu64, artifacts[i].byte_length);
    const char *p[] = {s->workspace,
                       id,
                       projects[0],
                       ids[0],
                       pins[0],
                       projects[1],
                       ids[1],
                       pins[1],
                       result.comparison_hash,
                       result.diff_hash,
                       artifacts[0].sha256,
                       lengths[0],
                       artifacts[1].sha256,
                       lengths[1],
                       hash,
                       raw_summary.data,
                       now,
                       s->issuer,
                       s->subject};
    int l[19] = {0}, f[19] = {0};
    l[15] = (int)raw_summary.len;
    f[15] = 1;
    if (status == BC_OK)
        status =
            command(s,
                    "INSERT INTO "
                    "carbon.comparison_snapshots(workspace_id,id,baseline_project_id,baseline_snapshot_id,"
                    "baseline_result_hash,alternative_project_id,alternative_snapshot_id,alternative_result_"
                    "hash,comparison_hash,diff_hash,"
                    "artifact_sha256,artifact_length,diff_sha256,diff_length,request_hash,summary,created_at,"
                    "actor_iss,actor_sub) "
                    "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,$6::uuid,$7::uuid,$8,$9,$10,$11,$12::"
                    "bigint,$13,$14::bigint,$15,$16::bytea,$17::timestamptz,$18,$19)",
                    19, p, l, f, e);
    if (status == BC_OK)
        status = stage_items(s, id, yyjson_doc_get_root(result.comparison.doc), e);
    const char *audit[] = {s->workspace, projects[0], id, result.comparison_hash, s->issuer, s->subject};
    if (status == BC_OK)
        status = command(s,
                         "WITH a AS(INSERT INTO "
                         "carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,operation,target_"
                         "id,content_hash) "
                         "VALUES($1::uuid,$2::uuid,$5,$6,'comparison.created',$3,$4)) "
                         "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
                         "VALUES($1::uuid,$2::uuid,'comparison.created',$3::uuid,"
                         "convert_to(jsonb_build_object('comparison_id',$3::text,'comparison_hash',$4::text):"
                         ":text,'UTF8'))",
                         6, audit, NULL, NULL, e);
    char receipt[160];
    int rn = snprintf(receipt, sizeof(receipt), "{\"format\":\"comparison-ref-v1\",\"id\":\"%s\"}", id);
    if (status == BC_OK && (rn < 0 || (size_t)rn >= sizeof(receipt)))
        status = bc_api_error(e, BC_INTERNAL_ERROR, "COMPARISON_RECEIPT_LIMIT");
    if (status == BC_OK)
        status = bc_store_idempotency_finish(s, "compareSnapshots", "workspace", req->idempotency_key, hash,
                                             201, (BcStringView){receipt, (size_t)rn}, e);
    if (status == BC_OK)
        status = saved_response(cfg, s, schemas, id, hash, ui ? "summary" : "full", 201, out, e);
    bc_string_free(&raw_summary);
    bc_json_free(&index);
    bc_comparison_result_free(&result);
    return status;
}

static BcStatus item_page(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req, const char *id,
                          const char *kind, PGresult *saved, BcApiResponse *out, BcError *e) {
    size_t which = 3;
    for (size_t i = 0; i < 3; i++)
        if (!strcmp(kind, item_kinds[i]))
            which = i;
    if (which == 3 || req->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "COMPARISON_PAGE_LIMIT_OR_KIND_INVALID");
    char prefix[120];
    int pn = snprintf(prefix, sizeof(prefix), "cmp1:%s:%s:", PQgetvalue(saved, 0, 6), kind);
    if (pn < 0 || (size_t)pn >= sizeof(prefix))
        return bc_api_error(e, BC_INTERNAL_ERROR, "COMPARISON_CURSOR_FORMAT");
    long after = -1;
    if (req->cursor) {
        if (strncmp(req->cursor, prefix, (size_t)pn))
            return bc_api_error(e, BC_INVALID_INPUT, "COMPARISON_CURSOR_INVALID");
        const char *n = req->cursor + pn;
        if (!*n || strlen(n) > 6 || (n[0] == '0' && n[1]))
            return bc_api_error(e, BC_INVALID_INPUT, "COMPARISON_CURSOR_INVALID");
        for (const char *c = n; *c; c++)
            if (*c < '0' || *c > '9')
                return bc_api_error(e, BC_INVALID_INPUT, "COMPARISON_CURSOR_INVALID");
        after = strtol(n, NULL, 10);
        if (after > 499999)
            return bc_api_error(e, BC_INVALID_INPUT, "COMPARISON_CURSOR_INVALID");
    }
    size_t limit = req->limit ? req->limit : 50;
    char offset[32], count[16];
    (void)snprintf(offset, sizeof(offset), "%ld", after);
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *p[] = {s->workspace, id, kind, offset, count};
    PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(
        s,
        "SELECT ordinal::text,octet_length(raw)::text,raw_sha256 "
        "FROM carbon.comparison_items WHERE workspace_id=$1::uuid AND comparison_id=$2::uuid AND kind=$3 "
        "AND ordinal>$4::int ORDER BY ordinal LIMIT $5::int",
        5, p, &rows, e);
    size_t n = status == BC_OK ? (size_t)PQntuples(rows) : 0;
    size_t included = n > limit ? limit : n, size = 0;
    for (size_t i = 0; status == BC_OK && i < included; i++) {
        unsigned long len = strtoul(PQgetvalue(rows, (int)i, 1), NULL, 10);
        if (len > PAGE_BYTES || size > PAGE_BYTES - len)
            status = bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_PAGE_BYTES");
        else
            size += len;
    }
    yyjson_mut_doc *d = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    bool ok = v && items && bc_api_put_string(d, v, "comparison_id", id) &&
              bc_api_put_string(d, v, "comparison_hash", PQgetvalue(saved, 0, 6)) &&
              bc_api_put_string(d, v, "kind", kind) && yyjson_mut_obj_add_val(d, v, "items", items);
    if (status == BC_OK && !ok)
        status = bc_api_error(e, BC_OUT_OF_MEMORY, "COMPARISON_MEMORY");
    for (size_t i = 0; status == BC_OK && i < included; i++) {
        const char *pin[] = {s->workspace, id, kind, PQgetvalue(rows, (int)i, 0)};
        PGresult *r = NULL;
        status = bc_api_db_query(s,
                                 "SELECT raw FROM carbon.comparison_items WHERE workspace_id=$1::uuid "
                                 "AND comparison_id=$2::uuid AND kind=$3 AND ordinal=$4::int",
                                 4, pin, &r, e);
        size_t len = 0;
        unsigned char *raw = status == BC_OK && PQntuples(r) == 1
                                 ? PQunescapeBytea((unsigned char *)PQgetvalue(r, 0, 0), &len)
                                 : NULL;
        char hash[65];
        if (status == BC_OK)
            status = raw ? bc_sha256(raw, len, hash, e)
                         : bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_ROW_MISSING");
        if (status == BC_OK && (len != strtoul(PQgetvalue(rows, (int)i, 1), NULL, 10) ||
                                strcmp(hash, PQgetvalue(rows, (int)i, 2))))
            status = bc_api_error(e, BC_STORAGE_FAILURE, "COMPARISON_ROW_INTEGRITY");
        BcJson item = {0};
        if (status == BC_OK)
            status = bc_json_parse(&bc_system_allocator, (const char *)raw, len, NULL, &item, e);
        if (status == BC_OK &&
            !yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, yyjson_doc_get_root(item.doc))))
            status = bc_api_error(e, BC_OUT_OF_MEMORY, "COMPARISON_MEMORY");
        bc_json_free(&item);
        PQfreemem(raw);
        PQclear(r);
    }
    BcJson index = {0};
    if (status == BC_OK)
        status = bc_api_bytea_json(saved, 0, 12, &index, e);
    const char *const counts[] = {"coverage_alignment_count", "omitted_baseline_scope_count",
                                  "omitted_alternative_scope_count"};
    /* The named summary counter is copied to the page's single total. */
    if (status == BC_OK) {
        yyjson_val *total = yyjson_obj_get(yyjson_doc_get_root(index.doc), counts[which]);
        ok = total && yyjson_mut_obj_put(v, yyjson_mut_str(d, "total_items"), yyjson_val_mut_copy(d, total));
        if (n > limit) {
            char next[160];
            (void)snprintf(next, sizeof(next), "%s%s", prefix, PQgetvalue(rows, (int)included - 1, 0));
            ok = ok && bc_api_put_string(d, v, "next_cursor", next);
        } else
            ok = ok && yyjson_mut_obj_add_null(d, v, "next_cursor");
        if (!ok)
            status = bc_api_error(e, BC_OUT_OF_MEMORY, "COMPARISON_MEMORY");
    }
    BcString wire = {0};
    if (status == BC_OK)
        status = bc_api_serialize(d, &wire, e);
    if (status == BC_OK && wire.len > PAGE_BYTES)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "COMPARISON_PAGE_BYTES");
    if (status == BC_OK)
        status = bc_api_mut_response_for(schemas, "ui", "ComparisonItemPage", d, 200, out, e);
    if (status == BC_OK)
        status = response_tag(out, e);
    bc_string_free(&wire);
    bc_json_free(&index);
    yyjson_mut_doc_free(d);
    PQclear(rows);
    return status;
}
BcStatus bc_api_comparison_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                const BcApiRequest *req, const char *id, const char *kind, BcApiResponse *out,
                                BcError *e) {
    if (!kind || !strcmp(kind, "full") || !strcmp(kind, "diff"))
        return saved_response(cfg, s, schemas, id, NULL, kind ? kind : "summary", 200, out, e);
    PGresult *r = NULL;
    BcStatus status = row_access(s, id, &r, e);
    if (status == BC_OK)
        status = item_page(s, schemas, req, id, kind, r, out, e);
    PQclear(r);
    return status;
}
