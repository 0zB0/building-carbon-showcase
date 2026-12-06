#include "history.h"
#include "internal.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *namespace_name, *state, *scenario, *since, *cursor;
    size_t limit;
    char hash[65];
} Filter;
static BcStatus sql(BcStore *s, const char *query, int n, const char *const *p, PGresult **out, BcError *e) {
    *out = PQexecParams(s->connection, query, n, NULL, p, NULL, NULL, 0);
    if (!*out || (PQresultStatus(*out) != PGRES_TUPLES_OK && PQresultStatus(*out) != PGRES_COMMAND_OK)) {
        PQclear(*out);
        *out = NULL;
        return bc_api_error(e, BC_STORAGE_FAILURE, "HISTORY_STORE_UNAVAILABLE");
    }
    return BC_OK;
}
static BcStatus filters(BcSchemaRegistry *schemas, const BcApiRequest *req, const char *kind, Filter *f,
                        BcError *e) {
    *f = (Filter){.namespace_name = "all", .limit = req->limit ? req->limit : 50, .cursor = req->cursor};
    bool seen[6] = {false};
    if (f->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
    for (size_t i = 0; i < req->query_count; i++) {
        const char *name = req->queries[i].name, *value = req->queries[i].value;
        size_t index;
        if (!name || !value)
            return bc_api_error(e, BC_INVALID_INPUT, "HISTORY_FILTER_INVALID");
        if (!strcmp(name, "namespace"))
            index = 0;
        else if (!strcmp(name, "state"))
            index = 1;
        else if (!strcmp(name, "scenario_revision_id"))
            index = 2;
        else if (!strcmp(name, "created_since"))
            index = 3;
        else if (!strcmp(name, "cursor"))
            index = 4;
        else if (!strcmp(name, "limit"))
            index = 5;
        else
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
        if (seen[index])
            return bc_api_error(e, BC_INVALID_INPUT, "DUPLICATE_QUERY");
        seen[index] = true;
        if (index == 0)
            f->namespace_name = value;
        else if (index == 1)
            f->state = value;
        else if (index == 2)
            f->scenario = value;
        else if (index == 3)
            f->since = value;
        else if (index == 4)
            f->cursor = value;
        else {
            size_t parsed_limit = 0;
            if (!*value)
                return bc_api_error(e, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
            for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
                if (*p < '0' || *p > '9' || parsed_limit > 200)
                    return bc_api_error(e, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
                parsed_limit = parsed_limit * 10 + (size_t)(*p - '0');
            }
            if (!parsed_limit || parsed_limit > 200)
                return bc_api_error(e, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
            f->limit = parsed_limit;
        }
    }
    if (strcmp(f->namespace_name, "all") && strcmp(f->namespace_name, "base") &&
        strcmp(f->namespace_name, "whole_life_inputs_0_3"))
        return bc_api_error(e, BC_INVALID_INPUT, "HISTORY_NAMESPACE_INVALID");
    if ((f->state && strlen(f->state) > 80) || (f->scenario && !bc_api_identifier(f->scenario)) ||
        (f->since && strlen(f->since) > 64))
        return bc_api_error(e, BC_INVALID_INPUT, "HISTORY_FILTER_INVALID");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        v && bc_api_put_string(d, v, "kind", kind) && bc_api_put_string(d, v, "namespace", f->namespace_name);
    const char *keys[] = {"state", "scenario_revision_id", "created_since"},
               *values[] = {f->state, f->scenario, f->since};
    for (size_t i = 0; ok && i < 3; i++)
        ok = values[i] ? bc_api_put_string(d, v, keys[i], values[i]) : yyjson_mut_obj_add_null(d, v, keys[i]);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    BcString bytes = {0}, canonical = {0};
    BcJson parsed = {0};
    BcStatus status =
        ok ? bc_api_serialize(d, &bytes, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "HISTORY_MEMORY");
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &parsed, e);
    if (status == BC_OK && f->since)
        status = bc_schema_validate(schemas, "base", "UtcTimestamp",
                                    yyjson_obj_get(yyjson_doc_get_root(parsed.doc), "created_since"), e);
    if (status == BC_OK)
        status = bc_canonical_encode(&bc_system_allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(parsed.doc),
                                     NULL, &canonical, e);
    if (status == BC_OK)
        status = bc_sha256(canonical.data, canonical.len, f->hash, e);
    bc_string_free(&bytes);
    bc_string_free(&canonical);
    bc_json_free(&parsed);
    yyjson_mut_doc_free(d);
    return status;
}
static const char calculation[] =
    "SELECT c.snapshot_id id,COALESCE(to_jsonb(c)->>'namespace','base') ns,(m.v->>'created_at')::timestamptz "
    "created_at,m.v->>'state' "
    "state,c.result_hash content_hash,c.scenario_revision_id "
    "scenario_id,c.scenario_hash,CASE WHEN COALESCE(to_jsonb(c)->>'namespace','base')='base' THEN "
    "'CalculationSnapshot' ELSE 'ExtendedCalculationSnapshot' END result_kind,c.snapshot_id "
    "result_id,c.result_hash result_hash,'calculation'::text access_kind,c.job_id access_id "
    "FROM carbon.calculation_snapshots c CROSS JOIN LATERAL(SELECT convert_from(c.summary,'UTF8')::jsonb v "
    "OFFSET 0)m WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid";
static const char imports[] =
    "SELECT i.import_id id,'base'::text ns,j.created_at,CASE WHEN r.import_id IS NOT NULL THEN 'committed' "
    "WHEN p.import_id IS NOT NULL AND i.expires_at<=statement_timestamp() THEN 'expired' WHEN p.import_id IS "
    "NOT NULL THEN CASE WHEN p.committable THEN 'ready' ELSE 'blocked' END WHEN j.status='running' THEN "
    "'preparing' ELSE j.status END state,coalesce(r.dataset_hash,p.preview_hash,j.input_hash) "
    "content_hash,NULL::uuid scenario_id,NULL::text scenario_hash,CASE WHEN r.import_id IS NOT NULL THEN "
    "'DatasetManifest' WHEN p.import_id IS NOT NULL THEN 'ImportPreview' ELSE NULL END result_kind,CASE WHEN "
    "r.import_id IS NOT NULL THEN r.dataset_revision_id WHEN p.import_id IS NOT NULL THEN i.import_id ELSE "
    "NULL END result_id,coalesce(r.dataset_hash,p.preview_hash) result_hash,'base_import'::text "
    "access_kind,i.import_id access_id "
    "FROM carbon.base_import_intents i JOIN carbon.jobs j "
    "ON(j.workspace_id,j.project_id,j.id)=(i.workspace_id,i.project_id,i.prepare_job_id) LEFT JOIN "
    "carbon.base_import_prepares p "
    "ON(p.workspace_id,p.project_id,p.import_id)=(i.workspace_id,i.project_id,i.import_id) LEFT JOIN "
    "carbon.base_import_receipts r "
    "ON(r.workspace_id,r.project_id,r.import_id)=(i.workspace_id,i.project_id,i.import_id) WHERE "
    "i.workspace_id=$1::uuid AND i.project_id=$2::uuid";
static const char jobs[] =
    "SELECT j.id,CASE WHEN j.kind='whole_life_calculation' THEN 'whole_life_inputs_0_3' WHEN j.kind='report' "
    "THEN COALESCE(report.namespace,'base') ELSE 'base' END ns,j.created_at,j.status state,j.input_hash "
    "content_hash,coalesce(c.scenario_revision_id,edge.target_id,report.scenario_revision_id) "
    "scenario_id,coalesce(c.scenario_hash,edge.target_hash,report.scenario_hash) "
    "scenario_hash,result.v->>'resource_type' "
    "result_kind,(result.v->>'resource_id')::uuid result_id,result.v->>'content_hash' result_hash,CASE "
    "j.kind WHEN 'calculation' THEN 'calculation' WHEN 'whole_life_calculation' THEN 'calculation' WHEN "
    "'import_prepare' THEN 'base_import' WHEN "
    "'import_commit' THEN 'base_import' WHEN 'quantity_prepare' THEN 'quantity' WHEN 'mapping_preview' THEN "
    "'mapping' WHEN 'mapping_commit' THEN 'mapping' WHEN 'report' THEN 'report_job' END access_kind,CASE "
    "j.kind WHEN 'import_prepare' THEN i.import_id WHEN 'import_commit' THEN ic.import_id ELSE j.id END "
    "access_id "
    "FROM carbon.jobs j LEFT JOIN carbon.calculation_job_inputs c "
    "ON(c.workspace_id,c.project_id,c.job_id)=(j.workspace_id,j.project_id,j.id) LEFT JOIN "
    "carbon.base_import_intents i "
    "ON(i.workspace_id,i.project_id,i.prepare_job_id)=(j.workspace_id,j.project_id,j.id) LEFT JOIN "
    "carbon.base_import_commits ic "
    "ON(ic.workspace_id,ic.project_id,ic.job_id)=(j.workspace_id,j.project_id,j.id) LEFT JOIN LATERAL(SELECT "
    "target_id,target_hash FROM carbon.record_edges WHERE workspace_id=j.workspace_id AND "
    "project_id=j.project_id AND source_namespace='base' AND source_kind='MappingJobInput' AND "
    "source_id=j.id AND relation='selected_scenario' AND target_namespace='base' AND "
    "target_kind='ScenarioRevision' LIMIT 1)edge ON true LEFT JOIN LATERAL(SELECT CASE WHEN "
    "j.status='succeeded' AND octet_length(j.result)<=4096 THEN convert_from(j.result,'UTF8')::jsonb ELSE "
    "NULL END v)result ON true %s WHERE j.workspace_id=$1::uuid AND j.project_id=$2::uuid AND j.kind "
    "IN('quantity_prepare','mapping_preview','mapping_commit','calculation','whole_life_calculation','import_"
    "prepare','import_commit',"
    "'report')";
static const char whole_life_imports[] =
    "SELECT i.id,'whole_life_inputs_0_3'::text ns,i.created_at,CASE WHEN c.id IS NOT NULL THEN 'committed' "
    "WHEN i.expires_at<=statement_timestamp() THEN 'expired' WHEN p.id IS NOT NULL THEN CASE WHEN "
    "p.issue_count>0 THEN 'blocked' ELSE 'prepared' END ELSE j.status END "
    "state,coalesce(c.resource_hash,p.preview_hash,j.input_hash) content_hash,b.scenario_revision_id "
    "scenario_id,b.scenario_hash,CASE WHEN c.id IS NOT NULL THEN 'ExtensionResourceRevision' WHEN p.id IS "
    "NOT NULL THEN 'ExtensionImportPreview' ELSE NULL END result_kind,CASE WHEN c.id IS NOT NULL THEN "
    "c.resource_id WHEN p.id IS NOT NULL THEN i.id ELSE NULL END "
    "result_id,coalesce(c.resource_hash,p.preview_hash) result_hash,'whole_life_import'::text "
    "access_kind,i.id access_id FROM carbon.whole_life_imports i JOIN carbon.jobs j "
    "ON(j.workspace_id,j.project_id,j.id)=(i.workspace_id,i.project_id,i.job_id) JOIN "
    "carbon.calculation_snapshots b "
    "ON(b.workspace_id,b.project_id,b.snapshot_id)=(i.workspace_id,i.project_id,i.base_snapshot_id) LEFT "
    "JOIN carbon.whole_life_import_prepares p "
    "ON(p.workspace_id,p.project_id,p.id)=(i.workspace_id,i.project_id,i.id) LEFT JOIN "
    "carbon.whole_life_import_commits c "
    "ON(c.workspace_id,c.project_id,c.id)=(i.workspace_id,i.project_id,i.id) WHERE i.workspace_id=$1::uuid "
    "AND i.project_id=$2::uuid";
static const char whole_life_import_jobs[] =
    "SELECT j.id,'whole_life_inputs_0_3'::text ns,j.created_at,j.status state,j.input_hash "
    "content_hash,b.scenario_revision_id scenario_id,b.scenario_hash,CASE WHEN j.status='succeeded' THEN "
    "'ExtensionImportPreview' ELSE NULL END result_kind,CASE WHEN j.status='succeeded' THEN i.id ELSE NULL "
    "END result_id,CASE WHEN j.status='succeeded' THEN p.preview_hash ELSE NULL END "
    "result_hash,'whole_life_import'::text access_kind,i.id access_id FROM carbon.jobs j JOIN "
    "carbon.whole_life_imports i ON(i.workspace_id,i.project_id,i.job_id)=(j.workspace_id,j.project_id,j.id) "
    "JOIN carbon.calculation_snapshots b "
    "ON(b.workspace_id,b.project_id,b.snapshot_id)=(i.workspace_id,i.project_id,i.base_snapshot_id) LEFT "
    "JOIN carbon.whole_life_import_prepares p "
    "ON(p.workspace_id,p.project_id,p.id)=(i.workspace_id,i.project_id,i.id) WHERE j.workspace_id=$1::uuid "
    "AND j.project_id=$2::uuid AND j.kind='whole_life_import_prepare'";
static const char reports[] =
    "SELECT r.id,COALESCE(to_jsonb(c)->>'namespace','base') ns,r.created_at,m.v->>'status' "
    "state,r.state_hash "
    "content_hash,c.scenario_revision_id scenario_id,c.scenario_hash,'PublishedReport'::text "
    "result_kind,r.id result_id,r.state_hash result_hash,'report'::text access_kind,r.id access_id FROM "
    "carbon.report_states r JOIN carbon.calculation_snapshots c "
    "ON(c.workspace_id,c.project_id,c.snapshot_id,c.result_hash)=(r.workspace_id,r.project_id,r.snapshot_id,"
    "r.result_hash) CROSS JOIN LATERAL(SELECT convert_from(r.raw,'UTF8')::jsonb v OFFSET 0)m WHERE "
    "r.workspace_id=$1::uuid AND r.project_id=$2::uuid";
static BcStatus candidate_sql(BcStore *s, const char *kind, char out[8192], BcError *e) {
    PGresult *r = NULL;
    BcStatus status = sql(s,
                          "SELECT to_regclass('carbon.report_states') IS NOT "
                          "NULL,to_regclass('carbon.whole_life_imports') IS NOT NULL",
                          0, NULL, &r, e);
    bool report_ready = status == BC_OK && !strcmp(PQgetvalue(r, 0, 0), "t");
    bool import_ready = status == BC_OK && !strcmp(PQgetvalue(r, 0, 1), "t");
    PQclear(r);
    if (status != BC_OK)
        return status;
    const char *source = !strcmp(kind, "calculations") ? calculation
                         : !strcmp(kind, "imports")    ? imports
                         : !strcmp(kind, "reports")    ? reports
                                                       : NULL;
    char job_sql[4096];
    if (!strcmp(kind, "reports") && !report_ready)
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "REPORT_HISTORY_STORE_UNAVAILABLE");
    if (!strcmp(kind, "jobs")) {
        int n =
            snprintf(job_sql, sizeof(job_sql), jobs,
                     report_ready ? "LEFT JOIN LATERAL(SELECT "
                                    "rc.scenario_revision_id,rc.scenario_hash,COALESCE(to_jsonb(rc)->>'"
                                    "namespace','base') AS namespace FROM "
                                    "carbon.report_job_inputs ri JOIN carbon.calculation_snapshots rc "
                                    "ON(rc.workspace_id,rc.project_id,rc.snapshot_id,rc.result_hash)=(ri."
                                    "workspace_id,ri.project_id,ri.snapshot_id,ri.result_hash) WHERE "
                                    "(ri.workspace_id,ri.project_id,ri.job_id)=(j.workspace_id,j.project_id,"
                                    "j.id))report ON true"
                                  : "LEFT JOIN LATERAL(SELECT NULL::uuid scenario_revision_id,NULL::text "
                                    "scenario_hash,'base'::text AS namespace)report ON true");
        if (n < 0 || (size_t)n >= sizeof(job_sql))
            return bc_api_error(e, BC_INTERNAL_ERROR, "HISTORY_QUERY_LIMIT");
        source = job_sql;
    }
    if (!source)
        return bc_api_error(e, BC_INVALID_INPUT, "HISTORY_KIND_INVALID");
    char combined[6144];
    if (import_ready && (!strcmp(kind, "imports") || !strcmp(kind, "jobs"))) {
        int combined_n = snprintf(combined, sizeof(combined), "%s UNION ALL %s", source,
                                  !strcmp(kind, "imports") ? whole_life_imports : whole_life_import_jobs);
        if (combined_n < 0 || (size_t)combined_n >= sizeof(combined))
            return bc_api_error(e, BC_INTERNAL_ERROR, "HISTORY_QUERY_LIMIT");
        source = combined;
    }
    int n = snprintf(
        out, 8192,
        "WITH candidate AS(%s), selected AS MATERIALIZED(SELECT * FROM candidate WHERE ($3='all' OR "
        "ns=$3) AND($4::text IS NULL OR state=$4) AND($5::uuid IS NULL OR scenario_id=$5::uuid) "
        "AND($6::timestamptz IS NULL OR created_at>=$6::timestamptz) AND access_id IS NOT NULL AND "
        "carbon.history_access($1::uuid,$2::uuid,$7,$8,access_kind,access_id) ORDER BY created_at "
        "DESC,id DESC,ns DESC LIMIT 10001), encoded AS(SELECT *,row_number() OVER(ORDER BY "
        "created_at DESC,id DESC,ns DESC)-1 "
        "ordinal,jsonb_build_object('namespace',ns,'kind',$9::text,'id',id::text,'project_id',$2::"
        "text,'created_at',to_char(created_at AT TIME ZONE "
        "'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'),'state',state,'content_hash',content_hash,'"
        "related_scenario_revision_ref',CASE WHEN scenario_id IS NULL THEN NULL ELSE "
        "jsonb_build_object('id',scenario_id::text,'content_hash',scenario_hash) "
        "END,'result_ref',CASE WHEN result_id IS NULL THEN NULL ELSE "
        "jsonb_build_object('kind',result_kind,'id',result_id::text,'content_hash',result_hash) "
        "END)::text raw FROM selected) SELECT "
        "raw,ordinal::text,id::text,ns,access_kind,access_id::text FROM encoded ORDER BY encoded.ordinal",
        source);
    return n > 0 && (size_t)n < 8192 ? BC_OK : bc_api_error(e, BC_INTERNAL_ERROR, "HISTORY_QUERY_LIMIT");
}
static BcStatus view_digest(PGresult *rows, char hash[65], size_t *bytes, BcError *e) {
    *bytes = 0;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "HISTORY_MEMORY");
    bool ok = EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1;
    for (int i = 0; ok && i < PQntuples(rows); i++) {
        size_t length = (size_t)PQgetlength(rows, i, 0);
        if (length > 4096 || *bytes > 8388608 - length) {
            EVP_MD_CTX_free(ctx);
            return bc_api_error(e, BC_RESOURCE_LIMIT, "HISTORY_VIEW_BYTE_LIMIT");
        }
        *bytes += length;
        unsigned char prefix[4] = {(unsigned char)(length >> 24), (unsigned char)(length >> 16),
                                   (unsigned char)(length >> 8), (unsigned char)length};
        ok = EVP_DigestUpdate(ctx, prefix, sizeof(prefix)) == 1 &&
             EVP_DigestUpdate(ctx, PQgetvalue(rows, i, 0), length) == 1;
    }
    unsigned char digest[32];
    unsigned n = 0;
    ok = ok && EVP_DigestFinal_ex(ctx, digest, &n) == 1 && n == 32;
    EVP_MD_CTX_free(ctx);
    if (!ok)
        return bc_api_error(e, BC_INTERNAL_ERROR, "HISTORY_HASH_FAILED");
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; i++) {
        hash[i * 2] = hex[digest[i] >> 4];
        hash[i * 2 + 1] = hex[digest[i] & 15u];
    }
    hash[64] = 0;
    return BC_OK;
}
/* Only bounded metadata rows cross the database boundary. Build the exact view
 * once before deciding whether an unchanged alive snapshot can be reused; idle
 * polling therefore performs no staging item inserts or deletes. */
static BcStatus snapshot(BcStore *s, const char *project, const char *kind, const Filter *f, char id[37],
                         BcError *e) {
    PGresult *r = NULL, *rows = NULL;
    BcStatus status = sql(s, "SELECT pg_advisory_xact_lock(hashtextextended($1||':'||$2||':'||$3,1840918))",
                          3, (const char *[]){s->workspace, s->issuer, s->subject}, &r, e);
    PQclear(r);
    r = NULL;
    if (status == BC_OK)
        status = sql(
            s,
            "DELETE FROM carbon.history_snapshots WHERE(workspace_id,project_id,id) IN(SELECT "
            "workspace_id,project_id,id FROM carbon.history_snapshots WHERE workspace_id=$1::uuid AND "
            "actor_iss=$2 AND actor_sub=$3 AND expires_at<=clock_timestamp() ORDER BY created_at LIMIT 4)",
            3, (const char *[]){s->workspace, s->issuer, s->subject}, &r, e);
    PQclear(r);
    r = NULL;
    char query[8192];
    if (status == BC_OK)
        status = candidate_sql(s, kind, query, e);
    const char *singular = !strcmp(kind, "calculations") ? "calculation"
                           : !strcmp(kind, "imports")    ? "import"
                           : !strcmp(kind, "reports")    ? "report"
                                                         : "job";
    const char *select[] = {s->workspace, project,   f->namespace_name, f->state, f->scenario,
                            f->since,     s->issuer, s->subject,        singular};
    if (status == BC_OK)
        status = sql(s, query, 9, select, &rows, e);
    size_t bytes = 0;
    char digest[65] = {0}, count[16] = {0}, byte_count[16] = {0};
    if (status == BC_OK && PQntuples(rows) > 10000)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "HISTORY_VIEW_ITEM_LIMIT");
    if (status == BC_OK)
        status = view_digest(rows, digest, &bytes, e);
    if (status == BC_OK) {
        (void)snprintf(count, sizeof(count), "%d", PQntuples(rows));
        (void)snprintf(byte_count, sizeof(byte_count), "%zu", bytes);
    }
    const char *reuse[] = {s->workspace, project, s->issuer, s->subject, kind, f->hash, digest};
    if (status == BC_OK)
        status =
            sql(s,
                "SELECT id::text FROM carbon.history_snapshots WHERE workspace_id=$1::uuid AND "
                "project_id=$2::uuid AND actor_iss=$3 AND actor_sub=$4 AND kind=$5 AND filter_hash=$6 AND "
                "view_hash=$7 AND expires_at>clock_timestamp() ORDER BY created_at DESC,id DESC LIMIT 1",
                7, reuse, &r, e);
    bool existing = status == BC_OK && PQntuples(r) > 0;
    if (existing)
        (void)snprintf(id, 37, "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    r = NULL;
    if (status == BC_OK && !existing)
        status = bc_api_new_id(id, e);
    const char *create[] = {s->workspace, project, id,     s->issuer, s->subject,
                            kind,         f->hash, digest, count,     byte_count};
    if (status == BC_OK && !existing)
        status = sql(
            s,
            "INSERT INTO "
            "carbon.history_snapshots(workspace_id,project_id,id,actor_iss,actor_sub,kind,filter_hash,view_"
            "hash,item_count,byte_count) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5,$6,$7,$8,$9::int,$10::int)",
            10, create, &r, e);
    PQclear(r);
    r = NULL;
    for (int start = 0; status == BC_OK && !existing && start < PQntuples(rows); start += 128) {
        char insert[32768];
        int length = snprintf(insert, sizeof(insert),
                              "INSERT INTO "
                              "carbon.history_snapshot_items(workspace_id,project_id,snapshot_id,ordinal,"
                              "item_id,namespace,access_kind,access_id,raw) VALUES ");
        const char *values[3 + 128 * 6] = {s->workspace, project, id};
        int n = 3;
        for (int offset = 0; offset < 128 && start + offset < PQntuples(rows); offset++) {
            int first = n + 1;
            int written =
                snprintf(insert + (size_t)length, sizeof(insert) - (size_t)length,
                         "%s($1::uuid,$2::uuid,$3::uuid,$%d::int,$%d::uuid,$%d,$%d,$%d::uuid,convert_to($%d::"
                         "text,'UTF8'))",
                         offset ? "," : "", first, first + 1, first + 2, first + 3, first + 4, first + 5);
            if (written < 0 || (size_t)written >= sizeof(insert) - (size_t)length) {
                status = bc_api_error(e, BC_INTERNAL_ERROR, "HISTORY_QUERY_LIMIT");
                break;
            }
            length += written;
            for (int column = 1; column < 6; column++)
                values[n++] = PQgetvalue(rows, start + offset, column);
            values[n++] = PQgetvalue(rows, start + offset, 0);
        }
        if (status == BC_OK)
            status = sql(s, insert, n, values, &r, e);
        PQclear(r);
        r = NULL;
    }
    PQclear(rows);
    if (status == BC_OK)
        status = sql(s,
                     "DELETE FROM carbon.history_snapshots WHERE(workspace_id,project_id,id) IN(SELECT "
                     "workspace_id,project_id,id FROM carbon.history_snapshots WHERE workspace_id=$1::uuid "
                     "AND actor_iss=$2 AND actor_sub=$3 ORDER BY created_at DESC,id DESC OFFSET 16 LIMIT 4)",
                     3, (const char *[]){s->workspace, s->issuer, s->subject}, &r, e);
    PQclear(r);
    r = NULL;
    if (status == BC_OK)
        status = sql(s,
                     "DELETE FROM carbon.history_snapshots WHERE(workspace_id,project_id,id) IN(SELECT "
                     "workspace_id,project_id,id FROM carbon.history_snapshots WHERE workspace_id=$1::uuid "
                     "AND project_id=$2::uuid AND actor_iss=$3 AND actor_sub=$4 AND kind=$5 ORDER BY "
                     "created_at DESC,id DESC OFFSET 4 LIMIT 4)",
                     5, reuse, &r, e);
    PQclear(r);
    return status;
}
static BcStatus cursor(const char *value, const Filter *f, char id[37], int *after, BcError *e) {
    *after = -1;
    if (!value || !*value)
        return BC_OK;
    if (strlen(value) < 109 || strlen(value) > 1024 || strncmp(value, "hist1:", 6) || value[42] != ':' ||
        value[107] != ':')
        return bc_api_error(e, BC_CONFLICT, "HISTORY_PAGE_INVALID");
    memcpy(id, value + 6, 36);
    id[36] = 0;
    if (!bc_api_identifier(id) || memcmp(value + 43, f->hash, 64))
        return bc_api_error(e, BC_CONFLICT, "HISTORY_PAGE_CHANGED");
    const char *n = value + 108;
    size_t length = strlen(n);
    if (!length || length > 5 || (length > 1 && *n == '0'))
        return bc_api_error(e, BC_CONFLICT, "HISTORY_PAGE_INVALID");
    unsigned number = 0;
    for (size_t i = 0; i < length; i++) {
        if (n[i] < '0' || n[i] > '9')
            return bc_api_error(e, BC_CONFLICT, "HISTORY_PAGE_INVALID");
        number = number * 10 + (unsigned)(n[i] - '0');
    }
    if (number >= 10000)
        return bc_api_error(e, BC_CONFLICT, "HISTORY_PAGE_INVALID");
    *after = (int)number;
    return BC_OK;
}
BcStatus bc_api_history(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req, const char *project,
                        const char *kind, BcApiResponse *out, BcError *e) {
    if (!s || !s->authorized || !req || !schemas || !out || !kind || !bc_api_identifier(project))
        return bc_api_error(e, BC_INVALID_INPUT, "HISTORY_ARGUMENT");
    Filter f;
    BcStatus status = filters(schemas, req, kind, &f, e);
    PGresult *r = NULL;
    const char *p[] = {s->workspace, project};
    if (status == BC_OK)
        status =
            sql(s, "SELECT 1 FROM carbon.projects WHERE workspace_id=$1::uuid AND id=$2::uuid", 2, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(r);
    r = NULL;
    /* Existing EXT result records require an authoritative typed metadata and
     * provenance index before they can be listed; never claim an empty history
     * by guessing state/source pins from a large embedded calculation JSON. */
    if (status == BC_OK && strcmp(f.namespace_name, "base")) {
        const char *types = !strcmp(kind, "calculations") ? "{ExtendedCalculationSnapshot}"
                            : !strcmp(kind, "imports")    ? "{ExtensionImportPreview}"
                            : !strcmp(kind, "reports")    ? "{ExtendedPublishedReport,PublishedReport}"
                                                          : "{ExtensionJob,Job}";
        status = sql(s,
                     "SELECT 1 FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
                     "namespace='whole_life' AND kind=ANY($3::text[]) LIMIT 1",
                     3, (const char *[]){s->workspace, project, types}, &r, e);
    }
    if (status == BC_OK && r && PQntuples(r))
        status = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "EXT_HISTORY_METADATA_UNAVAILABLE");
    PQclear(r);
    r = NULL;
    char id[37] = {0};
    int after = -1;
    if (status == BC_OK)
        status = cursor(f.cursor, &f, id, &after, e);
    if (status == BC_OK && after < 0)
        status = snapshot(s, project, kind, &f, id, e);
    const char *scope[] = {s->workspace, project, id, s->issuer, s->subject, kind, f.hash};
    if (status == BC_OK)
        status = sql(s,
                     "SELECT 1 FROM carbon.history_snapshots WHERE workspace_id=$1::uuid AND "
                     "project_id=$2::uuid AND id=$3::uuid AND actor_iss=$4 AND actor_sub=$5 AND kind=$6 AND "
                     "filter_hash=$7 AND expires_at>clock_timestamp() FOR SHARE",
                     7, scope, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_CONFLICT, "HISTORY_PAGE_EXPIRED");
    PQclear(r);
    r = NULL;
    char ordinal[16], limit[16];
    (void)snprintf(ordinal, sizeof(ordinal), "%d", after);
    (void)snprintf(limit, sizeof(limit), "%zu", f.limit + 1);
    const char *page[] = {scope[0], scope[1], scope[2], scope[3], scope[4], ordinal, limit};
    if (status == BC_OK)
        status =
            sql(s,
                "SELECT convert_from(raw,'UTF8'),ordinal::text FROM carbon.history_snapshot_items WHERE "
                "workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid AND ordinal>$6::int "
                "AND carbon.history_access($1::uuid,$2::uuid,$4,$5,access_kind,access_id) ORDER BY ordinal "
                "LIMIT $7::int",
                7, page, &r, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && items && yyjson_mut_obj_add_val(d, v, "items", items);
    size_t bytes = 0, included = 0;
    for (int i = 0; status == BC_OK && i < PQntuples(r) && (size_t)i < f.limit; i++) {
        size_t n = (size_t)PQgetlength(r, i, 0);
        if (n > 4096 || bytes > 4u * 1024u * 1024u - n) {
            status = bc_api_error(e, BC_RESOURCE_LIMIT, "HISTORY_PAGE_BYTE_LIMIT");
            break;
        }
        bytes += n;
        BcJson item = {0};
        status = bc_json_parse(&bc_system_allocator, PQgetvalue(r, i, 0), n, NULL, &item, e);
        if (status == BC_OK)
            status =
                bc_schema_validate(schemas, "whole_life", "HistoryItem", yyjson_doc_get_root(item.doc), e);
        if (status == BC_OK)
            ok = ok && yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, yyjson_doc_get_root(item.doc)));
        bc_json_free(&item);
        included++;
    }
    char token[120], next[140];
    (void)snprintf(token, sizeof(token), "hist1:%s:%s", id, f.hash);
    if (status == BC_OK && PQntuples(r) > (int)included && included) {
        (void)snprintf(next, sizeof(next), "%s:%s", token, PQgetvalue(r, (int)included - 1, 1));
        ok = ok && bc_api_put_string(d, v, "next_cursor", next);
    } else
        ok = ok && yyjson_mut_obj_add_null(d, v, "next_cursor");
    ok = ok && bc_api_put_string(d, v, "history_snapshot_token", token);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (status == BC_OK)
        status = ok ? bc_api_mut_response_for(schemas, "whole_life", "HistoryPage", d, 200, out, e)
                    : bc_api_error(e, BC_OUT_OF_MEMORY, "HISTORY_MEMORY");
    if (status == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    PQclear(r);
    yyjson_mut_doc_free(d);
    return status;
}
