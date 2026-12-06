#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static BcStatus closure(BcStore *s, const char *project, BcError *e) {
    const char *p[] = {s->workspace, project};
    PGresult *r = NULL;
    const char *sql =
        "WITH RECURSIVE active(namespace,kind,id,content_hash) AS (SELECT "
        "namespace,record_kind,record_id,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND "
        "project_id=$2::uuid AND ((namespace='base' AND(slot_kind='project' OR slot_kind='mapping' OR "
        "slot_kind LIKE 'resource.%')) OR(namespace='quantity' AND slot_kind='inventory')) UNION SELECT "
        "e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN active a "
        "ON(a.namespace,a.kind,a.id,a.content_hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_"
        "hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid), selected AS (SELECT * FROM active "
        "UNION SELECT r.namespace,r.kind,r.id,r.content_hash FROM carbon.heads h JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,"
        "h.namespace,h.record_kind,h.record_id,h.content_hash) JOIN carbon.record_edges e "
        "ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)=(r."
        "workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) JOIN active a "
        "ON(a.namespace,a.kind,a.id,a.content_hash)=(e.target_namespace,e.target_kind,e.target_id,e.target_"
        "hash) WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND "
        "h.slot_kind LIKE 'review.%' AND e.relation='subject') SELECT "
        "count(*),coalesce(sum(octet_length(r.raw_bytes)),0),(SELECT count(*) FROM carbon.record_edges e "
        "JOIN selected a "
        "ON(a.namespace,a.kind,a.id,a.content_hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_"
        "hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid) FROM selected a JOIN carbon.records "
        "r ON(r.namespace,r.kind,r.id,r.content_hash)=(a.namespace,a.kind,a.id,a.content_hash) WHERE "
        "r.workspace_id=$1::uuid AND r.project_id=$2::uuid";
    BcStatus status = bi_sql(s, sql, 2, p, NULL, NULL, &r, e);
    if (status == BC_OK && (PQntuples(r) != 1 || strtoull(PQgetvalue(r, 0, 0), NULL, 10) > 160000 ||
                            strtoull(PQgetvalue(r, 0, 1), NULL, 10) > 160u * 1024u * 1024u ||
                            strtoull(PQgetvalue(r, 0, 2), NULL, 10) > 2000000))
        status = bi_error(e, BC_RESOURCE_LIMIT, "DOMAIN_CLOSURE_LIMIT");
    PQclear(r);
    return status;
}
static BcStatus accepted(BcStore *s, BcSchemaRegistry *schemas, yyjson_val *prepared, yyjson_val *m,
                         BcJson *out, BcError *e) {
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, prepared) : NULL;
    bool ok = v &&
              yyjson_mut_obj_put(v, yyjson_mut_str(d, "id"),
                                 yyjson_mut_strcpy(d, bi_text(m, "accepted_revision_id"))) &&
              yyjson_mut_obj_put(v, yyjson_mut_str(d, "state"), yyjson_mut_str(d, "accepted")) &&
              yyjson_mut_obj_put(v, yyjson_mut_str(d, "version"), yyjson_mut_str(d, "1-accepted")) &&
              yyjson_mut_obj_put(v, yyjson_mut_str(d, "created_at"),
                                 yyjson_mut_strcpy(d, bi_text(m, "committed_at"))) &&
              yyjson_mut_obj_put(v, yyjson_mut_str(d, "created_by"), yyjson_mut_strcpy(d, s->subject));
    BcStatus status = ok ? bi_seal(s->allocator, d, v, "content_hash", "record", out, e)
                         : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "DatasetManifest", yyjson_doc_get_root(out->doc), e);
    yyjson_mut_doc_free(d);
    return status;
}
typedef struct {
    const char *id, *hash;
} Pin;
static int order(const void *a, const void *b) {
    return strcmp(((const Pin *)a)->id, ((const Pin *)b)->id);
}
static BcStatus project_next(BcStore *s, BcSchemaRegistry *schemas, yyjson_val *old, yyjson_val *dataset,
                             yyjson_val *metadata, BcJson *out, BcError *e) {
    yyjson_val *active = get(old, "active_dataset_revision_refs");
    size_t count = yyjson_arr_size(active);
    if (!yyjson_is_arr(active) || count >= 10000)
        return bi_error(e, BC_RESOURCE_LIMIT, "ACTIVE_DATASET_LIMIT");
    Pin *pins = bc_alloc(s->allocator, (count + 1) * sizeof(*pins));
    if (!pins)
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_arr_iter it = yyjson_arr_iter_with(active);
    yyjson_val *v;
    size_t n = 0;
    while ((v = yyjson_arr_iter_next(&it)))
        pins[n++] = (Pin){bi_text(v, "id"), bi_text(v, "content_hash")};
    pins[n++] = (Pin){bi_text(dataset, "id"), bi_text(dataset, "content_hash")};
    qsort(pins, n, sizeof(*pins), order);
    BcStatus status = BC_OK;
    for (size_t i = 1; i < n; i++)
        if (!strcmp(pins[i - 1].id, pins[i].id))
            status = bi_error(e, BC_CONFLICT, "ACTIVE_DATASET_DUPLICATE");
    BcStringView raw = bc_json_number(get(old, "version"));
    uint64_t version = 0;
    if (!raw.len || raw.len > 16)
        status = bi_error(e, BC_STORAGE_FAILURE, "PROJECT_VERSION_INVALID");
    for (size_t i = 0; status == BC_OK && i < raw.len; i++) {
        if (raw.data[i] < '0' || raw.data[i] > '9')
            status = bi_error(e, BC_STORAGE_FAILURE, "PROJECT_VERSION_INVALID");
        else
            version = version * 10 + (uint64_t)(raw.data[i] - '0');
    }
    if (status == BC_OK && (!version || version >= 9007199254740991ULL))
        status = bi_error(e, BC_RESOURCE_LIMIT, "PROJECT_VERSION_LIMIT");
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_val_mut_copy(d, old) : NULL, *refs = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && refs;
    for (size_t i = 0; ok && i < n; i++) {
        yyjson_mut_val *pin = yyjson_mut_obj(d);
        ok = pin && bi_string(d, pin, "id", pins[i].id) && bi_string(d, pin, "content_hash", pins[i].hash) &&
             yyjson_mut_arr_append(refs, pin);
    }
    ok = ok &&
         yyjson_mut_obj_put(root, yyjson_mut_str(d, "id"),
                            yyjson_mut_strcpy(d, bi_text(metadata, "project_revision_id"))) &&
         yyjson_mut_obj_put(root, yyjson_mut_str(d, "version"), yyjson_mut_uint(d, version + 1)) &&
         yyjson_mut_obj_put(root, yyjson_mut_str(d, "updated_at"),
                            yyjson_mut_strcpy(d, bi_text(metadata, "committed_at"))) &&
         yyjson_mut_obj_put(root, yyjson_mut_str(d, "active_dataset_revision_refs"), refs);
    if (status == BC_OK)
        status = ok ? bi_seal(s->allocator, d, root, "content_hash", "record", out, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "Project", yyjson_doc_get_root(out->doc), e);
    yyjson_mut_doc_free(d);
    bc_free(s->allocator, pins);
    return status;
}
static BcStatus edges(BcStore *s, const char *project, const char *kind, yyjson_val *old, yyjson_val *next,
                      BcError *e) {
    const char *p[] = {s->workspace,
                       project,
                       kind,
                       bi_text(old, "id"),
                       bi_text(old, "content_hash"),
                       bi_text(next, "id"),
                       bi_text(next, "content_hash")};
    PGresult *r = NULL;
    BcStatus status =
        bi_sql(s,
               "INSERT INTO "
               "carbon.record_edges(workspace_id,project_id,source_namespace,source_kind,source_id,source_"
               "hash,relation,target_namespace,target_kind,target_id,target_hash) SELECT "
               "workspace_id,project_id,'base',$3,$6::uuid,$7,relation,target_namespace,target_kind,target_"
               "id,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
               "AND source_namespace='base' AND source_kind=$3 AND source_id=$4::uuid AND source_hash=$5",
               7, p, NULL, NULL, &r, e);
    PQclear(r);
    return status;
}
static BcStatus initial_model(BcStore *s, const char *project, yyjson_val *dataset, BcRecordRef *model,
                              BcError *e) {
    *model = (BcRecordRef){0};
    yyjson_arr_iter it = yyjson_arr_iter_with(get(dataset, "sections"));
    yyjson_val *section;
    while ((section = yyjson_arr_iter_next(&it))) {
        if (strcmp(bi_text(section, "kind"), "model_revision"))
            continue;
        yyjson_val *refs = get(section, "record_refs");
        if (model->id || yyjson_arr_size(refs) != 1)
            return bi_error(e, BC_CAPABILITY_UNAVAILABLE, "MULTIPLE_IFC_MODEL_ACTIVATION_UNAVAILABLE");
        yyjson_val *pin = yyjson_arr_get(refs, 0);
        *model = (BcRecordRef){"base", "ModelRevision", bi_text(pin, "id"), bi_text(pin, "content_hash"),
                               "record"};
    }
    if (!model->id)
        return BC_OK;
    const char *parameters[] = {s->workspace, project};
    PGresult *r = NULL;
    BcStatus status = bi_sql(s,
                             "SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                             "AND namespace='base' AND slot_kind='model' AND slot_id=$2::uuid",
                             2, parameters, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r))
        status = bi_error(e, BC_CAPABILITY_UNAVAILABLE, "MODEL_REPLACEMENT_ADAPTER_UNAVAILABLE");
    PQclear(r);
    return status;
}
BcStatus bi_commit(BcStore *s, BcSchemaRegistry *schemas, const BcWorkerConfig *cfg, const BcClaimedJob *j,
                   yyjson_val *payload, atomic_bool *stop, BcError *e) {
    const char *import = bi_text(payload, "import_id");
    yyjson_val *metadata = get(payload, "metadata"), *command = get(payload, "command");
    BcStatus status = bi_actor(s, j, e);
    if (status == BC_OK)
        status = bi_lock_project(s, j->project, e);
    if (status == BC_OK)
        status = bc_store_job_fence(s, j, e);
    if (status == BC_OK && bi_stopped(cfg, stop))
        status = bi_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (status == BC_OK)
        status = bi_sources_verify(s, cfg->jobs.artifacts, j->project, import, e);
    if (status == BC_OK)
        status = bi_epd_contexts_check(s, schemas, cfg->jobs.artifacts, j->project, import, e);
    const char *p[] = {s->workspace, j->project, import, j->id};
    PGresult *r = NULL;
    BcJson preview = {0}, prepared = {0}, current = {0}, manifest = {0}, next = {0};
    if (status == BC_OK)
        status = bi_sql(
            s,
            "SELECT v.raw_bytes,d.raw_bytes,i.expires_at>clock_timestamp(),p.committable,EXISTS(SELECT 1 "
            "FROM carbon.base_import_receipts c "
            "WHERE(c.workspace_id,c.project_id,c.import_id)=(i.workspace_id,i.project_id,i.import_id)) FROM "
            "carbon.base_import_intents i JOIN carbon.base_import_prepares p "
            "USING(workspace_id,project_id,import_id) JOIN carbon.base_import_commits c "
            "USING(workspace_id,project_id,import_id) JOIN carbon.records v "
            "ON(v.workspace_id,v.project_id,v.namespace,v.kind,v.id,v.content_hash)=(p.workspace_id,p."
            "project_id,'base','ImportPreview',p.import_id,p.preview_hash) JOIN carbon.records d "
            "ON(d.workspace_id,d.project_id,d.namespace,d.kind,d.id,d.content_hash)=(p.workspace_id,p."
            "project_id,'base','DatasetManifest',p.dataset_revision_id,p.dataset_hash) WHERE "
            "i.workspace_id=$1::uuid AND i.project_id=$2::uuid AND i.import_id=$3::uuid AND "
            "c.job_id=$4::uuid",
            4, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_INVALID_INPUT, "IMPORT_COMMIT_BINDING_MISSING");
    if (status == BC_OK && (strcmp(PQgetvalue(r, 0, 2), "t") || strcmp(PQgetvalue(r, 0, 3), "t") ||
                            !strcmp(PQgetvalue(r, 0, 4), "t")))
        status = bi_error(e, BC_CONFLICT,
                          strcmp(PQgetvalue(r, 0, 2), "t")    ? "EXPIRED_PREVIEW"
                          : !strcmp(PQgetvalue(r, 0, 4), "t") ? "IMPORT_ALREADY_COMMITTED"
                                                              : "BLOCKED_COMMIT");
    if (status == BC_OK)
        status = bi_bytea(s, r, 0, 0, &preview, e);
    if (status == BC_OK)
        status = bi_bytea(s, r, 0, 1, &prepared, e);
    PQclear(r);
    r = NULL;
    if (status == BC_OK)
        status = bi_command(yyjson_doc_get_root(preview.doc), command, e);
    if (status == BC_OK)
        status = bi_project(s, j->project, &current, e);
    yyjson_val *cv = yyjson_doc_get_root(current.doc),
               *pin = get(yyjson_doc_get_root(preview.doc), "project_revision");
    if (status == BC_OK && (strcmp(bi_text(cv, "id"), bi_text(pin, "id")) ||
                            strcmp(bi_text(cv, "content_hash"), bi_text(payload, "expected_project_hash")) ||
                            strcmp(bi_text(cv, "content_hash"), bi_text(pin, "content_hash")) ||
                            strcmp(bi_text(cv, "status"), "active")))
        status = bi_error(e, BC_CONFLICT, "STALE_PROJECT");
    if (status == BC_OK)
        status = accepted(s, schemas, yyjson_doc_get_root(prepared.doc), metadata, &manifest, e);
    BcRecordRef model = {0};
    if (status == BC_OK)
        status = initial_model(s, j->project, yyjson_doc_get_root(manifest.doc), &model, e);
    if (status == BC_OK)
        status = project_next(s, schemas, cv, yyjson_doc_get_root(manifest.doc), metadata, &next, e);
    yyjson_val *mv = yyjson_doc_get_root(manifest.doc), *nv = yyjson_doc_get_root(next.doc);
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_PREPARED);
    if (status == BC_OK)
        status = bi_record(s, j->project, "DatasetManifest", mv, "record", e);
    if (status == BC_OK)
        status = edges(s, j->project, "DatasetManifest", yyjson_doc_get_root(prepared.doc), mv, e);
    if (status == BC_OK)
        status = bi_record(s, j->project, "Project", nv, "record", e);
    if (status == BC_OK)
        status = edges(s, j->project, "Project", cv, nv, e);
    BcRecordRef old_project = {"base", "Project", bi_text(cv, "id"), bi_text(cv, "content_hash"), "record"},
                new_project = {"base", "Project", bi_text(nv, "id"), bi_text(nv, "content_hash"), "record"},
                dataset = {"base", "DatasetManifest", bi_text(mv, "id"), bi_text(mv, "content_hash"),
                           "record"};
    if (status == BC_OK)
        status = bc_store_link(s, j->project, &new_project, "dataset", &dataset, e);
    if (status == BC_OK && model.id) {
        BcSlot slot = {"base", "model", j->project};
        status = bc_store_head_cas(s, j->project, &slot, NULL, &model, e);
        if (status == BC_OK)
            status = bc_store_link(s, j->project, &new_project, "active_model", &model, e);
    }
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_BEFORE_COMMIT);
    if (status == BC_OK && bi_stopped(cfg, stop))
        status = bi_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (status == BC_OK)
        status = bc_store_job_fence(s, j, e);
    if (status == BC_OK)
        status = bi_sources_acl(s, j->project, import, e);
    if (status == BC_OK)
        status = bi_epd_contexts_check(s, schemas, cfg->jobs.artifacts, j->project, import, e);
    if (status == BC_OK)
        status = bi_sql(s,
                        "SELECT 1 FROM carbon.base_import_intents WHERE workspace_id=$1::uuid AND "
                        "project_id=$2::uuid AND import_id=$3::uuid AND expires_at>clock_timestamp()",
                        3, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_CONFLICT, "EXPIRED_PREVIEW");
    PQclear(r);
    r = NULL;
    BcSlot dslot = {"base", "dataset", bi_text(mv, "dataset_id")}, pslot = {"base", "project", j->project};
    if (status == BC_OK)
        status = bc_store_head_cas(s, j->project, &dslot, NULL, &dataset, e);
    if (status == BC_OK)
        status = bc_store_head_cas(s, j->project, &pslot, &old_project, &new_project, e);
    if (status == BC_OK)
        status = bc_jobs_support_refresh(s, schemas, j->project, e);
    if (status == BC_OK)
        status = closure(s, j->project, e);
    const char *rp[] = {s->workspace, j->project,   import,         j->id,
                        dataset.id,   dataset.hash, new_project.id, new_project.hash};
    if (status == BC_OK)
        status = bi_sql(s,
                        "INSERT INTO "
                        "carbon.base_import_receipts(workspace_id,project_id,import_id,job_id,dataset_"
                        "revision_id,dataset_hash,project_revision_id,project_hash) "
                        "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6,$7::uuid,$8)",
                        8, rp, NULL, NULL, &r, e);
    PQclear(r);
    r = NULL;
    char result[256];
    int n =
        snprintf(result, sizeof(result),
                 "{\"resource_type\":\"dataset_manifest\",\"resource_id\":\"%s\",\"content_hash\":\"%s\"}",
                 dataset.id, dataset.hash);
    if (status == BC_OK)
        status = n > 0 && (size_t)n < sizeof(result)
                     ? bc_store_job_finish(s, j, (BcStringView){result, (size_t)n}, e)
                     : bi_error(e, BC_INTERNAL_ERROR, "JOB_RESULT_LIMIT");
    if (status == BC_OK)
        status = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_COMMITTED);
    bc_json_free(&preview);
    bc_json_free(&prepared);
    bc_json_free(&current);
    bc_json_free(&manifest);
    bc_json_free(&next);
    return status;
}
