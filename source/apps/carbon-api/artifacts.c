#include "internal.h"
#include "reports.h"
#include "report_custody.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

BcStatus bc_api_artifact_content(const BcApiConfig *cfg, BcStore *s, const char *id, BcApiResponse *out,
                                 BcError *e) {
    if (!bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "ARTIFACT_NOT_FOUND");
    const char *p[] = {s->workspace, id, s->issuer, s->subject};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "SELECT a.sha256,a.byte_length,a.media_type,a.parent_kind FROM carbon.artifacts a "
        "JOIN carbon.records parent ON "
        "(parent.workspace_id,parent.project_id,parent.namespace,parent.kind,parent.id)="
        "(a.workspace_id,a.project_id,a.parent_namespace,a.parent_kind,a.parent_id) "
        "WHERE a.workspace_id=$1::uuid AND a.id=$2::uuid AND (a.visibility='workspace_members' OR EXISTS "
        "(SELECT 1 FROM carbon.artifact_grants g WHERE (g.workspace_id,g.project_id,g.artifact_id)="
        "(a.workspace_id,a.project_id,a.id) AND g.actor_iss=$3 AND g.actor_sub=$4 AND g.active))",
        4, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "ARTIFACT_NOT_FOUND");
    if (st == BC_OK && !strcmp(PQgetvalue(r, 0, 3), "ReportPublicationIndex"))
        st = bc_api_report_artifact_access(s, cfg->artifacts, id, e);
    if (st == BC_OK && !cfg->artifacts)
        st = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    BcArtifact artifact = {0};
    if (st == BC_OK) {
        const char *hash = PQgetvalue(r, 0, 0), *length = PQgetvalue(r, 0, 1);
        char *end = NULL;
        errno = 0;
        unsigned long long size = strtoull(length, &end, 10);
        if (strlen(hash) != 64 || errno || !end || *end || size > 256u * 1024u * 1024u)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "ARTIFACT_DOWNLOAD_LIMIT");
        else {
            strcpy(artifact.sha256, hash);
            artifact.byte_length = (uint64_t)size;
            st = bc_artifact_open_verified(cfg->artifacts, &artifact, &out->artifact_fd, e);
            if (st == BC_OK) {
                out->has_artifact_fd = true;
                out->artifact_length = artifact.byte_length;
                out->status = 200;
                const char *media = PQgetvalue(r, 0, 2);
                const char *safe[] = {"application/pdf", "application/json", "application/octet-stream",
                                      "text/csv",        "text/plain",       "image/png",
                                      "image/jpeg", "application/xml", "text/xml",
                                      "application/vnd.building-carbon.inventory+json", RW_CUSTODY_MEDIA};
                strcpy(out->content_type, "application/octet-stream");
                for (size_t i = 0; i < sizeof(safe) / sizeof(safe[0]); i++)
                    if (!strcmp(media, safe[i]))
                        strcpy(out->content_type, media);
                (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", artifact.sha256);
                (void)snprintf(out->content_disposition, sizeof(out->content_disposition),
                               "attachment; filename=\"artifact-%s\"", id);
            }
        }
    }
    PQclear(r);
    return st;
}
