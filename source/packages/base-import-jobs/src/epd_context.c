#include "epd_context.h"
#include "internal.h"
#include "structured_epd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define EPD_CONTEXT_BYTES (2u * 1024u * 1024u)
#define EPD_CLOSURE_BYTES (16u * 1024u * 1024u)
#define EPD_EVIDENCE_LIMIT 64u

static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static uint64_t uint_value(yyjson_val *v) {
    if (yyjson_is_uint(v))
        return yyjson_get_uint(v);
    BcStringView raw = bc_json_number(v);
    if (!yyjson_is_raw(v) || !raw.len || raw.len > 10)
        return UINT64_MAX;
    uint64_t value = 0;
    for (size_t i = 0; i < raw.len; i++) {
        if (raw.data[i] < '0' || raw.data[i] > '9')
            return UINT64_MAX;
        value = value * 10u + (uint64_t)(raw.data[i] - '0');
    }
    return value;
}
static bool same_pin(yyjson_val *a, yyjson_val *b) {
    if (yyjson_is_null(a) || !a)
        return yyjson_is_null(b) || !b;
    return b && !strcmp(bi_text(a, "id"), bi_text(b, "id")) &&
           !strcmp(bi_text(a, "content_hash"), bi_text(b, "content_hash"));
}
static bool has(yyjson_val *array, const char *text) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (yyjson_is_str(v) && !strcmp(yyjson_get_str(v), text))
            return true;
    return false;
}
static yyjson_mut_val *pin(yyjson_mut_doc *d, const char *id, const char *hash) {
    yyjson_mut_val *v = yyjson_mut_obj(d);
    return v && bi_string(d, v, "id", id) && bi_string(d, v, "content_hash", hash) ? v : NULL;
}
static BcStatus role(BcStore *s, BcRole required, BcError *e) {
    if (!s || !s->authorized || !s->in_transaction)
        return bi_error(e, BC_INVALID_INPUT, "EPD_AUTHORIZATION_REQUIRED");
    BcRole previous = s->role;
    BcStatus st = bc_store_require_role(s, required, e);
    if (st == BC_OK && required == BC_ROLE_READ)
        s->role = previous;
    return st;
}
static BcStatus validate_record(BcStore *s, BcSchemaRegistry *schemas, const char *family, const char *kind,
                                yyjson_val *v, const char *expected, BcError *e) {
    BcStatus st = bc_schema_validate(schemas, family, kind, v, e);
    char hash[65];
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
    /* Frozen ReviewDecision has an external ledger hash and no content_hash
     * member. Its pin must be checked against that exact immutable ledger row. */
    bool external_seal = !strcmp(kind, "ReviewDecision");
    if (st == BC_OK &&
        ((!external_seal && strcmp(hash, bi_text(v, "content_hash"))) || (external_seal && !expected) ||
         (expected && strcmp(hash, expected)) || strcmp(s->workspace, bi_text(v, "workspace_id")))) {
        char message[160];
        (void)snprintf(message, sizeof(message), "Stored %s failed exact hash or workspace validation.",
                       kind);
        st = bc_error(e, BC_STORAGE_FAILURE, "EPD_RECORD_INTEGRITY", kind, message);
    }
    return st;
}
static BcStatus exact(BcStore *s, BcSchemaRegistry *schemas, const char *project, const char *family,
                      const char *kind, yyjson_val *ref, BcJson *out, BcError *e) {
    if (!bi_id(bi_text(ref, "id")) || !bi_hash(bi_text(ref, "content_hash")))
        return bi_error(e, BC_INVALID_INPUT, "EPD_REFERENCE_INVALID");
    PGresult *r = NULL;
    BcStatus st = bi_sql(
        s,
        "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND octet_length(raw_bytes)<=2097152",
        6,
        (const char *[]){s->workspace, project, !strcmp(family, "epd_rt") ? "epd_rt" : "base", kind,
                         bi_text(ref, "id"), bi_text(ref, "content_hash")},
        NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bi_error(e, BC_INVALID_INPUT, "EPD_REFERENCE_NOT_FOUND");
    if (st == BC_OK)
        st = bi_bytea(s, r, 0, 0, out, e);
    if (st == BC_OK)
        st = validate_record(s, schemas, family, kind, yyjson_doc_get_root(out->doc),
                             bi_text(ref, "content_hash"), e);
    PQclear(r);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static BcStatus project(BcStore *s, const char *id, BcJson *out, BcError *e) {
    if (!bi_id(id))
        return bi_error(e, BC_INVALID_INPUT, "EPD_PROJECT_INVALID");
    BcStatus st = bi_project(s, id, out, e);
    if (st == BC_OK && (strcmp(bi_text(yyjson_doc_get_root(out->doc), "project_id"), id) ||
                        strcmp(bi_text(yyjson_doc_get_root(out->doc), "status"), "active")))
        st = bi_error(e, BC_CONFLICT, "EPD_PROJECT_UNAVAILABLE");
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bi_sql(s,
                    "SELECT 1 FROM carbon.projects WHERE workspace_id=$1::uuid AND id=$2::uuid AND NOT "
                    "archived FOR SHARE",
                    2, (const char *[]){s->workspace, id}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bi_error(e, BC_CONFLICT, "EPD_PROJECT_UNAVAILABLE");
    PQclear(r);
    return st;
}
static BcStatus profile(BcStore *s, BcSchemaRegistry *schemas, const char *project_id, yyjson_val *ref,
                        bool current, BcJson *out, BcError *e) {
    if (!bi_id(bi_text(ref, "id")) || !bi_hash(bi_text(ref, "content_hash")))
        return bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_REFERENCE_INVALID");
    BcJson p = {0};
    BcStatus st = project(s, project_id, &p, e);
    if (st == BC_OK && current &&
        strcmp(bi_text(yyjson_doc_get_root(p.doc), "methodology_profile_revision_id"), bi_text(ref, "id")))
        st = bi_error(e, BC_CONFLICT, "EPD_PROFILE_CHANGED");
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bi_sql(s,
                    "SELECT raw_bytes FROM carbon.library_records WHERE workspace_id=$1::uuid AND "
                    "namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid AND "
                    "content_hash=$3 AND octet_length(raw_bytes)<=2097152 FOR SHARE",
                    3, (const char *[]){s->workspace, bi_text(ref, "id"), bi_text(ref, "content_hash")}, NULL,
                    NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_NOT_AVAILABLE");
    if (st == BC_OK)
        st = bi_bytea(s, r, 0, 0, out, e);
    if (st == BC_OK)
        st = validate_record(s, schemas, "base", "MethodologyProfileRevision", yyjson_doc_get_root(out->doc),
                             bi_text(ref, "content_hash"), e);
    PQclear(r);
    bc_json_free(&p);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
/* Grant rows and artifact metadata are shared-locked through publication. */
static BcStatus artifact(BcStore *s, BcArtifactStore *fs, const char *project_id, const char *id,
                         const char *hash, yyjson_val *source, yyjson_mut_doc *d, yyjson_mut_val *artifacts,
                         BcError *e) {
    if (!fs || !bi_id(id) || !bi_hash(hash))
        return bi_error(e, BC_INVALID_INPUT, "EPD_ARTIFACT_ARGUMENT");
    PGresult *r = NULL;
    BcStatus st = bi_sql(
        s,
        "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND artifact_id=$3::uuid AND actor_iss=$5 AND "
        "actor_sub=$6 AND active FOR SHARE) SELECT "
        "a.sha256,a.byte_length::text,a.media_type,a.redistribution FROM carbon.artifacts a WHERE "
        "a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 AND "
        "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants)) FOR SHARE OF a",
        6, (const char *[]){s->workspace, project_id, id, hash, s->issuer, s->subject}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bi_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    BcArtifact a = {0};
    if (st == BC_OK) {
        a.byte_length = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
        (void)snprintf(a.sha256, sizeof(a.sha256), "%s", PQgetvalue(r, 0, 0));
        if (a.byte_length > BC_BASE_IMPORT_SOURCE_BYTES ||
            (source && (a.byte_length != (uint64_t)uint_value(get(source, "byte_length")) ||
                        strcmp(PQgetvalue(r, 0, 2), bi_text(source, "media_type")))))
            st = bi_error(e, BC_INVALID_INPUT, "EPD_SOURCE_DESCRIPTOR_MISMATCH");
    }
    int fd = -1;
    if (st == BC_OK)
        st = bc_artifact_open_verified(fs, &a, &fd, e);
    if (fd >= 0)
        (void)close(fd);
    if (st == BC_OK && d && artifacts) {
        bool seen = false;
        for (size_t i = 0; i < yyjson_mut_arr_size(artifacts); i++)
            if (!strcmp(
                    yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(artifacts, i), "artifact_id")),
                    id))
                seen = true;
        if (!seen) {
            yyjson_mut_val *v = yyjson_mut_obj(d);
            bool ok = v && bi_string(d, v, "artifact_id", id) && bi_string(d, v, "content_hash", hash) &&
                      yyjson_mut_obj_add_uint(d, v, "byte_length", a.byte_length) &&
                      bi_string(d, v, "media_type", PQgetvalue(r, 0, 2)) &&
                      bi_string(d, v, "redistribution", PQgetvalue(r, 0, 3)) &&
                      yyjson_mut_arr_append(artifacts, v);
            if (!ok)
                st = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        }
    }
    PQclear(r);
    return st;
}
static BcStatus evidence_review(BcStore *s, BcSchemaRegistry *schemas, const char *project_id,
                                yyjson_val *evidence, BcJson *out, BcError *e) {
    const char *id = bi_text(evidence, "id"), *hash = bi_text(evidence, "content_hash");
    PGresult *r = NULL;
    BcStatus st =
        bi_sql(s,
               "SELECT r.raw_bytes,r.content_hash FROM carbon.heads h JOIN carbon.records r "
               "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h."
               "project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE "
               "h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND "
               "h.slot_kind='review.Evidence' AND h.slot_id=$3::uuid AND h.record_kind='ReviewDecision' AND "
               "octet_length(r.raw_bytes)<=2097152 AND EXISTS(SELECT 1 FROM carbon.record_edges edge "
               "WHERE(edge.workspace_id,edge.project_id,edge.source_namespace,edge.source_kind,edge.source_"
               "id,edge.source_hash)=(h.workspace_id,h.project_id,'base','ReviewDecision',h.record_id,h."
               "content_hash) AND edge.relation='subject' "
               "AND(edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash)=('base','"
               "Evidence',$3::uuid,$4)) FOR SHARE OF h",
               4, (const char *[]){s->workspace, project_id, id, hash}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bi_error(e, BC_CONFLICT, "EPD_EVIDENCE_REVIEW_REQUIRED");
    if (st == BC_OK)
        st = bi_bytea(s, r, 0, 0, out, e);
    yyjson_val *v = yyjson_doc_get_root(out->doc);
    if (st == BC_OK)
        st = validate_record(s, schemas, "base", "ReviewDecision", v, PQgetvalue(r, 0, 1), e);
    if (st == BC_OK &&
        (strcmp(bi_text(v, "decision"), "accepted") ||
         strcmp(bi_text(v, "subject_type"), "evidence_anchor") ||
         strcmp(bi_text(v, "approval_scope"), "evidence_anchor") || strcmp(bi_text(v, "subject_id"), id) ||
         strcmp(bi_text(v, "subject_content_hash"), hash) ||
         strcmp(bi_text(get(v, "subject_revision"), "id"), id) ||
         strcmp(bi_text(get(v, "subject_revision"), "content_hash"), hash) ||
         strcmp(bi_text(v, "interpreted_value_hash"), hash) ||
         !has(get(v, "dependency_hashes"), bi_text(evidence, "source_content_hash")) ||
         !has(get(v, "evidence_ids"), id)))
        st = bi_error(e, BC_CONFLICT, "EPD_EVIDENCE_REVIEW_REQUIRED");
    if (st == BC_OK) {
        yyjson_mut_doc *d = bi_doc(s->allocator);
        yyjson_mut_val *ref = d ? pin(d, bi_text(v, "id"), PQgetvalue(r, 0, 1)) : NULL;
        bc_json_free(out);
        st = ref ? bi_freeze(s->allocator, d, ref, 1024, out, e)
                 : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
    }
    PQclear(r);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static bool evidence_ref_has(yyjson_val *refs, const char *id) {
    yyjson_arr_iter it = yyjson_arr_iter_with(refs);
    yyjson_val *v;
    size_t count = 0;
    while ((v = yyjson_arr_iter_next(&it)))
        if (!strcmp(bi_text(v, "id"), id))
            count++;
    return count == 1;
}
static BcStatus catalog_refs(yyjson_val *v, yyjson_val *refs, size_t depth, BcError *e) {
    if (depth > 64)
        return bi_error(e, BC_RESOURCE_LIMIT, "EPD_CATALOG_DEPTH_LIMIT");
    if (yyjson_is_obj(v)) {
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *k;
        while ((k = yyjson_obj_iter_next(&it))) {
            yyjson_val *value = yyjson_obj_iter_get_val(k);
            if (yyjson_equals_str(k, "evidence_ids")) {
                yyjson_arr_iter ei = yyjson_arr_iter_with(value);
                yyjson_val *ev;
                while ((ev = yyjson_arr_iter_next(&ei)))
                    if (!yyjson_is_str(ev) || !evidence_ref_has(refs, yyjson_get_str(ev)))
                        return bi_error(e, BC_INVALID_INPUT, "EPD_CATALOG_EVIDENCE_UNRESOLVED");
            }
            BcStatus st = catalog_refs(value, refs, depth + 1, e);
            if (st != BC_OK)
                return st;
        }
    } else if (yyjson_is_arr(v)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *x;
        while ((x = yyjson_arr_iter_next(&it))) {
            BcStatus st = catalog_refs(x, refs, depth + 1, e);
            if (st != BC_OK)
                return st;
        }
    }
    return BC_OK;
}
/* Output closure includes all exact catalog Evidence and approved source descriptors.
 * Current review pins are aligned with the unique explicit evidence_refs array. */
static BcStatus closure(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *project_id,
                        yyjson_val *context, bool reviews, BcJson *out, BcError *e) {
    yyjson_val *refs = get(context, "evidence_refs"), *expected = get(context, "evidence_review_refs"),
               *source = get(context, "source");
    size_t count = yyjson_arr_size(refs);
    if (!count || count > EPD_EVIDENCE_LIMIT || (expected && yyjson_arr_size(expected) != count))
        return bi_error(e, BC_INVALID_INPUT, "EPD_EVIDENCE_REFERENCE_INVALID");
    BcStatus st = catalog_refs(get(context, "product"), refs, 0, e);
    if (st == BC_OK)
        st = catalog_refs(get(context, "declaration"), refs, 0, e);
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *ev = d ? yyjson_mut_arr(d) : NULL,
                   *a = d ? yyjson_mut_arr(d) : NULL, *rr = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && ev && a && rr && yyjson_mut_obj_add_val(d, root, "evidence", ev) &&
              yyjson_mut_obj_add_val(d, root, "artifacts", a) &&
              yyjson_mut_obj_add_val(d, root, "review_refs", rr);
    if (st == BC_OK && !ok)
        st = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = artifact(s, fs, project_id, bi_text(source, "artifact_id"), bi_text(source, "content_hash"),
                      source, d, a, e);
    bool source_anchor = false;
    for (size_t i = 0; st == BC_OK && i < count; i++) {
        yyjson_val *ref = yyjson_arr_get(refs, i);
        BcJson value = {0}, review = {0};
        if (!evidence_ref_has(refs, bi_text(ref, "id")))
            st = bi_error(e, BC_INVALID_INPUT, "EPD_EVIDENCE_REFERENCE_AMBIGUOUS");
        if (st == BC_OK)
            st = exact(s, schemas, project_id, "base", "Evidence", ref, &value, e);
        yyjson_val *v = yyjson_doc_get_root(value.doc);
        if (st == BC_OK)
            st = artifact(s, fs, project_id, bi_text(v, "source_document_id"),
                          bi_text(v, "source_content_hash"), NULL, d, a, e);
        if (st == BC_OK && !strcmp(bi_text(v, "source_document_id"), bi_text(source, "artifact_id")) &&
            !strcmp(bi_text(v, "source_content_hash"), bi_text(source, "content_hash")))
            source_anchor = true;
        if (st == BC_OK && reviews)
            st = evidence_review(s, schemas, project_id, v, &review, e);
        yyjson_val *rv = yyjson_doc_get_root(review.doc);
        if (st == BC_OK && reviews && expected && !same_pin(yyjson_arr_get(expected, i), rv))
            st = bi_error(e, BC_CONFLICT, "EPD_EVIDENCE_REVIEW_CHANGED");
        if (st == BC_OK &&
            (!yyjson_mut_arr_append(ev, yyjson_val_mut_copy(d, v)) ||
             (reviews && !yyjson_mut_arr_append(rr, pin(d, bi_text(rv, "id"), bi_text(rv, "content_hash"))))))
            st = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        bc_json_free(&value);
        bc_json_free(&review);
    }
    if (st == BC_OK && !source_anchor)
        st = bi_error(e, BC_INVALID_INPUT, "EPD_SOURCE_EVIDENCE_REQUIRED");
    if (st == BC_OK)
        st = bi_freeze(s->allocator, d, root, EPD_CLOSURE_BYTES, out, e);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus preflight(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, yyjson_val *context,
                          yyjson_val *method, const BcEpdContextMetadata *meta, BcError *e) {
    yyjson_val *src = get(context, "source");
    BcBaseImportSource source = {.artifact_id = bi_text(src, "artifact_id"),
                                 .media_type = bi_text(src, "media_type")};
    (void)snprintf(source.artifact.sha256, sizeof(source.artifact.sha256), "%s",
                   bi_text(src, "content_hash"));
    source.artifact.byte_length = uint_value(get(src, "byte_length"));
    BcString bytes = {0};
    BcJson records = {0}, issues = {0};
    BcStatus st = bc_artifact_read(fs, &source.artifact, BC_BASE_IMPORT_SOURCE_BYTES, &bytes, e);
    BcStructuredEpdContext c = {.profile = method,
                                .product = get(context, "product"),
                                .declaration = get(context, "declaration"),
                                .bindings = get(context, "bindings"),
                                .source_artifact_id = source.artifact_id,
                                .source_sha256 = source.artifact.sha256,
                                .source_identity = bi_text(context, "source_identity"),
                                .source_version = bi_text(context, "source_version"),
                                .source_reference_unit = bi_text(context, "source_reference_unit"),
                                .reference_flow_id = bi_text(context, "reference_flow_id"),
                                .reference_flow_version = bi_text(context, "reference_flow_version"),
                                .representativeness = bi_text(context, "representativeness"),
                                .source_scenario = bi_text(context, "source_scenario")};
    BcBaseImportMetadata m = {
        .import_id = meta->id, .created_at = meta->created_at, .created_by = s->subject};
    if (st == BC_OK)
        st = bc_structured_epd_normalize(s->allocator, schemas, bi_text(context, "import_kind"), s->workspace,
                                         &m, &source, (BcStringView){bytes.data, bytes.len}, &c, &records,
                                         &issues, e);
    yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_doc_get_root(issues.doc));
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (!strcmp(bi_text(v, "severity"), "blocking"))
            st = bi_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_PREFLIGHT_BLOCKED");
    if (st == BC_OK && !yyjson_arr_size(get(yyjson_doc_get_root(records.doc), "impacts")))
        st = bi_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_PREFLIGHT_EMPTY");
    bc_string_free(&bytes);
    bc_json_free(&records);
    bc_json_free(&issues);
    return st;
}
static BcStatus put(BcStore *s, const char *project_id, const char *kind, yyjson_val *v, BcError *e) {
    BcString bytes = {0};
    BcStatus st = bi_bytes(s->allocator, v, EPD_CONTEXT_BYTES, &bytes, e);
    BcRecordRef ref = {"epd_rt", kind, bi_text(v, "id"), bi_text(v, "content_hash"), "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, project_id, &ref, (BcStringView){bytes.data, bytes.len}, e);
    bc_string_free(&bytes);
    return st;
}
BcStatus bc_epd_context_create(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                               const char *project_id, yyjson_val *input, const BcEpdContextMetadata *meta,
                               BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !schemas || !out || !meta || !bi_id(meta->id) || !meta->created_at || !fs)
        return bi_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_ARGUMENT");
    BcStatus st = role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "ContextInput", input, e);
    if (st == BC_OK)
        st = bi_lock_project(s, project_id, e);
    BcJson method = {0}, dependencies = {0};
    if (st == BC_OK)
        st = profile(s, schemas, project_id, get(input, "profile_ref"), true, &method, e);
    if (st == BC_OK)
        st = closure(s, schemas, fs, project_id, input, true, &dependencies, e);
    if (st == BC_OK)
        st = preflight(s, schemas, fs, input, yyjson_doc_get_root(method.doc), meta, e);
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, input) : NULL;
    bool ok =
        v && bi_string(d, v, "id", meta->id) && bi_string(d, v, "workspace_id", s->workspace) &&
        bi_string(d, v, "project_id", project_id) && bi_string(d, v, "created_at", meta->created_at) &&
        bi_string(d, v, "created_by", s->subject) &&
        bi_copy(d, v, "evidence_review_refs", get(yyjson_doc_get_root(dependencies.doc), "review_refs"));
    if (st == BC_OK)
        st = ok ? bi_seal(s->allocator, d, v, "content_hash", "record", out, e)
                : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_val *context = yyjson_doc_get_root(out->doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "Context", context, e);
    if (st == BC_OK)
        st = put(s, project_id, "Context", context, e);
    yyjson_val *src = get(context, "source"), *pr = get(context, "profile_ref");
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)uint_value(get(src, "byte_length")));
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bi_sql(
            s,
            "INSERT INTO "
            "carbon.epd_normalization_contexts(workspace_id,project_id,id,content_hash,source_artifact_id,"
            "source_sha256,source_length,source_media_type,import_kind,profile_id,profile_hash,created_at) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::uuid,$6,$7::bigint,$8,$9,$10::uuid,$11,$12::"
            "timestamptz)",
            12,
            (const char *[]){s->workspace, project_id, meta->id, bi_text(context, "content_hash"),
                             bi_text(src, "artifact_id"), bi_text(src, "content_hash"), length,
                             bi_text(src, "media_type"), bi_text(context, "import_kind"), bi_text(pr, "id"),
                             bi_text(pr, "content_hash"), meta->created_at},
            NULL, NULL, &r, e);
    PQclear(r);
    BcRecordRef cref = {"epd_rt", "Context", meta->id, bi_text(context, "content_hash"), "record"};
    yyjson_val *evidence = get(yyjson_doc_get_root(dependencies.doc), "evidence"),
               *reviews = get(yyjson_doc_get_root(dependencies.doc), "review_refs");
    for (size_t i = 0; st == BC_OK && i < yyjson_arr_size(evidence); i++) {
        yyjson_val *ev = yyjson_arr_get(evidence, i), *rv = yyjson_arr_get(reviews, i);
        BcRecordRef er = {"base", "Evidence", bi_text(ev, "id"), bi_text(ev, "content_hash"), "record"},
                    rr = {"base", "ReviewDecision", bi_text(rv, "id"), bi_text(rv, "content_hash"), "record"};
        st = bc_store_link(s, project_id, &cref, "evidence", &er, e);
        if (st == BC_OK)
            st = bc_store_link(s, project_id, &cref, "evidence_review", &rr, e);
    }
    yyjson_mut_doc_free(d);
    bc_json_free(&method);
    bc_json_free(&dependencies);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static BcStatus load(BcStore *s, BcSchemaRegistry *schemas, const char *id, BcJson *out, char project_id[37],
                     BcError *e) {
    if (!bi_id(id))
        return bi_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_ID_INVALID");
    PGresult *r = NULL;
    BcStatus st = bi_sql(
        s,
        "SELECT "
        "c.project_id::text,r.raw_bytes,c.content_hash,c.source_artifact_id::text,c.source_sha256,c.source_"
        "length::text,c.source_media_type,c.import_kind,c.profile_id::text,c.profile_hash FROM "
        "carbon.epd_normalization_contexts c JOIN carbon.projects p "
        "ON(p.workspace_id,p.id)=(c.workspace_id,c.project_id) AND NOT p.archived JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(c.workspace_id,c.project_id,"
        "'epd_rt','Context',c.id,c.content_hash) WHERE c.workspace_id=$1::uuid AND c.id=$2::uuid AND "
        "octet_length(r.raw_bytes)<=2097152 ORDER BY c.project_id LIMIT 2",
        2, (const char *[]){s->workspace, id}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bi_error(e, PQntuples(r) > 1 ? BC_CONFLICT : BC_INVALID_INPUT,
                      PQntuples(r) > 1 ? "EPD_CONTEXT_SCOPE_AMBIGUOUS" : "EPD_CONTEXT_NOT_FOUND");
    if (st == BC_OK)
        st = bi_bytea(s, r, 0, 1, out, e);
    yyjson_val *v = yyjson_doc_get_root(out->doc), *source = get(v, "source"), *pr = get(v, "profile_ref");
    if (st == BC_OK)
        st = validate_record(s, schemas, "epd_rt", "Context", v, PQgetvalue(r, 0, 2), e);
    if (st == BC_OK &&
        (strcmp(bi_text(v, "id"), id) || strcmp(bi_text(v, "project_id"), PQgetvalue(r, 0, 0)) ||
         strcmp(bi_text(source, "artifact_id"), PQgetvalue(r, 0, 3)) ||
         strcmp(bi_text(source, "content_hash"), PQgetvalue(r, 0, 4)) ||
         uint_value(get(source, "byte_length")) != strtoull(PQgetvalue(r, 0, 5), NULL, 10) ||
         strcmp(bi_text(source, "media_type"), PQgetvalue(r, 0, 6)) ||
         strcmp(bi_text(v, "import_kind"), PQgetvalue(r, 0, 7)) ||
         strcmp(bi_text(pr, "id"), PQgetvalue(r, 0, 8)) ||
         strcmp(bi_text(pr, "content_hash"), PQgetvalue(r, 0, 9))))
        st = bi_error(e, BC_STORAGE_FAILURE, "EPD_CONTEXT_LOOKUP_INTEGRITY");
    if (st == BC_OK)
        (void)snprintf(project_id, 37, "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static BcStatus head(BcStore *s, const char *project_id, const char *slot, const char *id, const char *kind,
                     BcJson *out, BcError *e) {
    PGresult *r = NULL;
    BcStatus st = bi_sql(
        s,
        "SELECT record_id::text,content_hash,record_kind FROM carbon.heads WHERE workspace_id=$1::uuid AND "
        "project_id=$2::uuid AND namespace='epd_rt' AND slot_kind=$3 AND slot_id=$4::uuid",
        4, (const char *[]){s->workspace, project_id, slot, id}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) > 1)
        st = bi_error(e, BC_STORAGE_FAILURE, "EPD_HEAD_INTEGRITY");
    if (st == BC_OK && PQntuples(r) == 1) {
        if (strcmp(PQgetvalue(r, 0, 2), kind))
            st = bi_error(e, BC_STORAGE_FAILURE, "EPD_HEAD_INTEGRITY");
        yyjson_mut_doc *d = bi_doc(s->allocator);
        yyjson_mut_val *v = d ? pin(d, PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1)) : NULL;
        if (st == BC_OK)
            st = v ? bi_freeze(s->allocator, d, v, 1024, out, e)
                   : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
    }
    PQclear(r);
    return st;
}
static BcStatus review_head(BcStore *s, BcSchemaRegistry *schemas, const char *project_id,
                            yyjson_val *context, BcJson *out, BcError *e) {
    BcJson ref = {0};
    BcStatus st = head(s, project_id, "epd.context_review", bi_text(context, "id"), "Review", &ref, e);
    if (st == BC_OK && ref.doc)
        st = exact(s, schemas, project_id, "epd_rt", "Review", yyjson_doc_get_root(ref.doc), out, e);
    if (st == BC_OK && out->doc &&
        (!same_pin(get(yyjson_doc_get_root(out->doc), "context_ref"), context) ||
         strcmp(bi_text(yyjson_doc_get_root(out->doc), "project_id"), project_id)))
        st = bi_error(e, BC_STORAGE_FAILURE, "EPD_REVIEW_SUBJECT_INTEGRITY");
    PGresult *r = NULL;
    if (st == BC_OK && out->doc) {
        yyjson_val *rv = yyjson_doc_get_root(out->doc);
        st = bi_sql(s,
                    "SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid AND "
                    "project_id=$2::uuid AND source_namespace='epd_rt' AND source_kind='Review' AND "
                    "source_id=$3::uuid AND source_hash=$4 AND relation='subject' AND "
                    "target_namespace='epd_rt' AND target_kind='Context' AND target_id=$5::uuid AND "
                    "target_hash=$6",
                    6,
                    (const char *[]){s->workspace, project_id, bi_text(rv, "id"), bi_text(rv, "content_hash"),
                                     bi_text(context, "id"), bi_text(context, "content_hash")},
                    NULL, NULL, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bi_error(e, BC_STORAGE_FAILURE, "EPD_REVIEW_SUBJECT_INTEGRITY");
    }
    PQclear(r);
    bc_json_free(&ref);
    return st;
}
static BcStatus access_value(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                             const char *project_id, yyjson_val *context, BcError *e) {
    BcJson method = {0}, deps = {0};
    BcStatus st = profile(s, schemas, project_id, get(context, "profile_ref"), false, &method, e);
    if (st == BC_OK)
        st = closure(s, schemas, fs, project_id, context, false, &deps, e);
    bc_json_free(&method);
    bc_json_free(&deps);
    return st;
}
BcStatus bc_epd_context_access(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *id,
                               char project_id[37], BcError *e) {
    if (project_id)
        project_id[0] = 0;
    if (!s || !schemas || !fs || !project_id)
        return bi_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_ARGUMENT");
    BcJson context = {0};
    BcStatus st = role(s, BC_ROLE_READ, e);
    if (st == BC_OK)
        st = load(s, schemas, id, &context, project_id, e);
    if (st == BC_OK)
        st = access_value(s, schemas, fs, project_id, yyjson_doc_get_root(context.doc), e);
    bc_json_free(&context);
    return st;
}
BcStatus bc_epd_context_details(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *id,
                                BcJson *out, char project_id[37], BcError *e) {
    BcError local = {0};
    if (!e)
        e = &local;
    if (out)
        *out = (BcJson){0};
    if (project_id)
        project_id[0] = 0;
    if (!s || !out || !schemas || !fs || !project_id)
        return bi_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_ARGUMENT");
    BcStatus st = role(s, BC_ROLE_READ, e);
    BcJson context = {0}, review = {0}, active = {0}, method = {0}, deps = {0};
    if (st == BC_OK)
        st = load(s, schemas, id, &context, project_id, e);
    yyjson_val *v = yyjson_doc_get_root(context.doc);
    if (st == BC_OK)
        st = access_value(s, schemas, fs, project_id, v, e);
    if (st == BC_OK)
        st = review_head(s, schemas, project_id, v, &review, e);
    if (st == BC_OK)
        st = head(s, project_id, "epd.normalization", bi_text(get(v, "source"), "artifact_id"), "Context",
                  &active, e);
    bool available = st == BC_OK && same_pin(yyjson_doc_get_root(active.doc), v) && review.doc &&
                     !strcmp(bi_text(yyjson_doc_get_root(review.doc), "decision"), "accepted");
    if (available) {
        BcStatus fresh = profile(s, schemas, project_id, get(v, "profile_ref"), true, &method, e);
        if (fresh == BC_OK)
            fresh = closure(s, schemas, fs, project_id, v, true, &deps, e);
        if (fresh != BC_OK) {
            if (!strcmp(e->code, "EPD_PROFILE_CHANGED") || !strcmp(e->code, "EPD_EVIDENCE_REVIEW_REQUIRED") ||
                !strcmp(e->code, "EPD_EVIDENCE_REVIEW_CHANGED")) {
                available = false;
                *e = (BcError){0};
            } else
                st = fresh;
        }
    }
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"",
                   review.doc ? bi_text(yyjson_doc_get_root(review.doc), "content_hash")
                              : bi_text(v, "content_hash"));
    bool ok = root && bi_string(d, root, "contract_version", "epd-normalization-0.1.0") &&
              bi_copy(d, root, "context", v) &&
              yyjson_mut_obj_add_val(d, root, "review",
                                     review.doc ? yyjson_val_mut_copy(d, yyjson_doc_get_root(review.doc))
                                                : yyjson_mut_null(d)) &&
              yyjson_mut_obj_add_val(d, root, "active_context_ref",
                                     active.doc ? yyjson_val_mut_copy(d, yyjson_doc_get_root(active.doc))
                                                : yyjson_mut_null(d)) &&
              bi_string(d, root, "review_etag", etag) &&
              yyjson_mut_obj_add_bool(d, root, "normalization_available", available);
    if (st == BC_OK)
        st = ok ? bi_freeze(s->allocator, d, root, EPD_CLOSURE_BYTES, out, e)
                : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "ContextDetails", yyjson_doc_get_root(out->doc), e);
    yyjson_mut_doc_free(d);
    bc_json_free(&context);
    bc_json_free(&review);
    bc_json_free(&active);
    bc_json_free(&method);
    bc_json_free(&deps);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
BcStatus bc_epd_context_review(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *id,
                               yyjson_val *input, const char *expected, const BcEpdContextMetadata *meta,
                               BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !out || !meta || !bi_id(meta->id) || !meta->created_at || !bi_hash(expected) || !schemas || !fs)
        return bi_error(e, BC_INVALID_INPUT, "EPD_REVIEW_ARGUMENT");
    BcStatus st = role(s, BC_ROLE_REVIEWER, e);
    BcJson context = {0}, review = {0}, active = {0}, method = {0}, deps = {0};
    char project_id[37] = {0};
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "ReviewInput", input, e);
    if (st == BC_OK)
        st = load(s, schemas, id, &context, project_id, e);
    if (st == BC_OK)
        st = bi_lock_project(s, project_id, e);
    yyjson_val *v = yyjson_doc_get_root(context.doc);
    if (st == BC_OK)
        st = access_value(s, schemas, fs, project_id, v, e);
    if (st == BC_OK)
        st = review_head(s, schemas, project_id, v, &review, e);
    if (st == BC_OK)
        st = head(s, project_id, "epd.normalization", bi_text(get(v, "source"), "artifact_id"), "Context",
                  &active, e);
    const char *actual =
        review.doc ? bi_text(yyjson_doc_get_root(review.doc), "content_hash") : bi_text(v, "content_hash");
    if (st == BC_OK && strcmp(expected, actual))
        st = bi_error(e, BC_CONFLICT, "EPD_REVIEW_CAS_FAILED");
    if (st == BC_OK && !same_pin(get(input, "expected_active_context_ref"), yyjson_doc_get_root(active.doc)))
        st = bi_error(e, BC_CONFLICT, "EPD_SOURCE_CONTEXT_CAS_FAILED");
    bool accepted = !strcmp(bi_text(input, "decision"), "accepted");
    if (st == BC_OK && accepted)
        st = profile(s, schemas, project_id, get(v, "profile_ref"), true, &method, e);
    if (st == BC_OK && accepted)
        st = closure(s, schemas, fs, project_id, v, true, &deps, e);
    if (st == BC_OK && accepted)
        st = preflight(s, schemas, fs, v, yyjson_doc_get_root(method.doc), meta, e);
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        root && bi_string(d, root, "id", meta->id) && bi_string(d, root, "workspace_id", s->workspace) &&
        bi_string(d, root, "project_id", project_id) && bi_string(d, root, "created_at", meta->created_at) &&
        bi_string(d, root, "created_by", s->subject) &&
        yyjson_mut_obj_add_val(d, root, "context_ref",
                               pin(d, bi_text(v, "id"), bi_text(v, "content_hash"))) &&
        bi_copy(d, root, "decision", get(input, "decision")) &&
        bi_copy(d, root, "reason", get(input, "reason")) &&
        yyjson_mut_obj_add_val(d, root, "previous_review_ref",
                               review.doc ? pin(d, bi_text(yyjson_doc_get_root(review.doc), "id"),
                                                bi_text(yyjson_doc_get_root(review.doc), "content_hash"))
                                          : yyjson_mut_null(d)) &&
        bi_copy(d, root, "expected_active_context_ref", get(input, "expected_active_context_ref"));
    if (st == BC_OK)
        st = ok ? bi_seal(s->allocator, d, root, "content_hash", "record", out, e)
                : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_val *rv = yyjson_doc_get_root(out->doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "Review", rv, e);
    if (st == BC_OK)
        st = put(s, project_id, "Review", rv, e);
    BcRecordRef next = {"epd_rt", "Review", meta->id, bi_text(rv, "content_hash"), "record"},
                subject = {"epd_rt", "Context", bi_text(v, "id"), bi_text(v, "content_hash"), "record"};
    if (st == BC_OK)
        st = bc_store_link(s, project_id, &next, "subject", &subject, e);
    BcRecordRef previous = {"epd_rt", "Review", bi_text(yyjson_doc_get_root(review.doc), "id"),
                            bi_text(yyjson_doc_get_root(review.doc), "content_hash"), "record"};
    if (st == BC_OK && review.doc)
        st = bc_store_link(s, project_id, &next, "previous_review", &previous, e);
    BcSlot rs = {"epd_rt", "epd.context_review", id};
    if (st == BC_OK)
        st = bc_store_head_cas(s, project_id, &rs, review.doc ? &previous : NULL, &next, e);
    /* A rejected active context remains selected. Later resolution sees rejection,
     * never an older accepted candidate. Rejecting an inactive one keeps the slot. */
    if (st == BC_OK && accepted) {
        yyjson_val *av = yyjson_doc_get_root(active.doc);
        BcRecordRef old = {"epd_rt", "Context", bi_text(av, "id"), bi_text(av, "content_hash"), "record"};
        BcSlot source_slot = {"epd_rt", "epd.normalization", bi_text(get(v, "source"), "artifact_id")};
        st = bc_store_head_cas(s, project_id, &source_slot, active.doc ? &old : NULL, &subject, e);
    }
    yyjson_mut_doc_free(d);
    bc_json_free(&context);
    bc_json_free(&review);
    bc_json_free(&active);
    bc_json_free(&method);
    bc_json_free(&deps);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
BcStatus bc_epd_context_list(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                             const char *project_id, size_t limit, const char *cursor, const char *source_id,
                             BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !schemas || !fs || !out || !limit || limit > 50 || (cursor && *cursor && !bi_id(cursor)) ||
        (source_id && *source_id && !bi_id(source_id)))
        return bi_error(e, BC_INVALID_INPUT, "EPD_PAGE_ARGUMENT");
    BcStatus st = role(s, BC_ROLE_READ, e);
    BcJson current = {0};
    if (st == BC_OK)
        st = project(s, project_id, &current, e);
    bc_json_free(&current);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = bi_sql(s,
                    "SELECT id::text FROM carbon.epd_normalization_contexts WHERE workspace_id=$1::uuid AND "
                    "project_id=$2::uuid AND ($3::uuid IS NULL OR id>$3::uuid) AND ($4::uuid IS NULL OR "
                    "source_artifact_id=$4::uuid) ORDER BY id LIMIT 5001",
                    4,
                    (const char *[]){s->workspace, project_id, cursor && *cursor ? cursor : NULL,
                                     source_id && *source_id ? source_id : NULL},
                    NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) > 5000)
        st = bi_error(e, BC_RESOURCE_LIMIT, "EPD_PAGE_SCAN_LIMIT_USE_SOURCE_FILTER");
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && items && yyjson_mut_obj_add_val(d, v, "items", items);
    char last[37] = {0};
    bool more = false;
    size_t budget = 4096;
    if (st == BC_OK && !ok)
        st = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
        BcJson details = {0};
        char scope[37] = {0};
        BcError access_error = {0};
        BcStatus found =
            bc_epd_context_details(s, schemas, fs, PQgetvalue(r, i, 0), &details, scope, &access_error);
        if (found != BC_OK && !strcmp(access_error.code, "SOURCE_ACCESS_DENIED"))
            continue;
        if (found != BC_OK) {
            st = found;
            if (e)
                *e = access_error;
            bc_json_free(&details);
            break;
        }
        BcString bytes = {0};
        st = bi_bytes(s->allocator, yyjson_doc_get_root(details.doc), EPD_CLOSURE_BYTES, &bytes, e);
        if (st == BC_OK && (yyjson_mut_arr_size(items) == limit || bytes.len + budget > 4u * 1024u * 1024u)) {
            if (!yyjson_mut_arr_size(items))
                st = bi_error(e, BC_RESOURCE_LIMIT, "EPD_PAGE_ITEM_BYTE_LIMIT");
            else
                more = true;
            bc_string_free(&bytes);
            bc_json_free(&details);
            break;
        }
        if (st == BC_OK &&
            !yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, yyjson_doc_get_root(details.doc))))
            st = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        if (st == BC_OK) {
            budget += bytes.len;
            (void)snprintf(last, sizeof(last), "%s", PQgetvalue(r, i, 0));
        }
        bc_string_free(&bytes);
        bc_json_free(&details);
    }
    ok = ok && (more ? bi_string(d, v, "next_cursor", last) : yyjson_mut_obj_add_null(d, v, "next_cursor"));
    if (st == BC_OK)
        st = ok ? bi_freeze(s->allocator, d, v, 4u * 1024u * 1024u, out, e)
                : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "ContextPage", yyjson_doc_get_root(out->doc), e);
    PQclear(r);
    yyjson_mut_doc_free(d);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static BcStatus source_json(BcStore *s, const BcBaseImportSource *source, BcJson *out, BcError *e) {
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && bi_string(d, v, "artifact_id", source->artifact_id) &&
              bi_string(d, v, "content_hash", source->artifact.sha256) &&
              yyjson_mut_obj_add_uint(d, v, "byte_length", source->artifact.byte_length) &&
              bi_string(d, v, "media_type", source->media_type);
    BcStatus st =
        ok ? bi_freeze(s->allocator, d, v, 2048, out, e) : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus state(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *project_id,
                      const char *kind, yyjson_val *source, yyjson_val *profile_ref, BcJson *context,
                      BcJson *review, BcJson *active, BcJson *method, BcJson *deps, bool *available,
                      BcError *e) {
    *available = false;
    BcStatus st = profile(s, schemas, project_id, profile_ref, true, method, e);
    if (st == BC_OK)
        st = artifact(s, fs, project_id, bi_text(source, "artifact_id"), bi_text(source, "content_hash"),
                      source, NULL, NULL, e);
    if (st == BC_OK)
        st = head(s, project_id, "epd.normalization", bi_text(source, "artifact_id"), "Context", active, e);
    char scope[37] = {0};
    if (st == BC_OK && active->doc)
        st = load(s, schemas, bi_text(yyjson_doc_get_root(active->doc), "id"), context, scope, e);
    yyjson_val *cv = yyjson_doc_get_root(context->doc);
    if (st == BC_OK && active->doc &&
        (strcmp(scope, project_id) || !same_pin(yyjson_doc_get_root(active->doc), cv) ||
         !bc_json_equal(source, get(cv, "source"))))
        st = bi_error(e, BC_STORAGE_FAILURE, "EPD_ACTIVE_SOURCE_INTEGRITY");
    if (st == BC_OK && context->doc)
        st = access_value(s, schemas, fs, project_id, cv, e);
    if (st == BC_OK && context->doc)
        st = review_head(s, schemas, project_id, cv, review, e);
    bool selected = st == BC_OK && context->doc && review->doc &&
                    !strcmp(bi_text(yyjson_doc_get_root(review->doc), "decision"), "accepted") &&
                    !strcmp(bi_text(cv, "import_kind"), kind) &&
                    same_pin(profile_ref, get(cv, "profile_ref"));
    if (st == BC_OK && selected)
        st = closure(s, schemas, fs, project_id, cv, true, deps, e);
    if (st == BC_OK && selected)
        *available = true;
    return st;
}
BcStatus bc_epd_context_resolve(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                const char *project_id, const char *kind, const BcBaseImportSource *source,
                                yyjson_val *profile_ref, BcJson *out, bool *available, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (available)
        *available = false;
    if (!s || !out || !available || !schemas || !fs || !kind ||
        (strcmp(kind, "openepd") && strcmp(kind, "ilcd_epd")) || !source || !bi_id(source->artifact_id) ||
        !bi_hash(source->artifact.sha256) || !source->media_type ||
        source->artifact.byte_length > BC_BASE_IMPORT_SOURCE_BYTES || !source->artifact.byte_length)
        return bi_error(e, BC_INVALID_INPUT, "EPD_CAPTURE_ARGUMENT");
    BcStatus st = role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bi_lock_project(s, project_id, e);
    BcJson src = {0}, context = {0}, review = {0}, active = {0}, method = {0}, deps = {0};
    if (st == BC_OK)
        st = source_json(s, source, &src, e);
    if (st == BC_OK && source->uploaded) {
        /* The API alone marks a new server UUID as uploaded. Its artifact row
         * follows the immutable import intent, so no context can reference it
         * yet. Check non-existence under the same Project lock and verify bytes. */
        st = profile(s, schemas, project_id, profile_ref, true, &method, e);
        PGresult *r = NULL;
        if (st == BC_OK)
            st =
                bi_sql(s,
                       "SELECT 1 FROM carbon.artifacts WHERE workspace_id=$1::uuid AND "
                       "project_id=$2::uuid AND id=$3::uuid",
                       3, (const char *[]){s->workspace, project_id, source->artifact_id}, NULL, NULL, &r, e);
        if (st == BC_OK && PQntuples(r))
            st = bi_error(e, BC_CONFLICT, "EPD_UPLOADED_SOURCE_ALREADY_EXISTS");
        PQclear(r);
        int fd = -1;
        if (st == BC_OK)
            st = bc_artifact_open_verified(fs, &source->artifact, &fd, e);
        if (fd >= 0)
            (void)close(fd);
    } else if (st == BC_OK)
        st = state(s, schemas, fs, project_id, kind, yyjson_doc_get_root(src.doc), profile_ref, &context,
                   &review, &active, &method, &deps, available, e);
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        v && bi_string(d, v, "bundle_version", "epd-normalization-capture-v1") &&
        bi_string(d, v, "workspace_id", s->workspace) && bi_string(d, v, "project_id", project_id) &&
        bi_string(d, v, "import_kind", kind) && bi_copy(d, v, "source", yyjson_doc_get_root(src.doc)) &&
        bi_copy(d, v, "profile_ref", profile_ref) &&
        yyjson_mut_obj_add_val(d, v, "context_ref",
                               active.doc ? yyjson_val_mut_copy(d, yyjson_doc_get_root(active.doc))
                                          : yyjson_mut_null(d)) &&
        yyjson_mut_obj_add_val(d, v, "review_ref",
                               review.doc ? pin(d, bi_text(yyjson_doc_get_root(review.doc), "id"),
                                                bi_text(yyjson_doc_get_root(review.doc), "content_hash"))
                                          : yyjson_mut_null(d)) &&
        yyjson_mut_obj_add_bool(d, v, "normalization_available", *available);
    if (st == BC_OK)
        st = ok ? bi_freeze(s->allocator, d, v, 16384, out, e)
                : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    bc_json_free(&src);
    bc_json_free(&context);
    bc_json_free(&review);
    bc_json_free(&active);
    bc_json_free(&method);
    bc_json_free(&deps);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
BcStatus bc_epd_context_materialize(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                    const char *project_id, yyjson_val *snapshot, BcJson *out,
                                    bool *available, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (available)
        *available = false;
    if (!schemas || !fs || !out || !available || !yyjson_is_obj(snapshot) || yyjson_obj_size(snapshot) != 9 ||
        strcmp(bi_text(snapshot, "bundle_version"), "epd-normalization-capture-v1") || !s ||
        strcmp(bi_text(snapshot, "workspace_id"), s->workspace) ||
        strcmp(bi_text(snapshot, "project_id"), project_id) ||
        !yyjson_is_bool(get(snapshot, "normalization_available")))
        return bi_error(e, BC_INVALID_INPUT, "EPD_CAPTURE_INVALID");
    BcStatus st = role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "epd_rt", "Source", get(snapshot, "source"), e);
    if (st == BC_OK)
        st = bi_lock_project(s, project_id, e);
    BcJson context = {0}, review = {0}, active = {0}, method = {0}, deps = {0};
    if (st == BC_OK)
        st = state(s, schemas, fs, project_id, bi_text(snapshot, "import_kind"), get(snapshot, "source"),
                   get(snapshot, "profile_ref"), &context, &review, &active, &method, &deps, available, e);
    if (st == BC_OK && (!same_pin(get(snapshot, "context_ref"), yyjson_doc_get_root(active.doc)) ||
                        !same_pin(get(snapshot, "review_ref"), yyjson_doc_get_root(review.doc)) ||
                        yyjson_get_bool(get(snapshot, "normalization_available")) != *available))
        st = bi_error(e, BC_CONFLICT, "EPD_CAPTURE_CHANGED");
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        v &&
        yyjson_mut_obj_add_val(d, v, "context",
                               context.doc ? yyjson_val_mut_copy(d, yyjson_doc_get_root(context.doc))
                                           : yyjson_mut_null(d)) &&
        bi_copy(d, v, "profile", yyjson_doc_get_root(method.doc)) &&
        yyjson_mut_obj_add_val(d, v, "evidence",
                               deps.doc
                                   ? yyjson_val_mut_copy(d, get(yyjson_doc_get_root(deps.doc), "evidence"))
                                   : yyjson_mut_arr(d)) &&
        yyjson_mut_obj_add_val(d, v, "artifacts",
                               deps.doc
                                   ? yyjson_val_mut_copy(d, get(yyjson_doc_get_root(deps.doc), "artifacts"))
                                   : yyjson_mut_arr(d));
    if (st == BC_OK)
        st = ok ? bi_freeze(s->allocator, d, v, EPD_CLOSURE_BYTES, out, e)
                : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    bc_json_free(&context);
    bc_json_free(&review);
    bc_json_free(&active);
    bc_json_free(&method);
    bc_json_free(&deps);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
BcStatus bc_epd_context_snapshot_check(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                       const char *project_id, yyjson_val *snapshot, BcError *e) {
    BcJson materialized = {0};
    bool available = false;
    BcStatus st =
        bc_epd_context_materialize(s, schemas, fs, project_id, snapshot, &materialized, &available, e);
    bc_json_free(&materialized);
    return st;
}
BcStatus bc_epd_context_parse(BcAllocator *a, BcSchemaRegistry *schemas, const char *workspace,
                              const BcBaseImportMetadata *meta, const BcBaseImportSource *source,
                              BcStringView bytes, yyjson_val *materialized, BcJson *records, BcJson *issues,
                              BcError *e) {
    yyjson_val *v = get(materialized, "context"), *src = get(v, "source");
    if (!yyjson_is_obj(v) || !yyjson_is_obj(get(materialized, "profile")) || !source ||
        strcmp(bi_text(src, "artifact_id"), source->artifact_id) ||
        strcmp(bi_text(src, "content_hash"), source->artifact.sha256) ||
        uint_value(get(src, "byte_length")) != source->artifact.byte_length ||
        strcmp(bi_text(src, "media_type"), source->media_type))
        return bi_error(e, BC_INVALID_INPUT, "EPD_MATERIALIZED_CONTEXT_INVALID");
    BcStructuredEpdContext c = {.profile = get(materialized, "profile"),
                                .product = get(v, "product"),
                                .declaration = get(v, "declaration"),
                                .bindings = get(v, "bindings"),
                                .source_artifact_id = bi_text(src, "artifact_id"),
                                .source_sha256 = bi_text(src, "content_hash"),
                                .source_identity = bi_text(v, "source_identity"),
                                .source_version = bi_text(v, "source_version"),
                                .source_reference_unit = bi_text(v, "source_reference_unit"),
                                .reference_flow_id = bi_text(v, "reference_flow_id"),
                                .reference_flow_version = bi_text(v, "reference_flow_version"),
                                .representativeness = bi_text(v, "representativeness"),
                                .source_scenario = bi_text(v, "source_scenario")};
    return bc_structured_epd_normalize(a, schemas, bi_text(v, "import_kind"), workspace, meta, source, bytes,
                                       &c, records, issues, e);
}

BcStatus bi_epd_contexts_load(BcStore *s, const char *project_id, const char *import_id, BcJson *out,
                              BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !out || !bi_id(project_id) || !bi_id(import_id))
        return bi_error(e, BC_INVALID_INPUT, "EPD_IMPORT_CAPTURE_ARGUMENT");
    PGresult *r = NULL;
    BcJson intent = {0};
    BcStatus st =
        bi_sql(s,
               "SELECT raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND "
               "project_id=$2::uuid AND namespace='base' AND kind='SourceImportIntent' AND id=$3::uuid "
               "AND octet_length(raw_bytes)<=2097152",
               3, (const char *[]){s->workspace, project_id, import_id}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_INTENT_MISSING");
    if (st == BC_OK)
        st = bi_bytea(s, r, 0, 0, &intent, e);
    yyjson_val *v = yyjson_doc_get_root(intent.doc), *captures = get(v, "epd_context_captures");
    char hash[65];
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
    if (st == BC_OK &&
        (strcmp(hash, PQgetvalue(r, 0, 1)) || strcmp(hash, bi_text(v, "content_hash")) ||
         strcmp(bi_text(v, "id"), import_id) || strcmp(bi_text(v, "workspace_id"), s->workspace) ||
         strcmp(bi_text(v, "project_id"), project_id)))
        st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_INTENT_INTEGRITY");
    if (st == BC_OK && captures) {
        if (!yyjson_is_arr(captures) || !yyjson_arr_size(captures) ||
            yyjson_arr_size(captures) > BC_BASE_IMPORT_MAX_FILES ||
            (strcmp(bi_text(v, "import_kind"), "openepd") && strcmp(bi_text(v, "import_kind"), "ilcd_epd")))
            st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_CAPTURE_INTEGRITY");
        for (size_t i = 0; st == BC_OK && i < yyjson_arr_size(captures); i++)
            if (strcmp(bi_text(yyjson_arr_get(captures, i), "import_kind"), bi_text(v, "import_kind")))
                st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_CAPTURE_INTEGRITY");
        yyjson_mut_doc *d = bi_doc(s->allocator);
        yyjson_mut_val *copy = d ? yyjson_val_mut_copy(d, captures) : NULL;
        if (st == BC_OK)
            st = copy ? bi_freeze(s->allocator, d, copy, 65536, out, e)
                      : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
    }
    PQclear(r);
    bc_json_free(&intent);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
BcStatus bi_epd_contexts_check(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                               const char *project_id, const char *import_id, BcError *e) {
    BcJson captures = {0};
    BcStatus st = bi_epd_contexts_load(s, project_id, import_id, &captures, e);
    yyjson_val *list = yyjson_doc_get_root(captures.doc);
    PGresult *r = NULL;
    if (st == BC_OK && list)
        st = bi_sql(
            s,
            "SELECT artifact_id::text,sha256,byte_length::text,media_type FROM carbon.base_import_sources "
            "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND import_id=$3::uuid ORDER BY ordinal",
            3, (const char *[]){s->workspace, project_id, import_id}, NULL, NULL, &r, e);
    if (st == BC_OK && list && (size_t)PQntuples(r) != yyjson_arr_size(list))
        st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_CAPTURE_SOURCE_INTEGRITY");
    for (size_t i = 0; st == BC_OK && i < yyjson_arr_size(list); i++) {
        yyjson_val *capture = yyjson_arr_get(list, i), *src = get(capture, "source");
        if (strcmp(bi_text(src, "artifact_id"), PQgetvalue(r, (int)i, 0)) ||
            strcmp(bi_text(src, "content_hash"), PQgetvalue(r, (int)i, 1)) ||
            uint_value(get(src, "byte_length")) != strtoull(PQgetvalue(r, (int)i, 2), NULL, 10) ||
            strcmp(bi_text(src, "media_type"), PQgetvalue(r, (int)i, 3)))
            st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_CAPTURE_SOURCE_INTEGRITY");
        if (st == BC_OK)
            st = bc_epd_context_snapshot_check(s, schemas, fs, project_id, capture, e);
    }
    PQclear(r);
    bc_json_free(&captures);
    return st;
}
/* Historical import reads/replays require all captured catalog source grants,
 * while accepted review freshness is deliberately a write-time check. */
BcStatus bi_epd_contexts_access(BcStore *s, const char *project_id, const char *import_id, BcError *e) {
    BcJson captures = {0};
    BcStatus st = bi_epd_contexts_load(s, project_id, import_id, &captures, e);
    yyjson_val *list = yyjson_doc_get_root(captures.doc);
    for (size_t i = 0; st == BC_OK && i < yyjson_arr_size(list); i++) {
        yyjson_val *capture = yyjson_arr_get(list, i), *ref = get(capture, "context_ref");
        if (!yyjson_is_obj(ref))
            continue;
        PGresult *r = NULL;
        BcJson context = {0};
        st = bi_sql(
            s,
            "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND "
            "project_id=$2::uuid AND namespace='epd_rt' AND kind='Context' AND id=$3::uuid AND "
            "content_hash=$4 AND octet_length(raw_bytes)<=2097152",
            4, (const char *[]){s->workspace, project_id, bi_text(ref, "id"), bi_text(ref, "content_hash")},
            NULL, NULL, &r, e);
        if (st == BC_OK && PQntuples(r) != 1)
            st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_CAPTURE_INTEGRITY");
        if (st == BC_OK)
            st = bi_bytea(s, r, 0, 0, &context, e);
        PQclear(r);
        r = NULL;
        yyjson_val *v = yyjson_doc_get_root(context.doc);
        char hash[65];
        if (st == BC_OK)
            st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
        if (st == BC_OK &&
            (strcmp(hash, bi_text(ref, "content_hash")) || strcmp(hash, bi_text(v, "content_hash")) ||
             strcmp(bi_text(v, "workspace_id"), s->workspace) ||
             strcmp(bi_text(v, "project_id"), project_id) ||
             !bc_json_equal(get(v, "source"), get(capture, "source"))))
            st = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_CAPTURE_INTEGRITY");
        if (st == BC_OK)
            st = bi_sql(
                s,
                "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
                "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active "
                "FOR SHARE) "
                "SELECT count(*),count(*) FILTER(WHERE a.sha256=v.projection->>'source_content_hash' AND "
                "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE "
                "g.artifact_id=a.id))) "
                "FROM carbon.record_edges edge JOIN carbon.records v "
                "ON(v.workspace_id,v.project_id,v.namespace,v.kind,v.id,v.content_hash)="
                "(edge.workspace_id,edge.project_id,edge.target_namespace,edge.target_kind,edge.target_id,"
                "edge.target_hash) "
                "LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id)="
                "(v.workspace_id,v.project_id,(v.projection->>'source_document_id')::uuid) "
                "WHERE edge.workspace_id=$1::uuid AND edge.project_id=$2::uuid AND "
                "edge.source_namespace='epd_rt' "
                "AND edge.source_kind='Context' AND edge.source_id=$3::uuid AND edge.source_hash=$4 "
                "AND edge.relation='evidence' AND edge.target_namespace='base' AND "
                "edge.target_kind='Evidence'",
                6,
                (const char *[]){s->workspace, project_id, bi_text(ref, "id"), bi_text(ref, "content_hash"),
                                 s->issuer, s->subject},
                NULL, NULL, &r, e);
        size_t count = yyjson_arr_size(get(v, "evidence_refs"));
        if (st == BC_OK && (!count || count > EPD_EVIDENCE_LIMIT ||
                            (uint64_t)count != strtoull(PQgetvalue(r, 0, 0), NULL, 10) ||
                            strcmp(PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1))))
            st = bi_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
        PQclear(r);
        bc_json_free(&context);
    }
    bc_json_free(&captures);
    return st;
}
