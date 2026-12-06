#include "bc/average_replacements_v2_sources.h"
#include "average_v2_jobs_internal.h"
#include "bc/canonical.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *field(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *text(yyjson_val *v, const char *key) {
    const char *value = yyjson_get_str(field(v, key));
    return value ? value : "";
}
static yyjson_val *base_of(yyjson_val *bundle) {
    return field(bundle, "base_bundle") ? field(bundle, "base_bundle") : bundle;
}
static BcStatus bad(BcError *error, BcStatus status, const char *code) {
    return bc_error(error, status, code, "average_replacements_v2",
                    "Exact native period-source queue or capture custody is unavailable");
}
static int id_compare(const void *left, const void *right) {
    return strcmp(yyjson_get_str(*(yyjson_val *const *)left), yyjson_get_str(*(yyjson_val *const *)right));
}
static BcStatus selected_source(BcAllocator *allocator, yyjson_val *base, bool *needed, BcError *error) {
    *needed = false;
    size_t count = yyjson_arr_size(field(base, "factor_observations")), bytes = 0;
    if (count > 160000 || !bc_size_multiply(count, sizeof(yyjson_val *), &bytes))
        return bad(error, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    yyjson_val **ids = bc_alloc(allocator, bytes ? bytes : 1);
    if (!ids)
        return bad(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    yyjson_arr_iter factors = yyjson_arr_iter_with(field(base, "factor_observations"));
    yyjson_val *factor;
    size_t used = 0, steps = 0;
    while ((factor = yyjson_arr_iter_next(&factors))) {
        yyjson_arr_iter conditions =
            yyjson_arr_iter_with(field(field(factor, "reference_basis"), "conditions"));
        yyjson_val *condition;
        bool marked = false;
        while ((condition = yyjson_arr_iter_next(&conditions))) {
            if (++steps > 8000000) {
                bc_free(allocator, ids);
                return bad(error, BC_RESOURCE_LIMIT, "AVERAGE_V2_REFERENCE_LIMIT");
            }
            marked |= !strcmp(text(condition, "property_namespace"),
                              "urn:building-carbon:replacement-period-accounting") &&
                      !strcmp(text(condition, "property_revision"), "2");
        }
        if (marked) {
            yyjson_val *id = field(factor, "id");
            if (!yyjson_is_str(id)) {
                bc_free(allocator, ids);
                return bad(error, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_ARGUMENT");
            }
            ids[used++] = id;
        }
    }
    qsort(ids, used, sizeof(*ids), id_compare);
    yyjson_arr_iter selections = yyjson_arr_iter_with(field(base, "factor_selections"));
    yyjson_val *selection;
    while (!*needed && (selection = yyjson_arr_iter_next(&selections))) {
        yyjson_arr_iter selected = yyjson_arr_iter_with(field(selection, "factor_observation_ids"));
        yyjson_val *id;
        while ((id = yyjson_arr_iter_next(&selected))) {
            if (++steps > 8000000 || !yyjson_is_str(id)) {
                bc_free(allocator, ids);
                return bad(error, BC_RESOURCE_LIMIT, "AVERAGE_V2_REFERENCE_LIMIT");
            }
            *needed |= bsearch(&id, ids, used, sizeof(*ids), id_compare) != NULL;
        }
    }
    bc_free(allocator, ids);
    return BC_OK;
}
BcStatus av2j_sources_current(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                              const char *project, yyjson_val *payload, yyjson_val *bundle,
                              BcAverageV2EnqueueContext *prepared, bool *handled, BcError *error) {
    if (handled)
        *handled = false;
    if (!store || !schemas || !files || !project || !payload || !bundle || !handled)
        return bad(error, BC_INVALID_INPUT, "AVERAGE_V2_JOB_ARGUMENT");
    yyjson_val *base = base_of(bundle), *job_metadata = field(payload, "metadata"),
               *descriptor = field(job_metadata, "average_replacement_bindings_v2");
    bool needed = false;
    BcStatus status = selected_source(store->allocator, base, &needed, error);
    if (status != BC_OK)
        return status;
    if (!needed && !descriptor)
        return BC_OK;
    *handled = true;
    if (!needed || !bc_average_v2_profile(field(base, "methodology_profile")) || !yyjson_is_obj(descriptor))
        return bad(error, BC_INVALID_INPUT, "AVERAGE_V2_BINDING_METADATA_REQUIRED");
    BcJson selection_document = {0};
    status = av2j_selection_read(store, schemas, files, project, descriptor, text(job_metadata, "job_id"),
                                 bundle, &selection_document, error);
    yyjson_val *selector = yyjson_doc_get_root(selection_document.doc),
               *refs = field(selector, "binding_refs");
    if (status == BC_OK &&
        (!bc_json_equal(field(selector, "created_at"), field(job_metadata, "created_at")) ||
         !bc_json_equal(field(selector, "created_by"), field(job_metadata, "created_by"))))
        status = bad(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_PIN");
    if (status == BC_OK && prepared) {
        if (!bc_json_equal(refs, yyjson_doc_get_root(prepared->refs.doc)) ||
            strcmp(prepared->resource_id, text(field(selector, "lifecycle_resource_revision"), "id")) ||
            strcmp(prepared->resource_hash,
                   text(field(selector, "lifecycle_resource_revision"), "content_hash")))
            status = bad(error, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_BINDINGS");
        if (status == BC_OK)
            status = av2j_enqueue_recheck(prepared, store, schemas, files, project, bundle, error);
        bc_json_free(&selection_document);
        return status;
    }
    BcAverageV2ReadContext *reader = NULL;
    if (status == BC_OK)
        status = bc_average_v2_store_bindings_open(store, schemas, files, project, refs, true, NULL, &reader,
                                                   error);
    size_t count = bc_average_v2_store_bindings_count(reader);
    BcAverageV2ApplicationSource *sources = NULL;
    if (status == BC_OK) {
        sources = bc_alloc(store->allocator, count * sizeof(*sources));
        if (!sources)
            status = bad(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    }
    BcJson resource = {0};
    const char *resource_id = NULL, *resource_hash = NULL;
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        BcAverageV2BindingView view;
        status = bc_average_v2_store_binding_at(reader, i, &view, error);
        yyjson_val *selection = status == BC_OK ? field(view.binding, "selection") : NULL,
                   *pin = field(selection, "lifecycle_resource_revision");
        if (status == BC_OK && !resource_id) {
            resource_id = text(pin, "id");
            resource_hash = text(pin, "content_hash");
            BcRecordRef ref = {"base", "RevisionedResource", resource_id, resource_hash, "record"};
            BcString raw = {0};
            status = bc_store_record_get(store, project, &ref, &raw, error);
            if (status == BC_OK)
                status = bc_json_parse(store->allocator, raw.data, raw.len, NULL, &resource, error);
            bc_string_free(&raw);
        }
        if (status == BC_OK &&
            (strcmp(resource_id, text(pin, "id")) || strcmp(resource_hash, text(pin, "content_hash"))))
            status = bad(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_AMBIGUOUS");
        if (status == BC_OK)
            sources[i] =
                (BcAverageV2ApplicationSource){view.binding, view.source_anchor, view.rsl_witness,
                                               view.candidate, field(view.source_facts, "project_revision")};
    }
    BcAverageV2Application *application = NULL;
    if (status == BC_OK &&
        (!bc_json_equal(field(field(selector, "lifecycle_resource_revision"), "id"),
                        field(yyjson_doc_get_root(resource.doc), "id")) ||
         !bc_json_equal(field(field(selector, "lifecycle_resource_revision"), "content_hash"),
                        field(yyjson_doc_get_root(resource.doc), "content_hash"))))
        status = bad(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_PIN");
    if (status == BC_OK)
        status = bc_average_v2_application_create(
            store->allocator, schemas, field(base, "methodology_profile"), yyjson_doc_get_root(resource.doc),
            sources, count, NULL, &application, error);
    if (status == BC_OK)
        status =
            bc_average_v2_application_gate(application, store->allocator, schemas, base, NULL, NULL, error);
    bc_average_v2_application_free(application);
    bc_average_v2_store_bindings_close(reader);
    bc_json_free(&resource);
    bc_json_free(&selection_document);
    bc_free(store->allocator, sources);
    return status;
}
BcStatus bc_average_v2_sources_current(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                       const char *project, yyjson_val *payload, yyjson_val *bundle,
                                       bool *handled, BcError *error) {
    return av2j_sources_current(store, schemas, files, project, payload, bundle, NULL, handled, error);
}
static bool stopped(void *value) {
    return value && atomic_load((atomic_bool *)value);
}
static BcStatus publication_id(const char *snapshot_id, const char *kind, char out[37], BcError *error) {
    if (strlen(snapshot_id) != 36)
        return bad(error, BC_INVALID_INPUT, "AVERAGE_V2_SNAPSHOT_ARGUMENT");
    char key[160], hash[65];
    int length =
        snprintf(key, sizeof(key), "building-carbon:average-replacements:v2:%s:%s", kind, snapshot_id);
    if (length < 0 || (size_t)length >= sizeof(key))
        return bad(error, BC_RESOURCE_LIMIT, "AVERAGE_V2_SNAPSHOT_ARGUMENT");
    BcStatus status = bc_sha256(key, (size_t)length, hash, error);
    if (status == BC_OK) {
        hash[12] = '8';
        unsigned value = (unsigned)(hash[16] <= '9' ? hash[16] - '0' : hash[16] - 'a' + 10);
        hash[16] = "89ab"[value & 3u];
        (void)snprintf(out, 37, "%.8s-%.4s-%.4s-%.4s-%.12s", hash, hash + 8, hash + 12, hash + 16, hash + 20);
    }
    return status;
}
BcStatus bc_average_v2_sources_publish(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                       const char *project, yyjson_val *payload, yyjson_val *bundle,
                                       yyjson_val *snapshot, const BcRecordRef *index, atomic_bool *cancelled,
                                       bool *handled, BcError *error) {
    if (handled)
        *handled = false;
    if (!store || !payload || !bundle || !snapshot || !index || !handled)
        return bad(error, BC_INVALID_INPUT, "AVERAGE_V2_JOB_ARGUMENT");
    bool needed = false;
    BcStatus status = selected_source(store->allocator, base_of(bundle), &needed, error);
    if (status != BC_OK || !needed)
        return status;
    *handled = true;
    if (stopped(cancelled))
        return bad(error, BC_CANCELLED, "AVERAGE_V2_CANCELLED");
    yyjson_val *job_metadata = field(payload, "metadata"),
               *descriptor = field(job_metadata, "average_replacement_bindings_v2");
    if (!yyjson_is_obj(descriptor))
        return bad(error, BC_INVALID_INPUT, "AVERAGE_V2_BINDING_METADATA_REQUIRED");
    BcJson selection_document = {0};
    status = av2j_selection_read(store, schemas, files, project, descriptor, text(job_metadata, "job_id"),
                                 bundle, &selection_document, error);
    yyjson_val *refs = field(yyjson_doc_get_root(selection_document.doc), "binding_refs");
    /* The publication's current source/fence check ran in this same actual
     * worker transaction. Capture rechecks historical exact source custody. */
    BcAverageV2StoreLimits limits = bc_average_v2_store_limits();
    limits.pure.cancelled = stopped;
    limits.pure.cancellation_context = cancelled;
    limits.source.cancelled = stopped;
    limits.source.cancellation_context = cancelled;
    char capture_id[37], custody_id[37];
    if (status == BC_OK)
        status = publication_id(text(snapshot, "id"), "capture", capture_id, error);
    if (status == BC_OK)
        status = publication_id(text(snapshot, "id"), "custody", custody_id, error);
    BcAverageV2CaptureMetadata metadata = {capture_id, custody_id, text(snapshot, "created_at"),
                                           text(snapshot, "created_by")};
    BcJson capture = {0};
    if (status == BC_OK)
        status = bc_average_v2_store_capture_publish(store, schemas, files, project, index, snapshot, bundle,
                                                     refs, &metadata, &limits, &capture, error);
    bc_json_free(&capture);
    bc_json_free(&selection_document);
    return status;
}
BcStatus bc_average_v2_sources_snapshot_guard(BcStore *store, BcSchemaRegistry *schemas,
                                              BcArtifactStore *files, const char *id, bool *handled,
                                              BcError *error) {
    if (handled)
        *handled = false;
    if (!store || !schemas || !files || !id || !handled || !store->in_transaction || !store->authorized)
        return bad(error, BC_INVALID_INPUT, "AVERAGE_V2_SNAPSHOT_ARGUMENT");
    BcStatus status = bc_store_require_role(store, store->role, error);
    PGresult *row = status == BC_OK
                        ? PQexecParams(store->connection,
                                       "SELECT project_id::text,namespace,index_hash FROM "
                                       "carbon.calculation_snapshots WHERE workspace_id=$1::uuid "
                                       "AND snapshot_id=$2::uuid",
                                       2, NULL, (const char *[]){store->workspace, id}, NULL, NULL, 1)
                        : NULL;
    if (status == BC_OK && (!row || PQresultStatus(row) != PGRES_TUPLES_OK || PQntuples(row) != 1))
        status = bad(error, BC_STORAGE_FAILURE, "AVERAGE_V2_SNAPSHOT_INDEX");
    BcJson capture = {0};
    bool found = false;
    if (status == BC_OK) {
        bool extended = !strcmp(PQgetvalue(row, 0, 1), "whole_life_inputs_0_3");
        if (!extended && strcmp(PQgetvalue(row, 0, 1), "base"))
            status = bad(error, BC_STORAGE_FAILURE, "AVERAGE_V2_SNAPSHOT_NAMESPACE");
        BcRecordRef index = {extended ? "whole_life" : "base",
                             extended ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex", id,
                             PQgetvalue(row, 0, 2), "record"};
        if (status == BC_OK)
            status = bc_average_v2_store_capture_read(store, schemas, files, PQgetvalue(row, 0, 0), &index,
                                                      NULL, &capture, &found, error);
    }
    if (status == BC_OK)
        *handled = found;
    bc_json_free(&capture);
    PQclear(row);
    return status;
}
