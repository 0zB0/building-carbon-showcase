#define _POSIX_C_SOURCE 200809L
#include "average_replacements.h"
#include "scenario_store.h"
#include "bc/average_replacement_sources.h"
#include "bc/scenario_initial_anchor.h"
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    yyjson_mut_doc *doc;
    BcStatus status;
    BcError *error;
    const BcApiRequest *request;
} Author;
typedef struct {
    BcDomainGraph graph;
    BcStoredScenarioSources sources;
    BcJson descriptor, anchor, closure;
} Source;
static yyjson_val *f(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static const char *s(yyjson_val *v, const char *key) {
    const char *value = yyjson_get_str(f(v, key));
    return value ? value : "";
}
static BcStatus failure(BcError *e, BcStatus status, const char *code) {
    return bc_api_error(e, status, code);
}
static bool alive(Author *a) {
    uint64_t remaining = 0;
    if (a->status == BC_OK)
        a->status = bc_api_deadline_remaining(a->request, &remaining, a->error);
    return a->status == BC_OK;
}
static bool expired(void *context) { return !alive(context); }
static void put(Author *a, yyjson_mut_val *object, const char *key, yyjson_mut_val *value) {
    if (a->status == BC_OK && (!object || !value || !yyjson_mut_obj_add_val(a->doc, object, key, value)))
        a->status = failure(a->error, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
}
static void copy(Author *a, yyjson_mut_val *object, const char *key, yyjson_val *value) {
    if (a->status == BC_OK)
        put(a, object, key, value ? yyjson_val_mut_copy(a->doc, value) : yyjson_mut_null(a->doc));
}
static void text(Author *a, yyjson_mut_val *object, const char *key, const char *value) {
    if (a->status == BC_OK)
        put(a, object, key, value ? yyjson_mut_strcpy(a->doc, value) : NULL);
}
static void append(Author *a, yyjson_mut_val *array, yyjson_mut_val *value) {
    if (a->status == BC_OK && (!array || !value || !yyjson_mut_arr_append(array, value)))
        a->status = failure(a->error, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
}
static yyjson_mut_val *pin(Author *a, yyjson_val *value) {
    if (!a->doc || a->status != BC_OK)
        return NULL;
    yyjson_mut_val *result = yyjson_mut_obj(a->doc);
    copy(a, result, "id", f(value, "id"));
    if (f(value, "content_hash"))
        copy(a, result, "content_hash", f(value, "content_hash"));
    else {
        char hash[65];
        if (a->status == BC_OK)
            a->status = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, value, "record", hash, a->error);
        if (a->status == BC_OK)
            text(a, result, "content_hash", hash);
    }
    return result;
}
static BcStatus freeze(yyjson_mut_doc *doc, BcJson *out, BcError *e) {
    BcString raw = {0};
    BcStatus status = bc_api_serialize(doc, &raw, e);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, out, e);
    bc_string_free(&raw);
    return status;
}
static BcStatus arguments(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                           const BcApiRequest *request, const char *id, BcApiResponse *out, BcError *e) {
    if (!cfg || !cfg->artifacts || !store || !schemas || !request || !out || !bc_api_identifier(id) ||
        request->query_count)
        return failure(e, BC_INVALID_INPUT, "AVERAGE_ARGUMENT");
    return BC_OK;
}
static yyjson_val *selected(Author *a, yyjson_val *rows, yyjson_val *ref) {
    yyjson_val *result = NULL, *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(rows);
    while (alive(a) && (value = yyjson_arr_iter_next(&it))) {
        if (strcmp(s(value, "id"), s(ref, "id")))
            continue;
        if (result || (f(ref, "content_hash") && strcmp(s(value, "content_hash"), s(ref, "content_hash")))) {
            a->status = failure(a->error, BC_CONFLICT, "AVERAGE_SOURCE_PIN_CHANGED");
            break;
        }
        result = value;
    }
    if (a->status == BC_OK && !result)
        a->status = failure(a->error, BC_INVALID_INPUT, "AVERAGE_SOURCE_NOT_FOUND");
    return result;
}
static void source_free(Source *source) {
    bc_json_free(&source->descriptor);
    bc_json_free(&source->anchor);
    bc_json_free(&source->closure);
    bc_api_scenario_sources_free(&source->sources);
    bc_domain_graph_free(&source->graph);
}
static void head(Author *a, BcStore *store, const char *project, yyjson_mut_val *heads,
                 const char *kind, yyjson_val *value) {
    if (!alive(a))
        return;
    char hash[65];
    a->status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", hash, a->error);
    PGresult *rows = NULL;
    if (a->status == BC_OK)
        a->status = bc_api_db_query(store,
            "SELECT slot_kind,slot_id::text FROM carbon.heads WHERE workspace_id=$1::uuid AND "
            "project_id=$2::uuid AND namespace='base' AND record_kind=$3 AND record_id=$4::uuid "
            "AND content_hash=$5 ORDER BY slot_kind,slot_id LIMIT 3 FOR SHARE", 5,
            (const char *[]){store->workspace, project, kind, s(value, "id"), hash}, &rows, a->error);
    if (a->status == BC_OK && PQntuples(rows) != 1)
        a->status = failure(a->error, BC_CONFLICT, "AVERAGE_SOURCE_CAPTURE_CHANGED");
    if (a->status == BC_OK) {
        bool duplicate = false;
        size_t index, count;
        yyjson_mut_val *item;
        yyjson_mut_arr_foreach(heads, index, count, item)
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(item, "slot_kind"), PQgetvalue(rows, 0, 0)) &&
                yyjson_mut_equals_str(yyjson_mut_obj_get(item, "slot_id"), PQgetvalue(rows, 0, 1)))
                duplicate = true;
        if (!duplicate) {
            yyjson_mut_val *entry = yyjson_mut_obj(a->doc);
            text(a, entry, "namespace", "base");
            text(a, entry, "kind", kind);
            text(a, entry, "slot_kind", PQgetvalue(rows, 0, 0));
            text(a, entry, "slot_id", PQgetvalue(rows, 0, 1));
            put(a, entry, "revision", pin(a, value));
            append(a, heads, entry);
        }
    }
    PQclear(rows);
}
static void resource_heads(Author *a, BcStore *store, BcSchemaRegistry *schemas, const char *project,
                           BcDomainGraph *graph, yyjson_mut_val *refs, yyjson_mut_val *heads) {
    PGresult *rows = NULL;
    if (alive(a))
        a->status = bc_api_db_query(store,
            "SELECT record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND namespace='base' AND slot_kind LIKE 'resource.%' "
            "ORDER BY slot_kind,slot_id LIMIT 257 FOR SHARE", 2,
            (const char *[]){store->workspace, project}, &rows, a->error);
    if (a->status == BC_OK && PQntuples(rows) > 256)
        a->status = failure(a->error, BC_RESOURCE_LIMIT, "AVERAGE_SOURCE_RESOURCE_LIMIT");
    for (int i = 0; a->status == BC_OK && i < PQntuples(rows); i++) {
        const BcDomainEntry *entry = bc_domain_graph_find(graph, "base", "RevisionedResource", PQgetvalue(rows, i, 0));
        if (!entry || strcmp(entry->hash, PQgetvalue(rows, i, 1))) {
            a->status = failure(a->error, BC_CONFLICT, "AVERAGE_SOURCE_CAPTURE_CHANGED");
            break;
        }
        a->status = bc_schema_validate(schemas, "base", "RevisionedResource", entry->value, a->error);
        if (refs) {
            yyjson_mut_val *ref = yyjson_mut_obj(a->doc);
            copy(a, ref, "resource_type", f(entry->value, "resource_type"));
            put(a, ref, "revision", pin(a, entry->value));
            append(a, refs, ref);
        }
        if (heads)
            head(a, store, project, heads, "RevisionedResource", entry->value);
    }
    PQclear(rows);
}
static BcStatus load_source(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                             const BcApiRequest *request, const char *project, yyjson_val *current,
                             yyjson_val *material, yyjson_val *factor, Source *out, BcError *e) {
    BcStatus status = bc_domain_graph_load(store, schemas, project, current, &out->graph, e);
    if (status == BC_OK)
        status = bc_api_scenario_sources(cfg, &out->graph, current, NULL, &out->sources, e);
    Author a = {.doc = yyjson_mut_doc_new(NULL), .status = status, .error = e, .request = request};
    yyjson_mut_val *root = a.doc ? yyjson_mut_obj(a.doc) : NULL,
                   *resources = a.doc ? yyjson_mut_arr(a.doc) : NULL;
    if (a.status == BC_OK && (!root || !resources))
        a.status = failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (a.doc)
        yyjson_mut_doc_set_root(a.doc, root);
    put(&a, root, "project_revision", pin(&a, current));
    put(&a, root, "methodology_profile_revision", pin(&a, out->sources.sources.methodology_profile));
    copy(&a, root, "dataset_revision_refs", f(current, "active_dataset_revision_refs"));
    put(&a, root, "resource_revision_refs", resources);
    resource_heads(&a, store, schemas, project, &out->graph, resources, NULL);
    put(&a, root, "active_model_revision", out->sources.sources.active_model_revision
        ? pin(&a, out->sources.sources.active_model_revision) : (a.doc ? yyjson_mut_null(a.doc) : NULL));
    text(&a, root, "purpose", "source_anchor_preparation");
    char hash[65], id[37], now[32];
    if (a.status == BC_OK)
        a.status = bc_api_seal(a.doc, hash, e);
    if (a.status == BC_OK)
        a.status = freeze(a.doc, &out->descriptor, e);
    if (a.status == BC_OK)
        a.status = bc_schema_validate(schemas, "average_rt", "SourceSelectionDescriptor",
                                      yyjson_doc_get_root(out->descriptor.doc), e);
    if (a.status == BC_OK)
        a.status = bc_api_new_id(id, e);
    if (a.status == BC_OK && !bc_api_timestamp(now))
        a.status = failure(e, BC_INTERNAL_ERROR, "AVERAGE_TIMESTAMP");
    BcScenarioMetadata metadata = {id, now, store->subject, "building-carbon-initial-source-anchor/1.0.0"};
    BcScenarioLimits limits = bc_scenario_limits();
    limits.cancelled = expired;
    limits.cancellation_context = &a;
    if (alive(&a)) {
        status = bc_scenario_prepare_initial_anchor(store->allocator, schemas, &out->sources.sources,
            yyjson_doc_get_root(out->descriptor.doc), material, factor, &metadata, &limits,
            &out->anchor, &out->closure, e);
        if (a.status == BC_OK)
            a.status = status;
        else {
            uint64_t remaining = 0;
            a.status = bc_api_deadline_remaining(request, &remaining, e);
        }
    }
    yyjson_mut_doc_free(a.doc);
    return a.status;
}
static void artifact(Author *a, const BcApiConfig *cfg, BcStore *store, const char *project,
                     yyjson_mut_val *out, const char *id, const char *sha) {
    if (!alive(a))
        return;
    size_t index, count;
    yyjson_mut_val *known;
    yyjson_mut_arr_foreach(out, index, count, known) {
        if (yyjson_mut_equals_str(yyjson_mut_obj_get(known, "artifact_id"), id)) {
            if (!yyjson_mut_equals_str(yyjson_mut_obj_get(known, "sha256"), sha))
                a->status = failure(a->error, BC_STORAGE_FAILURE, "AVERAGE_SOURCE_ARTIFACT_CONFLICT");
            return;
        }
    }
    PGresult *rows = NULL;
    if (alive(a))
        a->status = bc_api_db_query(store,
            "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active "
            "FOR SHARE) SELECT a.byte_length::text,a.media_type,a.redistribution FROM carbon.artifacts a "
            "WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 "
            "AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) "
            "FOR SHARE OF a", 6, (const char *[]){store->workspace, project, id, sha, store->issuer, store->subject},
            &rows, a->error);
    if (a->status == BC_OK && PQntuples(rows) != 1)
        a->status = failure(a->error, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    BcArtifact value = {0};
    if (a->status == BC_OK) {
        char *end = NULL;
        errno = 0;
        unsigned long long length = strtoull(PQgetvalue(rows, 0, 0), &end, 10);
        if (errno || !end || *end || !length || length > 16777216u)
            a->status = failure(a->error, BC_RESOURCE_LIMIT, "AVERAGE_SOURCE_ARTIFACT_SIZE");
        value.byte_length = (uint64_t)length;
        (void)snprintf(value.sha256, sizeof(value.sha256), "%s", sha);
    }
    int fd = -1;
    if (a->status == BC_OK)
        a->status = bc_artifact_open_verified(cfg->artifacts, &value, &fd, a->error);
    if (fd >= 0)
        (void)close(fd);
    if (a->status == BC_OK) {
        yyjson_mut_val *item = yyjson_mut_obj(a->doc);
        text(a, item, "artifact_id", id);
        text(a, item, "sha256", sha);
        put(a, item, "byte_length", yyjson_mut_uint(a->doc, value.byte_length));
        text(a, item, "media_type", PQgetvalue(rows, 0, 1));
        text(a, item, "redistribution", PQgetvalue(rows, 0, 2));
        append(a, out, item);
    }
    PQclear(rows);
}
static void artifacts(Author *a, const BcApiConfig *cfg, BcStore *store, const char *project,
                      yyjson_mut_val *out, yyjson_val *values, const char *hash_key) {
    yyjson_val *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(values);
    while (alive(a) && (value = yyjson_arr_iter_next(&it)))
        artifact(a, cfg, store, project, out, s(value, "artifact_id"), s(value, hash_key));
}
static BcStatus source_context(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                const BcApiRequest *request, const char *project, Source *source,
                                yyjson_val *body, BcJson *out, BcError *e) {
    yyjson_val *closure = yyjson_doc_get_root(source->closure.doc),
               *anchor = yyjson_doc_get_root(source->anchor.doc);
    Author a = {.doc = yyjson_mut_doc_new(NULL), .status = BC_OK, .error = e, .request = request};
    yyjson_mut_val *root = a.doc ? yyjson_mut_obj(a.doc) : NULL,
                   *heads = a.doc ? yyjson_mut_arr(a.doc) : NULL,
                   *files = a.doc ? yyjson_mut_arr(a.doc) : NULL;
    if (!root || !heads || !files)
        a.status = failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (a.doc)
        yyjson_mut_doc_set_root(a.doc, root);
    copy(&a, root, "project_revision", f(closure, "project_revision"));
    copy(&a, root, "methodology_profile", f(closure, "methodology_profile"));
    const char *keys[] = {"material_use", "quantity_observation", "product_revision", "mapping_decision", "original_impact"};
    const char *arrays[] = {"material_uses", "quantity_observations", "product_revisions", "mapping_decisions", "factor_observations"};
    const char *pins[] = {"material_use_revision", "quantity_revision", "product_revision", "mapping_revision", "original_factor_revision"};
    for (size_t i = 0; alive(&a) && i < 5; i++)
        copy(&a, root, keys[i], selected(&a, f(closure, arrays[i]), f(anchor, pins[i])));
    yyjson_val *original = selected(&a, f(closure, "factor_observations"), f(anchor, "original_factor_revision"));
    yyjson_val *declaration = NULL, *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(f(closure, "declaration_revisions"));
    while (alive(&a) && (value = yyjson_arr_iter_next(&it)))
        if (!strcmp(s(value, "id"), s(original, "declaration_revision_id"))) {
            if (declaration)
                a.status = failure(e, BC_INVALID_INPUT, "AVERAGE_SOURCE_AMBIGUOUS");
            declaration = value;
        }
    if (a.status == BC_OK && !declaration)
        a.status = failure(e, BC_INVALID_INPUT, "AVERAGE_DECLARATION_NOT_FOUND");
    copy(&a, root, "original_declaration", declaration);
    yyjson_val *resource = selected(&a, f(closure, "resource_revisions"), f(body, "lifecycle_resource_revision"));
    if (a.status == BC_OK && strcmp(s(resource, "resource_type"), "lifecycle_plan"))
        a.status = failure(e, BC_INVALID_INPUT, "AVERAGE_LIFECYCLE_RESOURCE");
    copy(&a, root, "lifecycle_resource_revision", resource);
    copy(&a, root, "lifecycle_plan", f(closure, "lifecycle_plan"));
    copy(&a, root, "source_event", f(anchor, "source_event"));
    copy(&a, root, "source_flow", f(anchor, "source_flow"));
    copy(&a, root, "source_anchor", anchor);
    copy(&a, root, "evidence", f(closure, "evidence"));
    copy(&a, root, "review_decisions", f(closure, "review_decisions"));
    put(&a, root, "current_heads", heads);
    put(&a, root, "source_artifacts", files);
    copy(&a, root, "report_set_id", f(body, "report_set_id"));
    text(&a, root, "initial_condition", "new_installation_at_assessment_start");
    text(&a, root, "supported_scope", "initial_production_and_period_average_replacement_production_only");
    head(&a, store, project, heads, "Project", f(closure, "project_revision"));
    head(&a, store, project, heads, "MappingDecision", selected(&a, f(closure, "mapping_decisions"), f(anchor, "mapping_revision")));
    resource_heads(&a, store, schemas, project, &source->graph, NULL, heads);
    it = yyjson_arr_iter_with(f(closure, "review_decisions"));
    while (alive(&a) && (value = yyjson_arr_iter_next(&it)))
        head(&a, store, project, heads, "ReviewDecision", value);
    artifacts(&a, cfg, store, project, files, f(closure, "source_artifacts"), "content_hash");
    if (a.status == BC_OK)
        a.status = freeze(a.doc, out, e);
    if (a.status == BC_OK)
        a.status = bc_schema_validate(schemas, "average_rt", "SourceContext", yyjson_doc_get_root(out->doc), e);
    yyjson_mut_doc_free(a.doc);
    return a.status;
}
static BcStatus self_hash(const BcApiRequest *request, char hash[65], BcError *e) {
    int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    struct stat info;
    BcStatus status = BC_OK;
    if (fd < 0 || fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 1 || info.st_size > 128 * 1024 * 1024)
        status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_BUILD_UNAVAILABLE");
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    if (!context && status == BC_OK)
        status = failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (status == BC_OK && EVP_DigestInit_ex(context, EVP_sha256(), NULL) != 1)
        status = failure(e, BC_INTERNAL_ERROR, "AVERAGE_BUILD_DIGEST");
    unsigned char buffer[32768], digest[EVP_MAX_MD_SIZE];
    uint64_t total = 0;
    while (status == BC_OK && total < (uint64_t)info.st_size) {
        uint64_t remaining = 0;
        status = bc_api_deadline_remaining(request, &remaining, e);
        if (status != BC_OK)
            break;
        ssize_t size = read(fd, buffer, sizeof(buffer));
        if (size < 0 && errno == EINTR)
            continue;
        if (size <= 0 || EVP_DigestUpdate(context, buffer, (size_t)size) != 1) {
            status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_BUILD_UNAVAILABLE");
            break;
        }
        total += (uint64_t)size;
    }
    unsigned int length = 0;
    if (status == BC_OK && (total != (uint64_t)info.st_size || EVP_DigestFinal_ex(context, digest, &length) != 1 || length != 32))
        status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_BUILD_UNAVAILABLE");
    if (status == BC_OK) {
        static const char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < 32; i++) {
            hash[2 * i] = hex[digest[i] >> 4];
            hash[2 * i + 1] = hex[digest[i] & 15u];
        }
        hash[64] = 0;
    }
    EVP_MD_CTX_free(context);
    if (fd >= 0)
        (void)close(fd);
    return status;
}
static bool core_kind(const char *kind) {
    static const char *const names[] = {"Project", "MethodologyProfileRevision", "ModuleRegistryRevision",
        "AssessmentScope", "LifecyclePlan", "DatasetManifest", "ModelRevision", "ElementRevision",
        "Evidence", "QuantityObservation", "ImpactObservation", "ProductRevision", "MaterialUseRevision",
        "ApplicationRequirementSet", "ReviewDecision", "ProcessOverride", "DeclarationRevision", "TransportPlan",
        "EnergyInput", "WaterInput", "MappingRule", "MappingDecision", "QuantitySelection", "BiogenicStockRecord",
        "RevisionedResource", "UnitConversion"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (!strcmp(kind, names[i]))
            return true;
    return false;
}
static BcStatus link_graph(BcStore *store, const char *project, BcDomainGraph *graph,
                            const BcRecordRef *owner, const BcApiRequest *request, BcError *e) {
    for (size_t i = 0; i < graph->count; i++) {
        const BcDomainEntry *entry = graph->entries + i;
        if (strcmp(entry->namespace_name, "base") || !core_kind(entry->kind))
            continue;
        uint64_t remaining = 0;
        BcStatus status = bc_api_deadline_remaining(request, &remaining, e);
        if (status != BC_OK)
            return status;
        BcRecordRef target = {"base", entry->kind, s(entry->value, "id"), entry->hash, "record"};
        status = bc_store_link(store, project, owner, "source", &target, e);
        if (status != BC_OK)
            return status;
    }
    return BC_OK;
}
static BcStatus response(BcSchemaRegistry *schemas, const char *definition, BcJson *value,
                          unsigned status, BcApiResponse *out, BcError *e) {
    yyjson_val *root = yyjson_doc_get_root(value->doc);
    BcStatus result = bc_api_json_response_for(schemas, "average_rt", definition, value, status, out, e);
    if (result == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", s(root, "project_id"));
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", s(root, "content_hash"));
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/average-replacements/0.1.0/%s/%s",
                       !strcmp(definition, "Binding") ? "bindings" : "proposals", s(root, "id"));
    }
    return result;
}
/* A real newly uploaded model document has a real candidate Evidence anchor.
 * Its ordinary review and numeric adoption remain separate operations. */
static BcStatus evidence_publish(BcStore *store, const char *project, yyjson_val *value, BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_val_mut_copy(doc, value) : NULL;
    BcStatus status = root ? BC_OK : failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    char hash[65] = {0};
    if (status == BC_OK)
        status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", hash, e);
    BcString raw = {0};
    if (status == BC_OK)
        status = bc_api_serialize(doc, &raw, e);
    BcRecordRef ref = {"base", "Evidence", s(value, "id"), hash, "record"};
    if (status == BC_OK)
        status = bc_store_record_put(store, project, &ref, (BcStringView){raw.data, raw.len}, e);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus audit(BcStore *store, const char *project, const char *operation, yyjson_val *value,
                       yyjson_val *reason, BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_mut_val *reason_value = doc ? yyjson_val_mut_copy(doc, reason) : NULL;
    bool ok = root && bc_api_put_string(doc, root, "id", s(value, "id")) &&
        bc_api_put_string(doc, root, "content_hash", s(value, "content_hash")) &&
        reason_value && yyjson_mut_obj_add_val(doc, root, "reason", reason_value);
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    BcString raw = {0};
    BcStatus status = ok ? bc_api_serialize(doc, &raw, e) : failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(store,
            "WITH a AS(INSERT INTO carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,"
            "operation,target_id,content_hash) VALUES($1::uuid,$2::uuid,$3,$4,$5,$6,$7) RETURNING workspace_id,project_id) "
            "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
            "SELECT workspace_id,project_id,$5,$6::uuid,convert_to($8::text,'UTF8') FROM a RETURNING sequence", 8,
            (const char *[]){store->workspace, project, store->issuer, store->subject, operation,
                s(value, "id"), s(value, "content_hash"), raw.data}, &rows, e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_AUDIT_FAILED");
    PQclear(rows);
    bc_string_free(&raw);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus replay(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                        const char *project, bool binding, BcApiResponse *out, BcError *e) {
    BcJson saved = {0}, actual = {0};
    BcStatus status = bc_json_parse(store->allocator, out->body.data, out->body.len, NULL, &saved, e);
    yyjson_val *value = yyjson_doc_get_root(saved.doc);
    BcRecordRef ref = {"base", binding ? "AverageReplacementBinding" : "AverageReplacementCandidate",
                       s(value, "id"), s(value, "content_hash"), "record"};
    if (status == BC_OK)
        status = binding ? bc_average_replacement_binding_read(store, schemas, cfg->artifacts, project, &ref, false, &actual, e)
                         : bc_average_replacement_proposal_read(store, schemas, cfg->artifacts, project, &ref, false, &actual, e);
    if (status == BC_OK && strcmp(s(yyjson_doc_get_root(actual.doc), "content_hash"), s(value, "content_hash")))
        status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_REPLAY_INTEGRITY");
    if (status == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", ref.hash);
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/average-replacements/0.1.0/%s/%s",
                       binding ? "bindings" : "proposals", ref.id);
    }
    bc_json_free(&actual);
    bc_json_free(&saved);
    return status;
}
BcStatus bc_api_average_replacement_prepare(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                            const BcApiRequest *req, const char *project, yyjson_val *body,
                                            BcApiResponse *out, BcError *e) {
    BcStatus status = arguments(cfg, store, schemas, req, project, out, e);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(req, &request, e);
    if (status == BC_OK)
        status = bc_store_require_role(store, BC_ROLE_EDITOR, e);
    if (status == BC_OK && strlen(store->subject) > 200)
        status = failure(e, BC_INVALID_INPUT, "AVERAGE_AUTHOR_LIMIT");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_rt", "PrepareRequest", body, e);
    bool repeated = false;
    char request_hash[65] = {0};
    if (status == BC_OK)
        status = bc_api_replay(store, &request, "prepareAverageReplacement", project, body, request_hash, &repeated, out, e);
    if (status == BC_OK && repeated)
        return replay(cfg, store, schemas, project, false, out, e);
    BcJson current = {0}, context = {0}, proposal = {0};
    Source source = {0};
    if (status == BC_OK)
        status = bc_api_project_guard(store, &request, project, true, &current, e);
    yyjson_val *project_value = yyjson_doc_get_root(current.doc);
    if (status == BC_OK && (strcmp(s(project_value, "id"), s(f(body, "project_revision"), "id")) ||
        strcmp(s(project_value, "content_hash"), s(f(body, "project_revision"), "content_hash")) ||
        strcmp(s(project_value, "methodology_profile_revision_id"), s(f(body, "methodology_profile_revision"), "id"))))
        status = failure(e, BC_CONFLICT, "AVERAGE_PROJECT_PIN_CHANGED");
    if (status == BC_OK)
        status = load_source(cfg, store, schemas, &request, project, project_value,
            f(body, "material_use_revision"), f(body, "original_factor_revision"), &source, e);
    if (status == BC_OK && strcmp(s(source.sources.sources.methodology_profile, "content_hash"), s(f(body, "methodology_profile_revision"), "content_hash")))
        status = failure(e, BC_CONFLICT, "AVERAGE_PROFILE_PIN_CHANGED");
    if (status == BC_OK)
        status = source_context(cfg, store, schemas, &request, project, &source, body, &context, e);
    char ids[7][37] = {{0}}, now[32] = {0}, binary[65] = {0};
    for (size_t i = 0; status == BC_OK && i < 7; i++)
        status = bc_api_new_id(ids[i], e);
    if (status == BC_OK && !bc_api_timestamp(now))
        status = failure(e, BC_INTERNAL_ERROR, "AVERAGE_TIMESTAMP");
    if (status == BC_OK)
        status = self_hash(&request, binary, e);
    BcAverageReplacementMetadata metadata = {ids[0], ids[1], ids[2], ids[3], ids[4], ids[5], ids[6], now, store->subject, binary};
    /* This state records only cancellation from the native invocation. A
     * preceding CAS/schema/permission error must never become success merely
     * because the request still has time left. */
    Author deadline = {.status = BC_OK, .error = e, .request = &request};
    BcAverageReplacementLimits limits = bc_average_replacement_limits();
    limits.cancelled = expired;
    limits.cancellation_context = &deadline;
    BcString model_json = {0};
    if (status == BC_OK)
        status = bc_average_replacement_prepare(store->allocator, schemas, yyjson_doc_get_root(context.doc),
            &metadata, &limits, NULL, &proposal, &model_json, e);
    if (deadline.status != BC_OK) {
        uint64_t remaining = 0;
        status = bc_api_deadline_remaining(&request, &remaining, e);
    }
    BcArtifact file = {0};
    if (status == BC_OK)
        status = bc_artifact_put(cfg->artifacts, model_json.data, model_json.len, &file, e);
    yyjson_val *value = yyjson_doc_get_root(proposal.doc), *document = f(value, "source_document");
    if (status == BC_OK && (strcmp(file.sha256, s(document, "sha256")) || file.byte_length != model_json.len))
        status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_MODEL_ARTIFACT_MISMATCH");
    PGresult *rows = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)file.byte_length);
    if (status == BC_OK)
        status = bc_api_db_query(store,
            "INSERT INTO carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,"
            "parent_namespace,parent_kind,parent_id,redistribution) VALUES($1::uuid,$2::uuid,$3::uuid,"
            "$4,$5::bigint,$6,'base','Project',$7::uuid,'reference_only') RETURNING 1", 7,
            (const char *[]){store->workspace, project, s(document, "artifact_id"), file.sha256, length,
                "application/vnd.building-carbon.average-replacement-model+json", s(project_value, "id")}, &rows, e);
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(store,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING 1", 5,
            (const char *[]){store->workspace, project, s(document, "artifact_id"), store->issuer, store->subject}, &rows, e);
    PQclear(rows);
    if (status == BC_OK)
        status = bc_domain_graph_publish(&source.graph, NULL, e);
    if (status == BC_OK)
        status = evidence_publish(store, project, f(value, "source_evidence"), e);
    if (status == BC_OK)
        status = bc_average_replacement_proposal_publish(store, schemas, cfg->artifacts, project, value, e);
    yyjson_val *anchor = yyjson_doc_get_root(source.anchor.doc);
    BcRecordRef owner = {"base", "AverageReplacementSourceAnchor", s(anchor, "id"), s(anchor, "content_hash"), "record"};
    if (status == BC_OK)
        status = link_graph(store, project, &source.graph, &owner, &request, e);
    if (status == BC_OK)
        status = audit(store, project, "average_replacement_prepared", value, f(body, "reason"), e);
    if (status == BC_OK)
        status = response(schemas, "PreparedCandidate", &proposal, 201, out, e);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(store, "prepareAverageReplacement", project, req->idempotency_key,
            request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    bc_string_free(&model_json);
    bc_json_free(&proposal);
    bc_json_free(&context);
    bc_json_free(&current);
    source_free(&source);
    return status;
}
static BcStatus read_record(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                             const BcApiRequest *req, const char *id, bool binding, BcApiResponse *out, BcError *e) {
    BcStatus status = arguments(cfg, store, schemas, req, id, out, e);
    BcJson found = {0}, actual = {0};
    char project[37] = {0};
    const char *kind = binding ? "AverageReplacementBinding" : "AverageReplacementCandidate";
    if (status == BC_OK)
        status = bc_api_record_lookup(store, "base", kind, id, &found, project, e);
    yyjson_val *value = yyjson_doc_get_root(found.doc);
    BcRecordRef ref = {"base", kind, s(value, "id"), s(value, "content_hash"), "record"};
    if (status == BC_OK)
        status = bc_api_scenario_record_access(store, project, &ref, e);
    if (status == BC_OK)
        status = binding ? bc_average_replacement_binding_read(store, schemas, cfg->artifacts, project, &ref, false, &actual, e)
                         : bc_average_replacement_proposal_read(store, schemas, cfg->artifacts, project, &ref, false, &actual, e);
    if (status == BC_OK)
        status = response(schemas, binding ? "Binding" : "PreparedCandidate", &actual, 200, out, e);
    bc_json_free(&actual);
    bc_json_free(&found);
    return status;
}
BcStatus bc_api_average_replacement_proposal_get(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                                 const BcApiRequest *req, const char *id, BcApiResponse *out, BcError *e) {
    return read_record(cfg, store, schemas, req, id, false, out, e);
}
BcStatus bc_api_average_replacement_binding_get(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                                const BcApiRequest *req, const char *id, BcApiResponse *out, BcError *e) {
    return read_record(cfg, store, schemas, req, id, true, out, e);
}
BcStatus bc_api_average_replacement_bind(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                         const BcApiRequest *req, const char *project, yyjson_val *body,
                                         BcApiResponse *out, BcError *e) {
    BcStatus status = arguments(cfg, store, schemas, req, project, out, e);
    BcApiRequest request = {0};
    if (status == BC_OK)
        status = bc_api_request_bound_deadline(req, &request, e);
    if (status == BC_OK)
        status = bc_store_require_role(store, BC_ROLE_EDITOR, e);
    if (status == BC_OK)
        status = bc_store_require_role(store, BC_ROLE_REVIEWER, e);
    if (status == BC_OK && strlen(store->subject) > 200)
        status = failure(e, BC_INVALID_INPUT, "AVERAGE_AUTHOR_LIMIT");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_rt", "BindRequest", body, e);
    bool repeated = false;
    char request_hash[65] = {0};
    if (status == BC_OK)
        status = bc_api_replay(store, &request, "bindAverageReplacement", project, body, request_hash, &repeated, out, e);
    if (status == BC_OK && repeated)
        return replay(cfg, store, schemas, project, true, out, e);
    BcJson current = {0}, proposal = {0}, binding = {0};
    Source source = {0};
    if (status == BC_OK)
        status = bc_api_project_guard(store, &request, project, true, &current, e);
    yyjson_val *wanted = f(body, "proposal_revision");
    BcRecordRef proposal_ref = {"base", "AverageReplacementCandidate", s(wanted, "id"), s(wanted, "content_hash"), "record"};
    if (status == BC_OK)
        status = bc_average_replacement_proposal_read(store, schemas, cfg->artifacts, project, &proposal_ref, false, &proposal, e);
    yyjson_val *value = yyjson_doc_get_root(proposal.doc), *context = f(f(value, "model"), "source_context"),
               *selection = f(body, "selection");
    yyjson_mut_doc *ref_doc = yyjson_mut_doc_new(NULL);
    Author a = {.doc = ref_doc, .status = status, .error = e, .request = &request};
    yyjson_mut_val *factor_ref = ref_doc ? pin(&a, f(context, "original_impact")) : NULL;
    if (a.status == BC_OK && !factor_ref)
        a.status = failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (ref_doc)
        yyjson_mut_doc_set_root(ref_doc, factor_ref);
    BcJson factor_pin = {0};
    if (a.status == BC_OK)
        a.status = freeze(ref_doc, &factor_pin, e);
    if (a.status == BC_OK)
        a.status = load_source(cfg, store, schemas, &request, project, yyjson_doc_get_root(current.doc),
            f(selection, "material_use_revision"), yyjson_doc_get_root(factor_pin.doc), &source, e);
    yyjson_mut_doc_free(ref_doc);
    a.doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = a.doc ? yyjson_mut_obj(a.doc) : NULL,
                   *accepted = a.doc ? yyjson_mut_obj(a.doc) : NULL,
                   *heads = a.doc ? yyjson_mut_arr(a.doc) : NULL,
                   *files = a.doc ? yyjson_mut_arr(a.doc) : NULL,
                   *reviews = a.doc ? yyjson_mut_arr(a.doc) : NULL;
    if (a.status == BC_OK && (!root || !accepted || !heads || !files || !reviews))
        a.status = failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (a.doc)
        yyjson_mut_doc_set_root(a.doc, root);
    char id[37] = {0}, now[32] = {0};
    if (a.status == BC_OK)
        a.status = bc_api_new_id(id, e);
    if (a.status == BC_OK && !bc_api_timestamp(now))
        a.status = failure(e, BC_INTERNAL_ERROR, "AVERAGE_TIMESTAMP");
    text(&a, root, "id", id);
    text(&a, root, "workspace_id", store->workspace);
    text(&a, root, "project_id", project);
    text(&a, root, "created_at", now);
    text(&a, root, "created_by", store->subject);
    copy(&a, root, "proposal", value);
    copy(&a, root, "selection", selection);
    put(&a, root, "accepted_records", accepted);
    put(&a, root, "review_decisions", reviews);
    put(&a, root, "current_heads", heads);
    put(&a, root, "source_artifacts", files);
    put(&a, root, "normative", a.doc ? yyjson_mut_false(a.doc) : NULL);
    const char *fields[] = {"product_revision", "mapping_decision", "derived_impact", "engineering_declaration", "source_evidence"};
    const char *kinds[] = {"ProductRevision", "MappingDecision", "ImpactObservation", "DeclarationRevision", "Evidence"};
    const char *refs[] = {"product_revision", "mapping_revision", "impact_revision", "declaration_revision", "evidence_revision"};
    const BcDomainEntry *adopted[5] = {0};
    for (size_t i = 0; alive(&a) && i < 5; i++) {
        yyjson_val *ref = f(selection, refs[i]);
        adopted[i] = bc_domain_graph_find(&source.graph, "base", kinds[i], s(ref, "id"));
        if (!adopted[i] || strcmp(adopted[i]->hash, s(ref, "content_hash")))
            a.status = failure(e, BC_CONFLICT, "AVERAGE_SELECTED_SOURCE_CHANGED");
        else
            copy(&a, accepted, fields[i], adopted[i]->value);
    }
    yyjson_val *closure = yyjson_doc_get_root(source.closure.doc), *review;
    yyjson_arr_iter it = yyjson_arr_iter_with(f(closure, "review_decisions"));
    while (alive(&a) && (review = yyjson_arr_iter_next(&it))) {
        append(&a, reviews, yyjson_val_mut_copy(a.doc, review));
        head(&a, store, project, heads, "ReviewDecision", review);
    }
    /* Capture the current receipts of the adopted observations even when the
     * nonnumeric initial stage selected only original A1-A3 production. */
    const char *types[] = {"impact_observation", "mapping_decision", "evidence_anchor"};
    size_t adopted_indices[] = {2, 1, 4};
    for (size_t i = 0; alive(&a) && i < 3; i++) {
        const char *subject_id = s(adopted[adopted_indices[i]]->value, "id");
        yyjson_val *found = NULL;
        for (size_t j = 0; alive(&a) && j < source.graph.count; j++) {
            const BcDomainEntry *entry = source.graph.entries + j;
            if (!strcmp(entry->namespace_name, "base") && !strcmp(entry->kind, "ReviewDecision") &&
                !strcmp(s(entry->value, "subject_type"), types[i]) && !strcmp(s(entry->value, "subject_id"), subject_id)) {
                if (found)
                    a.status = failure(e, BC_CONFLICT, "AVERAGE_REVIEW_AMBIGUOUS");
                found = entry->value;
            }
        }
        if (a.status == BC_OK && !found)
            a.status = failure(e, BC_INVALID_INPUT, "AVERAGE_REVIEW_REQUIRED");
        bool duplicate = false;
        size_t index, count;
        yyjson_mut_val *item;
        yyjson_mut_arr_foreach(reviews, index, count, item)
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(item, "id"), s(found, "id")))
                duplicate = true;
        if (a.status == BC_OK && !duplicate)
            append(&a, reviews, yyjson_val_mut_copy(a.doc, found));
        if (a.status == BC_OK)
            head(&a, store, project, heads, "ReviewDecision", found);
    }
    head(&a, store, project, heads, "Project", yyjson_doc_get_root(current.doc));
    if (a.status == BC_OK)
        head(&a, store, project, heads, "MappingDecision", adopted[1]->value);
    resource_heads(&a, store, schemas, project, &source.graph, NULL, heads);
    artifacts(&a, cfg, store, project, files, f(closure, "source_artifacts"), "content_hash");
    artifacts(&a, cfg, store, project, files, f(context, "source_artifacts"), "sha256");
    artifact(&a, cfg, store, project, files, s(f(value, "source_document"), "artifact_id"), s(f(value, "source_document"), "sha256"));
    char hash[65];
    if (a.status == BC_OK)
        a.status = bc_api_seal(a.doc, hash, e);
    if (a.status == BC_OK)
        a.status = freeze(a.doc, &binding, e);
    if (a.status == BC_OK)
        a.status = bc_domain_graph_publish(&source.graph, NULL, e);
    if (a.status == BC_OK)
        a.status = bc_average_replacement_binding_publish(store, schemas, cfg->artifacts, project,
            yyjson_doc_get_root(binding.doc), closure, e);
    BcRecordRef owner = {"base", "AverageReplacementBinding", id, hash, "record"};
    if (a.status == BC_OK)
        a.status = link_graph(store, project, &source.graph, &owner, &request, e);
    if (a.status == BC_OK)
        a.status = audit(store, project, "average_replacement_bound", yyjson_doc_get_root(binding.doc), f(body, "reason"), e);
    if (a.status == BC_OK)
        a.status = response(schemas, "Binding", &binding, 201, out, e);
    if (a.status == BC_OK)
        a.status = bc_store_idempotency_finish(store, "bindAverageReplacement", project, req->idempotency_key,
            request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    yyjson_mut_doc_free(a.doc);
    bc_json_free(&factor_pin);
    bc_json_free(&binding);
    bc_json_free(&proposal);
    bc_json_free(&current);
    source_free(&source);
    return a.status;
}
BcStatus bc_api_average_replacement_attributions_get(const BcApiConfig *cfg, BcStore *store, BcSchemaRegistry *schemas,
                                                     const BcApiRequest *req, const char *id, BcApiResponse *out, BcError *e) {
    BcStatus status = arguments(cfg, store, schemas, req, id, out, e);
    char project[37] = {0};
    if (status == BC_OK)
        status = bc_calculation_snapshot_access(store, id, project, e);
    if (status == BC_OK)
        status = bc_average_replacement_sources_snapshot_guard(store, schemas, cfg->artifacts, id, e);
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(store,
            "SELECT namespace,index_hash,result_hash FROM carbon.calculation_snapshots WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid LIMIT 2", 3,
            (const char *[]){store->workspace, project, id}, &rows, e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = failure(e, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    char result_hash[65] = {0};
    bool extended = status == BC_OK && !strcmp(PQgetvalue(rows, 0, 0), "whole_life_inputs_0_3");
    if (status == BC_OK && !extended && strcmp(PQgetvalue(rows, 0, 0), "base"))
        status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_SNAPSHOT_NAMESPACE");
    if (status == BC_OK)
        (void)snprintf(result_hash, sizeof(result_hash), "%s", PQgetvalue(rows, 0, 2));
    BcRecordRef index = {extended ? "whole_life" : "base", extended ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex",
                         id, status == BC_OK ? PQgetvalue(rows, 0, 1) : "", "record"};
    BcJson capture = {0}, view = {0};
    bool found = false;
    if (status == BC_OK)
        status = bc_average_replacement_capture_read(store, schemas, cfg->artifacts, project, &index, &capture, &found, e);
    PQclear(rows);
    Author a = {.doc = yyjson_mut_doc_new(NULL), .status = status, .error = e, .request = req};
    yyjson_mut_val *root = a.doc ? yyjson_mut_obj(a.doc) : NULL;
    if (a.status == BC_OK && !root)
        a.status = failure(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (a.doc)
        yyjson_mut_doc_set_root(a.doc, root);
    text(&a, root, "workspace_id", store->workspace);
    text(&a, root, "project_id", project);
    text(&a, root, "snapshot_id", id);
    text(&a, root, "result_hash", result_hash);
    yyjson_val *captured = yyjson_doc_get_root(capture.doc);
    if (a.status == BC_OK && found && (strcmp(s(captured, "snapshot_id"), id) || strcmp(s(captured, "result_hash"), result_hash)))
        a.status = failure(e, BC_STORAGE_FAILURE, "AVERAGE_SNAPSHOT_PIN");
    put(&a, root, "capture", found ? pin(&a, captured) : (a.doc ? yyjson_mut_null(a.doc) : NULL));
    if (found)
        copy(&a, root, "attributions", f(captured, "attributions"));
    else
        put(&a, root, "attributions", a.doc ? yyjson_mut_arr(a.doc) : NULL);
    if (a.status == BC_OK)
        a.status = freeze(a.doc, &view, e);
    if (a.status == BC_OK)
        a.status = bc_api_json_response_for(schemas, "average_rt", "PeriodAttributionView", &view, 200, out, e);
    if (a.status == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", found ? s(captured, "content_hash") : result_hash);
    }
    bc_json_free(&capture);
    bc_json_free(&view);
    yyjson_mut_doc_free(a.doc);
    return a.status;
}
