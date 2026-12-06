#define _POSIX_C_SOURCE 200809L
#include "whole_life_internal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static BcStatus state_check(BcStore *s, BcSchemaRegistry *schemas, const char *project, yyjson_val *state,
                            BcJson *policy, BcJson *resources, BcError *e) {
    BcStatus st = bc_schema_validate(schemas, "whole_life", "ExtensionState", state, e);
    char hash[65] = {0};
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, state, "state", hash, e);
    if (st == BC_OK && strcmp(hash, wl_text(state, "state_hash")))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_STATE_HASH_MISMATCH");
    if (st == BC_OK)
        st = wl_state_sources(s, state, project, policy, resources, e);
    yyjson_val *pin = wl_get(state, "base_pin"), *scenario = wl_get(pin, "scenario_revision_ref");
    PGresult *r = NULL;
    if (st == BC_OK)
        st = wl_sql(s,
                    "SELECT EXISTS(SELECT 1 FROM carbon.calculation_snapshots c WHERE "
                    "c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.namespace='base' AND "
                    "c.scenario_revision_id=$3::uuid AND c.scenario_hash=$4 AND c.input_hash=$5 AND "
                    "carbon.history_access($1::uuid,$2::uuid,$6,$7,'calculation',c.job_id))",
                    7,
                    (const char *[]){s->workspace, project, wl_text(scenario, "id"),
                                     wl_text(scenario, "content_hash"), wl_text(pin, "base_input_hash"),
                                     s->issuer, s->subject},
                    &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), "t")))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXACT_BASE_CALCULATION_UNAVAILABLE");
    PQclear(r);
    return st;
}
static BcStatus link_state(BcStore *s, const char *project, const BcRecordRef *from, yyjson_val *state,
                           BcError *e) {
    yyjson_val *ref = wl_get(state, "policy_ref");
    BcRecordRef to = {"whole_life", "ExtensionPolicy", wl_text(ref, "id"), wl_text(ref, "content_hash"),
                      "record"};
    BcStatus st = bc_store_link(s, project, from, "policy", &to, e);
    ref = wl_get(wl_get(state, "base_pin"), "scenario_revision_ref");
    to =
        (BcRecordRef){"base", "ScenarioRevision", wl_text(ref, "id"), wl_text(ref, "content_hash"), "record"};
    if (st == BC_OK)
        st = bc_store_link(s, project, from, "base_scenario", &to, e);
    yyjson_arr_iter it = yyjson_arr_iter_with(wl_get(state, "resource_revision_refs"));
    while (st == BC_OK && (ref = yyjson_arr_iter_next(&it))) {
        yyjson_val *p = wl_get(ref, "revision");
        to = (BcRecordRef){"whole_life", "ExtensionResourceRevision", wl_text(p, "id"),
                           wl_text(p, "content_hash"), "record"};
        st = bc_store_link(s, project, from, "resource", &to, e);
    }
    return st;
}
static BcStatus replay_check(BcStore *s, const char *kind, const char *project, BcApiResponse *out,
                             BcError *e) {
    BcJson j = {0};
    BcStatus st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &j, e);
    if (st == BC_OK)
        st = wl_access(s, project, kind, yyjson_doc_get_root(j.doc), e);
    bc_json_free(&j);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    return st;
}
static BcStatus expiry(char out[32], BcError *e) {
    time_t now = time(NULL);
    if (now < 0 || now > INT64_MAX - 900)
        return bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    now += 900;
    struct tm value;
    if (!gmtime_r(&now, &value) || !strftime(out, 32, "%Y-%m-%dT%H:%M:%SZ", &value))
        return bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    return BC_OK;
}
static BcStatus number(yyjson_val *v, uint64_t *out, BcError *e) {
    BcStringView n = bc_json_number(v);
    char value[32];
    if (!n.data || !n.len || n.len >= sizeof(value))
        return bc_api_error(e, BC_STORAGE_FAILURE, "EXT_SCENARIO_VERSION_INVALID");
    memcpy(value, n.data, n.len);
    value[n.len] = 0;
    errno = 0;
    char *end = NULL;
    unsigned long long x = strtoull(value, &end, 10);
    if (errno || !end || *end || !x || x >= 9007199254740991ULL)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_SCENARIO_VERSION_LIMIT");
    *out = (uint64_t)x;
    return BC_OK;
}
BcStatus bc_api_whole_life_preview(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                   const char *project, yyjson_val *body, BcApiResponse *out, BcError *e) {
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionChangePreviewRequest", body, e);
    char request_hash[65] = {0};
    bool replayed = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "previewWholeLifeInputChanges", req->path, body, request_hash, &replayed,
                           out, e);
    if (st == BC_OK && replayed)
        return replay_check(s, "ExtensionChangePreview", project, out, e);
    if (st != BC_OK)
        return st;
    BcJson current = {0}, policy = {0}, resources = {0}, parent = {0}, preview = {0};
    st = wl_project_lock(s, project, &current, e);
    yyjson_val *state = wl_get(body, "proposed_state"), *parent_ref = wl_get(body, "parent_revision_ref");
    if (st == BC_OK)
        st = state_check(s, schemas, project, state, &policy, &resources, e);
    if (st == BC_OK && !yyjson_is_null(parent_ref))
        st = wl_exact(s, project, "whole_life", "ExtensionScenarioRevision", parent_ref, &parent, e);
    if (st == BC_OK && parent.doc)
        st = wl_access(s, project, "ExtensionScenarioRevision", yyjson_doc_get_root(parent.doc), e);
    char id[37] = {0}, scenario_id[37] = {0}, revision_id[37] = {0}, expires[32] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK)
        st = bc_api_new_id(revision_id, e);
    if (st == BC_OK && parent.doc)
        (void)snprintf(scenario_id, sizeof(scenario_id), "%s",
                       wl_text(yyjson_doc_get_root(parent.doc), "scenario_id"));
    else if (st == BC_OK)
        st = bc_api_new_id(scenario_id, e);
    if (st == BC_OK)
        st = expiry(expires, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && bc_api_put_string(d, v, "id", id) && bc_api_put_string(d, v, "project_id", project) &&
              bc_api_copy_member(d, v, "parent_revision_ref", body) &&
              bc_api_copy_member(d, v, "proposed_state", body) &&
              yyjson_mut_obj_add_val(d, v, "issues", yyjson_mut_arr(d)) &&
              yyjson_mut_obj_add_bool(d, v, "committable", true) &&
              bc_api_put_string(d, v, "expires_at", expires);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? wl_seal(d, "preview_hash", "preview", &preview, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    v = yyjson_mut_doc_get_root(d);
    yyjson_val *p = yyjson_doc_get_root(preview.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionChangePreview", p, e);
    if (st == BC_OK)
        st = wl_record(s, project, "ExtensionChangePreview", p, "preview_hash", e);
    BcRecordRef ref = {"whole_life", "ExtensionChangePreview", id, wl_text(p, "preview_hash"), "preview"};
    if (st == BC_OK)
        st = link_state(s, project, &ref, state, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = wl_sql(s,
                    "INSERT INTO "
                    "carbon.whole_life_previews(workspace_id,project_id,id,preview_hash,scenario_id,scenario_"
                    "revision_id,parent_revision_id,parent_revision_hash,expires_at,created_at) "
                    "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::uuid,$6::uuid,$7::uuid,$8,$9::timestamptz,$10::"
                    "timestamptz)",
                    10,
                    (const char *[]){s->workspace, project, id, wl_text(p, "preview_hash"), scenario_id,
                                     revision_id, parent.doc ? wl_text(parent_ref, "id") : NULL,
                                     parent.doc ? wl_text(parent_ref, "content_hash") : NULL, expires, now},
                    &r, e);
    PQclear(r);
    if (st == BC_OK)
        st = wl_response(schemas, "ExtensionChangePreview", &preview, 200, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "previewWholeLifeInputChanges", req->path, req->idempotency_key,
                                         request_hash, 200, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&preview);
    bc_json_free(&current);
    bc_json_free(&policy);
    bc_json_free(&resources);
    bc_json_free(&parent);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus read_record(BcStore *s, BcSchemaRegistry *schemas, const char *kind, const char *id,
                            BcApiResponse *out, BcError *e) {
    BcJson j = {0};
    char project[37] = {0};
    BcStatus st = wl_lookup(s, kind, id, &j, project, e);
    if (st == BC_OK)
        st = wl_access(s, project, kind, yyjson_doc_get_root(j.doc), e);
    if (st == BC_OK)
        st = wl_response(schemas, kind, &j, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&j);
    return st;
}
BcStatus bc_api_whole_life_preview_read(BcStore *s, BcSchemaRegistry *schemas, const char *id,
                                        BcApiResponse *out, BcError *e) {
    return read_record(s, schemas, "ExtensionChangePreview", id, out, e);
}
BcStatus bc_api_whole_life_scenario_read(BcStore *s, BcSchemaRegistry *schemas, const char *id,
                                         BcApiResponse *out, BcError *e) {
    return read_record(s, schemas, "ExtensionScenarioRevision", id, out, e);
}
BcStatus bc_api_whole_life_commit(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                  const char *id, yyjson_val *body, BcApiResponse *out, BcError *e) {
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionCommitRequest", body, e);
    char request_hash[65] = {0};
    bool replayed = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "commitWholeLifeInputChanges", id, body, request_hash, &replayed, out, e);
    if (st == BC_OK && replayed) {
        BcJson j = {0};
        char project[37] = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &j, e);
        if (st == BC_OK)
            (void)snprintf(project, sizeof(project), "%s", wl_text(yyjson_doc_get_root(j.doc), "project_id"));
        bc_json_free(&j);
        if (st == BC_OK)
            st = replay_check(s, "ExtensionScenarioRevision", project, out, e);
        return st;
    }
    if (st != BC_OK)
        return st;
    BcJson preview = {0}, current = {0}, policy = {0}, resources = {0}, parent = {0}, revision = {0};
    char project[37] = {0};
    st = wl_lookup(s, "ExtensionChangePreview", id, &preview, project, e);
    if (st == BC_OK)
        st = wl_project_lock(s, project, &current, e);
    yyjson_val *p = yyjson_doc_get_root(preview.doc), *state = wl_get(p, "proposed_state");
    char expected[68];
    (void)snprintf(expected, sizeof(expected), "\"%s\"", wl_text(p, "preview_hash"));
    if (st == BC_OK && (!req->if_match || strcmp(req->if_match, expected) ||
                        strcmp(wl_text(body, "expected_preview_hash"), wl_text(p, "preview_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "STALE_PREVIEW");
    if (st == BC_OK &&
        (!bc_json_equal(wl_get(body, "expected_parent_revision_ref"), wl_get(p, "parent_revision_ref")) ||
         strcmp(wl_text(body, "expected_state_hash"), wl_text(state, "state_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "PREVIEW_STATE_PARENT_MISMATCH");
    if (st == BC_OK)
        st = state_check(s, schemas, project, state, &policy, &resources, e);
    PGresult *r = NULL;
    char scenario[37] = {0}, revision_id[37] = {0};
    if (st == BC_OK)
        st = wl_sql(s,
                    "SELECT scenario_id::text,scenario_revision_id::text FROM carbon.whole_life_previews "
                    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND preview_hash=$4 "
                    "AND expires_at>statement_timestamp() FOR SHARE",
                    4, (const char *[]){s->workspace, project, id, wl_text(p, "preview_hash")}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_CONFLICT, "PREVIEW_EXPIRED");
    if (st == BC_OK) {
        (void)snprintf(scenario, sizeof(scenario), "%s", PQgetvalue(r, 0, 0));
        (void)snprintf(revision_id, sizeof(revision_id), "%s", PQgetvalue(r, 0, 1));
    }
    PQclear(r);
    r = NULL;
    yyjson_val *parent_ref = wl_get(p, "parent_revision_ref");
    bool has_parent = yyjson_is_obj(parent_ref);
    if (st == BC_OK && has_parent)
        st = wl_exact(s, project, "whole_life", "ExtensionScenarioRevision", parent_ref, &parent, e);
    uint64_t version = 0;
    if (st == BC_OK && has_parent)
        st = number(wl_get(yyjson_doc_get_root(parent.doc), "version"), &version, e);
    if (st == BC_OK)
        st = wl_sql(s,
                    "SELECT record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND "
                    "project_id=$2::uuid AND namespace='whole_life' AND slot_kind='scenario' AND "
                    "slot_id=$3::uuid AND record_kind='ExtensionScenarioRevision' FOR UPDATE",
                    3, (const char *[]){s->workspace, project, scenario}, &r, e);
    if (st == BC_OK &&
        ((has_parent && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), wl_text(parent_ref, "id")) ||
                         strcmp(PQgetvalue(r, 0, 1), wl_text(parent_ref, "content_hash")))) ||
         (!has_parent && PQntuples(r))))
        st = bc_api_error(e, BC_CONFLICT, "STALE_SCENARIO_PARENT");
    PQclear(r);
    r = NULL;
    char now[32] = {0};
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && bc_api_put_string(d, v, "id", revision_id) &&
              bc_api_put_string(d, v, "workspace_id", s->workspace) &&
              bc_api_put_string(d, v, "project_id", project) &&
              bc_api_put_string(d, v, "scenario_id", scenario) &&
              yyjson_mut_obj_add_uint(d, v, "version", version + 1) &&
              yyjson_mut_obj_add_val(d, v, "parent_revision", yyjson_val_mut_copy(d, parent_ref)) &&
              yyjson_mut_obj_add_bool(d, v, "immutable", true) &&
              yyjson_mut_obj_add_val(d, v, "state", yyjson_val_mut_copy(d, state)) &&
              bc_api_put_string(d, v, "accepted_preview_hash", wl_text(p, "preview_hash")) &&
              bc_api_put_string(d, v, "created_at", now) && bc_api_put_string(d, v, "created_by", s->subject);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? wl_seal(d, "content_hash", "record", &revision, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_val *sc = yyjson_doc_get_root(revision.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionScenarioRevision", sc, e);
    if (st == BC_OK)
        st = wl_record(s, project, "ExtensionScenarioRevision", sc, "content_hash", e);
    BcRecordRef next = {"whole_life", "ExtensionScenarioRevision", revision_id, wl_text(sc, "content_hash"),
                        "record"},
                old = {"whole_life", "ExtensionScenarioRevision", wl_text(parent_ref, "id"),
                       wl_text(parent_ref, "content_hash"), "record"};
    if (st == BC_OK)
        st = link_state(s, project, &next, state, e);
    BcSlot slot = {"whole_life", "scenario", scenario};
    if (st == BC_OK)
        st = bc_store_head_cas(s, project, &slot, has_parent ? &old : NULL, &next, e);
    if (st == BC_OK)
        st = wl_response(schemas, "ExtensionScenarioRevision", &revision, 201, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "commitWholeLifeInputChanges", id, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/whole-life-inputs/0.3.0/scenario-revisions/%s", revision_id);
    }
    bc_json_free(&preview);
    bc_json_free(&current);
    bc_json_free(&policy);
    bc_json_free(&resources);
    bc_json_free(&parent);
    bc_json_free(&revision);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus head_value(BcStore *s, const char *project, const char *scenario, BcJson *out, BcError *e) {
    PGresult *r = NULL;
    BcStatus st = wl_sql(s,
                         "SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r "
                         "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h."
                         "workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
                         "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND "
                         "h.namespace='whole_life' AND h.slot_kind='scenario' AND h.slot_id=$3::uuid AND "
                         "h.record_kind='ExtensionScenarioRevision' AND octet_length(r.raw_bytes)<=65536",
                         3, (const char *[]){s->workspace, project, scenario}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_SCENARIO_NOT_FOUND");
    BcJson revision = {0};
    if (st == BC_OK)
        st = bc_api_bytea_json(r, 0, 0, &revision, e);
    yyjson_val *v = yyjson_doc_get_root(revision.doc);
    if (st == BC_OK)
        st = wl_access(s, project, "ExtensionScenarioRevision", v, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        root && bc_api_put_string(d, root, "namespace", "whole_life_inputs_0_3") &&
        bc_api_put_string(d, root, "workspace_id", s->workspace) &&
        bc_api_put_string(d, root, "project_id", project) &&
        bc_api_put_string(d, root, "scenario_id", scenario) &&
        yyjson_mut_obj_add_val(d, root, "current_revision", wl_pin(d, v)) &&
        yyjson_mut_obj_add_val(d, root, "current_version", yyjson_val_mut_copy(d, wl_get(v, "version"))) &&
        yyjson_mut_obj_add_val(d, root, "updated_at", yyjson_val_mut_copy(d, wl_get(v, "created_at"))) &&
        yyjson_mut_obj_add_bool(d, root, "archived", false);
    if (d)
        yyjson_mut_doc_set_root(d, root);
    if (st == BC_OK)
        st = ok ? wl_freeze(d, out, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_mut_doc_free(d);
    bc_json_free(&revision);
    PQclear(r);
    return st;
}
BcStatus bc_api_whole_life_scenario_head(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                         const char *scenario, BcApiResponse *out, BcError *e) {
    BcJson h = {0};
    BcStatus st = head_value(s, project, scenario, &h, e);
    if (st == BC_OK)
        st = wl_response(schemas, "ScenarioHead", &h, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&h);
    return st;
}
BcStatus bc_api_whole_life_scenarios(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                     const char *project, BcApiResponse *out, BcError *e) {
    size_t limit = req->limit ? req->limit : 50;
    if (!bc_api_identifier(project) || limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "SCENARIO_PAGE_ARGUMENT");
    bool include_archived = false, seen = false;
    for (size_t i = 0; i < req->query_count; i++) {
        const char *name = req->queries[i].name, *value = req->queries[i].value;
        if (!strcmp(name, "include_archived")) {
            if (seen || !value || (strcmp(value, "true") && strcmp(value, "false")))
                return bc_api_error(e, BC_INVALID_INPUT, "SCENARIO_ARCHIVE_FILTER_INVALID");
            seen = true;
            include_archived = !strcmp(value, "true");
        } else if (strcmp(name, "cursor") && strcmp(name, "limit"))
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    }
    PGresult *r = NULL;
    BcStatus st = wl_sql(
        s,
        "SELECT "
        "h.slot_id::text,jsonb_build_object('namespace','whole_life_inputs_0_3','workspace_id',h.workspace_"
        "id,'project_id',h.project_id,'scenario_id',h.slot_id,'current_revision',jsonb_build_object('id',h."
        "record_id,'content_hash',h.content_hash),'current_version',convert_from(r.raw_bytes,'UTF8')::jsonb->"
        "'version','updated_at',convert_from(r.raw_bytes,'UTF8')::jsonb->'created_at','archived',false)::"
        "text FROM carbon.heads h JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,"
        "h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid AND "
        "h.project_id=$2::uuid AND h.namespace='whole_life' AND h.slot_kind='scenario' AND "
        "h.record_kind='ExtensionScenarioRevision' AND octet_length(r.raw_bytes)<=65536 AND "
        "carbon.whole_life_access($1::uuid,$2::uuid,$3,$4,h.record_kind,h.record_id,h.content_hash) ORDER BY "
        "h.slot_id LIMIT 10001",
        4, (const char *[]){s->workspace, project, s->issuer, s->subject}, &r, e);
    if (st == BC_OK && PQntuples(r) > 10000)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "SCENARIO_DISCOVERY_LIMIT");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *binding = d ? yyjson_mut_obj(d) : NULL, *all = d ? yyjson_mut_arr(d) : NULL;
    bool ok = binding && all && bc_api_put_string(d, binding, "workspace", s->workspace) &&
              bc_api_put_string(d, binding, "project", project) &&
              bc_api_put_string(d, binding, "issuer", s->issuer) &&
              bc_api_put_string(d, binding, "subject", s->subject) &&
              yyjson_mut_obj_add_bool(d, binding, "include_archived", include_archived) &&
              yyjson_mut_obj_add_val(d, binding, "items", all);
    for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
        BcJson item = {0};
        st = bc_json_parse(s->allocator, PQgetvalue(r, i, 1), strlen(PQgetvalue(r, i, 1)), NULL, &item, e);
        if (st == BC_OK)
            ok = ok && yyjson_mut_arr_append(all, yyjson_val_mut_copy(d, yyjson_doc_get_root(item.doc)));
        bc_json_free(&item);
    }
    if (d)
        yyjson_mut_doc_set_root(d, binding);
    BcJson b = {0};
    if (st == BC_OK)
        st = ok ? wl_freeze(d, &b, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    char hash[65] = {0}, token[80] = {0}, cursor_prefix[85] = {0};
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(b.doc), "record", hash,
                                 e);
    (void)snprintf(token, sizeof(token), "wls1:%s", hash);
    (void)snprintf(cursor_prefix, sizeof(cursor_prefix), "%s:", token);
    size_t start = 0;
    if (st == BC_OK && req->cursor) {
        size_t n = strlen(cursor_prefix);
        if (strncmp(req->cursor, cursor_prefix, n) || !bc_api_identifier(req->cursor + n))
            st = bc_api_error(e, BC_CONFLICT, "SCENARIO_LIST_CHANGED");
        else {
            bool found = false;
            for (int i = 0; i < PQntuples(r); i++)
                if (!strcmp(PQgetvalue(r, i, 0), req->cursor + n)) {
                    start = (size_t)i + 1;
                    found = true;
                    break;
                }
            if (!found)
                st = bc_api_error(e, BC_CONFLICT, "SCENARIO_CURSOR_INVALID");
        }
    }
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    ok = ok && root && items && bc_api_put_string(d, root, "project_id", project) &&
         bc_api_put_string(d, root, "scenario_snapshot_token", token) &&
         yyjson_mut_obj_add_val(d, root, "items", items);
    yyjson_arr_iter it = yyjson_arr_iter_with(wl_get(yyjson_doc_get_root(b.doc), "items"));
    yyjson_val *v;
    size_t index = 0, emitted = 0;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        if (index++ < start)
            continue;
        if (emitted++ >= limit)
            break;
        ok = ok && yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, v));
    }
    if (st == BC_OK && start + limit < (size_t)PQntuples(r)) {
        char next[140];
        (void)snprintf(next, sizeof(next), "%s%s", cursor_prefix, PQgetvalue(r, (int)(start + limit - 1), 0));
        ok = ok && bc_api_put_string(d, root, "next_cursor", next);
    } else if (st == BC_OK)
        ok = ok && yyjson_mut_obj_add_null(d, root, "next_cursor");
    if (d)
        yyjson_mut_doc_set_root(d, root);
    if (st == BC_OK)
        st = ok ? bc_api_mut_response_for(schemas, "whole_life", "ScenarioPage", d, 200, out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&b);
    yyjson_mut_doc_free(d);
    PQclear(r);
    return st;
}
