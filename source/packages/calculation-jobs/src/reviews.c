#include "internal.h"
#include <string.h>
static const char *kind(const char *type) {
    const char *types[] = {"evidence_anchor", "quantity_observation", "impact_observation",
                           "mapping_decision", "methodology_profile_revision"};
    const char *kinds[] = {"Evidence", "QuantityObservation", "ImpactObservation", "MappingDecision",
                           "MethodologyProfileRevision"};
    for (size_t i = 0; i < 5; i++)
        if (!strcmp(type, types[i]))
            return kinds[i];
    return NULL;
}
BcStatus cj_reviews_current(BcStore *s, const char *project, const char *job, BcError *e) {
    const char *p[] = {s->workspace, project, job};
    PGresult *r = NULL;
    BcStatus status =
        cj_sql(s,
               "SELECT count(*),count(h.matched) FROM carbon.calculation_job_reviews r LEFT JOIN "
               "LATERAL(SELECT 1 AS matched FROM carbon.heads h WHERE h.workspace_id=$1::uuid AND "
               "h.project_id=$2::uuid AND h.namespace=COALESCE(to_jsonb(r)->>'review_namespace','base') AND "
               "h.slot_kind='review.'||r.subject_kind AND h.slot_id=r.subject_id AND "
               "h.record_kind=COALESCE(to_jsonb(r)->>'review_kind','ReviewDecision') AND "
               "h.record_id=r.review_id AND h.content_hash=r.review_hash LIMIT 1 OFFSET 0) h ON true WHERE "
               "r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.job_id=$3::uuid",
               3, p, NULL, NULL, &r, e);
    if (status == BC_OK && strcmp(PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1)))
        status = cj_error(e, BC_CONFLICT, "CALCULATION_APPROVAL_CHANGED");
    PQclear(r);
    return status;
}
BcStatus cj_reviews_capture(BcStore *s, const char *project, const char *job, yyjson_val *reviews,
                            BcError *e) {
    if (!yyjson_is_arr(reviews) || yyjson_arr_size(reviews) > 50000)
        return cj_error(e, BC_RESOURCE_LIMIT, "CALCULATION_REVIEW_LIMIT");
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *array = d ? yyjson_mut_arr(d) : NULL;
    bool ok = array != NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(reviews);
    yyjson_val *v;
    BcStatus status = BC_OK;
    while (ok && (v = yyjson_arr_iter_next(&it))) {
        const char *k = kind(cj_text(v, "subject_type"));
        if (!k || !cj_id(cj_text(v, "subject_id")) || !cj_id(cj_text(v, "id"))) {
            status = cj_error(e, BC_INVALID_INPUT, "CALCULATION_REVIEW_PIN");
            break;
        }
        char review_hash[65];
        status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", review_hash, e);
        if (status != BC_OK)
            break;
        yyjson_mut_val *item = yyjson_mut_obj(d);
        ok = item && cj_string(d, item, "subject_kind", k) &&
             cj_copy(d, item, "subject_id", yyjson_obj_get(v, "subject_id")) &&
             cj_copy(d, item, "review_id", yyjson_obj_get(v, "id")) &&
             cj_string(d, item, "review_hash", review_hash) && yyjson_mut_arr_append(array, item);
    }
    BcJson pins = {0};
    BcString bytes = {0};
    if (status == BC_OK)
        status = ok ? cj_freeze(s->allocator, d, array, 16u * 1024u * 1024u, &pins, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = cj_bytes(s->allocator, yyjson_doc_get_root(pins.doc), 16u * 1024u * 1024u, &bytes, e);
    PGresult *r = NULL;
    const char *p[] = {s->workspace, project, job, bytes.data};
    if (status == BC_OK)
        status = cj_sql(s,
                        "INSERT INTO "
                        "carbon.calculation_job_reviews(workspace_id,project_id,job_id,subject_kind,subject_"
                        "id,review_id,review_hash) SELECT "
                        "$1::uuid,$2::uuid,$3::uuid,x.subject_kind,x.subject_id,x.review_id,x.review_hash "
                        "FROM jsonb_to_recordset($4::jsonb) AS x(subject_kind text,subject_id uuid,review_id "
                        "uuid,review_hash text)",
                        4, p, NULL, NULL, &r, e);
    PQclear(r);
    if (status == BC_OK)
        status = cj_reviews_current(s, project, job, e);
    bc_string_free(&bytes);
    bc_json_free(&pins);
    yyjson_mut_doc_free(d);
    return status;
}
