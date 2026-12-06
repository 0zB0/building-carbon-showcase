#define _POSIX_C_SOURCE 200809L
#include "bc/water_cycle_sources.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WC_BYTES (16u * 1024u * 1024u)
#define WC_RECORDS 8192u
/* One adapter owns all source and review custody. Captured replay borrows the
 * already verified restore connection and executes SELECT only. */
typedef struct {
    BcStore *s;
    BcSchemaRegistry *schemas;
    BcArtifactStore *fs;
    const char *project;
    bool historical, current;
    atomic_bool *stop;
    size_t operations, artifact_bytes;
    yyjson_mut_doc *doc;
    yyjson_mut_val *pins, *heads, *artifacts;
} Custody;
static yyjson_val *f(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *str(yyjson_val *v, const char *key) {
    return cj_text(v, key);
}
static bool is(yyjson_val *v, const char *text) {
    return text && yyjson_equals_str(v, text);
}
static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return cj_error(e, status, code);
}
static BcStatus step(Custody *c, BcError *e) {
    if (c->stop && atomic_load(c->stop))
        return fail(e, BC_CANCELLED, "WATER_CYCLE_SOURCE_CANCELLED");
    if (c->operations++ >= 2000000u)
        return fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_REFERENCE_LIMIT");
    return BC_OK;
}
static BcStatus pure_step(void *context, BcError *e) {
    return step(context, e);
}
static BcStatus db(Custody *c, const char *query, int n, const char *const *parameters, PGresult **out,
                   BcError *e) {
    *out = NULL;
    BcStatus st = step(c, e);
    if (st != BC_OK)
        return st;
    if (!c->historical)
        return cj_sql(c->s, query, n, parameters, NULL, NULL, out, e);
    if (strncmp(query, "SELECT ", 7))
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_CAPTURE_QUERY");
    *out = PQexecParams(c->s->connection, query, n, NULL, parameters, NULL, NULL, 0);
    if (!*out || PQresultStatus(*out) != PGRES_TUPLES_OK) {
        PQclear(*out);
        *out = NULL;
        return fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_READ_FAILED");
    }
    return BC_OK;
}
static const char *definition(const char *kind) {
    if (!strcmp(kind, "WaterCycleModelRevision"))
        return "PreparedModel";
    if (!strcmp(kind, "WaterCycleBinding"))
        return "Binding";
    if (!strcmp(kind, "WaterCycleSnapshotCapture"))
        return "SnapshotCapture";
    return kind;
}
static const char *family(const char *ns, const char *kind) {
    if (strcmp(definition(kind), kind))
        return "water_cycle_rt";
    if (!strcmp(kind, "InputAcceptanceReview"))
        return "whole_life_rt";
    return !strcmp(ns, "base") ? "base" : "whole_life";
}
static BcCanonicalProfile canonical(const char *ns) {
    return !strcmp(ns, "base") ? BC_CANONICAL_BASE : BC_CANONICAL_WHOLE_LIFE;
}
static BcStatus hash(Custody *c, const char *ns, yyjson_val *v, char out[65], BcError *e) {
    BcStatus st = step(c, e);
    return st == BC_OK ? bc_canonical_digest(c->s->allocator, canonical(ns), v, "record", out, e) : st;
}
static BcStatus same(Custody *c, const char *ns, yyjson_val *a, yyjson_val *b, BcError *e) {
    BcString left = {0}, right = {0};
    BcStatus st = step(c, e);
    if (st == BC_OK)
        st = bc_canonical_encode(c->s->allocator, canonical(ns), a, NULL, &left, e);
    if (st == BC_OK)
        st = bc_canonical_encode(c->s->allocator, canonical(ns), b, NULL, &right, e);
    if (st == BC_OK && (left.len != right.len || memcmp(left.data, right.data, left.len)))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_RECORD_VALUE_MISMATCH");
    bc_string_free(&left);
    bc_string_free(&right);
    return st;
}
static bool pin_add(Custody *c, const char *ns, const char *kind, const char *id, const char *digest) {
    if (!c->doc || !c->pins)
        return true;
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(c->pins);
    yyjson_mut_val *v;
    while ((v = yyjson_mut_arr_iter_next(&it)))
        if (yyjson_mut_equals_str(yyjson_mut_obj_get(v, "namespace"), ns) &&
            yyjson_mut_equals_str(yyjson_mut_obj_get(v, "kind"), kind) &&
            yyjson_mut_equals_str(yyjson_mut_obj_get(v, "id"), id))
            return yyjson_mut_equals_str(yyjson_mut_obj_get(v, "content_hash"), digest);
    if (yyjson_mut_arr_size(c->pins) >= WC_RECORDS)
        return false;
    v = yyjson_mut_obj(c->doc);
    return v && cj_string(c->doc, v, "namespace", ns) && cj_string(c->doc, v, "kind", kind) &&
           cj_string(c->doc, v, "id", id) && cj_string(c->doc, v, "content_hash", digest) &&
           cj_string(c->doc, v, "hash_kind", "record") && yyjson_mut_arr_append(c->pins, v);
}
static BcStatus exact(Custody *c, const char *ns, const char *kind, const char *id, const char *digest,
                      BcJson *out, BcError *e) {
    *out = (BcJson){0};
    if (!cj_id(id) || !cj_hash(digest))
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_RECORD_PIN_INVALID");
    PGresult *r = NULL;
    BcStatus st = db(
        c,
        "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND octet_length(raw_bytes)<=16777216",
        6, (const char *[]){c->s->workspace, c->project, ns, kind, id, digest}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_RECORD_MISSING");
    if (st == BC_OK)
        st = cj_bytea(c->s, r, 0, 0, out, e);
    PQclear(r);
    yyjson_val *v = yyjson_doc_get_root(out->doc);
    char actual[65];
    if (st == BC_OK && strcmp(kind, "ExtendedCalculationSnapshotIndex") &&
        strcmp(kind, "CalculationSnapshotIndex"))
        st = bc_schema_validate(c->schemas, family(ns, kind), definition(kind), v, e);
    if (st == BC_OK)
        st = hash(c, ns, v, actual, e);
    if (st == BC_OK && (strcmp(actual, digest) || !is(f(v, "id"), id) ||
                        (f(v, "workspace_id") && !is(f(v, "workspace_id"), c->s->workspace)) ||
                        (f(v, "project_id") && !is(f(v, "project_id"), c->project))))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_RECORD_INTEGRITY");
    if (st == BC_OK && !pin_add(c, ns, kind, id, digest))
        st = fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_RECORD_LIMIT");
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static BcStatus actual(Custody *c, const char *ns, const char *kind, yyjson_val *value, BcError *e) {
    char digest[65];
    BcJson stored = {0};
    BcStatus st = hash(c, ns, value, digest, e);
    if (st == BC_OK)
        st = exact(c, ns, kind, str(value, "id"), digest, &stored, e);
    if (st == BC_OK)
        st = same(c, ns, value, yyjson_doc_get_root(stored.doc), e);
    bc_json_free(&stored);
    return st;
}
static BcStatus write_record(Custody *c, const char *ns, const char *kind, yyjson_val *v, BcError *e) {
    char digest[65];
    BcString bytes = {0};
    BcStatus st = hash(c, ns, v, digest, e);
    if (st == BC_OK)
        st = bc_schema_validate(c->schemas, family(ns, kind), definition(kind), v, e);
    if (st == BC_OK)
        st = cj_bytes(c->s->allocator, v, WC_BYTES, &bytes, e);
    BcRecordRef ref = {ns, kind, str(v, "id"), digest, "record"};
    if (st == BC_OK)
        st = bc_store_record_put(c->s, c->project, &ref, (BcStringView){bytes.data, bytes.len}, e);
    bc_string_free(&bytes);
    return st;
}
static BcStatus edge(Custody *c, const BcRecordRef *owner, const char *relation, const BcRecordRef *target,
                     bool create, BcError *e) {
    if (create)
        return bc_store_link(c->s, c->project, owner, relation, target, e);
    PGresult *r = NULL;
    BcStatus st =
        db(c,
           "SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
           "source_namespace=$3 AND source_kind=$4 AND source_id=$5::uuid AND source_hash=$6 AND relation=$7 "
           "AND target_namespace=$8 AND target_kind=$9 AND target_id=$10::uuid AND target_hash=$11",
           11,
           (const char *[]){c->s->workspace, c->project, owner->namespace_name, owner->kind, owner->id,
                            owner->hash, relation, target->namespace_name, target->kind, target->id,
                            target->hash},
           &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_SOURCE_EDGE_REQUIRED");
    PQclear(r);
    return st;
}
static BcStatus pin_edges(Custody *c, const BcRecordRef *owner, yyjson_val *pins, bool create, BcError *e) {
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *v;
    BcStatus st = BC_OK;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        BcRecordRef target = {str(v, "namespace"), str(v, "kind"), str(v, "id"), str(v, "content_hash"),
                              "record"};
        if (!strcmp(owner->namespace_name, target.namespace_name) && !strcmp(owner->kind, target.kind) &&
            !strcmp(owner->id, target.id) && !strcmp(owner->hash, target.hash))
            continue;
        st = edge(c, owner, "source", &target, create, e);
    }
    return st;
}
static BcStatus current_head(Custody *c, const char *ns, const char *slot, const char *id, BcJson *out,
                             const char *wanted_kind, BcError *e) {
    *out = (BcJson){0};
    PGresult *r = NULL;
    BcStatus st = db(c,
                     "SELECT h.record_kind,h.record_id::text,h.content_hash FROM carbon.heads h WHERE "
                     "h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace=$3 AND "
                     "h.slot_kind=$4 AND h.slot_id=$5::uuid FOR SHARE OF h",
                     5, (const char *[]){c->s->workspace, c->project, ns, slot, id}, &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || (wanted_kind && strcmp(wanted_kind, PQgetvalue(r, 0, 0)))))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_CURRENT_SOURCE_REQUIRED");
    if (st == BC_OK)
        st = exact(c, ns, PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1), PQgetvalue(r, 0, 2), out, e);
    if (st == BC_OK && c->doc && c->heads) {
        bool found = false;
        yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(c->heads);
        yyjson_mut_val *v;
        while ((v = yyjson_mut_arr_iter_next(&it)))
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(v, "namespace"), ns) &&
                yyjson_mut_equals_str(yyjson_mut_obj_get(v, "slot_kind"), slot) &&
                yyjson_mut_equals_str(yyjson_mut_obj_get(v, "slot_id"), id)) {
                found = true;
                if (!yyjson_mut_equals_str(
                        yyjson_mut_obj_get(yyjson_mut_obj_get(v, "revision"), "content_hash"),
                        PQgetvalue(r, 0, 2)))
                    st = fail(e, BC_CONFLICT, "WATER_CYCLE_CURRENT_SOURCE_CHANGED");
            }
        if (!found) {
            yyjson_mut_val *v2 = yyjson_mut_obj(c->doc), *ref = yyjson_mut_obj(c->doc);
            bool ok = v2 && ref && cj_string(c->doc, v2, "namespace", ns) &&
                      cj_string(c->doc, v2, "slot_kind", slot) && cj_string(c->doc, v2, "slot_id", id) &&
                      cj_string(c->doc, v2, "kind", PQgetvalue(r, 0, 0)) &&
                      cj_string(c->doc, ref, "id", PQgetvalue(r, 0, 1)) &&
                      cj_string(c->doc, ref, "content_hash", PQgetvalue(r, 0, 2)) &&
                      yyjson_mut_obj_add_val(c->doc, v2, "revision", ref) &&
                      yyjson_mut_arr_append(c->heads, v2);
            if (!ok)
                st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        }
    }
    PQclear(r);
    return st;
}
static BcStatus artifact(Custody *c, yyjson_val *pin, BcString *out, BcError *e) {
    if (out)
        *out = (BcString){0};
    const char *id = str(pin, "artifact_id"), *sha = str(pin, "sha256");
    if (!cj_id(id) || !cj_hash(sha))
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_ARTIFACT_PIN_INVALID");
    PGresult *r = NULL;
    const char *query =
        c->historical ? "SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts WHERE "
                        "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4"
                      : "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
                        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND "
                        "active FOR SHARE) SELECT byte_length::text,media_type,redistribution FROM "
                        "carbon.artifacts a WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
                        "id=$3::uuid AND sha256=$4 AND(visibility='workspace_members' OR EXISTS(SELECT 1 "
                        "FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a";
    BcStatus st =
        db(c, query, c->historical ? 4 : 6,
           (const char *[]){c->s->workspace, c->project, id, sha, c->s->issuer, c->s->subject}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = fail(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    BcArtifact value = {0};
    if (st == BC_OK) {
        char *end = NULL;
        unsigned long long length = strtoull(PQgetvalue(r, 0, 0), &end, 10);
        BcStringView raw = bc_json_number(f(pin, "byte_length"));
        char text[32];
        (void)snprintf(text, sizeof(text), "%llu", length);
        if (!end || *end || !length || length > WC_BYTES || raw.len != strlen(text) ||
            memcmp(raw.data, text, raw.len) || strcmp(str(pin, "media_type"), PQgetvalue(r, 0, 1)) ||
            strcmp(str(pin, "redistribution"), PQgetvalue(r, 0, 2)))
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_SOURCE_DESCRIPTOR_MISMATCH");
        if (st == BC_OK) {
            value.byte_length = (uint64_t)length;
            (void)snprintf(value.sha256, sizeof(value.sha256), "%s", sha);
        }
    }
    PQclear(r);
    bool found = false;
    if (st == BC_OK && c->artifacts) {
        yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(c->artifacts);
        yyjson_mut_val *v;
        while ((v = yyjson_mut_arr_iter_next(&it)))
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(v, "artifact_id"), id))
                found = true;
        if (!found && !yyjson_mut_arr_append(c->artifacts, yyjson_val_mut_copy(c->doc, pin)))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    }
    if (st == BC_OK && !found) {
        if (c->artifact_bytes > WC_BYTES - (size_t)value.byte_length)
            st = fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_TOTAL_SOURCE_LIMIT");
        else
            c->artifact_bytes += (size_t)value.byte_length;
    }
    if (st == BC_OK && found && !out)
        return BC_OK;
    int fd = -1;
    if (st == BC_OK && !c->fs)
        st = fail(e, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_SOURCE_STORE_REQUIRED");
    if (st == BC_OK)
        st = out ? bc_artifact_read(c->fs, &value, WC_BYTES, out, e)
                 : bc_artifact_open_verified(c->fs, &value, &fd, e);
    if (fd >= 0)
        (void)close(fd);
    return st;
}
static BcStatus evidence_source(Custody *c, yyjson_val *value, BcError *e) {
    BcStatus st = actual(c, "base", "Evidence", value, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = db(c,
                "SELECT id::text,sha256,byte_length::text,media_type,redistribution FROM carbon.artifacts "
                "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4",
                4,
                (const char *[]){c->s->workspace, c->project, str(value, "source_document_id"),
                                 str(value, "source_content_hash")},
                &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_EVIDENCE_SOURCE_MISSING");
    yyjson_mut_doc *d = cj_doc(c->s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    if (st == BC_OK &&
        (!v || !cj_string(d, v, "artifact_id", PQgetvalue(r, 0, 0)) ||
         !cj_string(d, v, "sha256", PQgetvalue(r, 0, 1)) ||
         !yyjson_mut_obj_add_val(d, v, "byte_length", yyjson_mut_rawcpy(d, PQgetvalue(r, 0, 2))) ||
         !cj_string(d, v, "media_type", PQgetvalue(r, 0, 3)) ||
         !cj_string(d, v, "redistribution", PQgetvalue(r, 0, 4))))
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    BcJson pin = {0};
    if (st == BC_OK)
        st = cj_freeze(c->s->allocator, d, v, 4096, &pin, e);
    if (st == BC_OK)
        st = artifact(c, yyjson_doc_get_root(pin.doc), NULL, e);
    bc_json_free(&pin);
    yyjson_mut_doc_free(d);
    PQclear(r);
    return st;
}
static BcStatus interpreted(Custody *c, const char *ns, yyjson_val *value, char digest[65], BcError *e) {
    yyjson_mut_doc *d = cj_doc(c->s->allocator);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, value) : NULL;
    if (v)
        yyjson_mut_obj_remove_key(v, "review_ref");
    BcJson normalized = {0};
    BcStatus st = v ? cj_freeze(c->s->allocator, d, v, WC_BYTES, &normalized, e)
                    : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = hash(c, ns, yyjson_doc_get_root(normalized.doc), digest, e);
    bc_json_free(&normalized);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus review_value(Custody *c, const char *ns, const char *kind, yyjson_val *value, yyjson_val *v,
                             BcError *e) {
    char digest[65], meaning[65];
    BcStatus st = hash(c, ns, value, digest, e);
    if (st == BC_OK)
        st = interpreted(c, ns, value, meaning, e);
    if (st == BC_OK && !is(f(v, "decision"), "accepted"))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_CURRENT_REVIEW_REQUIRED");
    if (st == BC_OK && !strcmp(kind, "Evidence")) {
        if (!is(f(v, "subject_id"), str(value, "id")) || !is(f(v, "subject_type"), "evidence_anchor") ||
            !is(f(v, "interpreted_value_hash"), digest) || yyjson_arr_size(f(v, "dependency_hashes")) != 1 ||
            !is(yyjson_arr_get(f(v, "dependency_hashes"), 0), str(value, "source_content_hash")))
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_CURRENT_EVIDENCE_REVIEW_REQUIRED");
    } else if (st == BC_OK && f(v, "subject")) {
        yyjson_val *subject = f(v, "subject");
        if (!is(f(subject, "namespace"), ns) || !is(f(subject, "definition"), kind) ||
            !is(f(f(subject, "revision"), "id"), str(value, "id")) ||
            !is(f(f(subject, "revision"), "content_hash"), digest) ||
            !is(f(v, "interpreted_value_hash"), meaning))
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_CURRENT_INPUT_REVIEW_REQUIRED");
    } else if (st == BC_OK) {
        yyjson_val *subject = f(v, "reviewed_subject");
        if (!is(f(subject, "definition"), kind) || !is(f(subject, "id"), str(value, "id")) ||
            !is(f(v, "interpreted_value_hash"), meaning))
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_CURRENT_INPUT_REVIEW_REQUIRED");
    }
    if (st == BC_OK && !strcmp(kind, "WaterCycleModelRevision")) {
        yyjson_val *container = f(v, "resource_revision"), *dependencies = f(v, "dependency_hashes");
        const char *required[] = {str(value, "model_input_hash"),
                                  str(f(value, "root_evidence"), "content_hash"),
                                  str(f(value, "source_artifact"), "sha256")};
        if (!is(f(container, "id"), str(value, "id")) || !is(f(container, "content_hash"), digest))
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_MODEL_REVIEW_CONTAINER_REQUIRED");
        for (size_t i = 0; st == BC_OK && i < 3; ++i) {
            bool found = false;
            yyjson_arr_iter it = yyjson_arr_iter_with(dependencies);
            yyjson_val *dependency;
            while ((dependency = yyjson_arr_iter_next(&it)))
                if (is(dependency, required[i]))
                    found = true;
            if (!found)
                st = fail(e, BC_CONFLICT, "WATER_CYCLE_MODEL_REVIEW_DEPENDENCY_REQUIRED");
        }
    }
    return st;
}
static BcStatus review(Custody *c, const char *ns, const char *kind, yyjson_val *value, BcJson *out,
                       BcError *e) {
    *out = (BcJson){0};
    char slot[128];
    (void)snprintf(slot, sizeof(slot), "review.%s", kind);
    const char *review_ns =
        !strcmp(ns, "base") && strcmp(kind, "WaterCycleModelRevision") ? "base" : "whole_life";
    BcStatus st = current_head(c, review_ns, slot, str(value, "id"), out, NULL, e);
    if (st == BC_OK)
        st = review_value(c, ns, kind, value, yyjson_doc_get_root(out->doc), e);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static BcStatus reviewed(Custody *c, const char *ns, const char *kind, yyjson_val *value, BcError *e) {
    BcJson v = {0};
    BcStatus st = review(c, ns, kind, value, &v, e);
    bc_json_free(&v);
    return st;
}
static BcStatus resource(Custody *c, const char *type, BcJson *out, BcError *e) {
    char slot[128];
    (void)snprintf(slot, sizeof(slot), "resource.%s", type);
    BcStatus st = current_head(c, "whole_life", slot, c->project, out, "ExtensionResourceRevision", e);
    if (st == BC_OK && !is(f(yyjson_doc_get_root(out->doc), "resource_type"), type))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_RESOURCE_TYPE_MISMATCH");
    return st;
}
static yyjson_val *find(yyjson_val *array, const char *id) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v, *found = NULL;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(f(v, "id"), id)) {
            if (found)
                return NULL;
            found = v;
        }
    return found;
}
static BcStatus evidence_refs(Custody *c, yyjson_val *v, yyjson_mut_val *array, size_t depth, BcError *e) {
    BcStatus st = step(c, e);
    if (st != BC_OK || !v)
        return st;
    if (depth > 64)
        return fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_REFERENCE_DEPTH");
    if (yyjson_is_obj(v) && is(f(v, "definition"), "Evidence") && f(v, "revision")) {
        yyjson_val *ref = f(v, "revision");
        yyjson_mut_arr_iter prior = yyjson_mut_arr_iter_with(array);
        yyjson_mut_val *known;
        while ((known = yyjson_mut_arr_iter_next(&prior))) {
            if (!yyjson_mut_equals_str(yyjson_mut_obj_get(known, "id"), str(ref, "id")))
                continue;
            return yyjson_mut_equals_str(yyjson_mut_obj_get(known, "content_hash"), str(ref, "content_hash"))
                       ? BC_OK
                       : fail(e, BC_CONFLICT, "WATER_CYCLE_EVIDENCE_PIN_MISMATCH");
        }
        BcJson ev = {0};
        st = exact(c, "base", "Evidence", str(ref, "id"), str(ref, "content_hash"), &ev, e);
        if (st == BC_OK)
            st = evidence_source(c, yyjson_doc_get_root(ev.doc), e);
        if (st == BC_OK && c->current)
            st = reviewed(c, "base", "Evidence", yyjson_doc_get_root(ev.doc), e);
        bool found = false;
        yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(array);
        yyjson_mut_val *row;
        while ((row = yyjson_mut_arr_iter_next(&it)))
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(row, "id"), str(ref, "id")))
                found = true;
        if (st == BC_OK && !found &&
            !yyjson_mut_arr_append(array, yyjson_val_mut_copy(c->doc, yyjson_doc_get_root(ev.doc))))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        bc_json_free(&ev);
        return st;
    }
    if (yyjson_is_obj(v)) {
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while (st == BC_OK && (key = yyjson_obj_iter_next(&it)))
            st = evidence_refs(c, yyjson_obj_iter_get_val(key), array, depth + 1, e);
    } else if (yyjson_is_arr(v)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *row;
        while (st == BC_OK && (row = yyjson_arr_iter_next(&it)))
            st = evidence_refs(c, row, array, depth + 1, e);
    }
    return st;
}
static BcStatus collect_create(Custody *c, BcError *e) {
    c->doc = cj_doc(c->s->allocator);
    c->pins = c->doc ? yyjson_mut_arr(c->doc) : NULL;
    c->heads = c->doc ? yyjson_mut_arr(c->doc) : NULL;
    c->artifacts = c->doc ? yyjson_mut_arr(c->doc) : NULL;
    c->artifact_bytes = 0;
    return c->pins && c->heads && c->artifacts ? BC_OK : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
}
static BcStatus seal(Custody *c, yyjson_mut_doc *d, yyjson_mut_val *v, const char *ns, const char *kind,
                     BcJson *out, BcError *e) {
    BcJson tmp = {0};
    BcStatus st = cj_freeze(c->s->allocator, d, v, WC_BYTES, &tmp, e);
    char digest[65];
    if (st == BC_OK)
        st = hash(c, ns, yyjson_doc_get_root(tmp.doc), digest, e);
    bc_json_free(&tmp);
    if (st == BC_OK && !cj_string(d, v, "content_hash", digest))
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = cj_freeze(c->s->allocator, d, v, WC_BYTES, out, e);
    if (st == BC_OK)
        st = bc_schema_validate(c->schemas, family(ns, kind), definition(kind), yyjson_doc_get_root(out->doc),
                                e);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static bool metadata(Custody *c, yyjson_mut_doc *d, yyjson_mut_val *v, const BcWaterCycleMetadata *m) {
    return m && cj_id(m->id) && m->created_at && m->created_by && cj_string(d, v, "id", m->id) &&
           cj_string(d, v, "workspace_id", c->s->workspace) && cj_string(d, v, "project_id", c->project) &&
           cj_string(d, v, "created_at", m->created_at) && cj_string(d, v, "created_by", m->created_by);
}
static BcStatus authorized(BcStore *s, const char *project, BcError *e) {
    return s && s->authorized && s->in_transaction && cj_id(project)
               ? BC_OK
               : fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
}
static BcStatus selected(Custody *c, const char *ns, const char *kind, yyjson_val *rows, yyjson_val *ref,
                         yyjson_val **out, BcError *e) {
    *out = find(rows, str(ref, "id"));
    char digest[65];
    BcStatus st =
        *out ? hash(c, ns, *out, digest, e) : fail(e, BC_CONFLICT, "WATER_CYCLE_SELECTED_RECORD_REQUIRED");
    if (st == BC_OK && strcmp(digest, str(ref, "content_hash")))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_SELECTED_RECORD_CHANGED");
    if (st == BC_OK)
        st = actual(c, ns, kind, *out, e);
    return st;
}
static BcStatus model_originals(Custody *c, yyjson_val *model, bool create_edges, BcError *e) {
    BcWaterCycleLimits limits = bc_water_cycle_limits();
    limits.step = pure_step;
    limits.step_context = c;
    BcStatus st = bc_water_cycle_prepared_validate(c->s->allocator, c->schemas, model, &limits, e);
    const char *names[] = {"context_project", "profile", "policy", "building_description"};
    const char *kinds[] = {"Project", "MethodologyProfileRevision", "ExtensionPolicy", "BuildingDescription"};
    for (size_t i = 0; st == BC_OK && i < 4; ++i)
        st = actual(c, i < 2 ? "base" : "whole_life", kinds[i], f(model, names[i]), e);
    BcString raw = {0};
    if (st == BC_OK)
        st = artifact(c, f(model, "source_artifact"), &raw, e);
    BcStringView embedded = bc_json_string(f(f(model, "root_evidence"), "source_text"));
    if (st == BC_OK && (raw.len != embedded.len || memcmp(raw.data, embedded.data, raw.len)))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_SOURCE_BYTES_MISMATCH");
    bc_string_free(&raw);
    if (st == BC_OK)
        st = evidence_source(c, f(model, "root_evidence"), e);
    yyjson_arr_iter evs = yyjson_arr_iter_with(f(model, "support_evidence"));
    yyjson_val *ev;
    while (st == BC_OK && (ev = yyjson_arr_iter_next(&evs)))
        st = evidence_source(c, ev, e);
    yyjson_arr_iter factors = yyjson_arr_iter_with(f(model, "factor_records"));
    yyjson_val *factor;
    while (st == BC_OK && (factor = yyjson_arr_iter_next(&factors)))
        st = actual(c, "whole_life", "FactorRevision", factor, e);
    if (st == BC_OK && c->current) {
        st = reviewed(c, "base", "Evidence", f(model, "root_evidence"), e);
        evs = yyjson_arr_iter_with(f(model, "support_evidence"));
        while (st == BC_OK && (ev = yyjson_arr_iter_next(&evs)))
            st = reviewed(c, "base", "Evidence", ev, e);
        factors = yyjson_arr_iter_with(f(model, "factor_records"));
        while (st == BC_OK && (factor = yyjson_arr_iter_next(&factors)))
            st = reviewed(c, "whole_life", "FactorRevision", factor, e);
        if (st == BC_OK)
            st = reviewed(c, "whole_life", "BuildingDescription", f(model, "building_description"), e);
    }
    if (st == BC_OK && c->pins) {
        BcJson pins = {0};
        st = cj_freeze(c->s->allocator, c->doc, c->pins, WC_BYTES, &pins, e);
        BcRecordRef owner = {"base", "WaterCycleModelRevision", str(model, "id"), str(model, "content_hash"),
                             "record"};
        if (st == BC_OK)
            st = pin_edges(c, &owner, yyjson_doc_get_root(pins.doc), create_edges, e);
        bc_json_free(&pins);
    }
    return st;
}
static BcStatus lookup(Custody *c, const char *kind, const char *id, BcJson *out, char project[37],
                       BcError *e) {
    *out = (BcJson){0};
    PGresult *r = NULL;
    if (!cj_id(id))
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_ID_INVALID");
    BcStatus st = cj_sql(c->s,
                         "SELECT project_id::text,content_hash FROM carbon.records WHERE "
                         "workspace_id=$1::uuid AND namespace='base' AND kind=$2 AND id=$3::uuid AND "
                         "octet_length(raw_bytes)<=16777216 ORDER BY project_id LIMIT 2",
                         3, (const char *[]){c->s->workspace, kind, id}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_RECORD_NOT_FOUND");
    if (st == BC_OK) {
        (void)snprintf(project, 37, "%s", PQgetvalue(r, 0, 0));
        c->project = project;
        st = exact(c, "base", kind, id, PQgetvalue(r, 0, 1), out, e);
    }
    PQclear(r);
    return st;
}
BcStatus bc_water_cycle_model_prepare(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                      const char *project, yyjson_val *input, const BcWaterCycleMetadata *m,
                                      BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    BcStatus st = authorized(s, project, e);
    if (st != BC_OK || !out || !schemas || !fs || !m || !cj_id(m->id))
        return st != BC_OK ? st : fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
    if (st == BC_OK)
        st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "water_cycle_rt", "PrepareInput", input, e);
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .project = project, .current = true};
    if (st == BC_OK)
        st = collect_create(&c, e);
    BcJson current = {0}, profile = {0}, policy = {0}, models = {0}, context = {0}, document = {0};
    if (st == BC_OK)
        st = current_head(&c, "base", "project", project, &current, "Project", e);
    yyjson_val *cv = yyjson_doc_get_root(current.doc), *expected = f(input, "source_project"),
               *ref = f(input, "profile_revision");
    if (st == BC_OK &&
        (!is(f(cv, "id"), str(expected, "id")) || !is(f(cv, "content_hash"), str(expected, "content_hash"))))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_STALE_PROJECT");
    if (st == BC_OK)
        st = exact(&c, "base", "MethodologyProfileRevision", str(ref, "id"), str(ref, "content_hash"),
                   &profile, e);
    ref = f(input, "policy_revision");
    if (st == BC_OK)
        st = exact(&c, "whole_life", "ExtensionPolicy", str(ref, "id"), str(ref, "content_hash"), &policy, e);
    if (st == BC_OK)
        st = resource(&c, "operational_models", &models, e);
    if (st == BC_OK)
        st = resource(&c, "project_context", &context, e);
    yyjson_val *building = NULL;
    if (st == BC_OK)
        st = selected(&c, "whole_life", "BuildingDescription",
                      f(f(yyjson_doc_get_root(models.doc), "payload"), "buildings"),
                      f(input, "building_description_revision"), &building, e);
    if (st == BC_OK)
        st = reviewed(&c, "whole_life", "BuildingDescription", building, e);
    BcString original = {0};
    if (st == BC_OK)
        st = artifact(&c, f(input, "source_artifact"), &original, e);
    if (st == BC_OK && original.len > BC_WATER_CYCLE_SOURCE_BYTES)
        st = fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_SOURCE_BYTE_LIMIT");
    if (st == BC_OK)
        st = bc_json_parse(s->allocator, original.data, original.len, NULL, &document, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "water_cycle_rt", "SourceDocument",
                                yyjson_doc_get_root(document.doc), e);
    yyjson_mut_val *evs = c.doc ? yyjson_mut_arr(c.doc) : NULL;
    if (st == BC_OK && !evs)
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = evidence_refs(&c, yyjson_doc_get_root(document.doc), evs, 0, e);
    if (st == BC_OK)
        st = evidence_refs(&c, building, evs, 0, e);
    yyjson_val *factors = f(f(yyjson_doc_get_root(context.doc), "payload"), "factors");
    yyjson_mut_val *used_factors = c.doc ? yyjson_mut_arr(c.doc) : NULL;
    const char *arrays[] = {"external_inflows", "wastewater_outfalls"};
    for (size_t i = 0; st == BC_OK && i < 2; ++i) {
        yyjson_arr_iter it = yyjson_arr_iter_with(f(yyjson_doc_get_root(document.doc), arrays[i]));
        yyjson_val *port;
        while (st == BC_OK && (port = yyjson_arr_iter_next(&it))) {
            yyjson_val *factor = NULL;
            st =
                selected(&c, "whole_life", "FactorRevision", factors, f(port, "factor_revision"), &factor, e);
            if (st == BC_OK)
                st = reviewed(&c, "whole_life", "FactorRevision", factor, e);
            if (st == BC_OK)
                st = evidence_refs(&c, factor, evs, 0, e);
            bool found = false;
            yyjson_mut_arr_iter fi = yyjson_mut_arr_iter_with(used_factors);
            yyjson_mut_val *old;
            while ((old = yyjson_mut_arr_iter_next(&fi)))
                if (yyjson_mut_equals_str(yyjson_mut_obj_get(old, "id"), str(factor, "id")))
                    found = true;
            if (st == BC_OK && !found &&
                !yyjson_mut_arr_append(used_factors, yyjson_val_mut_copy(c.doc, factor)))
                st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        }
    }
    BcJson evidence_doc = {0}, factor_doc = {0};
    if (st == BC_OK)
        st = cj_freeze(s->allocator, c.doc, evs, WC_BYTES, &evidence_doc, e);
    if (st == BC_OK)
        st = cj_freeze(s->allocator, c.doc, used_factors, WC_BYTES, &factor_doc, e);
    yyjson_val *source = f(input, "source_artifact");
    BcStringView n = bc_json_number(f(source, "byte_length"));
    char length[32] = {0};
    if (n.len && n.len < sizeof(length))
        memcpy(length, n.data, n.len);
    BcWaterCycleContext pure = {.id = m ? m->id : NULL,
                                .workspace_id = s->workspace,
                                .project_id = project,
                                .created_at = m ? m->created_at : NULL,
                                .created_by = m ? m->created_by : NULL,
                                .project_revision = cv,
                                .profile = yyjson_doc_get_root(profile.doc),
                                .policy = yyjson_doc_get_root(policy.doc),
                                .building_description = building,
                                .factors = yyjson_doc_get_root(factor_doc.doc),
                                .support_evidence = yyjson_doc_get_root(evidence_doc.doc),
                                .source = {str(source, "artifact_id"), str(source, "sha256"),
                                           str(source, "media_type"), str(source, "redistribution"),
                                           strtoull(length, NULL, 10)}};
    BcWaterCycleLimits limits = bc_water_cycle_limits();
    limits.step = pure_step;
    limits.step_context = &c;
    if (st == BC_OK)
        st = bc_water_cycle_prepare(s->allocator, schemas, (BcStringView){original.data, original.len}, &pure,
                                    &limits, out, e);
    yyjson_val *model = yyjson_doc_get_root(out ? out->doc : NULL);
    if (st == BC_OK)
        st = write_record(&c, "base", "Evidence", f(model, "root_evidence"), e);
    if (st == BC_OK)
        st = write_record(&c, "base", "WaterCycleModelRevision", model, e);
    if (st == BC_OK && !pin_add(&c, "base", "Evidence", str(f(model, "root_evidence"), "id"),
                                str(f(model, "root_evidence"), "content_hash")))
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    BcJson pins = {0};
    if (st == BC_OK)
        st = cj_freeze(s->allocator, c.doc, c.pins, WC_BYTES, &pins, e);
    BcRecordRef owner = {"base", "WaterCycleModelRevision", str(model, "id"), str(model, "content_hash"),
                         "record"};
    if (st == BC_OK)
        st = pin_edges(&c, &owner, yyjson_doc_get_root(pins.doc), true, e);
    bc_json_free(&pins);
    bc_json_free(&factor_doc);
    bc_json_free(&evidence_doc);
    bc_json_free(&document);
    bc_string_free(&original);
    bc_json_free(&context);
    bc_json_free(&models);
    bc_json_free(&policy);
    bc_json_free(&profile);
    bc_json_free(&current);
    yyjson_mut_doc_free(c.doc);
    if (st != BC_OK && out)
        bc_json_free(out);
    return st;
}
BcStatus bc_water_cycle_model_get(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *id,
                                  BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || !out)
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
    char project[37] = {0};
    Custody c = {.s = s, .schemas = schemas, .fs = fs};
    BcStatus st = collect_create(&c, e);
    if (st == BC_OK)
        st = lookup(&c, "WaterCycleModelRevision", id, out, project, e);
    if (st == BC_OK)
        st = model_originals(&c, yyjson_doc_get_root(out->doc), false, e);
    yyjson_mut_doc_free(c.doc);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static bool includes_pin(yyjson_val *pins, const char *ns, const char *kind, const char *id,
                         const char *digest) {
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(f(v, "namespace"), ns) && is(f(v, "kind"), kind) && is(f(v, "id"), id) &&
            is(f(v, "content_hash"), digest))
            return true;
    return false;
}
static BcStatus evidence_review_choices(Custody *c, yyjson_val *model, yyjson_val *choices, BcError *e) {
    yyjson_mut_val *expected = c->doc ? yyjson_mut_arr(c->doc) : NULL;
    BcStatus st = expected ? BC_OK : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    size_t count = yyjson_arr_size(f(model, "support_evidence")) + 1;
    for (size_t i = 0; st == BC_OK && i < count; ++i) {
        yyjson_val *ev = i ? yyjson_arr_get(f(model, "support_evidence"), i - 1) : f(model, "root_evidence");
        BcJson rv = {0};
        st = review(c, "base", "Evidence", ev, &rv, e);
        yyjson_val *v = yyjson_doc_get_root(rv.doc);
        char review_hash[65];
        if (st == BC_OK)
            st = hash(c, "base", v, review_hash, e);
        bool found = false;
        yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(expected);
        yyjson_mut_val *old;
        while ((old = yyjson_mut_arr_iter_next(&it)))
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(old, "id"), str(v, "id")))
                found = true;
        if (st == BC_OK && !found) {
            yyjson_mut_val *pin = yyjson_mut_obj(c->doc);
            if (!pin || !cj_string(c->doc, pin, "id", str(v, "id")) ||
                !cj_string(c->doc, pin, "content_hash", review_hash) || !yyjson_mut_arr_append(expected, pin))
                st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        }
        bc_json_free(&rv);
    }
    if (st == BC_OK && yyjson_arr_size(choices) != yyjson_mut_arr_size(expected))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_EXPLICIT_EVIDENCE_REVIEW_CHOICES_REQUIRED");
    yyjson_mut_arr_iter ei = yyjson_mut_arr_iter_with(expected);
    yyjson_mut_val *v;
    while (st == BC_OK && (v = yyjson_mut_arr_iter_next(&ei))) {
        size_t matches = 0;
        yyjson_arr_iter it = yyjson_arr_iter_with(choices);
        yyjson_val *choice;
        while ((choice = yyjson_arr_iter_next(&it)))
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(v, "id"), str(choice, "id")) &&
                yyjson_mut_equals_str(yyjson_mut_obj_get(v, "content_hash"), str(choice, "content_hash")))
                ++matches;
        if (matches != 1)
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_EXPLICIT_EVIDENCE_REVIEW_CHOICES_REQUIRED");
    }
    return st;
}
BcStatus bc_water_cycle_model_review(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                     const char *project, const char *id, yyjson_val *input,
                                     const BcWaterCycleMetadata *m, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    BcStatus st = authorized(s, project, e);
    if (st != BC_OK || !out || !schemas || !fs || !m || !cj_id(m->id))
        return st != BC_OK ? st : fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
    if (st == BC_OK)
        st = bc_store_require_role(s, BC_ROLE_REVIEWER, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "water_cycle_rt", "ReviewInput", input, e);
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .project = project, .current = true};
    if (st == BC_OK)
        st = collect_create(&c, e);
    BcJson model = {0};
    yyjson_val *wanted = f(input, "model_revision");
    if (st == BC_OK && strcmp(id, str(wanted, "id")))
        st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_MODEL_ID_MISMATCH");
    if (st == BC_OK)
        st = exact(&c, "base", "WaterCycleModelRevision", id, str(wanted, "content_hash"), &model, e);
    yyjson_val *mv = yyjson_doc_get_root(model.doc);
    /* The preparation has immutable source edges; current approval pins are
     * collected separately and never required to exist on the old preparation. */
    if (st == BC_OK) {
        c.current = false;
        st = model_originals(&c, mv, false, e);
        c.current = true;
    }
    if (st == BC_OK)
        st = evidence_review_choices(&c, mv, f(input, "accepted_evidence_review_revisions"), e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *subject = d ? yyjson_mut_obj(d) : NULL,
                   *ref = d ? yyjson_mut_obj(d) : NULL, *actor = d ? yyjson_mut_obj(d) : NULL,
                   *deps = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && subject && ref && actor && deps && metadata(&c, d, v, m) &&
              cj_string(d, subject, "namespace", "base") &&
              cj_string(d, subject, "definition", "WaterCycleModelRevision") && cj_string(d, ref, "id", id) &&
              cj_string(d, ref, "content_hash", str(mv, "content_hash")) &&
              yyjson_mut_obj_add_val(d, subject, "revision", ref) &&
              yyjson_mut_obj_add_val(d, v, "subject", subject) &&
              cj_string(d, v, "interpreted_value_hash", str(mv, "content_hash")) &&
              cj_string(d, v, "decision", "accepted") && cj_string(d, actor, "issuer", s->issuer) &&
              cj_string(d, actor, "subject", s->subject) && yyjson_mut_obj_add_val(d, v, "actor", actor) &&
              cj_string(d, v, "operation", "accept_whole_life_resource_input") &&
              cj_copy(d, v, "reason", f(input, "reason"));
    if (ok)
        ok = yyjson_mut_arr_add_strcpy(d, deps, str(mv, "model_input_hash")) &&
             yyjson_mut_arr_add_strcpy(d, deps, str(f(mv, "root_evidence"), "content_hash")) &&
             yyjson_mut_arr_add_strcpy(d, deps, str(f(mv, "source_artifact"), "sha256")) &&
             yyjson_mut_obj_add_val(d, v, "dependency_hashes", deps);
    yyjson_mut_val *container = d ? yyjson_mut_obj(d) : NULL;
    ok = ok && container && cj_string(d, container, "id", id) &&
         cj_string(d, container, "content_hash", str(mv, "content_hash")) &&
         yyjson_mut_obj_add_val(d, v, "resource_revision", container);
    if (st == BC_OK)
        st = ok ? seal(&c, d, v, "whole_life", "InputAcceptanceReview", out, e)
                : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    yyjson_val *rv = yyjson_doc_get_root(out ? out->doc : NULL);
    if (st == BC_OK)
        st = write_record(&c, "whole_life", "InputAcceptanceReview", rv, e);
    BcRecordRef review_ref = {"whole_life", "InputAcceptanceReview", str(rv, "id"), str(rv, "content_hash"),
                              "record"},
                model_ref = {"base", "WaterCycleModelRevision", id, str(mv, "content_hash"), "record"};
    if (st == BC_OK)
        st = edge(&c, &review_ref, "subject", &model_ref, true, e);
    PGresult *rows = NULL;
    if (st == BC_OK)
        st = db(&c,
                "SELECT record_kind,record_id::text,content_hash FROM carbon.heads WHERE "
                "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='whole_life' AND "
                "slot_kind='review.WaterCycleModelRevision' AND slot_id=$3::uuid FOR UPDATE",
                3, (const char *[]){s->workspace, project, id}, &rows, e);
    BcRecordRef old = {"whole_life", NULL, NULL, NULL, "record"};
    bool found = st == BC_OK && PQntuples(rows) == 1;
    if (found) {
        old.kind = PQgetvalue(rows, 0, 0);
        old.id = PQgetvalue(rows, 0, 1);
        old.hash = PQgetvalue(rows, 0, 2);
    }
    BcSlot slot = {"whole_life", "review.WaterCycleModelRevision", id};
    if (st == BC_OK)
        st = bc_store_head_cas(s, project, &slot, found ? &old : NULL, &review_ref, e);
    PQclear(rows);
    yyjson_mut_doc_free(d);
    bc_json_free(&model);
    yyjson_mut_doc_free(c.doc);
    if (st != BC_OK && out)
        bc_json_free(out);
    return st;
}
static BcStatus projected(Custody *c, yyjson_val *candidate, yyjson_val *accepted, BcError *e) {
    if (!is(f(accepted, "review_state"), "accepted"))
        return fail(e, BC_CONFLICT, "WATER_CYCLE_WATER_REVIEW_REQUIRED");
    yyjson_mut_doc *d = cj_doc(c->s->allocator);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, accepted) : NULL;
    bool ok = v && yyjson_mut_obj_put(v, yyjson_mut_str(d, "review_state"), yyjson_mut_str(d, "candidate"));
    BcJson copy = {0};
    BcStatus st = ok ? cj_freeze(c->s->allocator, d, v, WC_BYTES, &copy, e)
                     : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = same(c, "whole_life", candidate, yyjson_doc_get_root(copy.doc), e);
    bc_json_free(&copy);
    yyjson_mut_doc_free(d);
    return st;
}
static bool review_kind(const char *kind) {
    return !strcmp(kind, "ReviewDecision") || !strcmp(kind, "InputAcceptanceReview") ||
           !strcmp(kind, "InputReviewDecision");
}
static BcStatus captured_review_required(Custody *c, yyjson_val *binding, const char *ns, const char *kind,
                                         yyjson_val *value, BcError *e) {
    char slot[128];
    (void)snprintf(slot, sizeof(slot), "review.%s", kind);
    const char *review_ns = !strcmp(kind, "Evidence") ? "base" : "whole_life";
    yyjson_val *found = NULL, *head;
    yyjson_arr_iter it = yyjson_arr_iter_with(f(binding, "current_heads"));
    while ((head = yyjson_arr_iter_next(&it)))
        if (is(f(head, "namespace"), review_ns) && is(f(head, "slot_kind"), slot) &&
            is(f(head, "slot_id"), str(value, "id"))) {
            if (found)
                return fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_REVIEW_AMBIGUOUS");
            found = head;
        }
    if (!found || !review_kind(str(found, "kind")) ||
        (!strcmp(kind, "WaterCycleModelRevision") && strcmp(str(found, "kind"), "InputAcceptanceReview")))
        return fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_REVIEW_REQUIRED");
    yyjson_val *ref = f(found, "revision");
    BcJson record = {0};
    if (!includes_pin(f(binding, "record_pins"), review_ns, str(found, "kind"), str(ref, "id"),
                      str(ref, "content_hash")))
        return fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_REVIEW_PIN_REQUIRED");
    BcStatus st =
        exact(c, review_ns, str(found, "kind"), str(ref, "id"), str(ref, "content_hash"), &record, e);
    if (st == BC_OK)
        st = review_value(c, ns, kind, value, yyjson_doc_get_root(record.doc), e);
    bc_json_free(&record);
    return st;
}
static BcStatus merge_collected(Custody *target, Custody *source, BcError *e) {
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(source->pins);
    yyjson_mut_val *pin;
    while ((pin = yyjson_mut_arr_iter_next(&it)))
        if (!pin_add(target, yyjson_mut_get_str(yyjson_mut_obj_get(pin, "namespace")),
                     yyjson_mut_get_str(yyjson_mut_obj_get(pin, "kind")),
                     yyjson_mut_get_str(yyjson_mut_obj_get(pin, "id")),
                     yyjson_mut_get_str(yyjson_mut_obj_get(pin, "content_hash"))))
            return fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_RECORD_LIMIT");
    BcJson artifacts = {0};
    BcStatus st = cj_freeze(target->s->allocator, source->doc, source->artifacts, WC_BYTES, &artifacts, e);
    yyjson_arr_iter sources = yyjson_arr_iter_with(yyjson_doc_get_root(artifacts.doc));
    yyjson_val *value;
    while (st == BC_OK && (value = yyjson_arr_iter_next(&sources)))
        st = artifact(target, value, NULL, e);
    bc_json_free(&artifacts);
    return st;
}
static BcStatus explicit_reviews(Custody *c, yyjson_val *choices, BcError *e) {
    size_t expected = 0;
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(c->pins);
    yyjson_mut_val *v;
    while ((v = yyjson_mut_arr_iter_next(&it))) {
        const char *kind = yyjson_mut_get_str(yyjson_mut_obj_get(v, "kind"));
        if (!kind || !review_kind(kind))
            continue;
        ++expected;
        size_t matches = 0;
        yyjson_arr_iter ci = yyjson_arr_iter_with(choices);
        yyjson_val *choice;
        while ((choice = yyjson_arr_iter_next(&ci)))
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(v, "namespace"), str(choice, "namespace")) &&
                yyjson_mut_equals_str(yyjson_mut_obj_get(v, "kind"), str(choice, "kind")) &&
                yyjson_mut_equals_str(yyjson_mut_obj_get(v, "id"), str(choice, "id")) &&
                yyjson_mut_equals_str(yyjson_mut_obj_get(v, "content_hash"), str(choice, "content_hash")))
                ++matches;
        if (matches != 1)
            return fail(e, BC_CONFLICT, "WATER_CYCLE_EXPLICIT_REVIEW_CHOICES_REQUIRED");
    }
    return expected == yyjson_arr_size(choices)
               ? BC_OK
               : fail(e, BC_CONFLICT, "WATER_CYCLE_EXPLICIT_REVIEW_CHOICES_REQUIRED");
}
static BcStatus artifact_set(Custody *c, yyjson_mut_doc *doc, yyjson_mut_val *expected,
                             yyjson_val *actual_sources, const char *code, BcError *e) {
    BcJson frozen_sources = {0};
    BcStatus st = cj_freeze(c->s->allocator, doc, expected, WC_BYTES, &frozen_sources, e);
    yyjson_val *required = yyjson_doc_get_root(frozen_sources.doc);
    if (st == BC_OK && yyjson_arr_size(required) != yyjson_arr_size(actual_sources))
        st = fail(e, BC_STORAGE_FAILURE, code);
    yyjson_arr_iter it = yyjson_arr_iter_with(required);
    yyjson_val *source;
    while (st == BC_OK && (source = yyjson_arr_iter_next(&it))) {
        st = step(c, e);
        yyjson_val *found = NULL, *candidate;
        yyjson_arr_iter ai = yyjson_arr_iter_with(actual_sources);
        while (st == BC_OK && (candidate = yyjson_arr_iter_next(&ai))) {
            st = step(c, e);
            if (is(f(candidate, "artifact_id"), str(source, "artifact_id"))) {
                if (found) {
                    st = fail(e, BC_STORAGE_FAILURE, code);
                    break;
                }
                found = candidate;
            }
        }
        if (st == BC_OK && !found)
            st = fail(e, BC_STORAGE_FAILURE, code);
        if (st == BC_OK)
            st = same(c, "base", source, found, e);
    }
    bc_json_free(&frozen_sources);
    return st;
}
static BcStatus binding_originals(Custody *c, yyjson_val *binding, BcError *e) {
    BcStatus st = bc_schema_validate(c->schemas, "water_cycle_rt", "Binding", binding, e);
    char digest[65];
    if (st == BC_OK)
        st = hash(c, "base", binding, digest, e);
    if (st == BC_OK &&
        (!is(f(binding, "content_hash"), digest) || !is(f(binding, "workspace_id"), c->s->workspace) ||
         !is(f(binding, "project_id"), c->project)))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BINDING_SEAL_MISMATCH");
    yyjson_val *pins = f(binding, "record_pins"), *ref = f(binding, "prepared_model_revision");
    BcJson model = {0};
    if (st == BC_OK &&
        !includes_pin(pins, "base", "WaterCycleModelRevision", str(ref, "id"), str(ref, "content_hash")))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BINDING_MODEL_PIN_REQUIRED");
    if (st == BC_OK)
        st = exact(c, "base", "WaterCycleModelRevision", str(ref, "id"), str(ref, "content_hash"), &model, e);
    yyjson_val *mv = yyjson_doc_get_root(model.doc);
    /* Verify only the model's own immutable dependencies, not the enclosing
     * Binding's additional current review/resource records. */
    Custody own = *c;
    own.current = false;
    own.doc = NULL;
    own.pins = NULL;
    own.heads = NULL;
    own.artifacts = NULL;
    if (st == BC_OK)
        st = collect_create(&own, e);
    if (st == BC_OK)
        st = model_originals(&own, mv, false, e);
    c->operations = own.operations;
    if (st == BC_OK)
        st = artifact_set(c, own.doc, own.artifacts, f(binding, "source_artifacts"),
                          "WATER_CYCLE_BINDING_ARTIFACT_SET_MISMATCH", e);
    yyjson_mut_arr_iter required_pins = yyjson_mut_arr_iter_with(own.pins);
    yyjson_mut_val *required_pin;
    while (st == BC_OK && (required_pin = yyjson_mut_arr_iter_next(&required_pins))) {
        st = step(c, e);
        if (st == BC_OK &&
            !includes_pin(pins, yyjson_mut_get_str(yyjson_mut_obj_get(required_pin, "namespace")),
                          yyjson_mut_get_str(yyjson_mut_obj_get(required_pin, "kind")),
                          yyjson_mut_get_str(yyjson_mut_obj_get(required_pin, "id")),
                          yyjson_mut_get_str(yyjson_mut_obj_get(required_pin, "content_hash"))))
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BINDING_SOURCE_PIN_REQUIRED");
    }
    if (st == BC_OK)
        st = captured_review_required(c, binding, "base", "WaterCycleModelRevision", mv, e);
    if (st == BC_OK)
        st = captured_review_required(c, binding, "base", "Evidence", f(mv, "root_evidence"), e);
    yyjson_arr_iter required = yyjson_arr_iter_with(f(mv, "support_evidence"));
    yyjson_val *support;
    while (st == BC_OK && (support = yyjson_arr_iter_next(&required)))
        st = captured_review_required(c, binding, "base", "Evidence", support, e);
    required = yyjson_arr_iter_with(f(mv, "factor_records"));
    while (st == BC_OK && (support = yyjson_arr_iter_next(&required)))
        st = captured_review_required(c, binding, "whole_life", "FactorRevision", support, e);
    if (st == BC_OK)
        st = captured_review_required(c, binding, "whole_life", "BuildingDescription",
                                      f(mv, "building_description"), e);
    yyjson_mut_doc_free(own.doc);
    if (st == BC_OK && !bc_json_equal(f(binding, "cycle_id"), f(f(mv, "source_document"), "cycle_id")))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BINDING_CYCLE_MISMATCH");
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        BcJson record = {0};
        st = exact(c, str(v, "namespace"), str(v, "kind"), str(v, "id"), str(v, "content_hash"), &record, e);
        bc_json_free(&record);
    }
    yyjson_arr_iter sources = yyjson_arr_iter_with(f(binding, "source_artifacts"));
    while (st == BC_OK && (v = yyjson_arr_iter_next(&sources)))
        st = artifact(c, v, NULL, e);
    if (st == BC_OK &&
        yyjson_arr_size(f(binding, "water_inputs")) != yyjson_arr_size(f(mv, "water_input_candidates")))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BINDING_OWNER_SET_MISMATCH");
    it = yyjson_arr_iter_with(f(binding, "water_inputs"));
    BcRecordRef binding_ref = {"base", "WaterCycleBinding", str(binding, "id"), str(binding, "content_hash"),
                               "record"};
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        yyjson_val *candidate = find(f(mv, "water_input_candidates"), str(v, "id"));
        if (!candidate) {
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BINDING_FOREIGN_OWNER");
            break;
        }
        st = projected(c, candidate, v, e);
        char h[65];
        if (st == BC_OK)
            st = captured_review_required(c, binding, "whole_life", "WaterInputExtension", v, e);
        if (st == BC_OK)
            st = hash(c, "whole_life", v, h, e);
        if (st == BC_OK && !includes_pin(pins, "whole_life", "WaterInputExtension", str(v, "id"), h))
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BINDING_WATER_PIN_REQUIRED");
        BcRecordRef owner = {"whole_life", "WaterInputExtension", str(v, "id"), h, "record"};
        if (st == BC_OK)
            st = edge(c, &owner, "water_cycle_binding", &binding_ref, false, e);
    }
    it = yyjson_arr_iter_with(f(binding, "current_heads"));
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        yyjson_val *head_ref = f(v, "revision");
        BcJson record = {0};
        const char *ns = str(v, "namespace"), *kind = str(v, "kind"), *slot = str(v, "slot_kind");
        if (!includes_pin(pins, ns, kind, str(head_ref, "id"), str(head_ref, "content_hash")))
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_HEAD_PIN_REQUIRED");
        if (st == BC_OK)
            st = exact(c, ns, kind, str(head_ref, "id"), str(head_ref, "content_hash"), &record, e);
        if (st == BC_OK && !strncmp(slot, "review.", 7)) {
            const char *subject_kind = slot + 7,
                       *subject_ns = !strcmp(subject_kind, "Evidence") ||
                                             !strcmp(subject_kind, "WaterCycleModelRevision")
                                         ? "base"
                                         : "whole_life";
            yyjson_val *subject_pin = NULL;
            yyjson_arr_iter pi = yyjson_arr_iter_with(pins);
            yyjson_val *p;
            while ((p = yyjson_arr_iter_next(&pi)))
                if (is(f(p, "namespace"), subject_ns) && is(f(p, "kind"), subject_kind) &&
                    is(f(p, "id"), str(v, "slot_id"))) {
                    if (subject_pin) {
                        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_SUBJECT_AMBIGUOUS");
                        break;
                    }
                    subject_pin = p;
                }
            BcJson subject = {0};
            if (st == BC_OK && !subject_pin)
                st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_SUBJECT_REQUIRED");
            if (st == BC_OK)
                st = exact(c, subject_ns, subject_kind, str(subject_pin, "id"),
                           str(subject_pin, "content_hash"), &subject, e);
            if (st == BC_OK)
                st = review_value(c, subject_ns, subject_kind, yyjson_doc_get_root(subject.doc),
                                  yyjson_doc_get_root(record.doc), e);
            bc_json_free(&subject);
        }
        if (st == BC_OK && c->current) {
            BcJson current = {0};
            st = current_head(c, ns, slot, str(v, "slot_id"), &current, kind, e);
            if (st == BC_OK)
                st = same(c, ns, yyjson_doc_get_root(record.doc), yyjson_doc_get_root(current.doc), e);
            bc_json_free(&current);
        }
        bc_json_free(&record);
    }
    if (st == BC_OK)
        st = pin_edges(c, &binding_ref, pins, false, e);
    bc_json_free(&model);
    return st;
}
BcStatus bc_water_cycle_bind(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *project,
                             const char *id, yyjson_val *input, const BcWaterCycleMetadata *m, BcJson *out,
                             BcError *e) {
    if (out)
        *out = (BcJson){0};
    BcStatus st = authorized(s, project, e);
    if (st != BC_OK || !out || !schemas || !fs || !m || !cj_id(m->id))
        return st != BC_OK ? st : fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
    if (st == BC_OK)
        st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_store_require_role(s, BC_ROLE_REVIEWER, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "water_cycle_rt", "BindInput", input, e);
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .project = project, .current = true};
    if (st == BC_OK)
        st = collect_create(&c, e);
    BcJson model = {0};
    yyjson_val *ref = f(input, "prepared_model_revision");
    if (st == BC_OK && strcmp(id, str(ref, "id")))
        st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_MODEL_ID_MISMATCH");
    if (st == BC_OK)
        st = exact(&c, "base", "WaterCycleModelRevision", id, str(ref, "content_hash"), &model, e);
    yyjson_val *mv = yyjson_doc_get_root(model.doc);
    if (st == BC_OK) {
        Custody own = c;
        own.current = false;
        own.doc = NULL;
        own.pins = NULL;
        own.heads = NULL;
        own.artifacts = NULL;
        st = collect_create(&own, e);
        if (st == BC_OK)
            st = model_originals(&own, mv, false, e);
        c.operations = own.operations;
        if (st == BC_OK)
            st = merge_collected(&c, &own, e);
        yyjson_mut_doc_free(own.doc);
    }
    if (st == BC_OK)
        st = reviewed(&c, "base", "WaterCycleModelRevision", mv, e);
    if (st == BC_OK)
        st = evidence_source(&c, f(mv, "root_evidence"), e);
    if (st == BC_OK)
        st = reviewed(&c, "base", "Evidence", f(mv, "root_evidence"), e);
    yyjson_arr_iter evs = yyjson_arr_iter_with(f(mv, "support_evidence"));
    yyjson_val *ev;
    while (st == BC_OK && (ev = yyjson_arr_iter_next(&evs))) {
        st = evidence_source(&c, ev, e);
        if (st == BC_OK)
            st = reviewed(&c, "base", "Evidence", ev, e);
    }
    BcJson resources[3] = {{0}};
    const char *types[] = {"project_context", "operational_models", "operational_inputs"};
    yyjson_mut_val *resource_refs = c.doc ? yyjson_mut_arr(c.doc) : NULL,
                   *water = c.doc ? yyjson_mut_arr(c.doc) : NULL;
    if (st == BC_OK && (!resource_refs || !water))
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    for (size_t i = 0; st == BC_OK && i < 3; ++i) {
        st = resource(&c, types[i], &resources[i], e);
        yyjson_val *rv = yyjson_doc_get_root(resources[i].doc), *wanted = NULL;
        yyjson_arr_iter ri = yyjson_arr_iter_with(f(input, "resource_revisions"));
        yyjson_val *row;
        while ((row = yyjson_arr_iter_next(&ri)))
            if (is(f(row, "resource_type"), types[i])) {
                if (wanted) {
                    st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_RESOURCE_DUPLICATE");
                    break;
                }
                wanted = f(row, "revision");
            }
        if (st == BC_OK && (!wanted || !is(f(wanted, "id"), str(rv, "id")) ||
                            !is(f(wanted, "content_hash"), str(rv, "content_hash"))))
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_CURRENT_RESOURCE_CHANGED");
        yyjson_mut_val *p = c.doc ? yyjson_mut_obj(c.doc) : NULL, *r = c.doc ? yyjson_mut_obj(c.doc) : NULL;
        if (st == BC_OK &&
            (!p || !r || !cj_string(c.doc, p, "resource_type", types[i]) ||
             !cj_string(c.doc, r, "id", str(rv, "id")) ||
             !cj_string(c.doc, r, "content_hash", str(rv, "content_hash")) ||
             !yyjson_mut_obj_add_val(c.doc, p, "revision", r) || !yyjson_mut_arr_append(resource_refs, p)))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    }
    yyjson_val *building = NULL;
    yyjson_val *model_building = f(mv, "building_description");
    char building_hash[65];
    if (st == BC_OK)
        st = hash(&c, "whole_life", model_building, building_hash, e);
    if (st == BC_OK) {
        building = find(f(f(yyjson_doc_get_root(resources[1].doc), "payload"), "buildings"),
                        str(model_building, "id"));
        if (!building)
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_BUILDING_REQUIRED");
    }
    if (st == BC_OK)
        st = same(&c, "whole_life", building, model_building, e);
    if (st == BC_OK)
        st = actual(&c, "whole_life", "BuildingDescription", building, e);
    if (st == BC_OK)
        st = reviewed(&c, "whole_life", "BuildingDescription", building, e);
    yyjson_arr_iter fi = yyjson_arr_iter_with(f(mv, "factor_records"));
    yyjson_val *factor;
    if (st == BC_OK &&
        yyjson_arr_size(f(input, "factor_revisions")) != yyjson_arr_size(f(mv, "factor_records")))
        st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_FACTOR_SET_MISMATCH");
    while (st == BC_OK && (factor = yyjson_arr_iter_next(&fi))) {
        char digest[65];
        st = hash(&c, "whole_life", factor, digest, e);
        yyjson_val *actual_factor =
            find(f(f(yyjson_doc_get_root(resources[0].doc), "payload"), "factors"), str(factor, "id"));
        if (st == BC_OK && !actual_factor)
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_FACTOR_REQUIRED");
        if (st == BC_OK)
            st = same(&c, "whole_life", factor, actual_factor, e);
        size_t matches = 0;
        yyjson_arr_iter choices = yyjson_arr_iter_with(f(input, "factor_revisions"));
        yyjson_val *choice;
        while ((choice = yyjson_arr_iter_next(&choices)))
            if (is(f(choice, "id"), str(factor, "id")) && is(f(choice, "content_hash"), digest))
                ++matches;
        if (st == BC_OK && matches != 1)
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_EXPLICIT_FACTOR_CHOICE_REQUIRED");
        if (st == BC_OK)
            st = actual(&c, "whole_life", "FactorRevision", factor, e);
        if (st == BC_OK)
            st = reviewed(&c, "whole_life", "FactorRevision", factor, e);
    }
    yyjson_arr_iter wi = yyjson_arr_iter_with(f(mv, "water_input_candidates"));
    yyjson_val *candidate;
    if (st == BC_OK && yyjson_arr_size(f(input, "water_input_revisions")) !=
                           yyjson_arr_size(f(mv, "water_input_candidates")))
        st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_WATER_SET_MISMATCH");
    while (st == BC_OK && (candidate = yyjson_arr_iter_next(&wi))) {
        yyjson_val *value = find(f(f(yyjson_doc_get_root(resources[2].doc), "payload"), "water_inputs"),
                                 str(candidate, "id"));
        if (!value) {
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_WATER_REQUIRED");
            break;
        }
        st = projected(&c, candidate, value, e);
        char digest[65];
        if (st == BC_OK)
            st = hash(&c, "whole_life", value, digest, e);
        size_t matches = 0;
        yyjson_arr_iter choices = yyjson_arr_iter_with(f(input, "water_input_revisions"));
        yyjson_val *choice;
        while ((choice = yyjson_arr_iter_next(&choices)))
            if (is(f(choice, "id"), str(value, "id")) && is(f(choice, "content_hash"), digest))
                ++matches;
        if (st == BC_OK && matches != 1)
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_EXPLICIT_WATER_CHOICE_REQUIRED");
        if (st == BC_OK)
            st = actual(&c, "whole_life", "WaterInputExtension", value, e);
        if (st == BC_OK)
            st = reviewed(&c, "whole_life", "WaterInputExtension", value, e);
        if (st == BC_OK && !yyjson_mut_arr_append(water, yyjson_val_mut_copy(c.doc, value)))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    }
    if (st == BC_OK)
        st = explicit_reviews(&c, f(input, "accepted_review_revisions"), e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && metadata(&c, d, v, m) &&
              cj_copy(d, v, "cycle_id", f(f(mv, "source_document"), "cycle_id")) &&
              cj_copy(d, v, "prepared_model_revision", f(input, "prepared_model_revision")) &&
              yyjson_mut_obj_add_val(d, v, "water_inputs", yyjson_mut_val_mut_copy(d, water)) &&
              yyjson_mut_obj_add_val(d, v, "resource_revisions", yyjson_mut_val_mut_copy(d, resource_refs)) &&
              yyjson_mut_obj_add_val(d, v, "record_pins", yyjson_mut_val_mut_copy(d, c.pins)) &&
              yyjson_mut_obj_add_val(d, v, "current_heads", yyjson_mut_val_mut_copy(d, c.heads)) &&
              yyjson_mut_obj_add_val(d, v, "source_artifacts", yyjson_mut_val_mut_copy(d, c.artifacts)) &&
              cj_copy(d, v, "reason", f(input, "reason"));
    if (st == BC_OK)
        st = ok ? seal(&c, d, v, "base", "WaterCycleBinding", out, e)
                : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    yyjson_val *bv = yyjson_doc_get_root(out ? out->doc : NULL);
    BcRecordRef br = {"base", "WaterCycleBinding", str(bv, "id"), str(bv, "content_hash"), "record"};
    if (st == BC_OK)
        st = write_record(&c, "base", "WaterCycleBinding", bv, e);
    if (st == BC_OK)
        st = pin_edges(&c, &br, f(bv, "record_pins"), true, e);
    wi = yyjson_arr_iter_with(f(bv, "water_inputs"));
    yyjson_val *value;
    while (st == BC_OK && (value = yyjson_arr_iter_next(&wi))) {
        char digest[65];
        st = hash(&c, "whole_life", value, digest, e);
        BcRecordRef wr = {"whole_life", "WaterInputExtension", str(value, "id"), digest, "record"};
        if (st == BC_OK)
            st = edge(&c, &wr, "water_cycle_binding", &br, true, e);
    }
    PGresult *rows = NULL;
    if (st == BC_OK)
        st = db(&c,
                "SELECT record_kind,record_id::text,content_hash FROM carbon.heads WHERE "
                "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND "
                "slot_kind='water_cycle.binding' AND slot_id=$3::uuid FOR UPDATE",
                3, (const char *[]){s->workspace, project, str(bv, "cycle_id")}, &rows, e);
    bool found = st == BC_OK && PQntuples(rows) == 1;
    BcRecordRef old = {"base", NULL, NULL, NULL, "record"};
    yyjson_val *wanted = f(input, "expected_binding_revision");
    if (found) {
        old.kind = PQgetvalue(rows, 0, 0);
        old.id = PQgetvalue(rows, 0, 1);
        old.hash = PQgetvalue(rows, 0, 2);
    }
    if (st == BC_OK &&
        ((found && (strcmp(old.id, str(wanted, "id")) || strcmp(old.hash, str(wanted, "content_hash")))) ||
         (!found && !yyjson_is_null(wanted))))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_STALE_BINDING");
    BcSlot slot = {"base", "water_cycle.binding", str(bv, "cycle_id")};
    if (st == BC_OK)
        st = bc_store_head_cas(s, project, &slot, found ? &old : NULL, &br, e);
    PQclear(rows);
    yyjson_mut_doc_free(d);
    for (size_t i = 0; i < 3; ++i)
        bc_json_free(&resources[i]);
    bc_json_free(&model);
    yyjson_mut_doc_free(c.doc);
    if (st != BC_OK && out)
        bc_json_free(out);
    return st;
}
BcStatus bc_water_cycle_binding_get(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                    const char *id, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || !out)
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
    char project[37] = {0};
    Custody c = {.s = s, .schemas = schemas, .fs = fs};
    BcStatus st = lookup(&c, "WaterCycleBinding", id, out, project, e);
    if (st == BC_OK)
        st = binding_originals(&c, yyjson_doc_get_root(out->doc), e);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
static BcStatus merge(Custody *c, yyjson_val *pins, yyjson_val *sources, BcError *e) {
    BcStatus st = BC_OK;
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (!pin_add(c, str(v, "namespace"), str(v, "kind"), str(v, "id"), str(v, "content_hash")))
            st = fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_RECORD_LIMIT");
    it = yyjson_arr_iter_with(sources);
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it)))
        st = artifact(c, v, NULL, e);
    return st;
}
BcStatus bc_water_cycle_sources_check(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                      const char *project, yyjson_val *bundle, atomic_bool *stop, BcJson *out,
                                      BcError *e) {
    if (out)
        *out = (BcJson){0};
    BcStatus st = authorized(s, project, e);
    if (st != BC_OK || !out || !schemas || !bundle)
        return st == BC_OK ? fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT") : st;
    if (!f(bundle, "base_bundle"))
        return BC_OK;
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .project = project, .current = true, .stop = stop};
    BcWaterCycleLimits limits = bc_water_cycle_limits();
    limits.stop = stop;
    limits.step = pure_step;
    limits.step_context = &c;
    BcJson views = {0};
    st = bc_water_cycle_validate_bundle(s->allocator, schemas, bundle, &limits, &views, e);
    if (st != BC_OK || !yyjson_arr_size(yyjson_doc_get_root(views.doc))) {
        bc_json_free(&views);
        return st;
    }
    if (st == BC_OK)
        st = collect_create(&c, e);
    yyjson_mut_val *bindings = c.doc ? yyjson_mut_arr(c.doc) : NULL,
                   *value = c.doc ? yyjson_mut_obj(c.doc) : NULL;
    if (st == BC_OK && (!bindings || !value))
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_doc_get_root(views.doc));
    yyjson_val *view;
    while (st == BC_OK && (view = yyjson_arr_iter_next(&it))) {
        BcJson binding = {0};
        st = current_head(&c, "base", "water_cycle.binding", str(view, "cycle_id"), &binding,
                          "WaterCycleBinding", e);
        yyjson_val *bv = yyjson_doc_get_root(binding.doc);
        if (st == BC_OK && (!is(f(f(bv, "prepared_model_revision"), "id"), str(view, "model_id"))))
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_SELECTED_BINDING_MISMATCH");
        if (st == BC_OK)
            st = binding_originals(&c, bv, e);
        if (st == BC_OK)
            st = merge(&c, f(bv, "record_pins"), f(bv, "source_artifacts"), e);
        yyjson_arr_iter wi = yyjson_arr_iter_with(f(bv, "water_inputs"));
        yyjson_val *water;
        while (st == BC_OK && (water = yyjson_arr_iter_next(&wi))) {
            yyjson_val *found = NULL;
            yyjson_arr_iter ri = yyjson_arr_iter_with(f(bundle, "resource_revisions"));
            yyjson_val *r;
            while ((r = yyjson_arr_iter_next(&ri))) {
                yyjson_val *candidate = find(f(f(r, "payload"), "water_inputs"), str(water, "id"));
                if (candidate) {
                    if (found) {
                        st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_INPUT_AMBIGUOUS");
                        break;
                    }
                    found = candidate;
                }
            }
            if (st == BC_OK && !found)
                st = fail(e, BC_CONFLICT, "WATER_CYCLE_CAPTURED_OWNER_REQUIRED");
            if (st == BC_OK)
                st = same(&c, "whole_life", water, found, e);
        }
        if (st == BC_OK && !yyjson_mut_arr_append(bindings, yyjson_val_mut_copy(c.doc, bv)))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        bc_json_free(&binding);
    }
    if (st == BC_OK && (!yyjson_mut_obj_add_val(c.doc, value, "bindings", bindings) ||
                        !yyjson_mut_obj_add_val(c.doc, value, "record_pins", c.pins) ||
                        !yyjson_mut_obj_add_val(c.doc, value, "source_artifacts", c.artifacts) ||
                        !cj_copy(c.doc, value, "attributions", yyjson_doc_get_root(views.doc))))
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = cj_freeze(s->allocator, c.doc, value, WC_BYTES, out, e);
    yyjson_mut_doc_free(c.doc);
    bc_json_free(&views);
    return st;
}
static BcStatus attribution_lines(Custody *c, yyjson_val *views, yyjson_val *snapshot, BcJson *out,
                                  BcError *e) {
    yyjson_mut_doc *d = cj_doc(c->s->allocator);
    yyjson_mut_val *array = d ? yyjson_val_mut_copy(d, views) : NULL;
    BcStatus st = array ? BC_OK : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(array);
    yyjson_mut_val *view;
    while (st == BC_OK && (view = yyjson_mut_arr_iter_next(&it))) {
        yyjson_mut_arr_iter ports = yyjson_mut_arr_iter_with(yyjson_mut_obj_get(view, "ports"));
        yyjson_mut_val *port;
        while (st == BC_OK && (port = yyjson_mut_arr_iter_next(&ports))) {
            yyjson_mut_val *lines = yyjson_mut_arr(d);
            if (!lines) {
                st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
                break;
            }
            yyjson_arr_iter li = yyjson_arr_iter_with(f(snapshot, "lines"));
            yyjson_val *line;
            while (st == BC_OK && (line = yyjson_arr_iter_next(&li))) {
                st = step(c, e);
                yyjson_val *origin = f(line, "origin"), *target = f(origin, "target");
                if (!is(f(origin, "namespace"), "extension") ||
                    !is(f(target, "definition"), "WaterInputExtension") ||
                    !yyjson_mut_equals_str(yyjson_mut_obj_get(port, "water_input_id"), str(target, "id")))
                    continue;
                if (!yyjson_mut_equals_str(yyjson_mut_obj_get(port, "expected_kgco2e"),
                                           str(line, "result_kgco2e")) ||
                    !yyjson_mut_equals_str(yyjson_mut_obj_get(port, "quantity_m3"),
                                           str(line, "activity_value")) ||
                    !is(f(line, "activity_unit_id"), "m3_water") ||
                    !is(f(f(line, "reporting_module"), "module_id"), "B7") ||
                    !is(f(f(f(line, "factor"), "target"), "definition"), "FactorRevision") ||
                    !yyjson_mut_equals_str(
                        yyjson_mut_obj_get(yyjson_mut_obj_get(port, "factor_revision"), "id"),
                        str(f(f(line, "factor"), "target"), "id"))) {
                    st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_LINE_MISMATCH");
                    break;
                }
                yyjson_mut_val *entry = yyjson_mut_obj(d);
                if (!entry || !cj_copy(d, entry, "stable_line_key", f(line, "stable_line_key")) ||
                    !cj_copy(d, entry, "report_set_id", f(line, "report_set_id")) ||
                    !cj_copy(d, entry, "result_kgco2e", f(line, "result_kgco2e")) ||
                    !yyjson_mut_arr_append(lines, entry))
                    st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
            }
            if (st == BC_OK && !yyjson_mut_arr_size(lines))
                st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURED_LINE_REQUIRED");
            if (st == BC_OK && !yyjson_mut_obj_put(port, yyjson_mut_str(d, "lines"), lines))
                st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        }
    }
    if (st == BC_OK)
        st = cj_freeze(c->s->allocator, d, array, WC_BYTES, out, e);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus bc_water_cycle_sources_publish(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                        const char *project, yyjson_val *bundle, yyjson_val *snapshot,
                                        const BcRecordRef *index, atomic_bool *stop, BcError *e) {
    BcJson context = {0}, views = {0}, capture = {0};
    BcStatus st = bc_water_cycle_sources_check(s, schemas, fs, project, bundle, stop, &context, e);
    if (st != BC_OK || !context.doc)
        return st;
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .project = project, .stop = stop};
    yyjson_val *cv = yyjson_doc_get_root(context.doc);
    if (!index || strcmp(index->namespace_name, "whole_life") ||
        strcmp(index->kind, "ExtendedCalculationSnapshotIndex") || strcmp(index->id, str(snapshot, "id")))
        st = fail(e, BC_INVALID_INPUT, "WATER_CYCLE_SNAPSHOT_INDEX_MISMATCH");
    if (st == BC_OK)
        st = attribution_lines(&c, f(cv, "attributions"), snapshot, &views, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *snap = d ? yyjson_mut_obj(d) : NULL,
                   *iref = d ? yyjson_mut_obj(d) : NULL, *sr = d ? yyjson_mut_obj(d) : NULL,
                   *pr = d ? yyjson_mut_obj(d) : NULL, *por = d ? yyjson_mut_obj(d) : NULL,
                   *bindings = d ? yyjson_mut_arr(d) : NULL;
    BcWaterCycleMetadata m = {str(snapshot, "id"), str(snapshot, "created_at"), str(snapshot, "created_by")};
    bool ok = v && snap && iref && sr && pr && por && bindings && metadata(&c, d, v, &m) &&
              cj_string(d, snap, "snapshot_id", str(snapshot, "id")) &&
              cj_copy(d, snap, "result_hash", f(snapshot, "result_hash")) &&
              cj_copy(d, snap, "input_hash", f(bundle, "input_hash")) &&
              cj_string(d, iref, "id", index ? index->id : "") &&
              cj_string(d, iref, "content_hash", index ? index->hash : "") &&
              yyjson_mut_obj_add_val(d, snap, "index_revision", iref) &&
              yyjson_mut_obj_add_val(d, v, "snapshot", snap) &&
              cj_copy(d, sr, "id", f(f(bundle, "scenario_revision"), "id")) &&
              cj_copy(d, sr, "content_hash", f(f(bundle, "scenario_revision"), "content_hash")) &&
              yyjson_mut_obj_add_val(d, v, "scenario_revision", sr) &&
              cj_copy(d, pr, "id", f(f(f(bundle, "base_bundle"), "methodology_profile"), "id")) &&
              cj_copy(d, pr, "content_hash",
                      f(f(f(bundle, "base_bundle"), "methodology_profile"), "content_hash")) &&
              yyjson_mut_obj_add_val(d, v, "profile_revision", pr) &&
              cj_copy(d, por, "id", f(f(bundle, "policy"), "id")) &&
              cj_copy(d, por, "content_hash", f(f(bundle, "policy"), "content_hash")) &&
              yyjson_mut_obj_add_val(d, v, "policy_revision", por);
    yyjson_arr_iter bi = yyjson_arr_iter_with(f(cv, "bindings"));
    yyjson_val *binding;
    while (ok && (binding = yyjson_arr_iter_next(&bi))) {
        yyjson_mut_val *p = yyjson_mut_obj(d);
        ok = p && cj_copy(d, p, "id", f(binding, "id")) &&
             cj_copy(d, p, "content_hash", f(binding, "content_hash")) && yyjson_mut_arr_append(bindings, p);
    }
    ok = ok && yyjson_mut_obj_add_val(d, v, "binding_revisions", bindings) &&
         cj_copy(d, v, "attributions", yyjson_doc_get_root(views.doc)) &&
         cj_copy(d, v, "record_pins", f(cv, "record_pins")) &&
         cj_copy(d, v, "source_artifacts", f(cv, "source_artifacts"));
    if (st == BC_OK)
        st = ok ? seal(&c, d, v, "base", "WaterCycleSnapshotCapture", &capture, e)
                : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    yyjson_val *cap = yyjson_doc_get_root(capture.doc);
    BcRecordRef cr = {"base", "WaterCycleSnapshotCapture", str(cap, "id"), str(cap, "content_hash"),
                      "record"};
    if (st == BC_OK)
        st = write_record(&c, "base", "WaterCycleSnapshotCapture", cap, e);
    if (st == BC_OK)
        st = edge(&c, index, "water_cycle_capture", &cr, true, e);
    if (st == BC_OK)
        st = edge(&c, &cr, "water_snapshot", index, true, e);
    if (st == BC_OK)
        st = pin_edges(&c, &cr, f(cap, "record_pins"), true, e);
    yyjson_mut_doc_free(d);
    bc_json_free(&capture);
    bc_json_free(&views);
    bc_json_free(&context);
    return st;
}
static BcStatus capture_validate(Custody *c, yyjson_val *capture, yyjson_val *snapshot, yyjson_val *input,
                                 BcError *e) {
    BcStatus st = bc_schema_validate(c->schemas, "water_cycle_rt", "SnapshotCapture", capture, e);
    char digest[65];
    if (st == BC_OK)
        st = hash(c, "base", capture, digest, e);
    yyjson_val *snap = f(capture, "snapshot"), *index = f(snap, "index_revision");
    if (st == BC_OK &&
        (!is(f(capture, "content_hash"), digest) || !is(f(capture, "workspace_id"), c->s->workspace) ||
         !is(f(capture, "project_id"), c->project) || !is(f(capture, "id"), str(snapshot, "id")) ||
         !is(f(snap, "snapshot_id"), str(snapshot, "id")) ||
         !bc_json_equal(f(snap, "result_hash"), f(snapshot, "result_hash")) ||
         !bc_json_equal(f(snap, "input_hash"), f(input, "input_hash")) ||
         !is(f(index, "id"), str(snapshot, "id")) ||
         !bc_json_equal(f(f(capture, "scenario_revision"), "id"), f(f(input, "scenario_revision"), "id")) ||
         !bc_json_equal(f(f(capture, "scenario_revision"), "content_hash"),
                        f(f(input, "scenario_revision"), "content_hash")) ||
         !bc_json_equal(f(f(capture, "policy_revision"), "id"), f(f(input, "policy"), "id")) ||
         !bc_json_equal(f(f(capture, "policy_revision"), "content_hash"),
                        f(f(input, "policy"), "content_hash")) ||
         !bc_json_equal(f(f(capture, "profile_revision"), "id"),
                        f(f(f(input, "base_bundle"), "methodology_profile"), "id")) ||
         !bc_json_equal(f(f(capture, "profile_revision"), "content_hash"),
                        f(f(f(input, "base_bundle"), "methodology_profile"), "content_hash"))))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_SNAPSHOT_PIN_MISMATCH");
    BcJson idx = {0};
    if (st == BC_OK)
        st = exact(c, "whole_life", "ExtendedCalculationSnapshotIndex", str(index, "id"),
                   str(index, "content_hash"), &idx, e);
    PGresult *rows = NULL;
    if (st == BC_OK)
        st = db(c,
                "SELECT 1 FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
                "project_id=$2::uuid AND snapshot_id=$3::uuid AND namespace='whole_life_inputs_0_3' AND "
                "result_hash=$4 AND index_hash=$5",
                5,
                (const char *[]){c->s->workspace, c->project, str(snapshot, "id"),
                                 str(snapshot, "result_hash"), str(index, "content_hash")},
                &rows, e);
    if (st == BC_OK && PQntuples(rows) != 1)
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_INDEX_TUPLE_MISMATCH");
    PQclear(rows);
    BcRecordRef cr = {"base", "WaterCycleSnapshotCapture", str(capture, "id"), str(capture, "content_hash"),
                      "record"},
                ir = {"whole_life", "ExtendedCalculationSnapshotIndex", str(index, "id"),
                      str(index, "content_hash"), "record"};
    if (st == BC_OK)
        st = edge(c, &ir, "water_cycle_capture", &cr, false, e);
    if (st == BC_OK)
        st = edge(c, &cr, "water_snapshot", &ir, false, e);
    if (st == BC_OK)
        st = pin_edges(c, &cr, f(capture, "record_pins"), false, e);
    yyjson_arr_iter it = yyjson_arr_iter_with(f(capture, "record_pins"));
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        BcJson record = {0};
        st = exact(c, str(v, "namespace"), str(v, "kind"), str(v, "id"), str(v, "content_hash"), &record, e);
        bc_json_free(&record);
    }
    it = yyjson_arr_iter_with(f(capture, "source_artifacts"));
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it)))
        st = artifact(c, v, NULL, e);
    BcWaterCycleLimits limits = bc_water_cycle_limits();
    limits.step = pure_step;
    limits.step_context = c;
    BcJson views = {0}, attributions = {0};
    if (st == BC_OK)
        st = bc_water_cycle_validate_bundle(c->s->allocator, c->schemas, input, &limits, &views, e);
    if (st == BC_OK &&
        yyjson_arr_size(yyjson_doc_get_root(views.doc)) != yyjson_arr_size(f(capture, "binding_revisions")))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_BINDING_SET_MISMATCH");
    Custody required_set = {.s = c->s};
    if (st == BC_OK)
        st = collect_create(&required_set, e);
    it = yyjson_arr_iter_with(f(capture, "binding_revisions"));
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        BcJson binding = {0};
        if (!includes_pin(f(capture, "record_pins"), "base", "WaterCycleBinding", str(v, "id"),
                          str(v, "content_hash")))
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_BINDING_PIN_REQUIRED");
        if (st == BC_OK)
            st = exact(c, "base", "WaterCycleBinding", str(v, "id"), str(v, "content_hash"), &binding, e);
        if (st == BC_OK &&
            !pin_add(&required_set, "base", "WaterCycleBinding", str(v, "id"), str(v, "content_hash")))
            st = fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_RECORD_LIMIT");
        yyjson_val *bv = yyjson_doc_get_root(binding.doc), *view = NULL;
        yyjson_arr_iter vi = yyjson_arr_iter_with(yyjson_doc_get_root(views.doc));
        yyjson_val *candidate;
        while ((candidate = yyjson_arr_iter_next(&vi)))
            if (is(f(candidate, "model_id"), str(f(bv, "prepared_model_revision"), "id"))) {
                if (view) {
                    st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_MODEL_AMBIGUOUS");
                    break;
                }
                view = candidate;
            }
        if (st == BC_OK && !view)
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_FOREIGN_BINDING");
        if (st == BC_OK)
            st = binding_originals(c, bv, e);
        yyjson_arr_iter pi = yyjson_arr_iter_with(f(bv, "record_pins"));
        yyjson_val *pin;
        while (st == BC_OK && (pin = yyjson_arr_iter_next(&pi))) {
            st = step(c, e);
            if (st == BC_OK && !includes_pin(f(capture, "record_pins"), str(pin, "namespace"),
                                             str(pin, "kind"), str(pin, "id"), str(pin, "content_hash")))
                st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_SOURCE_PIN_REQUIRED");
            if (st == BC_OK && !pin_add(&required_set, str(pin, "namespace"), str(pin, "kind"),
                                        str(pin, "id"), str(pin, "content_hash")))
                st = fail(e, BC_RESOURCE_LIMIT, "WATER_CYCLE_RECORD_LIMIT");
        }
        pi = yyjson_arr_iter_with(f(bv, "source_artifacts"));
        while (st == BC_OK && (pin = yyjson_arr_iter_next(&pi))) {
            st = step(c, e);
            bool found = false;
            yyjson_mut_arr_iter ai = yyjson_mut_arr_iter_with(required_set.artifacts);
            yyjson_mut_val *source;
            while (st == BC_OK && (source = yyjson_mut_arr_iter_next(&ai))) {
                st = step(c, e);
                if (yyjson_mut_equals_str(yyjson_mut_obj_get(source, "artifact_id"), str(pin, "artifact_id")))
                    found = true;
            }
            if (st == BC_OK && !found &&
                !yyjson_mut_arr_append(required_set.artifacts, yyjson_val_mut_copy(required_set.doc, pin)))
                st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        }
        bc_json_free(&binding);
    }
    if (st == BC_OK && yyjson_mut_arr_size(required_set.pins) != yyjson_arr_size(f(capture, "record_pins")))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_RECORD_SET_MISMATCH");
    if (st == BC_OK)
        st = artifact_set(c, required_set.doc, required_set.artifacts, f(capture, "source_artifacts"),
                          "WATER_CYCLE_CAPTURE_ARTIFACT_SET_MISMATCH", e);
    if (st == BC_OK)
        st = attribution_lines(c, yyjson_doc_get_root(views.doc), snapshot, &attributions, e);
    if (st == BC_OK)
        st = same(c, "base", yyjson_doc_get_root(attributions.doc), f(capture, "attributions"), e);
    bc_json_free(&attributions);
    bc_json_free(&views);
    bc_json_free(&idx);
    yyjson_mut_doc_free(required_set.doc);
    return st;
}
BcStatus bc_water_cycle_sources_captured_validate(PGconn *connection, BcAllocator *a,
                                                  BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                                  yyjson_val *capture, yyjson_val *snapshot,
                                                  yyjson_val *input, BcError *e) {
    if (!capture) {
        if (!input || !f(input, "base_bundle"))
            return BC_OK;
        BcJson views = {0};
        BcStatus st = bc_water_cycle_validate_bundle(a, schemas, input, NULL, &views, e);
        if (st == BC_OK && yyjson_arr_size(yyjson_doc_get_root(views.doc)))
            st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_REQUIRED");
        bc_json_free(&views);
        return st;
    }
    if (!connection || !a || !schemas || !fs || !snapshot || !input)
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_CAPTURE_ARGUMENT");
    BcStore store = {.connection = connection, .allocator = a};
    (void)snprintf(store.workspace, sizeof(store.workspace), "%s", str(snapshot, "workspace_id"));
    Custody c = {.s = &store,
                 .schemas = schemas,
                 .fs = fs,
                 .project = str(snapshot, "project_id"),
                 .historical = true};
    return capture_validate(&c, capture, snapshot, input, e);
}
/* A cheap legacy decision is positive immutable provenance: exact EXT index,
 * EXT Scenario, captured BASE snapshot, BASE Scenario and its original Project
 * profile. A missing capture or a current Project/profile is never the proof. */
static BcStatus proven_legacy(Custody *c, const char *snapshot_id, bool *legacy, BcError *e) {
    *legacy = false;
    PGresult *rows = NULL;
    BcStatus st = db(c,
                     "SELECT index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
                     "project_id=$2::uuid AND snapshot_id=$3::uuid AND namespace='whole_life_inputs_0_3'",
                     3, (const char *[]){c->s->workspace, c->project, snapshot_id}, &rows, e);
    BcJson index = {0}, scenario = {0}, base_index = {0}, base_scenario = {0}, project = {0}, profile = {0};
    if (st == BC_OK && PQntuples(rows) != 1)
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_SNAPSHOT_INDEX_REQUIRED");
    if (st == BC_OK)
        st = exact(c, "whole_life", "ExtendedCalculationSnapshotIndex", snapshot_id, PQgetvalue(rows, 0, 0),
                   &index, e);
    PQclear(rows);
    rows = NULL;
    yyjson_val *iv = yyjson_doc_get_root(index.doc), *ref = f(iv, "scenario_revision");
    if (st == BC_OK)
        st = exact(c, "whole_life", "ExtensionScenarioRevision", str(ref, "id"), str(ref, "content_hash"),
                   &scenario, e);
    yyjson_val *base_pin = f(f(yyjson_doc_get_root(scenario.doc), "state"), "base_pin");
    if (st == BC_OK)
        st =
            db(c,
               "SELECT b.snapshot_id::text,b.index_hash,b.result_hash FROM carbon.whole_life_inputs i JOIN "
               "carbon.calculation_snapshots b "
               "ON(b.workspace_id,b.project_id,b.snapshot_id,b.result_hash)=(i.workspace_id,i.project_id,i."
               "base_snapshot_id,i.base_result_hash) WHERE i.workspace_id=$1::uuid AND i.project_id=$2::uuid "
               "AND i.input_hash=$3 AND i.scenario_revision_id=$4::uuid AND i.scenario_hash=$5 AND "
               "i.purpose='calculation_input' AND b.namespace='base' AND b.input_hash=$6 LIMIT 2",
               6,
               (const char *[]){c->s->workspace, c->project, str(iv, "input_hash"), str(ref, "id"),
                                str(ref, "content_hash"), str(base_pin, "base_input_hash")},
               &rows, e);
    bool known = st == BC_OK && PQntuples(rows) == 1;
    if (st == BC_OK && known)
        st = exact(c, "base", "CalculationSnapshotIndex", PQgetvalue(rows, 0, 0), PQgetvalue(rows, 0, 1),
                   &base_index, e);
    yyjson_val *bv = yyjson_doc_get_root(base_index.doc);
    if (st == BC_OK && known &&
        (!bc_json_equal(f(bv, "scenario_revision"), f(base_pin, "scenario_revision_ref")) ||
         !bc_json_equal(f(bv, "input_hash"), f(base_pin, "base_input_hash")) ||
         !is(f(bv, "result_hash"), PQgetvalue(rows, 0, 2))))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_BASE_SNAPSHOT_PIN_MISMATCH");
    PQclear(rows);
    rows = NULL;
    ref = f(bv, "scenario_revision");
    if (st == BC_OK && known)
        st =
            exact(c, "base", "ScenarioRevision", str(ref, "id"), str(ref, "content_hash"), &base_scenario, e);
    yyjson_val *sv = yyjson_doc_get_root(base_scenario.doc), *project_ref = f(sv, "base_project_revision");
    if (st == BC_OK && known)
        st = exact(c, "base", "Project", str(project_ref, "id"), str(project_ref, "content_hash"), &project,
                   e);
    if (st == BC_OK && known)
        st = db(
            c,
            "SELECT p.id::text,p.content_hash FROM carbon.record_edges edge JOIN carbon.records p "
            "ON(p.workspace_id,p.project_id,p.namespace,p.kind,p.id,p.content_hash)=(edge.workspace_id,edge."
            "project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) WHERE "
            "edge.workspace_id=$1::uuid AND edge.project_id=$2::uuid AND edge.source_namespace='base' AND "
            "edge.source_kind='ScenarioRevision' AND edge.source_id=$3::uuid AND edge.source_hash=$4 AND "
            "edge.target_namespace='base' AND edge.target_kind='MethodologyProfileRevision' AND "
            "edge.target_id=$5::uuid AND octet_length(p.raw_bytes)<=4194304 LIMIT 2",
            5,
            (const char *[]){c->s->workspace, c->project, str(sv, "id"), str(sv, "content_hash"),
                             str(yyjson_doc_get_root(project.doc), "methodology_profile_revision_id")},
            &rows, e);
    if (st == BC_OK && known)
        known = PQntuples(rows) == 1;
    if (st == BC_OK && known)
        st = exact(c, "base", "MethodologyProfileRevision", PQgetvalue(rows, 0, 0), PQgetvalue(rows, 0, 1),
                   &profile, e);
    if (st == BC_OK && known) {
        *legacy = true;
        yyjson_arr_iter it = yyjson_arr_iter_with(f(yyjson_doc_get_root(profile.doc), "rules"));
        yyjson_val *rule;
        while ((rule = yyjson_arr_iter_next(&it)))
            if (is(f(rule, "strategy_id"), BC_WATER_CYCLE_STRATEGY))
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
BcStatus bc_water_cycle_sources_snapshot(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                         const char *id, const char *result_hash, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || !fs || !out)
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
    PGresult *rows = NULL;
    char project[37] = {0};
    BcStatus st = cj_snapshot_row(s, id, &rows, project, e);
    if (st == BC_OK && result_hash && strcmp(result_hash, PQgetvalue(rows, 0, 4)))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_RESULT_HASH_MISMATCH");
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .project = project};
    BcJson snapshot = {0}, capture = {0};
    BcString bytes = {0};
    bool ext = st == BC_OK && !strcmp(PQgetvalue(rows, 0, 8), "whole_life_inputs_0_3");
    bool legacy = false;
    if (st == BC_OK && ext)
        st = proven_legacy(&c, id, &legacy, e);
    PGresult *caps = NULL;
    if (st == BC_OK && ext)
        st =
            db(&c,
               "SELECT r.content_hash,r.raw_bytes FROM carbon.record_edges edge JOIN carbon.records r "
               "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(edge.workspace_id,"
               "edge.project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) JOIN "
               "carbon.calculation_snapshots snap "
               "ON(snap.workspace_id,snap.project_id,snap.snapshot_id,snap.index_hash)=(edge.workspace_id,"
               "edge.project_id,edge.source_id,edge.source_hash) WHERE edge.workspace_id=$1::uuid AND "
               "edge.project_id=$2::uuid AND edge.source_namespace='whole_life' AND "
               "edge.source_kind='ExtendedCalculationSnapshotIndex' AND edge.source_id=$3::uuid AND "
               "edge.relation='water_cycle_capture' AND edge.target_namespace='base' AND "
               "edge.target_kind='WaterCycleSnapshotCapture' AND octet_length(r.raw_bytes)<=16777216 LIMIT 2",
               3, (const char *[]){s->workspace, project, id}, &caps, e);
    int count = st == BC_OK && ext ? PQntuples(caps) : 0;
    if (count)
        legacy = false;
    if (st == BC_OK && ext && !legacy) {
        PGresult *lock = NULL;
        st = db(&c, "SELECT pg_try_advisory_xact_lock(hashtextextended($1::text,1840911))", 1,
                (const char *[]){s->workspace}, &lock, e);
        if (st == BC_OK && (PQntuples(lock) != 1 || strcmp(PQgetvalue(lock, 0, 0), "t")))
            st = fail(e, BC_CAPABILITY_UNAVAILABLE, "WORKSPACE_HEAVY_OPERATION_BUSY");
        PQclear(lock);
    }
    if (st == BC_OK && ext && !legacy) {
        BcArtifact artifact_ref = {.byte_length = strtoull(PQgetvalue(rows, 0, 3), NULL, 10)};
        (void)snprintf(artifact_ref.sha256, sizeof(artifact_ref.sha256), "%s", PQgetvalue(rows, 0, 2));
        st = bc_artifact_read(fs, &artifact_ref, BC_CALCULATION_JOB_ARTIFACT_BYTES, &bytes, e);
        if (st == BC_OK)
            st = bc_calculation_private_parse(s->allocator, bytes.data, bytes.len, &snapshot, e);
    }
    yyjson_val *sv = yyjson_doc_get_root(snapshot.doc), *input = f(sv, "input_bundle");
    if (st == BC_OK && ext && !legacy &&
        (!is(f(sv, "id"), id) || !is(f(sv, "workspace_id"), s->workspace) ||
         !is(f(sv, "project_id"), project) || !is(f(sv, "result_hash"), PQgetvalue(rows, 0, 4))))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_SNAPSHOT_SCOPE_MISMATCH");
    if (st == BC_OK && count > 1)
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_AMBIGUOUS");
    if (st == BC_OK && count)
        st = cj_bytea(s, caps, 0, 1, &capture, e);
    if (st == BC_OK && count &&
        !is(f(yyjson_doc_get_root(capture.doc), "content_hash"), PQgetvalue(caps, 0, 0)))
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_STORED_CAPTURE_HASH_MISMATCH");
    PQclear(caps);
    BcJson views = {0};
    if (st == BC_OK && ext && !legacy)
        st = bc_water_cycle_validate_bundle(s->allocator, schemas, input, NULL, &views, e);
    if (st == BC_OK && yyjson_arr_size(yyjson_doc_get_root(views.doc)) && !count)
        st = fail(e, BC_STORAGE_FAILURE, "WATER_CYCLE_CAPTURE_REQUIRED");
    if (st == BC_OK && count)
        st = capture_validate(&c, yyjson_doc_get_root(capture.doc), sv, input, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *snap = d ? yyjson_mut_obj(d) : NULL,
                   *index = d ? yyjson_mut_obj(d) : NULL;
    PGresult *idx = NULL;
    if (st == BC_OK)
        st = db(&c,
                "SELECT index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
                "project_id=$2::uuid AND snapshot_id=$3::uuid",
                3, (const char *[]){s->workspace, project, id}, &idx, e);
    bool ok = st == BC_OK && PQntuples(idx) == 1 && v && snap && index &&
              cj_string(d, snap, "snapshot_id", id) &&
              cj_string(d, snap, "result_hash", PQgetvalue(rows, 0, 4));
    if (st == BC_OK && ext && !legacy)
        ok = ok && cj_copy(d, snap, "input_hash", f(input, "input_hash"));
    if (st == BC_OK && (!ext || legacy)) {
        PGresult *ir = NULL;
        st = db(&c,
                "SELECT input_hash FROM carbon.calculation_job_inputs WHERE workspace_id=$1::uuid AND "
                "project_id=$2::uuid AND job_id=$3::uuid",
                3, (const char *[]){s->workspace, project, PQgetvalue(rows, 0, 1)}, &ir, e);
        ok =
            ok && st == BC_OK && PQntuples(ir) == 1 && cj_string(d, snap, "input_hash", PQgetvalue(ir, 0, 0));
        PQclear(ir);
    }
    ok = ok && cj_string(d, index, "id", id) &&
         cj_string(d, index, "content_hash", st == BC_OK ? PQgetvalue(idx, 0, 0) : "") &&
         yyjson_mut_obj_add_val(d, snap, "index_revision", index) &&
         yyjson_mut_obj_add_val(d, v, "snapshot", snap) &&
         yyjson_mut_obj_add_val(d, v, "capture",
                                capture.doc ? yyjson_val_mut_copy(d, yyjson_doc_get_root(capture.doc))
                                            : yyjson_mut_null(d));
    if (st == BC_OK)
        st = ok ? cj_freeze(s->allocator, d, v, WC_BYTES, out, e)
                : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "water_cycle_rt", "SourceChecksView", yyjson_doc_get_root(out->doc),
                                e);
    PQclear(idx);
    PQclear(rows);
    bc_json_free(&views);
    yyjson_mut_doc_free(d);
    bc_json_free(&capture);
    bc_json_free(&snapshot);
    bc_string_free(&bytes);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
BcStatus bc_water_cycle_sources_current(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                        const char *project, yyjson_val *captured, yyjson_val *bundle,
                                        atomic_bool *stop, BcError *e) {
    BcJson current = {0};
    BcStatus st = bc_water_cycle_sources_check(s, schemas, fs, project, bundle, stop, &current, e);
    if (st == BC_OK && (!!current.doc != (captured && !yyjson_is_null(captured))))
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_FROZEN_SOURCE_CONTEXT_REQUIRED");
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .project = project, .stop = stop};
    if (st == BC_OK && current.doc)
        st = same(&c, "base", captured, yyjson_doc_get_root(current.doc), e);
    bc_json_free(&current);
    return st;
}
BcStatus bc_water_cycle_binding_sources(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                        const char *id, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || !schemas || !fs || !out)
        return fail(e, BC_INVALID_INPUT, "WATER_CYCLE_STORE_ARGUMENT");
    char project[37] = {0};
    Custody c = {.s = s, .schemas = schemas, .fs = fs, .current = true};
    BcStatus st = collect_create(&c, e);
    BcJson model = {0}, resources[3] = {{0}}, current = {0};
    if (st == BC_OK)
        st = lookup(&c, "WaterCycleModelRevision", id, &model, project, e);
    yyjson_val *mv = yyjson_doc_get_root(model.doc);
    if (st == BC_OK) {
        Custody own = c;
        own.current = false;
        own.doc = NULL;
        own.pins = NULL;
        own.heads = NULL;
        own.artifacts = NULL;
        st = collect_create(&own, e);
        if (st == BC_OK)
            st = model_originals(&own, mv, false, e);
        c.operations = own.operations;
        if (st == BC_OK)
            st = merge_collected(&c, &own, e);
        yyjson_mut_doc_free(own.doc);
    }
    if (st == BC_OK)
        st = reviewed(&c, "base", "WaterCycleModelRevision", mv, e);
    if (st == BC_OK)
        st = reviewed(&c, "base", "Evidence", f(mv, "root_evidence"), e);
    yyjson_arr_iter it = yyjson_arr_iter_with(f(mv, "support_evidence"));
    yyjson_val *value;
    while (st == BC_OK && (value = yyjson_arr_iter_next(&it)))
        st = reviewed(&c, "base", "Evidence", value, e);
    const char *types[] = {"project_context", "operational_models", "operational_inputs"};
    for (size_t i = 0; st == BC_OK && i < 3; ++i)
        st = resource(&c, types[i], &resources[i], e);
    yyjson_val *building = find(f(f(yyjson_doc_get_root(resources[1].doc), "payload"), "buildings"),
                                str(f(mv, "building_description"), "id"));
    if (st == BC_OK && !building)
        st = fail(e, BC_CONFLICT, "WATER_CYCLE_BUILDING_REQUIRED");
    if (st == BC_OK)
        st = same(&c, "whole_life", building, f(mv, "building_description"), e);
    if (st == BC_OK)
        st = reviewed(&c, "whole_life", "BuildingDescription", building, e);
    yyjson_mut_doc *d = cj_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *model_ref = d ? yyjson_mut_obj(d) : NULL,
                   *project_ref = d ? yyjson_mut_obj(d) : NULL, *water = d ? yyjson_mut_arr(d) : NULL,
                   *factors = d ? yyjson_mut_arr(d) : NULL, *resource_refs = d ? yyjson_mut_arr(d) : NULL,
                   *review_pins = d ? yyjson_mut_arr(d) : NULL, *reviews = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && model_ref && project_ref && water && factors && resource_refs && review_pins && reviews;
    if (st == BC_OK && !ok)
        st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    it = yyjson_arr_iter_with(f(mv, "factor_records"));
    while (st == BC_OK && (value = yyjson_arr_iter_next(&it))) {
        yyjson_val *factor =
            find(f(f(yyjson_doc_get_root(resources[0].doc), "payload"), "factors"), str(value, "id"));
        if (!factor) {
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_FACTOR_REQUIRED");
            break;
        }
        st = same(&c, "whole_life", factor, value, e);
        if (st == BC_OK)
            st = reviewed(&c, "whole_life", "FactorRevision", factor, e);
        char digest[65];
        if (st == BC_OK)
            st = hash(&c, "whole_life", factor, digest, e);
        yyjson_mut_val *ref = d ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK &&
            (!ref || !cj_string(d, ref, "id", str(factor, "id")) ||
             !cj_string(d, ref, "content_hash", digest) || !yyjson_mut_arr_append(factors, ref)))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    }
    it = yyjson_arr_iter_with(f(mv, "water_input_candidates"));
    while (st == BC_OK && (value = yyjson_arr_iter_next(&it))) {
        yyjson_val *source =
            find(f(f(yyjson_doc_get_root(resources[2].doc), "payload"), "water_inputs"), str(value, "id"));
        if (!source) {
            st = fail(e, BC_CONFLICT, "WATER_CYCLE_WATER_REQUIRED");
            break;
        }
        st = projected(&c, value, source, e);
        if (st == BC_OK)
            st = actual(&c, "whole_life", "WaterInputExtension", source, e);
        if (st == BC_OK)
            st = reviewed(&c, "whole_life", "WaterInputExtension", source, e);
        char digest[65];
        if (st == BC_OK)
            st = hash(&c, "whole_life", source, digest, e);
        yyjson_mut_val *ref = d ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK && (!ref || !cj_string(d, ref, "id", str(source, "id")) ||
                            !cj_string(d, ref, "content_hash", digest) || !yyjson_mut_arr_append(water, ref)))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    }
    for (size_t i = 0; st == BC_OK && i < 3; ++i) {
        yyjson_val *r = yyjson_doc_get_root(resources[i].doc);
        yyjson_mut_val *ref = yyjson_mut_obj(d), *entry = yyjson_mut_obj(d);
        if (!ref || !entry || !cj_string(d, entry, "resource_type", types[i]) ||
            !cj_copy(d, ref, "id", f(r, "id")) || !cj_copy(d, ref, "content_hash", f(r, "content_hash")) ||
            !yyjson_mut_obj_add_val(d, entry, "revision", ref) ||
            !yyjson_mut_arr_append(resource_refs, entry))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    }
    Custody plain = c;
    plain.doc = NULL;
    plain.pins = NULL;
    plain.heads = NULL;
    plain.artifacts = NULL;
    if (st == BC_OK)
        st = current_head(&plain, "base", "project", project, &current, "Project", e);
    yyjson_mut_arr_iter pins = yyjson_mut_arr_iter_with(c.pins);
    yyjson_mut_val *pin;
    while (st == BC_OK && (pin = yyjson_mut_arr_iter_next(&pins))) {
        const char *kind = yyjson_mut_get_str(yyjson_mut_obj_get(pin, "kind"));
        if (!kind || !review_kind(kind))
            continue;
        const char *ns = yyjson_mut_get_str(yyjson_mut_obj_get(pin, "namespace")),
                   *rid = yyjson_mut_get_str(yyjson_mut_obj_get(pin, "id")),
                   *digest = yyjson_mut_get_str(yyjson_mut_obj_get(pin, "content_hash"));
        BcJson record = {0};
        st = exact(&plain, ns, kind, rid, digest, &record, e);
        yyjson_mut_val *entry = yyjson_mut_obj(d), *ref = yyjson_mut_obj(d);
        if (st == BC_OK &&
            (!entry || !ref || !yyjson_mut_arr_append(review_pins, yyjson_mut_val_mut_copy(d, pin)) ||
             !cj_string(d, entry, "namespace", ns) || !cj_string(d, entry, "kind", kind) ||
             !cj_string(d, ref, "id", rid) || !cj_string(d, ref, "content_hash", digest) ||
             !yyjson_mut_obj_add_val(d, entry, "revision", ref) ||
             !cj_copy(d, entry, "record", yyjson_doc_get_root(record.doc)) ||
             !yyjson_mut_arr_append(reviews, entry)))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
        bc_json_free(&record);
    }
    PGresult *head = NULL;
    BcJson previous = {0};
    if (st == BC_OK)
        st = db(&plain,
                "SELECT record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND "
                "project_id=$2::uuid AND namespace='base' AND slot_kind='water_cycle.binding' AND "
                "slot_id=$3::uuid AND record_kind='WaterCycleBinding' FOR SHARE",
                3, (const char *[]){s->workspace, project, str(f(mv, "source_document"), "cycle_id")}, &head,
                e);
    yyjson_mut_val *binding_ref = d ? yyjson_mut_null(d) : NULL;
    if (st == BC_OK && PQntuples(head) == 1) {
        st = exact(&plain, "base", "WaterCycleBinding", PQgetvalue(head, 0, 0), PQgetvalue(head, 0, 1),
                   &previous, e);
        if (st == BC_OK) {
            Custody old = plain;
            old.current = false;
            st = binding_originals(&old, yyjson_doc_get_root(previous.doc), e);
        }
        binding_ref = yyjson_mut_obj(d);
        if (st == BC_OK && (!binding_ref || !cj_string(d, binding_ref, "id", PQgetvalue(head, 0, 0)) ||
                            !cj_string(d, binding_ref, "content_hash", PQgetvalue(head, 0, 1))))
            st = fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    }
    yyjson_val *pv = yyjson_doc_get_root(current.doc);
    ok = ok && cj_string(d, v, "project_id", project) && cj_copy(d, model_ref, "id", f(mv, "id")) &&
         cj_copy(d, model_ref, "content_hash", f(mv, "content_hash")) &&
         yyjson_mut_obj_add_val(d, v, "prepared_model_revision", model_ref) &&
         cj_copy(d, project_ref, "id", f(pv, "id")) &&
         cj_copy(d, project_ref, "content_hash", f(pv, "content_hash")) &&
         yyjson_mut_obj_add_val(d, v, "source_project", project_ref) &&
         yyjson_mut_obj_add_val(d, v, "current_binding_revision", binding_ref) &&
         yyjson_mut_obj_add_val(d, v, "water_input_revisions", water) &&
         yyjson_mut_obj_add_val(d, v, "factor_revisions", factors) &&
         yyjson_mut_obj_add_val(d, v, "resource_revisions", resource_refs) &&
         yyjson_mut_obj_add_val(d, v, "accepted_review_revisions", review_pins) &&
         yyjson_mut_obj_add_val(d, v, "review_records", reviews);
    if (st == BC_OK)
        st = ok ? cj_freeze(s->allocator, d, v, WC_BYTES, out, e)
                : fail(e, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY");
    if (st == BC_OK)
        st =
            bc_schema_validate(schemas, "water_cycle_rt", "BindingSources", yyjson_doc_get_root(out->doc), e);
    PQclear(head);
    bc_json_free(&previous);
    yyjson_mut_doc_free(d);
    bc_json_free(&current);
    for (size_t i = 0; i < 3; ++i)
        bc_json_free(&resources[i]);
    bc_json_free(&model);
    yyjson_mut_doc_free(c.doc);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
