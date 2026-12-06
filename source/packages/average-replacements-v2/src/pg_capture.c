#define _POSIX_C_SOURCE 200809L
#include "bc/average_v2_capture.h"
#include "pg_internal.h"
#include <sys/mman.h>

#define CAPTURE_REL "average_replacement_capture_v2"
#define SNAPSHOT_REL "average_snapshot_v2"
#define CUSTODY_MEDIA "application/vnd.building-carbon.average-replacement-custody+json;version=0.2.0"
#define PAGE_MEDIA "application/vnd.building-carbon.average-replacement-attributions+json;version=0.2.0"

typedef struct { BcRecordRef ref; yyjson_val *value; } CaptureRecord;
typedef struct { BcJson index, capture; BcRecordRef index_ref, capture_ref; } CaptureParent;

static BcStatus attribution_rows_hash(BcAllocator *allocator, yyjson_val *rows, char hash[65], BcError *error) {
    BcString bytes = {0};
    BcStatus status = bc_canonical_encode_ex(allocator, BC_CANONICAL_JSON, rows, "",
        BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &bytes, error);
    if (status == BC_OK) status = bc_sha256(bytes.data, bytes.len, hash, error);
    bc_string_free(&bytes);
    return status;
}
static yyjson_val *base_input(yyjson_val *input) {
    return af(input, "base_bundle") ? af(input, "base_bundle") : input;
}
static yyjson_mut_val *snapshot_pin(Av2 *w, yyjson_val *snapshot, const char *namespace_name) {
    yyjson_mut_val *pin = ao(w);
    at(w, pin, "namespace", namespace_name);
    av2_copy(w, pin, "id", af(snapshot, "id"));
    av2_copy(w, pin, "input_hash", af(af(snapshot, "input_bundle"), "input_hash"));
    av2_copy(w, pin, "result_hash", af(snapshot, "result_hash"));
    return pin;
}
static yyjson_mut_val *index_snapshot_pin(Av2 *w, yyjson_val *index, const char *namespace_name) {
    yyjson_mut_val *pin = ao(w);
    at(w, pin, "namespace", namespace_name);
    av2_copy(w, pin, "id", af(index, "id"));
    av2_copy(w, pin, "input_hash", af(index, "input_hash"));
    av2_copy(w, pin, "result_hash", af(index, "result_hash"));
    return pin;
}
static void metadata(Av2 *w, yyjson_mut_val *out, V2Pg *p, const char *id,
                      const BcAverageV2CaptureMetadata *m) {
    at(w, out, "id", id);
    at(w, out, "workspace_id", p->store->workspace);
    at(w, out, "project_id", p->project);
    at(w, out, "created_at", m->created_at);
    at(w, out, "created_by", m->created_by);
}
static BcStatus artifact_json(V2Pg *p, yyjson_val *pin, BcJson *out) {
    *out = (BcJson){0};
    BcStatus status = v2pg_artifact(p, pin, true);
    Av2 w = v2pg_work(p);
    BcArtifact artifact = {.byte_length = av2_size(&w, af(pin, "byte_length"))};
    (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", as(af(pin, "sha256")));
    if (status == BC_OK)
        status = w.status;
    int fd = -1;
    if (status == BC_OK)
        status = bc_artifact_open_verified(p->files, &artifact, &fd, p->error);
    void *mapped = MAP_FAILED;
    if (status == BC_OK) {
        mapped = mmap(NULL, (size_t)artifact.byte_length, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_MAP");
    }
    if (status == BC_OK)
        status = bc_calculation_private_parse(p->store->allocator, mapped, (size_t)artifact.byte_length, out, p->error);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)artifact.byte_length);
    if (fd >= 0)
        (void)close(fd);
    return status;
}
static BcStatus snapshot_json(V2Pg *p, yyjson_val *index, BcJson *out) {
    *out = (BcJson){0};
    Av2 w = v2pg_work(p);
    yyjson_val *blob = af(index, "artifact");
    BcArtifact artifact = {.byte_length = av2_size(&w, af(blob, "byte_length"))};
    (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", as(af(blob, "sha256")));
    BcStatus status = w.status;
    if (status == BC_OK && (!artifact.byte_length || artifact.byte_length > BC_CALCULATION_PRIVATE_CANONICAL_BYTES || strlen(artifact.sha256) != 64))
        status = v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_SNAPSHOT_BYTES");
    int fd = -1;
    if (status == BC_OK)
        status = bc_artifact_open_verified(p->files, &artifact, &fd, p->error);
    void *mapped = MAP_FAILED;
    if (status == BC_OK) {
        mapped = mmap(NULL, (size_t)artifact.byte_length, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_SNAPSHOT_MAP");
    }
    if (status == BC_OK)
        status = bc_calculation_private_parse(p->store->allocator, mapped, (size_t)artifact.byte_length, out, p->error);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)artifact.byte_length);
    if (fd >= 0)
        (void)close(fd);
    yyjson_val *snapshot = yyjson_doc_get_root(out->doc), *input = af(snapshot, "input_bundle");
    bool extended = af(input, "base_bundle") != NULL;
    if (status == BC_OK)
        status = bc_schema_validate_ex(p->schemas, extended ? "whole_life" : "base",
            extended ? "ExtendedCalculationSnapshot" : "CalculationSnapshot", snapshot,
            BC_CALCULATION_PRIVATE_SCHEMA_STEPS, p->error);
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest_ex(p->store->allocator, extended ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE,
            snapshot, "result", BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, p->error);
    if (status == BC_OK && (!ai(af(snapshot, "result_hash"), hash) ||
        !ae(af(index, "id"), af(snapshot, "id")) || !ae(af(index, "input_hash"), af(input, "input_hash")) ||
        !ae(af(index, "result_hash"), af(snapshot, "result_hash")) ||
        !ai(af(input, "workspace_id"), p->store->workspace) || !ai(af(base_input(input), "project_id"), p->project)))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_SNAPSHOT_INTEGRITY");
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
static BcStatus snapshot_blob(V2Pg *p, yyjson_val *index) {
    Av2 w = v2pg_work(p);
    yyjson_val *blob = af(index, "artifact");
    BcArtifact artifact = {.byte_length = av2_size(&w, af(blob, "byte_length"))};
    (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", as(af(blob, "sha256")));
    BcStatus status = w.status;
    if (status == BC_OK && (!artifact.byte_length || artifact.byte_length > BC_CALCULATION_PRIVATE_CANONICAL_BYTES))
        status = v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_SNAPSHOT_BYTES");
    int fd = -1;
    if (status == BC_OK)
        status = bc_artifact_open_verified(p->files, &artifact, &fd, p->error);
    if (fd >= 0)
        (void)close(fd);
    return status;
}
static BcStatus capture_edge(V2Pg *p, const BcRecordRef *index, BcJson *capture, bool *found) {
    *capture = (BcJson){0};
    *found = false;
    PGresult *rows = NULL;
    BcStatus status = v2pg_query(p,
        "SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND source_namespace=$3 AND source_kind=$4 AND source_id=$5::uuid "
        "AND source_hash=$6 AND relation='" CAPTURE_REL "' AND target_namespace='base' AND target_kind=$7 LIMIT 2",
        7, (const char *[]){p->store->workspace, p->project, index->namespace_name, index->kind,
            index->id, index->hash, BC_AVERAGE_V2_CAPTURE_KIND}, &rows);
    if (status == BC_OK && PQntuples(rows) > 1)
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_AMBIGUOUS");
    if (status == BC_OK && PQntuples(rows) == 1) {
        BcRecordRef ref = {"base", BC_AVERAGE_V2_CAPTURE_KIND, PQgetvalue(rows, 0, 0), PQgetvalue(rows, 0, 1), "record"};
        status = v2pg_get(p, &ref, capture);
        *found = status == BC_OK;
    }
    PQclear(rows);
    return status;
}
static void parent_free(CaptureParent *parent) {
    bc_json_free(&parent->index);
    bc_json_free(&parent->capture);
    memset(parent, 0, sizeof(*parent));
}
static BcStatus parent_open(V2Pg *p, yyjson_val *input, CaptureParent *parent) {
    memset(parent, 0, sizeof(*parent));
    yyjson_val *base_snapshot = af(input, "base_calculation_snapshot");
    if (!base_snapshot)
        return BC_OK;
    PGresult *rows = NULL;
    BcStatus status = v2pg_query(p,
        "SELECT index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='base' AND snapshot_id=$3::uuid AND input_hash=$4 "
        "AND result_hash=$5 LIMIT 2", 5, (const char *[]){p->store->workspace, p->project,
            as(af(base_snapshot, "id")), as(af(af(base_snapshot, "input_bundle"), "input_hash")),
            as(af(base_snapshot, "result_hash"))}, &rows);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_BASE_SNAPSHOT_PIN");
    if (status == BC_OK) {
        BcRecordRef ref = {"base", "CalculationSnapshotIndex", as(af(base_snapshot, "id")), PQgetvalue(rows, 0, 0), "record"};
        status = v2pg_get(p, &ref, &parent->index);
    }
    PQclear(rows);
    yyjson_val *index = yyjson_doc_get_root(parent->index.doc);
    if (status == BC_OK)
        status = snapshot_blob(p, index);
    if (status == BC_OK) {
        parent->index_ref = v2pg_ref("CalculationSnapshotIndex", index);
        bool found = false;
        status = capture_edge(p, &parent->index_ref, &parent->capture, &found);
        if (status == BC_OK && !found)
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_BASE_CAPTURE_REQUIRED");
        if (status == BC_OK)
            parent->capture_ref = v2pg_ref(BC_AVERAGE_V2_CAPTURE_KIND, yyjson_doc_get_root(parent->capture.doc));
    }
    if (status != BC_OK)
        parent_free(parent);
    return status;
}
static int record_order(const void *left, const void *right) {
    const BcRecordRef *a = &((const CaptureRecord *)left)->ref, *b = &((const CaptureRecord *)right)->ref;
    int order = strcmp(a->namespace_name, b->namespace_name);
    if (!order)
        order = strcmp(a->kind, b->kind);
    return order ? order : strcmp(a->id, b->id);
}
static yyjson_mut_val *record_pins(Av2 *w, BcAverageV2ReadContext *reader,
                                   const BcRecordRef *index, yyjson_val *index_value, CaptureParent *parent) {
    size_t n = bc_average_v2_store_bindings_record_count(reader), bytes = 0;
    if (n > 319997 || !bc_size_multiply(n + 3, sizeof(CaptureRecord), &bytes)) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_CAPTURE_RECORD_LIMIT", "Captured record bound exceeded");
        return NULL;
    }
    CaptureRecord *records = bc_alloc(w->a, bytes);
    if (!records) {
        av2_memory(w);
        return NULL;
    }
    size_t used = 0;
    for (; used < n && av2_step(w); ++used)
        w->status = bc_average_v2_store_bindings_record_at(reader, used, &records[used].ref, &records[used].value, w->error);
    if (w->status == BC_OK)
        records[used++] = (CaptureRecord){*index, index_value};
    if (w->status == BC_OK && parent->index.doc) {
        records[used++] = (CaptureRecord){parent->index_ref, yyjson_doc_get_root(parent->index.doc)};
        records[used++] = (CaptureRecord){parent->capture_ref, yyjson_doc_get_root(parent->capture.doc)};
    }
    if (w->status == BC_OK)
        qsort(records, used, sizeof(*records), record_order);
    yyjson_mut_val *pins = aa(w);
    for (size_t i = 0; i < used && av2_step(w); ++i) {
        if (i && !record_order(&records[i - 1], &records[i])) {
            if (strcmp(records[i - 1].ref.hash, records[i].ref.hash))
                (void)av2_fail(w, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_PIN_CONFLICT", "One captured record identity has contradictory seals");
            continue;
        }
        const BcRecordRef *ref = &records[i].ref;
        yyjson_mut_val *pin = ao(w);
        at(w, pin, "namespace", ref->namespace_name);
        at(w, pin, "kind", ref->kind);
        at(w, pin, "id", ref->id);
        at(w, pin, "content_hash", ref->hash);
        at(w, pin, "hash_kind", ref->hash_kind);
        av2_append(w, pins, pin);
    }
    bc_free(w->a, records);
    return pins;
}
static int value_order(const void *left, const void *right) {
    yyjson_val *a = *(yyjson_val *const *)left, *b = *(yyjson_val *const *)right;
    int order = strcmp(as(af(a, "id")), as(af(b, "id")));
    return order ? order : strcmp(as(af(a, "content_hash")), as(af(b, "content_hash")));
}
static yyjson_mut_val *unique_refs(Av2 *w, yyjson_val **values, size_t n) {
    if (w->status == BC_OK)
        qsort(values, n, sizeof(*values), value_order);
    yyjson_mut_val *refs = aa(w);
    for (size_t i = 0; i < n && av2_step(w); ++i) {
        if (i && !value_order(&values[i - 1], &values[i]))
            continue;
        if (i && ae(af(values[i - 1], "id"), af(values[i], "id")))
            (void)av2_fail(w, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_PIN_CONFLICT", "One native record identity has contradictory seals");
        av2_append(w, refs, av2_pin(w, values[i]));
    }
    return refs;
}
static BcStatus artifact_write(V2Pg *p, yyjson_val *value, const char *artifact_id,
                                const char *media, const char *project_revision, BcJson *out) {
    *out = (BcJson){0};
    BcString raw = {0};
    BcStatus status = bc_canonical_encode_ex(p->store->allocator, BC_CANONICAL_BASE, value, "",
        BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &raw, p->error);
    BcArtifact stored = {0};
    if (status == BC_OK)
        status = bc_artifact_put(p->files, raw.data, raw.len, &stored, p->error);
    bc_string_free(&raw);
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    w.status = status;
    yyjson_mut_val *meta = ao(&w);
    at(&w, meta, "artifact_id", artifact_id);
    at(&w, meta, "sha256", stored.sha256);
    an(&w, meta, "byte_length", (size_t)stored.byte_length);
    at(&w, meta, "media_type", media);
    at(&w, meta, "redistribution", "reference_only");
    status = av2_finish(&w, meta, "SourceArtifact", out);
    if (status == BC_OK)
        status = v2pg_artifact_publish(p, yyjson_doc_get_root(out->doc), project_revision);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
static yyjson_val *selected_resource(V2Pg *p, yyjson_val *base) {
    yyjson_val *resource = NULL, *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(af(base, "resource_revisions"));
    while ((value = yyjson_arr_iter_next(&it))) {
        if (!ai(af(value, "resource_type"), "lifecycle_plan"))
            continue;
        if (!ap(af(value, "payload"), af(base, "lifecycle_plan")))
            continue;
        if (resource) {
            (void)v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_AMBIGUOUS");
            return NULL;
        }
        resource = value;
    }
    return resource;
}
BcStatus bc_average_v2_store_capture_publish(BcStore *store, BcSchemaRegistry *schemas,
    BcArtifactStore *files, const char *project, const BcRecordRef *index_ref, yyjson_val *snapshot,
    yyjson_val *input, yyjson_val *binding_refs, const BcAverageV2CaptureMetadata *m,
    const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!index_ref || !snapshot || !input || !m || !m->capture_id || !m->custody_id ||
        !m->created_at || !m->created_by || !out || !store || !store->subject[0] || strcmp(m->created_by, store->subject))
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_ARGUMENT", "", "Actual sealed snapshot, bound source and actor metadata are required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_EDITOR, error);
    if (status != BC_OK)
        return status;
    BcJson actual_index = {0};
    status = v2pg_get(&p, index_ref, &actual_index);
    yyjson_val *index = yyjson_doc_get_root(actual_index.doc), *base = base_input(input);
    const char *namespace_name = af(input, "base_bundle") ? "whole_life" : "base";
    if (status == BC_OK && (strcmp(index_ref->namespace_name, namespace_name) ||
        strcmp(index_ref->kind, af(input, "base_bundle") ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex") ||
        !ae(af(snapshot, "input_bundle"), input) || !ae(af(index, "id"), af(snapshot, "id")) ||
        !ae(af(index, "input_hash"), af(input, "input_hash")) || !ae(af(index, "result_hash"), af(snapshot, "result_hash"))))
        status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_SNAPSHOT_PIN");
    if (status == BC_OK)
        status = snapshot_blob(&p, index);
    BcAverageV2ReadContext *reader = NULL;
    if (status == BC_OK)
        status = bc_average_v2_store_bindings_open(store, schemas, files, project, binding_refs, true, &p.limits, &reader, error);
    size_t n = reader ? bc_average_v2_store_bindings_count(reader) : 0, bytes = 0;
    if (status == BC_OK && (!n || n > 10000 || !bc_size_multiply(n, sizeof(BcAverageV2PeriodSource), &bytes)))
        status = v2pg_fail(&p, BC_RESOURCE_LIMIT, "AVERAGE_V2_CAPTURE_BINDING_LIMIT");
    BcAverageV2PeriodSource *sources = status == BC_OK ? bc_alloc(store->allocator, bytes) : NULL;
    BcAverageV2ApplicationSource *applications = status == BC_OK ? bc_alloc(store->allocator, n * sizeof(*applications)) : NULL;
    yyjson_val **plans = status == BC_OK ? bc_alloc(store->allocator, n * sizeof(*plans)) : NULL,
               **candidates = status == BC_OK ? bc_alloc(store->allocator, n * sizeof(*candidates)) : NULL,
               **bindings = status == BC_OK ? bc_alloc(store->allocator, n * sizeof(*bindings)) : NULL;
    if (status == BC_OK && (!sources || !applications || !plans || !candidates || !bindings))
        status = v2pg_fail(&p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    for (size_t i = 0; i < n && status == BC_OK; ++i) {
        BcAverageV2BindingView view = {0};
        status = bc_average_v2_store_binding_at(reader, i, &view, error);
        const char *label = as(af(view.quantity, "source_path"));
        if (!*label || strlen(label) > 2000)
            label = as(af(view.source_product, "name"));
        sources[i] = (BcAverageV2PeriodSource){view.binding, view.source_anchor, view.rsl_witness, view.candidate, label};
        applications[i] = (BcAverageV2ApplicationSource){.binding=view.binding, .source_anchor=view.source_anchor,
            .rsl_witness=view.rsl_witness, .candidate=view.candidate, .source_project=af(view.source_facts, "project_revision")};
        plans[i] = view.source_plan_index;
        candidates[i] = view.candidate;
        bindings[i] = view.binding;
    }
    BcAverageV2Application *application = NULL;
    yyjson_val *resource = status == BC_OK ? selected_resource(&p, base) : NULL;
    if (status == BC_OK && !resource)
        status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_REQUIRED");
    if (status == BC_OK)
        status = bc_average_v2_application_create(store->allocator, schemas, af(base, "methodology_profile"),
            resource, applications, n, &p.limits.pure, &application, error);
    if (status == BC_OK)
        status = bc_average_v2_application_gate(application, store->allocator, schemas, base, &p.limits.pure, NULL, error);
    BcJson rows = {0};
    if (status == BC_OK)
        status = bc_average_v2_period_rows(store->allocator, schemas, snapshot, input, sources, n, &p.limits.pure, &rows, error);
    CaptureParent parent = {0};
    if (status == BC_OK)
        status = parent_open(&p, input, &parent);
    Av2 custody = v2pg_work(&p);
    av2_begin(&custody, error);
    custody.status = status;
    yyjson_mut_val *document = ao(&custody);
    metadata(&custody, document, &p, m->custody_id, m);
    av2_put(&custody, document, "snapshot", snapshot_pin(&custody, snapshot, namespace_name));
    av2_put(&custody, document, "source_plan_refs", unique_refs(&custody, plans, n));
    av2_put(&custody, document, "candidate_refs", unique_refs(&custody, candidates, n));
    av2_put(&custody, document, "binding_refs", unique_refs(&custody, bindings, n));
    av2_put(&custody, document, "record_pins", record_pins(&custody, reader, index_ref, index, &parent));
    yyjson_val *artifacts = reader ? bc_average_v2_store_bindings_artifacts(reader) : NULL;
    av2_copy(&custody, document, "source_artifacts", artifacts);
    ab(&custody, document, "normative", false);
    av2_seal(&custody, document);
    BcJson custody_doc = {0}, custody_artifact = {0};
    status = av2_finish(&custody, document, "CaptureCustodyDocument", &custody_doc);
    const char *project_revision = as(af(af(base, "project_revision"), "id"));
    if (status == BC_OK)
        status = artifact_write(&p, yyjson_doc_get_root(custody_doc.doc), m->custody_id, CUSTODY_MEDIA, project_revision, &custody_artifact);
    Av2 capture = v2pg_work(&p);
    av2_begin(&capture, error);
    capture.status = status;
    yyjson_mut_val *value = ao(&capture), *pages = aa(&capture);
    metadata(&capture, value, &p, m->capture_id, m);
    at(&capture, value, "contract_version", "0.2.0");
    av2_put(&capture, value, "snapshot", snapshot_pin(&capture, snapshot, namespace_name));
    av2_copy(&capture, value, "custody_document", yyjson_doc_get_root(custody_artifact.doc));
    av2_copy(&capture, value, "custody_content_hash", af(yyjson_doc_get_root(custody_doc.doc), "content_hash"));
    yyjson_val *row_values = yyjson_doc_get_root(rows.doc);
    size_t row_count = yyjson_arr_size(row_values);
    an(&capture, value, "attribution_count", row_count);
    char rows_hash[65];
    if (capture.status == BC_OK)
        capture.status = attribution_rows_hash(store->allocator, row_values, rows_hash, error);
    at(&capture, value, "complete_attribution_hash", rows_hash);
    for (size_t start = 0, ordinal = 0; start < row_count && av2_step(&capture); start += 200, ++ordinal) {
        Av2 page = v2pg_work(&p);
        av2_begin(&page, error);
        yyjson_mut_val *body = ao(&page), *items = aa(&page), *page_key = ao(&page);
        an(&page, page_key, "page", ordinal);
        yyjson_doc *key_doc = av2_imut(&page, page_key);
        char id[37] = {0};
        if (page.status == BC_OK)
            page.status = v2pg_uuid(&p, "attribution-page", m->capture_id, yyjson_doc_get_root(key_doc), id);
        yyjson_doc_free(key_doc);
        metadata(&page, body, &p, id, m);
        av2_put(&page, body, "snapshot", snapshot_pin(&page, snapshot, namespace_name));
        at(&page, body, "capture_id", m->capture_id);
        an(&page, body, "page_index", ordinal);
        an(&page, body, "start_ordinal", start);
        size_t length = row_count - start < 200 ? row_count - start : 200;
        for (size_t j = 0; j < length && av2_step(&page); ++j)
            av2_append(&page, items, ac(&page, yyjson_arr_get(row_values, start + j)));
        av2_put(&page, body, "rows", items);
        av2_seal(&page, body);
        BcJson parsed = {0}, file = {0};
        capture.status = av2_finish(&page, body, "AttributionPage", &parsed);
        if (capture.status == BC_OK)
            capture.status = artifact_write(&p, yyjson_doc_get_root(parsed.doc), id, PAGE_MEDIA, project_revision, &file);
        yyjson_mut_val *pin = ao(&capture);
        an(&capture, pin, "page_index", ordinal);
        an(&capture, pin, "start_ordinal", start);
        an(&capture, pin, "row_count", length);
        av2_copy(&capture, pin, "content_hash", af(yyjson_doc_get_root(parsed.doc), "content_hash"));
        av2_copy(&capture, pin, "artifact", yyjson_doc_get_root(file.doc));
        av2_append(&capture, pages, pin);
        bc_json_free(&parsed);
        bc_json_free(&file);
    }
    av2_put(&capture, value, "pages", pages);
    ab(&capture, value, "normative", false);
    av2_seal(&capture, value);
    status = av2_finish(&capture, value, "SnapshotCaptureIndex", out);
    if (status == BC_OK)
        status = v2pg_put(&p, BC_AVERAGE_V2_CAPTURE_KIND, yyjson_doc_get_root(out->doc));
    BcRecordRef owner = v2pg_ref(BC_AVERAGE_V2_CAPTURE_KIND, yyjson_doc_get_root(out->doc));
    if (status == BC_OK)
        status = bc_store_link(store, project, index_ref, CAPTURE_REL, &owner, error);
    if (status == BC_OK)
        status = bc_store_link(store, project, &owner, SNAPSHOT_REL, index_ref, error);
    yyjson_arr_iter pins = yyjson_arr_iter_with(af(yyjson_doc_get_root(custody_doc.doc), "record_pins"));
    yyjson_val *pin;
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&pins))) {
        BcRecordRef target = {as(af(pin, "namespace")), as(af(pin, "kind")), as(af(pin, "id")),
            as(af(pin, "content_hash")), as(af(pin, "hash_kind"))};
        status = bc_store_link(store, project, &owner, "source", &target, error);
    }
    if (status == BC_OK && parent.index.doc)
        status = bc_store_link(store, project, &owner, "inherited_base_snapshot_v2", &parent.index_ref, error);
    if (status == BC_OK && parent.capture.doc)
        status = bc_store_link(store, project, &owner, "inherited_average_capture_v2", &parent.capture_ref, error);
    bc_average_v2_application_free(application);
    bc_average_v2_store_bindings_close(reader);
    bc_json_free(&rows);
    bc_json_free(&custody_doc);
    bc_json_free(&custody_artifact);
    parent_free(&parent);
    bc_json_free(&actual_index);
    bc_free(store->allocator, sources);
    bc_free(store->allocator, applications);
    bc_free(store->allocator, plans);
    bc_free(store->allocator, candidates);
    bc_free(store->allocator, bindings);
    v2pg_done(&p);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}

static BcStatus capture_load(V2Pg *p, const BcRecordRef *index_ref, BcJson *index,
                             BcJson *snapshot, BcJson *capture, BcJson *custody, bool *found) {
    *index = (BcJson){0}; *snapshot = (BcJson){0}; *capture = (BcJson){0}; *custody = (BcJson){0};
    *found = false;
    BcStatus status = v2pg_get(p, index_ref, index);
    if (status == BC_OK)
        status = capture_edge(p, index_ref, capture, found);
    bool legacy = false;
    if (status == BC_OK && !*found)
        status = v2pg_proven_legacy(p, index_ref, yyjson_doc_get_root(index->doc), &legacy);
    if (status != BC_OK || legacy)
        return status;
    /* Native historical verification opens one complete bounded factual index.
     * Share the established workspace heavy lane with API writes and workers,
     * so concurrent source reads cannot multiply that resident closure. */
    PGresult *admission = NULL;
    status = v2pg_query(p, "SELECT pg_try_advisory_xact_lock(hashtextextended($1::text,1840911))::text",
                       1, (const char *[]){p->store->workspace}, &admission);
    if (status == BC_OK && (PQntuples(admission) != 1 || strcmp(PQgetvalue(admission, 0, 0), "true")))
        status = v2pg_fail(p, BC_CAPABILITY_UNAVAILABLE, "WORKSPACE_HEAVY_OPERATION_BUSY");
    PQclear(admission);
    if (status == BC_OK)
        status = snapshot_json(p, yyjson_doc_get_root(index->doc), snapshot);
    yyjson_val *actual = yyjson_doc_get_root(snapshot->doc), *input = af(actual, "input_bundle");
    if (status == BC_OK && (strcmp(index_ref->namespace_name, af(input, "base_bundle") ? "whole_life" : "base") ||
        strcmp(index_ref->kind, af(input, "base_bundle") ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex")))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_SNAPSHOT_NAMESPACE");
    bool required = false;
    if (status == BC_OK)
        status = bc_average_v2_period_required(p->store->allocator, base_input(input), &p->limits.pure, &required, p->error);
    if (status == BC_OK && required != *found)
        status = v2pg_fail(p, BC_STORAGE_FAILURE, required ? "AVERAGE_V2_CAPTURE_REQUIRED" : "AVERAGE_V2_CAPTURE_UNEXPECTED");
    yyjson_val *value = yyjson_doc_get_root(capture->doc), *pin = af(value, "snapshot");
    if (status == BC_OK && *found && (!ai(af(pin, "namespace"), index_ref->namespace_name) ||
        !ai(af(pin, "id"), index_ref->id) || !ae(af(pin, "input_hash"), af(input, "input_hash")) ||
        !ae(af(pin, "result_hash"), af(actual, "result_hash"))))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_SNAPSHOT_PIN");
    if (status == BC_OK && *found)
        status = artifact_json(p, af(value, "custody_document"), custody);
    if (status == BC_OK && *found) {
        Av2 w = v2pg_work(p);
        yyjson_val *document = yyjson_doc_get_root(custody->doc);
        av2_schema(&w, "average_v2_rt", "CaptureCustodyDocument", document);
        av2_check_seal(&w, document);
        if (w.status == BC_OK && (!ae(af(value, "custody_content_hash"), af(document, "content_hash")) ||
            !ae(af(value, "snapshot"), af(document, "snapshot"))))
            (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_CUSTODY_PIN", "Exact custody document differs");
        status = w.status;
        if (status == BC_OK)
            status = v2pg_artifacts(p, af(document, "source_artifacts"));
        yyjson_arr_iter pages = yyjson_arr_iter_with(af(value, "pages"));
        yyjson_val *page;
        while (status == BC_OK && (page = yyjson_arr_iter_next(&pages)))
            status = v2pg_artifact(p, af(page, "artifact"), true);
    }
    if (status == BC_OK && *found)
        status = bc_average_v2_capture_captured_validate_ex(p->store->connection, p->store->allocator,
            p->schemas, p->files, p->store->workspace, p->project, value, actual,
            yyjson_doc_get_root(index->doc), &p->limits, p->error);
    if (status != BC_OK)
        *found = false;
    return status;
}
BcStatus bc_average_v2_store_capture_read(BcStore *store, BcSchemaRegistry *schemas,
    BcArtifactStore *files, const char *project, const BcRecordRef *index_ref,
    const BcAverageV2StoreLimits *limits, BcJson *out, bool *found, BcError *error) {
    if (out) *out = (BcJson){0};
    if (found) *found = false;
    if (!out || !found || !index_ref)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_ARGUMENT", "", "Exact snapshot index and owned outputs are required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK)
        return status;
    BcJson index = {0}, snapshot = {0}, custody = {0};
    status = capture_load(&p, index_ref, &index, &snapshot, out, &custody, found);
    bc_json_free(&index); bc_json_free(&snapshot); bc_json_free(&custody); v2pg_done(&p);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus bc_average_v2_store_report_data(BcStore *store, BcSchemaRegistry *schemas,
    BcArtifactStore *files, const char *project, const BcRecordRef *index_ref,
    const BcAverageV2StoreLimits *limits, BcJson *capture, BcJson *custody,
    BcJson *rows, bool *found, BcError *error) {
    if (capture) *capture = (BcJson){0};
    if (custody) *custody = (BcJson){0};
    if (rows) *rows = (BcJson){0};
    if (found) *found = false;
    if (!capture || !custody || !rows || !found || !index_ref)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_REPORT_ARGUMENT", "",
                        "Exact snapshot index and independent owned report outputs are required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK) return status;
    BcJson index = {0}, snapshot = {0};
    status = capture_load(&p, index_ref, &index, &snapshot, capture, custody, found);
    if (status == BC_OK && *found) {
        Av2 w = v2pg_work(&p);
        av2_begin(&w, error);
        yyjson_mut_val *joined = aa(&w);
        yyjson_val *value = yyjson_doc_get_root(capture->doc);
        size_t expected = av2_size(&w, af(value, "attribution_count")), emitted = 0, ordinal = 0;
        yyjson_arr_iter it = yyjson_arr_iter_with(af(value, "pages"));
        yyjson_val *pin;
        while (w.status == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
            size_t start = av2_size(&w, af(pin, "start_ordinal"));
            size_t length = av2_size(&w, af(pin, "row_count"));
            if (w.status == BC_OK && (start != emitted || !length || length > 200 ||
                emitted > expected || length > expected - emitted || av2_size(&w, af(pin, "page_index")) != ordinal))
                (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_REPORT_PAGE_PARTITION", "Report pages must partition the complete attribution rows exactly once");
            BcJson page = {0};
            if (w.status == BC_OK) w.status = artifact_json(&p, af(pin, "artifact"), &page);
            yyjson_val *body = yyjson_doc_get_root(page.doc), *items = af(body, "rows");
            av2_schema(&w, "average_v2_rt", "AttributionPage", body);
            av2_check_seal(&w, body);
            if (w.status == BC_OK && (!ae(af(body, "snapshot"), af(value, "snapshot")) ||
                !ae(af(body, "capture_id"), af(value, "id")) ||
                !ae(af(body, "content_hash"), af(pin, "content_hash")) ||
                av2_size(&w, af(body, "page_index")) != ordinal ||
                av2_size(&w, af(body, "start_ordinal")) != emitted || yyjson_arr_size(items) != length))
                (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_REPORT_PAGE_PIN", "Report page differs from its captured owner or exact ordinal");
            for (size_t i = 0; i < length && av2_step(&w); ++i)
                av2_append(&w, joined, ac(&w, yyjson_arr_get(items, i)));
            emitted += length;
            ++ordinal;
            bc_json_free(&page);
        }
        if (w.status == BC_OK && emitted != expected)
            (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_REPORT_PAGE_GAP", "Report attribution pages are incomplete");
        status = av2_finish(&w, joined, NULL, rows);
        char hash[65];
        if (status == BC_OK)
            status = attribution_rows_hash(store->allocator, yyjson_doc_get_root(rows->doc), hash, error);
        if (status == BC_OK && !ai(af(value, "complete_attribution_hash"), hash))
            status = v2pg_fail(&p, BC_STORAGE_FAILURE, "AVERAGE_V2_REPORT_ROWS_HASH");
    }
    bc_json_free(&index); bc_json_free(&snapshot); v2pg_done(&p);
    if (status != BC_OK) {
        bc_json_free(capture); bc_json_free(custody); bc_json_free(rows); *found = false;
    }
    return status;
}
static BcStatus cursor_offset(V2Pg *p, const char *cursor, yyjson_val *capture,
                               const BcRecordRef *index, size_t total, size_t *out) {
    *out = 0;
    if (!cursor)
        return BC_OK;
    char prefix[128];
    (void)snprintf(prefix, sizeof(prefix), "av2p:%s:%s:", index->id, as(af(capture, "content_hash")));
    size_t length = strlen(prefix);
    if (strncmp(cursor, prefix, length) || !cursor[length] ||
        (cursor[length] == '0' && cursor[length + 1]))
        return v2pg_fail(p, BC_INVALID_INPUT, "CURSOR_INVALID");
    size_t value = 0;
    for (const char *at = cursor + length; *at; ++at) {
        unsigned char digit = (unsigned char)*at;
        if (digit < '0' || digit > '9' || value > (SIZE_MAX - (size_t)(digit - '0')) / 10)
            return v2pg_fail(p, BC_INVALID_INPUT, "CURSOR_INVALID");
        value = value * 10 + (size_t)(digit - '0');
    }
    if (value > total)
        return v2pg_fail(p, BC_INVALID_INPUT, "CURSOR_INVALID");
    *out = value;
    return BC_OK;
}
static BcStatus period_response(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
    const char *project, const BcRecordRef *index_ref, const char *cursor, size_t limit,
    bool paged, const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    if (out) *out = (BcJson){0};
    if (!out || !index_ref || (paged && (!limit || limit > 200)))
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_ARGUMENT", "", "Exact snapshot and finite page size are required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK)
        return status;
    BcJson index = {0}, snapshot = {0}, capture = {0}, custody = {0};
    bool found = false;
    status = capture_load(&p, index_ref, &index, &snapshot, &capture, &custody, &found);
    yyjson_val *value = yyjson_doc_get_root(capture.doc), *actual = yyjson_doc_get_root(snapshot.doc),
               *input = af(actual, "input_bundle");
    Av2 w = v2pg_work(&p);
    av2_begin(&w, error);
    w.status = status;
    yyjson_mut_val *response = ao(&w);
    at(&w, response, "workspace_id", store->workspace);
    at(&w, response, "project_id", project);
    av2_put(&w, response, "snapshot", index_snapshot_pin(&w, yyjson_doc_get_root(index.doc), index_ref->namespace_name));
    av2_put(&w, response, "capture_revision", found ? av2_pin(&w, value) : (w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL));
    size_t count = found && w.status == BC_OK ? av2_size(&w, af(value, "attribution_count")) : 0;
    if (!paged) {
        an(&w, response, "attribution_count", count);
        yyjson_mut_val *period = found ? ao(&w) : (w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL);
        if (found) {
            at(&w, period, "start_years", "0");
            av2_copy(&w, period, "end_years", af(af(af(base_input(input), "project_revision"), "reference_period"), "value"));
        }
        av2_put(&w, response, "period", period);
        if (found) {
            at(&w, response, "process_scope", "replacement_production_only");
            at(&w, response, "terminal_instance_history", "not_modelled_outside_supported_scope");
        } else {
            av2_put(&w, response, "process_scope", w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL);
            av2_put(&w, response, "terminal_instance_history", w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL);
        }
        ab(&w, response, "normative", false);
    } else {
        size_t offset = 0, emitted = 0;
        if (w.status == BC_OK && cursor && !found)
            w.status = v2pg_fail(&p, BC_INVALID_INPUT, "CURSOR_INVALID");
        if (w.status == BC_OK)
            w.status = cursor_offset(&p, cursor, value, index_ref, count, &offset);
        an(&w, response, "total_count", count);
        an(&w, response, "offset", offset);
        yyjson_mut_val *items = aa(&w);
        yyjson_arr_iter it = yyjson_arr_iter_with(af(value, "pages"));
        yyjson_val *pin;
        while (w.status == BC_OK && emitted < limit && (pin = yyjson_arr_iter_next(&it))) {
            size_t start = av2_size(&w, af(pin, "start_ordinal")), length = av2_size(&w, af(pin, "row_count"));
            if (start + length <= offset || start > offset + emitted)
                continue;
            BcJson page = {0};
            if (w.status == BC_OK)
                w.status = artifact_json(&p, af(pin, "artifact"), &page);
            yyjson_val *rows = af(yyjson_doc_get_root(page.doc), "rows");
            for (size_t i = offset + emitted - start; i < length && emitted < limit && av2_step(&w); ++i) {
                av2_append(&w, items, ac(&w, yyjson_arr_get(rows, i)));
                ++emitted;
            }
            bc_json_free(&page);
        }
        if (w.status == BC_OK && emitted != (count - offset < limit ? count - offset : limit))
            (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_PERIOD_PAGE_GAP", "Captured page partition has a missing row");
        av2_put(&w, response, "items", items);
        if (offset + emitted < count) {
            char next[160];
            (void)snprintf(next, sizeof(next), "av2p:%s:%s:%zu", index_ref->id, as(af(value, "content_hash")), offset + emitted);
            at(&w, response, "next_cursor", next);
        } else
            av2_put(&w, response, "next_cursor", w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL);
    }
    status = av2_finish(&w, response, paged ? "PeriodRows" : "PeriodSummary", out);
    bc_json_free(&index); bc_json_free(&snapshot); bc_json_free(&capture); bc_json_free(&custody);
    v2pg_done(&p);
    return status;
}
BcStatus bc_average_v2_store_period_summary(BcStore *store, BcSchemaRegistry *schemas,
    BcArtifactStore *files, const char *project, const BcRecordRef *index,
    const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    return period_response(store, schemas, files, project, index, NULL, 0, false, limits, out, error);
}
BcStatus bc_average_v2_store_period_rows(BcStore *store, BcSchemaRegistry *schemas,
    BcArtifactStore *files, const char *project, const BcRecordRef *index,
    const char *cursor, size_t limit, const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    return period_response(store, schemas, files, project, index, cursor, limit, true, limits, out, error);
}
