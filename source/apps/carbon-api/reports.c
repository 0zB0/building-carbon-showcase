#include "report_store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static BcStatus report_state(BcStore *s, const char *id, bool ext, bool lock, BcJson *out, char project[37],
                             BcArtifact *manifest, BcArtifact *bundle, BcError *e) {
    BcStatus st = bc_api_report_access(s, id, project, e);
    const char *p[] = {s->workspace, project, id};
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            lock
                ? "SELECT "
                  "r.raw,r.state_hash,r.manifest_sha256,r.manifest_length::text,COALESCE(to_jsonb(c)->>'"
                  "namespace','base'),r.bundle_sha256,r.bundle_length::text FROM carbon.report_states r JOIN "
                  "carbon.calculation_snapshots c "
                  "ON(c.workspace_id,c.project_id,c.snapshot_id)=(r.workspace_id,r.project_id,r.snapshot_id) "
                  "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.id=$3::uuid FOR UPDATE OF r"
                : "SELECT "
                  "r.raw,r.state_hash,r.manifest_sha256,r.manifest_length::text,COALESCE(to_jsonb(c)->>'"
                  "namespace','base'),r.bundle_sha256,r.bundle_length::text FROM carbon.report_states r JOIN "
                  "carbon.calculation_snapshots c "
                  "ON(c.workspace_id,c.project_id,c.snapshot_id)=(r.workspace_id,r.project_id,r.snapshot_id) "
                  "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.id=$3::uuid",
            3, p, &r, e);
    if (st == BC_OK &&
        (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 4), ext ? "whole_life_inputs_0_3" : "base")))
        st = bc_api_error(e, BC_INVALID_INPUT, "REPORT_NOT_FOUND");
    if (st == BC_OK)
        st = bc_api_bytea_json(r, 0, 0, out, e);
    char hash[65];
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(out->doc), "state",
                                 hash, e);
    if (st == BC_OK && (strcmp(hash, rw_text(yyjson_doc_get_root(out->doc), "state_hash")) ||
                        strcmp(hash, PQgetvalue(r, 0, 1))))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_STATE_INTEGRITY");
    if (st == BC_OK && manifest) {
        (void)snprintf(manifest->sha256, 65, "%s", PQgetvalue(r, 0, 2));
        manifest->byte_length = strtoull(PQgetvalue(r, 0, 3), NULL, 10);
    }
    if (st == BC_OK && bundle && !PQgetisnull(r, 0, 5) && !PQgetisnull(r, 0, 6)) {
        (void)snprintf(bundle->sha256, 65, "%s", PQgetvalue(r, 0, 5));
        bundle->byte_length = strtoull(PQgetvalue(r, 0, 6), NULL, 10);
    }
    PQclear(r);
    return st;
}
/* A completed ZIP can contain original sources and full historical receipts.
 * Read the exact publication manifest, never a newly resolved review/status,
 * and recheck the source bytes and current distribution permissions. */
static BcStatus report_download_access(const BcApiConfig *cfg,BcStore *s,yyjson_val *state,
                                       const BcArtifact *manifest,bool zipped,BcError *e) {
    if(!cfg->artifacts)return bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"ARTIFACT_STORE_UNAVAILABLE");
    BcStatus st=rw_source_files(s,cfg->artifacts,rw_text(state,"snapshot_id"),e);
    BcString bytes={0};BcJson parsed={0};
    bool captured_v2=false;
    if(st==BC_OK&&manifest->byte_length>RW_AVERAGE_V2_MANIFEST_BYTES)
        st=bc_api_error(e,BC_RESOURCE_LIMIT,"REPORT_DOCUMENT_LIMIT");
    /* Select the same node and byte policy as publication, including compact
     * V2 manifests whose many short values fit inside the ordinary byte cap. */
    if(st==BC_OK)
        st=rw_snapshot_manifest_v2(s,rw_text(state,"snapshot_id"),&captured_v2,e);
    if(st==BC_OK)st=bc_artifact_read(cfg->artifacts,manifest,
        rw_manifest_json_limits(captured_v2).max_bytes,&bytes,e);
    if(st==BC_OK)st=rw_manifest_parse(s->allocator,bytes.data,bytes.len,captured_v2,&parsed,e);
    yyjson_val *value=yyjson_doc_get_root(parsed.doc),*custody=yyjson_obj_get(value,"approval_custody_artifact");
    if(st==BC_OK&&(strcmp(rw_text(value,"report_id"),rw_text(state,"id"))||
        strcmp(rw_text(value,"snapshot_id"),rw_text(state,"snapshot_id"))||
        strcmp(rw_text(value,"result_hash"),rw_text(state,"snapshot_result_hash"))))
        st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_MANIFEST_BINDING");
    if(st==BC_OK&&custody)st=rw_custody_artifact_access(s,cfg->artifacts,rw_text(custody,"artifact_id"),e);
    yyjson_val *plan=yyjson_obj_get(yyjson_obj_get(value,"preparation"),"source_attachment_plan");
    if(st==BC_OK&&zipped&&(!yyjson_is_arr(plan)||yyjson_arr_size(plan)>20000))
        st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_BUNDLE_SOURCE_PLAN");
    for(size_t i=0;st==BC_OK&&zipped&&i<yyjson_arr_size(plan);i++) {
        yyjson_val *source=yyjson_arr_get(plan,i);PGresult *r=NULL;
        st=bc_api_db_query(s,"SELECT 1 FROM carbon.artifacts a JOIN carbon.report_states r "
            "ON(r.workspace_id,r.project_id)=(a.workspace_id,a.project_id) WHERE r.workspace_id=$1::uuid "
            "AND r.id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 AND a.redistribution='allowed'",4,
            (const char *[]){s->workspace,rw_text(state,"id"),rw_text(source,"artifact_id"),rw_text(source,"content_hash")},&r,e);
        if(st==BC_OK&&PQntuples(r)!=1)st=bc_api_error(e,BC_INVALID_INPUT,"SOURCE_REDISTRIBUTION_CHANGED");
        PQclear(r);
    }
    bc_string_free(&bytes);bc_json_free(&parsed);return st;
}
BcStatus bc_api_report_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const char *id,
                            bool ext, const char *download, BcApiResponse *out, BcError *e) {
    BcJson state = {0};
    BcArtifact manifest = {0}, bundle = {0};
    char project[37] = {0};
    BcStatus st = report_state(s, id, ext, false, &state, project, &manifest, &bundle, e);
    bool zipped = download && !strcmp(download, "bundle");
    BcArtifact *artifact = zipped ? &bundle : &manifest;
    if (st == BC_OK && zipped && !bundle.sha256[0])
        st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "REPORT_BUNDLE_UNAVAILABLE");
    if(st==BC_OK&&download)st=report_download_access(cfg,s,yyjson_doc_get_root(state.doc),&manifest,zipped,e);
    if (st == BC_OK && download) {
        if (!cfg->artifacts)
            st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
        else
            st = bc_artifact_open_verified(cfg->artifacts, artifact, &out->artifact_fd, e);
        if (st == BC_OK) {
            out->has_artifact_fd = true;
            out->artifact_length = artifact->byte_length;
            out->status = 200;
            strcpy(out->content_type, zipped ? "application/zip" : "application/json");
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", artifact->sha256);
            (void)snprintf(out->content_disposition, sizeof(out->content_disposition),
                           "attachment; filename=\"report-%s.%s\"", id, zipped ? "zip" : "manifest.json");
        }
    } else if (st == BC_OK) {
        st = bc_api_json_response(schemas, "PublishedReport", &state, 200, out, e);
        if (st == BC_OK)
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"",
                           rw_text(yyjson_doc_get_root(state.doc), "state_hash"));
    }
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&state);
    return st;
}
BcStatus bc_api_report_enqueue(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                               const BcApiRequest *req, const char *snapshot, bool ext, yyjson_val *body,
                               BcApiResponse *out, BcError *e) {
    BcStatus st = bc_schema_validate(schemas, "base", "ReportRequest", body, e);
    char project[37] = {0}, source_sha[65] = {0}, request_hash[65] = {0};
    if (st == BC_OK && (req->body.len > 1048576 || yyjson_get_len(yyjson_obj_get(body, "purpose")) > 16384))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "REPORT_REQUEST_LIMIT");
    if (st == BC_OK && strcmp(rw_text(body, "template_revision"), BC_REPORT_STATIC_TEMPLATE_V1))
        st = bc_api_error(e, BC_INVALID_INPUT, "REPORT_TEMPLATE_UNSUPPORTED");
    if (st == BC_OK)
        st = rw_snapshot_pin(s, snapshot, ext, rw_text(body, "snapshot_result_hash"), project, source_sha, e);
    bool replayed = false;
    const char *operation = ext ? "generateWholeLifeReport" : "enqueueReport";
    if (st == BC_OK)
        st = bc_api_replay(s, req, operation, snapshot, body, request_hash, &replayed, out, e);
    if (st == BC_OK && replayed) {
        BcJson saved = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &saved, e);
        if (st == BC_OK)
            st = bc_api_report_job_access(s, rw_text(yyjson_doc_get_root(saved.doc), ext ? "id" : "job_id"),
                                          project, e);
        if (st == BC_OK && ext) {
            bc_string_free(&out->body);
            st = bc_api_json_response_for(schemas, "whole_life", "ExtensionJob", &saved, 202, out, e);
            if (st == BC_OK)
                (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
            bc_json_free(&saved);
            return st;
        }
        yyjson_mut_doc *d = saved.doc ? yyjson_doc_mut_copy(saved.doc, NULL) : NULL;
        if (st == BC_OK &&
            (!d || !yyjson_mut_obj_put(yyjson_mut_doc_get_root(d), yyjson_mut_str(d, "replayed"),
                                       yyjson_mut_bool(d, true))))
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
        if (st == BC_OK) {
            bc_string_free(&out->body);
            st = bc_api_mut_response(schemas, "AsyncOperation", d, 202, out, e);
        }
        yyjson_mut_doc_free(d);
        bc_json_free(&saved);
        return st;
    }
    if (st == BC_OK && (!cfg->artifacts || !bc_report_origin_valid(cfg->public_base_url)))
        st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "REPORT_RUNTIME_UNAVAILABLE");
    if (st == BC_OK && strlen(s->subject) > 200)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "REPORT_ACTOR_LIMIT");
    if (st == BC_OK)
        st = rw_lock_project(s, project, e);
    char job[37] = {0}, report[37] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(job, e);
    if (st == BC_OK)
        st = bc_api_new_id(report, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *m = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, m);
    bool ok =
        m && bc_api_put_string(d, m, "schema", "report-job-v1") && bc_api_put_string(d, m, "job_id", job) &&
        bc_api_put_string(d, m, "report_id", report) && bc_api_put_string(d, m, "snapshot_id", snapshot) &&
        bc_api_put_string(d, m, "result_hash", rw_text(body, "snapshot_result_hash")) &&
        bc_api_put_string(d, m, "snapshot_artifact_hash", source_sha) &&
        bc_api_put_string(d, m, "namespace", ext ? "whole_life_inputs_0_3" : "base") &&
        bc_api_put_string(d, m, "created_at", now) && bc_api_put_string(d, m, "created_by", s->subject) &&
        bc_api_put_string(d, m, "public_base_url", cfg->public_base_url);
    BcJson metadata = {0};
    BcString request_bytes = {0}, metadata_bytes = {0};
    if (st == BC_OK)
        st = ok ? rw_freeze(s->allocator, d, 65536, &metadata, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    if (st == BC_OK)
        st = rw_bytes(s->allocator, body, 1048576, &request_bytes, e);
    if (st == BC_OK)
        st = rw_bytes(s->allocator, yyjson_doc_get_root(metadata.doc), 65536, &metadata_bytes, e);
    if (st == BC_OK)
        st = bc_store_enqueue(s, project, job, "report",
                              (BcStringView){metadata_bytes.data, metadata_bytes.len}, request_hash,
                              (int)(cfg->max_job_attempts ? cfg->max_job_attempts : 3), e);
    const char *p[] = {s->workspace,
                       project,
                       job,
                       report,
                       snapshot,
                       rw_text(body, "snapshot_result_hash"),
                       request_bytes.data,
                       metadata_bytes.data,
                       req->idempotency_key};
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
                             "INSERT INTO "
                             "carbon.report_job_inputs(workspace_id,project_id,job_id,report_id,snapshot_id,"
                             "result_hash,request,metadata) "
                             "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6,convert_to($7::text,'"
                             "UTF8'),convert_to($8::text,'UTF8')) RETURNING job_id",
                             8, p, &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
                             "UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND "
                             "project_id=$2::uuid AND id=$3::uuid RETURNING id",
                             4, (const char *[]){s->workspace, project, job, req->idempotency_key}, &r, e);
    PQclear(r);
    yyjson_mut_doc_free(d);
    d = yyjson_mut_doc_new(NULL);
    m = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, m);
    char url[100], events[110];
    (void)snprintf(url, sizeof(url), "/api/v1/jobs/%s", job);
    (void)snprintf(events, sizeof(events), "%s/events", url);
    ok = m && bc_api_put_string(d, m, "job_id", job) && bc_api_put_string(d, m, "operation", "report") &&
         bc_api_put_string(d, m, "state", "queued") && bc_api_put_string(d, m, "job_url", url) &&
         bc_api_put_string(d, m, "events_url", events) && yyjson_mut_obj_add_bool(d, m, "replayed", false);
    if (st == BC_OK && ext) {
        BcJobsRequest read = {.operation = BC_JOB_READ, .job_id = job};
        BcJobsResponse queued = {0};
        st = bc_jobs_handle(s, schemas, &read, &queued, e);
        if (st == BC_OK)
            st = bc_api_json_response_for(schemas, "whole_life", "ExtensionJob", &queued.body, 202, out, e);
        bc_jobs_response_free(&queued);
    } else if (st == BC_OK)
        st = ok ? bc_api_mut_response(schemas, "AsyncOperation", d, 202, out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, operation, snapshot, req->idempotency_key, request_hash, 202,
                                         (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location), "%s", url);
    }
    yyjson_mut_doc_free(d);
    bc_json_free(&metadata);
    bc_string_free(&request_bytes);
    bc_string_free(&metadata_bytes);
    return st;
}
/* Issuance binds the approved assessment of this exact immutable result, and
 * rechecks current frozen review heads. A withdrawal of a draft merely binds
 * the assessment identity; it never records an approval which did not occur. */
static BcStatus assessment_pin(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                               yyjson_val *state, yyjson_val *pin, bool require_approval, BcError *e) {
    BcJson view = {0};
    char project[37];
    BcStatus st = bc_calculation_assessment_read(s, schemas, rw_text(pin, "id"), &view, project, e);
    yyjson_val *v = yyjson_doc_get_root(view.doc), *a = yyjson_obj_get(v, "assessment_revision"),
               *workflow = yyjson_obj_get(v, "workflow"), *snapshot = yyjson_obj_get(a, "snapshot");
    if (st == BC_OK && (strcmp(rw_text(a, "content_hash"), rw_text(pin, "content_hash")) ||
                        strcmp(rw_text(snapshot, "snapshot_id"), rw_text(state, "snapshot_id")) ||
                        strcmp(rw_text(snapshot, "result_hash"), rw_text(state, "snapshot_result_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "REPORT_ASSESSMENT_MISMATCH");
    const char *p[] = {s->workspace, project, rw_text(pin, "id")};
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(s,
                             "SELECT 1 FROM carbon.assessment_states WHERE workspace_id=$1::uuid AND "
                             "project_id=$2::uuid AND assessment_revision_id=$3::uuid FOR SHARE",
                             3, p, &r, e);
    PQclear(r);
    if (st == BC_OK && require_approval && strcmp(rw_text(workflow, "state"), "approved") &&
        strcmp(rw_text(workflow, "state"), "issued"))
        st = bc_api_error(e, BC_CONFLICT, "REPORT_ASSESSMENT_NOT_APPROVED");
    if (st == BC_OK && require_approval)
        st = rw_current_reviews(s, rw_text(state, "snapshot_id"), e);
    if (st == BC_OK && require_approval) {
        int fd = -1;
        uint64_t length = 0;
        char hash[65], owner[37];
        st = bc_calculation_snapshot_open(s, cfg->artifacts, rw_text(state, "snapshot_id"), &fd, &length,
                                          hash, owner, e);
        if (fd >= 0)
            (void)close(fd);
        if (st == BC_OK)
            st = rw_source_files(s, cfg->artifacts, rw_text(state, "snapshot_id"), e);
    }
    bc_json_free(&view);
    return st;
}
BcStatus bc_api_report_transition(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                  const BcApiRequest *req, const char *id, bool ext, yyjson_val *body,
                                  BcApiResponse *out, BcError *e) {
    BcStatus st = bc_schema_validate(schemas, "base", "ReportTransitionRequest", body, e);
    const char *from = rw_text(body, "from_state"), *to = rw_text(body, "to_state");
    bool draft = !strcmp(from, "generated") && !strcmp(to, "withdrawn");
    if (st == BC_OK && !draft &&
        !((!strcmp(from, "generated") && !strcmp(to, "issued")) ||
          (!strcmp(from, "issued") && (!strcmp(to, "superseded") || !strcmp(to, "withdrawn")))))
        st = bc_api_error(e, BC_CONFLICT, "REPORT_TRANSITION_INVALID");
    if (st == BC_OK)
        st = bc_store_require_role(s, draft ? BC_ROLE_EDITOR : BC_ROLE_ISSUER, e);
    if (st == BC_OK && (req->body.len > 1048576 || yyjson_get_len(yyjson_obj_get(body, "reason")) > 16384))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "REPORT_REQUEST_LIMIT");
    BcJson state = {0};
    char project[37] = {0};
    if (st == BC_OK)
        st = bc_api_report_access(s, id, project, e);
    if (st == BC_OK)
        st = rw_lock_project(s, project, e);
    if (st == BC_OK)
        st = report_state(s, id, ext, true, &state, project, NULL, NULL, e);
    yyjson_val *v = yyjson_doc_get_root(state.doc);
    if (st == BC_OK && strcmp(rw_text(v, "snapshot_result_hash"), rw_text(body, "snapshot_result_hash")))
        st = bc_api_error(e, BC_CONFLICT, "REPORT_RESULT_HASH_MISMATCH");
    if (st == BC_OK)
        st = assessment_pin(cfg, s, schemas, v, yyjson_obj_get(body, "approved_assessment_revision"), !draft,
                            e);
    char request_hash[65] = {0};
    bool replayed = false;
    const char *operation = ext ? "transitionWholeLifeReport" : "transitionReport";
    if (st == BC_OK)
        st = bc_api_replay(s, req, operation, id, body, request_hash, &replayed, out, e);
    if (st == BC_OK && !replayed) {
        char etag[68];
        (void)snprintf(etag, sizeof(etag), "\"%s\"", rw_text(v, "state_hash"));
        if (!req->if_match)
            st = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
        else if (strcmp(req->if_match, etag))
            st = bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
        else if (strcmp(from, rw_text(v, "status")))
            st = bc_api_error(e, BC_CONFLICT, "REPORT_STATE_CHANGED");
    }
    yyjson_mut_doc *d = NULL;
    BcJson next = {0};
    if (st == BC_OK && !replayed) {
        BcStringView raw = bc_json_number(yyjson_obj_get(v, "state_version"));
        char number[32] = {0};
        if (!raw.len || raw.len >= sizeof(number))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "REPORT_VERSION_INVALID");
        else
            memcpy(number, raw.data, raw.len);
        uint64_t version = strtoull(number, NULL, 10);
        if (version < 1 || version >= 9007199254740991ULL)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "REPORT_VERSION_LIMIT");
        d = yyjson_doc_mut_copy(state.doc, NULL);
        yyjson_mut_val *m = d ? yyjson_mut_doc_get_root(d) : NULL;
        bool ok = m && bc_api_put_string(d, m, "status", to) &&
                  yyjson_mut_obj_put(m, yyjson_mut_str(d, "state_version"), yyjson_mut_uint(d, version + 1));
        if (!draft)
            ok = ok && yyjson_mut_obj_put(
                           m, yyjson_mut_str(d, "approved_assessment_revision"),
                           yyjson_val_mut_copy(d, yyjson_obj_get(body, "approved_assessment_revision")));
        if (st == BC_OK)
            st = ok ? rw_seal_state(s->allocator, d, &next, e)
                    : bc_api_error(e, BC_OUT_OF_MEMORY, "REPORT_MEMORY");
        if (st == BC_OK)
            st = bc_api_json_response(schemas, "PublishedReport", &next, 200, out, e);
        yyjson_val *n = yyjson_doc_get_root(next.doc);
        const char *p[] = {s->workspace,  project, id, rw_text(v, "state_hash"), rw_text(n, "state_hash"),
                           out->body.data};
        PGresult *r = NULL;
        if (st == BC_OK)
            st = bc_api_db_query(s,
                                 "UPDATE carbon.report_states SET "
                                 "state_hash=$5,state_version=state_version+1,raw=convert_to($6::text,'UTF8')"
                                 " WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND "
                                 "state_hash=$4 RETURNING id",
                                 6, p, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bc_api_error(e, BC_CONFLICT, "REPORT_STATE_CHANGED");
        PQclear(r);
        if (st == BC_OK)
            st = rw_history(s, project, id, n, to, body, e);
        if (st == BC_OK)
            st = rw_event(s, project, id, rw_text(n, "state_hash"), out->body.data, to, e);
        if (st == BC_OK)
            st = bc_store_idempotency_finish(s, operation, id, req->idempotency_key, request_hash, 200,
                                             (BcStringView){out->body.data, out->body.len}, e);
    }
    if (st == BC_OK) {
        if (replayed) {
            bc_json_free(&next);
            st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &next, e);
        }
        if (st == BC_OK) {
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"",
                           rw_text(yyjson_doc_get_root(next.doc), "state_hash"));
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        }
    }
    yyjson_mut_doc_free(d);
    bc_json_free(&next);
    bc_json_free(&state);
    return st;
}
