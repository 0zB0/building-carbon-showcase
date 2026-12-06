#include "scenario_store.h"
#include "physical_sources.h"
#include "bc/declared_maintenance_store.h"
#include "bc/average_replacement_store.h"
#include "bc/average_v2_store.h"
#include "bc/average_v2_application.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *text(yyjson_val *v, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(v, key));
    return value ? value : "";
}
static int compare_ids(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}
static BcStatus active_model(BcDomainGraph *graph, yyjson_val *project, yyjson_val **model, BcError *error) {
    *model = NULL;
    const char *parameters[] = {graph->store->workspace, graph->project_id, text(project, "id"),
                                text(project, "content_hash")};
    PGresult *rows = NULL;
    BcStatus status = bc_api_db_query(
        graph->store,
        "SELECT target_namespace,target_kind,target_id::text,target_hash FROM carbon.record_edges "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' "
        "AND source_kind='Project' AND source_id=$3::uuid AND source_hash=$4 AND relation='active_model'",
        4, parameters, &rows, error);
    if (status == BC_OK && PQntuples(rows) > 1)
        status = bc_api_error(error, BC_STORAGE_FAILURE, "ACTIVE_MODEL_PIN_AMBIGUOUS");
    if (status == BC_OK && PQntuples(rows) == 1) {
        const BcDomainEntry *entry = bc_domain_graph_find(graph, PQgetvalue(rows, 0, 0),
                                                          PQgetvalue(rows, 0, 1), PQgetvalue(rows, 0, 2));
        if (strcmp(PQgetvalue(rows, 0, 0), "base") || strcmp(PQgetvalue(rows, 0, 1), "ModelRevision") ||
            !entry || strcmp(entry->hash, PQgetvalue(rows, 0, 3)))
            status = bc_api_error(error, BC_STORAGE_FAILURE, "ACTIVE_MODEL_PIN_UNRESOLVED");
        else
            *model = entry->value;
    }
    PQclear(rows);
    return status;
}
void bc_api_scenario_sources_free(BcStoredScenarioSources *s) {
    if (s) {
        bc_average_v2_application_free(s->average_v2_application);
        bc_average_v2_store_bindings_close(s->average_v2_reader);
        bc_json_free(&s->average_v2_binding_refs);
        free(s->records);
        bc_json_free(&s->artifacts);
        bc_json_free(&s->physical_facts);
        bc_json_free(&s->maintenance_bindings);
        bc_json_free(&s->average_bindings);
        memset(s, 0, sizeof(*s));
    }
}
static BcStatus scenario_sources(const BcApiConfig *config, BcDomainGraph *graph, yyjson_val *project,
                                 yyjson_val *scenario, bool numeric_v2_application,
                                 BcStoredScenarioSources *out, BcError *error) {
    memset(out, 0, sizeof(*out));
    for(size_t i=0;i<graph->count;i++)
        if(!strcmp(graph->entries[i].namespace_name,"base")&&!strcmp(graph->entries[i].kind,"LifecyclePlan")){
            BcStatus st=bc_api_override_sources_load(config,graph->store,graph->schemas,graph->project_id,graph->entries[i].value,graph,error);
            if(st!=BC_OK)return st;
        }
    out->records = calloc(graph->count ? graph->count : 1, sizeof(*out->records));
    const char **ids = calloc(graph->count ? graph->count : 1, sizeof(*ids));
    if (!out->records || !ids) {
        free(ids);
        bc_api_scenario_sources_free(out);
        return bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_SOURCES_MEMORY");
    }
    BcStatus status = BC_OK;
    size_t count = 0, source_count = 0;
    const BcDomainEntry *profile = bc_domain_graph_find(graph, "base", "MethodologyProfileRevision",
                                                        text(project, "methodology_profile_revision_id"));
    yyjson_val *model = NULL;
    if (!profile)
        status = bc_api_error(error, BC_INVALID_INPUT, "SCENARIO_PROFILE_NOT_FOUND");
    if (status == BC_OK)
        status = active_model(graph, project, &model, error);
    for (size_t i = 0; status == BC_OK && i < graph->count; i++) {
        const BcDomainEntry *entry = &graph->entries[i];
        if (strcmp(entry->namespace_name, "base"))
            continue;
        out->records[count++] = (BcScenarioRecord){entry->kind, entry->value};
        if (!strcmp(entry->kind, "Evidence")) {
            const char *id = text(entry->value, "source_document_id");
            if (!bc_api_identifier(id))
                status = bc_api_error(error, BC_INVALID_INPUT, "SOURCE_ARTIFACT_ID_INVALID");
            else
                ids[source_count++] = id;
        }
    }
    if(status==BC_OK){
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *plans=d?yyjson_mut_arr(d):NULL;
        if(d)yyjson_mut_doc_set_root(d,plans);
        if(!plans)status=bc_api_error(error,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
        for(size_t i=0;status==BC_OK&&i<graph->count;i++)if(!strcmp(graph->entries[i].namespace_name,"base")&&!strcmp(graph->entries[i].kind,"TransportPlan"))
            if(!yyjson_mut_arr_append(plans,yyjson_val_mut_copy(d,graph->entries[i].value)))status=bc_api_error(error,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
        BcString raw={0};BcJson values={0};
        if(status==BC_OK&&yyjson_mut_arr_size(plans))status=bc_api_serialize(d,&raw,error);
        if(status==BC_OK&&raw.data)status=bc_calculation_private_parse(&bc_system_allocator,raw.data,raw.len,&values,error);
        if(status==BC_OK&&values.doc)status=bc_api_physical_sources_facts(config,graph->store,graph->schemas,graph->project_id,yyjson_doc_get_root(values.doc),&out->physical_facts,error);
        bc_string_free(&raw);bc_json_free(&values);yyjson_mut_doc_free(d);
    }
    if(status==BC_OK){
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *plans=d?yyjson_mut_arr(d):NULL;
        if(d)yyjson_mut_doc_set_root(d,plans);
        if(!plans)status=bc_api_error(error,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
        for(size_t i=0;status==BC_OK&&i<graph->count;i++)if(!strcmp(graph->entries[i].namespace_name,"base")&&
            !strcmp(graph->entries[i].kind,"RevisionedResource")&&!strcmp(text(graph->entries[i].value,"resource_type"),"lifecycle_plan"))
            if(!yyjson_mut_arr_append(plans,yyjson_val_mut_copy(d,graph->entries[i].value)))status=bc_api_error(error,BC_OUT_OF_MEMORY,"MAINTENANCE_MEMORY");
        BcString raw={0};BcJson values={0};
        if(status==BC_OK&&yyjson_mut_arr_size(plans))status=bc_api_serialize(d,&raw,error);
        if(status==BC_OK&&raw.data)status=bc_json_parse(&bc_system_allocator,raw.data,raw.len,NULL,&values,error);
        if(status==BC_OK&&values.doc)status=bc_declared_maintenance_bindings_load(graph->store,graph->schemas,config->artifacts,
            graph->project_id,yyjson_doc_get_root(values.doc),&out->maintenance_bindings,error);
        if(status==BC_OK&&values.doc)status=bc_average_replacement_bindings_load(graph->store,graph->schemas,config->artifacts,
            graph->project_id,yyjson_doc_get_root(values.doc),&out->average_bindings,error);
        bc_string_free(&raw);bc_json_free(&values);yyjson_mut_doc_free(d);
    }
    for(size_t i=0;status==BC_OK&&i<graph->count;i++)
        if(!strcmp(graph->entries[i].namespace_name,"base")&&!strcmp(graph->entries[i].kind,"LifecyclePlan"))
            status=bc_api_override_sources_access(config,graph->store,graph->schemas,graph->project_id,graph->entries[i].value,error);
    qsort(ids, source_count, sizeof(*ids), compare_ids);
    size_t unique = 0;
    for (size_t i = 0; i < source_count; i++)
        if (!i || strcmp(ids[i], ids[i - 1]))
            ids[unique++] = ids[i];
    if (unique > 20000)
        status = bc_api_error(error, BC_RESOURCE_LIMIT, "SCENARIO_SOURCE_ARTIFACT_LIMIT");
    char *array = status == BC_OK ? malloc(unique * 37 + 3) : NULL;
    if (status == BC_OK && !array)
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_SOURCES_MEMORY");
    if (status == BC_OK) {
        size_t used = 0;
        array[used++] = '{';
        for (size_t i = 0; i < unique; i++) {
            if (i)
                array[used++] = ',';
            memcpy(array + used, ids[i], 36);
            used += 36;
        }
        array[used++] = '}';
        array[used] = 0;
    }
    BcStore *store = graph->store;
    const char *parameters[] = {store->workspace, graph->project_id, array, store->issuer, store->subject};
    PGresult *rows = NULL;
    if (status == BC_OK)
        status = bc_api_db_query(
            store,
            "WITH grants AS MATERIALIZED (SELECT artifact_id FROM carbon.artifact_grants WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$4 AND actor_sub=$5 AND "
            "active FOR SHARE) SELECT a.id::text,a.sha256,a.byte_length::text,a.media_type,a.redistribution "
            "FROM carbon.artifacts a WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND "
            "a.id=ANY($3::uuid[]) AND (a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM "
            "grants g WHERE g.artifact_id=a.id)) ORDER BY a.id",
            5, parameters, &rows, error);
    if (status == BC_OK && (size_t)PQntuples(rows) != unique)
        status = bc_api_error(error, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    yyjson_mut_doc *doc = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_arr(doc) : NULL;
    if (status == BC_OK && (!doc || !root))
        status = bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_SOURCES_MEMORY");
    if (doc)
        yyjson_mut_doc_set_root(doc, root);
    for (int i = 0; status == BC_OK && i < PQntuples(rows); i++) {
        BcArtifact artifact = {0};
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", PQgetvalue(rows, i, 1));
        artifact.byte_length = strtoull(PQgetvalue(rows, i, 2), NULL, 10);
        int fd = -1;
        if (!config->artifacts)
            status = bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
        else
            status = bc_artifact_open_verified(config->artifacts, &artifact, &fd, error);
        if (fd >= 0)
            (void)close(fd);
        yyjson_mut_val *item = yyjson_mut_obj(doc);
        bool ok = item && bc_api_put_string(doc, item, "artifact_id", PQgetvalue(rows, i, 0)) &&
                  bc_api_put_string(doc, item, "content_hash", artifact.sha256) &&
                  bc_api_put_string(doc, item, "media_type", PQgetvalue(rows, i, 3)) &&
                  bc_api_put_string(doc, item, "redistribution", PQgetvalue(rows, i, 4)) &&
                  yyjson_mut_arr_append(root, item);
        if (status == BC_OK && !ok)
            status = bc_api_error(error, BC_OUT_OF_MEMORY, "SCENARIO_SOURCES_MEMORY");
    }
    BcString bytes = {0};
    if (status == BC_OK)
        status = bc_api_serialize(doc, &bytes, error);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &out->artifacts, error);
    if (status == BC_OK)
        out->sources = (BcScenarioSources){.project_revision = project,
                                           .methodology_profile = profile->value,
                                           .scenario_revision = scenario,
                                           .records = out->records,
                                           .record_count = count,
                                           .source_artifacts = yyjson_doc_get_root(out->artifacts.doc),
                                           .active_model_revision = model,
                                           .physical_source_facts=yyjson_obj_get(yyjson_doc_get_root(out->physical_facts.doc),"anchor_facts"),
                                           .maintenance_bindings=yyjson_doc_get_root(out->maintenance_bindings.doc),
                                           .average_bindings=yyjson_doc_get_root(out->average_bindings.doc)};
    if (status == BC_OK && numeric_v2_application && bc_average_v2_profile(profile->value)) {
        yyjson_val *resource = NULL;
        for (size_t i = 0; i < count; ++i)
            if (!strcmp(out->records[i].definition, "RevisionedResource") &&
                !strcmp(text(out->records[i].value, "resource_type"), "lifecycle_plan")) {
                if (resource) {
                    status = bc_api_error(error, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_AMBIGUOUS");
                    break;
                }
                resource = out->records[i].value;
            }
        /* Missing lifecycle input remains an ordinary incomplete source state;
         * no latest Resource or synthetic plan is invented for the new loader. */
        if (status == BC_OK && resource)
            status = bc_average_v2_store_application_load(graph->store, graph->schemas, config->artifacts,
                graph->project_id, profile->value, resource, true, NULL,
                &out->average_v2_reader, &out->average_v2_application, &out->average_v2_binding_refs, error);
        if (status == BC_OK)
            out->sources.average_v2_application = out->average_v2_application;
    }
    bc_string_free(&bytes);
    yyjson_mut_doc_free(doc);
    PQclear(rows);
    free(array);
    free(ids);
    if (status != BC_OK)
        bc_api_scenario_sources_free(out);
    return status;
}
BcStatus bc_api_scenario_sources(const BcApiConfig *config, BcDomainGraph *graph, yyjson_val *project,
                                 yyjson_val *scenario, BcStoredScenarioSources *out, BcError *error) {
    return scenario_sources(config, graph, project, scenario, true, out, error);
}
BcStatus bc_api_scenario_factual_sources(const BcApiConfig *config, BcDomainGraph *graph,
                                         yyjson_val *project, BcStoredScenarioSources *out,
                                         BcError *error) {
    /* Plan/model/binding admission derives one genuine initial source anchor.
     * It has no numeric snapshot and does not apply existing period factors.
     * All ordinary factual/review/artifact guards above remain shared. */
    return scenario_sources(config, graph, project, NULL, false, out, error);
}
