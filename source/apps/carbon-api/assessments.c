#include "calculations.h"
#include "internal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WORKFLOW_BYTES (4u * 1024u * 1024u)
#define REVIEW_LIMIT 50000u

/* EXT's frozen transition DTO wraps the immutable assessment with the exact
 * state receipt. The latter can be historical on an idempotent retry: never
 * replace it with the current state returned by a subsequent view lookup. */
BcStatus bc_api_assessment_transition_view(BcStore *s, BcSchemaRegistry *schemas, const char *id,
                                           BcApiResponse *out, BcError *e) {
    BcJson receipt = {0}, current_view = {0};
    BcStatus status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &receipt, e);
    char project[37];
    if (status == BC_OK)
        status = bc_calculation_assessment_read(s, schemas, id, &current_view, project, e);
    yyjson_mut_doc *d = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (status == BC_OK &&
        (!v || !bc_api_copy_member(d, v, "assessment_revision", yyjson_doc_get_root(current_view.doc)) ||
         !yyjson_mut_obj_add_val(d, v, "workflow", yyjson_val_mut_copy(d, yyjson_doc_get_root(receipt.doc)))))
        status = bc_api_error(e, BC_OUT_OF_MEMORY, "ASSESSMENT_MEMORY");
    if (status == BC_OK) {
        bc_string_free(&out->body);
        status = bc_api_mut_response(schemas, "AssessmentRevisionView", d, 200, out, e);
    }
    yyjson_mut_doc_free(d);
    bc_json_free(&receipt);
    bc_json_free(&current_view);
    return status;
}

static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static BcStatus action_role(const char *from, const char *to, BcRole *role, BcError *e) {
    if ((!strcmp(from, "draft") || !strcmp(from, "changes_requested")) && !strcmp(to, "in_review"))
        *role = BC_ROLE_EDITOR;
    else if (!strcmp(from, "in_review") && !strcmp(to, "changes_requested"))
        *role = BC_ROLE_REVIEWER;
    else if (!strcmp(from, "in_review") && !strcmp(to, "approved"))
        *role = BC_ROLE_APPROVER;
    else if (!strcmp(from, "approved") && !strcmp(to, "issued"))
        *role = BC_ROLE_ISSUER;
    else
        return bc_api_error(e, BC_CONFLICT, "ASSESSMENT_TRANSITION_INVALID");
    return BC_OK;
}
static BcStatus project_lock(BcStore *s, const char *project, BcError *e) {
    const char *p[] = {s->workspace, project};
    PGresult *r = NULL;
    BcStatus status =
        bc_api_db_query(s,
                        "SELECT h.record_id FROM carbon.heads h JOIN carbon.projects p ON "
                        "(p.workspace_id,p.id)=(h.workspace_id,h.project_id) WHERE h.workspace_id=$1::uuid "
                        "AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='project' "
                        "AND h.slot_id=$2::uuid AND NOT p.archived FOR UPDATE OF h",
                        2, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_CONFLICT, "ASSESSMENT_PROJECT_NOT_ACTIVE");
    PQclear(r);
    return status;
}
static int compare_ids(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}
/* Review IDs are a set. Sorting borrowed pointers keeps matching linear after
 * O(n log n) sorting and rejects duplicate approval acknowledgements. */
static BcStatus review_ids(yyjson_val *array, const char ***out, size_t *count, BcError *e) {
    *out = NULL;
    *count = yyjson_arr_size(array);
    if (!yyjson_is_arr(array) || *count > REVIEW_LIMIT)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REVIEW_LIMIT");
    const char **ids = calloc(*count ? *count : 1, sizeof(*ids));
    if (!ids)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "ASSESSMENT_MEMORY");
    for (size_t i = 0; i < *count; i++) {
        ids[i] = yyjson_get_str(yyjson_arr_get(array, i));
        if (!bc_api_identifier(ids[i])) {
            free(ids);
            return bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_REVIEW_ID_INVALID");
        }
    }
    qsort(ids, *count, sizeof(*ids), compare_ids);
    for (size_t i = 1; i < *count; i++)
        if (!strcmp(ids[i - 1], ids[i])) {
            free(ids);
            return bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_DUPLICATE_REVIEW");
        }
    *out = ids;
    return BC_OK;
}
static BcStatus frozen_reviews(BcStore *s, const char *project, const char *assessment,
                               const char *const *ids, size_t count, bool exact, BcError *e) {
    const char *p[] = {s->workspace, project, assessment};
    PGresult *rows = NULL;
    BcStatus status =
        bc_api_db_query(s,
                        "SELECT r.review_id::text,h.matched::text FROM carbon.calculation_snapshots c "
                        "JOIN carbon.calculation_job_reviews r ON (r.workspace_id,r.project_id,r.job_id)="
                        "(c.workspace_id,c.project_id,c.job_id) LEFT JOIN LATERAL(SELECT 1 AS matched "
                        "FROM carbon.heads h WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid "
                        "AND h.namespace=COALESCE(to_jsonb(r)->>'review_namespace','base') "
                        "AND h.slot_kind='review.'||r.subject_kind AND h.slot_id=r.subject_id "
                        "AND h.record_kind=COALESCE(to_jsonb(r)->>'review_kind','ReviewDecision') "
                        "AND h.record_id=r.review_id AND h.content_hash=r.review_hash "
                        "LIMIT 1 OFFSET 0) h ON true WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid "
                        "AND c.assessment_revision_id=$3::uuid ORDER BY r.review_id LIMIT 50001",
                        3, p, &rows, e);
    if (status == BC_OK && (size_t)PQntuples(rows) > REVIEW_LIMIT)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REVIEW_LIMIT");
    if (status == BC_OK && exact && (size_t)PQntuples(rows) != count)
        status = bc_api_error(e, BC_CONFLICT, "ASSESSMENT_REVIEW_SET_MISMATCH");
    size_t matched = 0;
    for (int i = 0; status == BC_OK && i < PQntuples(rows); i++) {
        if (exact && PQgetisnull(rows, i, 1))
            status = bc_api_error(e, BC_CONFLICT, "ASSESSMENT_INPUT_REVIEW_CHANGED");
        if (matched < count && !strcmp(ids[matched], PQgetvalue(rows, i, 0)))
            matched++;
    }
    if (status == BC_OK && matched != count)
        status = bc_api_error(e, BC_CONFLICT, "ASSESSMENT_REVIEW_SET_MISMATCH");
    PQclear(rows);
    return status;
}
static BcStatus freeze(yyjson_mut_doc *doc, BcJson *out, BcError *e) {
    BcString bytes = {0};
    BcStatus status = bc_api_serialize(doc, &bytes, e);
    if (status == BC_OK && bytes.len > WORKFLOW_BYTES)
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_WORKFLOW_LIMIT");
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, out, e);
    bc_string_free(&bytes);
    return status;
}
static BcStatus version(yyjson_val *state, uint64_t *out, BcError *e) {
    BcStringView n = bc_json_number(yyjson_obj_get(state, "state_version"));
    char number[32];
    if (!n.data || !n.len || n.len >= sizeof(number))
        return bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_VERSION_INVALID");
    memcpy(number, n.data, n.len);
    number[n.len] = 0;
    errno = 0;
    char *end = NULL;
    unsigned long long value = strtoull(number, &end, 10);
    if (errno || !end || *end || value < 1 || value >= 9007199254740991ULL)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_VERSION_LIMIT");
    *out = (uint64_t)value;
    return BC_OK;
}
static BcStatus history(BcStore *s, const char *project, const char *id, yyjson_val *state, const char *iss,
                        const char *sub, const char *operation, const char *command, BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_val_mut_copy(doc, state) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    BcString raw = {0};
    BcStatus status =
        root ? bc_api_serialize(doc, &raw, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "ASSESSMENT_MEMORY");
    uint64_t v = 0;
    if (status == BC_OK)
        status = version(state, &v, e);
    char number[32];
    (void)snprintf(number, sizeof(number), "%llu", (unsigned long long)v);
    const char *p[] = {s->workspace, project, id,  number,    text(state, "state_hash"),
                       raw.data,     iss,     sub, operation, command};
    PGresult *r = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            s,
            "INSERT INTO carbon.assessment_state_history(workspace_id,project_id,assessment_revision_id,"
            "state_version,state_hash,raw,actor_iss,actor_sub,operation,command) VALUES "
            "($1::uuid,$2::uuid,$3::uuid,$4::bigint,$5,convert_to($6::text,'UTF8'),$7,$8,$9,"
            "convert_to($10::text,'UTF8')) ON CONFLICT DO NOTHING RETURNING state_hash",
            10, p, &r, e);
    PQclear(r);
    r = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            s,
            "SELECT 1 FROM carbon.assessment_state_history WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND assessment_revision_id=$3::uuid AND state_version=$4::bigint "
            "AND state_hash=$5 AND raw=convert_to($6::text,'UTF8')",
            6, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_HISTORY_INTEGRITY_FAILED");
    PQclear(r);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_api_assessment_transition(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                      const BcApiRequest *req, const char *id, yyjson_val *body,
                                      BcApiResponse *out, BcError *e) {
    BcStatus status = bc_schema_validate(schemas, "base", "AssessmentTransitionRequest", body, e);
    if (status == BC_OK &&
        (req->body.len > WORKFLOW_BYTES || yyjson_get_len(yyjson_obj_get(body, "reason")) > 16384))
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REQUEST_LIMIT");
    BcRole role = BC_ROLE_READ;
    if (status == BC_OK)
        status = action_role(text(body, "from_state"), text(body, "to_state"), &role, e);
    if (status == BC_OK)
        status = bc_store_require_role(s, role, e);
    bool approval = role == BC_ROLE_APPROVER || role == BC_ROLE_ISSUER;
    const char **ids = NULL;
    size_t count = 0;
    if (status == BC_OK)
        status = review_ids(yyjson_obj_get(body, "review_decision_ids"), &ids, &count, e);
    BcJson view = {0};
    char project[37] = {0};
    if (status == BC_OK)
        status = bc_calculation_assessment_read(s, schemas, id, &view, project, e);
    if (status == BC_OK)
        status = project_lock(s, project, e);
    bc_json_free(&view);
    PGresult *locked = NULL;
    const char *scope[] = {s->workspace, project, id};
    if (status == BC_OK)
        status = bc_api_db_query(
            s,
            "SELECT a.state_hash,j.actor_iss,j.actor_sub FROM carbon.assessment_states a "
            "JOIN carbon.calculation_snapshots c ON (c.workspace_id,c.project_id,c.assessment_revision_id)="
            "(a.workspace_id,a.project_id,a.assessment_revision_id) JOIN carbon.jobs j ON "
            "(j.workspace_id,j.project_id,j.id)=(c.workspace_id,c.project_id,c.job_id) "
            "WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.assessment_revision_id=$3::uuid "
            "FOR UPDATE OF a",
            3, scope, &locked, e);
    if (status == BC_OK && PQntuples(locked) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_NOT_FOUND");
    if (status == BC_OK)
        status = bc_calculation_assessment_read(s, schemas, id, &view, project, e);
    yyjson_val *root = yyjson_doc_get_root(view.doc), *revision = yyjson_obj_get(root, "assessment_revision"),
               *state = yyjson_obj_get(root, "workflow"), *pin = yyjson_obj_get(body, "assessment_revision");
    if (status == BC_OK &&
        (strcmp(text(pin, "id"), id) || strcmp(text(pin, "content_hash"), text(revision, "content_hash"))))
        status = bc_api_error(e, BC_CONFLICT, "ASSESSMENT_REVISION_MISMATCH");
    char verified[65] = {0};
    if (status == BC_OK)
        status = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, state, "state", verified, e);
    if (status == BC_OK &&
        (strcmp(verified, text(state, "state_hash")) || strcmp(verified, PQgetvalue(locked, 0, 0))))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_STATE_INTEGRITY_FAILED");
    if (status == BC_OK && role == BC_ROLE_APPROVER && !strcmp(s->issuer, PQgetvalue(locked, 0, 1)) &&
        !strcmp(s->subject, PQgetvalue(locked, 0, 2)))
        status = bc_api_error(e, BC_INVALID_INPUT, "SELF_APPROVAL_FORBIDDEN");
    if (status == BC_OK)
        status = frozen_reviews(s, project, id, ids, count, approval, e);
    if (status == BC_OK && approval) {
        yyjson_val *snapshot = yyjson_obj_get(revision, "snapshot");
        int fd = -1;
        uint64_t length = 0;
        char result[65], snapshot_project[37];
        status = bc_calculation_snapshot_open(s, cfg->artifacts, text(snapshot, "snapshot_id"), &fd, &length,
                                              result, snapshot_project, e);
        if (fd >= 0)
            (void)close(fd);
        if (status == BC_OK &&
            (strcmp(project, snapshot_project) || strcmp(result, text(snapshot, "result_hash"))))
            status = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_SNAPSHOT_MISMATCH");
    }
    char request_hash[65] = {0};
    bool replayed = false;
    if (status == BC_OK)
        status =
            bc_api_replay(s, req, "transitionAssessmentRevision", id, body, request_hash, &replayed, out, e);
    if (status == BC_OK && replayed) {
        BcJson receipt = {0};
        status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &receipt, e);
        bc_string_free(&out->body);
        if (status == BC_OK)
            status = bc_api_json_response(schemas, "AssessmentState", &receipt, 200, out, e);
        bc_json_free(&receipt);
    }
    if (status == BC_OK && !replayed) {
        char etag[68];
        (void)snprintf(etag, sizeof(etag), "\"%s\"", verified);
        if (!req->if_match)
            status = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
        else if (strcmp(req->if_match, etag))
            status = bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
        else if (strcmp(text(body, "from_state"), text(state, "state")))
            status = bc_api_error(e, BC_CONFLICT, "ASSESSMENT_STATE_CHANGED");
    }
    yyjson_mut_doc *doc = NULL;
    BcJson next = {0};
    if (status == BC_OK && !replayed) {
        uint64_t v = 0;
        status = version(state, &v, e);
        char now[32] = {0};
        if (status == BC_OK && !bc_api_timestamp(now))
            status = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
        doc = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *value = doc ? yyjson_val_mut_copy(doc, state) : NULL,
                       *reviews = doc ? yyjson_mut_arr(doc) : NULL;
        if (doc)
            yyjson_mut_doc_set_root(doc, value);
        bool ok = value && reviews;
        for (size_t i = 0; ok && i < count; i++)
            ok = yyjson_mut_arr_add_strcpy(doc, reviews, ids[i]);
        ok = ok &&
             yyjson_mut_obj_put(value, yyjson_mut_str(doc, "state"),
                                yyjson_mut_strcpy(doc, text(body, "to_state"))) &&
             yyjson_mut_obj_put(value, yyjson_mut_str(doc, "state_version"), yyjson_mut_uint(doc, v + 1)) &&
             yyjson_mut_obj_put(value, yyjson_mut_str(doc, "updated_at"), yyjson_mut_strcpy(doc, now)) &&
             yyjson_mut_obj_put(value, yyjson_mut_str(doc, "latest_review_decision_ids"), reviews);
        if (status == BC_OK)
            status = ok ? freeze(doc, &next, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "ASSESSMENT_MEMORY");
        char hash[65] = {0};
        if (status == BC_OK)
            status = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE,
                                         yyjson_doc_get_root(next.doc), "state", hash, e);
        if (status == BC_OK &&
            !yyjson_mut_obj_put(value, yyjson_mut_str(doc, "state_hash"), yyjson_mut_strcpy(doc, hash)))
            status = bc_api_error(e, BC_OUT_OF_MEMORY, "ASSESSMENT_MEMORY");
        bc_json_free(&next);
        if (status == BC_OK)
            status = freeze(doc, &next, e);
        if (status == BC_OK)
            status = bc_api_json_response(schemas, "AssessmentState", &next, 200, out, e);
        if (status == BC_OK)
            status = history(s, project, id, state, PQgetvalue(locked, 0, 1), PQgetvalue(locked, 0, 2),
                             "created", NULL, e);
        yyjson_mut_doc *command_doc = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *command_root = command_doc ? yyjson_val_mut_copy(command_doc, body) : NULL;
        if (command_doc)
            yyjson_mut_doc_set_root(command_doc, command_root);
        BcString command = {0};
        if (status == BC_OK)
            status = command_root ? bc_api_serialize(command_doc, &command, e)
                                  : bc_api_error(e, BC_OUT_OF_MEMORY, "ASSESSMENT_MEMORY");
        if (status == BC_OK)
            status = history(s, project, id, yyjson_doc_get_root(next.doc), s->issuer, s->subject,
                             "transitioned", command.data, e);
        const char *p[] = {s->workspace, project, id, verified, hash, out->body.data, s->issuer, s->subject};
        PGresult *r = NULL;
        if (status == BC_OK)
            status = bc_api_db_query(
                s,
                "UPDATE carbon.assessment_states SET state_hash=$5,raw=convert_to($6::text,'UTF8') "
                "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND assessment_revision_id=$3::uuid "
                "AND state_hash=$4 RETURNING state_hash",
                6, p, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = bc_api_error(e, BC_CONFLICT, "ASSESSMENT_STATE_CHANGED");
        PQclear(r);
        r = NULL;
        const char *event[] = {s->workspace, project, id, hash, out->body.data, s->issuer, s->subject};
        if (status == BC_OK)
            status = bc_api_db_query(
                s,
                "WITH a AS(INSERT INTO carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,"
                "operation,target_id,content_hash) VALUES($1::uuid,$2::uuid,$6,$7,'assessment.transition',"
                "$3,$4)) INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
                "VALUES($1::uuid,$2::uuid,'assessment.transitioned',$3::uuid,convert_to($5::text,'UTF8')) "
                "RETURNING sequence",
                7, event, &r, e);
        PQclear(r);
        if (status == BC_OK)
            status = bc_store_idempotency_finish(s, "transitionAssessmentRevision", id, req->idempotency_key,
                                                 request_hash, 200,
                                                 (BcStringView){out->body.data, out->body.len}, e);
        bc_string_free(&command);
        yyjson_mut_doc_free(command_doc);
    }
    if (status == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    yyjson_mut_doc_free(doc);
    bc_json_free(&next);
    bc_json_free(&view);
    PQclear(locked);
    free(ids);
    return status;
}
