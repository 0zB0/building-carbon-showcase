#include "bc/pv_numeric_sources.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
    PGconn *connection;
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    BcArtifactStore *fs;
    yyjson_val *capture, *bundle;
    const char *workspace, *project;
    BcError *error;
} Historical;
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(get(v, key));
    return s ? s : "";
}
static bool is(yyjson_val *v, const char *s) {
    return yyjson_equals_str(v, s);
}
static BcStatus fail(Historical *h, const char *code) {
    return bc_error(h->error, BC_STORAGE_FAILURE, code, "", "Historical PV source custody is inconsistent");
}
static BcStatus query(Historical *h, const char *sql, int n, const char *const *p, PGresult **out) {
    *out = PQexecParams(h->connection, sql, n, NULL, p, NULL, NULL, 1);
    if (!*out || PQresultStatus(*out) != PGRES_TUPLES_OK) {
        PQclear(*out);
        *out = NULL;
        return fail(h, "PV_CAPTURE_OWNER_QUERY_FAILED");
    }
    return BC_OK;
}
static yyjson_val *find_pin(yyjson_val *pins, const char *kind, const char *id) {
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(get(v, "definition"), kind) && is(get(get(v, "revision"), "id"), id))
            return v;
    return NULL;
}
static BcStatus record(Historical *h, const char *ns, const char *kind, yyjson_val *revision, BcJson *out) {
    *out = (BcJson){0};
    yyjson_val *pin = find_pin(get(h->capture, "record_pins"), kind, text(revision, "id"));
    if (!pin || !is(get(pin, "namespace"), ns) || !bc_json_equal(get(pin, "revision"), revision))
        return fail(h, "PV_CAPTURE_RECORD_PIN_MISSING");
    PGresult *r = NULL;
    BcStatus st = query(
        h,
        "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND octet_length(raw_bytes)<=8388608 "
        "AND EXISTS(SELECT 1 FROM carbon.record_edges e WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid "
        "AND(e.source_namespace,e.source_kind,e.source_id,e.source_hash)=('base','PvNumericSnapshotCapture',$7::uuid,$8) "
        "AND e.relation='source_model_custody' AND(e.target_namespace,e.target_kind,e.target_id,e.target_hash)=($3,$4,$5::uuid,$6))",
        8,
        (const char *[]){h->workspace, h->project, ns, kind, text(revision, "id"),
                         text(revision, "content_hash"),text(h->capture,"id"),text(h->capture,"content_hash")},
        &r);
    if (st == BC_OK && PQntuples(r) != 1)
        st = fail(h, "PV_CAPTURE_RECORD_MISSING");
    if (st == BC_OK)
        st = bc_json_parse(h->allocator, PQgetvalue(r, 0, 0), (size_t)PQgetlength(r, 0, 0), NULL, out,
                           h->error);
    char hash[65];
    if (st == BC_OK)
        st = bc_canonical_digest(h->allocator,
                                 !strcmp(ns, "base") ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE,
                                 yyjson_doc_get_root(out->doc), "record", hash, h->error);
    if (st == BC_OK && (!is(get(revision, "content_hash"), hash) ||
                        !is(get(yyjson_doc_get_root(out->doc), "id"), text(revision, "id"))))
        st = fail(h, "PV_CAPTURE_RECORD_HASH_MISMATCH");
    if (st != BC_OK)
        bc_json_free(out);
    PQclear(r);
    return st;
}
static yyjson_val *model_find(yyjson_val *bundle, const char *id, yyjson_val **resource) {
    yyjson_arr_iter resources = yyjson_arr_iter_with(get(bundle, "resource_revisions"));
    yyjson_val *r;
    while ((r = yyjson_arr_iter_next(&resources))) {
        yyjson_arr_iter models = yyjson_arr_iter_with(get(get(r, "payload"), "models"));
        yyjson_val *m;
        while ((m = yyjson_arr_iter_next(&models)))
            if (is(get(m, "id"), id)) {
                *resource = r;
                return m;
            }
    }
    return NULL;
}
static bool recognized(yyjson_val *bundle, yyjson_val *model) {
    if (bc_pv_numeric_is_model(model))
        return true;
    const char *id = text(get(get(model, "source_artifact_ref"), "revision"), "id");
    yyjson_arr_iter it = yyjson_arr_iter_with(get(get(bundle, "base_bundle"), "source_artifacts"));
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(get(v, "artifact_id"), id) && is(get(v, "media_type"), BC_PV_NUMERIC_MEDIA))
            return true;
    return false;
}
static BcStatus classification(Historical *h, size_t *recognized_count) {
    *recognized_count = 0;
    size_t count = 0;
    yyjson_arr_iter resources = yyjson_arr_iter_with(get(h->bundle, "resource_revisions"));
    yyjson_val *resource;
    while ((resource = yyjson_arr_iter_next(&resources))) {
        count += yyjson_arr_size(get(get(resource, "payload"), "models"));
        if (count > 65536)
            return fail(h, "PV_CAPTURE_MODEL_LIMIT");
    }
    if (!count)
        return BC_OK;
    char *ids = bc_alloc(h->allocator, count * 38u + 3u);
    if (!ids)
        return bc_error(h->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "",
                        "Capture detection allocation failed");
    size_t used = 1;
    ids[0] = '{';
    BcStatus st = BC_OK;
    resources = yyjson_arr_iter_with(get(h->bundle, "resource_revisions"));
    while (st == BC_OK && (resource = yyjson_arr_iter_next(&resources))) {
        yyjson_arr_iter models = yyjson_arr_iter_with(get(get(resource, "payload"), "models"));
        yyjson_val *model;
        while ((model = yyjson_arr_iter_next(&models))) {
            const char *id = text(get(get(model, "source_artifact_ref"), "revision"), "id");
            if (strlen(id) != 36 || strspn(id, "0123456789abcdef-") != 36) {
                st = fail(h, "PV_CAPTURE_SOURCE_PIN_INVALID");
                break;
            }
            if (used > 1)
                ids[used++] = ',';
            memcpy(ids + used, id, 36);
            used += 36;
        }
    }
    ids[used++] = '}';
    ids[used] = 0;
    PGresult *rows = NULL;
    if (st == BC_OK)
        st = query(h,
                   "SELECT id::text,sha256 FROM carbon.artifacts WHERE workspace_id=$1::uuid AND "
                   "project_id=$2::uuid AND id=ANY($3::uuid[]) AND media_type=$4 ORDER BY id LIMIT 17",
                   4, (const char *[]){h->workspace, h->project, ids, BC_PV_NUMERIC_MEDIA}, &rows);
    if (st == BC_OK && PQntuples(rows) > 16)
        st = fail(h, "PV_CAPTURE_MODEL_LIMIT");
    resources = yyjson_arr_iter_with(get(h->bundle, "resource_revisions"));
    while (st == BC_OK && (resource = yyjson_arr_iter_next(&resources))) {
        yyjson_arr_iter models = yyjson_arr_iter_with(get(get(resource, "payload"), "models"));
        yyjson_val *model;
        while (st == BC_OK && (model = yyjson_arr_iter_next(&models))) {
            yyjson_val *revision = get(get(model, "source_artifact_ref"), "revision");
            bool tagged = bc_pv_numeric_is_model(model), registered = false;
            for (int i = 0; i < PQntuples(rows); i++)
                if (is(get(revision, "id"), PQgetvalue(rows, i, 0))) {
                    registered = true;
                    if (!is(get(revision, "content_hash"), PQgetvalue(rows, i, 1)))
                        st = fail(h, "PV_MODEL_SOURCE_MISMATCH");
                }
            if (st == BC_OK && tagged != registered)
                st = fail(h, "PV_MODEL_CAPABILITY_MISMATCH");
            if (st == BC_OK && registered) {
                bool in_base = false;
                yyjson_arr_iter sources =
                    yyjson_arr_iter_with(get(get(h->bundle, "base_bundle"), "source_artifacts"));
                yyjson_val *source;
                while ((source = yyjson_arr_iter_next(&sources)))
                    if (is(get(source, "artifact_id"), text(revision, "id")) &&
                        is(get(source, "content_hash"), text(revision, "content_hash")) &&
                        is(get(source, "media_type"), BC_PV_NUMERIC_MEDIA))
                        in_base = true;
                if (!in_base)
                    st = fail(h, "PV_CAPTURE_BASE_SOURCE_BINDING_MISMATCH");
                if (++*recognized_count > BC_PV_SOURCE_MAX_MODELS)
                    st = fail(h, "PV_CAPTURE_MODEL_LIMIT");
            }
        }
    }
    PQclear(rows);
    bc_free(h->allocator, ids);
    return st;
}
BcStatus bc_pv_numeric_sources_capture_required(PGconn *connection, BcAllocator *a, yyjson_val *bundle,
                                                 bool *required, BcError *e) {
    if (required)
        *required = false;
    Historical h = {.connection = connection,
                    .allocator = a,
                    .bundle = bundle,
                    .workspace = text(bundle, "workspace_id"),
                    .project = text(bundle, "project_id"),
                    .error = e};
    if (!connection || !a || !bundle || !required)
        return fail(&h, "PV_CAPTURE_OWNER_ARGUMENT");
    size_t count = 0;
    BcStatus st = classification(&h, &count);
    if (st == BC_OK)
        *required = count > 0;
    return st;
}
static BcStatus approval(Historical *h, yyjson_val *model, yyjson_val *review, yyjson_val *evidence) {
    char digest[65];
    BcStatus st =
        bc_canonical_digest(h->allocator, BC_CANONICAL_WHOLE_LIFE, model, "record", digest, h->error);
    size_t ordinary = 0, base = 0;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(h->capture, "record_pins"));
    yyjson_val *pin;
    while (st == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        const char *kind = text(pin, "definition");
        if (strcmp(kind, "InputAcceptanceReview") && strcmp(kind, "ReviewDecision"))
            continue;
        BcJson doc = {0};
        st = record(h, text(pin, "namespace"), kind, get(pin, "revision"), &doc);
        yyjson_val *v = yyjson_doc_get_root(doc.doc);
        if (st == BC_OK && !strcmp(kind, "InputAcceptanceReview")) {
            st = bc_schema_validate(h->schemas, "whole_life_rt", kind, v, h->error);
            yyjson_val *subject = get(v, "subject");
            if (st == BC_OK && is(get(subject, "definition"), "OperationalModelRevision") &&
                is(get(get(subject, "revision"), "id"), text(model, "id"))) {
                if (!is(get(v, "decision"), "accepted") ||
                    !is(get(get(subject, "revision"), "content_hash"), digest) ||
                    !bc_json_equal(get(v, "interpreted_value_hash"), get(review, "interpreted_value_hash")))
                    st = fail(h, "PV_CAPTURE_ORDINARY_REVIEW_MISMATCH");
                else
                    ordinary++;
            }
        } else if (st == BC_OK) {
            st = bc_schema_validate(h->schemas, "base", "ReviewDecision", v, h->error);
            if (st == BC_OK && is(get(v, "subject_type"), "evidence_anchor") &&
                is(get(v, "subject_id"), text(evidence, "id"))) {
                if (!is(get(v, "decision"), "accepted") ||
                    !is(get(v, "interpreted_value_hash"), text(evidence, "content_hash")) ||
                    yyjson_arr_size(get(v, "dependency_hashes")) != 1 ||
                    !is(yyjson_arr_get(get(v, "dependency_hashes"), 0),
                        text(evidence, "source_content_hash")))
                    st = fail(h, "PV_CAPTURE_EVIDENCE_REVIEW_MISMATCH");
                else
                    base++;
            }
        }
        bc_json_free(&doc);
    }
    if (st == BC_OK && (!ordinary || !base))
        st = fail(h, "PV_CAPTURE_ACTUAL_APPROVAL_REQUIRED");
    return st;
}
static BcStatus support_approval(Historical *h,const char *kind,yyjson_val *subject_value) {
    char digest[65];BcStatus st=bc_canonical_digest(h->allocator,BC_CANONICAL_WHOLE_LIFE,subject_value,"record",digest,h->error);
    size_t found=0;yyjson_arr_iter it=yyjson_arr_iter_with(get(h->capture,"record_pins"));yyjson_val *pin;
    while(st==BC_OK&&(pin=yyjson_arr_iter_next(&it))) {
        if(!is(get(pin,"definition"),"InputAcceptanceReview"))continue;
        BcJson rv={0},origin={0};st=record(h,"whole_life","InputAcceptanceReview",get(pin,"revision"),&rv);
        yyjson_val *v=yyjson_doc_get_root(rv.doc),*subject=get(v,"subject");
        if(st==BC_OK&&is(get(subject,"definition"),kind)&&bc_json_equal(get(get(subject,"revision"),"id"),get(subject_value,"id"))) {
            if(!is(get(v,"decision"),"accepted")||!is(get(get(subject,"revision"),"content_hash"),digest))st=fail(h,"PV_NUMERIC_CAPTURE_SUPPORT_REVIEW_MISMATCH");
            if(st==BC_OK)st=record(h,"whole_life","ExtensionResourceRevision",get(v,"resource_revision"),&origin);
            bool member=false;yyjson_val *a;
            const char *field=!strcmp(kind,"FactorRevision")?"factors":!strcmp(kind,"TechnicalSystem")?"systems":"delivered";
            yyjson_arr_iter rows=yyjson_arr_iter_with(get(get(yyjson_doc_get_root(origin.doc),"payload"),field));
            while((a=yyjson_arr_iter_next(&rows)))member|=bc_json_equal(a,subject_value);
            if(st==BC_OK&&!member)st=fail(h,"PV_NUMERIC_CAPTURE_SUPPORT_RESOURCE_MISMATCH");
            found++;
        }
        bc_json_free(&rv);bc_json_free(&origin);
    }
    if(st==BC_OK&&!found)st=fail(h,"PV_NUMERIC_CAPTURE_SUPPORT_REVIEW_REQUIRED");
    return st;
}
static yyjson_val *member(yyjson_val *bundle,const char *field,yyjson_val *id) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(bundle,"resource_revisions"));yyjson_val *r,*v,*found=NULL;
    while((r=yyjson_arr_iter_next(&it))) {
        yyjson_arr_iter rows=yyjson_arr_iter_with(get(get(r,"payload"),field));
        while((v=yyjson_arr_iter_next(&rows)))if(bc_json_equal(get(v,"id"),id)) {
            if(found)return NULL;
            found=v;
        }
    }
    return found;
}
BcStatus bc_pv_numeric_sources_captured_validate(PGconn *connection, BcAllocator *a,
                                                  BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                                  yyjson_val *capture, yyjson_val *snapshot,
                                                  yyjson_val *bundle, BcError *e) {
    Historical h = {
        connection, a, schemas, fs, capture, bundle, text(bundle, "workspace_id"), text(bundle, "project_id"),
        e};
    if (!connection || !a || !schemas || !fs || !snapshot || !bundle)
        return fail(&h, "PV_CAPTURE_OWNER_ARGUMENT");
    size_t count = 0;
    BcStatus st = classification(&h, &count);
    if (st != BC_OK)
        return st;
    if (!count)
        return !capture || yyjson_is_null(capture) ? BC_OK : fail(&h, "PV_CAPTURE_UNEXPECTED");
    if (!capture || yyjson_is_null(capture))
        return fail(&h, "PV_CAPTURE_REQUIRED");
    st = bc_pv_numeric_capture_validate(a, schemas, capture, e);
    PGresult *binding=NULL;
    if(st==BC_OK)st=query(&h,"SELECT 1 FROM carbon.calculation_snapshots s JOIN carbon.record_edges e "
        "ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(s.workspace_id,s.project_id,'whole_life','ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) "
        "JOIN carbon.record_edges back ON(back.workspace_id,back.project_id,back.source_namespace,back.source_kind,back.source_id,back.source_hash)="
        "(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid AND s.result_hash=$4 "
        "AND s.namespace='whole_life_inputs_0_3' AND e.relation='pv_numeric_source_capture' "
        "AND(e.target_namespace,e.target_kind,e.target_id,e.target_hash)=('base','PvNumericSnapshotCapture',$3::uuid,$5) "
        "AND back.relation='pv_numeric_snapshot' AND(back.target_namespace,back.target_kind,back.target_id,back.target_hash)="
        "('whole_life','ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash)",5,
        (const char *[]){h.workspace,h.project,text(snapshot,"id"),text(snapshot,"result_hash"),text(capture,"content_hash")},&binding);
    if(st==BC_OK&&PQntuples(binding)!=1)st=fail(&h,"PV_NUMERIC_CAPTURE_SNAPSHOT_EDGE_REQUIRED");
    PQclear(binding);
    if(st==BC_OK)st=bc_pv_numeric_validate_bundle(a,schemas,bundle,NULL,NULL,NULL,e);
    if(st==BC_OK)st=bc_pv_numeric_snapshot_check(a,schemas,capture,snapshot,e);
    if (st == BC_OK &&
        (count != yyjson_arr_size(get(capture, "checks")) ||
         !bc_json_equal(get(capture, "id"), get(snapshot, "id")) ||
         !bc_json_equal(get(capture, "snapshot_id"), get(snapshot, "id")) ||
         !bc_json_equal(get(capture, "result_hash"), get(snapshot, "result_hash")) ||
         !bc_json_equal(get(capture, "workspace_id"), get(bundle, "workspace_id")) ||
         !bc_json_equal(get(capture, "project_id"), get(bundle, "project_id")) ||
         !bc_json_equal(get(get(capture, "input_bundle"), "id"), get(bundle, "id")) ||
         !bc_json_equal(get(get(capture, "input_bundle"), "input_hash"), get(bundle, "input_hash")) ||
         !bc_json_equal(get(get(capture, "scenario_revision"), "id"),
                        get(get(bundle, "scenario_revision"), "id")) ||
         !bc_json_equal(get(get(capture, "scenario_revision"), "content_hash"),
                        get(get(bundle, "scenario_revision"), "content_hash"))))
        st = fail(&h, "PV_CAPTURE_FROZEN_BINDING_MISMATCH");
    yyjson_arr_iter checks = yyjson_arr_iter_with(get(capture, "checks"));
    yyjson_val *check;
    while (st == BC_OK && (check = yyjson_arr_iter_next(&checks))) {
        yyjson_val *resource = NULL,
                   *model = model_find(bundle, text(get(check, "model_revision"), "id"), &resource),
                   *policy = get(bundle, "policy");
        char hash[65];
        if (!model || !recognized(bundle, model))
            st = fail(&h, "PV_CAPTURE_MODEL_MISSING");
        if (st == BC_OK)
            st = bc_canonical_digest(a, BC_CANONICAL_WHOLE_LIFE, model, "record", hash, e);
        if (st == BC_OK &&
            (!is(get(get(check, "model_revision"), "content_hash"), hash) ||
             !bc_json_equal(get(get(check, "resource_revision"), "id"), get(resource, "id")) ||
             !bc_json_equal(get(get(check, "resource_revision"), "content_hash"),
                            get(resource, "content_hash")) ||
             !bc_json_equal(get(get(check, "policy_revision"), "id"), get(policy, "id")) ||
             !bc_json_equal(get(get(check, "policy_revision"), "content_hash"), get(policy, "content_hash"))))
            st = fail(&h, "PV_CAPTURE_MODEL_PIN_MISMATCH");
        yyjson_val *review_pin = find_pin(get(capture, "record_pins"), "InputReviewDecision",
                                          text(get(model, "review_ref"), "id"));
        BcJson review = {0}, ev = {0}, actual = {0};
        if (st == BC_OK && !review_pin)
            st = fail(&h, "PV_CAPTURE_REVIEW_PIN_MISSING");
        if (st == BC_OK)
            st = record(&h, "whole_life", "InputReviewDecision", get(review_pin, "revision"), &review);
        yyjson_val *refs = get(model, "evidence_refs"), *er = get(yyjson_arr_get(refs, 0), "revision");
        if (st == BC_OK &&
            (yyjson_arr_size(refs) != 1 || !bc_json_equal(refs, get(model, "use_assumption_refs"))))
            st = fail(&h, "PV_CAPTURE_EVIDENCE_PIN_MISMATCH");
        if (st == BC_OK)
            st = record(&h, "base", "Evidence", er, &ev);
        yyjson_val *source = get(check, "source");
        BcArtifact artifact = {0};
        if (st == BC_OK) {
            (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", text(source, "content_hash"));
            BcStringView length = bc_json_number(get(source, "byte_length"));
            artifact.byte_length = length.data ? strtoull(length.data, NULL, 10) : 0;
        }
        char source_length[32];
        (void)snprintf(source_length, sizeof(source_length), "%llu",
                       (unsigned long long)artifact.byte_length);
        PGresult *metadata = NULL;
        if (st == BC_OK)
            st = query(&h,
                       "SELECT 1 FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                       "AND id=$3::uuid AND sha256=$4 AND byte_length=$5::bigint AND media_type=$6",
                       6,
                       (const char *[]){h.workspace, h.project, text(source, "artifact_id"),
                                        text(source, "content_hash"), source_length, BC_PV_NUMERIC_MEDIA},
                       &metadata);
        if (st == BC_OK && PQntuples(metadata) != 1)
            st = fail(&h, "PV_CAPTURE_ARTIFACT_METADATA_MISMATCH");
        PQclear(metadata);
        BcString raw = {0};
        if (st == BC_OK)
            st = bc_artifact_read(fs, &artifact, BC_PV_SOURCE_BYTES, &raw, e);
        yyjson_val *evidence = yyjson_doc_get_root(ev.doc);
        BcStringView source_text = bc_json_string(get(evidence, "source_text"));
        if (st == BC_OK && (!is(get(evidence, "source_document_id"), text(source, "artifact_id")) ||
                            !is(get(evidence, "source_content_hash"), text(source, "content_hash")) ||
                            !is(get(get(evidence, "locator"), "kind"), "json") ||
                            !is(get(get(evidence, "locator"), "pointer"), "") || source_text.len != raw.len ||
                            memcmp(source_text.data, raw.data, raw.len)))
            st = fail(&h, "PV_CAPTURE_ORIGINAL_EVIDENCE_MISMATCH");
        if (st == BC_OK)
            st = approval(&h, model, yyjson_doc_get_root(review.doc), evidence);
        yyjson_val *document=get(check,"document"),*factor=member(bundle,"factors",get(get(document,"factor_revision"),"id")),
            *system=member(bundle,"systems",get(get(document,"technical_system_revision"),"id")),*output=NULL;
        yyjson_arr_iter rr=yyjson_arr_iter_with(get(bundle,"resource_revisions"));yyjson_val *resource_value,*row;
        while((resource_value=yyjson_arr_iter_next(&rr))) {
            yyjson_arr_iter rows=yyjson_arr_iter_with(get(get(resource_value,"payload"),"delivered"));
            while((row=yyjson_arr_iter_next(&rows)))if(bc_json_equal(get(get(row,"model_ref"),"id"),get(model,"id")))output=row;
        }
        if(st==BC_OK)st=support_approval(&h,"FactorRevision",factor);
        if(st==BC_OK)st=support_approval(&h,"TechnicalSystem",system);
        if(st==BC_OK)st=support_approval(&h,"DeliveredEnergy",output);
        BcPvSourcePin pin = {text(source, "artifact_id"), text(source, "content_hash"), artifact.byte_length};
        BcPvNumericContext ctx = {.workspace_id = h.workspace,
                                 .project_id = h.project,
                                 .model = model,
                                 .policy = policy,
                                 .resource_revision = resource,
                                 .bundle = bundle,
                                 .require_model_binding = true,
                                 .model_review = yyjson_doc_get_root(review.doc)};
        if (st == BC_OK)
            st = bc_pv_numeric_check(a, schemas, (BcStringView){raw.data, raw.len}, &pin, &ctx, NULL, &actual,
                                    e);
        if (st == BC_OK && !bc_json_equal(yyjson_doc_get_root(actual.doc), check))
            st = fail(&h, "PV_CAPTURE_ORIGINAL_RECHECK_MISMATCH");
        bc_string_free(&raw);
        bc_json_free(&actual);
        bc_json_free(&ev);
        bc_json_free(&review);
    }
    yyjson_arr_iter pins = yyjson_arr_iter_with(get(capture, "record_pins"));
    yyjson_val *pin;
    while (st == BC_OK && (pin = yyjson_arr_iter_next(&pins))) {
        BcJson value = {0};
        st = record(&h, text(pin, "namespace"), text(pin, "definition"), get(pin, "revision"), &value);
        bc_json_free(&value);
    }
    return st;
}
