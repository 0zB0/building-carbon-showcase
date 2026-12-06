#define _POSIX_C_SOURCE 200809L
#include "bc/calculation.h"
#include "scenario_store.h"
#include "physical_previews.h"
#include "scenario_subjects.h"
#include "recommendations.h"
#include "epd_source_sets.h"
#include "declared_maintenance.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static BcScenarioLimits private_limits(void) {
    BcScenarioLimits limits = bc_scenario_limits();
    limits.max_records = 320000u;
    limits.max_reference_checks = 8000000u;
    return limits;
}
static BcStatus record_put(BcStore *s, const char *project, const char *kind, yyjson_val *value,
                           BcRecordRef *ref, BcError *error) {
    *ref = (BcRecordRef){"base", kind, text(value, "id"),
                         text(value, !strcmp(kind, "ChangePreview") ? "preview_hash" : "content_hash"),
                         !strcmp(kind, "ChangePreview") ? "preview" : "record"};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc)
        return bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_MEMORY");
    yyjson_mut_doc_set_root(doc, yyjson_val_mut_copy(doc, value));
    BcString bytes = {0};
    BcStatus status = bc_api_serialize(doc, &bytes, error);
    if (status == BC_OK) {
        BcJsonLimits limits = bc_calculation_private_json_limits();
        status = bc_store_record_put_ex(s, project, ref, (BcStringView){bytes.data, bytes.len}, &limits,
                                        BC_CALCULATION_PRIVATE_CANONICAL_BYTES, error);
    }
    bc_string_free(&bytes);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus link_sources(BcDomainGraph *graph, const BcRecordRef *ref, BcError *error) {
    BcStatus status = bc_domain_graph_publish(graph, NULL, error);
    for (size_t i = 0; status == BC_OK && i < graph->count; i++) {
        const BcDomainEntry *entry = &graph->entries[i];
        if (strcmp(entry->namespace_name, "base")||entry->physical_witness_only)
            continue;
        BcRecordRef target = {"base", entry->kind, text(entry->value, "id"), entry->hash, "record"};
        if (!strcmp(target.kind, ref->kind) && !strcmp(target.id, ref->id))
            continue;
        status = bc_store_link(graph->store, graph->project_id, ref, "input_dependency", &target, error);
    }
    return status;
}
BcStatus bc_api_scenario_record_access(BcStore *s, const char *project, const BcRecordRef *ref,
                                       BcError *error) {
    const char *p[] = {s->workspace, project,   ref->kind,  ref->id,
                       ref->hash,    s->issuer, s->subject, ref->namespace_name};
    PGresult *rows = NULL;
    /* If every Evidence record in this project has fresh source authority,
     * every reachable subset has it too. This proof avoids traversing a large
     * numeric graph on ordinary reads. An unrelated restricted/malformed
     * record makes the shortcut unproven, never a blanket denial: retain the
     * exact full-history walk below. Composite project/workspace edge FKs keep
     * that walk inside the project. The guarded lateral lookup locks only
     * Evidence source artifacts and cannot cast unrelated malformed metadata
     * into a SQL error. */
    BcStatus status = bc_api_db_query(
        s,
        "WITH grants AS MATERIALIZED (SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$6 AND actor_sub=$7 AND "
        "active FOR SHARE) "
        "SELECT CASE WHEN EXISTS(SELECT 1 FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace=$8 AND kind=$3 AND id=$4::uuid AND content_hash=$5) "
        "THEN NOT EXISTS(SELECT 1 FROM carbon.records r LEFT JOIN LATERAL "
        "(SELECT a.id,a.sha256,a.visibility FROM carbon.artifacts a WHERE "
        "a.workspace_id=r.workspace_id AND a.project_id=r.project_id AND a.id=CASE WHEN "
        "r.projection->>'source_document_id' ~ "
        "'^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$' "
        "THEN (r.projection->>'source_document_id')::uuid ELSE NULL END FOR SHARE) a ON TRUE "
        "WHERE r.workspace_id=$1::uuid AND "
        "r.project_id=$2::uuid AND r.namespace='base' AND r.kind='Evidence' AND "
        "(a.id IS NULL OR a.sha256 IS DISTINCT FROM r.projection->>'source_content_hash' OR "
        "(a.visibility IS DISTINCT FROM 'workspace_members' AND NOT EXISTS(SELECT 1 FROM "
        "grants g WHERE g.artifact_id=a.id)))) ELSE FALSE END",
        8, p, &rows, error);
    bool all_project_sources = status == BC_OK && PQntuples(rows) == 1 &&
                               !strcmp(PQgetvalue(rows, 0, 0), "t");
    PQclear(rows);
    rows = NULL;
    if (status != BC_OK || all_project_sources)
        return status;
    /* A missing/mismatched root cannot be authorised by an empty closure. */
    status = bc_api_db_query(s,
        "SELECT 1 FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6",
        6, (const char *[]){s->workspace, project, ref->namespace_name, ref->kind, ref->id, ref->hash},
        &rows, error);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = bc_api_error(error, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    PQclear(rows);
    rows = NULL;
    if (status != BC_OK)
        return status;
    status = bc_api_db_query(
        s,
        "WITH RECURSIVE sources(namespace,kind,id,content_hash) AS (SELECT namespace,kind,id,content_hash "
        "FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$8 "
        "AND kind=$3 AND id=$4::uuid AND content_hash=$5 UNION SELECT e.target_namespace,e.target_kind,"
        "e.target_id,e.target_hash FROM carbon.record_edges e JOIN sources x ON "
        "(x.namespace,x.kind,x.id,x.content_hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_"
        "hash) "
        "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid), grants AS MATERIALIZED (SELECT "
        "artifact_id "
        "FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "actor_iss=$6 AND actor_sub=$7 AND active FOR SHARE) SELECT count(*),count(*) FILTER(WHERE "
        "a.sha256=r.projection->>'source_content_hash' AND (a.visibility='workspace_members' OR "
        "EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id))) FROM sources x JOIN carbon.records r "
        "ON (r.namespace,r.kind,r.id,r.content_hash)=(x.namespace,x.kind,x.id,x.content_hash) LEFT JOIN "
        "carbon.artifacts a ON a.workspace_id=r.workspace_id AND a.project_id=r.project_id AND "
        "a.id=(r.projection->>'source_document_id')::uuid WHERE r.workspace_id=$1::uuid AND "
        "r.project_id=$2::uuid AND r.namespace='base' AND r.kind='Evidence'",
        8, p, &rows, error);
    if (status == BC_OK && strcmp(PQgetvalue(rows, 0, 0), PQgetvalue(rows, 0, 1)))
        status = bc_api_error(error, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    PQclear(rows);
    return status;
}
static BcStatus parent_sources(const BcApiConfig *config, BcStore *s, BcSchemaRegistry *schemas,
                               const char *project, yyjson_val *parent, BcJson *project_record,
                               BcDomainGraph *graph, BcStoredScenarioSources *sources, BcError *error) {
    yyjson_val *pin = yyjson_obj_get(parent, "base_project_revision");
    BcRecordRef project_ref = {"base", "Project", text(pin, "id"), text(pin, "content_hash"), "record"};
    BcString raw = {0};
    BcStatus status = bc_store_record_get(s, project, &project_ref, &raw, error);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, project_record, error);
    BcRecordRef parent_ref = {"base", "ScenarioRevision", text(parent, "id"), text(parent, "content_hash"),
                              "record"};
    if (status == BC_OK)
        status = bc_domain_graph_load_revision(s, schemas, project, yyjson_doc_get_root(project_record->doc),
                                               &parent_ref, graph, error);
    if (status == BC_OK)
        status = bc_api_scenario_sources(config, graph, yyjson_doc_get_root(project_record->doc), parent,
                                         sources, error);
    bc_string_free(&raw);
    return status;
}
static BcStatus current_parent_reviews(const BcDomainGraph *current, const BcDomainGraph *parent,
                                       BcStoredScenarioSources *proposed, BcError *error) {
    /* graph_load_revision resolves review heads from the current database and
     * explicitly skips ReviewDecision records carried by historical edges.
     * A selected historical mapping can therefore use its exact current head,
     * without treating any recorded parent approval as current authorization.
     * Keep the source pools unchanged: adding historical catalog records to
     * active selection would make unrelated mappings selectable again. */
    size_t additional = 0;
    for (size_t i = 0; i < parent->count; ++i) {
        const BcDomainEntry *entry = &parent->entries[i];
        if (!strcmp(entry->namespace_name, "base") && !strcmp(entry->kind, "ReviewDecision") &&
            !bc_domain_graph_find(current, "base", "ReviewDecision", text(entry->value, "id")))
            ++additional;
    }
    if (!additional)
        return BC_OK;
    size_t count = 0, bytes = 0;
    if (additional > SIZE_MAX - proposed->sources.record_count ||
        (count = additional + proposed->sources.record_count) > 320000u ||
        !bc_size_multiply(count, sizeof(*proposed->records), &bytes))
        return bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_CURRENT_REVIEW_LIMIT");
    BcScenarioRecord *records = realloc(proposed->records, bytes);
    if (!records)
        return bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_CURRENT_REVIEW_MEMORY");
    proposed->records = records;
    proposed->sources.records = records;
    for (size_t i = 0; i < parent->count; ++i) {
        const BcDomainEntry *entry = &parent->entries[i];
        if (!strcmp(entry->namespace_name, "base") && !strcmp(entry->kind, "ReviewDecision") &&
            !bc_domain_graph_find(current, "base", "ReviewDecision", text(entry->value, "id")))
            records[proposed->sources.record_count++] = (BcScenarioRecord){entry->kind, entry->value};
    }
    return BC_OK;
}
static BcStatus metadata(BcStore *s, BcScenarioCommandMetadata *out, char ids[3][37], char now[32],
                         char expires[32], BcError *error) {
    BcStatus status = BC_OK;
    for (size_t i = 0; status == BC_OK && i < 3; i++)
        status = bc_api_new_id(ids[i], error);
    time_t expiration = time(NULL) + 900;
    struct tm utc;
    if (status == BC_OK && (!bc_api_timestamp(now) || !gmtime_r(&expiration, &utc) ||
                            !strftime(expires, 32, "%Y-%m-%dT%H:%M:%SZ", &utc)))
        status = bc_api_error(error, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (status == BC_OK)
        *out = (BcScenarioCommandMetadata){.scenario_revision_id = ids[0],
                                           .scenario_id = ids[1],
                                           .preview_id = ids[2],
                                           .created_at = now,
                                           .created_by = s->subject,
                                           .expires_at = expires,
                                           .engine_version = "carbon-c17-0.2.0"};
    return status;
}
static BcStatus replay_response(BcStore *s, const char *project, bool preview, BcApiResponse *out,
                                BcError *error) {
    BcJson value = {0};
    BcStatus status =
        bc_calculation_private_parse(&bc_system_allocator, out->body.data, out->body.len, &value, error);
    yyjson_val *v = yyjson_doc_get_root(value.doc);
    if (!preview)
        v = yyjson_obj_get(v, "scenario_revision");
    BcRecordRef ref = {"base", preview ? "ChangePreview" : "ScenarioRevision", text(v, "id"),
                       text(v, preview ? "preview_hash" : "content_hash"), preview ? "preview" : "record"};
    if (status == BC_OK)
        status = bc_api_scenario_record_access(s, project, &ref, error);
    if (status == BC_OK) {
        out->generated_document = true;
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", ref.hash);
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    bc_json_free(&value);
    return status;
}
BcStatus bc_api_scenario_create(const BcApiConfig *config, BcStore *s, BcSchemaRegistry *schemas,
                                const BcApiRequest *request, const char *project, yyjson_val *body,
                                BcApiResponse *out, BcError *error) {
    BcStatus status = bc_schema_validate(schemas, "base", "ScenarioCreateRequest", body, error);
    char request_hash[65];
    bool replayed = false;
    if (status == BC_OK)
        status = bc_api_replay(s, request, "createScenarioRevision", project, body, request_hash, &replayed,
                               out, error);
    if (status == BC_OK && replayed)
        return replay_response(s, project, false, out, error);
    BcJson current = {0}, parent = {0}, historic_project = {0}, prepared = {0}, result = {0},epd_facts={0},epd_capture={0};
    BcDomainGraph proposed_graph = {0}, parent_graph = {0};
    BcStoredScenarioSources proposed_sources = {0}, base_sources = {0};
    BcStoredRecommendation recommendation = {0};
    if (status == BC_OK)
        status = bc_api_project_guard(s, request, project, true, &current, error);
    if (status == BC_OK)
        status = bc_domain_graph_load(s, schemas, project, yyjson_doc_get_root(current.doc), &proposed_graph,
                                      error);
    if (status == BC_OK)
        status = bc_api_recommendation_load(config, s, schemas, project, body, &proposed_graph,
                                             &recommendation, error);
    if (status == BC_OK && recommendation.context.revision) {
        yyjson_val *snapshots[] = {yyjson_doc_get_root(recommendation.baseline.doc),
                                   yyjson_doc_get_root(recommendation.alternative.doc)};
        for (size_t side = 0; status == BC_OK && side < 2; side++)
            status = bc_domain_graph_add(&proposed_graph, "base", "ScenarioRevision",
                yyjson_obj_get(yyjson_obj_get(snapshots[side], "input_bundle"), "scenario_revision"), false, false, error);
    }
    if (status == BC_OK)
        status = bc_api_scenario_sources(config, &proposed_graph, yyjson_doc_get_root(current.doc), NULL,
                                         &proposed_sources, error);
    yyjson_val *parent_id = yyjson_obj_get(body, "parent_revision_id");
    bool has_parent = yyjson_is_str(parent_id);
    if (status == BC_OK && has_parent) {
        char parent_project[37];
        status = bc_api_record_lookup(s, "base", "ScenarioRevision", yyjson_get_str(parent_id), &parent,
                                      parent_project, error);
        if (status == BC_OK && strcmp(parent_project, project))
            status = bc_api_error(error, BC_INVALID_INPUT, "SCENARIO_PARENT_SCOPE_MISMATCH");
        if (status == BC_OK)
            status = parent_sources(config, s, schemas, project, yyjson_doc_get_root(parent.doc),
                                    &historic_project, &parent_graph, &base_sources, error);
        if (status == BC_OK)
            status = current_parent_reviews(&proposed_graph, &parent_graph, &proposed_sources, error);
        PGresult *preview = NULL;
        const char *p[] = {s->workspace, project, text(body, "expected_preview_hash")};
        if (status == BC_OK)
            status = bc_api_db_query(s,
                                     "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid "
                                     "AND project_id=$2::uuid AND namespace='base' AND kind='ChangePreview' "
                                     "AND content_hash=$3 AND octet_length(raw_bytes)<=16777216 "
                                     "ORDER BY created_at DESC,id DESC LIMIT 1",
                                     3, p, &preview, error);
        if (status == BC_OK && PQntuples(preview) != 1)
            status = bc_api_error(error, BC_INVALID_INPUT, "CHANGE_PREVIEW_NOT_FOUND");
        if (status == BC_OK)
            status = bc_api_generated_bytea_json(preview, 0, 0, &prepared, error);
        PQclear(preview);
    }
    char ids[3][37], now[32], expires[32];
    BcScenarioCommandMetadata command_metadata = {0};
    if (status == BC_OK)
        status = metadata(s, &command_metadata, ids, now, expires, error);
    if(status==BC_OK)status=bc_api_epd_source_facts(config,s,schemas,project,&proposed_sources.sources,&epd_facts,error);
    if(status==BC_OK&&has_parent){
        yyjson_val *pv=yyjson_doc_get_root(prepared.doc);BcRecordRef preview_ref={"base","ChangePreview",text(pv,"id"),text(pv,"preview_hash"),"preview"};
        BcJson captured={0};bool found=false;status=bc_epd_source_capture_read(s,schemas,config->artifacts,project,&preview_ref,&captured,&found,error);
        if(status==BC_OK&&found)status=bc_epd_source_capture_check(s,schemas,config->artifacts,project,yyjson_doc_get_root(captured.doc),error);
        if(status==BC_OK&&!found&&yyjson_arr_size(yyjson_doc_get_root(epd_facts.doc)))status=bc_api_error(error,BC_CONFLICT,"EPD_SOURCE_CAPTURE_REQUIRED");
        bc_json_free(&captured);
    }
    BcScenarioCommandContext context = {.base_sources = has_parent ? &base_sources.sources : NULL,
                                        .proposed_sources = &proposed_sources.sources,
                                        .checked_at = now,
                                        .recommendation = recommendation.context.revision ? &recommendation.context : NULL,
                                        .epd_source_sets=yyjson_doc_get_root(epd_facts.doc)};
    BcScenarioLimits command_limits = private_limits();
    if (status == BC_OK)
        status = has_parent ? bc_scenario_command_commit(&bc_system_allocator, schemas, body,
                                                         yyjson_doc_get_root(prepared.doc), &context,
                                                         &command_metadata, &command_limits, &result, error)
                            : bc_scenario_command_create_baseline(&bc_system_allocator, schemas, body,
                                                                  &context, &command_metadata,
                                                                  &command_limits, &result, error);
    yyjson_val *revision = yyjson_obj_get(yyjson_doc_get_root(result.doc), "scenario_revision");
    BcRecordRef next = {0};
    if (status == BC_OK)
        status = record_put(s, project, "ScenarioRevision", revision, &next, error);
    if (status == BC_OK)
        status = bc_api_scenario_summary_store(s, schemas, project, revision, error);
    if (status == BC_OK)
        status = link_sources(&proposed_graph, &next, error);
    if (status == BC_OK && has_parent)
        status = link_sources(&parent_graph, &next, error);
    if(status==BC_OK)status=bc_api_epd_source_capture(config,s,schemas,project,&proposed_sources.sources,yyjson_doc_get_root(epd_facts.doc),next.id,now,&epd_capture,error);
    if(status==BC_OK)status=bc_epd_source_capture_link(s,project,&next,yyjson_doc_get_root(epd_capture.doc),error);
    if(status==BC_OK)status=bc_api_declared_maintenance_scenario_capture(config,s,schemas,project,&proposed_sources.sources,revision,&next,now,error);
    if (status == BC_OK)
        status = bc_api_scenario_subjects_index(s, project, revision, &proposed_graph,
                                                has_parent ? &parent_graph : NULL, error);
    BcSlot head = {"base", "scenario", text(revision, "scenario_id")};
    BcRecordRef old = {"base", "ScenarioRevision", text(yyjson_doc_get_root(parent.doc), "id"),
                       text(yyjson_doc_get_root(parent.doc), "content_hash"), "record"};
    bool same_branch = has_parent && !strcmp(head.id, text(yyjson_doc_get_root(parent.doc), "scenario_id"));
    if (status == BC_OK)
        status = bc_store_head_cas(s, project, &head, same_branch ? &old : NULL, &next, error);
    if (status == BC_OK)
        status = bc_api_recommendation_publish(s, schemas, project, &current, &proposed_graph,
            &recommendation, yyjson_obj_get(yyjson_doc_get_root(result.doc), "accepted_recommendation_revision"), &next, error);
    if (status == BC_OK)
        status = bc_api_generated_response(schemas, "ScenarioCreationResult", &result, 201, out, error);
    if (status == BC_OK) {
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", next.hash);
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        status = bc_store_idempotency_finish(s, "createScenarioRevision", project, request->idempotency_key,
                                             request_hash, 201, (BcStringView){out->body.data, out->body.len},
                                             error);
    }
    bc_api_scenario_sources_free(&proposed_sources);
    bc_api_scenario_sources_free(&base_sources);
    bc_domain_graph_free(&proposed_graph);
    bc_domain_graph_free(&parent_graph);
    bc_json_free(&current);
    bc_json_free(&parent);
    bc_json_free(&historic_project);
    bc_json_free(&prepared);
    bc_json_free(&result);
    bc_json_free(&epd_facts);bc_json_free(&epd_capture);
    bc_api_recommendation_free(&recommendation);
    return status;
}
BcStatus bc_api_scenario_preview(const BcApiConfig *config, BcStore *s, BcSchemaRegistry *schemas,
                                 const BcApiRequest *request, const char *scenario_id, yyjson_val *body,
                                 BcApiResponse *out, BcError *error) {
    BcStatus status = bc_schema_validate(schemas, "base", "ChangePreviewRequest", body, error);
    const char *p[] = {s->workspace, scenario_id};
    PGresult *heads = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(s,
                                 "SELECT project_id::text FROM carbon.heads WHERE workspace_id=$1::uuid "
                                 "AND namespace='base' AND slot_kind='scenario' AND slot_id=$2::uuid "
                                 "ORDER BY project_id LIMIT 2",
                                 2, p, &heads, error);
    if (status == BC_OK && PQntuples(heads) != 1)
        status = bc_api_error(error, PQntuples(heads) ? BC_CONFLICT : BC_INVALID_INPUT,
                              PQntuples(heads) ? "SCENARIO_SCOPE_AMBIGUOUS" : "SCENARIO_NOT_FOUND");
    char project[37] = {0}, request_hash[65];
    if (status == BC_OK)
        (void)snprintf(project, sizeof(project), "%s", PQgetvalue(heads, 0, 0));
    PQclear(heads);
    bool replayed = false;
    if (status == BC_OK)
        status = bc_api_replay(s, request, "previewScenarioChange", scenario_id, body, request_hash,
                               &replayed, out, error);
    if (status == BC_OK && replayed)
        return replay_response(s, project, true, out, error);
    const char *lock_parameters[] = {s->workspace, project};
    PGresult *lock = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(s,
                                 "SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid AND "
                                 "project_id=$2::uuid AND namespace='base' AND slot_kind='project' "
                                 "AND slot_id=$2::uuid FOR UPDATE",
                                 2, lock_parameters, &lock, error);
    if (status == BC_OK && PQntuples(lock) != 1)
        status = bc_api_error(error, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(lock);
    BcJson parent = {0}, current = {0}, historic_project = {0}, result = {0},epd_facts={0},epd_capture={0};
    BcString parent_bytes = {0};
    BcSlot scenario_slot = {"base", "scenario", scenario_id};
    if (status == BC_OK)
        status = bc_store_head_get(s, project, &scenario_slot, &parent_bytes, error);
    if (status == BC_OK)
        status = bc_calculation_private_parse(&bc_system_allocator, parent_bytes.data, parent_bytes.len,
                                              &parent, error);
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", text(yyjson_doc_get_root(parent.doc), "content_hash"));
    if (status == BC_OK && (!request->if_match || !*request->if_match))
        status = bc_api_error(error, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (status == BC_OK && strcmp(request->if_match, etag))
        status = bc_api_error(error, BC_CONFLICT, "IF_MATCH_FAILED");
    if (status == BC_OK)
        status = bc_api_get_project(s, project, &current, error);
    if (status == BC_OK && strcmp(text(yyjson_doc_get_root(current.doc), "status"), "active"))
        status = bc_api_error(error, BC_CONFLICT, "PROJECT_NOT_ACTIVE");
    BcDomainGraph proposed_graph = {0}, parent_graph = {0};
    BcStoredScenarioSources proposed_sources = {0}, base_sources = {0};
    if (status == BC_OK)
        status = bc_domain_graph_load(s, schemas, project, yyjson_doc_get_root(current.doc), &proposed_graph,
                                      error);
    if (status == BC_OK)
        status = bc_api_scenario_sources(config, &proposed_graph, yyjson_doc_get_root(current.doc), NULL,
                                         &proposed_sources, error);
    if (status == BC_OK)
        status = parent_sources(config, s, schemas, project, yyjson_doc_get_root(parent.doc),
                                &historic_project, &parent_graph, &base_sources, error);
    if (status == BC_OK)
        status = current_parent_reviews(&proposed_graph, &parent_graph, &proposed_sources, error);
    char ids[3][37], now[32], expires[32];
    BcScenarioCommandMetadata command_metadata = {0};
    if (status == BC_OK)
        status = metadata(s, &command_metadata, ids, now, expires, error);
    if(status==BC_OK)status=bc_api_epd_source_facts(config,s,schemas,project,&proposed_sources.sources,&epd_facts,error);
    BcScenarioCommandContext context = {.base_sources = &base_sources.sources,
                                        .proposed_sources = &proposed_sources.sources,
                                        .checked_at = now,.epd_source_sets=yyjson_doc_get_root(epd_facts.doc)};
    BcScenarioLimits command_limits = private_limits();
    if (status == BC_OK)
        status = bc_scenario_command_preview(&bc_system_allocator, schemas, body, &context, &command_metadata,
                                             &command_limits, &result, error);
    BcRecordRef ref = {0};
    if (status == BC_OK)
        status = record_put(s, project, "ChangePreview", yyjson_doc_get_root(result.doc), &ref, error);
    if (status == BC_OK)
        status = link_sources(&proposed_graph, &ref, error);
    if (status == BC_OK)
        status = link_sources(&parent_graph, &ref, error);
    if(status==BC_OK)status=bc_api_epd_source_capture(config,s,schemas,project,&proposed_sources.sources,yyjson_doc_get_root(epd_facts.doc),ref.id,now,&epd_capture,error);
    if(status==BC_OK)status=bc_epd_source_capture_link(s,project,&ref,yyjson_doc_get_root(epd_capture.doc),error);
    if(status==BC_OK)status=bc_api_physical_preview_publish(config,s,schemas,project,body,yyjson_doc_get_root(result.doc),&context,&command_metadata,error);
    if (status == BC_OK)
        status = bc_api_generated_response(schemas, "ChangePreview", &result, 201, out, error);
    if (status == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        status = bc_store_idempotency_finish(s, "previewScenarioChange", scenario_id,
                                             request->idempotency_key, request_hash, 201,
                                             (BcStringView){out->body.data, out->body.len}, error);
    }
    bc_api_scenario_sources_free(&proposed_sources);
    bc_api_scenario_sources_free(&base_sources);
    bc_domain_graph_free(&proposed_graph);
    bc_domain_graph_free(&parent_graph);
    bc_json_free(&current);
    bc_json_free(&parent);
    bc_json_free(&historic_project);
    bc_json_free(&result);
    bc_json_free(&epd_facts);bc_json_free(&epd_capture);
    bc_string_free(&parent_bytes);
    return status;
}
