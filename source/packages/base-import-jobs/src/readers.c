#include "internal.h"
#include <stdio.h>
#include <string.h>

BcStatus bc_base_import_job_access(BcStore *s, const char *job, BcError *e) {
    if (!s || !bi_id(job))
        return bi_error(e, BC_INVALID_INPUT, "JOB_ID_INVALID");
    const char *p[] = {s->workspace, job};
    PGresult *r = NULL;
    BcStatus status = bi_sql(s,
                             "SELECT j.project_id::text,j.kind,coalesce(i.import_id,c.import_id)::text FROM "
                             "carbon.jobs j LEFT JOIN carbon.base_import_intents i "
                             "ON(i.workspace_id,i.project_id,i.prepare_job_id)=(j.workspace_id,j.project_id,"
                             "j.id) LEFT JOIN carbon.base_import_commits c "
                             "ON(c.workspace_id,c.project_id,c.job_id)=(j.workspace_id,j.project_id,j.id) "
                             "WHERE j.workspace_id=$1::uuid AND j.id=$2::uuid AND j.kind "
                             "IN('import_prepare','import_commit') ORDER BY j.project_id LIMIT 2",
                             2, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) > 1)
        status = bi_error(e, BC_CONFLICT, "JOB_ID_AMBIGUOUS");
    if (status == BC_OK && PQntuples(r) == 1) {
        if (PQgetisnull(r, 0, 2))
            status = bi_error(e, BC_STORAGE_FAILURE, "IMPORT_JOB_BINDING_MISSING");
        else
            status = bi_sources_acl(s, PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 2), e);
    }
    PQclear(r);
    return status;
}
BcStatus bc_base_import_record_access(BcStore *s, const char *project, const char *kind, const char *id,
                                      BcError *e) {
    if (strcmp(kind, "ImportPreview") && strcmp(kind, "DatasetManifest") &&
        strcmp(kind, "SourceImportIntent"))
        return BC_OK;
    if (!bi_id(project) || !bi_id(id))
        return bi_error(e, BC_INVALID_INPUT, "IMPORT_RECORD_ARGUMENT");
    const char *p[] = {s->workspace, project, id, kind};
    PGresult *r = NULL;
    BcStatus status =
        bi_sql(s,
               "SELECT i.import_id::text FROM carbon.base_import_intents i LEFT JOIN "
               "carbon.base_import_receipts c USING(workspace_id,project_id,import_id) WHERE "
               "i.workspace_id=$1::uuid AND i.project_id=$2::uuid AND (($4 "
               "IN('ImportPreview','SourceImportIntent') AND i.import_id=$3::uuid) OR ($4='DatasetManifest' "
               "AND (i.prepared_revision_id=$3::uuid OR c.dataset_revision_id=$3::uuid))) LIMIT 2",
               4, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) > 1)
        status = bi_error(e, BC_CONFLICT, "IMPORT_RECORD_AMBIGUOUS");
    if (status == BC_OK && PQntuples(r) == 1)
        status = bi_sources_acl(s, project, PQgetvalue(r, 0, 0), e);
    PQclear(r);
    return status;
}
BcStatus bc_base_import_preview(BcStore *s, BcSchemaRegistry *schemas, const char *import, BcJson *out,
                                char project[37], BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (project)
        project[0] = 0;
    if (!s || !schemas || !bi_id(import) || !out || !project)
        return bi_error(e, BC_INVALID_INPUT, "IMPORT_PREVIEW_ARGUMENT");
    const char *p[] = {s->workspace, import};
    PGresult *r = NULL;
    BcStatus status = bi_sql(
        s,
        "SELECT "
        "i.project_id::text,r.raw_bytes,p.preview_hash,i.expires_at>clock_timestamp(),c.dataset_revision_id::"
        "text,c.dataset_hash FROM carbon.base_import_intents i JOIN carbon.projects project "
        "ON(project.workspace_id,project.id)=(i.workspace_id,i.project_id) AND NOT project.archived LEFT "
        "JOIN carbon.base_import_prepares p "
        "ON(p.workspace_id,p.project_id,p.import_id)=(i.workspace_id,i.project_id,i.import_id) LEFT JOIN "
        "carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(p.workspace_id,p.project_id,"
        "'base','ImportPreview',p.import_id,p.preview_hash) LEFT JOIN carbon.base_import_receipts c "
        "ON(c.workspace_id,c.project_id,c.import_id)=(i.workspace_id,i.project_id,i.import_id) WHERE "
        "i.workspace_id=$1::uuid AND i.import_id=$2::uuid ORDER BY i.project_id LIMIT 2",
        2, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
    if (status == BC_OK)
        status = bi_sources_acl(s, PQgetvalue(r, 0, 0), import, e);
    if (status == BC_OK && PQgetisnull(r, 0, 1))
        status = bi_error(e, BC_CONFLICT, "IMPORT_NOT_PREPARED");
    BcJson stored = {0};
    if (status == BC_OK)
        status = bi_bytea(s, r, 0, 1, &stored, e);
    yyjson_val *v = yyjson_doc_get_root(stored.doc);
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "preview", hash, e);
    if (status == BC_OK && (strcmp(hash, PQgetvalue(r, 0, 2)) || strcmp(hash, bi_text(v, "preview_hash"))))
        status = bi_error(e, BC_STORAGE_FAILURE, "IMPORT_PREVIEW_INTEGRITY");
    bool committed = status == BC_OK && !PQgetisnull(r, 0, 4),
         expired = status == BC_OK && strcmp(PQgetvalue(r, 0, 3), "t");
    if (status == BC_OK && (committed || expired)) {
        yyjson_mut_doc *d = bi_doc(s->allocator);
        yyjson_mut_val *root = d ? yyjson_val_mut_copy(d, v) : NULL;
        bool ok = root &&
                  yyjson_mut_obj_put(root, yyjson_mut_str(d, "state"),
                                     yyjson_mut_str(d, committed ? "committed" : "expired")) &&
                  yyjson_mut_obj_put(root, yyjson_mut_str(d, "committable"), yyjson_mut_bool(d, false));
        if (committed) {
            yyjson_mut_val *pin = d ? yyjson_mut_obj(d) : NULL;
            ok = ok && pin && bi_string(d, pin, "id", PQgetvalue(r, 0, 4)) &&
                 bi_string(d, pin, "content_hash", PQgetvalue(r, 0, 5)) &&
                 yyjson_mut_obj_put(root, yyjson_mut_str(d, "dataset_revision_ref"), pin);
        }
        status = ok ? bi_seal(s->allocator, d, root, "preview_hash", "preview", out, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        yyjson_mut_doc_free(d);
    } else if (status == BC_OK) {
        *out = stored;
        stored = (BcJson){0};
    }
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "ImportPreview", yyjson_doc_get_root(out->doc), e);
    if (status == BC_OK)
        (void)snprintf(project, 37, "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    bc_json_free(&stored);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
