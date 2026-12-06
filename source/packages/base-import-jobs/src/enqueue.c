#include "bc/epd_context.h"
#include "internal.h"
#include "ifc_replacement_internal.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static bool kind(const char *s) {
    return !strcmp(s, "epd_pdf") || !strcmp(s, "openepd") || !strcmp(s, "ilcd_epd") || !strcmp(s, "ifc") || !strcmp(s, "web");
}
static BcStatus epd_captures(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *project,
                             const char *import_kind, yyjson_val *current, const BcBaseImportSource *sources,
                             size_t count, BcJson *out, BcError *e) {
    if (strcmp(import_kind, "openepd") && strcmp(import_kind, "ilcd_epd"))
        return BC_OK;
    const char *profile_id = bi_text(current, "methodology_profile_revision_id");
    PGresult *r = NULL;
    BcStatus status =
        bi_sql(s,
               "SELECT content_hash FROM carbon.library_records WHERE workspace_id=$1::uuid AND "
               "namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid",
               2, (const char *[]){s->workspace, profile_id}, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_NOT_AVAILABLE");
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *list = d ? yyjson_mut_arr(d) : NULL, *reference = d ? yyjson_mut_obj(d) : NULL;
    bool ok = list && reference;
    if (status == BC_OK)
        ok = ok && bi_string(d, reference, "id", profile_id) &&
             bi_string(d, reference, "content_hash", PQgetvalue(r, 0, 0));
    BcJson profile_ref = {0};
    if (status == BC_OK)
        status = ok ? bi_freeze(s->allocator, d, reference, 1024, &profile_ref, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    for (size_t i = 0; status == BC_OK && i < count; i++) {
        BcJson capture = {0};
        bool available = false;
        status = bc_epd_context_resolve(s, schemas, fs, project, import_kind, &sources[i],
                                        yyjson_doc_get_root(profile_ref.doc), &capture, &available, e);
        if (status == BC_OK &&
            !yyjson_mut_arr_append(list, yyjson_val_mut_copy(d, yyjson_doc_get_root(capture.doc))))
            status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        bc_json_free(&capture);
    }
    if (status == BC_OK)
        status = bi_freeze(s->allocator, d, list, 65536, out, e);
    bc_json_free(&profile_ref);
    yyjson_mut_doc_free(d);
    PQclear(r);
    return status;
}
static BcStatus ifc_context(BcStore *s, BcSchemaRegistry *schemas, const char *project, yyjson_val *current,
                            BcJson *out, BcError *e) {
    const char *parameters[] = {s->workspace, project};
    PGresult *r = NULL;
    BcStatus status =
        bi_sql(s,
               "SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r "
               "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
               "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
               "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='quantity' "
               "AND h.slot_kind='support_context' AND h.slot_id=$2::uuid AND r.kind='SupportContext' "
               "AND octet_length(r.raw_bytes)<=16777216",
               2, parameters, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) > 1)
        status = bi_error(e, BC_STORAGE_FAILURE, "IFC_SUPPORT_CONTEXT_AMBIGUOUS");
    if (status == BC_OK && PQntuples(r) == 1)
        status = bi_bytea(s, r, 0, 0, out, e);
    PQclear(r);
    if (status == BC_OK && out->doc)
        status = bc_quantity_support_validate(s->allocator, schemas, yyjson_doc_get_root(out->doc), e);
    if (status == BC_OK && out->doc &&
        !bc_json_equal(yyjson_obj_get(yyjson_doc_get_root(out->doc), "project_revision"), current))
        bc_json_free(out); /* An older context is never used for this import. */
    return status;
}
static BcStatus queued(BcStore *s, BcSchemaRegistry *schemas, const BcJobsConfig *cfg, const char *project,
                       const char *key, const char *job, const char *operation, yyjson_val *payload,
                       BcJson *out, BcError *e) {
    BcString bytes = {0}, canonical = {0};
    char hash[65];
    BcStatus status = bi_bytes(s->allocator, payload, 65536, &bytes, e);
    if (status == BC_OK)
        status = bc_canonical_encode(s->allocator, BC_CANONICAL_JSON, payload, NULL, &canonical, e);
    if (status == BC_OK)
        status = bc_sha256(canonical.data, canonical.len, hash, e);
    unsigned max = cfg->max_attempts ? cfg->max_attempts : 3;
    if (status == BC_OK && (max > 20 || !max))
        status = bi_error(e, BC_INVALID_INPUT, "JOB_ATTEMPT_LIMIT");
    if (status == BC_OK)
        status = bc_store_enqueue(s, project, job, operation, (BcStringView){bytes.data, bytes.len}, hash,
                                  (int)max, e);
    PGresult *r = NULL;
    const char *p[] = {s->workspace, project, job, key};
    if (status == BC_OK)
        status = bi_sql(s,
                        "UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND "
                        "project_id=$2::uuid AND id=$3::uuid",
                        4, p, NULL, NULL, &r, e);
    PQclear(r);
    if (status == BC_OK)
        status = bi_async(s, schemas, job, operation, out, e);
    bc_string_free(&bytes);
    bc_string_free(&canonical);
    return status;
}
static BcStatus source_put(BcStore *s, const char *project, const char *import, size_t index,
                           const BcBaseImportSource *source, BcError *e) {
    char length[32], ordinal[16];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)source->artifact.byte_length);
    (void)snprintf(ordinal, sizeof(ordinal), "%zu", index);
    const char *p[] = {s->workspace,
                       project,
                       source->artifact_id,
                       source->artifact.sha256,
                       length,
                       source->media_type,
                       import,
                       s->issuer,
                       s->subject,
                       ordinal};
    PGresult *r = NULL;
    BcStatus status = BC_OK;
    if (source->uploaded) {
        status = bi_sql(s,
                        "INSERT INTO "
                        "carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,"
                        "visibility,redistribution,parent_namespace,parent_kind,parent_id) "
                        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,'restricted','unknown','base','"
                        "SourceImportIntent',$7::uuid)",
                        7, p, NULL, NULL, &r, e);
        PQclear(r);
        r = NULL;
        if (status == BC_OK)
            status =
                bi_sql(s,
                       "INSERT INTO "
                       "carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub,"
                       "active) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5,true)",
                       5, (const char *[]){s->workspace, project, source->artifact_id, s->issuer, s->subject},
                       NULL, NULL, &r, e);
        PQclear(r);
        r = NULL;
    } else {
        status = bi_sql(
            s,
            "SELECT a.id FROM carbon.artifacts a WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND "
            "a.id=$3::uuid AND a.sha256=$4 AND a.byte_length=$5::bigint AND a.media_type=$6 AND "
            "(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE "
            "(g.workspace_id,g.project_id,g.artifact_id)=(a.workspace_id,a.project_id,a.id) AND "
            "g.actor_iss=$7 AND g.actor_sub=$8 AND g.active)) FOR SHARE OF a",
            8, (const char *[]){p[0], p[1], p[2], p[3], p[4], p[5], s->issuer, s->subject}, NULL, NULL, &r,
            e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = bi_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
        PQclear(r);
        r = NULL;
    }
    if (status == BC_OK)
        status = bi_sql(
            s,
            "INSERT INTO "
            "carbon.base_import_sources(workspace_id,project_id,import_id,ordinal,artifact_id,sha256,byte_"
            "length,media_type) VALUES($1::uuid,$2::uuid,$7::uuid,$8::int,$3::uuid,$4,$5::bigint,$6)",
            8, (const char *[]){p[0], p[1], p[2], p[3], p[4], p[5], import, ordinal}, NULL, NULL, &r, e);
    PQclear(r);
    return status;
}
BcStatus bc_base_import_enqueue(BcStore *s, BcSchemaRegistry *schemas, const BcJobsConfig *cfg,
                                const char *project, const char *key, yyjson_val *project_value,
                                yyjson_val *request, const BcBaseImportSource *sources, size_t count,
                                const BcBaseImportMetadata *m, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || s->role != BC_ROLE_EDITOR || !schemas || !cfg || !cfg->artifacts ||
        !bi_id(project) || !key || !*key || strlen(key) > 200 || !sources || !count ||
        count > BC_BASE_IMPORT_MAX_FILES || !m || !bi_id(m->import_id) || !bi_id(m->job_id) ||
        !bi_id(m->dataset_id) || !bi_id(m->prepared_revision_id) || !m->created_at || !m->created_by ||
        !m->expires_at || strcmp(m->created_by, s->subject) || strlen(s->subject) > 200 || !out)
        return bi_error(e, BC_INVALID_INPUT, "IMPORT_ENQUEUE_ARGUMENT");
    BcStatus status = bc_schema_validate(schemas, "base", "ImportRequest", request, e);
    const char *import_kind = bi_text(request, "import_kind");
    if (status == BC_OK && !kind(import_kind))
        status = bi_error(e, BC_CAPABILITY_UNAVAILABLE,
                          !strcmp(import_kind, "quantity_csv") ? "USE_QUANTITY_IMPORT_0_2"
                                                               : "IMPORT_KIND_UNAVAILABLE");
    if (status == BC_OK && strcmp(bi_text(request, "external_processing"), "forbidden"))
        status = bi_error(e, BC_CAPABILITY_UNAVAILABLE, "EXTERNAL_PROCESSING_DISABLED");
    yyjson_val *source_inputs = get(request, "sources");
    if (status == BC_OK && yyjson_arr_size(source_inputs) != count)
        status = bi_error(e, BC_INVALID_INPUT, "SOURCE_BINDING_MISMATCH");
    size_t total = 0;
    yyjson_arr_iter it = yyjson_arr_iter_with(source_inputs);
    for (size_t i = 0; status == BC_OK && i < count; i++) {
        yyjson_val *v = yyjson_arr_iter_next(&it);
        const BcBaseImportSource *x = &sources[i];
        if (!bi_id(x->artifact_id)) {
            status = bi_error(e, BC_INVALID_INPUT, "SOURCE_BINDING_MISMATCH");
            break;
        }
        for (size_t previous = 0; status == BC_OK && previous < i; previous++)
            if (!strcmp(sources[previous].artifact_id, x->artifact_id))
                status = bi_error(e, BC_INVALID_INPUT, "IMPORT_SOURCE_DUPLICATE");
        if (status != BC_OK)
            break;
        if (strcmp(bi_text(v, "kind"), "stored_artifact") ||
            !bi_hash(x->artifact.sha256) || strcmp(bi_text(v, "artifact_id"), x->artifact_id) ||
            strcmp(bi_text(v, "content_hash"), x->artifact.sha256) || !x->media_type || !*x->media_type ||
            strlen(x->media_type) > 80 || !x->artifact.byte_length ||
            x->artifact.byte_length > BC_BASE_IMPORT_SOURCE_BYTES - total)
            status = bi_error(e, BC_INVALID_INPUT, "SOURCE_BINDING_MISMATCH");
        else {
            total += (size_t)x->artifact.byte_length;
            int fd = -1;
            status = bc_artifact_open_verified(cfg->artifacts, &x->artifact, &fd, e);
            if (fd >= 0)
                (void)close(fd);
        }
    }
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "Project", project_value, e);
    if (status == BC_OK && (strcmp(bi_text(project_value, "workspace_id"), s->workspace) ||
                            strcmp(bi_text(project_value, "project_id"), project) ||
                            strcmp(bi_text(project_value, "status"), "active")))
        status = bi_error(e, BC_CONFLICT, "STALE_PROJECT");
    if (status == BC_OK)
        status = bi_lock_project(s, project, e);
    BcJson current = {0}, intent = {0}, payload = {0}, context = {0}, epd = {0}, replacement = {0};
    BcBaseImportMetadata bound = *m;
    if (status == BC_OK)
        status = bi_project(s, project, &current, e);
    if (status == BC_OK && !bc_json_equal(yyjson_doc_get_root(current.doc), project_value))
        status = bi_error(e, BC_CONFLICT, "STALE_PROJECT");
    if (status == BC_OK)
        status = bi_ifc_replacement_capture(s, schemas, cfg->artifacts, project, project_value, request, m,
                                           &replacement, e);
    if (status == BC_OK && replacement.doc) {
        bound.dataset_id = bi_text(yyjson_doc_get_root(replacement.doc), "dataset_id");
        m = &bound;
    }
    if (status == BC_OK && !strcmp(import_kind, "ifc"))
        status = ifc_context(s, schemas, project, project_value, &context, e);
    if (status == BC_OK)
        status = epd_captures(s, schemas, cfg->artifacts, project, import_kind, project_value, sources, count,
                              &epd, e);
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *metadata = d ? yyjson_mut_obj(d) : NULL,
                   *pin = d ? yyjson_mut_obj(d) : NULL;
    bool ok = root && metadata && pin && bi_string(d, root, "bundle_version", "base-import-prepare-v1") &&
              bi_string(d, root, "workspace_id", s->workspace) && bi_string(d, root, "project_id", project) &&
              bi_copy(d, root, "request", request) && bi_copy(d, pin, "id", get(project_value, "id")) &&
              bi_copy(d, pin, "content_hash", get(project_value, "content_hash")) &&
              yyjson_mut_obj_add_val(d, root, "project_revision", pin) &&
              bi_string(d, metadata, "import_id", m->import_id) &&
              bi_string(d, metadata, "job_id", m->job_id) &&
              bi_string(d, metadata, "dataset_id", m->dataset_id) &&
              bi_string(d, metadata, "prepared_revision_id", m->prepared_revision_id) &&
              bi_string(d, metadata, "created_at", m->created_at) &&
              bi_string(d, metadata, "created_by", m->created_by) &&
              bi_string(d, metadata, "expires_at", m->expires_at) &&
              yyjson_mut_obj_add_val(d, root, "metadata", metadata);
    if (ok && epd.doc)
        ok = bi_copy(d, metadata, "epd_context_captures", yyjson_doc_get_root(epd.doc));
    if (ok && context.doc) {
        yyjson_val *value = yyjson_doc_get_root(context.doc);
        yyjson_mut_val *reference = yyjson_mut_obj(d);
        ok = reference && bi_copy(d, reference, "id", get(value, "id")) &&
             bi_copy(d, reference, "content_hash", get(value, "content_hash")) &&
             yyjson_mut_obj_add_val(d, metadata, "ifc_support_context_ref", reference);
    }
    if (ok && replacement.doc) {
        yyjson_val *value = yyjson_doc_get_root(replacement.doc);
        yyjson_mut_val *reference = yyjson_mut_obj(d);
        ok = reference && bi_copy(d, reference, "id", get(value, "id")) &&
             bi_copy(d, reference, "content_hash", get(value, "content_hash")) &&
             yyjson_mut_obj_add_val(d, metadata, "ifc_replacement_context_ref", reference);
    }
    if (status == BC_OK)
        status = ok ? bi_freeze(s->allocator, d, root, 65536, &payload, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    d = bi_doc(s->allocator);
    root = d ? yyjson_mut_obj(d) : NULL;
    ok = root && bi_string(d, root, "id", m->import_id) && bi_string(d, root, "workspace_id", s->workspace) &&
         bi_string(d, root, "project_id", project) && bi_string(d, root, "job_id", m->job_id) &&
         bi_string(d, root, "created_at", m->created_at) && bi_string(d, root, "created_by", m->created_by) &&
         bi_string(d, root, "import_kind", import_kind) && bi_copy(d, root, "request", request) &&
         bi_copy(d, root, "project_revision", get(yyjson_doc_get_root(payload.doc), "project_revision"));
    if (ok && epd.doc)
        ok = bi_copy(d, root, "epd_context_captures", yyjson_doc_get_root(epd.doc));
    if (status == BC_OK)
        status = ok ? bi_seal(s->allocator, d, root, "content_hash", "record", &intent, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bi_record(s, project, "SourceImportIntent", yyjson_doc_get_root(intent.doc), "record", e);
    if (status == BC_OK && context.doc) {
        yyjson_val *value = yyjson_doc_get_root(context.doc);
        BcRecordRef from = {"base", "SourceImportIntent", m->import_id,
                            bi_text(yyjson_doc_get_root(intent.doc), "content_hash"), "record"};
        BcRecordRef to = {"quantity", "SupportContext", bi_text(value, "id"), bi_text(value, "content_hash"),
                          "content_hash"};
        status = bc_store_link(s, project, &from, "ifc_support_context", &to, e);
    }
    if (status == BC_OK && replacement.doc) {
        yyjson_val *value = yyjson_doc_get_root(replacement.doc);
        BcRecordRef from = {"base", "SourceImportIntent", m->import_id,
                            bi_text(yyjson_doc_get_root(intent.doc), "content_hash"), "record"};
        BcRecordRef to = {"ifc_rt", "ReplacementContext", bi_text(value, "id"),
                          bi_text(value, "content_hash"), "record"};
        status = bc_store_link(s, project, &from, "ifc_replacement_context", &to, e);
    }
    for (size_t i = 0; status == BC_OK && i < yyjson_arr_size(yyjson_doc_get_root(epd.doc)); i++) {
        yyjson_val *capture = yyjson_arr_get(yyjson_doc_get_root(epd.doc), i);
        const char *names[] = {"context_ref", "review_ref"}, *types[] = {"Context", "Review"};
        BcRecordRef from = {"base", "SourceImportIntent", m->import_id,
                            bi_text(yyjson_doc_get_root(intent.doc), "content_hash"), "record"};
        for (size_t n = 0; status == BC_OK && n < 2; n++) {
            yyjson_val *reference = get(capture, names[n]);
            if (yyjson_is_obj(reference)) {
                BcRecordRef to = {"epd_rt", types[n], bi_text(reference, "id"),
                                  bi_text(reference, "content_hash"), "record"};
                status = bc_store_link(s, project, &from, names[n], &to, e);
            }
        }
    }
    if (status == BC_OK)
        status = queued(s, schemas, cfg, project, key, m->job_id, "import_prepare",
                        yyjson_doc_get_root(payload.doc), out, e);
    PGresult *r = NULL;
    const char *p[] = {s->workspace,
                       project,
                       m->import_id,
                       m->job_id,
                       m->dataset_id,
                       m->prepared_revision_id,
                       bi_text(project_value, "id"),
                       bi_text(project_value, "content_hash"),
                       import_kind,
                       m->expires_at};
    if (status == BC_OK)
        status = bi_sql(
            s,
            "INSERT INTO "
            "carbon.base_import_intents(workspace_id,project_id,import_id,prepare_job_id,dataset_id,prepared_"
            "revision_id,project_revision_id,project_hash,import_kind,expires_at) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6::uuid,$7::uuid,$8,$9,$10::timestamptz)",
            10, p, NULL, NULL, &r, e);
    PQclear(r);
    r = NULL;
    for (size_t i = 0; status == BC_OK && i < count; i++)
        status = source_put(s, project, m->import_id, i, &sources[i], e);
    if (status == BC_OK)
        status = bi_sources_acl(s, project, m->import_id, e);
    if (status == BC_OK)
        status = bi_epd_contexts_check(s, schemas, cfg->artifacts, project, m->import_id, e);
    if (status == BC_OK) {
        const char *expiry[] = {s->workspace, project, m->import_id, m->created_at};
        status = bi_sql(s,
                        "SELECT 1 FROM carbon.base_import_intents WHERE workspace_id=$1::uuid AND "
                        "project_id=$2::uuid AND import_id=$3::uuid AND expires_at>$4::timestamptz AND "
                        "expires_at<=($4::timestamptz+interval '24 hours')",
                        4, expiry, NULL, NULL, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = bi_error(e, BC_INVALID_INPUT, "IMPORT_EXPIRATION_INVALID");
        PQclear(r);
    }
    BcRecordRef next = {"base", "SourceImportIntent", m->import_id,
                        bi_text(yyjson_doc_get_root(intent.doc), "content_hash"), "record"};
    BcSlot slot = {"base", "import", m->import_id};
    if (status == BC_OK)
        status = bc_store_head_cas(s, project, &slot, NULL, &next, e);
    bc_json_free(&current);
    bc_json_free(&intent);
    bc_json_free(&payload);
    bc_json_free(&context);
    bc_json_free(&epd);
    bc_json_free(&replacement);
    yyjson_mut_doc_free(d);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}

static bool string_in(yyjson_val *array, const char *s) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (yyjson_is_str(v) && !strcmp(yyjson_get_str(v), s))
            return true;
    return false;
}
BcStatus bi_command(yyjson_val *preview, yyjson_val *command, BcError *e) {
    if (strcmp(bi_text(preview, "preview_hash"), bi_text(command, "preview_hash")))
        return bi_error(e, BC_CONFLICT, "PREVIEW_HASH_MISMATCH");
    yyjson_val *a = get(preview, "source_hashes"), *b = get(command, "source_hashes");
    if (yyjson_arr_size(a) != yyjson_arr_size(b))
        return bi_error(e, BC_CONFLICT, "SOURCE_HASH_MISMATCH");
    yyjson_arr_iter it = yyjson_arr_iter_with(a);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (!string_in(b, yyjson_get_str(v)))
            return bi_error(e, BC_CONFLICT, "SOURCE_HASH_MISMATCH");
    yyjson_val *acks = get(command, "acknowledged_issue_codes"), *issues = get(preview, "issues");
    it = yyjson_arr_iter_with(issues);
    while ((v = yyjson_arr_iter_next(&it))) {
        const char *severity = bi_text(v, "severity");
        if (!strcmp(severity, "blocking"))
            return bi_error(e, BC_CONFLICT, "BLOCKED_COMMIT");
        if (!strcmp(severity, "warning") && !string_in(acks, bi_text(v, "code")))
            return bi_error(e, BC_CONFLICT, "IMPORT_ISSUE_NOT_ACKNOWLEDGED");
    }
    it = yyjson_arr_iter_with(acks);
    while ((v = yyjson_arr_iter_next(&it))) {
        bool found = false;
        yyjson_arr_iter ii = yyjson_arr_iter_with(issues);
        yyjson_val *issue;
        while ((issue = yyjson_arr_iter_next(&ii)))
            if (!strcmp(bi_text(issue, "code"), yyjson_get_str(v)))
                found = true;
        if (!found)
            return bi_error(e, BC_CONFLICT, "UNKNOWN_ISSUE_ACKNOWLEDGEMENT");
    }
    return BC_OK;
}
BcStatus bc_base_import_commit_enqueue(BcStore *s, BcSchemaRegistry *schemas, const BcJobsConfig *cfg,
                                       const char *import, const char *key, const char *expected,
                                       yyjson_val *command, const BcBaseImportCommitMetadata *m, BcJson *out,
                                       BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!s || !s->authorized || s->role != BC_ROLE_EDITOR || !cfg || !cfg->artifacts || !schemas ||
        !bi_id(import) || !key || !*key || strlen(key) > 200 || !bi_hash(expected) || !m ||
        !bi_id(m->job_id) || !bi_id(m->accepted_revision_id) || !bi_id(m->project_revision_id) ||
        !m->committed_at || !out)
        return bi_error(e, BC_INVALID_INPUT, "IMPORT_COMMIT_ARGUMENT");
    BcStatus status = bc_schema_validate(schemas, "base", "CommitRequest", command, e);
    PGresult *r = NULL;
    const char *q[] = {s->workspace, import};
    char project[37] = {0};
    if (status == BC_OK)
        status = bi_sql(s,
                        "SELECT project_id::text FROM carbon.base_import_intents WHERE workspace_id=$1::uuid "
                        "AND import_id=$2::uuid ORDER BY project_id LIMIT 2",
                        2, q, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
    if (status == BC_OK)
        (void)snprintf(project, sizeof(project), "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    r = NULL;
    if (status == BC_OK)
        status = bi_lock_project(s, project, e);
    const char *p[] = {s->workspace, project, import};
    BcJson preview = {0}, current = {0};
    if (status == BC_OK)
        status = bi_sql(
            s,
            "SELECT "
            "r.raw_bytes,i.project_hash,i.project_revision_id::text,i.expires_at>clock_timestamp(),p."
            "committable,EXISTS(SELECT 1 FROM carbon.base_import_commits c JOIN carbon.jobs j "
            "ON(j.workspace_id,j.project_id,j.id)=(c.workspace_id,c.project_id,c.job_id) WHERE "
            "(c.workspace_id,c.project_id,c.import_id)=(i.workspace_id,i.project_id,i.import_id) AND "
            "j.status IN('queued','running','succeeded')) FROM carbon.base_import_intents i JOIN "
            "carbon.base_import_prepares p USING(workspace_id,project_id,import_id) JOIN carbon.records r "
            "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(p.workspace_id,p."
            "project_id,'base','ImportPreview',p.import_id,p.preview_hash) WHERE i.workspace_id=$1::uuid AND "
            "i.project_id=$2::uuid AND i.import_id=$3::uuid",
            3, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_CONFLICT, "IMPORT_NOT_PREPARED");
    if (status == BC_OK)
        status = bi_sources_acl(s, project, import, e);
    if (status == BC_OK)
        status = bi_epd_contexts_check(s, schemas, cfg->artifacts, project, import, e);
    if (status == BC_OK && (strcmp(PQgetvalue(r, 0, 1), expected) || strcmp(PQgetvalue(r, 0, 3), "t") ||
                            strcmp(PQgetvalue(r, 0, 4), "t") || !strcmp(PQgetvalue(r, 0, 5), "t")))
        status = bi_error(e, BC_CONFLICT,
                          strcmp(PQgetvalue(r, 0, 3), "t")    ? "EXPIRED_PREVIEW"
                          : strcmp(PQgetvalue(r, 0, 4), "t")  ? "BLOCKED_COMMIT"
                          : !strcmp(PQgetvalue(r, 0, 5), "t") ? "IMPORT_COMMIT_ALREADY_QUEUED"
                                                              : "STALE_PROJECT");
    if (status == BC_OK)
        status = bi_bytea(s, r, 0, 0, &preview, e);
    if (status == BC_OK)
        status = bi_project(s, project, &current, e);
    yyjson_val *pv = yyjson_doc_get_root(preview.doc), *cv = yyjson_doc_get_root(current.doc),
               *pin = get(pv, "project_revision");
    if (status == BC_OK &&
        (strcmp(bi_text(cv, "id"), bi_text(pin, "id")) || strcmp(bi_text(cv, "content_hash"), expected) ||
         strcmp(bi_text(cv, "status"), "active")))
        status = bi_error(e, BC_CONFLICT, "STALE_PROJECT");
    if (status == BC_OK)
        status = bi_command(pv, command, e);
    PQclear(r);
    r = NULL;
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *metadata = d ? yyjson_mut_obj(d) : NULL;
    BcJson payload = {0};
    bool ok = v && metadata && bi_string(d, v, "bundle_version", "base-import-commit-v1") &&
              bi_string(d, v, "workspace_id", s->workspace) && bi_string(d, v, "project_id", project) &&
              bi_string(d, v, "import_id", import) && bi_string(d, v, "expected_project_hash", expected) &&
              bi_copy(d, v, "command", command) && bi_string(d, metadata, "job_id", m->job_id) &&
              bi_string(d, metadata, "accepted_revision_id", m->accepted_revision_id) &&
              bi_string(d, metadata, "project_revision_id", m->project_revision_id) &&
              bi_string(d, metadata, "committed_at", m->committed_at) &&
              yyjson_mut_obj_add_val(d, v, "metadata", metadata);
    if (status == BC_OK)
        status = ok ? bi_freeze(s->allocator, d, v, 65536, &payload, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = queued(s, schemas, cfg, project, key, m->job_id, "import_commit",
                        yyjson_doc_get_root(payload.doc), out, e);
    const char *cp[] = {s->workspace,           project,        import, m->job_id, m->accepted_revision_id,
                        m->project_revision_id, m->committed_at};
    if (status == BC_OK)
        status = bi_sql(s,
                        "INSERT INTO "
                        "carbon.base_import_commits(workspace_id,project_id,import_id,job_id,accepted_"
                        "revision_id,project_revision_id,committed_at) "
                        "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6::uuid,$7::timestamptz)",
                        7, cp, NULL, NULL, &r, e);
    PQclear(r);
    bc_json_free(&preview);
    bc_json_free(&current);
    bc_json_free(&payload);
    yyjson_mut_doc_free(d);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
