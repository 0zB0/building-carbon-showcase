#define _POSIX_C_SOURCE 200809L
#include "bc/operational_model_sources.h"
#include "bc/operational_source_schema.h"
#include "internal.h"
#include <fcntl.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PV_CAPTURE_BYTES (8u * 1024u * 1024u)
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static bool is(yyjson_val *v, const char *s) {
    return yyjson_equals_str(v, s);
}
static BcStatus stopped(atomic_bool *stop, BcError *e) {
    return stop && atomic_load(stop) ? cj_error(e, BC_CANCELLED, "PV_SOURCE_CANCELLED") : BC_OK;
}
static BcStatus sql(BcStore *s, const char *query, int n, const char *const *params, PGresult **r,
                    BcError *e) {
    return cj_sql(s, query, n, params, NULL, NULL, r, e);
}
static BcStatus exact(BcStore *s, const char *project, const char *ns, const char *kind, const char *id,
                      const char *hash, BcJson *out, BcError *e) {
    *out = (BcJson){0};
    if (!cj_id(id) || !cj_hash(hash))
        return cj_error(e, BC_INVALID_INPUT, "PV_RECORD_PIN_INVALID");
    BcRecordRef ref = {ns, kind, id, hash, "record"};
    BcString raw = {0};
    BcStatus st = bc_store_record_get(s, project, &ref, &raw, e);
    if (st == BC_OK && raw.len > PV_CAPTURE_BYTES)
        st = cj_error(e, BC_RESOURCE_LIMIT, "PV_RECORD_BYTE_LIMIT");
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, raw.data, raw.len, NULL, out, e);
    char digest[65];
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator,
                                 !strcmp(ns, "base") ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE,
                                 yyjson_doc_get_root(out->doc), "record", digest, e);
    if (st == BC_OK && (strcmp(digest, hash) || !is(get(yyjson_doc_get_root(out->doc), "id"), id)))
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_RECORD_HASH_MISMATCH");
    if (st != BC_OK)
        bc_json_free(out);
    bc_string_free(&raw);
    return st;
}
static bool add_pin(yyjson_mut_doc *d, yyjson_mut_val *pins, const char *ns, const char *kind, const char *id,
                    const char *hash) {
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(pins);
    yyjson_mut_val *v;
    while ((v = yyjson_mut_arr_iter_next(&it)))
        if (yyjson_mut_equals_str(yyjson_mut_obj_get(v, "namespace"), ns) &&
            yyjson_mut_equals_str(yyjson_mut_obj_get(v, "definition"), kind) &&
            yyjson_mut_equals_str(yyjson_mut_obj_get(yyjson_mut_obj_get(v, "revision"), "id"), id))
            return yyjson_mut_equals_str(
                yyjson_mut_obj_get(yyjson_mut_obj_get(v, "revision"), "content_hash"), hash);
    if (yyjson_mut_arr_size(pins) >= 512)
        return false;
    yyjson_mut_val *v2 = yyjson_mut_obj(d), *r = yyjson_mut_obj(d);
    return v2 && r && cj_string(d, v2, "namespace", ns) && cj_string(d, v2, "definition", kind) &&
           cj_string(d, r, "id", id) && cj_string(d, r, "content_hash", hash) &&
           yyjson_mut_obj_add_val(d, v2, "revision", r) && yyjson_mut_arr_append(pins, v2);
}
static BcStatus pin_record(BcStore *s, yyjson_mut_doc *d, yyjson_mut_val *pins, const char *ns,
                           const char *kind, yyjson_val *value, BcError *e) {
    char hash[65];
    BcStatus st =
        bc_canonical_digest(s->allocator, !strcmp(ns, "base") ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE,
                            value, "record", hash, e);
    if (st == BC_OK && !add_pin(d, pins, ns, kind, cj_text(value, "id"), hash))
        st = cj_error(e, BC_RESOURCE_LIMIT, "PV_CAPTURE_RECORD_LIMIT");
    return st;
}
/* Source access precedes every read, even capability detection. The materialized
 * grant rows and artifact descriptor remain share-locked for the transaction. */
static BcStatus source(BcStore *s, BcArtifactStore *fs, const char *project, yyjson_val *model,
                       bool *recognized, BcPvSourcePin *pin, BcString *raw, char source_id[37], char sha[65],
                       BcError *e) {
    *recognized = false;
    *raw = (BcString){0};
    *pin = (BcPvSourcePin){0};
    yyjson_val *ref = get(get(model, "source_artifact_ref"), "revision");
    const char *id = cj_text(ref, "id"), *hash = cj_text(ref, "content_hash");
    if (!cj_id(id) || !cj_hash(hash))
        return cj_error(e, BC_INVALID_INPUT, "PV_SOURCE_PIN_INVALID");
    PGresult *r = NULL;
    BcStatus st = sql(s,
                      "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
                      "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND "
                      "active FOR SHARE) SELECT sha256,byte_length::text,media_type FROM carbon.artifacts a "
                      "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4 "
                      "AND(visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE "
                      "g.artifact_id=a.id)) FOR SHARE OF a",
                      6, (const char *[]){s->workspace, project, id, hash, s->issuer, s->subject}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = cj_error(e, BC_INVALID_INPUT, "PV_SOURCE_ACCESS_DENIED");
    bool tagged = bc_operational_model_is_pv(model);
    if (st == BC_OK) {
        *recognized = !strcmp(PQgetvalue(r, 0, 2), BC_PV_SOURCE_MEDIA) || tagged;
        if (*recognized && (!tagged || strcmp(PQgetvalue(r, 0, 2), BC_PV_SOURCE_MEDIA)))
            st = cj_error(e, BC_CAPABILITY_UNAVAILABLE, "PV_MODEL_CAPABILITY_MISMATCH");
        if (st == BC_OK && *recognized) {
            (void)snprintf(source_id, 37, "%s", id);
            (void)snprintf(sha, 65, "%s", hash);
            *pin = (BcPvSourcePin){source_id, sha, strtoull(PQgetvalue(r, 0, 1), NULL, 10)};
            if (!pin->byte_length || pin->byte_length > BC_PV_SOURCE_BYTES)
                st = cj_error(e, BC_RESOURCE_LIMIT, "PV_SOURCE_BYTE_LIMIT");
            if (st == BC_OK && !fs)
                st = cj_error(e, BC_CAPABILITY_UNAVAILABLE, "PV_SOURCE_STORE_REQUIRED");
        }
    }
    PQclear(r);
    if (st == BC_OK && *recognized) {
        BcArtifact a = {.byte_length = pin->byte_length};
        memcpy(a.sha256, sha, 65);
        st = bc_artifact_read(fs, &a, BC_PV_SOURCE_BYTES, raw, e);
    }
    return st;
}
static yyjson_val *embedded_review(yyjson_val *payload, yyjson_val *model) {
    const char *id = cj_text(get(model, "review_ref"), "id");
    yyjson_arr_iter it = yyjson_arr_iter_with(get(payload, "reviews"));
    yyjson_val *v, *found = NULL;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(get(v, "id"), id)) {
            if (found)
                return NULL;
            found = v;
        }
    return found;
}
/* Exact whole-file Evidence, retained original source_text and actual BASE
 * current acceptance. A body or status string cannot stand in for this head. */
static BcStatus evidence(BcStore *s, BcSchemaRegistry *schemas, const char *project, yyjson_val *model,
                         const BcPvSourcePin *pin, BcStringView raw, bool current, yyjson_mut_doc *d,
                         yyjson_mut_val *pins, BcError *e) {
    yyjson_val *refs = get(model, "evidence_refs"), *assumptions = get(model, "use_assumption_refs");
    if (yyjson_arr_size(refs) != 1 || !bc_json_equal(refs, assumptions))
        return cj_error(e, BC_CAPABILITY_UNAVAILABLE, "PV_SOURCE_EVIDENCE_SHAPE_UNSUPPORTED");
    yyjson_val *revision = get(yyjson_arr_get(refs, 0), "revision");
    BcJson doc = {0};
    BcStatus st = exact(s, project, "base", "Evidence", cj_text(revision, "id"),
                        cj_text(revision, "content_hash"), &doc, e);
    yyjson_val *v = yyjson_doc_get_root(doc.doc);
    char digest[65];
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "Evidence", v, e);
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", digest, e);
    BcStringView text = bc_json_string(get(v, "source_text"));
    if (st == BC_OK &&
        (!is(get(v, "content_hash"), digest) || !is(get(v, "workspace_id"), s->workspace) ||
         !is(get(v, "source_document_id"), pin->artifact_id) ||
         !is(get(v, "source_content_hash"), pin->sha256) || !is(get(get(v, "locator"), "kind"), "json") ||
         !is(get(get(v, "locator"), "pointer"), "") || text.len != raw.len ||
         memcmp(text.data, raw.data, raw.len)))
        st = cj_error(e, BC_INVALID_INPUT, "PV_SOURCE_EVIDENCE_MISMATCH");
    if (st == BC_OK && d)
        st = pin_record(s, d, pins, "base", "Evidence", v, e);
    PGresult *r = NULL;
    BcJson review = {0};
    if (st == BC_OK && current)
        st = sql(s,
                 "SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r "
                 "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h."
                 "project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE "
                 "h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND "
                 "h.slot_kind='review.Evidence' AND h.slot_id=$3::uuid AND h.record_kind='ReviewDecision' "
                 "AND octet_length(r.raw_bytes)<=1048576 FOR SHARE OF h",
                 3, (const char *[]){s->workspace, project, cj_text(v, "id")}, &r, e);
    if (st == BC_OK && current && PQntuples(r) != 1)
        st = cj_error(e, BC_CONFLICT, "PV_SOURCE_EVIDENCE_REVIEW_REQUIRED");
    if (st == BC_OK && current)
        st = cj_bytea(s, r, 0, 0, &review, e);
    PQclear(r);
    yyjson_val *rv = yyjson_doc_get_root(review.doc);
    if (st == BC_OK && current)
        st = bc_schema_validate(schemas, "base", "ReviewDecision", rv, e);
    if (st == BC_OK && current &&
        (!is(get(rv, "decision"), "accepted") || !is(get(rv, "subject_type"), "evidence_anchor") ||
         !is(get(rv, "subject_id"), cj_text(v, "id")) || !is(get(rv, "interpreted_value_hash"), digest) ||
         yyjson_arr_size(get(rv, "dependency_hashes")) != 1 ||
         !is(yyjson_arr_get(get(rv, "dependency_hashes"), 0), pin->sha256)))
        st = cj_error(e, BC_CONFLICT, "PV_SOURCE_EVIDENCE_REVIEW_REQUIRED");
    if (st == BC_OK && current && d)
        st = pin_record(s, d, pins, "base", "ReviewDecision", rv, e);
    bc_json_free(&review);
    bc_json_free(&doc);
    return st;
}
static BcStatus model_authority(BcStore *s, BcSchemaRegistry *schemas, const char *project, yyjson_val *model,
                                yyjson_val *review, yyjson_mut_doc *d, yyjson_mut_val *pins, BcError *e) {
    char digest[65];
    BcStatus st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, model, "record", digest, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = sql(s,
                 "SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r "
                 "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h."
                 "project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE "
                 "h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='whole_life' AND "
                 "h.slot_kind='review.OperationalModelRevision' AND h.slot_id=$3::uuid AND "
                 "h.record_kind='InputReviewDecision' AND h.record_id=$4::uuid AND "
                 "octet_length(r.raw_bytes)<=1048576 FOR SHARE OF h",
                 4, (const char *[]){s->workspace, project, cj_text(model, "id"), cj_text(review, "id")}, &r,
                 e);
    BcJson current = {0};
    if (st == BC_OK && PQntuples(r) != 1)
        st = cj_error(e, BC_CONFLICT, "PV_CURRENT_MODEL_REVIEW_REQUIRED");
    if (st == BC_OK)
        st = cj_bytea(s, r, 0, 0, &current, e);
    if (st == BC_OK && !bc_json_equal(yyjson_doc_get_root(current.doc), review))
        st = cj_error(e, BC_CONFLICT, "PV_CURRENT_MODEL_REVIEW_REQUIRED");
    PQclear(r);
    r = NULL;
    bc_json_free(&current);
    /* Ordinary review was authored by the authenticated resource adapter, never
     * a payload member. It binds the exact model value and its original resource.
     * Republishing an unchanged model in a later resource retains that approval. */
    if (st == BC_OK)
        st = sql(s,
                 "SELECT a.raw_bytes FROM carbon.records a JOIN carbon.record_edges edge "
                 "ON(edge.workspace_id,edge.project_id,edge.source_namespace,edge.source_kind,edge.source_id,"
                 "edge.source_hash)=(a.workspace_id,a.project_id,a.namespace,a.kind,a.id,a.content_hash) "
                 "WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.namespace='whole_life' AND "
                 "a.kind='InputAcceptanceReview' AND edge.relation='subject' "
                 "AND(edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash)=('whole_life','"
                 "OperationalModelRevision',$3::uuid,$4) AND "
                 "octet_length(a.raw_bytes)<=1048576 ORDER BY a.id LIMIT 2",
                 4, (const char *[]){s->workspace, project, cj_text(model, "id"), digest}, &r, e);
    BcJson acceptance = {0};
    if (st == BC_OK && PQntuples(r) < 1)
        st = cj_error(e, BC_CONFLICT, "PV_ORDINARY_MODEL_REVIEW_REQUIRED");
    if (st == BC_OK)
        st = cj_bytea(s, r, 0, 0, &acceptance, e);
    PQclear(r);
    yyjson_val *a = yyjson_doc_get_root(acceptance.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life_rt", "InputAcceptanceReview", a, e);
    yyjson_val *subject = get(a, "subject");
    if (st == BC_OK &&
        (!is(get(a, "decision"), "accepted") || !is(get(subject, "namespace"), "whole_life") ||
         !is(get(subject, "definition"), "OperationalModelRevision") ||
         !is(get(get(subject, "revision"), "id"), cj_text(model, "id")) ||
         !is(get(get(subject, "revision"), "content_hash"), digest) ||
         !bc_json_equal(get(a, "interpreted_value_hash"), get(review, "interpreted_value_hash"))))
        st = cj_error(e, BC_CONFLICT, "PV_ORDINARY_MODEL_REVIEW_REQUIRED");
    BcJson origin_resource = {0};
    yyjson_val *origin = get(a, "resource_revision");
    if (st == BC_OK)
        st = exact(s, project, "whole_life", "ExtensionResourceRevision", cj_text(origin, "id"),
                   cj_text(origin, "content_hash"), &origin_resource, e);
    yyjson_val *origin_value = yyjson_doc_get_root(origin_resource.doc);
    bool found = false;
    yyjson_arr_iter models = yyjson_arr_iter_with(get(get(origin_value, "payload"), "models"));
    yyjson_val *member;
    while ((member = yyjson_arr_iter_next(&models)))
        if (bc_json_equal(member, model))
            found = true;
    if (st == BC_OK && !found)
        st = cj_error(e, BC_CONFLICT, "PV_ORDINARY_MODEL_REVIEW_REQUIRED");
    PGresult *dependencies = NULL;
    if (st == BC_OK)
        st = sql(s,
                 "SELECT hash FROM(SELECT target_hash AS hash FROM carbon.record_edges WHERE "
                 "workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='whole_life' AND "
                 "source_kind='OperationalModelRevision' AND source_id=$3::uuid AND source_hash=$4 AND "
                 "relation='reference' UNION SELECT sha256 FROM carbon.whole_life_record_sources WHERE "
                 "workspace_id=$1::uuid AND project_id=$2::uuid AND record_kind='OperationalModelRevision' "
                 "AND record_id=$3::uuid AND record_hash=$4) q ORDER BY hash LIMIT 513",
                 4, (const char *[]){s->workspace, project, cj_text(model, "id"), digest}, &dependencies, e);
    yyjson_val *approved = get(a, "dependency_hashes");
    if (st == BC_OK &&
        (PQntuples(dependencies) > 512 || (size_t)PQntuples(dependencies) != yyjson_arr_size(approved)))
        st = cj_error(e, BC_CONFLICT, "PV_ORDINARY_REVIEW_DEPENDENCY_MISMATCH");
    for (int i = 0; st == BC_OK && i < PQntuples(dependencies); i++) {
        bool matched = false;
        yyjson_arr_iter hashes = yyjson_arr_iter_with(approved);
        yyjson_val *entry;
        while ((entry = yyjson_arr_iter_next(&hashes)))
            if (is(entry, PQgetvalue(dependencies, i, 0)))
                matched = true;
        if (!matched)
            st = cj_error(e, BC_CONFLICT, "PV_ORDINARY_REVIEW_DEPENDENCY_MISMATCH");
    }
    PQclear(dependencies);
    if (st == BC_OK && d)
        st = pin_record(s, d, pins, "whole_life", "InputAcceptanceReview", a, e);
    if (st == BC_OK && d)
        st = pin_record(s, d, pins, "whole_life", "ExtensionResourceRevision", origin_value, e);
    bc_json_free(&origin_resource);
    bc_json_free(&acceptance);
    return st;
}
BcStatus bc_operational_sources_review(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                       const char *project, yyjson_val *payload, atomic_bool *stop,
                                       BcError *e) {
    if (!s || !s->authorized || !schemas || !cj_id(project))
        return cj_error(e, BC_INVALID_INPUT, "PV_STORE_ARGUMENT");
    BcStatus st = BC_OK;
    size_t count = 0, total = 0;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(payload, "models"));
    yyjson_val *model;
    while (st == BC_OK && (model = yyjson_arr_iter_next(&it))) {
        st = stopped(stop, e);
        bool recognized = false;
        BcPvSourcePin pin;
        BcString raw = {0};
        char id[37], hash[65];
        if (st == BC_OK)
            st = source(s, fs, project, model, &recognized, &pin, &raw, id, hash, e);
        if (st == BC_OK && recognized) {
            total += raw.len;
            if (++count > BC_PV_SOURCE_MAX_MODELS || total > BC_PV_SOURCE_TOTAL_BYTES)
                st = cj_error(e, BC_RESOURCE_LIMIT, "PV_SOURCE_MODEL_LIMIT");
            yyjson_val *review = embedded_review(payload, model);
            bool accepting = is(get(model, "review_state"), "accepted");
            BcPvSourceContext c = {.workspace_id = s->workspace,
                                   .project_id = project,
                                   .model = model,
                                   .require_model_binding = accepting,
                                   .model_review = review};
            BcPvSourceLimits limits = bc_pv_source_limits();
            limits.stop = stop;
            BcJson check = {0};
            if (st == BC_OK)
                st = evidence(s, schemas, project, model, &pin, (BcStringView){raw.data, raw.len}, accepting,
                              NULL, NULL, e);
            if (st == BC_OK)
                st = bc_pv_source_check(s->allocator, schemas, (BcStringView){raw.data, raw.len}, &pin, &c,
                                        &limits, &check, e);
            PGresult *stored = NULL;
            if (st == BC_OK && accepting)
                st = sql(s,
                         "SELECT 1 FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                         "AND namespace='whole_life' AND kind='OperationalModelRevision' AND id=$3::uuid",
                         3, (const char *[]){s->workspace, project, cj_text(model, "id")}, &stored, e);
            bool exists = st == BC_OK && accepting && PQntuples(stored) > 0;
            PQclear(stored);
            if (st == BC_OK && exists)
                st = model_authority(s, schemas, project, model, review, NULL, NULL, e);
            bc_json_free(&check);
        }
        bc_string_free(&raw);
    }
    return st;
}
BcStatus bc_operational_sources_check(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                      const char *project, yyjson_val *bundle, atomic_bool *stop, BcJson *out,
                                      BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || !schemas || !cj_id(project) || !out)
        return cj_error(e, BC_INVALID_INPUT, "PV_STORE_ARGUMENT");
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *checks = d ? yyjson_mut_arr(d) : NULL,
                   *sources = d ? yyjson_mut_arr(d) : NULL, *pins = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && checks && sources && pins && yyjson_mut_obj_add_val(d, v, "checks", checks) &&
              yyjson_mut_obj_add_val(d, v, "source_pins", sources) &&
              yyjson_mut_obj_add_val(d, v, "record_pins", pins);
    BcStatus st = ok ? BC_OK : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    size_t count = 0, total = 0, visited = 0;
    yyjson_arr_iter resources = yyjson_arr_iter_with(get(bundle, "resource_revisions"));
    yyjson_val *resource;
    while (st == BC_OK && (resource = yyjson_arr_iter_next(&resources))) {
        yyjson_val *payload = get(resource, "payload");
        yyjson_arr_iter models = yyjson_arr_iter_with(get(payload, "models"));
        yyjson_val *model;
        while (st == BC_OK && (model = yyjson_arr_iter_next(&models))) {
            st = stopped(stop, e);
            if (++visited > 65536)
                st = cj_error(e, BC_RESOURCE_LIMIT, "PV_SOURCE_VISIT_LIMIT");
            bool recognized = false;
            BcPvSourcePin pin;
            BcString raw = {0};
            char id[37], hash[65];
            if (st == BC_OK)
                st = source(s, fs, project, model, &recognized, &pin, &raw, id, hash, e);
            if (st == BC_OK && recognized) {
                total += raw.len;
                if (++count > BC_PV_SOURCE_MAX_MODELS || total > BC_PV_SOURCE_TOTAL_BYTES)
                    st = cj_error(e, BC_RESOURCE_LIMIT, "PV_SOURCE_MODEL_LIMIT");
                yyjson_val *review = embedded_review(payload, model);
                BcJson review_doc = {0};
                if (!review && st == BC_OK) {
                    PGresult *r = NULL;
                    st = sql(
                        s,
                        "SELECT content_hash,raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND "
                        "project_id=$2::uuid AND namespace='whole_life' AND kind='InputReviewDecision' AND "
                        "id=$3::uuid AND octet_length(raw_bytes)<=1048576",
                        3, (const char *[]){s->workspace, project, cj_text(get(model, "review_ref"), "id")},
                        &r, e);
                    if (st == BC_OK && PQntuples(r) != 1)
                        st = cj_error(e, BC_INVALID_INPUT, "PV_EMBEDDED_REVIEW_UNRESOLVED");
                    if (st == BC_OK)
                        st = cj_bytea(s, r, 0, 1, &review_doc, e);
                    PQclear(r);
                    review = yyjson_doc_get_root(review_doc.doc);
                }
                BcPvSourceContext c = {.workspace_id = s->workspace,
                                       .project_id = project,
                                       .model = model,
                                       .policy = get(bundle, "policy"),
                                       .resource_revision = resource,
                                       .bundle = bundle,
                                       .require_model_binding = true,
                                       .model_review = review};
                BcPvSourceLimits limits = bc_pv_source_limits();
                limits.stop = stop;
                BcJson check = {0};
                if (st == BC_OK)
                    st = evidence(s, schemas, project, model, &pin, (BcStringView){raw.data, raw.len}, true,
                                  d, pins, e);
                if (st == BC_OK)
                    st = bc_pv_source_check(s->allocator, schemas, (BcStringView){raw.data, raw.len}, &pin,
                                            &c, &limits, &check, e);
                if (st == BC_OK)
                    st = model_authority(s, schemas, project, model, review, d, pins, e);
                const char *kind[] = {"OperationalModelRevision", "ExtensionResourceRevision",
                                      "ExtensionPolicy", "InputReviewDecision"};
                yyjson_val *records[] = {model, resource, get(bundle, "policy"), review};
                for (size_t i = 0; st == BC_OK && i < 4; i++)
                    st = pin_record(s, d, pins, "whole_life", kind[i], records[i], e);
                yyjson_val *row = yyjson_doc_get_root(check.doc);
                if (st == BC_OK && (!yyjson_mut_arr_append(checks, yyjson_val_mut_copy(d, row))))
                    st = cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
                bool found = false;
                yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(sources);
                yyjson_mut_val *src;
                while ((src = yyjson_mut_arr_iter_next(&it)))
                    if (yyjson_mut_equals_str(yyjson_mut_obj_get(src, "artifact_id"), pin.artifact_id))
                        found = true;
                if (st == BC_OK && !found &&
                    !yyjson_mut_arr_append(sources, yyjson_val_mut_copy(d, get(row, "source"))))
                    st = cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
                bc_json_free(&check);
                bc_json_free(&review_doc);
            }
            bc_string_free(&raw);
        }
    }
    if (st == BC_OK)
        st = cj_freeze(s->allocator, d, v, PV_CAPTURE_BYTES, out, e);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus executable_hash(atomic_bool *stop, char out[65], BcError *e) {
    int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    struct stat sb;
    if (fd < 0 || fstat(fd, &sb) || !S_ISREG(sb.st_mode) || sb.st_size <= 0 || sb.st_size > 67108864) {
        if (fd >= 0)
            (void)close(fd);
        return cj_error(e, BC_STORAGE_FAILURE, "PV_BUILD_IDENTITY_UNAVAILABLE");
    }
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    BcStatus st = ctx && EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1
                      ? BC_OK
                      : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    unsigned char buffer[65536], digest[32];
    uint64_t total = 0;
    unsigned length = 0;
    while (st == BC_OK) {
        st = stopped(stop, e);
        if (st != BC_OK)
            break;
        ssize_t n = read(fd, buffer, sizeof(buffer));
        if (n < 0) {
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_BUILD_IDENTITY_UNAVAILABLE");
            break;
        }
        if (!n)
            break;
        total += (uint64_t)n;
        if (total > 67108864 || EVP_DigestUpdate(ctx, buffer, (size_t)n) != 1)
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_BUILD_IDENTITY_UNAVAILABLE");
    }
    if (st == BC_OK &&
        (total != (uint64_t)sb.st_size || EVP_DigestFinal_ex(ctx, digest, &length) != 1 || length != 32))
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_BUILD_IDENTITY_UNAVAILABLE");
    if (st == BC_OK) {
        static const char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < 32; i++) {
            out[2 * i] = hex[digest[i] >> 4];
            out[2 * i + 1] = hex[digest[i] & 15];
        }
        out[64] = 0;
    }
    EVP_MD_CTX_free(ctx);
    (void)close(fd);
    return st;
}
BcStatus bc_operational_sources_publish(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                        const char *project, yyjson_val *bundle, yyjson_val *snapshot,
                                        const BcRecordRef *index, atomic_bool *stop, BcError *e) {
    BcJson checked = {0}, capture = {0};
    BcStatus st = bc_operational_sources_check(s, schemas, fs, project, bundle, stop, &checked, e);
    yyjson_val *context = yyjson_doc_get_root(checked.doc);
    if (st != BC_OK || !yyjson_arr_size(get(context, "checks"))) {
        bc_json_free(&checked);
        return st;
    }
    char binary[65];
    if (st == BC_OK)
        st = executable_hash(stop, binary, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *input = d ? yyjson_mut_obj(d) : NULL,
                   *scenario = d ? yyjson_mut_obj(d) : NULL;
    yyjson_val *sr = get(bundle, "scenario_revision");
    bool ok =
        v && input && scenario && cj_copy(d, v, "id", get(snapshot, "id")) &&
        cj_string(d, v, "workspace_id", s->workspace) && cj_string(d, v, "project_id", project) &&
        cj_copy(d, v, "created_at", get(snapshot, "created_at")) &&
        cj_copy(d, v, "created_by", get(snapshot, "created_by")) &&
        cj_string(d, v, "contract_version", "0.1.0") && cj_copy(d, v, "snapshot_id", get(snapshot, "id")) &&
        cj_copy(d, v, "result_hash", get(snapshot, "result_hash")) &&
        cj_copy(d, input, "id", get(bundle, "id")) &&
        cj_copy(d, input, "input_hash", get(bundle, "input_hash")) &&
        yyjson_mut_obj_add_val(d, v, "input_bundle", input) && cj_copy(d, scenario, "id", get(sr, "id")) &&
        cj_copy(d, scenario, "content_hash", get(sr, "content_hash")) &&
        yyjson_mut_obj_add_val(d, v, "scenario_revision", scenario) &&
        cj_string(d, v, "guard_id", "pv-source-balance") && cj_string(d, v, "guard_revision", "0.1.0") &&
        cj_string(d, v, "guard_binary_sha256", binary) &&
        cj_string(d, v, "source_schema_sha256", BC_PV_SOURCE_SCHEMA_SHA256) &&
        cj_copy(d, v, "checks", get(context, "checks")) &&
        cj_copy(d, v, "source_pins", get(context, "source_pins")) &&
        cj_copy(d, v, "record_pins", get(context, "record_pins")) &&
        yyjson_mut_obj_add_true(d, v, "immutable") && yyjson_mut_obj_add_false(d, v, "normative");
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? cj_seal(s->allocator, d, "content_hash", "record", &capture, e)
                : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_val *cv = yyjson_doc_get_root(capture.doc);
    if (st == BC_OK)
        st = bc_operational_capture_validate(s->allocator, schemas, cv, e);
    BcString raw = {0};
    if (st == BC_OK)
        st = cj_bytes(s->allocator, cv, PV_CAPTURE_BYTES, &raw, e);
    BcRecordRef cr = {"base", "OperationalEnergySnapshotCapture", cj_text(cv, "id"),
                      cj_text(cv, "content_hash"), "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &cr, (BcStringView){raw.data, raw.len}, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, index, "operational_energy_source_capture", &cr, e);
    yyjson_arr_iter it = yyjson_arr_iter_with(get(cv, "record_pins"));
    yyjson_val *pin;
    while (st == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        yyjson_val *revision = get(pin, "revision");
        BcRecordRef target = {cj_text(pin, "namespace"), cj_text(pin, "definition"), cj_text(revision, "id"),
                              cj_text(revision, "content_hash"), "record"};
        st = bc_store_link(s, project, &cr, "source_model_custody", &target, e);
    }
    bc_string_free(&raw);
    yyjson_mut_doc_free(d);
    bc_json_free(&capture);
    bc_json_free(&checked);
    return st;
}
static yyjson_val *record_find(yyjson_val *pins, const char *kind, const char *id) {
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(get(v, "definition"), kind) && is(get(get(v, "revision"), "id"), id))
            return v;
    return NULL;
}
static BcStatus captured_record(BcStore *s, const char *project, yyjson_val *pins, const char *kind,
                                yyjson_val *revision, BcJson *out, BcError *e) {
    yyjson_val *pin = record_find(pins, kind, cj_text(revision, "id"));
    if (!pin || !bc_json_equal(get(pin, "revision"), revision))
        return cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_RECORD_PIN_MISSING");
    return exact(s, project, cj_text(pin, "namespace"), kind, cj_text(revision, "id"),
                 cj_text(revision, "content_hash"), out, e);
}
BcStatus bc_operational_sources_snapshot(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                         const char *id, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || !schemas || !fs || !out)
        return cj_error(e, BC_INVALID_INPUT, "PV_STORE_ARGUMENT");
    PGresult *snapshot = NULL, *r = NULL;
    char project[37];
    BcStatus st = cj_snapshot_row(s, id, &snapshot, project, e);
    bool ext = st == BC_OK && !strcmp(PQgetvalue(snapshot, 0, 8), "whole_life_inputs_0_3");
    BcJson capture = {0};
    if (st == BC_OK && ext)
        st = sql(s,
                 "SELECT c.raw_bytes,c.content_hash FROM carbon.record_edges edge JOIN carbon.records c "
                 "ON(c.workspace_id,c.project_id,c.namespace,c.kind,c.id,c.content_hash)=(edge.workspace_id,"
                 "edge.project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) "
                 "JOIN carbon.calculation_snapshots snap "
                 "ON(snap.workspace_id,snap.project_id,snap.snapshot_id,snap.index_hash)=(edge.workspace_id,"
                 "edge.project_id,edge.source_id,edge.source_hash) WHERE edge.workspace_id=$1::uuid AND "
                 "edge.project_id=$2::uuid AND edge.source_namespace='whole_life' AND "
                 "edge.source_kind='ExtendedCalculationSnapshotIndex' AND edge.source_id=$3::uuid AND "
                 "edge.relation='operational_energy_source_capture' AND edge.target_namespace='base' "
                 "AND edge.target_kind='OperationalEnergySnapshotCapture' AND "
                 "octet_length(c.raw_bytes)<=8388608 LIMIT 2",
                 3, (const char *[]){s->workspace, project, id}, &r, e);
    int count = st == BC_OK && ext ? PQntuples(r) : 0;
    if (st == BC_OK && count > 1)
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_AMBIGUOUS");
    if (st == BC_OK && count == 1)
        st = cj_bytea(s, r, 0, 0, &capture, e);
    if (st == BC_OK && count == 1 &&
        !is(get(yyjson_doc_get_root(capture.doc), "content_hash"), PQgetvalue(r, 0, 1)))
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_STORED_HASH_MISMATCH");
    PQclear(r);
    r = NULL;
    if (st == BC_OK && ext && !count) {
        st =
            sql(s,
                "SELECT EXISTS(SELECT 1 FROM carbon.calculation_job_reviews x JOIN carbon.records m "
                "ON(m.workspace_id,m.project_id,m.namespace,m.kind,m.id)=(x.workspace_id,x.project_id,'"
                "whole_life','OperationalModelRevision',x.subject_id) LEFT JOIN carbon.artifacts a "
                "ON(a.workspace_id,a.project_id,a.id)=(m.workspace_id,m.project_id,(convert_from(m.canonical_"
                "bytes,'UTF8')::jsonb->'source_"
                "artifact_ref'->'revision'->>'id')::uuid) WHERE x.workspace_id=$1::uuid AND "
                "x.project_id=$2::uuid AND x.job_id=$3::uuid AND x.subject_kind='OperationalModelRevision' "
                "AND (convert_from(m.canonical_bytes,'UTF8')::jsonb->'tool'->>'name'=$4 OR a.media_type=$5))",
                5,
                (const char *[]){s->workspace, project, PQgetvalue(snapshot, 0, 1), BC_PV_SOURCE_TOOL,
                                 BC_PV_SOURCE_MEDIA},
                &r, e);
        if (st == BC_OK && !strcmp(PQgetvalue(r, 0, 0), "t"))
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_REQUIRED");
        PQclear(r);
        r = NULL;
        /* A sparse/corrupt review index cannot make a registered capability
         * disappear. Only a verified complete immutable input is decisive. */
        if (st == BC_OK)
            st = sql(s,
                     "SELECT input_sha256,input_length::text,input_hash FROM carbon.calculation_job_inputs "
                     "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND job_id=$3::uuid",
                     3, (const char *[]){s->workspace, project, PQgetvalue(snapshot, 0, 1)}, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_INPUT_MISSING");
        BcArtifact input_artifact = {0};
        if (st == BC_OK) {
            (void)snprintf(input_artifact.sha256, sizeof(input_artifact.sha256), "%s", PQgetvalue(r, 0, 0));
            input_artifact.byte_length = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
            if (!input_artifact.byte_length || input_artifact.byte_length > BC_CALCULATION_JOB_ARTIFACT_BYTES)
                st = cj_error(e, BC_RESOURCE_LIMIT, "PV_CAPTURE_INPUT_BYTE_LIMIT");
        }
        BcString original = {0};
        BcJson input = {0};
        if (st == BC_OK)
            st = bc_artifact_read(fs, &input_artifact, BC_CALCULATION_JOB_ARTIFACT_BYTES, &original, e);
        if (st == BC_OK)
            st = bc_calculation_private_parse(s->allocator, original.data, original.len, &input, e);
        yyjson_val *input_value = yyjson_doc_get_root(input.doc);
        bool required = false;
        if (st == BC_OK && (!is(get(input_value, "workspace_id"), s->workspace) ||
                            !is(get(input_value, "project_id"), project) ||
                            !is(get(input_value, "input_hash"), PQgetvalue(r, 0, 2))))
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_INPUT_SCOPE_MISMATCH");
        if (st == BC_OK)
            st = bc_operational_sources_capture_required(s->connection, s->allocator, input_value, &required,
                                                         e);
        if (st == BC_OK && required)
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_REQUIRED");
        bc_json_free(&input);
        bc_string_free(&original);
        PQclear(r);
        r = NULL;
    }
    yyjson_val *cv = yyjson_doc_get_root(capture.doc);
    if (st == BC_OK && count)
        st = bc_operational_capture_validate(s->allocator, schemas, cv, e);
    if (st == BC_OK && count &&
        (!is(get(cv, "workspace_id"), s->workspace) || !is(get(cv, "project_id"), project) ||
         !is(get(cv, "id"), id) || !is(get(cv, "snapshot_id"), id) ||
         !is(get(cv, "result_hash"), PQgetvalue(snapshot, 0, 4))))
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_SNAPSHOT_MISMATCH");
    if (st == BC_OK && count)
        st = sql(s,
                 "SELECT 1 FROM carbon.calculation_job_inputs j JOIN carbon.whole_life_inputs i "
                 "ON(i.workspace_id,i.project_id,i.input_hash,i.scenario_revision_id,i.scenario_hash)=(j."
                 "workspace_id,j.project_id,j.input_hash,j.scenario_revision_id,j.scenario_hash) WHERE "
                 "j.workspace_id=$1::uuid AND j.project_id=$2::uuid AND j.job_id=$3::uuid AND i.id=$4::uuid "
                 "AND i.input_hash=$5 AND j.scenario_revision_id=$6::uuid AND j.scenario_hash=$7",
                 7,
                 (const char *[]){s->workspace, project, PQgetvalue(snapshot, 0, 1),
                                  cj_text(get(cv, "input_bundle"), "id"),
                                  cj_text(get(cv, "input_bundle"), "input_hash"),
                                  cj_text(get(cv, "scenario_revision"), "id"),
                                  cj_text(get(cv, "scenario_revision"), "content_hash")},
                 &r, e);
    if (st == BC_OK && count && PQntuples(r) != 1)
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_INPUT_MISMATCH");
    PQclear(r);
    r = NULL;
    yyjson_val *pins = get(cv, "record_pins");
    yyjson_arr_iter checks = yyjson_arr_iter_with(get(cv, "checks"));
    yyjson_val *check;
    while (st == BC_OK && (check = yyjson_arr_iter_next(&checks))) {
        BcJson model = {0}, policy = {0}, resource = {0}, review = {0}, checked = {0};
        st = captured_record(s, project, pins, "OperationalModelRevision", get(check, "model_revision"),
                             &model, e);
        if (st == BC_OK)
            st = captured_record(s, project, pins, "ExtensionPolicy", get(check, "policy_revision"), &policy,
                                 e);
        if (st == BC_OK)
            st = captured_record(s, project, pins, "ExtensionResourceRevision",
                                 get(check, "resource_revision"), &resource, e);
        yyjson_val *mv = yyjson_doc_get_root(model.doc),
                   *rp = record_find(pins, "InputReviewDecision", cj_text(get(mv, "review_ref"), "id"));
        if (st == BC_OK && !rp)
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_RECORD_PIN_MISSING");
        if (st == BC_OK)
            st = exact(s, project, "whole_life", "InputReviewDecision", cj_text(get(rp, "revision"), "id"),
                       cj_text(get(rp, "revision"), "content_hash"), &review, e);
        bool recognized = false;
        BcPvSourcePin pin;
        BcString raw = {0};
        char source_id[37], hash[65];
        if (st == BC_OK)
            st = source(s, fs, project, mv, &recognized, &pin, &raw, source_id, hash, e);
        if (st == BC_OK && !recognized)
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_CAPABILITY_MISMATCH");
        if (st == BC_OK)
            st = evidence(s, schemas, project, mv, &pin, (BcStringView){raw.data, raw.len}, false, NULL, NULL,
                          e);
        yyjson_mut_doc *d = cj_doc(s->allocator);
        yyjson_mut_val *b = d ? yyjson_mut_obj(d) : NULL, *rr = d ? yyjson_mut_arr(d) : NULL;
        bool ok = b && rr &&
                  yyjson_mut_arr_append(rr, yyjson_val_mut_copy(d, yyjson_doc_get_root(resource.doc))) &&
                  yyjson_mut_obj_add_val(d, b, "resource_revisions", rr);
        BcJson small = {0};
        if (st == BC_OK)
            st = ok ? cj_freeze(s->allocator, d, b, PV_CAPTURE_BYTES, &small, e)
                    : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        BcPvSourceContext c = {.workspace_id = s->workspace,
                               .project_id = project,
                               .model = mv,
                               .policy = yyjson_doc_get_root(policy.doc),
                               .resource_revision = yyjson_doc_get_root(resource.doc),
                               .bundle = yyjson_doc_get_root(small.doc),
                               .require_model_binding = true,
                               .model_review = yyjson_doc_get_root(review.doc)};
        if (st == BC_OK)
            st = bc_pv_source_check(s->allocator, schemas, (BcStringView){raw.data, raw.len}, &pin, &c, NULL,
                                    &checked, e);
        if (st == BC_OK && !bc_json_equal(yyjson_doc_get_root(checked.doc), check))
            st = cj_error(e, BC_STORAGE_FAILURE, "PV_CAPTURE_RECHECK_MISMATCH");
        bc_string_free(&raw);
        bc_json_free(&small);
        yyjson_mut_doc_free(d);
        bc_json_free(&checked);
        bc_json_free(&review);
        bc_json_free(&resource);
        bc_json_free(&policy);
        bc_json_free(&model);
    }
    /* Every captured record remains exact and linked, including both actual
     * historical approvals. No replacement/current record is substituted. */
    yyjson_arr_iter pi = yyjson_arr_iter_with(pins);
    yyjson_val *pin;
    while (st == BC_OK && (pin = yyjson_arr_iter_next(&pi))) {
        BcJson rec = {0};
        yyjson_val *rev = get(pin, "revision");
        st = exact(s, project, cj_text(pin, "namespace"), cj_text(pin, "definition"), cj_text(rev, "id"),
                   cj_text(rev, "content_hash"), &rec, e);
        bc_json_free(&rec);
    }
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && cj_string(d, v, "snapshot_id", id) &&
              cj_string(d, v, "result_hash", st == BC_OK ? PQgetvalue(snapshot, 0, 4) : "") &&
              yyjson_mut_obj_add_val(d, v, "capture", cv ? yyjson_val_mut_copy(d, cv) : yyjson_mut_null(d));
    if (st == BC_OK)
        st = ok ? cj_freeze(s->allocator, d, v, PV_CAPTURE_BYTES, out, e)
                : cj_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "energy_rt", "SourceChecksView", yyjson_doc_get_root(out->doc), e);
    if (st != BC_OK)
        bc_json_free(out);
    yyjson_mut_doc_free(d);
    bc_json_free(&capture);
    PQclear(snapshot);
    return st;
}
