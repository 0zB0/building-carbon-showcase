#define _POSIX_C_SOURCE 200809L
#include "bc/pv_numeric_sources.h"
#include "bc/pv_numeric_schema.h"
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
        st = cj_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    bool tagged = bc_pv_numeric_is_model(model);
    if (st == BC_OK) {
        *recognized = !strcmp(PQgetvalue(r, 0, 2), BC_PV_NUMERIC_MEDIA) || tagged;
        if (*recognized && (!tagged || strcmp(PQgetvalue(r, 0, 2), BC_PV_NUMERIC_MEDIA)))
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
typedef struct { BcJson source, factor, system, profile, policy; } Support;
static yyjson_val *output_record(yyjson_val *bundle, yyjson_val *model) {
    yyjson_val *found=NULL,*r,*v;yyjson_arr_iter it=yyjson_arr_iter_with(get(bundle,"resource_revisions"));
    while((r=yyjson_arr_iter_next(&it))) {
        yyjson_arr_iter rows=yyjson_arr_iter_with(get(get(r,"payload"),"delivered"));
        while((v=yyjson_arr_iter_next(&rows)))if(bc_json_equal(get(get(v,"model_ref"),"id"),get(model,"id"))) {
            if(found)return NULL;
            found=v;
        }
    }
    return found;
}
static void support_free(Support *v) {
    bc_json_free(&v->source); bc_json_free(&v->factor); bc_json_free(&v->system);
    bc_json_free(&v->profile); bc_json_free(&v->policy);
}
static BcStatus support_review(BcStore *s, BcSchemaRegistry *schemas, const char *project,
    const char *kind, yyjson_val *value, yyjson_mut_doc *d, yyjson_mut_val *pins, BcError *e) {
    char digest[65], slot[128];
    BcStatus st = bc_canonical_digest(s->allocator,BC_CANONICAL_WHOLE_LIFE,value,"record",digest,e);
    (void)snprintf(slot,sizeof(slot),"review.%s",kind);
    PGresult *r = NULL;
    if(st==BC_OK) st=sql(s,"SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r ON "
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,"
        "h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid AND "
        "h.project_id=$2::uuid AND h.namespace='whole_life' AND h.slot_kind=$3 AND h.slot_id=$4::uuid "
        "AND h.record_kind='InputAcceptanceReview' AND octet_length(r.raw_bytes)<=1048576 FOR SHARE OF h",
        4,(const char *[]){s->workspace,project,slot,cj_text(value,"id")},&r,e);
    BcJson review={0}, origin={0};
    if(st==BC_OK&&PQntuples(r)!=1)st=cj_error(e,BC_CONFLICT,"PV_NUMERIC_ORDINARY_SUPPORT_REVIEW_REQUIRED");
    if(st==BC_OK)st=cj_bytea(s,r,0,0,&review,e);
    PQclear(r);
    yyjson_val *v=yyjson_doc_get_root(review.doc),*subject=get(v,"subject"),*ref=get(v,"resource_revision");
    if(st==BC_OK)st=bc_schema_validate(schemas,"whole_life_rt","InputAcceptanceReview",v,e);
    if(st==BC_OK&&(!is(get(v,"decision"),"accepted")||!is(get(subject,"namespace"),"whole_life")||
        !is(get(subject,"definition"),kind)||!bc_json_equal(get(get(subject,"revision"),"id"),get(value,"id"))||
        !is(get(get(subject,"revision"),"content_hash"),digest)))st=cj_error(e,BC_CONFLICT,"PV_NUMERIC_ORDINARY_SUPPORT_REVIEW_REQUIRED");
    if(st==BC_OK)st=exact(s,project,"whole_life","ExtensionResourceRevision",cj_text(ref,"id"),cj_text(ref,"content_hash"),&origin,e);
    if(st==BC_OK&&d)st=pin_record(s,d,pins,"whole_life","InputAcceptanceReview",v,e);
    if(st==BC_OK&&d)st=pin_record(s,d,pins,"whole_life","ExtensionResourceRevision",yyjson_doc_get_root(origin.doc),e);
    bc_json_free(&origin);bc_json_free(&review);return st;
}
static BcStatus support_load(BcStore *s,BcSchemaRegistry *schemas,const char *project,BcStringView raw,
    bool current,yyjson_mut_doc *d,yyjson_mut_val *pins,Support *out,BcError *e) {
    *out=(Support){0};
    BcStatus st=bc_json_parse(s->allocator,raw.data,raw.len,NULL,&out->source,e);
    yyjson_val *v=yyjson_doc_get_root(out->source.doc);
    if(st==BC_OK)st=bc_schema_validate(schemas,"pv_numeric_rt","PvSourceDocument",v,e);
    const char *fields[]={"factor_revision","technical_system_revision","profile_revision","policy_revision"};
    const char *kinds[]={"FactorRevision","TechnicalSystem","MethodologyProfileRevision","ExtensionPolicy"};
    BcJson *docs[]={&out->factor,&out->system,&out->profile,&out->policy};
    for(size_t i=0;st==BC_OK&&i<4;i++) {
        yyjson_val *ref=get(v,fields[i]);const char *ns=i==2?"base":"whole_life";
        if(i==2&&!d) {
            /* Authoring precedes the first BASE snapshot. Resolve the exact
             * published workspace library pin, never a latest/profile head.
             * Calculation/capture below requires the Project-owned frozen copy. */
            PGresult *published=NULL;
            st=sql(s,"SELECT raw_bytes FROM carbon.library_records WHERE workspace_id=$1::uuid AND namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid AND content_hash=$3 AND octet_length(raw_bytes)<=4194304",3,
                (const char *[]){s->workspace,cj_text(ref,"id"),cj_text(ref,"content_hash")},&published,e);
            if(st==BC_OK&&PQntuples(published)!=1)st=cj_error(e,BC_INVALID_INPUT,"PV_NUMERIC_PUBLISHED_PROFILE_REQUIRED");
            if(st==BC_OK)st=cj_bytea(s,published,0,0,docs[i],e);
            char digest[65];if(st==BC_OK)st=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(docs[i]->doc),"record",digest,e);
            if(st==BC_OK&&strcmp(digest,cj_text(ref,"content_hash")))st=cj_error(e,BC_STORAGE_FAILURE,"PV_NUMERIC_PROFILE_HASH_MISMATCH");
            PQclear(published);
        }else st=exact(s,project,ns,kinds[i],cj_text(ref,"id"),cj_text(ref,"content_hash"),docs[i],e);
        if(st==BC_OK&&d)st=pin_record(s,d,pins,ns,kinds[i],yyjson_doc_get_root(docs[i]->doc),e);
        if(st==BC_OK&&current&&i<2)st=support_review(s,schemas,project,kinds[i],yyjson_doc_get_root(docs[i]->doc),d,pins,e);
    }
    return st;
}
BcStatus bc_pv_numeric_sources_review(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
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
            Support support={0};
            if(st==BC_OK&&accepting)st=support_load(s,schemas,project,(BcStringView){raw.data,raw.len},true,NULL,NULL,&support,e);
            BcPvNumericContext c = {.workspace_id = s->workspace,
                                   .project_id = project,
                                   .model = model,
                                   .require_model_binding = accepting,
                                   .model_review = review,.factor=yyjson_doc_get_root(support.factor.doc),
                                   .system=yyjson_doc_get_root(support.system.doc),.profile=yyjson_doc_get_root(support.profile.doc),
                                   .policy=yyjson_doc_get_root(support.policy.doc)};
            BcPvSourceLimits limits = (BcPvSourceLimits){BC_PV_SOURCE_BYTES, 65536, NULL};
            limits.stop = stop;
            BcJson check = {0};
            if (st == BC_OK)
                st = evidence(s, schemas, project, model, &pin, (BcStringView){raw.data, raw.len}, accepting,
                              NULL, NULL, e);
            if (st == BC_OK)
                st = bc_pv_numeric_check(s->allocator, schemas, (BcStringView){raw.data, raw.len}, &pin, &c,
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
            support_free(&support);
        }
        bc_string_free(&raw);
    }
    return st;
}
BcStatus bc_pv_numeric_sources_check(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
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
                BcPvNumericContext c = {.workspace_id = s->workspace,
                                       .project_id = project,
                                       .model = model,
                                       .policy = get(bundle, "policy"),
                                       .resource_revision = resource,
                                       .bundle = bundle,
                                       .require_model_binding = true,
                                       .model_review = review};
                Support support={0};
                if(st==BC_OK)st=support_load(s,schemas,project,(BcStringView){raw.data,raw.len},true,d,pins,&support,e);
                c.factor=yyjson_doc_get_root(support.factor.doc);c.system=yyjson_doc_get_root(support.system.doc);
                c.profile=yyjson_doc_get_root(support.profile.doc);
                BcPvSourceLimits limits = (BcPvSourceLimits){BC_PV_SOURCE_BYTES, 65536, NULL};
                limits.stop = stop;
                BcJson check = {0};
                if (st == BC_OK)
                    st = evidence(s, schemas, project, model, &pin, (BcStringView){raw.data, raw.len}, true,
                                  d, pins, e);
                if (st == BC_OK)
                    st = bc_pv_numeric_check(s->allocator, schemas, (BcStringView){raw.data, raw.len}, &pin,
                                            &c, &limits, &check, e);
                if (st == BC_OK)
                    st = model_authority(s, schemas, project, model, review, d, pins, e);
                yyjson_val *output=output_record(bundle,model);
                if(st==BC_OK&&!output)st=cj_error(e,BC_INVALID_INPUT,"PV_NUMERIC_EXACT_OUTPUT_REQUIRED");
                if(st==BC_OK)st=support_review(s,schemas,project,"DeliveredEnergy",output,d,pins,e);
                if(st==BC_OK)st=pin_record(s,d,pins,"whole_life","DeliveredEnergy",output,e);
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
                support_free(&support);
            }
            bc_string_free(&raw);
        }
    }
    if(st==BC_OK&&count)st=bc_pv_numeric_validate_bundle(s->allocator,schemas,bundle,NULL,NULL,stop,e);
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
BcStatus bc_pv_numeric_sources_publish(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                        const char *project, yyjson_val *bundle, yyjson_val *snapshot,
                                        const BcRecordRef *index, atomic_bool *stop, BcError *e) {
    BcJson checked = {0}, capture = {0};
    BcStatus st = bc_pv_numeric_sources_check(s, schemas, fs, project, bundle, stop, &checked, e);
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
        cj_string(d, v, "contract_version", "0.2.0") && cj_copy(d, v, "snapshot_id", get(snapshot, "id")) &&
        cj_copy(d, v, "result_hash", get(snapshot, "result_hash")) &&
        cj_copy(d, input, "id", get(bundle, "id")) &&
        cj_copy(d, input, "input_hash", get(bundle, "input_hash")) &&
        yyjson_mut_obj_add_val(d, v, "input_bundle", input) && cj_copy(d, scenario, "id", get(sr, "id")) &&
        cj_copy(d, scenario, "content_hash", get(sr, "content_hash")) &&
        yyjson_mut_obj_add_val(d, v, "scenario_revision", scenario) &&
        cj_string(d, v, "guard_id", "pv-net-delivery-allocation") && cj_string(d, v, "guard_revision", "0.2.0") &&
        cj_string(d, v, "guard_binary_sha256", binary) &&
        cj_string(d, v, "source_schema_sha256", BC_PV_NUMERIC_SCHEMA_SHA256) &&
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
        st = bc_pv_numeric_capture_validate(s->allocator, schemas, cv, e);
    if(st==BC_OK)st=bc_pv_numeric_snapshot_check(s->allocator,schemas,cv,snapshot,e);
    BcString raw = {0};
    if (st == BC_OK)
        st = cj_bytes(s->allocator, cv, PV_CAPTURE_BYTES, &raw, e);
    BcRecordRef cr = {"base", "PvNumericSnapshotCapture", cj_text(cv, "id"),
                      cj_text(cv, "content_hash"), "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &cr, (BcStringView){raw.data, raw.len}, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, index, "pv_numeric_source_capture", &cr, e);
    if (st == BC_OK)
        st = bc_store_link(s, project, &cr, "pv_numeric_snapshot", index, e);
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
static BcStatus proven_legacy(BcStore *s, const char *project_id, const char *snapshot_id, bool *legacy, BcError *e) {
    *legacy = false;
    PGresult *rows = NULL;
    BcStatus st = sql(s,
                     "SELECT index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
                     "project_id=$2::uuid AND snapshot_id=$3::uuid AND namespace='whole_life_inputs_0_3'",
                     3, (const char *[]){s->workspace, project_id, snapshot_id}, &rows, e);
    BcJson index = {0}, scenario = {0}, base_index = {0}, base_scenario = {0}, project = {0}, profile = {0};
    if (st == BC_OK && PQntuples(rows) != 1)
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_NUMERIC_SNAPSHOT_INDEX_REQUIRED");
    if (st == BC_OK)
        st = exact(s, project_id, "whole_life", "ExtendedCalculationSnapshotIndex", snapshot_id, PQgetvalue(rows, 0, 0),
                   &index, e);
    PQclear(rows);
    rows = NULL;
    yyjson_val *iv = yyjson_doc_get_root(index.doc), *ref = get(iv, "scenario_revision");
    if (st == BC_OK)
        st = exact(s, project_id, "whole_life", "ExtensionScenarioRevision", cj_text(ref, "id"), cj_text(ref, "content_hash"),
                   &scenario, e);
    yyjson_val *base_pin = get(get(yyjson_doc_get_root(scenario.doc), "state"), "base_pin");
    if (st == BC_OK)
        st =
            sql(s,
               "SELECT b.snapshot_id::text,b.index_hash,b.result_hash FROM carbon.whole_life_inputs i JOIN "
               "carbon.calculation_snapshots b "
               "ON(b.workspace_id,b.project_id,b.snapshot_id,b.result_hash)=(i.workspace_id,i.project_id,i."
               "base_snapshot_id,i.base_result_hash) WHERE i.workspace_id=$1::uuid AND i.project_id=$2::uuid "
               "AND i.input_hash=$3 AND i.scenario_revision_id=$4::uuid AND i.scenario_hash=$5 AND "
               "i.purpose='calculation_input' AND b.namespace='base' AND b.input_hash=$6 LIMIT 2",
               6,
               (const char *[]){s->workspace, project_id, cj_text(iv, "input_hash"), cj_text(ref, "id"),
                                cj_text(ref, "content_hash"), cj_text(base_pin, "base_input_hash")},
               &rows, e);
    bool known = st == BC_OK && PQntuples(rows) == 1;
    if (st == BC_OK && known)
        st = exact(s, project_id, "base", "CalculationSnapshotIndex", PQgetvalue(rows, 0, 0), PQgetvalue(rows, 0, 1),
                   &base_index, e);
    yyjson_val *bv = yyjson_doc_get_root(base_index.doc);
    if (st == BC_OK && known &&
        (!bc_json_equal(get(bv, "scenario_revision"), get(base_pin, "scenario_revision_ref")) ||
         !bc_json_equal(get(bv, "input_hash"), get(base_pin, "base_input_hash")) ||
         !is(get(bv, "result_hash"), PQgetvalue(rows, 0, 2))))
        st = cj_error(e, BC_STORAGE_FAILURE, "PV_NUMERIC_BASE_SNAPSHOT_PIN_MISMATCH");
    PQclear(rows);
    rows = NULL;
    ref = get(bv, "scenario_revision");
    if (st == BC_OK && known)
        st =
            exact(s, project_id, "base", "ScenarioRevision", cj_text(ref, "id"), cj_text(ref, "content_hash"), &base_scenario, e);
    yyjson_val *sv = yyjson_doc_get_root(base_scenario.doc), *project_ref = get(sv, "base_project_revision");
    if (st == BC_OK && known)
        st = exact(s, project_id, "base", "Project", cj_text(project_ref, "id"), cj_text(project_ref, "content_hash"), &project,
                   e);
    if (st == BC_OK && known)
        st = sql(
            s,
            "SELECT p.id::text,p.content_hash FROM carbon.record_edges edge JOIN carbon.records p "
            "ON(p.workspace_id,p.project_id,p.namespace,p.kind,p.id,p.content_hash)=(edge.workspace_id,edge."
            "project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) WHERE "
            "edge.workspace_id=$1::uuid AND edge.project_id=$2::uuid AND edge.source_namespace='base' AND "
            "edge.source_kind='ScenarioRevision' AND edge.source_id=$3::uuid AND edge.source_hash=$4 AND "
            "edge.target_namespace='base' AND edge.target_kind='MethodologyProfileRevision' AND "
            "edge.target_id=$5::uuid AND octet_length(p.raw_bytes)<=4194304 LIMIT 2",
            5,
            (const char *[]){s->workspace, project_id, cj_text(sv, "id"), cj_text(sv, "content_hash"),
                             cj_text(yyjson_doc_get_root(project.doc), "methodology_profile_revision_id")},
            &rows, e);
    if (st == BC_OK && known)
        known = PQntuples(rows) == 1;
    if (st == BC_OK && known)
        st = exact(s, project_id, "base", "MethodologyProfileRevision", PQgetvalue(rows, 0, 0), PQgetvalue(rows, 0, 1),
                   &profile, e);
    if (st == BC_OK && known) {
        *legacy = true;
        yyjson_arr_iter it = yyjson_arr_iter_with(get(yyjson_doc_get_root(profile.doc), "rules"));
        yyjson_val *rule;
        while ((rule = yyjson_arr_iter_next(&it)))
            if (is(get(rule, "strategy_id"), BC_PV_NUMERIC_STRATEGY))
                *legacy = false;
    }
    PQclear(rows);
    bc_json_free(&profile);
    bc_json_free(&project);
    bc_json_free(&base_scenario);
    bc_json_free(&base_index);
    bc_json_free(&scenario);
    bc_json_free(&index);
    return st;
}
/* This direct verified read avoids recursively calling snapshot_open, whose
 * public gate calls this adapter. It never substitutes a current Scenario. */
BcStatus bc_pv_numeric_sources_snapshot(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
    const char *id, BcJson *out, BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s||!s->authorized||!schemas||!fs||!out)return cj_error(e,BC_INVALID_INPUT,"PV_STORE_ARGUMENT");
    PGresult *snap=NULL,*rows=NULL;char project[37];
    BcStatus st=cj_snapshot_row(s,id,&snap,project,e);
    bool ext=st==BC_OK&&!strcmp(PQgetvalue(snap,0,8),"whole_life_inputs_0_3"),legacy=!ext;
    BcJson capture={0},snapshot={0};
    if(st==BC_OK&&ext)st=sql(s,"SELECT c.raw_bytes,c.content_hash FROM carbon.calculation_snapshots s "
        "JOIN carbon.record_edges e ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(s.workspace_id,s.project_id,'whole_life','ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) "
        "JOIN carbon.records c ON(c.workspace_id,c.project_id,c.namespace,c.kind,c.id,c.content_hash)="
        "(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid "
        "AND s.namespace='whole_life_inputs_0_3' AND e.relation='pv_numeric_source_capture' "
        "AND c.namespace='base' AND c.kind='PvNumericSnapshotCapture' AND octet_length(c.raw_bytes)<=8388608 LIMIT 2",
        3,(const char *[]){s->workspace,project,id},&rows,e);
    int count=st==BC_OK&&ext?PQntuples(rows):0;
    if(st==BC_OK&&count>1)st=cj_error(e,BC_STORAGE_FAILURE,"PV_CAPTURE_AMBIGUOUS");
    if(st==BC_OK&&count==1)st=cj_bytea(s,rows,0,0,&capture,e);
    PQclear(rows);rows=NULL;
    if(st==BC_OK&&ext&&!count)st=proven_legacy(s,project,id,&legacy,e);
    if(st==BC_OK&&ext&&!legacy) {
        st=sql(s,"SELECT pg_try_advisory_xact_lock(hashtextextended($1::text,1840911))::text",1,
            (const char *[]){s->workspace},&rows,e);
        if(st==BC_OK&&(PQntuples(rows)!=1||strcmp(PQgetvalue(rows,0,0),"true")))
            st=cj_error(e,BC_CAPABILITY_UNAVAILABLE,"WORKSPACE_HEAVY_OPERATION_BUSY");
        PQclear(rows);rows=NULL;
        BcArtifact a={0};BcString raw={0};
        if(st==BC_OK) {
            (void)snprintf(a.sha256,sizeof(a.sha256),"%s",PQgetvalue(snap,0,2));
            a.byte_length=strtoull(PQgetvalue(snap,0,3),NULL,10);
            st=bc_artifact_read(fs,&a,BC_CALCULATION_JOB_ARTIFACT_BYTES,&raw,e);
        }
        if(st==BC_OK)st=bc_calculation_private_parse(s->allocator,raw.data,raw.len,&snapshot,e);
        yyjson_val *sv=yyjson_doc_get_root(snapshot.doc);char digest[65];
        if(st==BC_OK)st=bc_schema_validate(schemas,"whole_life","ExtendedCalculationSnapshot",sv,e);
        if(st==BC_OK)st=bc_canonical_digest_ex(s->allocator,BC_CANONICAL_WHOLE_LIFE,sv,"result",BC_CALCULATION_JOB_ARTIFACT_BYTES,digest,e);
        if(st==BC_OK&&(!is(get(sv,"id"),id)||!is(get(sv,"result_hash"),digest)||strcmp(digest,PQgetvalue(snap,0,4))))
            st=cj_error(e,BC_STORAGE_FAILURE,"PV_CAPTURE_SNAPSHOT_MISMATCH");
        if(st==BC_OK)st=bc_pv_numeric_sources_captured_validate(s->connection,s->allocator,schemas,fs,
            yyjson_doc_get_root(capture.doc),sv,get(sv,"input_bundle"),e);
        bc_string_free(&raw);
    }
    yyjson_mut_doc *d=cj_doc(s->allocator);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL;
    bool ok=v&&cj_string(d,v,"snapshot_id",id)&&cj_string(d,v,"result_hash",st==BC_OK?PQgetvalue(snap,0,4):"")&&
        yyjson_mut_obj_add_val(d,v,"capture",capture.doc?yyjson_val_mut_copy(d,yyjson_doc_get_root(capture.doc)):yyjson_mut_null(d));
    if(st==BC_OK)st=ok?cj_freeze(s->allocator,d,v,PV_CAPTURE_BYTES,out,e):cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=bc_schema_validate(schemas,"pv_numeric_rt","SourceChecksView",yyjson_doc_get_root(out->doc),e);
    if(st!=BC_OK)bc_json_free(out);
    yyjson_mut_doc_free(d);bc_json_free(&capture);bc_json_free(&snapshot);PQclear(snap);return st;
}
