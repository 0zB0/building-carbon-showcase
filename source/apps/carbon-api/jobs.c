#include "bc/jobs.h"
#include "bc/base_import_jobs.h"
#include "bc/calculation_jobs.h"
#include "internal.h"
#include "reports.h"
#include "whole_life_imports.h"
#include <stdio.h>
#include <string.h>

BcStatus bc_api_job_access(BcStore *store, const char *id, char project[37], BcError *error) {
    const char *parameters[] = {store->workspace, id, store->issuer, store->subject};
    PGresult *target = NULL;
    BcStatus status = bc_api_db_query(
        store,
        "WITH grants AS MATERIALIZED (SELECT project_id,artifact_id FROM carbon.artifact_grants "
        "WHERE workspace_id=$1::uuid AND actor_iss=$3 AND actor_sub=$4 AND active FOR SHARE) "
        "SELECT j.project_id::text,NOT EXISTS(SELECT 1 FROM carbon.job_artifacts f WHERE "
        "(f.workspace_id,f.project_id,f.job_id)=(j.workspace_id,j.project_id,j.id) AND f.role='source' "
        "AND NOT EXISTS(SELECT 1 FROM carbon.artifacts a WHERE a.workspace_id=f.workspace_id AND "
        "a.project_id=f.project_id AND a.sha256=f.sha256 AND a.byte_length=f.byte_length AND "
        "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE "
        "g.project_id=a.project_id AND g.artifact_id=a.id)))),j.kind FROM carbon.jobs j "
        "WHERE j.workspace_id=$1::uuid AND j.id=$2::uuid ORDER BY j.project_id LIMIT 2",
        4, parameters, &target, error);
    if (status == BC_OK && PQntuples(target) != 1)
        status = bc_api_error(error, PQntuples(target) ? BC_CONFLICT : BC_INVALID_INPUT,
                              PQntuples(target) ? "JOB_ID_AMBIGUOUS" : "JOB_NOT_FOUND");
    if (status == BC_OK && strcmp(PQgetvalue(target, 0, 1), "t"))
        status = bc_api_error(error, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    if (status == BC_OK)
        (void)snprintf(project, 37, "%s", PQgetvalue(target, 0, 0));
    if (status == BC_OK) {
        const char *kind = PQgetvalue(target, 0, 2);
        if (!strcmp(kind, "mapping_preview") || !strcmp(kind, "mapping_commit"))
            status = bc_api_mapping_job_access(store, project, id, error);
        else if (!strcmp(kind, "calculation") || !strcmp(kind, "whole_life_calculation"))
            status = bc_calculation_job_access(store, id, error);
        else if (!strcmp(kind, "report"))
            status = bc_api_report_job_access(store, id, project, error);
        else if (!strcmp(kind, "import_prepare") || !strcmp(kind, "import_commit"))
            status = bc_base_import_job_access(store, id, error);
        else if (!strcmp(kind, "quantity_prepare"))
            status = bc_api_quantity_job_access(store, project, id, error);
        else if (!strcmp(kind, "whole_life_import_prepare"))
            status = bc_whole_life_import_job_access(store, id, error);
        else
            status = bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "JOB_KIND_ACCESS_UNAVAILABLE");
    }
    PQclear(target);
    return status;
}
BcStatus bc_api_job(BcStore *store, BcSchemaRegistry *schemas, const BcApiRequest *request, const char *id,
                    yyjson_val *body, BcApiResponse *out, BcError *error) {
    BcStatus status = bc_api_job_access(store, id, out->authorized_project, error);
    BcJobsRequest command = {.operation = !strcmp(request->method, "POST")   ? BC_JOB_CANCEL
                                          : strstr(request->path, "/events") ? BC_JOB_EVENTS
                                                                             : BC_JOB_READ,
                             .job_id = id,
                             .idempotency_key = request->idempotency_key,
                             .last_event_id = request->last_event_id,
                             .body = body,
                             .event_limit = 100};
    BcJobsResponse response = {0};
    if (status == BC_OK)
        status = bc_jobs_handle(store, schemas, &command, &response, error);
    if (status == BC_OK && command.operation == BC_JOB_EVENTS) {
        out->body = response.event_stream;
        response.event_stream = (BcString){0};
        out->status = 200;
        strcpy(out->content_type, "text/event-stream");
    } else if (status == BC_OK) {
        status =
            bc_api_json_response(schemas, command.operation == BC_JOB_READ ? "Job" : "CancellationAccepted",
                                 &response.body, response.status, out, error);
        if (status == BC_OK && response.etag[0])
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", response.etag);
        if (status == BC_OK && response.location[0])
            (void)snprintf(out->location, sizeof(out->location), "%s", response.location);
    }
    bc_jobs_response_free(&response);
    return status;
}
