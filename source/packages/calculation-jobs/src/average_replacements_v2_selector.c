#define _POSIX_C_SOURCE 200809L
#include "average_v2_jobs_internal.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static yyjson_val *f(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *s(yyjson_val *v, const char *key) {
    const char *value = yyjson_get_str(f(v, key));
    return value ? value : "";
}
static void *allocate(void *a, size_t n) {
    return bc_alloc(a, n);
}
static void *resize(void *a, void *p, size_t o, size_t n) {
    return bc_resize(a, p, o, n);
}
static void release(void *a, void *p) {
    bc_free(a, p);
}
static BcStatus fail(BcError *error, BcStatus status, const char *code) {
    return bc_error(error, status, code, "average_replacements_v2",
                    "Exact queued period-source selection custody is unavailable");
}
static BcStatus query(BcStore *store, const char *sql, int count, const char *const *parameters,
                      PGresult **out, BcError *error) {
    *out = PQexecParams(store->connection, sql, count, NULL, parameters, NULL, NULL, 1);
    if (!*out || (PQresultStatus(*out) != PGRES_TUPLES_OK && PQresultStatus(*out) != PGRES_COMMAND_OK)) {
        PQclear(*out);
        *out = NULL;
        return fail(error, BC_STORAGE_FAILURE, "AVERAGE_V2_SELECTOR_DATABASE");
    }
    return BC_OK;
}
static bool length_value(const char *digits, uint64_t *out) {
    *out = 0;
    if (!*digits)
        return false;
    for (; *digits; ++digits) {
        unsigned char d = (unsigned char)*digits;
        if (d < '0' || d > '9' || *out > (UINT64_MAX - (uint64_t)(d - '0')) / 10)
            return false;
        *out = *out * 10 + (uint64_t)(d - '0');
    }
    return true;
}
static bool copy(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, yyjson_val *value) {
    yyjson_mut_val *next = value ? yyjson_val_mut_copy(d, value) : NULL;
    return next && yyjson_mut_obj_add_val(d, v, key, next);
}
static bool string(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, const char *value) {
    return value && yyjson_mut_obj_add_strcpy(d, v, key, value);
}
static bool pin(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, yyjson_val *value) {
    yyjson_mut_val *next = yyjson_mut_obj(d);
    return next && copy(d, next, "id", f(value, "id")) &&
           copy(d, next, "content_hash", f(value, "content_hash")) && yyjson_mut_obj_add_val(d, v, key, next);
}
static BcStatus freeze(BcAllocator *a, yyjson_mut_val *v, BcJson *out, BcError *error) {
    yyjson_alc alc = {allocate, resize, release, a};
    out->doc = yyjson_mut_val_imut_copy(v, &alc);
    out->allocator = a;
    return out->doc ? BC_OK : fail(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
}
void bc_average_v2_sources_enqueue_context_free(BcAverageV2EnqueueContext *context) {
    if (!context)
        return;
    BcAllocator *allocator = context->refs.allocator;
    bc_json_free(&context->refs);
    bc_free(allocator, context);
}
BcStatus av2j_enqueue_recheck(BcAverageV2EnqueueContext *context, BcStore *store,
                              BcSchemaRegistry *schemas, BcArtifactStore *files, const char *project,
                              yyjson_val *bundle, BcError *error) {
    if (!context || context->store != store || context->schemas != schemas || context->files != files ||
        !project || strcmp(context->project, project) || context->bundle != bundle ||
        strcmp(context->input_hash, s(bundle, "input_hash")))
        return fail(error, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_CONTEXT");
    return bc_average_v2_store_bindings_recheck(context->reader, store, schemas, files, project, error);
}
BcStatus bc_average_v2_sources_enqueue_prepare(BcStore *store, BcSchemaRegistry *schemas,
                                               BcArtifactStore *files, const char *project,
                                               BcAverageV2ReadContext *reader,
                                               const BcAverageV2Application *application,
                                               yyjson_val *refs, yyjson_val *bundle,
                                               BcAverageV2EnqueueContext **out, BcError *error) {
    if (out)
        *out = NULL;
    size_t count = bc_average_v2_store_bindings_count(reader);
    yyjson_val *base = f(bundle, "base_bundle") ? f(bundle, "base_bundle") : bundle,
               *profile = f(base, "methodology_profile"), *resource = NULL;
    if (!store || !schemas || !files || !project || !reader || !application || !out ||
        !bundle || !count || count > 10000 || count != yyjson_arr_size(refs) ||
        count != bc_average_v2_application_count(application) || strlen(project) != 36 ||
        strlen(s(bundle, "input_hash")) != 64 || !bc_average_v2_profile(profile))
        return fail(error, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_CONTEXT");
    yyjson_arr_iter resources = yyjson_arr_iter_with(f(base, "resource_revisions"));
    yyjson_val *value;
    while ((value = yyjson_arr_iter_next(&resources)))
        if (!strcmp(s(value, "resource_type"), "lifecycle_plan") &&
            bc_json_equal(f(f(value, "payload"), "id"), f(f(base, "lifecycle_plan"), "id")) &&
            bc_json_equal(f(f(value, "payload"), "content_hash"),
                          f(f(base, "lifecycle_plan"), "content_hash"))) {
            if (resource)
                return fail(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_AMBIGUOUS");
            resource = value;
        }
    if (!resource)
        return fail(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_REQUIRED");
    /* Construction is not an additional queue publication fence. Preserve
     * all three original selector/prequeue/post-source rechecks (and their
     * cumulative byte budget) rather than rereading the closure a fourth time. */
    BcStatus status = bc_average_v2_store_bindings_require_transaction(reader, store, schemas, files,
                                                                      project, error);
    yyjson_arr_iter pins = yyjson_arr_iter_with(refs);
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        BcAverageV2BindingView view;
        status = bc_average_v2_store_binding_at(reader, i, &view, error);
        yyjson_val *pin_value = yyjson_arr_iter_next(&pins), *applied = NULL;
        if (status == BC_OK &&
            (!bc_json_equal(f(pin_value, "id"), f(view.binding, "id")) ||
             !bc_json_equal(f(pin_value, "content_hash"), f(view.binding, "content_hash"))))
            status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_BINDINGS");
        if (status == BC_OK)
            status = bc_average_v2_application_binding(application,
                f(f(view.binding, "selection"), "material_use_revision"), profile, resource, &applied, error);
        if (status == BC_OK && (!applied ||
            !bc_json_equal(f(applied, "id"), f(view.binding, "id")) ||
            !bc_json_equal(f(applied, "content_hash"), f(view.binding, "content_hash"))))
            status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_BINDINGS");
    }
    if (status == BC_OK)
        status = bc_average_v2_application_gate(application, store->allocator, schemas, base, NULL, NULL,
                                                error);
    BcAverageV2EnqueueContext *context = NULL;
    if (status == BC_OK) {
        context = bc_alloc(store->allocator, sizeof(*context));
        if (!context)
            status = fail(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
        else {
            *context = (BcAverageV2EnqueueContext){.store = store, .schemas = schemas, .files = files,
                                                  .reader = reader, .bundle = bundle,
                                                  .refs = {.allocator = store->allocator}};
            (void)snprintf(context->project, sizeof(context->project), "%s", project);
            (void)snprintf(context->input_hash, sizeof(context->input_hash), "%s", s(bundle, "input_hash"));
            (void)snprintf(context->resource_id, sizeof(context->resource_id), "%s", s(resource, "id"));
            (void)snprintf(context->resource_hash, sizeof(context->resource_hash), "%s",
                           s(resource, "content_hash"));
            yyjson_alc alc = {allocate, resize, release, store->allocator};
            yyjson_mut_doc *document = yyjson_mut_doc_new(&alc);
            yyjson_mut_val *copy_refs = document ? yyjson_val_mut_copy(document, refs) : NULL;
            status = copy_refs ? freeze(store->allocator, copy_refs, &context->refs, error)
                               : fail(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
            yyjson_mut_doc_free(document);
        }
    }
    if (status == BC_OK)
        *out = context;
    else
        bc_average_v2_sources_enqueue_context_free(context);
    return status;
}
static BcStatus descriptor_check(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                 const char *project, yyjson_val *descriptor, BcArtifact *artifact,
                                 BcError *error) {
    BcStatus status = bc_schema_validate(schemas, "average_v2_rt", "SourceArtifact", descriptor, error);
    if (status == BC_OK && strcmp(s(descriptor, "media_type"), BC_AVERAGE_V2_SELECTION_MEDIA))
        status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_MEDIA");
    BcString normalized = {0};
    if (status == BC_OK)
        status = bc_decimal_normalize_number(store->allocator, bc_json_number(f(descriptor, "byte_length")),
                                             &normalized, error);
    uint64_t length = 0;
    if (status == BC_OK &&
        (!length_value(normalized.data, &length) || !length || length > BC_AVERAGE_V2_SELECTION_BYTES))
        status = fail(error, BC_RESOURCE_LIMIT, "AVERAGE_V2_SELECTOR_BYTES");
    bc_string_free(&normalized);
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = query(store,
                       "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
                       "workspace_id=$1::uuid "
                       "AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR SHARE) "
                       "SELECT a.byte_length::text,a.media_type,a.redistribution FROM carbon.artifacts a "
                       "WHERE a.workspace_id=$1::uuid "
                       "AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 "
                       "AND(a.visibility='workspace_members' OR "
                       "EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a",
                       6,
                       (const char *[]){store->workspace, project, s(descriptor, "artifact_id"),
                                        s(descriptor, "sha256"), store->issuer, store->subject},
                       &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = fail(error, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    uint64_t stored_length = 0;
    if (status == BC_OK &&
        (!length_value(PQgetvalue(rows, 0, 0), &stored_length) || stored_length != length ||
         strcmp(PQgetvalue(rows, 0, 1), s(descriptor, "media_type")) ||
         strcmp(PQgetvalue(rows, 0, 2), s(descriptor, "redistribution"))))
        status = fail(error, BC_STORAGE_FAILURE, "AVERAGE_V2_SELECTOR_METADATA");
    PQclear(rows);
    if (status == BC_OK) {
        artifact->byte_length = length;
        (void)snprintf(artifact->sha256, sizeof(artifact->sha256), "%s", s(descriptor, "sha256"));
        int fd = -1;
        status = bc_artifact_open_verified(files, artifact, &fd, error);
        if (fd >= 0)
            (void)close(fd);
    }
    return status;
}
BcStatus av2j_selection_read(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                             const char *project, yyjson_val *descriptor, const char *job_id,
                             yyjson_val *bundle, BcJson *out, BcError *error) {
    *out = (BcJson){0};
    if (!store || !store->authorized || !store->in_transaction || !schemas || !files || !project ||
        !descriptor || !job_id || !bundle)
        return fail(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_ARGUMENT");
    BcStatus status = bc_store_require_role(store, store->role, error);
    BcArtifact artifact = {0};
    if (status == BC_OK)
        status = descriptor_check(store, schemas, files, project, descriptor, &artifact, error);
    int fd = -1;
    if (status == BC_OK)
        status = bc_artifact_open_verified(files, &artifact, &fd, error);
    void *mapped = MAP_FAILED;
    if (status == BC_OK) {
        mapped = mmap(NULL, (size_t)artifact.byte_length, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            status = fail(error, BC_STORAGE_FAILURE, "AVERAGE_V2_SELECTOR_MAP");
    }
    if (status == BC_OK)
        status = bc_json_parse(store->allocator, mapped, (size_t)artifact.byte_length, NULL, out, error);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)artifact.byte_length);
    if (fd >= 0)
        (void)close(fd);
    yyjson_val *value = yyjson_doc_get_root(out->doc),
               *base = f(bundle, "base_bundle") ? f(bundle, "base_bundle") : bundle;
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_v2_rt", "BindingSelectionIndex", value, error);
    char digest[65];
    if (status == BC_OK)
        status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", digest, error);
    if (status == BC_OK &&
        (strcmp(digest, s(value, "content_hash")) || strcmp(s(value, "workspace_id"), store->workspace) ||
         strcmp(s(value, "project_id"), project) || strcmp(s(value, "job_id"), job_id) ||
         !bc_json_equal(f(value, "input_hash"), f(bundle, "input_hash")) ||
         !bc_json_equal(f(f(value, "methodology_profile_revision"), "id"),
                        f(f(base, "methodology_profile"), "id")) ||
         !bc_json_equal(f(f(value, "methodology_profile_revision"), "content_hash"),
                        f(f(base, "methodology_profile"), "content_hash"))))
        status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_PIN");
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus av2j_sources_enqueue(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                              const char *project, yyjson_val *bundle, const char *job_id,
                              const char *created_at, const char *created_by,
                              BcAverageV2EnqueueContext *prepared, BcJson *out,
                              bool *handled, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (handled)
        *handled = false;
    if (!store || !schemas || !files || !project || !bundle || !job_id || !created_at || !created_by ||
        !out || !handled)
        return fail(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_ARGUMENT");
    yyjson_val *base = f(bundle, "base_bundle") ? f(bundle, "base_bundle") : bundle,
               *profile = f(base, "methodology_profile");
    if (!bc_average_v2_profile(profile))
        return BC_OK;
    *handled = true;
    BcStatus status = bc_store_require_role(store, BC_ROLE_EDITOR, error);
    yyjson_val *resource = NULL, *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(f(base, "resource_revisions"));
    while ((value = yyjson_arr_iter_next(&it)))
        if (!strcmp(s(value, "resource_type"), "lifecycle_plan") &&
            bc_json_equal(f(f(value, "payload"), "id"), f(f(base, "lifecycle_plan"), "id")) &&
            bc_json_equal(f(f(value, "payload"), "content_hash"),
                          f(f(base, "lifecycle_plan"), "content_hash"))) {
            if (resource)
                status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_AMBIGUOUS");
            resource = value;
        }
    if (status == BC_OK && !resource)
        status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_REQUIRED");
    BcAverageV2ReadContext *reader = NULL;
    BcAverageV2Application *application = NULL;
    BcJson refs = {0}, index = {0};
    if (status == BC_OK && prepared)
        status = av2j_enqueue_recheck(prepared, store, schemas, files, project, bundle, error);
    if (status == BC_OK && prepared &&
        (strcmp(prepared->resource_id, s(resource, "id")) ||
         strcmp(prepared->resource_hash, s(resource, "content_hash"))))
        status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_CONTEXT");
    if (status == BC_OK && !prepared)
        status = bc_average_v2_store_application_load(store, schemas, files, project, profile, resource, true,
                                                      NULL, &reader, &application, &refs, error);
    yyjson_val *binding_refs = yyjson_doc_get_root(prepared ? prepared->refs.doc : refs.doc);
    if (status == BC_OK && !yyjson_arr_size(binding_refs))
        status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_BINDING_METADATA_REQUIRED");
    if (status == BC_OK && !prepared)
        status =
            bc_average_v2_application_gate(application, store->allocator, schemas, base, NULL, NULL, error);
    yyjson_alc alc = {allocate, resize, release, store->allocator};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(&alc);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    if (status == BC_OK &&
        (!root || !string(doc, root, "id", job_id) || !string(doc, root, "job_id", job_id) ||
         !string(doc, root, "workspace_id", store->workspace) || !string(doc, root, "project_id", project) ||
         !string(doc, root, "created_at", created_at) || !string(doc, root, "created_by", created_by) ||
         !string(doc, root, "contract_version", "0.2.0") ||
         !copy(doc, root, "input_hash", f(bundle, "input_hash")) ||
         !pin(doc, root, "methodology_profile_revision", profile) ||
         !pin(doc, root, "lifecycle_resource_revision", resource) ||
         !copy(doc, root, "binding_refs", binding_refs) ||
         !yyjson_mut_obj_add_false(doc, root, "normative")))
        status = fail(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    if (status == BC_OK)
        status = freeze(store->allocator, root, &index, error);
    char digest[65];
    if (status == BC_OK)
        status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(index.doc),
                                     "record", digest, error);
    if (status == BC_OK && !string(doc, root, "content_hash", digest))
        status = fail(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    bc_json_free(&index);
    if (status == BC_OK)
        status = freeze(store->allocator, root, &index, error);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_v2_rt", "BindingSelectionIndex",
                                    yyjson_doc_get_root(index.doc), error);
    BcString bytes = {0};
    if (status == BC_OK)
        status = bc_canonical_encode_ex(store->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(index.doc),
                                        "", BC_AVERAGE_V2_SELECTION_BYTES, &bytes, error);
    BcArtifact artifact = {0};
    if (status == BC_OK)
        status = bc_artifact_put(files, bytes.data, bytes.len, &artifact, error);
    bc_string_free(&bytes);
    /* Selector artifact IDs are separate from the job/input/snapshot IDs. */
    char artifact_key[100], artifact_hash[65], artifact_id[37], length[32];
    int key_length = snprintf(artifact_key, sizeof(artifact_key), "average-v2-binding-selector:%s", job_id);
    if (status == BC_OK &&
        (key_length < 0 || (size_t)key_length >= sizeof(artifact_key) || strlen(job_id) != 36))
        status = fail(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_ARGUMENT");
    if (status == BC_OK)
        status = bc_sha256(artifact_key, (size_t)key_length, artifact_hash, error);
    if (status == BC_OK) {
        artifact_hash[12] = '8';
        unsigned variant =
            (unsigned)(artifact_hash[16] <= '9' ? artifact_hash[16] - '0' : artifact_hash[16] - 'a' + 10);
        artifact_hash[16] = "89ab"[variant & 3u];
        (void)snprintf(artifact_id, sizeof(artifact_id), "%.8s-%.4s-%.4s-%.4s-%.12s", artifact_hash,
                       artifact_hash + 8, artifact_hash + 12, artifact_hash + 16, artifact_hash + 20);
    }
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)artifact.byte_length);
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = query(store,
                       "INSERT INTO "
                       "carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,parent_"
                       "namespace,parent_kind,"
                       "parent_id,redistribution) "
                       "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,'base','Project',$7::uuid,'"
                       "reference_only') RETURNING 1",
                       7,
                       (const char *[]){store->workspace, project, artifact_id, artifact.sha256, length,
                                        BC_AVERAGE_V2_SELECTION_MEDIA, s(f(base, "project_revision"), "id")},
                       &rows, error);
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = query(
            store,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING 1",
            5, (const char *[]){store->workspace, project, artifact_id, store->issuer, store->subject}, &rows,
            error);
    PQclear(rows);
    yyjson_mut_val *descriptor = doc ? yyjson_mut_obj(doc) : NULL;
    if (status == BC_OK &&
        (!descriptor || !string(doc, descriptor, "artifact_id", artifact_id) ||
         !string(doc, descriptor, "sha256", artifact.sha256) ||
         !yyjson_mut_obj_add_val(doc, descriptor, "byte_length", yyjson_mut_rawcpy(doc, length)) ||
         !string(doc, descriptor, "media_type", BC_AVERAGE_V2_SELECTION_MEDIA) ||
         !string(doc, descriptor, "redistribution", "reference_only")))
        status = fail(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    if (status == BC_OK)
        status = freeze(store->allocator, descriptor, out, error);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_v2_rt", "SourceArtifact", yyjson_doc_get_root(out->doc),
                                    error);
    yyjson_mut_doc_free(doc);
    bc_json_free(&index);
    bc_json_free(&refs);
    bc_average_v2_application_free(application);
    bc_average_v2_store_bindings_close(reader);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus bc_average_v2_sources_enqueue(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                       const char *project, yyjson_val *bundle, const char *job_id,
                                       const char *created_at, const char *created_by, BcJson *out,
                                       bool *handled, BcError *error) {
    return av2j_sources_enqueue(store, schemas, files, project, bundle, job_id, created_at, created_by,
                                NULL, out, handled, error);
}
BcStatus bc_average_v2_sources_attach(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                      const char *project, const char *job_id, yyjson_val *descriptor,
                                      BcError *error) {
    if (!descriptor)
        return BC_OK;
    if (!store || !store->authorized || !store->in_transaction || !job_id)
        return fail(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTOR_ARGUMENT");
    BcArtifact artifact = {0};
    BcStatus status = descriptor_check(store, schemas, files, project, descriptor, &artifact, error);
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = query(
            store,
            "INSERT INTO carbon.calculation_job_sources(workspace_id,project_id,job_id,artifact_id,sha256) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5) ON CONFLICT DO NOTHING RETURNING 1",
            5,
            (const char *[]){store->workspace, project, job_id, s(descriptor, "artifact_id"),
                             artifact.sha256},
            &rows, error);
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = query(store,
                       "SELECT 1 FROM carbon.calculation_job_sources WHERE workspace_id=$1::uuid AND "
                       "project_id=$2::uuid "
                       "AND job_id=$3::uuid AND artifact_id=$4::uuid AND sha256=$5",
                       5,
                       (const char *[]){store->workspace, project, job_id, s(descriptor, "artifact_id"),
                                        artifact.sha256},
                       &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = fail(error, BC_CONFLICT, "AVERAGE_V2_SELECTOR_SOURCE_CONFLICT");
    PQclear(rows);
    return status;
}
