#include "operational_model_sources.h"
#include "bc/operational_model_sources.h"
#include "bc/operational_source_schema.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static BcStatus thaw(yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcString raw = {0};
    BcStatus st = bc_api_serialize(d, &raw, e);
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, out, e);
    bc_string_free(&raw);
    return st;
}
static BcStatus source_access(const BcApiConfig *cfg, BcStore *s, const char *project, yyjson_val *source,
                              BcError *e) {
    const char *id = text(source, "artifact_id"), *sha = text(source, "content_hash");
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR "
        "SHARE) SELECT byte_length::text,media_type FROM carbon.artifacts a WHERE workspace_id=$1::uuid AND "
        "project_id=$2::uuid AND id=$3::uuid AND sha256=$4 AND(visibility='workspace_members' OR "
        "EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a",
        6, (const char *[]){s->workspace, project, id, sha, s->issuer, s->subject}, &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 1), BC_PV_SOURCE_MEDIA) ||
                        strtoull(PQgetvalue(r, 0, 0), NULL, 10) !=
                            strtoull(bc_json_number(yyjson_obj_get(source, "byte_length")).data, NULL, 10)))
        st = bc_api_error(e, BC_INVALID_INPUT, "PV_SOURCE_ACCESS_DENIED");
    BcArtifact artifact = {0};
    if (st == BC_OK) {
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", sha);
        artifact.byte_length = strtoull(PQgetvalue(r, 0, 0), NULL, 10);
    }
    BcString raw = {0};
    if (st == BC_OK)
        st = bc_artifact_read(cfg->artifacts, &artifact, BC_PV_SOURCE_BYTES, &raw, e);
    bc_string_free(&raw);
    PQclear(r);
    return st;
}
BcStatus bc_api_operational_source_upload(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                          const BcApiRequest *req, const char *project, BcApiResponse *out,
                                          BcError *e) {
    if (!cfg || !s || !schemas || !req || !out || !req->path || !bc_api_identifier(project) ||
        !cfg->artifacts || (!req->body.data && req->body.len))
        return bc_api_error(e, BC_INVALID_INPUT, "PV_UPLOAD_ARGUMENT");
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK &&
        (req->query_count || !req->content_type || strcmp(req->content_type, BC_PV_SOURCE_MEDIA)))
        st = bc_api_error(e, BC_INVALID_INPUT, "PV_UPLOAD_MEDIA_REQUIRED");
    if (st == BC_OK && (!req->body.len || req->body.len > BC_PV_SOURCE_BYTES))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "PV_SOURCE_BYTE_LIMIT");
    if (st != BC_OK)
        return st;
    char sha[65] = {0};
    if (st == BC_OK)
        st = bc_sha256(req->body.data, req->body.len, sha, e);
    yyjson_mut_doc *fingerprint = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *fv = fingerprint ? yyjson_mut_obj(fingerprint) : NULL;
    bool ok = fv && bc_api_put_string(fingerprint, fv, "sha256", sha) &&
              yyjson_mut_obj_add_uint(fingerprint, fv, "byte_length", req->body.len) &&
              bc_api_put_string(fingerprint, fv, "media_type", BC_PV_SOURCE_MEDIA) &&
              bc_api_put_string(fingerprint, fv, "source_schema_sha256", BC_PV_SOURCE_SCHEMA_SHA256);
    if (fingerprint)
        yyjson_mut_doc_set_root(fingerprint, fv);
    BcJson fp = {0}, current = {0};
    if (st == BC_OK)
        st = ok ? thaw(fingerprint, &fp, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "PV_MEMORY");
    bool replay = false;
    char request_hash[65] = {0};
    if (st == BC_OK)
        st = bc_api_replay(s, req, "uploadOperationalEnergySource", req->path, yyjson_doc_get_root(fp.doc),
                           request_hash, &replay, out, e);
    if (st == BC_OK && replay) {
        BcJson old = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &old, e);
        if (st == BC_OK)
            st = bc_schema_validate(schemas, "energy_rt", "SourceUploadResult", yyjson_doc_get_root(old.doc),
                                    e);
        if (st == BC_OK)
            st = source_access(cfg, s, project, yyjson_obj_get(yyjson_doc_get_root(old.doc), "source"), e);
        bc_json_free(&old);
        goto done;
    }
    if (st == BC_OK)
        st = bc_api_project_guard(s, req, project, true, &current, e);
    char artifact_id[37] = {0}, evidence_id[37] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(artifact_id, e);
    if (st == BC_OK)
        st = bc_api_new_id(evidence_id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcPvSourcePin pin = {artifact_id, sha, req->body.len};
    BcPvSourceContext context = {.workspace_id = s->workspace, .project_id = project};
    BcJson check = {0}, evidence = {0};
    if (st == BC_OK)
        st = bc_pv_source_check(s->allocator, schemas, req->body, &pin, &context, NULL, &check, e);
    yyjson_mut_doc *ed = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *ev = ed ? yyjson_mut_obj(ed) : NULL, *locator = ed ? yyjson_mut_obj(ed) : NULL;
    ok = ev && locator && bc_api_put_string(ed, ev, "id", evidence_id) &&
         bc_api_put_string(ed, ev, "workspace_id", s->workspace) &&
         bc_api_put_string(ed, ev, "created_at", now) &&
         bc_api_put_string(ed, ev, "created_by", s->subject) &&
         bc_api_put_string(ed, ev, "source_document_id", artifact_id) &&
         bc_api_put_string(ed, ev, "source_content_hash", sha) &&
         bc_api_put_string(ed, locator, "kind", "json") && bc_api_put_string(ed, locator, "pointer", "") &&
         yyjson_mut_obj_add_val(ed, ev, "locator", locator) &&
         yyjson_mut_obj_add_strncpy(ed, ev, "source_text", req->body.data, req->body.len) &&
         bc_api_put_string(ed, ev, "supported_claim",
                           "Original versioned non-storage PV source balance; candidate requiring "
                           "authenticated evidence and model reviews; no carbon credit");
    if (ed)
        yyjson_mut_doc_set_root(ed, ev);
    char evidence_hash[65] = {0};
    if (st == BC_OK)
        st = ok ? bc_api_seal(ed, evidence_hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "PV_MEMORY");
    if (st == BC_OK)
        st = thaw(ed, &evidence, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "Evidence", yyjson_doc_get_root(evidence.doc), e);
    BcArtifact artifact = {0};
    if (st == BC_OK)
        st = bc_artifact_put(cfg->artifacts, req->body.data, req->body.len, &artifact, e);
    if (st == BC_OK && (strcmp(artifact.sha256, sha) || artifact.byte_length != req->body.len))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "PV_UPLOAD_HASH_MISMATCH");
    PGresult *r = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%zu", req->body.len);
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "INSERT INTO "
            "carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,"
            "parent_namespace,parent_kind,parent_id) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,'base','Project',$7::uuid) RETURNING 1",
            7,
            (const char *[]){s->workspace, project, artifact_id, sha, length, BC_PV_SOURCE_MEDIA,
                             text(yyjson_doc_get_root(current.doc), "id")},
            &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING 1",
            5, (const char *[]){s->workspace, project, artifact_id, s->issuer, s->subject}, &r, e);
    PQclear(r);
    BcString raw = {0};
    if (st == BC_OK)
        st = bc_api_serialize(ed, &raw, e);
    BcRecordRef er = {"base", "Evidence", evidence_id, evidence_hash, "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &er, (BcStringView){raw.data, raw.len}, e);
    bc_string_free(&raw);
    if (st == BC_OK)
        st = bc_api_project_advance(s, schemas, project, &current, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    char url[128];
    (void)snprintf(url, sizeof(url), "/api/v1/artifacts/%s/content", artifact_id);
    yyjson_val *cv = yyjson_doc_get_root(check.doc);
    ok =
        v && yyjson_mut_obj_add_val(d, v, "source", yyjson_val_mut_copy(d, yyjson_obj_get(cv, "source"))) &&
        bc_api_put_string(d, v, "source_content_url", url) &&
        yyjson_mut_obj_add_val(d, v, "evidence", yyjson_val_mut_copy(d, yyjson_doc_get_root(evidence.doc))) &&
        yyjson_mut_obj_add_val(d, v, "check", yyjson_val_mut_copy(d, cv)) &&
        yyjson_mut_obj_add_true(d, v, "review_required");
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? bc_api_mut_response_for(schemas, "energy_rt", "SourceUploadResult", d, 201, out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "PV_MEMORY");
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "uploadOperationalEnergySource", req->path, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    yyjson_mut_doc_free(d);
    yyjson_mut_doc_free(ed);
    bc_json_free(&evidence);
    bc_json_free(&check);
done:
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&current);
    bc_json_free(&fp);
    yyjson_mut_doc_free(fingerprint);
    return st;
}
BcStatus bc_api_operational_source_checks_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                               const BcApiRequest *req, const char *snapshot,
                                               BcApiResponse *out, BcError *e) {
    if (!cfg || !cfg->artifacts || !req || req->query_count)
        return bc_api_error(e, BC_INVALID_INPUT, "PV_SOURCE_CHECKS_ARGUMENT");
    BcJson value = {0};
    char project[37];
    BcStatus st = bc_calculation_snapshot_access(s, snapshot, project, e);
    if (st == BC_OK)
        st = bc_operational_sources_snapshot(s, schemas, cfg->artifacts, snapshot, &value, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "energy_rt", "SourceChecksView", &value, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&value);
    return st;
}
