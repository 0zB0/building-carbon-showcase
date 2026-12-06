#include "whole_life_import_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void wli_free(WliIntent *i) {
    if (i)
        bc_json_free(&i->options);
}
BcStatus wli_load(BcStore *s, const char *id, WliIntent *out, BcError *e) {
    *out = (WliIntent){0};
    if (!bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_NOT_FOUND");
    PGresult *r = NULL;
    BcStatus st =
        wl_sql(s,
               "SELECT "
               "i.project_id::text,i.job_id::text,i.artifact_id::text,i.source_sha256,i.source_length::text,"
               "i.base_snapshot_id::text,i.options,to_char(i.created_at AT TIME ZONE "
               "'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'),to_char(i.expires_at AT TIME ZONE "
               "'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'),(i.expires_at<=statement_timestamp())::text,p.sha256,"
               "p.byte_length::text,p.preview_hash,p.candidate_hash,c.resource_id::text,c.resource_hash FROM "
               "carbon.whole_life_imports i LEFT JOIN carbon.whole_life_import_prepares p "
               "ON(p.workspace_id,p.project_id,p.id)=(i.workspace_id,i.project_id,i.id) LEFT JOIN "
               "carbon.whole_life_import_commits c "
               "ON(c.workspace_id,c.project_id,c.id)=(i.workspace_id,i.project_id,i.id) WHERE "
               "i.workspace_id=$1::uuid AND i.id=$2::uuid ORDER BY i.project_id LIMIT 2",
               2, (const char *[]){s->workspace, id}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_IMPORT_NOT_FOUND");
    if (st == BC_OK) {
        (void)snprintf(out->project, sizeof(out->project), "%s", PQgetvalue(r, 0, 0));
        (void)snprintf(out->job, sizeof(out->job), "%s", PQgetvalue(r, 0, 1));
        (void)snprintf(out->source_id, sizeof(out->source_id), "%s", PQgetvalue(r, 0, 2));
        (void)snprintf(out->source.sha256, sizeof(out->source.sha256), "%s", PQgetvalue(r, 0, 3));
        out->source.byte_length = strtoull(PQgetvalue(r, 0, 4), NULL, 10);
        (void)snprintf(out->base_snapshot, sizeof(out->base_snapshot), "%s", PQgetvalue(r, 0, 5));
        st = bc_api_bytea_json(r, 0, 6, &out->options, e);
        (void)snprintf(out->created, sizeof(out->created), "%s", PQgetvalue(r, 0, 7));
        (void)snprintf(out->expires, sizeof(out->expires), "%s", PQgetvalue(r, 0, 8));
        out->expired = !strcmp(PQgetvalue(r, 0, 9), "true");
        out->prepared = !PQgetisnull(r, 0, 10);
        out->committed = !PQgetisnull(r, 0, 14);
        if (out->prepared) {
            (void)snprintf(out->preview.sha256, sizeof(out->preview.sha256), "%s", PQgetvalue(r, 0, 10));
            out->preview.byte_length = strtoull(PQgetvalue(r, 0, 11), NULL, 10);
            (void)snprintf(out->preview_hash, sizeof(out->preview_hash), "%s", PQgetvalue(r, 0, 12));
            (void)snprintf(out->candidate_hash, sizeof(out->candidate_hash), "%s", PQgetvalue(r, 0, 13));
        }
        if (out->committed) {
            (void)snprintf(out->resource_id, sizeof(out->resource_id), "%s", PQgetvalue(r, 0, 14));
            (void)snprintf(out->resource_hash, sizeof(out->resource_hash), "%s", PQgetvalue(r, 0, 15));
        }
    }
    PQclear(r);
    return st;
}
BcStatus wli_access(BcStore *s, const char *id, const WliIntent *i, BcError *e) {
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)i->source.byte_length);
    PGresult *r = NULL;
    BcStatus st =
        wl_sql(s,
               "WITH required(artifact_id,sha256,byte_length) AS(SELECT $4::uuid,$5,$6::bigint UNION SELECT "
               "artifact_id,sha256,byte_length FROM carbon.whole_life_import_sources WHERE "
               "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid),grants AS MATERIALIZED(SELECT "
               "artifact_id FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
               "AND actor_iss=$7 AND actor_sub=$8 AND active FOR SHARE) SELECT NOT EXISTS(SELECT 1 FROM "
               "required x LEFT JOIN carbon.artifacts a "
               "ON(a.workspace_id,a.project_id,a.id,a.sha256,a.byte_length)=($1::uuid,$2::uuid,x.artifact_id,"
               "x.sha256,x.byte_length) WHERE a.id IS NULL OR NOT(a.visibility='workspace_members' OR "
               "EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)))",
               8,
               (const char *[]){s->workspace, i->project, id, i->source_id, i->source.sha256, length,
                                s->issuer, s->subject},
               &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), "t")))
        st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    PQclear(r);
    char project[37];
    if (st == BC_OK)
        st = bc_calculation_snapshot_access(s, i->base_snapshot, project, e);
    if (st == BC_OK && strcmp(project, i->project))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_IMPORT_BASE_SCOPE");
    return st;
}
BcStatus bc_whole_life_import_job_access(BcStore *s, const char *job, BcError *e) {
    PGresult *r = NULL;
    char id[37] = {0};
    BcStatus st = wl_sql(s,
                         "SELECT id::text FROM carbon.whole_life_imports WHERE workspace_id=$1::uuid AND "
                         "job_id=$2::uuid ORDER BY project_id LIMIT 2",
                         2, (const char *[]){s->workspace, job}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    if (st == BC_OK)
        (void)snprintf(id, sizeof(id), "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    WliIntent i = {0};
    if (st == BC_OK)
        st = wli_load(s, id, &i, e);
    if (st == BC_OK)
        st = wli_access(s, id, &i, e);
    wli_free(&i);
    return st;
}
BcStatus wli_preview_read(const BcApiConfig *c, BcStore *s, BcSchemaRegistry *schemas, const char *id,
                          WliIntent *i, BcJson *out, BcError *e) {
    BcStatus st = wli_load(s, id, i, e);
    if (st == BC_OK)
        st = wli_access(s, id, i, e);
    if (st == BC_OK && !i->prepared)
        st = bc_api_error(e, BC_CONFLICT, "EXT_IMPORT_NOT_PREPARED");
    BcString bytes = {0};
    if (st == BC_OK)
        st = bc_artifact_read(c->artifacts, &i->preview, BC_WHOLE_LIFE_PREVIEW_BYTES, &bytes, e);
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, bytes.data, bytes.len, NULL, out, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionImportPreview",
                                yyjson_doc_get_root(out->doc), e);
    char hash[65];
    yyjson_val *v = yyjson_doc_get_root(out->doc);
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, v, "preview", hash, e);
    if (st == BC_OK && (strcmp(hash, i->preview_hash) || strcmp(wl_text(v, "preview_hash"), hash) ||
                        strcmp(wl_text(v, "id"), id) || strcmp(wl_text(v, "project_id"), i->project)))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_IMPORT_PREVIEW_INTEGRITY");
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, wl_get(v, "candidate"), "record",
                                 hash, e);
    if (st == BC_OK && strcmp(hash, i->candidate_hash))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_IMPORT_CANDIDATE_INTEGRITY");
    bc_string_free(&bytes);
    return st;
}
BcStatus wli_candidate_write(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                             const char *project, yyjson_val *options, yyjson_val *candidate,
                             BcApiResponse *out, BcError *e) {
    const char *type = wl_text(options, "resource_type");
    BcApiResponse current = {0};
    BcApiRequest read = {.method = "GET"};
    BcStatus st = !strcmp(type, "mapping_rules")
                      ? bc_api_mapping_resource_slot(s, schemas, &read, project, type, NULL, &current, e)
                      : bc_api_whole_life_resource_slot(s, schemas, &read, project, type, NULL, &current, e);
    BcJson slot = {0};
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, current.body.data, current.body.len, NULL, &slot, e);
    bc_api_response_free(&current);
    yyjson_val *v = yyjson_doc_get_root(slot.doc), *ref = wl_get(wl_get(v, "current_revision"), "revision");
    if (st == BC_OK && strcmp(wl_text(v, "slot_etag"), wl_text(options, "expected_slot_etag")))
        st = bc_api_error(e, BC_CONFLICT, "STALE_RESOURCE_SLOT");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    bool ok = root &&
              bc_api_put_string(d, root, "expected_slot_etag", wl_text(options, "expected_slot_etag")) &&
              yyjson_mut_obj_add_val(d, root, "expected_current_revision",
                                     ref ? yyjson_val_mut_copy(d, ref) : yyjson_mut_null(d)) &&
              yyjson_mut_obj_add_val(d, root, "replacement", yyjson_val_mut_copy(d, candidate)) &&
              bc_api_put_string(d, root, "reason", "Explicit acceptance of exact canonical import candidate");
    if (d)
        yyjson_mut_doc_set_root(d, root);
    BcJson body = {0};
    if (st == BC_OK)
        st = ok ? wl_freeze(d, &body, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    char path[250];
    (void)snprintf(path, sizeof(path), "/api/v1/extensions/whole-life-inputs/0.3.0/projects/%s/resources/%s",
                   project, type);
    BcApiRequest nested = *req;
    nested.method = "PUT";
    nested.path = path;
    if (st == BC_OK)
        st = !strcmp(type, "mapping_rules")
                 ? bc_api_mapping_resource_slot(s, schemas, &nested, project, type,
                                                yyjson_doc_get_root(body.doc), out, e)
                 : bc_api_whole_life_resource_slot(s, schemas, &nested, project, type,
                                                   yyjson_doc_get_root(body.doc), out, e);
    yyjson_mut_doc_free(d);
    bc_json_free(&body);
    bc_json_free(&slot);
    return st;
}
BcStatus wli_validate_candidate(BcStore *s, BcSchemaRegistry *schemas, const char *id, const WliIntent *i,
                                yyjson_val *candidate, PGresult **sources, BcError *e) {
    *sources = NULL;
    PGresult *r = PQexec(s->connection, "SAVEPOINT whole_life_import_validation");
    bool save = r && PQresultStatus(r) == PGRES_COMMAND_OK;
    PQclear(r);
    if (!save)
        return bc_api_error(e, BC_STORAGE_FAILURE, "EXT_IMPORT_VALIDATION_SAVEPOINT");
    char etag[68], path[250];
    (void)snprintf(etag, sizeof(etag), "\"%s\"",
                   wl_text(yyjson_doc_get_root(i->options.doc), "expected_slot_etag"));
    (void)snprintf(path, sizeof(path), "/api/v1/extensions/whole-life-inputs/0.3.0/projects/%s/resources/%s",
                   i->project, wl_text(yyjson_doc_get_root(i->options.doc), "resource_type"));
    BcApiRequest req = {.method = "PUT", .path = path, .idempotency_key = id, .if_match = etag};
    BcApiResponse out = {0};
    BcStatus st = wli_candidate_write(s, schemas, &req, i->project, yyjson_doc_get_root(i->options.doc),
                                      candidate, &out, e);
    BcJson record = {0};
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, out.body.data, out.body.len, NULL, &record, e);
    yyjson_val *v = yyjson_doc_get_root(record.doc);
    if (st == BC_OK)
        st = wl_sql(
            s,
            "WITH RECURSIVE selected(ns,kind,id,hash) AS(SELECT namespace,kind,id,content_hash FROM "
            "carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='whole_life' "
            "AND kind='ExtensionResourceRevision' AND id=$3::uuid AND content_hash=$4 UNION SELECT "
            "target_namespace,target_kind,target_id,target_hash FROM carbon.record_edges e JOIN selected x "
            "ON(x.ns,x.kind,x.id,x.hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE "
            "e.workspace_id=$1::uuid AND e.project_id=$2::uuid),required(id,hash) AS(SELECT "
            "p.artifact_id,p.sha256 FROM selected x JOIN carbon.whole_life_record_sources p "
            "ON(p.workspace_id,p.project_id,p.namespace,p.record_kind,p.record_id,p.record_hash)=($1::uuid,$"
            "2::uuid,x.ns,x.kind,x.id,x.hash) UNION SELECT "
            "(r.projection->>'source_document_id')::uuid,r.projection->>'source_content_hash' FROM selected "
            "x JOIN carbon.records r "
            "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=($1::uuid,$2::uuid,x.ns,"
            "x.kind,x.id,x.hash) WHERE r.namespace='base' AND r.kind='Evidence') SELECT DISTINCT "
            "a.id::text,a.sha256,a.byte_length::text FROM required x JOIN carbon.artifacts a "
            "ON(a.workspace_id,a.project_id,a.id,a.sha256)=($1::uuid,$2::uuid,x.id,x.hash) ORDER BY "
            "a.id::text LIMIT 20001",
            4, (const char *[]){s->workspace, i->project, wl_text(v, "id"), wl_text(v, "content_hash")},
            sources, e);
    if (st == BC_OK && PQntuples(*sources) > 20000)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_IMPORT_SOURCE_COUNT_LIMIT");
    BcError original = *e;
    r = PQexec(s->connection, "ROLLBACK TO SAVEPOINT whole_life_import_validation");
    bool rolled = r && PQresultStatus(r) == PGRES_COMMAND_OK;
    PQclear(r);
    r = PQexec(s->connection, "RELEASE SAVEPOINT whole_life_import_validation");
    rolled = rolled && r && PQresultStatus(r) == PGRES_COMMAND_OK;
    PQclear(r);
    bc_api_response_free(&out);
    bc_json_free(&record);
    if (!rolled)
        st = bc_api_error(e, BC_STORAGE_FAILURE, "EXT_IMPORT_VALIDATION_ROLLBACK");
    else
        *e = original;
    if (st != BC_OK) {
        PQclear(*sources);
        *sources = NULL;
    }
    return st;
}
BcStatus wli_store_sources(BcStore *s, const char *project, const char *id, PGresult *sources, BcError *e) {
    BcStatus st = BC_OK;
    for (int k = 0; sources && st == BC_OK && k < PQntuples(sources); k++) {
        PGresult *r = NULL;
        st = wl_sql(s,
                    "INSERT INTO "
                    "carbon.whole_life_import_sources(workspace_id,project_id,id,artifact_id,sha256,byte_"
                    "length) VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5,$6::bigint)",
                    6,
                    (const char *[]){s->workspace, project, id, PQgetvalue(sources, k, 0),
                                     PQgetvalue(sources, k, 1), PQgetvalue(sources, k, 2)},
                    &r, e);
        PQclear(r);
    }
    return st;
}
