#include "whole_life_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
BcStatus bc_api_whole_life_assessment_reviews(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                              const char *id, BcApiResponse *out, BcError *e) {
    if (!bc_api_identifier(id) || req->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_REVIEW_PAGE_LIMIT_INVALID");
    bool seen[2] = {false};
    for (size_t i = 0; i < req->query_count; i++) {
        size_t n;
        if (!strcmp(req->queries[i].name, "cursor"))
            n = 0;
        else if (!strcmp(req->queries[i].name, "limit"))
            n = 1;
        else
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
        if (seen[n])
            return bc_api_error(e, BC_INVALID_INPUT, "DUPLICATE_QUERY");
        seen[n] = true;
    }
    BcStatus st = bc_calculation_assessment_require_namespace(s, id, "whole_life_inputs_0_3", e);
    BcJson view = {0};
    char project[37] = {0};
    if (st == BC_OK)
        st = bc_calculation_assessment_read(s, schemas, id, &view, project, e);
    yyjson_val *revision = wl_get(yyjson_doc_get_root(view.doc), "assessment_revision"),
               *snapshot = wl_get(revision, "snapshot");
    PGresult *header = NULL;
    if (st == BC_OK)
        st = wl_sql(
            s,
            "SELECT snapshot_id::text,result_hash,job_id::text,(SELECT count(*) FROM "
            "carbon.calculation_job_reviews r "
            "WHERE(r.workspace_id,r.project_id,r.job_id)=(c.workspace_id,c.project_id,c.job_id))::text FROM "
            "carbon.calculation_snapshots c WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND "
            "c.assessment_revision_id=$3::uuid AND c.namespace='whole_life_inputs_0_3'",
            3, (const char *[]){s->workspace, project, id}, &header, e);
    if (st == BC_OK &&
        (PQntuples(header) != 1 || strcmp(PQgetvalue(header, 0, 0), wl_text(snapshot, "snapshot_id")) ||
         strcmp(PQgetvalue(header, 0, 1), wl_text(snapshot, "result_hash"))))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_SNAPSHOT_MISMATCH");
    if (st == BC_OK && strtoull(PQgetvalue(header, 0, 3), NULL, 10) > 50000)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REVIEW_ITEM_LIMIT");
    char prefix[180] = {0}, after_ns[17] = {0}, after_kind[101] = {0}, after_id[37] = {0};
    if (st == BC_OK) {
        (void)snprintf(prefix, sizeof(prefix), "awrev1:%s:%s:%s:", id, wl_text(revision, "content_hash"),
                       PQgetvalue(header, 0, 1));
        if (req->cursor) {
            size_t n = strlen(prefix);
            const char *cursor = req->cursor + n, *first = NULL, *second = NULL;
            if (strlen(req->cursor) <= n || strncmp(req->cursor, prefix, n) ||
                (first = strchr(cursor, ':')) == NULL || (second = strchr(first + 1, ':')) == NULL ||
                strchr(second + 1, ':') || !bc_api_identifier(second + 1) ||
                (size_t)(first - cursor) >= sizeof(after_ns) ||
                (size_t)(second - first - 1) >= sizeof(after_kind))
                st = bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_REVIEW_CURSOR_INVALID");
            else {
                memcpy(after_ns, cursor, (size_t)(first - cursor));
                memcpy(after_kind, first + 1, (size_t)(second - first - 1));
                strcpy(after_id, second + 1);
                if ((strcmp(after_ns, "base") && strcmp(after_ns, "whole_life")) || !*after_kind)
                    st = bc_api_error(e, BC_INVALID_INPUT, "ASSESSMENT_REVIEW_CURSOR_INVALID");
            }
        }
    }
    const char *base = "SELECT "
                       "j.review_namespace,j.review_kind,j.review_id::text,j.review_hash,octet_length(r.raw_"
                       "bytes)::text,EXISTS(SELECT 1 FROM carbon.heads h "
                       "WHERE(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id,h.record_kind,h."
                       "record_id,h.content_hash)=(j.workspace_id,j.project_id,j.review_namespace,'review.'||"
                       "j.subject_kind,j.subject_id,j.review_kind,j.review_id,j.review_hash)) FROM "
                       "carbon.calculation_job_reviews j LEFT JOIN carbon.records r "
                       "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(j.workspace_"
                       "id,j.project_id,j.review_namespace,j.review_kind,j.review_id,j.review_hash) WHERE "
                       "j.workspace_id=$1::uuid AND j.project_id=$2::uuid AND j.job_id=$3::uuid AND($4='' "
                       "OR(j.review_namespace,j.review_kind,j.review_id)>($4,$5,CAST(NULLIF($6,'') AS "
                       "uuid))) ORDER BY j.review_namespace,j.review_kind,j.review_id LIMIT $7::int";
    size_t limit = req->limit ? req->limit : 50;
    char fetch[8];
    (void)snprintf(fetch, sizeof(fetch), "%zu", limit + 1);
    const char *p[] = {s->workspace, project,    st == BC_OK ? PQgetvalue(header, 0, 2) : "",
                       after_ns,     after_kind, after_id,
                       fetch};
    PGresult *metadata = NULL;
    if (st == BC_OK)
        st = wl_sql(s, base, 7, p, &metadata, e);
    size_t available = st == BC_OK ? (size_t)PQntuples(metadata) : 0, included = 0, budget = 4096;
    while (st == BC_OK && included < available && included < limit) {
        if (PQgetisnull(metadata, (int)included, 4)) {
            st = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_REVIEW_RECORD_MISSING");
            break;
        }
        uint64_t size = strtoull(PQgetvalue(metadata, (int)included, 4), NULL, 10);
        if (!size || size > 4194304 - 4096 - 512) {
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REVIEW_ITEM_LIMIT");
            break;
        }
        if (budget + (size_t)size + 512 > 4194304)
            break;
        budget += (size_t)size + 512;
        included++;
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && items;
    if (st == BC_OK)
        ok = ok && yyjson_mut_obj_add_val(d, root, "assessment_revision", wl_pin(d, revision)) &&
             bc_api_put_string(d, root, "snapshot_id", PQgetvalue(header, 0, 0)) &&
             bc_api_put_string(d, root, "result_hash", PQgetvalue(header, 0, 1)) &&
             yyjson_mut_obj_add_uint(d, root, "total_items", strtoull(PQgetvalue(header, 0, 3), NULL, 10)) &&
             yyjson_mut_obj_add_val(d, root, "items", items);
    for (size_t i = 0; st == BC_OK && i < included; i++) {
        const char *ns = PQgetvalue(metadata, (int)i, 0), *kind = PQgetvalue(metadata, (int)i, 1),
                   *review_id = PQgetvalue(metadata, (int)i, 2), *hash = PQgetvalue(metadata, (int)i, 3);
        const char *family = !strcmp(ns, "base")                      ? "base"
                             : !strcmp(kind, "InputAcceptanceReview") ? "whole_life_rt"
                                                                      : "whole_life";
        if ((!strcmp(ns, "base") && strcmp(kind, "ReviewDecision")) ||
            (!strcmp(ns, "whole_life") && strcmp(kind, "InputAcceptanceReview") &&
             strcmp(kind, "InputReviewDecision"))) {
            st = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_REVIEW_TYPE_UNSUPPORTED");
            break;
        }
        PGresult *record = NULL;
        st = wl_sql(s,
                    "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND "
                    "project_id=$2::uuid AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 "
                    "AND octet_length(raw_bytes)<=4194304",
                    6, (const char *[]){s->workspace, project, ns, kind, review_id, hash}, &record, e);
        if (st == BC_OK && PQntuples(record) != 1)
            st = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_REVIEW_RECORD_MISSING");
        BcJson j = {0};
        if (st == BC_OK)
            st = bc_api_bytea_json(record, 0, 0, &j, e);
        char digest[65] = {0};
        if (st == BC_OK)
            st = bc_canonical_digest(s->allocator,
                                     !strcmp(ns, "base") ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE,
                                     yyjson_doc_get_root(j.doc), "record", digest, e);
        if (st == BC_OK && strcmp(hash, digest))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "ASSESSMENT_REVIEW_INTEGRITY_FAILED");
        if (st == BC_OK)
            st = bc_schema_validate(schemas, family, kind, yyjson_doc_get_root(j.doc), e);
        yyjson_mut_val *item = d ? yyjson_mut_obj(d) : NULL, *pin = d ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK) {
            ok = ok && item && pin && bc_api_put_string(d, pin, "id", review_id) &&
                 bc_api_put_string(d, pin, "content_hash", hash) &&
                 yyjson_mut_obj_add_val(d, item, "review_revision", pin) &&
                 yyjson_mut_obj_add_val(d, item, "review_decision",
                                        yyjson_val_mut_copy(d, yyjson_doc_get_root(j.doc))) &&
                 yyjson_mut_obj_add_bool(d, item, "current_head",
                                         !strcmp(PQgetvalue(metadata, (int)i, 5), "t"));
            if (!strcmp(ns, "whole_life"))
                ok = ok && bc_api_put_string(d, item, "review_namespace", ns) &&
                     bc_api_put_string(d, item, "review_kind", kind);
            ok = ok && yyjson_mut_arr_append(items, item);
        }
        bc_json_free(&j);
        PQclear(record);
    }
    if (st == BC_OK && included < available && included) {
        char next[256];
        int n =
            snprintf(next, sizeof(next), "%s%s:%s:%s", prefix, PQgetvalue(metadata, (int)included - 1, 0),
                     PQgetvalue(metadata, (int)included - 1, 1), PQgetvalue(metadata, (int)included - 1, 2));
        if (n < 0 || (size_t)n >= sizeof(next))
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REVIEW_CURSOR_LIMIT");
        else
            ok = ok && bc_api_put_string(d, root, "next_cursor", next);
    } else if (st == BC_OK)
        ok = ok && yyjson_mut_obj_add_null(d, root, "next_cursor");
    if (d)
        yyjson_mut_doc_set_root(d, root);
    BcJson value = {0};
    if (st == BC_OK)
        st = ok ? wl_freeze(d, &value, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "ui", "AssessmentInputReviewPage", &value, 200, out, e);
    if (st == BC_OK && out->body.len > 4194304)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "ASSESSMENT_REVIEW_PAGE_LIMIT");
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&value);
    yyjson_mut_doc_free(d);
    PQclear(metadata);
    PQclear(header);
    bc_json_free(&view);
    return st;
}
