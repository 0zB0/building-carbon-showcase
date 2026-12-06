#define _POSIX_C_SOURCE 200809L
#include "bc/average_replacement_sources.h"
#include "internal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static yyjson_val *f(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *s(yyjson_val *v, const char *key) {
    const char *p = yyjson_get_str(f(v, key));
    return p ? p : "";
}
static yyjson_val *base_of(yyjson_val *v) {
    return f(v, "base_bundle") ? f(v, "base_bundle") : v;
}
static BcStatus bad(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "average_replacements",
                    "Native period accounting source custody is unavailable");
}
static BcStatus query(PGconn *connection, const char *sql, int count, const char *const *p, PGresult **out,
                      BcError *e) {
    *out = PQexecParams(connection, sql, count, NULL, p, NULL, NULL, 1);
    if (!*out || PQresultStatus(*out) != PGRES_TUPLES_OK) {
        PQclear(*out);
        *out = NULL;
        return bad(e, BC_STORAGE_FAILURE, "AVERAGE_DATABASE");
    }
    return BC_OK;
}
static BcStatus exact(PGconn *connection, BcAllocator *a, BcSchemaRegistry *schemas, const char *workspace,
                      const char *project, const BcRecordRef *ref, BcJson *out, BcError *e) {
    *out = (BcJson){0};
    PGresult *rows = NULL;
    BcStatus status = query(
        connection,
        "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND octet_length(raw_bytes)<=16777216",
        6, (const char *[]){workspace, project, ref->namespace_name, ref->kind, ref->id, ref->hash}, &rows,
        e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_RECORD_MISSING");
    if (status == BC_OK)
        status = bc_json_parse(a, PQgetvalue(rows, 0, 0), (size_t)PQgetlength(rows, 0, 0), NULL, out, e);
    PQclear(rows);
    yyjson_val *v = yyjson_doc_get_root(out->doc);
    const char *definition = !strcmp(ref->kind, "AverageReplacementBinding")           ? "Binding"
                             : !strcmp(ref->kind, "AverageReplacementSnapshotCapture") ? "SnapshotCapture"
                                                                                       : NULL;
    if (status == BC_OK && definition)
        status = bc_schema_validate(schemas, "average_rt", definition, v, e);
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest(
            a, !strcmp(ref->namespace_name, "whole_life") ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE, v,
            "record", hash, e);
    if (status == BC_OK && (strcmp(ref->hash, hash) || strcmp(ref->id, s(v, "id")) ||
                            (f(v, "workspace_id") && strcmp(workspace, s(v, "workspace_id"))) ||
                            (f(v, "project_id") && strcmp(project, s(v, "project_id")))))
        status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_RECORD_INTEGRITY");
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
static BcStatus edge(PGconn *connection, const char *workspace, const char *project, const BcRecordRef *owner,
                     const char *relation, const BcRecordRef *target, BcError *e) {
    PGresult *rows = NULL;
    BcStatus status = query(
        connection,
        "SELECT 'present'::text FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND source_namespace=$3 AND source_kind=$4 AND source_id=$5::uuid AND source_hash=$6 AND "
        "relation=$7 AND target_namespace=$8 AND target_kind=$9 AND target_id=$10::uuid AND target_hash=$11",
        11,
        (const char *[]){workspace, project, owner->namespace_name, owner->kind, owner->id, owner->hash,
                         relation, target->namespace_name, target->kind, target->id, target->hash},
        &rows, e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_EDGE_MISSING");
    PQclear(rows);
    return status;
}
static BcStatus bindings_from_refs(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                   const char *project, yyjson_val *refs, bool current, BcJson *out,
                                   BcError *e) {
    *out = (BcJson){0};
    if (!yyjson_is_arr(refs) || !yyjson_arr_size(refs) || yyjson_arr_size(refs) > 128)
        return bad(e, BC_CONFLICT, "AVERAGE_BINDING_METADATA");
    yyjson_mut_doc *doc = cj_doc(store->allocator);
    yyjson_mut_val *values = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, values);
    BcStatus status = values ? BC_OK : bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    yyjson_val *ref;
    yyjson_arr_iter it = yyjson_arr_iter_with(refs);
    while (status == BC_OK && (ref = yyjson_arr_iter_next(&it))) {
        status = bc_schema_validate(schemas, "base", "RevisionRef", ref, e);
        BcJson binding = {0};
        BcRecordRef wanted = {"base", "AverageReplacementBinding", s(ref, "id"), s(ref, "content_hash"),
                              "record"};
        if (status == BC_OK)
            status = bc_average_replacement_binding_read(store, schemas, fs, project, &wanted, current,
                                                         &binding, e);
        if (status == BC_OK &&
            !yyjson_mut_arr_append(values, yyjson_val_mut_copy(doc, yyjson_doc_get_root(binding.doc))))
            status = bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
        bc_json_free(&binding);
    }
    if (status == BC_OK)
        status = cj_freeze(store->allocator, doc, values, 16777216, out, e);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus base_index(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                           yyjson_val *snapshot, BcJson *out, BcRecordRef *ref, char id[37], char hash[65],
                           BcError *e) {
    PGresult *rows = NULL;
    BcStatus status = query(
        store->connection,
        "SELECT snapshot_id::text,index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='base' AND snapshot_id=$3::uuid AND result_hash=$4 LIMIT 2",
        4, (const char *[]){store->workspace, project, s(snapshot, "id"), s(snapshot, "result_hash")}, &rows,
        e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_BASE_SNAPSHOT_PIN");
    if (status == BC_OK) {
        (void)snprintf(id, 37, "%s", PQgetvalue(rows, 0, 0));
        (void)snprintf(hash, 65, "%s", PQgetvalue(rows, 0, 1));
        *ref = (BcRecordRef){"base", "CalculationSnapshotIndex", id, hash, "record"};
        status = exact(store->connection, store->allocator, schemas, store->workspace, project, ref, out, e);
    }
    PQclear(rows);
    return status;
}
BcStatus bc_average_replacement_sources_enqueue(BcStore *store, BcSchemaRegistry *schemas,
                                                BcArtifactStore *fs, const char *project, yyjson_val *bundle,
                                                const BcCalculationJobMetadata *metadata, BcJson *out,
                                                BcError *e) {
    *out = (BcJson){0};
    (void)metadata;
    yyjson_val *base = base_of(bundle);
    if (!bc_average_replacement_capture_required(base))
        return BC_OK;
    BcJson bindings = {0}, capture = {0}, index = {0};
    BcStatus status = BC_OK;
    if (f(bundle, "base_bundle")) {
        BcRecordRef ref = {0};
        char id[37], hash[65];
        status = base_index(store, schemas, project, f(bundle, "base_calculation_snapshot"), &index, &ref, id,
                            hash, e);
        bool found = false;
        if (status == BC_OK)
            status =
                bc_average_replacement_capture_read(store, schemas, fs, project, &ref, &capture, &found, e);
        if (status == BC_OK && !found)
            status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_REQUIRED");
        if (status == BC_OK) {
            yyjson_val *rows = f(yyjson_doc_get_root(capture.doc), "bindings");
            yyjson_mut_doc *doc = cj_doc(store->allocator);
            yyjson_mut_val *v = doc ? yyjson_val_mut_copy(doc, rows) : NULL;
            if (doc)
                yyjson_mut_doc_set_root(doc, v);
            status = v ? cj_freeze(store->allocator, doc, v, 16777216, &bindings, e)
                       : bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
            yyjson_mut_doc_free(doc);
        }
    } else
        status = bc_average_replacement_bindings_load(store, schemas, fs, project,
                                                      f(base, "resource_revisions"), &bindings, e);
    if (status == BC_OK)
        status = bc_average_replacement_gate_bundle(store->allocator, schemas,
                                                    yyjson_doc_get_root(bindings.doc), base, NULL, NULL, e);
    yyjson_mut_doc *doc = cj_doc(store->allocator);
    yyjson_mut_val *refs = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, refs);
    if (status == BC_OK && !refs)
        status = bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    yyjson_val *binding;
    yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_doc_get_root(bindings.doc));
    while (status == BC_OK && (binding = yyjson_arr_iter_next(&it))) {
        BcRecordRef ref = {"base", "AverageReplacementBinding", s(binding, "id"), s(binding, "content_hash"),
                           "record"};
        BcJson current = {0};
        status = bc_average_replacement_binding_read(store, schemas, fs, project, &ref, true, &current, e);
        bc_json_free(&current);
        yyjson_mut_val *v = yyjson_mut_obj(doc);
        if (status == BC_OK && (!v || !cj_string(doc, v, "id", s(binding, "id")) ||
                                !cj_string(doc, v, "content_hash", s(binding, "content_hash")) ||
                                !yyjson_mut_arr_append(refs, v)))
            status = bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    }
    if (status == BC_OK)
        status = cj_freeze(store->allocator, doc, refs, 65536, out, e);
    yyjson_mut_doc_free(doc);
    bc_json_free(&bindings);
    bc_json_free(&capture);
    bc_json_free(&index);
    return status;
}
BcStatus bc_average_replacement_sources_current(BcStore *store, BcSchemaRegistry *schemas,
                                                BcArtifactStore *fs, const char *project, yyjson_val *payload,
                                                yyjson_val *bundle, BcError *e) {
    yyjson_val *base = base_of(bundle), *refs = f(f(payload, "metadata"), "average_replacement_bindings");
    bool needed = bc_average_replacement_capture_required(base);
    if (!needed && !refs)
        return BC_OK;
    if (!needed)
        return bad(e, BC_INVALID_INPUT, "AVERAGE_PROFILE_OPT_IN_REQUIRED");
    BcJson bindings = {0};
    BcStatus status = bindings_from_refs(store, schemas, fs, project, refs, true, &bindings, e);
    if (status == BC_OK)
        status = bc_average_replacement_gate_bundle(store->allocator, schemas,
                                                    yyjson_doc_get_root(bindings.doc), base, NULL, NULL, e);
    bc_json_free(&bindings);
    return status;
}
static bool same_pin(yyjson_val *a, yyjson_val *b) {
    return bc_json_equal(f(a, "id"), f(b, "id")) && bc_json_equal(f(a, "content_hash"), f(b, "content_hash"));
}
static BcStatus unique_append(yyjson_mut_doc *doc, yyjson_mut_val *array, yyjson_val *value,
                              const char *first, const char *second, BcError *e) {
    yyjson_mut_val *v;
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(array);
    while ((v = yyjson_mut_arr_iter_next(&it))) {
        const char *key = yyjson_mut_get_str(yyjson_mut_obj_get(v, first));
        const char *other = second ? yyjson_mut_get_str(yyjson_mut_obj_get(v, second)) : NULL;
        const char *ns = yyjson_mut_get_str(yyjson_mut_obj_get(v, "namespace"));
        bool same_namespace = (!ns && !f(value, "namespace")) || (ns && !strcmp(ns, s(value, "namespace")));
        if (same_namespace && key && !strcmp(key, s(value, first)) &&
            (!second || (other && !strcmp(other, s(value, second))))) {
            yyjson_doc *existing = yyjson_mut_val_imut_copy(v, NULL);
            if (!existing)
                return bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
            bool equal = bc_json_equal(yyjson_doc_get_root(existing), value);
            yyjson_doc_free(existing);
            return equal ? BC_OK : bad(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_PIN_CONFLICT");
        }
    }
    return yyjson_mut_arr_append(array, yyjson_val_mut_copy(doc, value))
               ? BC_OK
               : bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
}
static BcStatus closure_pins(BcStore *store, const char *project, yyjson_val *bindings, yyjson_mut_doc *doc,
                             yyjson_mut_val *pins, yyjson_mut_val *artifacts, BcError *e) {
    yyjson_val *binding;
    yyjson_arr_iter it = yyjson_arr_iter_with(bindings);
    BcStatus status = BC_OK;
    while (status == BC_OK && (binding = yyjson_arr_iter_next(&it))) {
        PGresult *rows = NULL;
        status = query(
            store->connection,
            "WITH RECURSIVE closure(ns,kind,id,hash) AS(SELECT "
            "'base'::text,'AverageReplacementBinding'::text,$3::uuid,$4::text UNION SELECT "
            "e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM closure c JOIN "
            "carbon.record_edges e ON e.workspace_id=$1::uuid AND e.project_id=$2::uuid "
            "AND(e.source_namespace,e.source_kind,e.source_id,e.source_hash)=(c.ns,c.kind,c.id,c.hash) WHERE "
            "e.relation "
            "IN('source','payload','input_dependency','dependency','subject','target_product','application_"
            "requirements','library_identity_source')) SELECT ns,kind,id::text,hash FROM closure WHERE ns "
            "IN('base','whole_life') AND kind NOT "
            "IN('PhysicalFlow','LifecycleEvent','AverageReplacementSnapshotCapture') ORDER BY ns,kind,id "
            "LIMIT 8193",
            4, (const char *[]){store->workspace, project, s(binding, "id"), s(binding, "content_hash")},
            &rows, e);
        if (status == BC_OK && PQntuples(rows) > 8192)
            status = bad(e, BC_RESOURCE_LIMIT, "AVERAGE_CAPTURE_RECORD_LIMIT");
        for (int i = 0; status == BC_OK && i < PQntuples(rows); i++) {
            yyjson_mut_val *v = yyjson_mut_obj(doc);
            bool ok = v && cj_string(doc, v, "namespace", PQgetvalue(rows, i, 0)) &&
                      cj_string(doc, v, "kind", PQgetvalue(rows, i, 1)) &&
                      cj_string(doc, v, "id", PQgetvalue(rows, i, 2)) &&
                      cj_string(doc, v, "content_hash", PQgetvalue(rows, i, 3)) &&
                      cj_string(doc, v, "hash_kind", "record");
            yyjson_doc *copy = ok ? yyjson_mut_val_imut_copy(v, NULL) : NULL;
            if (status == BC_OK && !copy)
                status = bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
            if (status == BC_OK)
                status = unique_append(doc, pins, yyjson_doc_get_root(copy), "kind", "id", e);
            yyjson_doc_free(copy);
        }
        PQclear(rows);
        yyjson_val *artifact;
        yyjson_arr_iter sources = yyjson_arr_iter_with(f(binding, "source_artifacts"));
        while (status == BC_OK && (artifact = yyjson_arr_iter_next(&sources)))
            status = unique_append(doc, artifacts, artifact, "artifact_id", NULL, e);
    }
    return status;
}
BcStatus bc_average_replacement_sources_publish(BcStore *store, BcSchemaRegistry *schemas,
                                                BcArtifactStore *fs, const char *project, yyjson_val *payload,
                                                yyjson_val *bundle, yyjson_val *snapshot,
                                                const BcRecordRef *index, atomic_bool *stopped, BcError *e) {
    if (!bc_average_replacement_capture_required(base_of(bundle)))
        return BC_OK;
    if (stopped && atomic_load(stopped))
        return bad(e, BC_CANCELLED, "AVERAGE_CANCELLED");
    BcJson bindings = {0};
    BcStatus status =
        bindings_from_refs(store, schemas, fs, project,
                           f(f(payload, "metadata"), "average_replacement_bindings"), true, &bindings, e);
    yyjson_mut_doc *doc = cj_doc(store->allocator);
    yyjson_mut_val *pins = doc ? yyjson_mut_arr(doc) : NULL, *sources = doc ? yyjson_mut_arr(doc) : NULL;
    if (status == BC_OK && (!pins || !sources))
        status = bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (status == BC_OK)
        status = closure_pins(store, project, yyjson_doc_get_root(bindings.doc), doc, pins, sources, e);
    BcJson base_index_doc = {0};
    BcRecordRef parent = {0};
    char parent_id[37], parent_hash[65];
    if (status == BC_OK && f(bundle, "base_bundle"))
        status = base_index(store, schemas, project, f(bundle, "base_calculation_snapshot"), &base_index_doc,
                            &parent, parent_id, parent_hash, e);
    yyjson_doc *pin_doc = status == BC_OK ? yyjson_mut_val_imut_copy(pins, NULL) : NULL,
               *source_doc = status == BC_OK ? yyjson_mut_val_imut_copy(sources, NULL) : NULL;
    if (status == BC_OK && (!pin_doc || !source_doc))
        status = bad(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    BcAverageReplacementCaptureMetadata metadata = {s(snapshot, "id"), s(snapshot, "created_at"),
                                                    s(snapshot, "created_by")};
    BcJson capture = {0};
    if (status == BC_OK)
        status = bc_average_replacement_capture(store->allocator, schemas, yyjson_doc_get_root(bindings.doc),
                                                snapshot, yyjson_doc_get_root(pin_doc),
                                                yyjson_doc_get_root(source_doc), &metadata, &capture, e);
    yyjson_val *value = yyjson_doc_get_root(capture.doc);
    BcRecordRef ref = {"base", "AverageReplacementSnapshotCapture", s(value, "id"), s(value, "content_hash"),
                       "record"};
    if (status == BC_OK)
        status = bc_average_replacement_capture_records_validate(store->connection, store->allocator, schemas,
                                                                 fs, store->workspace, project, value, e);
    if (status == BC_OK)
        status = cj_record(store, project, "AverageReplacementSnapshotCapture", value, e);
    if (status == BC_OK)
        status = bc_store_link(store, project, index, "average_replacement_capture", &ref, e);
    if (status == BC_OK)
        status = bc_store_link(store, project, &ref, "average_snapshot", index, e);
    if (status == BC_OK && parent.kind)
        status = bc_store_link(store, project, &ref, "base_snapshot", &parent, e);
    yyjson_val *pin;
    yyjson_arr_iter it = yyjson_arr_iter_with(f(value, "record_pins"));
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        BcRecordRef target = {s(pin, "namespace"), s(pin, "kind"), s(pin, "id"), s(pin, "content_hash"),
                              "record"};
        status = bc_store_link(store, project, &ref, "source", &target, e);
    }
    yyjson_doc_free(pin_doc);
    yyjson_doc_free(source_doc);
    yyjson_mut_doc_free(doc);
    bc_json_free(&capture);
    bc_json_free(&bindings);
    bc_json_free(&base_index_doc);
    return status;
}
BcStatus bc_average_replacement_sources_captured_validate(PGconn *connection, BcAllocator *a,
                                                          BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                                          const char *workspace, const char *project,
                                                          yyjson_val *capture, yyjson_val *snapshot,
                                                          yyjson_val *index, BcError *e) {
    yyjson_val *bundle = f(snapshot, "input_bundle"), *base = base_of(bundle);
    BcStatus status = bc_average_replacement_captured_validate(a, schemas, capture, snapshot, base, e);
    if (status != BC_OK || !capture || yyjson_is_null(capture))
        return status;
    if (strcmp(s(capture, "snapshot_id"), s(index, "id")) ||
        strcmp(s(capture, "result_hash"), s(index, "result_hash")) ||
        strcmp(s(capture, "input_hash"), s(index, "input_hash")) ||
        !same_pin(f(index, "scenario_revision"), f(bundle, "scenario_revision")))
        return bad(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_SNAPSHOT_PIN");
    if (status == BC_OK)
        status = bc_average_replacement_capture_records_validate(connection, a, schemas, fs, workspace,
                                                                 project, capture, e);
    bool extended = f(bundle, "base_bundle") != NULL;
    const char *ns = extended ? "whole_life" : "base",
               *kind = extended ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex";
    BcRecordRef ir = {ns, kind, s(index, "id"), s(index, "content_hash"), "record"},
                cr = {"base", "AverageReplacementSnapshotCapture", s(capture, "id"),
                      s(capture, "content_hash"), "record"};
    if (status == BC_OK)
        status = edge(connection, workspace, project, &ir, "average_replacement_capture", &cr, e);
    if (status == BC_OK)
        status = edge(connection, workspace, project, &cr, "average_snapshot", &ir, e);
    yyjson_val *pin;
    yyjson_arr_iter it = yyjson_arr_iter_with(f(capture, "record_pins"));
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        BcRecordRef target = {s(pin, "namespace"), s(pin, "kind"), s(pin, "id"), s(pin, "content_hash"),
                              "record"};
        status = edge(connection, workspace, project, &cr, "source", &target, e);
    }
    if (status == BC_OK && extended) {
        PGresult *rows = NULL;
        status = query(
            connection,
            "SELECT index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
            "project_id=$2::uuid AND namespace='base' AND snapshot_id=$3::uuid AND result_hash=$4 LIMIT 2",
            4,
            (const char *[]){workspace, project, s(f(bundle, "base_calculation_snapshot"), "id"),
                             s(f(bundle, "base_calculation_snapshot"), "result_hash")},
            &rows, e);
        if (status == BC_OK && PQntuples(rows) != 1)
            status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_BASE_SNAPSHOT_PIN");
        if (status == BC_OK) {
            BcRecordRef target = {"base", "CalculationSnapshotIndex",
                                  s(f(bundle, "base_calculation_snapshot"), "id"), PQgetvalue(rows, 0, 0),
                                  "record"};
            status = edge(connection, workspace, project, &cr, "base_snapshot", &target, e);
        }
        PQclear(rows);
    }
    return status;
}

/* A cheap legacy witness is an exact immutable Index -> Scenario -> Profile
 * closure. Absent metadata/capture edges alone never prove a legacy input. */
static BcStatus legacy_profile(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                               const BcRecordRef *index, bool *legacy, BcError *e) {
    *legacy = false;
    PGresult *rows = NULL;
    BcStatus status =
        query(store->connection,
              "SELECT p.id::text,p.content_hash,p.raw_bytes FROM carbon.record_edges si JOIN "
              "carbon.record_edges sp "
              "ON(sp.workspace_id,sp.project_id,sp.source_namespace,sp.source_kind,sp.source_id,sp.source_"
              "hash)=(si.workspace_id,si.project_id,si.target_namespace,si.target_kind,si.target_id,si."
              "target_hash) JOIN carbon.records p "
              "ON(p.workspace_id,p.project_id,p.namespace,p.kind,p.id,p.content_hash)=(sp.workspace_id,sp."
              "project_id,sp.target_namespace,sp.target_kind,sp.target_id,sp.target_hash) WHERE "
              "si.workspace_id=$1::uuid AND si.project_id=$2::uuid AND si.source_namespace='base' AND "
              "si.source_kind='CalculationSnapshotIndex' AND si.source_id=$3::uuid AND si.source_hash=$4 AND "
              "si.relation='input_scenario' AND si.target_namespace='base' AND "
              "si.target_kind='ScenarioRevision' AND sp.target_namespace='base' AND "
              "sp.target_kind='MethodologyProfileRevision' AND octet_length(p.raw_bytes)<=4194304 LIMIT 65",
              4, (const char *[]){store->workspace, project, index->id, index->hash}, &rows, e);
    if (status == BC_OK && PQntuples(rows) > 0 && PQntuples(rows) < 65)
        *legacy = true;
    for (int i = 0; status == BC_OK && *legacy && i < PQntuples(rows); i++) {
        BcJson profile = {0};
        status = bc_json_parse(store->allocator, PQgetvalue(rows, i, 2), (size_t)PQgetlength(rows, i, 2),
                               NULL, &profile, e);
        yyjson_val *value = yyjson_doc_get_root(profile.doc);
        char hash[65];
        if (status == BC_OK)
            status = bc_schema_validate(schemas, "base", "MethodologyProfileRevision", value, e);
        if (status == BC_OK)
            status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", hash, e);
        if (status == BC_OK &&
            (strcmp(hash, PQgetvalue(rows, i, 1)) || strcmp(s(value, "id"), PQgetvalue(rows, i, 0))))
            status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_PROFILE_PROVENANCE");
        yyjson_val *rule;
        yyjson_arr_iter it = yyjson_arr_iter_with(f(value, "rules"));
        while ((rule = yyjson_arr_iter_next(&it)))
            if (!strcmp(s(rule, "strategy_id"), BC_AVERAGE_REPLACEMENT_COUNT) ||
                !strcmp(s(rule, "strategy_id"), BC_AVERAGE_REPLACEMENT_SCHEDULE))
                *legacy = false;
        bc_json_free(&profile);
    }
    PQclear(rows);
    return status;
}
static BcStatus stored_snapshot(BcStore *store, BcSchemaRegistry *schemas, const char *id, BcJson *index,
                                char project[37], BcArtifact *artifact, bool *extended, char index_hash[65],
                                BcError *e) {
    PGresult *rows = NULL;
    BcStatus status =
        query(store->connection,
              "SELECT namespace,project_id::text,artifact_sha256,artifact_length::text,index_hash FROM "
              "carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND snapshot_id=$2::uuid ORDER BY "
              "project_id LIMIT 2",
              2, (const char *[]){store->workspace, id}, &rows, e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bad(e, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    if (status == BC_OK) {
        const char *ns = PQgetvalue(rows, 0, 0);
        if (strcmp(ns, "base") && strcmp(ns, "whole_life_inputs_0_3"))
            status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_SNAPSHOT_NAMESPACE");
        *extended = !strcmp(ns, "whole_life_inputs_0_3");
        (void)snprintf(project, 37, "%s", PQgetvalue(rows, 0, 1));
        (void)snprintf(artifact->sha256, sizeof(artifact->sha256), "%s", PQgetvalue(rows, 0, 2));
        (void)snprintf(index_hash, 65, "%s", PQgetvalue(rows, 0, 4));
        char *end = NULL;
        errno = 0;
        unsigned long long length = strtoull(PQgetvalue(rows, 0, 3), &end, 10);
        if (errno || !end || *end || !length || length > BC_CALCULATION_JOB_ARTIFACT_BYTES)
            status = bad(e, BC_RESOURCE_LIMIT, "AVERAGE_SNAPSHOT_BYTE_LIMIT");
        else
            artifact->byte_length = (uint64_t)length;
    }
    PQclear(rows);
    BcRecordRef ref = {*extended ? "whole_life" : "base",
                       *extended ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex", id,
                       index_hash, "record"};
    if (status == BC_OK)
        status =
            exact(store->connection, store->allocator, schemas, store->workspace, project, &ref, index, e);
    return status;
}
BcStatus bc_average_replacement_sources_snapshot_guard(BcStore *store, BcSchemaRegistry *schemas,
                                                       BcArtifactStore *fs, const char *id, BcError *e) {
    if (!store || !schemas || !fs || !cj_id(id))
        return bad(e, BC_INVALID_INPUT, "AVERAGE_SNAPSHOT_ARGUMENT");
    BcStatus status = bc_store_require_role(store, store->role, e);
    char project[37] = {0}, index_hash[65] = {0};
    bool extended = false;
    BcArtifact artifact = {0};
    BcJson index = {0};
    if (status == BC_OK)
        status = stored_snapshot(store, schemas, id, &index, project, &artifact, &extended, index_hash, e);
    BcRecordRef ref = {extended ? "whole_life" : "base",
                       extended ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex", id,
                       index_hash, "record"};
    BcJson inherited = {0};
    BcRecordRef base_ref = ref;
    char base_id[37] = {0}, base_hash[65] = {0};
    bool base_known = !extended;
    if (status == BC_OK && extended) {
        yyjson_val *value = yyjson_doc_get_root(index.doc);
        PGresult *rows = NULL;
        status = query(store->connection,
                       "SELECT b.snapshot_id::text,b.index_hash FROM carbon.whole_life_inputs i JOIN "
                       "carbon.calculation_snapshots b "
                       "ON(b.workspace_id,b.project_id,b.snapshot_id,b.result_hash)=(i.workspace_id,i."
                       "project_id,i.base_snapshot_id,i.base_result_hash) WHERE i.workspace_id=$1::uuid AND "
                       "i.project_id=$2::uuid AND i.input_hash=$3 AND i.scenario_revision_id=$4::uuid AND "
                       "i.scenario_hash=$5 AND i.purpose='calculation_input' AND b.namespace='base' LIMIT 2",
                       5,
                       (const char *[]){store->workspace, project, s(value, "input_hash"),
                                        s(f(value, "scenario_revision"), "id"),
                                        s(f(value, "scenario_revision"), "content_hash")},
                       &rows, e);
        if (status == BC_OK && PQntuples(rows) == 1) {
            (void)snprintf(base_id, 37, "%s", PQgetvalue(rows, 0, 0));
            (void)snprintf(base_hash, 65, "%s", PQgetvalue(rows, 0, 1));
            base_ref = (BcRecordRef){"base", "CalculationSnapshotIndex", base_id, base_hash, "record"};
            status = exact(store->connection, store->allocator, schemas, store->workspace, project, &base_ref,
                           &inherited, e);
            if (status == BC_OK)
                base_known = true;
        }
        PQclear(rows);
    }
    bool legacy = false;
    if (status == BC_OK && base_known)
        status = legacy_profile(store, schemas, project, &base_ref, &legacy, e);
    if (status == BC_OK && legacy) {
        bc_json_free(&index);
        bc_json_free(&inherited);
        return BC_OK;
    }
    /* Source ACL was checked by the snapshot reader before this call; the
     * capture reader additionally checks original proof/source grants and FS. */
    int fd = -1;
    void *mapped = MAP_FAILED;
    BcJson snapshot = {0}, capture = {0};
    bool found = false;
    if (status == BC_OK)
        status = bc_artifact_open_verified(fs, &artifact, &fd, e);
    if (status == BC_OK) {
        mapped = mmap(NULL, (size_t)artifact.byte_length, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            status = bad(e, BC_STORAGE_FAILURE, "AVERAGE_SNAPSHOT_MAP");
    }
    if (status == BC_OK)
        status = bc_calculation_private_parse(store->allocator, mapped, (size_t)artifact.byte_length,
                                              &snapshot, e);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)artifact.byte_length);
    if (fd >= 0)
        (void)close(fd);
    if (status == BC_OK)
        status = bc_average_replacement_capture_read(store, schemas, fs, project, &ref, &capture, &found, e);
    if (status == BC_OK)
        status = bc_average_replacement_sources_captured_validate(
            store->connection, store->allocator, schemas, fs, store->workspace, project,
            found ? yyjson_doc_get_root(capture.doc) : NULL, yyjson_doc_get_root(snapshot.doc),
            yyjson_doc_get_root(index.doc), e);
    bc_json_free(&snapshot);
    bc_json_free(&capture);
    bc_json_free(&index);
    bc_json_free(&inherited);
    return status;
}
