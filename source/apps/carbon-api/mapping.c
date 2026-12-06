#define _POSIX_C_SOURCE 200809L
#include "bc/jobs.h"
#include "bc/mapping.h"
#include "mapping_context.h"
#include "epd_source_sets.h"
#include "scenario_store.h"
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Private worker input bytes live in the immutable artifact store. PostgreSQL
 * stores a small sealed descriptor and exact typed dependency edges only. */
#define MAPPING_INPUT_MAX (256u * 1024u * 1024u)
#define MAPPING_OUTPUT_MAX (64u * 1024u * 1024u)
#define MAPPING_DESCRIPTOR_MAX (8u * 1024u * 1024u)
#define MAPPING_STORED_INPUT_MAX (64u * 1024u * 1024u)
static yyjson_val *get(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(get(v, key)); return s ? s : "";
}
static BcStatus failure(BcError *e, BcStatus status, const char *code) { return bc_api_error(e, status, code); }
static BcStatus verify_artifacts(BcStore *, BcArtifactStore *, const char *, yyjson_val *, bool, BcError *);
static BcStatus current_reviews(BcStore *, const char *, yyjson_val *, BcError *);
static BcStatus mapping_source_identity(void *, const char *, const char *, const char *, char[37], BcError *);
static bool reviewable(const char *kind) {
    return !strcmp(kind, "Evidence") || !strcmp(kind, "QuantityObservation") ||
           !strcmp(kind, "ImpactObservation") || !strcmp(kind, "MappingDecision") ||
           !strcmp(kind, "MethodologyProfileRevision");
}
static BcStatus freeze(BcAllocator *a, yyjson_mut_doc *doc, yyjson_mut_val *root,
                        size_t maximum, BcJson *out, BcError *e) {
    *out = (BcJson){0}; yyjson_mut_doc_set_root(doc, root);
    size_t n = 0; char *encoded = doc && root ? yyjson_mut_write(doc, 0, &n) : NULL;
    if (!encoded) return failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    BcJsonLimits limits = bc_json_limits(); limits.max_bytes = maximum; limits.max_nodes = 16000000;
    limits.max_string_bytes = 16u * 1024u * 1024u;
    BcStatus status = bc_json_parse(a, encoded, n, &limits, out, e); free(encoded); return status;
}
static BcStatus bytes(yyjson_val *v, BcString *out, BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc && v ? yyjson_val_mut_copy(doc, v) : NULL;
    if (!root) { yyjson_mut_doc_free(doc); return failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY"); }
    yyjson_mut_doc_set_root(doc, root); BcStatus status = bc_api_serialize(doc, out, e);
    yyjson_mut_doc_free(doc); return status;
}
static bool copy(yyjson_mut_doc *doc, yyjson_mut_val *root, const char *key, yyjson_val *value) {
    return value && yyjson_mut_obj_add_val(doc, root, key, yyjson_val_mut_copy(doc, value));
}
static BcStatus record_put(BcStore *s, const char *project, const char *kind, yyjson_val *v,
                            BcRecordRef *out, char digest[65], BcError *e) {
    const char *hash_kind = !strcmp(kind, "MappingPreview") ? "preview" : "record";
    BcStatus status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, hash_kind, digest, e);
    BcString encoded = {0}; if (status == BC_OK) status = bytes(v, &encoded, e);
    if (status == BC_OK) {
        *out = (BcRecordRef){"base", kind, text(v, "id"), digest, hash_kind};
        status = bc_store_record_put(s, project, out, (BcStringView){encoded.data, encoded.len}, e);
    }
    bc_string_free(&encoded); return status;
}
static BcStatus editor_reviewer(BcStore *s, BcError *e) {
    const char *p[] = {s->workspace, s->issuer, s->subject}; PGresult *r = NULL;
    BcStatus status = bc_api_db_query(s,
        "SELECT 1 FROM carbon.memberships WHERE workspace_id=$1::uuid AND actor_iss=$2 "
        "AND actor_sub=$3 AND active AND roles @> ARRAY['editor','reviewer']::text[] FOR SHARE",
        3, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1) status = failure(e, BC_INVALID_INPUT, "MAPPING_EDITOR_REVIEWER_REQUIRED");
    PQclear(r); return status;
}
static bool hash_text(const char *v) {
    if (strlen(v) != 64) return false;
    for (size_t i = 0; i < 64; i++) if (!((v[i] >= '0' && v[i] <= '9') || (v[i] >= 'a' && v[i] <= 'f'))) return false;
    return true;
}
static bool unsigned_number(yyjson_val *v, uint64_t *out) {
    BcStringView raw = bc_json_number(v); uint64_t result = 0;
    if (!raw.len || raw.len > 20) return false;
    for (size_t i = 0; i < raw.len; i++) {
        if (raw.data[i] < '0' || raw.data[i] > '9') return false;
        unsigned digit = (unsigned)(raw.data[i] - '0');
        if (result > (UINT64_MAX - digit) / 10) return false;
        result = result * 10 + digit;
    }
    *out = result; return true;
}
static BcStatus artifact_descriptor(yyjson_val *v, BcArtifact *out, BcError *e) {
    uint64_t length = 0;
    if (!yyjson_is_obj(v) || yyjson_obj_size(v) != 2 || !hash_text(text(v, "sha256")) ||
        !unsigned_number(get(v, "byte_length"), &length) || !length || length > MAPPING_INPUT_MAX)
        return failure(e, BC_INVALID_INPUT, "MAPPING_ARTIFACT_DESCRIPTOR");
    *out = (BcArtifact){.byte_length = length}; memcpy(out->sha256, text(v, "sha256"), 65); return BC_OK;
}
static yyjson_mut_val *artifact_value(yyjson_mut_doc *doc, const BcArtifact *artifact) {
    yyjson_mut_val *v = yyjson_mut_obj(doc);
    if (!v || !bc_api_put_string(doc, v, "sha256", artifact->sha256) ||
        !yyjson_mut_obj_add_uint(doc, v, "byte_length", artifact->byte_length)) return NULL;
    return v;
}
static BcStatus link_all(BcDomainGraph *graph, const BcRecordRef *source, BcError *e) {
    BcStatus status = bc_domain_graph_publish(graph, NULL, e);
    for (size_t i = 0; status == BC_OK && i < graph->count; i++) {
        const BcDomainEntry *entry = &graph->entries[i];
        if (strcmp(entry->namespace_name, "base")) continue;
        BcRecordRef target = {"base", entry->kind, text(entry->value, "id"), entry->hash, "record"};
        if (!strcmp(source->kind, target.kind) && !strcmp(source->id, target.id)) continue;
        status = bc_store_link(graph->store, graph->project_id, source, "input_dependency", &target, e);
    }
    return status;
}
BcStatus bc_api_mapping_job_access(BcStore *s, const char *project, const char *job, BcError *e) {
    BcJson descriptor = {0}; char actual_project[37], hash[65];
    BcStatus status = bc_api_record_lookup(s, "base", "MappingJobInput", job, &descriptor, actual_project, e);
    yyjson_val *root = yyjson_doc_get_root(descriptor.doc);
    if (status == BC_OK && strcmp(project, actual_project)) status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_SCOPE");
    if (status == BC_OK) status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, root, "record", hash, e);
    if (status == BC_OK && strcmp(hash, text(root, "content_hash"))) status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_DESCRIPTOR_HASH");
    BcRecordRef ref = {"base", "MappingJobInput", job, hash, "record"};
    if (status == BC_OK) status = bc_api_scenario_record_access(s, project, &ref, e);
    if (status == BC_OK && get(root, "source_artifacts")) status = bc_api_artifact_refs_access(s, project, get(root, "source_artifacts"), e);
    bc_json_free(&descriptor); return status;
}
static BcStatus replay_access(BcStore *s, const char *project, bool commit, BcApiResponse *out, BcError *e) {
    BcJson result = {0};
    BcStatus status = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &result, e);
    yyjson_val *v = yyjson_doc_get_root(result.doc);
    if (status == BC_OK && commit) status = editor_reviewer(s, e);
    if (status == BC_OK) status = bc_api_mapping_job_access(s, project, text(v, "job_id"), e);
    if (status == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location), "%s", text(v, "job_url"));
    }
    bc_json_free(&result); return status;
}
/* Only active review heads enter a new preparation. Exact older review records
 * may remain reachable through historical mapping/scenario dependency edges. */
static bool active_review(PGresult *heads, const BcDomainEntry *entry) {
    int left = 0, right = PQntuples(heads);
    const char *id = text(entry->value, "id");
    while (left < right) {
        int middle = left + (right - left) / 2, order = strcmp(PQgetvalue(heads, middle, 0), id);
        if (order < 0) left = middle + 1; else right = middle;
    }
    return left < PQntuples(heads) && !strcmp(PQgetvalue(heads, left, 0), id) && !strcmp(PQgetvalue(heads, left, 1), entry->hash);
}
static yyjson_mut_val *source_artifacts(yyjson_mut_doc *doc, BcDomainGraph *graph,
                                         yyjson_val *selected, yyjson_val *request, BcStatus *status, BcError *e) {
    yyjson_mut_val *result = yyjson_mut_arr(doc);
    if (!result) return NULL;
    const BcDomainEntry *dataset = get(request, "identity") ? bc_domain_graph_find(graph, "base", "DatasetManifest", text(request, "source_revision_id")) : NULL;
    yyjson_val *arrays[] = {selected, dataset ? get(dataset->value, "artifacts") : NULL};
    for (size_t a = 0; a < 2; a++) for (size_t i = 0; i < yyjson_arr_size(arrays[a]); i++) {
        yyjson_val *value = yyjson_arr_get(arrays[a], i); bool exists = false;
        for (size_t j = 0; j < yyjson_mut_arr_size(result); j++) {
            yyjson_mut_val *old = yyjson_mut_arr_get(result, j);
            if (strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, "artifact_id")), text(value, "artifact_id"))) continue;
            const char *fields[] = {"content_hash", "media_type", "redistribution"};
            for (size_t k = 0; k < 3; k++)
                if (strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, fields[k])), text(value, fields[k]))) {
                    *status = failure(e, BC_INVALID_INPUT, "LIBRARY_SOURCE_ARTIFACT_CONFLICT"); return NULL;
                }
            exists = true;
        }
        if (exists) continue;
        if (yyjson_mut_arr_size(result) >= 20000) {
            *status = failure(e, BC_RESOURCE_LIMIT, "LIBRARY_SOURCE_ARTIFACT_LIMIT"); return NULL;
        }
        yyjson_mut_val *item = yyjson_mut_obj(doc);
        const char *fields[] = {"artifact_id", "content_hash", "media_type", "redistribution"};
        for (size_t k = 0; k < 4; k++) if (!copy(doc, item, fields[k], get(value, fields[k]))) return NULL;
        if (!yyjson_mut_arr_append(result, item)) return NULL;
    }
    return result;
}
static BcStatus review_subjects(BcAllocator *a, yyjson_val *records, yyjson_val *dependencies,
                                 yyjson_val *profile, BcJson *out, BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL); yyjson_mut_val *array = doc ? yyjson_mut_arr(doc) : NULL;
    bool ok = array != NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(records); yyjson_val *row;
    for (size_t phase = 0; phase < 2 && ok; phase++) {
        if (phase) it = yyjson_arr_iter_with(dependencies);
        while (ok && (row = yyjson_arr_iter_next(&it))) {
            const char *kind = text(row, "definition");
            if (!reviewable(kind)) continue;
            yyjson_val *value = phase ? row : get(row, "record");
            yyjson_mut_val *subject = yyjson_mut_obj(doc);
            ok = subject && bc_api_put_string(doc, subject, "definition", kind) &&
                 copy(doc, subject, "subject_id", get(value, "id")) && yyjson_mut_arr_append(array, subject);
        }
    }
    if (profile) {
        yyjson_mut_val *subject = doc ? yyjson_mut_obj(doc) : NULL;
        ok = ok && subject && bc_api_put_string(doc, subject, "definition", "MethodologyProfileRevision") &&
             copy(doc, subject, "subject_id", get(profile, "id")) && yyjson_mut_arr_append(array, subject);
    }
    BcStatus status = ok ? freeze(a, doc, array, MAPPING_INPUT_MAX, out, e) : failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    yyjson_mut_doc_free(doc); return status;
}
static BcStatus read_review_heads(BcStore *s, const char *project, yyjson_val *subjects, BcJson *out, BcError *e) {
    BcString encoded = {0}; BcStatus status = bytes(subjects, &encoded, e);
    const char *p[] = {s->workspace, project, encoded.data}; PGresult *r = NULL;
    if (status == BC_OK) status = bc_api_db_query(s,
        "WITH expected AS MATERIALIZED(SELECT DISTINCT * FROM jsonb_to_recordset($3::jsonb) "
        "AS x(definition text,subject_id uuid)) SELECT x.definition,x.subject_id::text,h.record_kind,"
        "h.record_id::text,h.content_hash FROM expected x LEFT JOIN LATERAL(SELECT record_kind,record_id,"
        "content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "namespace='base' AND slot_kind='review.'||x.definition AND slot_id=x.subject_id FOR SHARE) h "
        "ON true ORDER BY x.definition,x.subject_id", 3, p, &r, e);
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *array = doc ? yyjson_mut_arr(doc) : NULL;
    if (status == BC_OK && !array) status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    for (int i = 0; status == BC_OK && i < PQntuples(r); i++) {
        bool found = !PQgetisnull(r, i, 3);
        if (found && strcmp(PQgetvalue(r, i, 2), "ReviewDecision")) {
            status = failure(e, BC_INVALID_INPUT, "MAPPING_REVIEW_HEAD_KIND"); break;
        }
        yyjson_mut_val *row = yyjson_mut_obj(doc), *pin = found ? yyjson_mut_obj(doc) : yyjson_mut_null(doc);
        bool ok = row && pin && bc_api_put_string(doc, row, "definition", PQgetvalue(r, i, 0)) &&
                  bc_api_put_string(doc, row, "subject_id", PQgetvalue(r, i, 1));
        if (found) ok = ok && bc_api_put_string(doc, pin, "id", PQgetvalue(r, i, 3)) && bc_api_put_string(doc, pin, "content_hash", PQgetvalue(r, i, 4));
        if (!ok || !yyjson_mut_obj_add_val(doc, row, "review_revision", pin) || !yyjson_mut_arr_append(array, row))
            status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    }
    if (status == BC_OK) status = freeze(s->allocator, doc, array, MAPPING_INPUT_MAX, out, e);
    PQclear(r); bc_string_free(&encoded); yyjson_mut_doc_free(doc); return status;
}
/* New intent source pins are separate from the unchanged Scenario basis.
 * The Project lock serializes resource-head writers. Old queued private recipes
 * without this optional witness retain their original admission/replay path. */
static BcStatus intent_context(BcStore *s, BcDomainGraph *graph, yyjson_val *project,
                               yyjson_val *request, yyjson_val *captured, BcJson *out, BcError *e) {
    const char *p[] = {s->workspace, text(project, "project_id")}; PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(s,
        "SELECT record_kind,record_id::text,content_hash FROM carbon.heads WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' "
        "AND slot_kind='resource.manual_catalog' AND slot_id=$2::uuid FOR SHARE", 2, p, &rows, e);
    if (status == BC_OK && (PQntuples(rows) > 1 ||
        (PQntuples(rows) == 1 && strcmp(PQgetvalue(rows, 0, 0), "RevisionedResource"))))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_INTENT_SOURCE_PIN");
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *project_pin = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_mut_val *refs = doc ? yyjson_mut_arr(doc) : NULL, *identity = doc ? yyjson_mut_null(doc) : NULL;
    bool ok = root && project_pin && refs && identity && copy(doc, project_pin, "id", get(project, "id")) &&
        copy(doc, project_pin, "content_hash", get(project, "content_hash"));
    if (status == BC_OK && PQntuples(rows) == 1) {
        yyjson_mut_val *ref = yyjson_mut_obj(doc), *pin = yyjson_mut_obj(doc);
        ok = ok && ref && pin && bc_api_put_string(doc, ref, "resource_type", "manual_catalog") &&
            bc_api_put_string(doc, pin, "id", PQgetvalue(rows, 0, 1)) &&
            bc_api_put_string(doc, pin, "content_hash", PQgetvalue(rows, 0, 2)) &&
            yyjson_mut_obj_add_val(doc, ref, "revision", pin) && yyjson_mut_arr_append(refs, ref);
    }
    if (get(request, "identity") && status == BC_OK && ok) {
        const BcDomainEntry *resource = graph ? bc_domain_graph_find(graph, "base", "RevisionedResource", text(request, "source_revision_id")) : NULL;
        const BcDomainEntry *dataset = graph ? bc_domain_graph_find(graph, "base", "DatasetManifest", text(request, "source_revision_id")) : NULL;
        yyjson_val *prior = get(captured, "identity_source");
        if (graph && ((resource != NULL) == (dataset != NULL))) status = failure(e, BC_INVALID_INPUT, "MAPPING_INTENT_SOURCE_PIN");
        else if (graph) {
            const BcDomainEntry *entry = resource ? resource : dataset;
            identity = yyjson_mut_obj(doc);
            ok = identity && bc_api_put_string(doc, identity, "definition", entry->kind) &&
                copy(doc, identity, "id", get(entry->value, "id")) && bc_api_put_string(doc, identity, "content_hash", entry->hash);
        } else if (!yyjson_is_obj(prior) || yyjson_obj_size(prior) != 3 ||
            strcmp(text(prior, "id"), text(request, "source_revision_id")) ||
            (strcmp(text(prior, "definition"), "RevisionedResource") && strcmp(text(prior, "definition"), "DatasetManifest")) ||
            !hash_text(text(prior, "content_hash"))) status = failure(e, BC_INVALID_INPUT, "MAPPING_INTENT_SOURCE_PIN");
        else identity = yyjson_val_mut_copy(doc, prior);
    }
    ok = ok && yyjson_mut_obj_add_val(doc, root, "project_revision", project_pin) &&
        yyjson_mut_obj_add_val(doc, root, "resource_revision_refs", refs) &&
        copy(doc, root, "dataset_revision_refs", get(project, "active_dataset_revision_refs")) &&
        yyjson_mut_obj_add_val(doc, root, "identity_source", identity);
    if (status == BC_OK) status = ok ? freeze(s->allocator, doc, root, MAPPING_INPUT_MAX, out, e) : failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    yyjson_mut_doc_free(doc); PQclear(rows); return status;
}
static BcStatus build_input(const BcApiConfig *config,BcStore *s,BcSchemaRegistry *schemas,BcDomainGraph *graph, const BcStoredScenarioSources *sources,
                             yyjson_val *request, yyjson_val *preview, yyjson_val *command,
                             const char *job, const char *preview_id, const char *created,
                             const char *expires, BcJson *out, BcError *e) {
    const char *p[] = {s->workspace, graph->project_id}; PGresult *heads = NULL;
    BcStatus status = bc_api_db_query(s,
        "SELECT record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='base' AND slot_kind LIKE 'review.%' "
        "ORDER BY record_id FOR SHARE", 2, p, &heads, e);
    BcJson epd_facts={0},epd_capture={0}, artifacts={0}, closure={0}, subjects={0}, review_witnesses={0}, dependency_pins={0}, prospective={0};
    if(status==BC_OK)status=bc_api_epd_source_facts(config,s,schemas,graph->project_id,&sources->sources,&epd_facts,e);
    if(status==BC_OK)status=bc_api_epd_source_capture(config,s,schemas,graph->project_id,&sources->sources,yyjson_doc_get_root(epd_facts.doc),job,created,&epd_capture,e);
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *metadata = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_mut_val *dependencies = doc ? yyjson_mut_arr(doc) : NULL;
    yyjson_mut_val *review_heads = doc ? yyjson_mut_arr(doc) : NULL;
    yyjson_mut_val *scenario_pin = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_mut_val *artifact_rows = doc ? source_artifacts(doc, graph, sources->sources.source_artifacts, request, &status, e) : NULL;
    if (status == BC_OK && artifact_rows) status = freeze(s->allocator, doc, artifact_rows, MAPPING_INPUT_MAX, &artifacts, e);
    size_t allocation = 0, count = 0;
    if (status == BC_OK && !bc_size_multiply(graph->count, sizeof(BcScenarioRecord), &allocation))
        status = failure(e, BC_RESOURCE_LIMIT, "MAPPING_SOURCE_SIZE");
    BcScenarioRecord *selected = status == BC_OK ? bc_alloc(s->allocator, allocation ? allocation : 1) : NULL;
    if (status == BC_OK && !selected) status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    bool changed = yyjson_arr_size(get(sources->sources.scenario_revision, "changes")) ||
                   yyjson_is_obj(get(sources->sources.scenario_revision, "parent_revision"));
    bool ok = root && metadata && dependencies && review_heads && scenario_pin && artifact_rows;
    for (size_t i = 0; ok && status == BC_OK && i < graph->count; i++) {
        const BcDomainEntry *entry = &graph->entries[i];
        if (strcmp(entry->namespace_name, "base") ||
            (!strcmp(entry->kind, "ReviewDecision") && !active_review(heads, entry))) continue;
        selected[count++] = (BcScenarioRecord){entry->kind, entry->value};
    }
    if (status == BC_OK) status = intent_context(s, graph, sources->sources.project_revision, request, NULL, &prospective, e);
    BcMappingLimits limits = bc_mapping_limits();
    BcScenarioSources native = sources->sources;
    native.records = selected; native.record_count = count;
    BcScenarioRecord *projected = NULL;
    size_t projected_count = 0, selection_checks = 0;
    if (status == BC_OK) status = bc_api_mapping_intent_records(s->allocator, &native, request, yyjson_doc_get_root(prospective.doc), &limits,
        &projected, &projected_count, &selection_checks, e);
    if (status == BC_OK) {
        native.records = projected; native.record_count = projected_count;
        limits.max_reference_checks = selection_checks <= limits.max_reference_checks
            ? limits.max_reference_checks - selection_checks : 0;
    }
    for (size_t i = 0; ok && status == BC_OK && changed && i < projected_count; i++) {
        const BcScenarioRecord *row = &projected[i];
        const BcDomainEntry *entry = bc_domain_graph_find(graph, "base", row->definition,
            text(row->value, "id"));
        if (!entry) { status = failure(e, BC_INVALID_INPUT, "MAPPING_SELECTED_SOURCE_MISSING"); break; }
        if (!strcmp(entry->kind, "ScenarioRevision") &&
            !strcmp(text(entry->value, "id"), text(sources->sources.scenario_revision, "id"))) continue;
        yyjson_mut_val *pin = yyjson_mut_obj(doc);
        ok = pin && bc_api_put_string(doc, pin, "definition", entry->kind) &&
             copy(doc, pin, "id", get(entry->value, "id")) && bc_api_put_string(doc, pin, "content_hash", entry->hash) &&
             yyjson_mut_arr_append(dependencies, pin);
        if (!strcmp(entry->kind, "ReviewDecision")) {
            yyjson_mut_val *review = yyjson_mut_obj(doc);
            ok = ok && review && copy(doc, review, "id", get(entry->value, "id")) &&
                 copy(doc, review, "subject_id", get(entry->value, "subject_id")) &&
                 copy(doc, review, "subject_type", get(entry->value, "subject_type")) &&
                 bc_api_put_string(doc, review, "content_hash", entry->hash) && yyjson_mut_arr_append(review_heads, review);
        }
    }
    native.source_artifacts = yyjson_doc_get_root(artifacts.doc);
    const char *identity_job = job;
    BcMappingMetadata publication = {preview_id, created, s->subject, expires, created,
                                     mapping_source_identity, &identity_job, yyjson_doc_get_root(epd_facts.doc)};
    if (status == BC_OK) status = ok ? bc_mapping_source_closure(s->allocator, schemas, &native, request,
        preview, &publication, &limits, &closure, e) : failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    if (status == BC_OK) status = freeze(s->allocator, doc, dependencies, MAPPING_INPUT_MAX, &dependency_pins, e);
    if (status == BC_OK) status = review_subjects(s->allocator, get(yyjson_doc_get_root(closure.doc), "records"),
        yyjson_doc_get_root(dependency_pins.doc), sources->sources.methodology_profile, &subjects, e);
    if (status == BC_OK) status = read_review_heads(s, graph->project_id, yyjson_doc_get_root(subjects.doc), &review_witnesses, e);
    ok = ok && bc_api_put_string(doc, root, "version", "mapping-job-input-v2") &&
        bc_api_put_string(doc, metadata, "job_id", job) && bc_api_put_string(doc, metadata, "preview_id", preview_id) &&
        bc_api_put_string(doc, metadata, "project_id", graph->project_id) && bc_api_put_string(doc, metadata, "created_at", created) &&
        bc_api_put_string(doc, metadata, "created_by", s->subject) && bc_api_put_string(doc, metadata, "expires_at", expires) &&
        bc_api_put_string(doc, metadata, "operation", command ? "mapping_commit" : "mapping_preview") &&
        yyjson_mut_obj_add_val(doc, root, "metadata", metadata) &&
        copy(doc, root, "project_revision", sources->sources.project_revision) &&
        copy(doc, root, "prospective_sources", yyjson_doc_get_root(prospective.doc)) &&
        copy(doc, root, "methodology_profile", sources->sources.methodology_profile) &&
        copy(doc, scenario_pin, "id", get(sources->sources.scenario_revision, "id")) &&
        copy(doc, scenario_pin, "content_hash", get(sources->sources.scenario_revision, "content_hash")) &&
        yyjson_mut_obj_add_val(doc, root, "scenario_revision", scenario_pin) &&
        yyjson_mut_obj_add_val(doc, root, "source_artifacts", artifact_rows) && copy(doc, root, "request", request) &&
        copy(doc, root, "records", get(yyjson_doc_get_root(closure.doc), "records")) &&
        copy(doc, root, "membership_witnesses", get(yyjson_doc_get_root(closure.doc), "membership_witnesses")) &&
        copy(doc, root, "review_head_witnesses", yyjson_doc_get_root(review_witnesses.doc)) &&
        yyjson_mut_obj_add_val(doc, root, "scenario_dependencies", dependencies) &&
        yyjson_mut_obj_add_val(doc, root, "scenario_review_heads", review_heads);
    if (sources->sources.active_model_revision)
        ok = ok && copy(doc, root, "active_model_revision", sources->sources.active_model_revision);
    ok=ok&&copy(doc,root,"epd_source_sets",yyjson_doc_get_root(epd_facts.doc))&&copy(doc,root,"epd_source_capture",yyjson_doc_get_root(epd_capture.doc));
    if (command) ok = ok && copy(doc, root, "preview", preview) && copy(doc, root, "command", command);
    if (status == BC_OK) status = ok ? freeze(s->allocator, doc, root, MAPPING_INPUT_MAX, out, e) : failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    bc_free(s->allocator, projected); bc_free(s->allocator, selected);
    yyjson_mut_doc_free(doc); PQclear(heads);bc_json_free(&epd_facts);bc_json_free(&epd_capture);
    bc_json_free(&artifacts); bc_json_free(&closure); bc_json_free(&subjects); bc_json_free(&review_witnesses);
    bc_json_free(&dependency_pins); bc_json_free(&prospective); return status;
}
static BcStatus input_artifact(BcStore *s, const char *project, const char *job, const char *role,
                                const BcArtifact *artifact, BcError *e) {
    char length[32]; (void)snprintf(length, sizeof(length), "%" PRIu64, artifact->byte_length);
    const char *p[] = {s->workspace, project, job, role, artifact->sha256, length}; PGresult *r = NULL;
    BcStatus status = bc_api_db_query(s,
        "INSERT INTO carbon.job_artifacts(workspace_id,project_id,job_id,role,sha256,byte_length) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5,$6::bigint) RETURNING sha256", 6, p, &r, e);
    PQclear(r); return status;
}
static BcStatus enqueue(const BcApiConfig *config, BcStore *s, BcSchemaRegistry *schemas,
                         const BcApiRequest *request, BcDomainGraph *graph, yyjson_val *input,
                         const char *operation, const char *target, const char *request_hash,
                         BcApiResponse *out, BcError *e) {
    yyjson_val *metadata = get(input, "metadata"); const char *job = text(metadata, "job_id");
    BcString encoded = {0}; BcArtifact artifact = {0}; BcJson descriptor = {0};
    BcStatus status = bytes(input, &encoded, e);
    if (status == BC_OK && encoded.len > MAPPING_STORED_INPUT_MAX) status = failure(e, BC_RESOURCE_LIMIT, "MAPPING_INPUT_LIMIT");
    if (status == BC_OK) status = bc_artifact_put(config->artifacts, encoded.data, encoded.len, &artifact, e);
    bc_string_free(&encoded);
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    bool ok = root && bc_api_put_string(doc, root, "id", job) && bc_api_put_string(doc, root, "workspace_id", s->workspace) &&
        bc_api_put_string(doc, root, "project_id", graph->project_id) && bc_api_put_string(doc, root, "version", "mapping-job-ref-v2") &&
        bc_api_put_string(doc, root, "operation", text(metadata, "operation")) &&
        bc_api_put_string(doc, root, "created_at", text(metadata, "created_at")) && bc_api_put_string(doc, root, "created_by", s->subject) &&
        yyjson_mut_obj_add_val(doc, root, "input_artifact", artifact_value(doc, &artifact)) &&
        copy(doc, root, "source_artifacts", get(input, "source_artifacts"));
    yyjson_mut_val *pin = doc ? yyjson_mut_obj(doc) : NULL;
    ok = ok && pin && bc_api_copy_member(doc, pin, "id", get(input, "project_revision")) &&
        bc_api_copy_member(doc, pin, "content_hash", get(input, "project_revision")) && yyjson_mut_obj_add_val(doc, root, "project_revision", pin);
    char hash[65];
    if (status == BC_OK) status = ok ? freeze(s->allocator, doc, root, MAPPING_DESCRIPTOR_MAX, &descriptor, e) : failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    if (status == BC_OK) status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(descriptor.doc), "record", hash, e);
    if (status == BC_OK && !bc_api_put_string(doc, root, "content_hash", hash)) status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    bc_json_free(&descriptor);
    if (status == BC_OK) status = freeze(s->allocator, doc, root, MAPPING_DESCRIPTOR_MAX, &descriptor, e);
    BcRecordRef descriptor_ref = {0}; char descriptor_hash[65];
    if (status == BC_OK) status = record_put(s, graph->project_id, "MappingJobInput", yyjson_doc_get_root(descriptor.doc), &descriptor_ref, descriptor_hash, e);
    if (status == BC_OK) status = link_all(graph, &descriptor_ref, e);
    if(status==BC_OK&&get(input,"epd_source_capture"))status=bc_epd_source_capture_link(s,graph->project_id,&descriptor_ref,get(input,"epd_source_capture"),e);
    if (status == BC_OK) {
        yyjson_val *scenario = get(input, "scenario_revision");
        BcRecordRef scenario_ref = {"base", "ScenarioRevision", text(scenario, "id"), text(scenario, "content_hash"), "record"};
        status = bc_store_link(s, graph->project_id, &descriptor_ref, "selected_scenario", &scenario_ref, e);
    }
    if (status == BC_OK && get(input, "preview")) {
        yyjson_val *preview = get(input, "preview");
        BcRecordRef ref = {"base", "MappingPreview", text(preview, "id"), text(preview, "preview_hash"), "preview"};
        status = bc_store_link(s, graph->project_id, &descriptor_ref, "prepared_preview", &ref, e);
    }
    if (status == BC_OK) status = bytes(yyjson_doc_get_root(descriptor.doc), &encoded, e);
    unsigned attempts = config->max_job_attempts ? config->max_job_attempts : 3;
    if (status == BC_OK && (attempts < 1 || attempts > 20)) status = failure(e, BC_INVALID_INPUT, "MAPPING_MAX_ATTEMPTS");
    if (status == BC_OK) status = bc_store_enqueue(s, graph->project_id, job, text(metadata, "operation"),
                                     (BcStringView){encoded.data, encoded.len}, artifact.sha256, (int)attempts, e);
    bc_string_free(&encoded);
    if (status == BC_OK) status = input_artifact(s, graph->project_id, job, "input", &artifact, e);
    if (status == BC_OK) {
        const char *p[] = {s->workspace, graph->project_id, job, request->idempotency_key}; PGresult *r = NULL;
        status = bc_api_db_query(s, "UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid RETURNING id", 4, p, &r, e);
        PQclear(r);
    }
    if (status == BC_OK) {
        char url[128], events[128]; (void)snprintf(url, sizeof(url), "/api/v1/jobs/%s", job);
        (void)snprintf(events, sizeof(events), "/api/v1/jobs/%s/events", job);
        root = yyjson_mut_obj(doc);
        ok = root && bc_api_put_string(doc, root, "job_id", job) && bc_api_put_string(doc, root, "operation", text(metadata, "operation")) &&
            bc_api_put_string(doc, root, "state", "queued") && bc_api_put_string(doc, root, "job_url", url) &&
            bc_api_put_string(doc, root, "events_url", events) && yyjson_mut_obj_add_bool(doc, root, "replayed", false);
        if (ok) yyjson_mut_doc_set_root(doc, root);
        status = ok ? bc_api_mut_response(schemas, "AsyncOperation", doc, 202, out, e) : failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
        if (status == BC_OK) status = bc_store_idempotency_finish(s, operation, target, request->idempotency_key,
                          request_hash, 202, (BcStringView){out->body.data, out->body.len}, e);
        if (status == BC_OK) {
            (void)snprintf(out->location, sizeof(out->location), "%s", url);
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", graph->project_id);
        }
    }
    yyjson_mut_doc_free(doc); bc_json_free(&descriptor); return status;
}
static BcStatus merge_graph(BcStore *s, BcDomainGraph *graph, BcDomainGraph *history, BcError *e) {
    BcStatus status = BC_OK;
    for (size_t i = 0; status == BC_OK && i < history->count; i++) {
        BcDomainEntry *entry = &history->entries[i];
        if (!strcmp(entry->namespace_name, "base") && !strcmp(entry->kind, "Project")) continue;
        bool present = bc_domain_graph_find(graph, entry->namespace_name, entry->kind, text(entry->value, "id")) != NULL;
        BcString raw = {0}; BcJson cloned = {0};
        if (!present) status = bytes(entry->value, &raw, e);
        if (status == BC_OK && !present) status = bc_calculation_private_parse(s->allocator, raw.data, raw.len, &cloned, e);
        if (status == BC_OK) status = bc_domain_graph_add(graph, entry->namespace_name, entry->kind,
            present ? entry->value : yyjson_doc_get_root(cloned.doc), false, entry->library, e);
        if (status == BC_OK && !present) {
            BcDomainEntry *target = (BcDomainEntry *)bc_domain_graph_find(graph, entry->namespace_name, entry->kind, text(entry->value, "id"));
            if (target) { target->owned = cloned; cloned = (BcJson){0}; }
        }
        bc_json_free(&cloned); bc_string_free(&raw);
    }
    return status;
}
static BcStatus scenario_roots(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                yyjson_val *current, yyjson_val *scenario, BcDomainGraph *graph, BcError *e) {
    const char *members[] = {"resource_revision_refs", "dataset_revision_refs"};
    BcStatus status = BC_OK;
    for (size_t a = 0; a < 2 && status == BC_OK; a++) {
        yyjson_arr_iter it = yyjson_arr_iter_with(get(scenario, members[a])); yyjson_val *row;
        while (status == BC_OK && (row = yyjson_arr_iter_next(&it))) {
            yyjson_val *pin = a ? row : get(row, "revision");
            const char *kind = a ? "DatasetManifest" : "RevisionedResource";
            const BcDomainEntry *entry = bc_domain_graph_find(graph, "base", kind, text(pin, "id"));
            if (entry) { if (strcmp(entry->hash, text(pin, "content_hash"))) status = failure(e, BC_INVALID_INPUT, "MAPPING_SELECTED_SOURCE_PIN"); continue; }
            BcRecordRef root = {"base", kind, text(pin, "id"), text(pin, "content_hash"), "record"};
            BcDomainGraph history = {0};
            status = bc_domain_graph_load_revision(s, schemas, project, current, &root, &history, e);
            if (status == BC_OK) status = merge_graph(s, graph, &history, e);
            bc_domain_graph_free(&history);
        }
    }
    return status;
}
static BcStatus load_context(const BcApiConfig *config, BcStore *s, BcSchemaRegistry *schemas,
                              const BcApiRequest *request, const char *project, yyjson_val *body,
                              BcJson *current, BcJson *scenario, BcDomainGraph *graph,
                              BcStoredScenarioSources *sources, BcError *e) {
    BcStatus status = bc_api_project_guard(s, request, project, true, current, e);
    if (status == BC_OK) status = bc_domain_graph_load(s, schemas, project, yyjson_doc_get_root(current->doc), graph, e);
    char scenario_project[37];
    if (status == BC_OK) status = bc_api_record_lookup(s, "base", "ScenarioRevision", text(body, "scenario_revision_id"), scenario, scenario_project, e);
    if (status == BC_OK && strcmp(project, scenario_project)) status = failure(e, BC_INVALID_INPUT, "MAPPING_SCENARIO_SCOPE");
    /* Stored generated scenarios use the same bounded schema, scope and seal
     * admission as the rest of the immutable source graph. The public request
     * above contains only the scenario ID and retains its ordinary policy. */
    if (status == BC_OK) status = bc_domain_graph_add(graph, "base", "ScenarioRevision",
        yyjson_doc_get_root(scenario->doc), false, false, e);
    yyjson_val *selected = yyjson_doc_get_root(scenario->doc);
    BcRecordRef selected_ref = {"base", "ScenarioRevision", text(selected, "id"), text(selected, "content_hash"), "record"};
    if (status == BC_OK) status = bc_api_scenario_record_access(s, project, &selected_ref, e);
    BcDomainGraph history = {0};
    bool changed = yyjson_arr_size(get(selected, "changes")) || yyjson_is_obj(get(selected, "parent_revision"));
    if (status == BC_OK && changed) status = bc_domain_graph_load_revision(s, schemas, project,
        yyjson_doc_get_root(current->doc), &selected_ref, &history, e);
    if (status == BC_OK) status = merge_graph(s, graph, &history, e);
    bc_domain_graph_free(&history);
    if (status == BC_OK) status = scenario_roots(s, schemas, project, yyjson_doc_get_root(current->doc), selected, graph, e);
    if (status == BC_OK) status = bc_api_scenario_sources(config, graph, yyjson_doc_get_root(current->doc), yyjson_doc_get_root(scenario->doc), sources, e);
    const char *arrays[] = {"material_use_ids", "mapping_rule_revision_ids"};
    const char *kinds[] = {"MaterialUseRevision", "MappingRule"};
    for (size_t i = 0; status == BC_OK && i < 2; i++) {
        yyjson_val *ids = get(body, arrays[i]);
        for (size_t j = 0; status == BC_OK && j < yyjson_arr_size(ids); j++)
            if (!bc_domain_graph_find(graph, "base", kinds[i], yyjson_get_str(yyjson_arr_get(ids, j))))
                status = failure(e, BC_INVALID_INPUT, "MAPPING_ACTIVE_SOURCE_NOT_FOUND");
    }
    size_t count = 0;
    if (status == BC_OK && (!bc_size_multiply(yyjson_arr_size(get(body, arrays[0])), get(body, "identity") ? 1 : yyjson_arr_size(get(body, arrays[1])), &count) || count > 10000))
        status = failure(e, BC_RESOURCE_LIMIT, "MAPPING_DECISION_LIMIT");
    return status;
}
BcStatus bc_api_mapping_prepare(const BcApiConfig *config, BcStore *s, BcSchemaRegistry *schemas,
                                 const BcApiRequest *request, const char *project, yyjson_val *body,
                                 BcApiResponse *out, BcError *e) {
    BcStatus status = bc_schema_validate(schemas, "base", "MappingPreviewRequest", body, e);
    if (status == BC_OK && !config->artifacts) status = failure(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    bool replayed = false; char request_hash[65];
    if (status == BC_OK) status = bc_api_replay(s, request, "prepareMappingPreview", project, body, request_hash, &replayed, out, e);
    if (status == BC_OK && replayed) return replay_access(s, project, false, out, e);
    if (status == BC_OK) status = bc_api_heavy_guard(s, e);
    BcJson current = {0}, scenario = {0}, input = {0}; BcDomainGraph graph = {0}; BcStoredScenarioSources sources = {0};
    if (status == BC_OK) status = load_context(config, s, schemas, request, project, body, &current, &scenario, &graph, &sources, e);
    char job[37], preview[37], created[32], expires[32];
    if (status == BC_OK) status = bc_api_new_id(job, e);
    if (status == BC_OK) status = bc_api_new_id(preview, e);
    time_t expiration = time(NULL) + 3600; struct tm utc;
    if (status == BC_OK && (!bc_api_timestamp(created) || !gmtime_r(&expiration, &utc) || !strftime(expires, sizeof(expires), "%Y-%m-%dT%H:%M:%SZ", &utc)))
        status = failure(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (status == BC_OK) status = build_input(config,s,schemas, &graph, &sources, body, NULL, NULL, job, preview, created, expires, &input, e);
    if (status == BC_OK) status = verify_artifacts(s, config->artifacts, project, yyjson_doc_get_root(input.doc), true, e);
    if (status == BC_OK) status = enqueue(config, s, schemas, request, &graph, yyjson_doc_get_root(input.doc), "prepareMappingPreview", project, request_hash, out, e);
    bc_api_scenario_sources_free(&sources); bc_domain_graph_free(&graph); bc_json_free(&current); bc_json_free(&scenario); bc_json_free(&input); return status;
}

static BcStatus read_original(const BcApiConfig *config, BcStore *s, const char *project,
                               yyjson_val *preview, BcJson *out, BcError *e) {
    const char *p[] = {s->workspace, project, text(preview, "id"), text(preview, "preview_hash")}; PGresult *r = NULL;
    BcStatus status = bc_api_db_query(s,
        "SELECT d.raw_bytes FROM carbon.record_edges e JOIN carbon.records d ON "
        "(d.workspace_id,d.project_id,d.namespace,d.kind,d.id,d.content_hash)=(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) "
        "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace='base' AND e.source_kind='MappingPreview' "
        "AND e.source_id=$3::uuid AND e.source_hash=$4 AND e.relation='prepared_input' AND d.namespace='base' AND d.kind='MappingJobInput' LIMIT 2", 4, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1) status = failure(e, BC_INVALID_INPUT, "MAPPING_PREVIEW_INPUT_NOT_FOUND");
    BcJson descriptor = {0}; if (status == BC_OK) status = bc_api_bytea_json(r, 0, 0, &descriptor, e); PQclear(r);
    char descriptor_hash[65]; yyjson_val *descriptor_value = yyjson_doc_get_root(descriptor.doc);
    if (status == BC_OK) status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, descriptor_value, "record", descriptor_hash, e);
    if (status == BC_OK && strcmp(descriptor_hash, text(descriptor_value, "content_hash"))) status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_DESCRIPTOR_HASH");
    BcArtifact artifact = {0}; BcString encoded = {0};
    if (status == BC_OK) status = artifact_descriptor(get(yyjson_doc_get_root(descriptor.doc), "input_artifact"), &artifact, e);
    if (status == BC_OK) status = bc_artifact_read(config->artifacts, &artifact, MAPPING_INPUT_MAX, &encoded, e);
    BcJsonLimits limits = bc_json_limits(); limits.max_bytes = MAPPING_INPUT_MAX; limits.max_nodes = 16000000; limits.max_string_bytes = 16u * 1024u * 1024u;
    if (status == BC_OK) status = bc_json_parse(s->allocator, encoded.data, encoded.len, &limits, out, e);
    bc_string_free(&encoded); bc_json_free(&descriptor); return status;
}
BcStatus bc_api_mapping_commit(const BcApiConfig *config, BcStore *s, BcSchemaRegistry *schemas,
                                const BcApiRequest *request, const char *preview_id, yyjson_val *command,
                                BcApiResponse *out, BcError *e) {
    BcStatus status = bc_schema_validate(schemas, "base", "MappingCommitRequest", command, e);
    if (status == BC_OK && !config->artifacts) status = failure(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    if (status == BC_OK) status = editor_reviewer(s, e);
    BcJson preview = {0}, original = {0}, current = {0}, scenario = {0}, input = {0};
    BcDomainGraph graph = {0}; BcStoredScenarioSources sources = {0}; char project[37];
    if (status == BC_OK) status = bc_api_record_lookup(s, "base", "MappingPreview", preview_id, &preview, project, e);
    yyjson_val *value = yyjson_doc_get_root(preview.doc);
    BcRecordRef preview_ref = {"base", "MappingPreview", preview_id, text(value, "preview_hash"), "preview"};
    if (status == BC_OK) status = bc_api_scenario_record_access(s, project, &preview_ref, e);
    bool replayed = false; char request_hash[65];
    if (status == BC_OK) status = bc_api_replay(s, request, "commitMappingPreview", preview_id, command, request_hash, &replayed, out, e);
    if (status == BC_OK && replayed) { status = replay_access(s, project, true, out, e); goto done; }
    /* Review writers acquire this same nonblocking workspace lane before their
     * Project lock. Keep that order before locking any captured review head. */
    if (status == BC_OK) status = bc_api_heavy_guard(s, e);
    if (status == BC_OK) status = read_original(config, s, project, value, &original, e);
    if(status==BC_OK&&get(yyjson_doc_get_root(original.doc),"epd_source_capture"))status=bc_epd_source_capture_check(s,schemas,config->artifacts,project,get(yyjson_doc_get_root(original.doc),"epd_source_capture"),e);
    if (status == BC_OK) status = current_reviews(s, project, yyjson_doc_get_root(original.doc), e);
    if (status == BC_OK) status = verify_artifacts(s, config->artifacts, project, yyjson_doc_get_root(original.doc), true, e);
    yyjson_val *original_request = get(yyjson_doc_get_root(original.doc), "request");
    if (status == BC_OK) status = load_context(config, s, schemas, request, project, original_request, &current, &scenario, &graph, &sources, e);
    if (status == BC_OK && (strcmp(text(get(value, "project_revision"), "id"), text(yyjson_doc_get_root(current.doc), "id")) ||
         strcmp(text(get(value, "project_revision"), "content_hash"), text(yyjson_doc_get_root(current.doc), "content_hash"))))
        status = failure(e, BC_CONFLICT, "MAPPING_PREVIEW_STALE");
    /* The worker re-evaluates all compatibility and expiry; enqueue only binds
     * current scope and immutable request. No acceptance is reported here. */
    char job[37], result_id[37], created[32];
    if (status == BC_OK) status = bc_api_new_id(job, e);
    if (status == BC_OK) status = bc_api_new_id(result_id, e);
    if (status == BC_OK && !bc_api_timestamp(created)) status = failure(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (status == BC_OK) status = build_input(config,s,schemas, &graph, &sources, original_request, value, command, job, result_id, created, text(value, "expires_at"), &input, e);
    if(status==BC_OK&&!get(yyjson_doc_get_root(original.doc),"epd_source_capture")&&yyjson_arr_size(get(yyjson_doc_get_root(input.doc),"epd_source_sets")))status=failure(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_REQUIRED");
    if (status == BC_OK) status = verify_artifacts(s, config->artifacts, project, yyjson_doc_get_root(input.doc), true, e);
    if (status == BC_OK) status = enqueue(config, s, schemas, request, &graph, yyjson_doc_get_root(input.doc), "commitMappingPreview", preview_id, request_hash, out, e);
done:
    bc_api_scenario_sources_free(&sources); bc_domain_graph_free(&graph); bc_json_free(&preview); bc_json_free(&original); bc_json_free(&current); bc_json_free(&scenario); bc_json_free(&input); return status;
}

static BcStatus current_reviews(BcStore *s, const char *project, yyjson_val *input, BcError *e) {
    if (!strcmp(text(input, "version"), "mapping-job-input-v2")) {
        BcJson subjects = {0}, actual = {0};
        BcStatus status = review_subjects(s->allocator, get(input, "records"), get(input, "scenario_dependencies"),
                                           get(input, "methodology_profile"), &subjects, e);
        if (status == BC_OK) status = read_review_heads(s, project, yyjson_doc_get_root(subjects.doc), &actual, e);
        if (status == BC_OK && !bc_json_equal(yyjson_doc_get_root(actual.doc), get(input, "review_head_witnesses")))
            status = failure(e, BC_CONFLICT, "MAPPING_REVIEW_CHANGED");
        bc_json_free(&subjects); bc_json_free(&actual); return status;
    }
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL); yyjson_mut_val *expected = doc ? yyjson_mut_arr(doc) : NULL;
    bool ok = expected != NULL; yyjson_val *records = get(input, "records");
    yyjson_arr_iter records_it = yyjson_arr_iter_with(records); yyjson_val *item;
    while (ok && (item = yyjson_arr_iter_next(&records_it))) {
        if (strcmp(text(item, "definition"), "ReviewDecision")) continue;
        yyjson_val *review = get(item, "record"); char hash[65];
        BcStatus status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, review, "record", hash, e);
        if (status != BC_OK) { yyjson_mut_doc_free(doc); return status; }
        yyjson_mut_val *row = yyjson_mut_obj(doc);
        ok = row && copy(doc, row, "id", get(review, "id")) && copy(doc, row, "subject_id", get(review, "subject_id")) &&
            copy(doc, row, "subject_type", get(review, "subject_type")) && bc_api_put_string(doc, row, "content_hash", hash) && yyjson_mut_arr_append(expected, row);
    }
    yyjson_arr_iter heads_it = yyjson_arr_iter_with(get(input, "scenario_review_heads")); yyjson_val *captured;
    while (ok && (captured = yyjson_arr_iter_next(&heads_it)))
        ok = yyjson_mut_arr_append(expected, yyjson_val_mut_copy(doc, captured));
    yyjson_mut_doc_set_root(doc, expected); BcString encoded = {0};
    BcStatus status = ok ? bc_api_serialize(doc, &encoded, e) : failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    const char *p[] = {s->workspace, project, encoded.data}; PGresult *r = NULL;
    if (status == BC_OK) status = bc_api_db_query(s,
        "WITH expected AS MATERIALIZED (SELECT DISTINCT * FROM jsonb_to_recordset($3::jsonb) AS "
        "x(id uuid,subject_id uuid,subject_type text,content_hash text)), locked AS MATERIALIZED "
        "(SELECT h.record_id,h.content_hash FROM carbon.heads h JOIN expected x ON "
        "h.slot_id=x.subject_id AND h.record_id=x.id AND h.content_hash=x.content_hash AND "
        "h.slot_kind=CASE x.subject_type WHEN 'evidence_anchor' THEN 'review.Evidence' "
        "WHEN 'quantity_observation' THEN 'review.QuantityObservation' WHEN 'impact_observation' "
        "THEN 'review.ImpactObservation' WHEN 'mapping_decision' THEN 'review.MappingDecision' "
        "WHEN 'methodology_profile_revision' THEN 'review.MethodologyProfileRevision' END "
        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' FOR SHARE OF h) "
        "SELECT (SELECT count(*) FROM expected),(SELECT count(*) FROM locked)", 3, p, &r, e);
    if (status == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1))))
        status = failure(e, BC_CONFLICT, "MAPPING_REVIEW_CHANGED");
    PQclear(r); r = NULL;
    /* V1 was authored from the complete active source inventory. Its absence of
     * a review for a captured subject is therefore an exact at-enqueue witness,
     * even though that historical format did not serialize explicit null pins.
     * A new approval can change ambiguity without advancing Project. */
    BcJson subjects = {0}; BcString selected = {0};
    if (status == BC_OK) status = review_subjects(s->allocator, records, NULL, NULL, &subjects, e);
    if (status == BC_OK) status = bytes(yyjson_doc_get_root(subjects.doc), &selected, e);
    const char *q[] = {s->workspace, project, encoded.data, selected.data};
    if (status == BC_OK) status = bc_api_db_query(s,
        "WITH captured AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($3::jsonb) AS "
        "x(id uuid,subject_id uuid,subject_type text,content_hash text)), subjects AS MATERIALIZED "
        "(SELECT DISTINCT * FROM jsonb_to_recordset($4::jsonb) AS x(definition text,subject_id uuid)), "
        "observed AS MATERIALIZED(SELECT x.definition,x.subject_id,h.record_kind,h.record_id,h.content_hash "
        "FROM subjects x CROSS JOIN LATERAL(SELECT record_kind,record_id,content_hash FROM carbon.heads "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND "
        "slot_kind='review.'||x.definition AND slot_id=x.subject_id FOR SHARE) h) "
        "SELECT count(*) FROM observed o WHERE o.record_kind<>'ReviewDecision' OR NOT EXISTS "
        "(SELECT 1 FROM captured c WHERE c.id=o.record_id AND c.subject_id=o.subject_id AND "
        "c.content_hash=o.content_hash AND o.definition=CASE c.subject_type WHEN 'evidence_anchor' "
        "THEN 'Evidence' WHEN 'quantity_observation' THEN 'QuantityObservation' WHEN 'impact_observation' "
        "THEN 'ImpactObservation' WHEN 'mapping_decision' THEN 'MappingDecision' WHEN "
        "'methodology_profile_revision' THEN 'MethodologyProfileRevision' END)", 4, q, &r, e);
    if (status == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), "0")))
        status = failure(e, BC_CONFLICT, "MAPPING_REVIEW_CHANGED");
    PQclear(r); bc_string_free(&selected); bc_json_free(&subjects);
    bc_string_free(&encoded); yyjson_mut_doc_free(doc); return status;
}
static BcStatus exact_input_sources(BcStore *s, const BcClaimedJob *job, yyjson_val *input,
                                     BcError *e) {
    if (strcmp(text(input, "version"), "mapping-job-input-v2")) return BC_OK;
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *pins = doc ? yyjson_mut_arr(doc) : NULL;
    bool ok = pins != NULL; BcStatus status = BC_OK;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(input, "records")); yyjson_val *row;
    while (ok && status == BC_OK && (row = yyjson_arr_iter_next(&it))) {
        yyjson_val *record = get(row, "record"); char hash[65];
        status = bc_canonical_digest_ex(s->allocator, BC_CANONICAL_BASE, record, "record",
            BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, e);
        yyjson_mut_val *pin = yyjson_mut_obj(doc);
        ok = pin && copy(doc, pin, "definition", get(row, "definition")) &&
             copy(doc, pin, "id", get(record, "id")) && bc_api_put_string(doc, pin, "content_hash", hash) &&
             yyjson_mut_arr_append(pins, pin);
    }
    it = yyjson_arr_iter_with(get(input, "scenario_dependencies"));
    while (ok && (row = yyjson_arr_iter_next(&it))) ok = yyjson_mut_arr_append(pins, yyjson_val_mut_copy(doc, row));
    yyjson_val *prospective = get(input, "prospective_sources");
    const char *arrays[] = {"resource_revision_refs", "dataset_revision_refs"};
    for (size_t a = 0; a < 2 && ok; a++) {
        it = yyjson_arr_iter_with(get(prospective, arrays[a]));
        while (ok && (row = yyjson_arr_iter_next(&it))) {
            yyjson_val *source = a ? row : get(row, "revision"); yyjson_mut_val *pin = yyjson_mut_obj(doc);
            ok = pin && bc_api_put_string(doc, pin, "definition", a ? "DatasetManifest" : "RevisionedResource") &&
                copy(doc, pin, "id", get(source, "id")) && copy(doc, pin, "content_hash", get(source, "content_hash")) && yyjson_mut_arr_append(pins, pin);
        }
    }
    yyjson_val *identity = get(prospective, "identity_source");
    if (ok && yyjson_is_obj(identity)) ok = yyjson_mut_arr_append(pins, yyjson_val_mut_copy(doc, identity));
    BcString encoded = {0};
    if (status == BC_OK && ok) { yyjson_mut_doc_set_root(doc, pins); status = bc_api_serialize(doc, &encoded, e); }
    else if (status == BC_OK) status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    BcJson descriptor = {0};
    if (status == BC_OK) status = bc_json_parse(s->allocator, job->payload.data, job->payload.len, NULL, &descriptor, e);
    const char *p[] = {s->workspace, job->project, job->id, encoded.data, text(yyjson_doc_get_root(descriptor.doc), "content_hash")}; PGresult *r = NULL;
    if (status == BC_OK) status = bc_api_db_query(s,
        "WITH expected AS MATERIALIZED(SELECT DISTINCT * FROM jsonb_to_recordset($4::jsonb) "
        "AS x(definition text,id uuid,content_hash text)), descriptor AS MATERIALIZED(SELECT content_hash "
        "FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' "
        "AND kind='MappingJobInput' AND id=$3::uuid AND content_hash=$5), matched AS MATERIALIZED(SELECT x.id FROM expected x "
        "CROSS JOIN descriptor d CROSS JOIN LATERAL(SELECT 1 FROM carbon.record_edges WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' AND "
        "source_kind='MappingJobInput' AND source_id=$3::uuid AND source_hash=d.content_hash AND "
        "relation='input_dependency' AND target_namespace='base' AND target_kind=x.definition "
        "AND target_id=x.id AND target_hash=x.content_hash OFFSET 0) edge CROSS JOIN LATERAL(SELECT 1 "
        "FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' "
        "AND kind=x.definition AND id=x.id AND content_hash=x.content_hash OFFSET 0) record) "
        "SELECT(SELECT count(*) FROM expected),(SELECT count(*) FROM matched)", 5, p, &r, e);
    if (status == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1))))
        status = failure(e, BC_STORAGE_FAILURE, "MAPPING_SOURCE_CUSTODY");
    PQclear(r); r = NULL;
    yyjson_val *scenario = get(input, "scenario_revision");
    const char *q[] = {s->workspace, job->project, job->id, text(scenario, "id"), text(scenario, "content_hash"), p[4]};
    if (status == BC_OK) status = bc_api_db_query(s,
        "SELECT 1 FROM carbon.records d JOIN carbon.record_edges e ON "
        "(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(d.workspace_id,d.project_id,d.namespace,d.kind,d.id,d.content_hash) "
        "JOIN carbon.records scenario ON(scenario.workspace_id,scenario.project_id,scenario.namespace,"
        "scenario.kind,scenario.id,scenario.content_hash)=(e.workspace_id,e.project_id,e.target_namespace,"
        "e.target_kind,e.target_id,e.target_hash) WHERE d.workspace_id=$1::uuid AND d.project_id=$2::uuid "
        "AND d.namespace='base' AND d.kind='MappingJobInput' AND d.id=$3::uuid AND d.content_hash=$6 AND e.relation='selected_scenario' "
        "AND e.target_namespace='base' AND e.target_kind='ScenarioRevision' AND e.target_id=$4::uuid "
        "AND e.target_hash=$5", 6, q, &r, e);
    if (status == BC_OK && PQntuples(r) != 1) status = failure(e, BC_STORAGE_FAILURE, "MAPPING_SCENARIO_CUSTODY");
    PQclear(r); bc_string_free(&encoded); bc_json_free(&descriptor); yyjson_mut_doc_free(doc); return status;
}
static BcStatus verify_artifacts(BcStore *s, BcArtifactStore *store, const char *project,
                                  yyjson_val *input, bool verify_bytes, BcError *e) {
    yyjson_val *artifacts = get(input, "source_artifacts");
    BcStatus status = bc_api_artifact_refs_access(s, project, artifacts, e);
    if (!verify_bytes) return status;
    for (size_t i = 0; status == BC_OK && i < yyjson_arr_size(artifacts); i++) {
        yyjson_val *source = yyjson_arr_get(artifacts, i);
        const char *p[] = {s->workspace, project, text(source, "artifact_id"), text(source, "content_hash")}; PGresult *r = NULL;
        status = bc_api_db_query(s,
            "SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4", 4, p, &r, e);
        BcArtifact artifact = {0};
        if (status == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 1), text(source, "media_type")) ||
            strcmp(PQgetvalue(r, 0, 2), text(source, "redistribution")))) status = failure(e, BC_INVALID_INPUT, "MAPPING_SOURCE_ARTIFACT_CHANGED");
        if (status == BC_OK) {
            errno = 0; char *end = NULL; unsigned long long size = strtoull(PQgetvalue(r, 0, 0), &end, 10);
            if (errno || !end || *end || size > UINT64_MAX) status = failure(e, BC_INVALID_INPUT, "MAPPING_SOURCE_ARTIFACT_LENGTH");
            else { artifact.byte_length = (uint64_t)size; memcpy(artifact.sha256, text(source, "content_hash"), 65); }
        }
        PQclear(r); int fd = -1;
        if (status == BC_OK) status = bc_artifact_open_verified(store, &artifact, &fd, e);
        if (fd >= 0) close(fd);
    }
    return status;
}
static BcStatus check_input(BcStore *s, const BcWorkerConfig *config, const BcClaimedJob *job,
                             yyjson_val *input, bool verify_bytes, bool lock_project, BcJson *current,
                             BcError *e) {
    yyjson_val *metadata = get(input, "metadata"), *project = get(input, "project_revision");
    bool version2 = !strcmp(text(input, "version"), "mapping-job-input-v2");
    if (!yyjson_is_obj(input) || (!version2 && strcmp(text(input, "version"), "mapping-job-input-v1")) ||
        yyjson_obj_size(input) != (get(input, "command") ? 10u : 8u) + (version2 ? 4u : 0u) + (get(input, "active_model_revision") ? 1u : 0u)+(get(input,"epd_source_capture")?2u:0u) + (get(input,"prospective_sources")?1u:0u) || yyjson_obj_size(metadata) != 7 ||
        strcmp(text(metadata, "job_id"), job->id) || strcmp(text(metadata, "project_id"), job->project) ||
        strcmp(text(metadata, "created_by"), job->subject) || strcmp(text(metadata, "operation"), job->kind) ||
        strcmp(text(project, "workspace_id"), job->workspace) || strcmp(text(project, "project_id"), job->project) ||
        !yyjson_is_arr(get(input, "records")) || yyjson_arr_size(get(input, "records")) > 100000 ||
        (!strcmp(job->kind, "mapping_commit") != (get(input, "command") != NULL)))
        return failure(e, BC_INVALID_INPUT, "MAPPING_JOB_INPUT_SCOPE");
    if (version2 && (yyjson_obj_size(get(input, "scenario_revision")) != 2 ||
        strcmp(text(get(input, "scenario_revision"), "id"), text(get(input, "request"), "scenario_revision_id")) ||
        !hash_text(text(get(input, "scenario_revision"), "content_hash")) ||
        !yyjson_is_arr(get(input, "membership_witnesses")) ||
        !yyjson_is_arr(get(input, "review_head_witnesses")) || yyjson_arr_size(get(input, "review_head_witnesses")) > 100000 ||
        !yyjson_is_arr(get(input, "scenario_dependencies")) || yyjson_arr_size(get(input, "scenario_dependencies")) > 100000 ||
        !yyjson_is_arr(get(input, "scenario_review_heads")) || yyjson_arr_size(get(input, "scenario_review_heads")) > 100000))
        return failure(e, BC_INVALID_INPUT, "MAPPING_SOURCE_WITNESS");
    BcStatus status = !strcmp(job->kind, "mapping_commit") ? editor_reviewer(s, e) : BC_OK;
    BcJson loaded = {0}; BcJson *selected = current ? current : &loaded;
    if (status == BC_OK && lock_project) {
        char etag[68]; (void)snprintf(etag, sizeof(etag), "\"%s\"", text(project, "content_hash"));
        BcApiRequest request = {.if_match = etag}; status = bc_api_project_guard(s, &request, job->project, true, selected, e);
    } else if (status == BC_OK) status = bc_api_get_project(s, job->project, selected, e);
    yyjson_val *actual = yyjson_doc_get_root(selected->doc);
    if (status == BC_OK && (strcmp(text(actual, "id"), text(project, "id")) || strcmp(text(actual, "content_hash"), text(project, "content_hash")) || strcmp(text(actual, "status"), "active")))
        status = failure(e, BC_CONFLICT, "MAPPING_PROJECT_CHANGED");
    if (status == BC_OK && get(input, "prospective_sources")) {
        BcJson prospective = {0};
        if (!version2) status = failure(e, BC_INVALID_INPUT, "MAPPING_INTENT_SOURCE_PIN");
        if (status == BC_OK) status = intent_context(s, NULL, actual, get(input, "request"), get(input, "prospective_sources"), &prospective, e);
        if (status == BC_OK && !bc_json_equal(yyjson_doc_get_root(prospective.doc), get(input, "prospective_sources")))
            status = failure(e, BC_CONFLICT, "MAPPING_INTENT_SOURCES_CHANGED");
        bc_json_free(&prospective);
    }
    if (status == BC_OK) status = current_reviews(s, job->project, input, e);
    if (status == BC_OK) status = exact_input_sources(s, job, input, e);
    if (status == BC_OK) status = verify_artifacts(s, config->jobs.artifacts, job->project, input, verify_bytes, e);
    if(status==BC_OK&&get(input,"epd_source_capture")){
        yyjson_val *capture=get(input,"epd_source_capture");
        if(strcmp(text(capture,"id"),job->id)||!bc_json_equal(get(capture,"facts"),get(input,"epd_source_sets")))status=failure(e,BC_INVALID_INPUT,"EPD_SOURCE_CAPTURE_JOB_BINDING");
        BcSchemaRegistry *registry=NULL;
        if(status==BC_OK&&verify_bytes)status=bc_schema_registry_create(s->allocator,&registry,e);
        if(status==BC_OK&&verify_bytes)status=bc_epd_source_capture_check(s,registry,config->jobs.artifacts,job->project,capture,e);
        bc_schema_registry_free(registry);
    }
    bc_json_free(&loaded); return status;
}
static BcStatus claimed_begin(BcStore *s, const BcClaimedJob *job, BcError *e) {
    BcActorScope actor = {job->workspace, job->issuer, job->subject}; return bc_store_begin(s, &actor, BC_ROLE_EDITOR, e);
}
static BcStatus stored_source(BcStore *s, BcSchemaRegistry *schemas, const BcClaimedJob *job,
                               const char *kind, yyjson_val *pin, size_t *total, BcJson *out, BcError *e) {
    if (!kind || !*kind || !yyjson_is_obj(pin) || !hash_text(text(pin, "content_hash")))
        return failure(e, BC_INVALID_INPUT, "MAPPING_SOURCE_WITNESS");
    BcRecordRef ref = {"base", kind, text(pin, "id"), text(pin, "content_hash"), "record"};
    BcString raw = {0};
    BcStatus status = bc_store_record_get(s, job->project, &ref, &raw, e);
    if (status == BC_OK && (raw.len > 160u * 1024u * 1024u || *total > 160u * 1024u * 1024u - raw.len))
        status = failure(e, BC_RESOURCE_LIMIT, "MAPPING_SOURCE_BYTES");
    if (status == BC_OK) { *total += raw.len; status = bc_calculation_private_parse(s->allocator, raw.data, raw.len, out, e); }
    yyjson_val *value = yyjson_doc_get_root(out->doc); char hash[65];
    if (status == BC_OK) status = bc_schema_validate_ex(schemas, "base", kind, value, BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e);
    if (status == BC_OK) status = bc_canonical_digest_ex(s->allocator, BC_CANONICAL_BASE, value, "record", BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, e);
    if (status == BC_OK && (strcmp(hash, ref.hash) || strcmp(text(value, "id"), ref.id) ||
        strcmp(text(value, "workspace_id"), job->workspace) ||
        (get(value, "project_id") && strcmp(text(value, "project_id"), job->project))))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_STORED_SOURCE_PIN");
    bc_string_free(&raw); return status;
}
static BcStatus resolve_input_sources(BcStore *s, BcSchemaRegistry *schemas, const BcClaimedJob *job,
                                       yyjson_val *input, BcJson *scenario, BcJson *records, BcError *e) {
    if (strcmp(text(input, "version"), "mapping-job-input-v2")) return BC_OK;
    size_t total = 0;
    BcStatus status = stored_source(s, schemas, job, "ScenarioRevision", get(input, "scenario_revision"), &total, scenario, e);
    yyjson_val *actual = yyjson_doc_get_root(scenario->doc);
    bool changed = yyjson_arr_size(get(actual, "changes")) || yyjson_is_obj(get(actual, "parent_revision"));
    yyjson_val *pins = get(input, "scenario_dependencies");
    if (status == BC_OK && (changed != (yyjson_arr_size(pins) != 0)))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_SCENARIO_WITNESS");
    if (status != BC_OK || !changed) return status;
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *array = doc ? yyjson_mut_arr(doc) : NULL, *heads = doc ? yyjson_mut_arr(doc) : NULL;
    if (!array || !heads) status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    yyjson_arr_iter it = yyjson_arr_iter_with(pins); yyjson_val *pin;
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        if (yyjson_obj_size(pin) != 3) { status = failure(e, BC_INVALID_INPUT, "MAPPING_SOURCE_WITNESS"); break; }
        BcJson record = {0};
        status = stored_source(s, schemas, job, text(pin, "definition"), pin, &total, &record, e);
        yyjson_mut_val *row = status == BC_OK ? yyjson_mut_obj(doc) : NULL;
        if (status == BC_OK && (!row || !copy(doc, row, "definition", get(pin, "definition")) ||
            !copy(doc, row, "record", yyjson_doc_get_root(record.doc)) || !yyjson_mut_arr_append(array, row)))
            status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
        if (status == BC_OK && !strcmp(text(pin, "definition"), "ReviewDecision")) {
            yyjson_val *value = yyjson_doc_get_root(record.doc);
            yyjson_mut_val *head_pin = yyjson_mut_obj(doc);
            if (!head_pin || !copy(doc, head_pin, "id", get(value, "id")) ||
                !copy(doc, head_pin, "subject_id", get(value, "subject_id")) ||
                !copy(doc, head_pin, "subject_type", get(value, "subject_type")) ||
                !copy(doc, head_pin, "content_hash", get(pin, "content_hash")) || !yyjson_mut_arr_append(heads, head_pin))
                status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
        }
        bc_json_free(&record);
    }
    BcJson exact_heads = {0};
    if (status == BC_OK) status = freeze(s->allocator, doc, heads, MAPPING_INPUT_MAX, &exact_heads, e);
    if (status == BC_OK && !bc_json_equal(yyjson_doc_get_root(exact_heads.doc), get(input, "scenario_review_heads")))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_SCENARIO_REVIEW_WITNESS");
    if (status == BC_OK) status = freeze(s->allocator, doc, array, MAPPING_INPUT_MAX, records, e);
    bc_json_free(&exact_heads);
    yyjson_mut_doc_free(doc); return status;
}
static BcStatus load_input(BcStore *s, const BcWorkerConfig *config, const BcClaimedJob *job,
                            BcSchemaRegistry *schemas, BcJson *input, BcJson *descriptor,
                            BcJson *scenario, BcJson *records, BcError *e) {
    BcStatus status = bc_json_parse(s->allocator, job->payload.data, job->payload.len, NULL, descriptor, e);
    yyjson_val *root = yyjson_doc_get_root(descriptor->doc);
    bool version2 = !strcmp(text(root, "version"), "mapping-job-ref-v2");
    if (status == BC_OK && (yyjson_obj_size(root) != (version2 ? 11u : 10u) ||
        (!version2 && strcmp(text(root, "version"), "mapping-job-ref-v1")) ||
        strcmp(text(root, "id"), job->id) || strcmp(text(root, "workspace_id"), job->workspace) ||
        strcmp(text(root, "project_id"), job->project) || strcmp(text(root, "operation"), job->kind)))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_DESCRIPTOR");
    char hash[65];
    if (status == BC_OK) status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, root, "record", hash, e);
    if (status == BC_OK && strcmp(hash, text(root, "content_hash"))) status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_DESCRIPTOR_HASH");
    BcArtifact artifact = {0}; BcString encoded = {0};
    if (status == BC_OK) status = artifact_descriptor(get(root, "input_artifact"), &artifact, e);
    if (status == BC_OK) status = bc_artifact_read(config->jobs.artifacts, &artifact, MAPPING_INPUT_MAX, &encoded, e);
    BcJsonLimits limits = bc_json_limits(); limits.max_bytes = MAPPING_INPUT_MAX; limits.max_nodes = 16000000; limits.max_string_bytes = 16u * 1024u * 1024u;
    if (status == BC_OK) status = bc_json_parse(s->allocator, encoded.data, encoded.len, &limits, input, e);
    bc_string_free(&encoded);
    yyjson_val *project = get(yyjson_doc_get_root(input->doc), "project_revision"), *pin = get(root, "project_revision");
    if (status == BC_OK && (strcmp(text(project, "id"), text(pin, "id")) || strcmp(text(project, "content_hash"), text(pin, "content_hash"))))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_PROJECT_PIN");
    if (status == BC_OK && version2 && !bc_json_equal(get(root, "source_artifacts"), get(yyjson_doc_get_root(input->doc), "source_artifacts")))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_SOURCE_PIN");
    if (status == BC_OK) status = claimed_begin(s, job, e);
    BcRecordRef ref = {"base", "MappingJobInput", job->id, text(root, "content_hash"), "record"};
    BcString stored = {0};
    if (status == BC_OK) status = bc_store_record_get(s, job->project, &ref, &stored, e);
    if (status == BC_OK && (stored.len != job->payload.len || memcmp(stored.data, job->payload.data, stored.len)))
        status = failure(e, BC_INVALID_INPUT, "MAPPING_JOB_DESCRIPTOR_PIN");
    bc_string_free(&stored);
    if (status == BC_OK) status = bc_store_job_fence(s, job, e);
    if (status == BC_OK) status = check_input(s, config, job, yyjson_doc_get_root(input->doc), true, false, NULL, e);
    if (status == BC_OK) status = resolve_input_sources(s, schemas, job, yyjson_doc_get_root(input->doc), scenario, records, e);
    if (status == BC_OK) status = bc_store_job_progress(s, job, "mapping", 0, 0, e);
    if (status == BC_OK) status = bc_store_commit(s, e); else bc_store_rollback(s);
    return status;
}
typedef struct {
    const BcWorkerConfig *config;
    const BcClaimedJob *job;
    yyjson_val *input;
    atomic_bool stopped;
    bool done;
    pthread_mutex_t mutex;
    pthread_cond_t wake;
} MappingHeartbeat;
static bool requested_stop(const BcWorkerConfig *config) { return config->stop && atomic_load(config->stop); }
static bool mapping_cancelled(void *context) {
    MappingHeartbeat *h = context; return atomic_load(&h->stopped) || requested_stop(h->config);
}
static void *mapping_heartbeat(void *context) {
    MappingHeartbeat *h = context; BcStore s = {0}; BcError error = {0};
    BcStatus status = bc_store_open(&bc_system_allocator, h->config->jobs.database_connection, &s, &error);
    while (status == BC_OK) {
        pthread_mutex_lock(&h->mutex); struct timespec until; bool clock_ok = clock_gettime(CLOCK_REALTIME, &until) == 0;
        if (clock_ok) until.tv_sec += (time_t)h->config->jobs.heartbeat_seconds;
        int waited = 0;
        while (clock_ok && !h->done && waited != ETIMEDOUT && waited == 0) waited = pthread_cond_timedwait(&h->wake, &h->mutex, &until);
        bool done = h->done; pthread_mutex_unlock(&h->mutex);
        if (done) break;
        if (!clock_ok || (waited && waited != ETIMEDOUT) || requested_stop(h->config)) { atomic_store(&h->stopped, true); break; }
        status = claimed_begin(&s, h->job, &error);
        if (status == BC_OK) status = check_input(&s, h->config, h->job, h->input, false, false, NULL, &error);
        if (status == BC_OK) status = bc_store_heartbeat(&s, h->job, (int)h->config->jobs.lease_seconds, &error);
        if (status == BC_OK) status = bc_store_commit(&s, &error); else bc_store_rollback(&s);
    }
    if (status != BC_OK) atomic_store(&h->stopped, true);
    bc_store_close(&s); return NULL;
}
typedef struct { const char *job; MappingHeartbeat *heartbeat; } MappingIdentity;
static BcStatus mapping_identity(void *context, const char *kind, const char *material,
                                  const char *rule, char out[37], BcError *e) {
    MappingIdentity *ids = context;
    if (mapping_cancelled(ids->heartbeat)) return failure(e, BC_CANCELLED, "MAPPING_CANCELLED");
    const char *job = ids->job;
    return mapping_source_identity(&job, kind, material, rule, out, e);
}
static BcStatus mapping_source_identity(void *context, const char *kind, const char *material,
                                        const char *rule, char out[37], BcError *e) {
    const char *job = *(const char *const *)context;
    char key[256], hash[65]; int n = snprintf(key, sizeof(key), "base-mapping-publication-v1/%s/%s/%s/%s", job, kind, material, rule);
    if (n < 0 || (size_t)n >= sizeof(key)) return failure(e, BC_INVALID_INPUT, "MAPPING_PUBLICATION_ID");
    BcStatus status = bc_sha256(key, (size_t)n, hash, e);
    if (status == BC_OK) {
        hash[12] = '8'; const char variants[] = "89ab";
        unsigned value = (unsigned)(hash[16] <= '9' ? hash[16] - '0' : hash[16] - 'a' + 10); hash[16] = variants[value & 3u];
        (void)snprintf(out, 37, "%.8s-%.4s-%.4s-%.4s-%.12s", hash, hash + 8, hash + 12, hash + 16, hash + 20);
    }
    return status;
}
static BcStatus compute(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *input,
                         yyjson_val *stored_scenario, yyjson_val *stored_records,
                         MappingHeartbeat *heartbeat, BcMappingPublication *out, BcError *e) {
    yyjson_val *rows = stored_records ? stored_records : get(input, "records"), *metadata = get(input, "metadata"); size_t count = yyjson_arr_size(rows), size = 0;
    if (!bc_size_multiply(count, sizeof(BcScenarioRecord), &size)) return failure(e, BC_RESOURCE_LIMIT, "MAPPING_SOURCE_SIZE");
    BcScenarioRecord *records = bc_alloc(a, size ? size : 1); if (!records) return failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    yyjson_arr_iter it = yyjson_arr_iter_with(rows); yyjson_val *row; size_t ordinal = 0;
    while ((row = yyjson_arr_iter_next(&it))) records[ordinal++] = (BcScenarioRecord){text(row, "definition"), get(row, "record")};
    BcScenarioSources sources = {.project_revision=get(input, "project_revision"),
        .methodology_profile=get(input, "methodology_profile"), .scenario_revision=stored_scenario ? stored_scenario : get(input, "scenario_revision"),
        .records=records, .record_count=count, .source_artifacts=get(input, "source_artifacts"),
        .active_model_revision=get(input, "active_model_revision"), .physical_source_facts=get(input,"physical_source_facts")};
    char checked[32]; BcStatus status = bc_api_timestamp(checked) ? BC_OK : failure(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    MappingIdentity identities = {text(metadata, "job_id"), heartbeat};
    BcMappingMetadata publication = {text(metadata, "preview_id"), text(metadata, "created_at"), text(metadata, "created_by"),
        text(metadata, "expires_at"), checked, mapping_identity, &identities, get(input,"epd_source_sets")};
    BcMappingLimits limits = bc_mapping_limits(); limits.cancelled = mapping_cancelled; limits.cancellation_context = heartbeat;
    BcJson closure = {0};
    if (status == BC_OK && !strcmp(text(input, "version"), "mapping-job-input-v2")) {
        status = bc_mapping_source_closure(a, schemas, &sources, get(input, "request"), get(input, "preview"), &publication, &limits, &closure, e);
        yyjson_val *derived = yyjson_doc_get_root(closure.doc);
        if (status == BC_OK && (!bc_json_equal(get(derived, "records"), get(input, "records")) ||
            !bc_json_equal(get(derived, "membership_witnesses"), get(input, "membership_witnesses"))))
            status = failure(e, BC_INVALID_INPUT, "MAPPING_SOURCE_CLOSURE_MISMATCH");
    }
    bc_json_free(&closure);
    if (status == BC_OK && get(input, "command")) status = bc_mapping_commit(a, schemas, &sources, get(input, "request"), get(input, "preview"), get(input, "command"), &publication, &limits, out, e);
    else if (status == BC_OK) status = bc_mapping_preview_publication(a, schemas, &sources, get(input, "request"), &publication, &limits, out, e);
    bc_free(a, records); return status;
}
static BcStatus head(BcStore *s, const char *project, const char *slot_kind, const char *slot_id,
                      const BcRecordRef *next, BcError *e) {
    const char *p[] = {s->workspace, project, slot_kind, slot_id}; PGresult *r = NULL;
    BcStatus status = bc_api_db_query(s,
        "SELECT record_kind,record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='base' AND slot_kind=$3 AND slot_id=$4::uuid FOR UPDATE", 4, p, &r, e);
    bool found = status == BC_OK && PQntuples(r) == 1;
    BcRecordRef previous = {"base", found ? PQgetvalue(r, 0, 0) : "", found ? PQgetvalue(r, 0, 1) : "", found ? PQgetvalue(r, 0, 2) : "", "record"};
    BcSlot slot = {"base", slot_kind, slot_id};
    if (status == BC_OK) status = bc_store_head_cas(s, project, &slot, found ? &previous : NULL, next, e);
    PQclear(r); return status;
}
static yyjson_val *input_record(yyjson_val *input, const char *kind, const char *id) {
    yyjson_val *rows = get(input, "records");
    for (size_t i = 0; i < yyjson_arr_size(rows); i++) {
        yyjson_val *row = yyjson_arr_get(rows, i), *value = get(row, "record");
        if (!strcmp(text(row, "definition"), kind) && !strcmp(text(value, "id"), id)) return value;
    }
    return NULL;
}
static BcStatus rule_link(BcStore *s, const char *project, const BcRecordRef *rule,
                           const char *kind, yyjson_val *pin, const char *relation, BcError *e) {
    BcRecordRef target = {"base", kind, text(pin, "id"), text(pin, "content_hash"), "record"};
    return bc_store_link(s, project, rule, relation, &target, e);
}
static BcStatus publish_identity_rules(BcStore *s, const char *project, yyjson_val *input,
                                       yyjson_val *rules, BcError *e) {
    BcStatus status = BC_OK;
    for (size_t i = 0; status == BC_OK && i < yyjson_arr_size(rules); i++) {
        yyjson_val *rule = yyjson_arr_get(rules, i); BcRecordRef ref = {0}; char hash[65];
        status = record_put(s, project, "MappingRule", rule, &ref, hash, e);
        if (status == BC_OK) status = rule_link(s, project, &ref, "ProductRevision", get(rule, "target_product_revision"), "target_product", e);
        if (status == BC_OK) status = rule_link(s, project, &ref, "ApplicationRequirementSet", get(rule, "application_requirements_revision"), "application_requirements", e);
        const char *source_id = text(get(input, "request"), "source_revision_id");
        yyjson_val *source = input_record(input, "RevisionedResource", source_id);
        const char *source_kind = "RevisionedResource";
        if (!source) { source = input_record(input, "DatasetManifest", source_id); source_kind = "DatasetManifest"; }
        if (status == BC_OK && !source) status = failure(e, BC_INVALID_INPUT, "LIBRARY_SOURCE_UNRESOLVED");
        if (status == BC_OK) status = rule_link(s, project, &ref, source_kind, source, "library_identity_source", e);
        if (status == BC_OK && get(input, "command")) {
            yyjson_val *decisions = get(get(input, "preview"), "decisions"), *candidate = NULL;
            for (size_t j = 0; j < yyjson_arr_size(decisions); j++) {
                yyjson_val *pin = get(yyjson_arr_get(decisions, j), "mapping_rule_revision");
                if (!strcmp(text(pin, "id"), text(rule, "rule_id"))) { candidate = pin; break; }
            }
            if (!candidate) status = failure(e, BC_INVALID_INPUT, "LIBRARY_RULE_MISMATCH");
            if (status == BC_OK) status = rule_link(s, project, &ref, "MappingRule", candidate, "identity_candidate", e);
        }
    }
    return status;
}
static BcStatus publish(BcStore *s, const BcWorkerConfig *config, const BcClaimedJob *job,
                         BcSchemaRegistry *schemas, yyjson_val *input, yyjson_val *descriptor,
                         const BcMappingPublication *output, const BcArtifact *artifact,
                         MappingHeartbeat *heartbeat, BcError *e) {
    if (mapping_cancelled(heartbeat)) return failure(e, BC_CANCELLED, "MAPPING_CANCELLED");
    BcStatus status = claimed_begin(s, job, e); BcJson current = {0};
    if (status == BC_OK) status = bc_store_job_fence(s, job, e);
    if (status == BC_OK) status = check_input(s, config, job, input, true, true, &current, e);
    if (status == BC_OK && mapping_cancelled(heartbeat)) status = failure(e, BC_CANCELLED, "MAPPING_CANCELLED");
    yyjson_val *preview = yyjson_doc_get_root(output->preview.doc), *decisions = get(preview, "decisions"), *reviews = yyjson_doc_get_root(output->reviews.doc);
    if (status == BC_OK) status = publish_identity_rules(s, job->project, input, yyjson_doc_get_root(output->rules.doc), e);
    BcRecordRef preview_ref = {0}; char preview_hash[65];
    if (status == BC_OK) status = record_put(s, job->project, "MappingPreview", preview, &preview_ref, preview_hash, e);
    BcRecordRef input_ref = {"base", "MappingJobInput", job->id, text(descriptor, "content_hash"), "record"};
    if (status == BC_OK) status = bc_store_link(s, job->project, &preview_ref, "prepared_input", &input_ref, e);
    /* Persist decision records before review records, then link both directions.
     * The review pins the final full accepted-decision hash, including review ID. */
    for (size_t i = 0; status == BC_OK && i < yyjson_arr_size(decisions); i++) {
        yyjson_val *decision = yyjson_arr_get(decisions, i); BcRecordRef ref = {0}; char hash[65];
        status = record_put(s, job->project, "MappingDecision", decision, &ref, hash, e);
        if (status == BC_OK) status = rule_link(s, job->project, &ref, "MappingRule", get(decision, "mapping_rule_revision"), "mapping_rule", e);
        if (status == BC_OK) status = bc_store_link(s, job->project, &preview_ref, "mapping_decision", &ref, e);
        if (status == BC_OK && get(input, "command")) status = head(s, job->project, "mapping", text(decision, "material_use_id"), &ref, e);
    }
    for (size_t i = 0; status == BC_OK && i < yyjson_arr_size(reviews); i++) {
        yyjson_val *review = yyjson_arr_get(reviews, i); BcRecordRef ref = {0}; char hash[65];
        status = record_put(s, job->project, "ReviewDecision", review, &ref, hash, e);
        BcRecordRef subject = {"base", "MappingDecision", text(review, "subject_id"), text(review, "subject_content_hash"), "record"};
        if (status == BC_OK) status = bc_store_link(s, job->project, &ref, "subject", &subject, e);
        yyjson_val *hashes = get(review, "dependency_hashes"), *records = get(input, "records");
        for (size_t j = 0; status == BC_OK && j < yyjson_arr_size(records); j++) {
            yyjson_val *row = yyjson_arr_get(records, j), *value = get(row, "record");
            const char *digest = text(value, "content_hash"); bool included = false;
            for (size_t k = 0; k < yyjson_arr_size(hashes); k++)
                if (yyjson_equals_str(yyjson_arr_get(hashes, k), digest)) { included = true; break; }
            if (!included) continue;
            BcRecordRef dependency = {"base", text(row, "definition"), text(value, "id"), digest, "record"};
            status = bc_store_link(s, job->project, &subject, "input_dependency", &dependency, e);
        }
        if (status == BC_OK) status = head(s, job->project, "review.MappingDecision", subject.id, &ref, e);
    }
    if (status == BC_OK && get(input, "command")) status = bc_api_project_advance(s, schemas, job->project, &current, e);
    if (status == BC_OK) status = input_artifact(s, job->project, job->id, "prepared", artifact, e);
    if (status == BC_OK && config->observe) config->observe(config->observe_context, BC_WORKER_BEFORE_COMMIT);
    if (status == BC_OK && mapping_cancelled(heartbeat)) status = failure(e, BC_CANCELLED, "MAPPING_CANCELLED");
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL; yyjson_mut_val *result = doc ? yyjson_mut_obj(doc) : NULL;
    bool ok = result && bc_api_put_string(doc, result, "resource_type", "mapping_preview") && bc_api_put_string(doc, result, "resource_id", text(preview, "id")) &&
        bc_api_put_string(doc, result, "content_hash", text(preview, "preview_hash"));
    BcString encoded = {0};
    if (status == BC_OK && ok) { yyjson_mut_doc_set_root(doc, result); status = bc_api_serialize(doc, &encoded, e); }
    else if (status == BC_OK) status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
    if (status == BC_OK) status = bc_store_job_finish(s, job, (BcStringView){encoded.data, encoded.len}, e);
    if (status == BC_OK) status = bc_store_commit(s, e); else bc_store_rollback(s);
    if (status == BC_OK && config->observe) config->observe(config->observe_context, BC_WORKER_COMMITTED);
    bc_string_free(&encoded); yyjson_mut_doc_free(doc); bc_json_free(&current); return status;
}
static BcStatus worker_configuration(const BcWorkerConfig *config, bool *worked, BcError *e) {
    if (!config || !worked || !config->jobs.database_connection || !*config->jobs.database_connection ||
        !bc_api_identifier(config->jobs.workspace_id) || !bc_api_identifier(config->owner_id) || !config->jobs.artifacts ||
        config->jobs.lease_seconds < 3 || config->jobs.lease_seconds > 3600 || config->jobs.heartbeat_seconds < 1 ||
        config->jobs.heartbeat_seconds > 60 || config->jobs.heartbeat_seconds > config->jobs.lease_seconds / 3 ||
        config->jobs.max_attempts < 1 || config->jobs.max_attempts > 20 || config->jobs.retry_base_ms > config->jobs.retry_max_ms ||
        config->jobs.retry_max_ms > 60000) return failure(e, BC_INVALID_INPUT, "WORKER_CONFIGURATION_REQUIRED");
    return BC_OK;
}
static void record_failure(BcStore *s, const BcWorkerConfig *config, const BcClaimedJob *job,
                            BcStatus status, const BcError *original) {
    bool retry = status == BC_STORAGE_FAILURE || status == BC_OUT_OF_MEMORY ||
        (status == BC_CONFLICT && !strcmp(original->code, "DB_RETRY_TRANSACTION")) || (status == BC_CANCELLED && requested_stop(config));
    const char *category = retry ? "transient" : status == BC_RESOURCE_LIMIT ? "limit" :
        (!strcmp(original->code, "SOURCE_ACCESS_DENIED") || !strcmp(original->code, "MAPPING_EDITOR_REVIEWER_REQUIRED")) ? "access" : "permanent";
    uint64_t upper = config->jobs.retry_base_ms;
    for (int64_t i = 1; i < job->generation && upper < config->jobs.retry_max_ms; i++) upper *= 2;
    if (upper > config->jobs.retry_max_ms) upper = config->jobs.retry_max_ms;
    /* Public data-derived jitter; no credential/key material is generated. */
    unsigned seed = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)job->id; *p; p++) seed = (seed ^ *p) * 16777619u;
    seed ^= (unsigned)job->generation; int delay = upper ? (int)((uint64_t)seed % (upper + 1)) : 0;
    BcError ignored = {0};
    if (claimed_begin(s, job, &ignored) == BC_OK) {
        if (bc_store_job_fail(s, job, original->code[0] ? original->code : "MAPPING_FAILED", category, retry, delay, &ignored) == BC_OK)
            (void)bc_store_commit(s, &ignored);
        else bc_store_rollback(s);
    }
}
BcStatus bc_api_mapping_worker_once(const BcWorkerConfig *config, bool *worked, BcError *e) {
    BcError local = {0}; if (!e) e = &local; if (worked) *worked = false;
    BcStatus status = worker_configuration(config, worked, e); if (status != BC_OK || requested_stop(config)) return status;
    BcAllocator *a = config->allocator ? config->allocator : &bc_system_allocator;
    BcStore s = {0}; BcClaimedJob job = {0}; bool locked = false, found = false;
    BcSchemaRegistry *schemas = NULL; BcJson input = {0}, descriptor = {0}, scenario = {0}, records = {0}; BcMappingPublication output = {0};
    BcString encoded = {0}; BcArtifact artifact = {0};
    status = bc_store_open(a, config->jobs.database_connection, &s, e);
    bool available = false;
    if (status == BC_OK) status = bc_store_jobs_available(&s, config->jobs.workspace_id, "mapping_commit", &available, e);
    if (status == BC_OK && !available) status = bc_store_jobs_available(&s, config->jobs.workspace_id, "mapping_preview", &available, e);
    if (status != BC_OK || !available) goto done;
    const char *p[] = {config->jobs.workspace_id}; PGresult *r = NULL;
    if (status == BC_OK) status = bc_api_db_query(&s, "SELECT pg_try_advisory_lock(hashtextextended($1::text,1840911))", 1, p, &r, e);
    if (status == BC_OK && PQntuples(r) == 1) locked = !strcmp(PQgetvalue(r, 0, 0), "t");
    else if (status == BC_OK) status = failure(e, BC_STORAGE_FAILURE, "WORKER_LOCK_FAILED");
    PQclear(r);
    size_t reaped = 0;
    if (status == BC_OK && locked) status = bc_store_jobs_reap(&s, config->jobs.workspace_id, 100, &reaped, e);
    if (status == BC_OK && locked) status = bc_store_claim_kind(&s, config->jobs.workspace_id, "mapping_commit", config->owner_id, (int)config->jobs.lease_seconds, &job, &found, e);
    if (status == BC_OK && locked && !found) status = bc_store_claim_kind(&s, config->jobs.workspace_id, "mapping_preview", config->owner_id, (int)config->jobs.lease_seconds, &job, &found, e);
    if (status != BC_OK || !found) goto done;
    *worked = true; if (config->observe) config->observe(config->observe_context, BC_WORKER_CLAIMED);
    status = bc_schema_registry_create(a, &schemas, e);
    if (status == BC_OK) status = load_input(&s, config, &job, schemas, &input, &descriptor, &scenario, &records, e);
    MappingHeartbeat h = {.config = config, .job = &job, .input = yyjson_doc_get_root(input.doc)}; atomic_init(&h.stopped, false);
    bool mutex = false, condition = false, started = false; pthread_t thread;
    if (status == BC_OK) { mutex = pthread_mutex_init(&h.mutex, NULL) == 0; if (!mutex) status = failure(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED"); }
    if (status == BC_OK) { condition = pthread_cond_init(&h.wake, NULL) == 0; if (!condition) status = failure(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED"); }
    if (status == BC_OK) { started = pthread_create(&thread, NULL, mapping_heartbeat, &h) == 0; if (!started) status = failure(e, BC_INTERNAL_ERROR, "WORKER_THREAD_FAILED"); }
    if (status == BC_OK) status = compute(a, schemas, yyjson_doc_get_root(input.doc), yyjson_doc_get_root(scenario.doc), yyjson_doc_get_root(records.doc), &h, &output, e);
    if (status == BC_OK && mapping_cancelled(&h)) status = failure(e, BC_CANCELLED, "MAPPING_CANCELLED");
    if (status == BC_OK && config->observe) config->observe(config->observe_context, BC_WORKER_PREPARED);
    if (status == BC_OK) {
        yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL); yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
        bool ok = root && copy(doc, root, "preview", yyjson_doc_get_root(output.preview.doc));
        if (ok && output.reviews.doc) ok = copy(doc, root, "reviews", yyjson_doc_get_root(output.reviews.doc));
        if (ok && output.rules.doc) ok = copy(doc, root, "rules", yyjson_doc_get_root(output.rules.doc));
        if (ok) { yyjson_mut_doc_set_root(doc, root); status = bc_api_serialize(doc, &encoded, e); }
        else status = failure(e, BC_OUT_OF_MEMORY, "MAPPING_MEMORY");
        yyjson_mut_doc_free(doc);
    }
    if (status == BC_OK && encoded.len > MAPPING_OUTPUT_MAX) status = failure(e, BC_RESOURCE_LIMIT, "MAPPING_OUTPUT_LIMIT");
    if (status == BC_OK) status = bc_artifact_put(config->jobs.artifacts, encoded.data, encoded.len, &artifact, e);
    bc_string_free(&encoded);
    if (status == BC_OK && config->observe) config->observe(config->observe_context, BC_WORKER_ARTIFACT_DURABLE);
    if (status == BC_OK) status = publish(&s, config, &job, schemas, yyjson_doc_get_root(input.doc), yyjson_doc_get_root(descriptor.doc), &output, &artifact, &h, e);
    if (started) { pthread_mutex_lock(&h.mutex); h.done = true; pthread_cond_signal(&h.wake); pthread_mutex_unlock(&h.mutex); (void)pthread_join(thread, NULL); }
    if (condition) pthread_cond_destroy(&h.wake);
    if (mutex) pthread_mutex_destroy(&h.mutex);
    if (status != BC_OK) { BcError original = *e; bc_store_rollback(&s); record_failure(&s, config, &job, status, &original); *e = original; }
done:
    bc_string_free(&encoded); bc_mapping_publication_free(&output); bc_json_free(&input); bc_json_free(&descriptor);
    bc_json_free(&scenario); bc_json_free(&records);
    bc_schema_registry_free(schemas); bc_claimed_job_free(&job); bc_store_close(&s); return status;
}
