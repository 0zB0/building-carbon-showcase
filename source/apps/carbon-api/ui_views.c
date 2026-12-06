#include "bc/calculation_jobs.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *text(yyjson_val *value, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(value, key));
    return s ? s : "";
}
static const char *query(const BcApiRequest *r, const char *key) {
    for (size_t i = 0; i < r->query_count; i++)
        if (!strcmp(r->queries[i].name, key))
            return r->queries[i].value;
    return NULL;
}
static BcStatus freeze(yyjson_mut_doc *doc, BcJson *out, BcError *e) {
    BcString raw = {0};
    BcStatus status = bc_api_serialize(doc, &raw, e);
    if (status == BC_OK && raw.len > 4u * 1024u * 1024u)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "UI_REPRESENTATION_LIMIT");
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, out, e);
    bc_string_free(&raw);
    return status;
}
static BcStatus representation_hash(yyjson_val *value, char hash[65], BcError *e) {
    BcString canonical = {0};
    BcStatus status =
        bc_canonical_encode(&bc_system_allocator, BC_CANONICAL_JSON, value, NULL, &canonical, e);
    if (status == BC_OK)
        status = bc_sha256(canonical.data, canonical.len, hash, e);
    bc_string_free(&canonical);
    return status;
}
static BcStatus response(BcSchemaRegistry *schemas, const char *type, BcJson *json, const char *project,
                         BcApiResponse *out, BcError *e) {
    BcStatus status = bc_schema_validate(schemas, "ui", type, yyjson_doc_get_root(json->doc), e);
    char hash[65];
    if (status == BC_OK)
        status = representation_hash(yyjson_doc_get_root(json->doc), hash, e);
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_doc_mut_copy(json->doc, NULL) : NULL;
    if (status == BC_OK && !doc)
        status = bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    if (status == BC_OK)
        status = bc_api_serialize(doc, &out->body, e);
    if (status == BC_OK && out->body.len > 4u * 1024u * 1024u)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "UI_REPRESENTATION_LIMIT");
    if (status == BC_OK) {
        out->status = 200;
        strcpy(out->content_type, "application/json");
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
    }
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_api_ui_assessment_reviews(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                      const char *id, BcApiResponse *out, BcError *e) {
    if (!bc_api_identifier(id) || req->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_REVIEW_PAGE_LIMIT_INVALID");
    BcJson view = {0};
    char project[37];
    BcStatus status = bc_calculation_assessment_read(s, schemas, id, &view, project, e);
    yyjson_val *revision = yyjson_obj_get(yyjson_doc_get_root(view.doc), "assessment_revision"),
               *snapshot_pin = yyjson_obj_get(revision, "snapshot");
    const char *p[] = {s->workspace, project, id};
    PGresult *header = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            s,
            "SELECT c.snapshot_id::text,c.result_hash,c.input_hash,c.job_id::text,(SELECT count(*) "
            "FROM carbon.calculation_job_reviews r WHERE (r.workspace_id,r.project_id,r.job_id)="
            "(c.workspace_id,c.project_id,c.job_id))::text FROM carbon.calculation_snapshots c "
            "WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.assessment_revision_id=$3::uuid",
            3, p, &header, e);
    if (status == BC_OK &&
        (PQntuples(header) != 1 || strcmp(PQgetvalue(header, 0, 0), text(snapshot_pin, "snapshot_id")) ||
         strcmp(PQgetvalue(header, 0, 1), text(snapshot_pin, "result_hash")) ||
         strcmp(PQgetvalue(header, 0, 2), text(snapshot_pin, "input_hash"))))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_SNAPSHOT_MISMATCH");
    char prefix[180] = {0};
    const char *after = NULL;
    if (status == BC_OK) {
        (void)snprintf(prefix, sizeof(prefix), "arev1:%s:%s:%s:", id, text(revision, "content_hash"),
                       PQgetvalue(header, 0, 1));
        if (req->cursor) {
            size_t prefix_len = strlen(prefix);
            if (strlen(req->cursor) != prefix_len + 36 || strncmp(req->cursor, prefix, prefix_len) ||
                !bc_api_identifier(req->cursor + prefix_len))
                status = bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_REVIEW_CURSOR_INVALID");
            else
                after = req->cursor + prefix_len;
        }
    }
    size_t limit = req->limit ? req->limit : 50;
    char fetch[8];
    (void)snprintf(fetch, sizeof(fetch), "%zu", limit + 1);
    const char *args[] = {s->workspace, project, status == BC_OK ? PQgetvalue(header, 0, 3) : NULL, after,
                          fetch};
    PGresult *metadata = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            s,
            "SELECT j.review_id::text,j.review_hash,octet_length(r.raw_bytes)::text,EXISTS(SELECT 1 "
            "FROM carbon.heads h WHERE h.workspace_id=j.workspace_id AND h.project_id=j.project_id "
            "AND h.namespace='base' AND h.slot_kind='review.'||j.subject_kind AND h.slot_id=j.subject_id "
            "AND h.record_kind='ReviewDecision' AND h.record_id=j.review_id AND "
            "h.content_hash=j.review_hash) "
            "FROM carbon.calculation_job_reviews j LEFT JOIN carbon.records r ON "
            "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
            "(j.workspace_id,j.project_id,'base','ReviewDecision',j.review_id,j.review_hash) "
            "WHERE j.workspace_id=$1::uuid AND j.project_id=$2::uuid AND j.job_id=$3::uuid "
            "AND ($4::uuid IS NULL OR j.review_id>$4::uuid) ORDER BY j.review_id LIMIT $5::int",
            5, args, &metadata, e);
    size_t available = status == BC_OK ? (size_t)PQntuples(metadata) : 0, included = 0, budget = 4096;
    while (status == BC_OK && included < available && included < limit) {
        if (PQgetisnull(metadata, (int)included, 2)) {
            status = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_REVIEW_RECORD_MISSING");
            break;
        }
        uint64_t size = strtoull(PQgetvalue(metadata, (int)included, 2), NULL, 10);
        if (!size || size > 4u * 1024u * 1024u - 4096u - 512u) {
            status = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REVIEW_ITEM_LIMIT");
            break;
        }
        if (budget + (size_t)size + 512 > 4u * 1024u * 1024u)
            break;
        budget += (size_t)size + 512;
        included++;
    }
    char count[32];
    (void)snprintf(count, sizeof(count), "%zu", included);
    args[4] = count;
    PGresult *records = NULL;
    if (status == BC_OK && included)
        status = bc_api_db_query(
            s,
            "SELECT r.raw_bytes FROM carbon.calculation_job_reviews j JOIN carbon.records r ON "
            "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
            "(j.workspace_id,j.project_id,'base','ReviewDecision',j.review_id,j.review_hash) "
            "WHERE j.workspace_id=$1::uuid AND j.project_id=$2::uuid AND j.job_id=$3::uuid "
            "AND ($4::uuid IS NULL OR j.review_id>$4::uuid) ORDER BY j.review_id LIMIT $5::int",
            5, args, &records, e);
    if (status == BC_OK && included && (size_t)PQntuples(records) != included)
        status = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_REVIEW_RECORD_MISSING");
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *items = doc ? yyjson_mut_arr(doc) : NULL,
                   *pin = doc ? yyjson_mut_obj(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    bool ok = root && items && pin;
    if (status == BC_OK)
        ok =
            ok && bc_api_copy_member(doc, pin, "id", revision) &&
            bc_api_copy_member(doc, pin, "content_hash", revision) &&
            yyjson_mut_obj_add_val(doc, root, "assessment_revision", pin) &&
            bc_api_put_string(doc, root, "snapshot_id", PQgetvalue(header, 0, 0)) &&
            bc_api_put_string(doc, root, "result_hash", PQgetvalue(header, 0, 1)) &&
            yyjson_mut_obj_add_uint(doc, root, "total_items", strtoull(PQgetvalue(header, 0, 4), NULL, 10)) &&
            yyjson_mut_obj_add_val(doc, root, "items", items);
    for (size_t i = 0; status == BC_OK && ok && i < included; i++) {
        BcJson record = {0};
        status = bc_api_bytea_json(records, (int)i, 0, &record, e);
        char digest[65];
        if (status == BC_OK)
            status = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE,
                                         yyjson_doc_get_root(record.doc), "record", digest, e);
        if (status == BC_OK && strcmp(digest, PQgetvalue(metadata, (int)i, 1)))
            status = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_REVIEW_INTEGRITY_FAILED");
        yyjson_mut_val *item = doc ? yyjson_mut_obj(doc) : NULL, *ref = doc ? yyjson_mut_obj(doc) : NULL;
        if (status == BC_OK)
            ok = item && ref && bc_api_put_string(doc, ref, "id", PQgetvalue(metadata, (int)i, 0)) &&
                 bc_api_put_string(doc, ref, "content_hash", digest) &&
                 yyjson_mut_obj_add_val(doc, item, "review_revision", ref) &&
                 yyjson_mut_obj_add_val(doc, item, "review_decision",
                                        yyjson_val_mut_copy(doc, yyjson_doc_get_root(record.doc))) &&
                 yyjson_mut_obj_add_bool(doc, item, "current_head",
                                         !strcmp(PQgetvalue(metadata, (int)i, 3), "t")) &&
                 yyjson_mut_arr_append(items, item);
        bc_json_free(&record);
    }
    if (status == BC_OK && included < available && included) {
        char next[256];
        (void)snprintf(next, sizeof(next), "%s%s", prefix, PQgetvalue(metadata, (int)included - 1, 0));
        ok = ok && bc_api_put_string(doc, root, "next_cursor", next);
    } else if (status == BC_OK)
        ok = ok && yyjson_mut_obj_add_null(doc, root, "next_cursor");
    BcJson json = {0};
    if (status == BC_OK)
        status = ok ? freeze(doc, &json, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    if (status == BC_OK)
        status = response(schemas, "AssessmentInputReviewPage", &json, project, out, e);
    bc_json_free(&json);
    yyjson_mut_doc_free(doc);
    PQclear(records);
    PQclear(metadata);
    PQclear(header);
    bc_json_free(&view);
    return status;
}
BcStatus bc_api_scenario_summary_store(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                                       yyjson_val *scenario, BcError *e) {
    static const char *keys[] = {"id",
                                 "workspace_id",
                                 "created_at",
                                 "created_by",
                                 "scenario_id",
                                 "project_id",
                                 "version",
                                 "parent_revision",
                                 "baseline_revision",
                                 "state",
                                 "immutable",
                                 "content_hash",
                                 "base_project_revision",
                                 "resource_revision_refs",
                                 "dataset_revision_refs"};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    bool ok = root != NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    for (size_t i = 0; ok && i < sizeof(keys) / sizeof(keys[0]); i++)
        ok = bc_api_copy_member(doc, root, keys[i], scenario);
    if (ok && yyjson_obj_get(scenario, "committed_preview_hash"))
        ok = bc_api_copy_member(doc, root, "committed_preview_hash", scenario);
    ok = ok &&
         yyjson_mut_obj_add_uint(doc, root, "change_count",
                                 yyjson_arr_size(yyjson_obj_get(scenario, "changes"))) &&
         yyjson_mut_obj_add_uint(doc, root, "dependency_node_count",
                                 yyjson_arr_size(yyjson_obj_get(scenario, "dependency_nodes"))) &&
         yyjson_mut_obj_add_uint(doc, root, "dependency_edge_count",
                                 yyjson_arr_size(yyjson_obj_get(scenario, "dependency_edges"))) &&
         yyjson_mut_obj_add_bool(doc, root, "current_head", false);
    BcJson json = {0};
    BcString raw = {0};
    BcStatus status = ok ? freeze(doc, &json, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "ui", "ScenarioSummary", yyjson_doc_get_root(json.doc), e);
    if (status == BC_OK)
        status = bc_api_serialize(doc, &raw, e);
    if (status == BC_OK && raw.len > 1048576)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "SCENARIO_SUMMARY_LIMIT");
    char hash[65];
    if (status == BC_OK)
        status = bc_sha256(raw.data, raw.len, hash, e);
    const char *p[] = {store->workspace, project, text(scenario, "id"), text(scenario, "content_hash"),
                       raw.data,         hash};
    int lengths[] = {0, 0, 0, 0, (int)raw.len, 0}, formats[] = {0, 0, 0, 0, 1, 0};
    PGresult *r = NULL;
    if (status == BC_OK) {
        r = PQexecParams(store->connection,
                         "INSERT INTO "
                         "carbon.record_views(workspace_id,project_id,namespace,record_kind,record_id,record_"
                         "hash,view_kind,raw,raw_sha256) "
                         "VALUES($1::uuid,$2::uuid,'base','ScenarioRevision',$3::uuid,$4,'ScenarioSummaryV1',"
                         "$5::bytea,$6) "
                         "ON CONFLICT DO NOTHING RETURNING record_id",
                         6, NULL, p, lengths, formats, 0);
        if (!r || PQresultStatus(r) != PGRES_TUPLES_OK)
            status = bc_api_error(e, BC_STORAGE_FAILURE, "SCENARIO_SUMMARY_WRITE_FAILED");
        else if (PQntuples(r) != 1)
            status = bc_api_error(e, BC_CONFLICT, "SCENARIO_SUMMARY_ALREADY_EXISTS");
    }
    PQclear(r);
    bc_json_free(&json);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_api_ui_scenarios(BcStore *store, BcSchemaRegistry *schemas, const BcApiRequest *request,
                             const char *project, BcApiResponse *out, BcError *e) {
    const char *scenario = query(request, "scenario_id");
    if (!bc_api_identifier(project) || (scenario && !bc_api_identifier(scenario)) || request->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "CURSOR_OR_PAGE_LIMIT_INVALID");
    BcJson current = {0}, token_value = {0}, page = {0};
    BcStatus status = bc_api_get_project(store, project, &current, e);
    const char *parameters[] = {store->workspace, project, scenario};
    PGresult *metadata = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(store,
            "SELECT v.record_id::text,v.record_hash,octet_length(v.raw)::text,v.raw_sha256,"
            "EXISTS(SELECT 1 FROM carbon.heads h WHERE h.workspace_id=v.workspace_id AND "
            "h.project_id=v.project_id AND h.namespace='base' AND h.slot_kind='scenario' "
            "AND h.record_kind='ScenarioRevision' AND h.record_id=v.record_id AND h.content_hash=v.record_hash) "
            "FROM carbon.record_views v JOIN carbon.records r ON "
            "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
            "(v.workspace_id,v.project_id,v.namespace,v.record_kind,v.record_id,v.record_hash) "
            "WHERE v.workspace_id=$1::uuid AND v.project_id=$2::uuid AND v.namespace='base' "
            "AND v.record_kind='ScenarioRevision' AND v.view_kind='ScenarioSummaryV1' "
            "AND ($3::text IS NULL OR r.projection->>'scenario_id'=$3) ORDER BY v.record_id LIMIT 50001",
            3, parameters, &metadata, e);
    size_t count = status == BC_OK ? (size_t)PQntuples(metadata) : 0;
    if (count > 50000)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "SCENARIO_LIST_METADATA_LIMIT");
    size_t *authorized = status == BC_OK ? bc_alloc(store->allocator, (count ? count : 1) * sizeof(*authorized)) : NULL;
    yyjson_mut_doc *token_doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *token_root = token_doc ? yyjson_mut_obj(token_doc) : NULL,
                   *token_items = token_doc ? yyjson_mut_arr(token_doc) : NULL,
                   *project_pin = token_doc ? yyjson_mut_obj(token_doc) : NULL;
    if (token_doc)
        yyjson_mut_doc_set_root(token_doc, token_root);
    yyjson_val *current_root = yyjson_doc_get_root(current.doc);
    bool ok = token_root && token_items && project_pin && authorized &&
        bc_api_put_string(token_doc, token_root, "version", "scenario-list-v2") &&
        bc_api_put_string(token_doc, token_root, "workspace", store->workspace) &&
        bc_api_put_string(token_doc, token_root, "project", project) &&
        bc_api_put_string(token_doc, token_root, "actor_iss", store->issuer) &&
        bc_api_put_string(token_doc, token_root, "actor_sub", store->subject) &&
        bc_api_copy_member(token_doc, project_pin, "id", current_root) &&
        bc_api_copy_member(token_doc, project_pin, "content_hash", current_root) &&
        yyjson_mut_obj_add_val(token_doc, token_root, "project_revision", project_pin) &&
        bc_api_put_string(token_doc, token_root, "scenario_filter", scenario ? scenario : "") &&
        yyjson_mut_obj_add_val(token_doc, token_root, "items", token_items);
    if (status == BC_OK && !ok)
        status = bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    size_t authorized_count = 0;
    /* Filter against the current complete source closure before pagination.
     * The token binds the entire authorised metadata list, never one page. */
    for (size_t i = 0; status == BC_OK && i < count; i++) {
        BcRecordRef ref = {"base", "ScenarioRevision", PQgetvalue(metadata, (int)i, 0), PQgetvalue(metadata, (int)i, 1), "record"};
        BcError access_error = {0};
        BcStatus access = bc_api_scenario_record_access(store, project, &ref, &access_error);
        if (access != BC_OK && !strcmp(access_error.code, "SOURCE_ACCESS_DENIED"))
            continue;
        if (access != BC_OK) {
            status = access;
            if (e)
                *e = access_error;
            break;
        }
        size_t bytes = (size_t)strtoull(PQgetvalue(metadata, (int)i, 2), NULL, 10);
        if (!bytes || bytes > 1048576) {
            status = bc_api_error(e, BC_STORAGE_FAILURE, "SCENARIO_SUMMARY_INTEGRITY");
            break;
        }
        authorized[authorized_count++] = i;
        yyjson_mut_val *item = yyjson_mut_obj(token_doc);
        ok = item && bc_api_put_string(token_doc, item, "id", ref.id) &&
             bc_api_put_string(token_doc, item, "hash", ref.hash) &&
             bc_api_put_string(token_doc, item, "view_hash", PQgetvalue(metadata, (int)i, 3)) &&
             yyjson_mut_obj_add_bool(token_doc, item, "current_head", !strcmp(PQgetvalue(metadata, (int)i, 4), "t")) &&
             yyjson_mut_arr_append(token_items, item);
        if (!ok)
            status = bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    }
    BcString token_raw = {0};
    if (status == BC_OK)
        status = bc_api_serialize(token_doc, &token_raw, e);
    BcJsonLimits token_limits = bc_json_limits();
    token_limits.max_bytes = 16u * 1024u * 1024u;
    token_limits.max_nodes = 1000000;
    if (status == BC_OK)
        status = bc_json_parse(store->allocator, token_raw.data, token_raw.len, &token_limits, &token_value, e);
    char token[65] = {0}, prefix[80];
    if (status == BC_OK)
        status = representation_hash(yyjson_doc_get_root(token_value.doc), token, e);
    (void)snprintf(prefix, sizeof(prefix), "scen2:%s:", token);
    size_t start = 0;
    if (status == BC_OK && request->cursor) {
        size_t prefix_length = strlen(prefix);
        if (strlen(request->cursor) != prefix_length + 36 || strncmp(request->cursor, prefix, prefix_length) ||
            !bc_api_identifier(request->cursor + prefix_length))
            status = bc_api_error(e, BC_CONFLICT, "SCENARIO_LIST_CHANGED");
        else {
            bool found = false;
            for (size_t i = 0; i < authorized_count; i++)
                if (!strcmp(PQgetvalue(metadata, (int)authorized[i], 0), request->cursor + prefix_length)) {
                    start = i + 1;
                    found = true;
                    break;
                }
            if (!found)
                status = bc_api_error(e, BC_INVALID_INPUT, "CURSOR_INVALID");
        }
    }
    size_t limit = request->limit ? request->limit : 50, included = 0, budget = 4096;
    while (status == BC_OK && start + included < authorized_count && included < limit) {
        size_t bytes = (size_t)strtoull(PQgetvalue(metadata, (int)authorized[start + included], 2), NULL, 10);
        if (bytes + 256 > 4u * 1024u * 1024u - budget)
            break;
        budget += bytes + 256;
        included++;
    }
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *items = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    if (status == BC_OK && (!root || !items))
        status = bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    for (size_t i = 0; status == BC_OK && i < included; i++) {
        int row = (int)authorized[start + i];
        const char *read_parameters[] = {store->workspace, project, PQgetvalue(metadata, row, 0), PQgetvalue(metadata, row, 1)};
        PGresult *bytes = NULL;
        status = bc_api_db_query(store,
            "SELECT raw FROM carbon.record_views WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
            "AND namespace='base' AND record_kind='ScenarioRevision' AND record_id=$3::uuid "
            "AND record_hash=$4 AND view_kind='ScenarioSummaryV1' AND octet_length(raw)<=1048576",
            4, read_parameters, &bytes, e);
        if (status == BC_OK && PQntuples(bytes) != 1)
            status = bc_api_error(e, BC_STORAGE_FAILURE, "SCENARIO_SUMMARY_INTEGRITY");
        size_t length = 0;
        unsigned char *raw = status == BC_OK ? PQunescapeBytea((unsigned char *)PQgetvalue(bytes, 0, 0), &length) : NULL;
        char raw_hash[65];
        if (status == BC_OK && !raw)
            status = bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
        if (status == BC_OK)
            status = bc_sha256(raw, length, raw_hash, e);
        if (status == BC_OK && (length != strtoull(PQgetvalue(metadata, row, 2), NULL, 10) ||
                                strcmp(raw_hash, PQgetvalue(metadata, row, 3))))
            status = bc_api_error(e, BC_STORAGE_FAILURE, "SCENARIO_SUMMARY_INTEGRITY");
        BcJson value = {0};
        if (status == BC_OK)
            status = bc_json_parse(store->allocator, (const char *)raw, length, NULL, &value, e);
        yyjson_val *v = yyjson_doc_get_root(value.doc);
        if (status == BC_OK && (strcmp(text(v, "id"), read_parameters[2]) ||
            strcmp(text(v, "content_hash"), read_parameters[3]) || strcmp(text(v, "workspace_id"), store->workspace) ||
            strcmp(text(v, "project_id"), project) || (scenario && strcmp(text(v, "scenario_id"), scenario))))
            status = bc_api_error(e, BC_STORAGE_FAILURE, "SCENARIO_SUMMARY_SCOPE_MISMATCH");
        yyjson_mut_val *item = status == BC_OK ? yyjson_val_mut_copy(doc, v) : NULL;
        if (status == BC_OK && (!item || !yyjson_mut_obj_put(item, yyjson_mut_str(doc, "current_head"),
            yyjson_mut_bool(doc, !strcmp(PQgetvalue(metadata, row, 4), "t"))) || !yyjson_mut_arr_append(items, item)))
            status = bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
        PQfreemem(raw);
        PQclear(bytes);
        bc_json_free(&value);
    }
    if (status == BC_OK) {
        ok = yyjson_mut_obj_add_val(doc, root, "items", items) &&
             bc_api_put_string(doc, root, "list_snapshot_token", token);
        if (start + included < authorized_count && included) {
            char cursor[128];
            (void)snprintf(cursor, sizeof(cursor), "%s%s", prefix,
                           PQgetvalue(metadata, (int)authorized[start + included - 1], 0));
            ok = ok && bc_api_put_string(doc, root, "next_cursor", cursor);
        } else
            ok = ok && yyjson_mut_obj_add_null(doc, root, "next_cursor");
        status = ok ? freeze(doc, &page, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    }
    if (status == BC_OK)
        status = response(schemas, "ScenarioSummaryPage", &page, project, out, e);
    bc_json_free(&current);
    bc_json_free(&token_value);
    bc_json_free(&page);
    bc_string_free(&token_raw);
    yyjson_mut_doc_free(token_doc);
    yyjson_mut_doc_free(doc);
    bc_free(store->allocator, authorized);
    PQclear(metadata);
    return status;
}
BcStatus bc_api_ui_coverage(BcStore *store, BcSchemaRegistry *schemas, const BcApiRequest *request,
                            const char *id, const char *kind, BcApiResponse *out, BcError *e) {
    char project[37];
    BcJson page = {0};
    BcStatus status = bc_calculation_snapshot_access(store, id, project, e);
    if (status == BC_OK)
        status = bc_calculation_snapshot_coverage(store, schemas, id, kind, request->cursor,
                                                  request->limit ? request->limit : 100, &page, e);
    if (status == BC_OK)
        status = response(schemas, "CalculationCoveragePage", &page, project, out, e);
    bc_json_free(&page);
    return status;
}
BcStatus bc_api_ui_calculation(BcStore *store, BcSchemaRegistry *schemas, const char *id, BcApiResponse *out,
                               BcError *e) {
    BcJson summary = {0};
    char project[37];
    BcStatus status = bc_calculation_snapshot_access(store, id, project, e);
    if (status == BC_OK)
        status = bc_calculation_snapshot_summary(store, id, &summary, e);
    yyjson_val *root = yyjson_doc_get_root(summary.doc);
    if (status == BC_OK &&
        (strcmp(text(root, "id"), id) || strcmp(text(root, "workspace_id"), store->workspace) ||
         strcmp(text(root, "project_id"), project)))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "CALCULATION_SUMMARY_SCOPE_MISMATCH");
    const char *parameters[] = {store->workspace, project, id};
    PGresult *r = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            store,
            "SELECT c.result_hash,c.input_hash,c.scenario_revision_id::text,c.scenario_hash,"
            "c.assessment_revision_id::text,c.assessment_hash,"
            "(NOT EXISTS(SELECT 1 FROM carbon.heads h WHERE h.workspace_id=c.workspace_id AND "
            "h.project_id=c.project_id "
            "AND h.namespace='base' AND h.slot_kind='scenario' AND h.slot_id=c.scenario_id "
            "AND h.record_id=c.scenario_revision_id AND h.content_hash=c.scenario_hash) "
            "OR NOT EXISTS(SELECT 1 FROM carbon.heads p WHERE p.workspace_id=c.workspace_id AND "
            "p.project_id=c.project_id "
            "AND p.namespace='base' AND p.slot_kind='project' AND p.slot_id=c.project_id "
            "AND p.record_id::text=s.projection->>'base_project_revision_id' "
            "AND p.content_hash=s.projection->>'base_project_revision_hash') "
            "OR EXISTS(SELECT 1 FROM carbon.calculation_job_reviews v WHERE "
            "(v.workspace_id,v.project_id,v.job_id)=(c.workspace_id,c.project_id,c.job_id) "
            "AND NOT EXISTS(SELECT 1 FROM carbon.heads h WHERE h.workspace_id=v.workspace_id AND "
            "h.project_id=v.project_id "
            "AND h.namespace='base' AND h.slot_kind='review.'||v.subject_kind AND h.slot_id=v.subject_id "
            "AND h.record_kind='ReviewDecision' AND h.record_id=v.review_id AND "
            "h.content_hash=v.review_hash))) "
            "FROM carbon.calculation_snapshots c JOIN carbon.records s ON "
            "(s.workspace_id,s.project_id,s.namespace,s.kind,s.id,s.content_hash)="
            "(c.workspace_id,c.project_id,'base','ScenarioRevision',c.scenario_revision_id,c.scenario_hash) "
            "WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.snapshot_id=$3::uuid",
            3, parameters, &r, e);
    yyjson_val *scenario = yyjson_obj_get(root, "scenario_revision"),
               *assessment = yyjson_obj_get(root, "assessment_revision_ref");
    if (status == BC_OK && (PQntuples(r) != 1 || strcmp(text(root, "result_hash"), PQgetvalue(r, 0, 0)) ||
                            strcmp(text(root, "input_hash"), PQgetvalue(r, 0, 1)) ||
                            strcmp(text(scenario, "id"), PQgetvalue(r, 0, 2)) ||
                            strcmp(text(scenario, "content_hash"), PQgetvalue(r, 0, 3)) ||
                            strcmp(text(assessment, "id"), PQgetvalue(r, 0, 4)) ||
                            strcmp(text(assessment, "content_hash"), PQgetvalue(r, 0, 5))))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "CALCULATION_SUMMARY_INTEGRITY");
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_doc_mut_copy(summary.doc, NULL) : NULL;
    if (status == BC_OK &&
        (!doc || !yyjson_mut_obj_put(
                     yyjson_mut_doc_get_root(doc), yyjson_mut_str(doc, "newer_changes_available"),
                     yyjson_mut_bool(doc, yyjson_is_true(yyjson_obj_get(root, "newer_changes_available")) ||
                                              !strcmp(PQgetvalue(r, 0, 6), "t")))))
        status = bc_api_error(e, BC_OUT_OF_MEMORY, "UI_VIEW_MEMORY");
    BcJson view = {0};
    if (status == BC_OK)
        status = freeze(doc, &view, e);
    if (status == BC_OK)
        status = response(schemas, "CalculationSummary", &view, project, out, e);
    yyjson_mut_doc_free(doc);
    bc_json_free(&view);
    PQclear(r);
    bc_json_free(&summary);
    return status;
}
