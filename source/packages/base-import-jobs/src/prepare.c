#include "bc/epd_context.h"
#include "bc/calculation.h"
#include "internal.h"
#include "ifc_replacement_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *arrays[] = {"products",        "declarations",      "impacts",       "evidence",
                               "model_revisions", "element_revisions", "material_uses", "quantities"};
static const char *kinds[] = {
    "ProductRevision", "DeclarationRevision", "ImpactObservation",   "Evidence",
    "ModelRevision",   "ElementRevision",     "MaterialUseRevision", "QuantityObservation"};
static const char *sections[] = {"product",        "declaration",      "impact",       "evidence",
                                 "model_revision", "element_revision", "material_use", "quantity"};
#define BI_ARRAY_COUNT (sizeof(arrays) / sizeof(arrays[0]))
static BcStatus begin(BcStore *s, const BcClaimedJob *j, const char *import, atomic_bool *stop, BcError *e) {
    BcStatus status =
        stop && atomic_load(stop) ? bi_error(e, BC_CANCELLED, "WORKER_STOPPED") : bi_actor(s, j, e);
    if (status == BC_OK)
        status = bc_store_job_fence(s, j, e);
    if (status == BC_OK)
        status = bi_sources_acl(s, j->project, import, e);
    if (status != BC_OK)
        bc_store_rollback(s);
    return status;
}
static BcStatus stage(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const BcClaimedJob *j,
                      const char *import, yyjson_val *records, atomic_bool *stop, BcError *e) {
    BcStatus status = BC_OK;
    for (size_t k = 0; k < BI_ARRAY_COUNT && status == BC_OK; k++) {
        yyjson_val *array = get(records, arrays[k]);
        if (!yyjson_is_arr(array) || yyjson_arr_size(array) > 4096)
            return bi_error(e, BC_RESOURCE_LIMIT, "IMPORT_RECORD_COUNT_LIMIT");
        yyjson_arr_iter it = yyjson_arr_iter_with(array);
        yyjson_val *v;
        size_t n = 0;
        while (status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
            if (n % 64 == 0)
                status = begin(s, j, import, stop, e);
            if (status == BC_OK && n % 64 == 0)
                status = bi_epd_contexts_check(s, schemas, fs, j->project, import, e);
            if (status == BC_OK)
                status = bc_schema_validate(schemas, "base", kinds[k], v, e);
            if (status == BC_OK && strcmp(bi_text(v, "workspace_id"), j->workspace))
                status = bi_error(e, BC_INVALID_INPUT, "IMPORT_RECORD_SCOPE_MISMATCH");
            if (status == BC_OK && (k == 2 || k == 7) &&
                strcmp(bi_text(get(v, "status"), "review"), "candidate"))
                status = bi_error(e, BC_INVALID_INPUT, "IMPORT_CANNOT_APPROVE_OBSERVATIONS");
            if (status == BC_OK)
                status = bi_record(s, j->project, kinds[k], v, "record", e);
            n++;
            if (status == BC_OK && (n % 64 == 0 || n == yyjson_arr_size(array)))
                status = bc_store_commit(s, e);
        }
    }
    if (status != BC_OK)
        bc_store_rollback(s);
    return status;
}
static BcStatus stage_quantity_proofs(BcStore *s,BcSchemaRegistry *schemas,const BcClaimedJob *j,
    const char *import,yyjson_val *records,atomic_bool *stop,BcError *e) {
    yyjson_val *values=get(records,"ifc_quantity_derivations");
    if(!values)return BC_OK;
    if(!yyjson_is_arr(values) || yyjson_arr_size(values)>4096)return bi_error(e,BC_RESOURCE_LIMIT,"IFC_QUANTITY_PROOF_LIMIT");
    BcStatus st=BC_OK;size_t n=0;yyjson_arr_iter it=yyjson_arr_iter_with(values);yyjson_val *v;
    while(st==BC_OK && (v=yyjson_arr_iter_next(&it))) {
        if(n%64==0)st=begin(s,j,import,stop,e);
        if(st==BC_OK)st=bc_schema_validate_ex(schemas,"ifc_rt","QuantityDerivationProof",v,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
        if(st==BC_OK && (strcmp(bi_text(v,"workspace_id"),j->workspace) || strcmp(bi_text(v,"project_id"),j->project) ||
            strcmp(bi_text(v,"import_id"),import) || strcmp(bi_text(v,"id"),bi_text(get(v,"quantity"),"id"))))st=bi_error(e,BC_INVALID_INPUT,"IFC_QUANTITY_PROOF_SCOPE");
        BcRecordRef proof={"ifc_rt","QuantityDerivationProof",bi_text(v,"id"),bi_text(v,"content_hash"),"record"};BcString bytes={0};
        if(st==BC_OK)st=bi_bytes(s->allocator,v,BC_BASE_IMPORT_SOURCE_BYTES,&bytes,e);
        if(st==BC_OK)st=bc_store_record_put(s,j->project,&proof,(BcStringView){bytes.data,bytes.len},e);
        bc_string_free(&bytes);
        BcRecordRef quantity={"base","QuantityObservation",bi_text(get(v,"quantity"),"id"),bi_text(get(v,"quantity"),"content_hash"),"record"};
        if(st==BC_OK)st=bc_store_link(s,j->project,&quantity,"ifc_quantity_derivation",&proof,e);
        n++;if(st==BC_OK && (n%64==0 || n==yyjson_arr_size(values)))st=bc_store_commit(s,e);
    }
    if(st!=BC_OK)bc_store_rollback(s);
    return st;
}
static BcStatus dependency(BcStore *s, const char *project, const BcRecordRef *source, const char *relation,
                           const char *kind, const char *id, BcError *e) {
    const char *p[] = {s->workspace, project, kind, id};
    PGresult *r = NULL;
    if (!bi_id(id))
        return bi_error(e, BC_INVALID_INPUT, "IFC_CORE_DEPENDENCY_ID");
    BcStatus status = bi_sql(s,
                             "SELECT content_hash FROM carbon.records WHERE workspace_id=$1::uuid "
                             "AND project_id=$2::uuid AND namespace='base' AND kind=$3 AND id=$4::uuid",
                             4, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bi_error(e, BC_INVALID_INPUT, "IFC_CORE_DEPENDENCY_UNRESOLVED");
    if (status == BC_OK) {
        BcRecordRef to = {"base", kind, id, PQgetvalue(r, 0, 0), "record"};
        status = bc_store_link(s, project, source, relation, &to, e);
    }
    PQclear(r);
    return status;
}
static BcStatus core_dependencies(BcStore *s, const char *project, const char *kind, yyjson_val *v,
                                  const BcRecordRef *from, BcError *e) {
    BcStatus status = BC_OK;
    if (!strcmp(kind, "ElementRevision")) {
        yyjson_val *pin = get(v, "model_revision");
        BcRecordRef to = {"base", "ModelRevision", bi_text(pin, "id"), bi_text(pin, "content_hash"),
                          "record"};
        status = bc_store_link(s, project, from, "model_revision", &to, e);
    }
    if (!strcmp(kind, "MaterialUseRevision")) {
        status = dependency(s, project, from, "element_revision_id", "ElementRevision",
                            bi_text(v, "element_revision_id"), e);
        if (status == BC_OK)
            status = dependency(s, project, from, "quantity_observation_id", "QuantityObservation",
                                bi_text(v, "quantity_observation_id"), e);
        if (status == BC_OK)
            status = dependency(s, project, from, "application_requirements_revision_id",
                                "ApplicationRequirementSet",
                                bi_text(v, "application_requirements_revision_id"), e);
    }
    if (!strcmp(kind, "QuantityObservation")) {
        yyjson_arr_iter it = yyjson_arr_iter_with(get(v, "evidence_ids"));
        yyjson_val *id;
        while (status == BC_OK && (id = yyjson_arr_iter_next(&it)))
            status = dependency(s, project, from, "evidence_ids", "Evidence", yyjson_get_str(id), e);
        yyjson_val *unit = get(v, "unit");
        if (status == BC_OK && unit)
            status = dependency(s, project, from, "registry_revision_id", "ModuleRegistryRevision",
                                bi_text(unit, "registry_revision_id"), e);
    }
    if (!strcmp(kind, "ModelRevision")) {
        yyjson_arr_iter it = yyjson_arr_iter_with(get(v, "source_units"));
        yyjson_val *unit;
        while (status == BC_OK && (unit = yyjson_arr_iter_next(&it)))
            status = dependency(s, project, from, "registry_revision_id", "ModuleRegistryRevision",
                                bi_text(unit, "registry_revision_id"), e);
    }
    return status;
}
static BcStatus catalog_dependencies(BcStore *s, const char *project, yyjson_val *v, const BcRecordRef *from,
                                     size_t depth, BcError *e) {
    if (depth > 64)
        return bi_error(e, BC_RESOURCE_LIMIT, "IMPORT_DEPENDENCY_DEPTH_LIMIT");
    BcStatus status = BC_OK;
    if (yyjson_is_obj(v)) {
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while (status == BC_OK && (key = yyjson_obj_iter_next(&it))) {
            const char *name = yyjson_get_str(key);
            yyjson_val *value = yyjson_obj_iter_get_val(key);
            const char *kind = !strcmp(name, "evidence_ids")               ? "Evidence"
                               : !strcmp(name, "declaration_revision_ids") ? "DeclarationRevision"
                                                                           : NULL;
            if (kind) {
                yyjson_arr_iter ids = yyjson_arr_iter_with(value);
                yyjson_val *id;
                while (status == BC_OK && (id = yyjson_arr_iter_next(&ids)))
                    status = dependency(s, project, from, name, kind, yyjson_get_str(id), e);
            } else if (!strcmp(name, "declaration_revision_id") || !strcmp(name, "registry_revision_id") ||
                       !strcmp(name, "module_registry_revision_id")) {
                kind = !strcmp(name, "declaration_revision_id") ? "DeclarationRevision"
                                                                : "ModuleRegistryRevision";
                status = dependency(s, project, from, name, kind, yyjson_get_str(value), e);
            }
            if (status == BC_OK)
                status = catalog_dependencies(s, project, value, from, depth + 1, e);
        }
    } else if (yyjson_is_arr(v)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *child;
        while (status == BC_OK && (child = yyjson_arr_iter_next(&it)))
            status = catalog_dependencies(s, project, child, from, depth + 1, e);
    }
    return status;
}
static BcStatus merge_record(yyjson_mut_doc *d, yyjson_mut_val *target, yyjson_val *record, size_t *added,
                             BcError *e) {
    for (size_t i = 0; i < yyjson_mut_arr_size(target); i++) {
        yyjson_mut_val *old = yyjson_mut_arr_get(target, i);
        if (!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, "id")), bi_text(record, "id")))
            return !strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, "content_hash")),
                           bi_text(record, "content_hash"))
                       ? BC_OK
                       : bi_error(e, BC_CONFLICT, "IMPORT_RECORD_ID_HASH_CONFLICT");
    }
    if (*added >= 4096)
        return bi_error(e, BC_RESOURCE_LIMIT, "IMPORT_RECORD_COUNT_LIMIT");
    if (!yyjson_mut_arr_append(target, yyjson_val_mut_copy(d, record)))
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    (*added)++;
    return BC_OK;
}
static BcStatus merge_artifact(yyjson_mut_doc *d, yyjson_mut_val *artifacts, yyjson_mut_val *hashes,
                               const char *id, const char *hash, const char *media,
                               const char *redistribution, const char *role, BcError *e) {
    for (size_t i = 0; i < yyjson_mut_arr_size(artifacts); i++) {
        yyjson_mut_val *old = yyjson_mut_arr_get(artifacts, i);
        if (!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, "artifact_id")), id))
            return !strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, "content_hash")), hash) &&
                           !strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, "media_type")), media) &&
                           !strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old, "redistribution")),
                                   redistribution)
                       ? BC_OK
                       : bi_error(e, BC_CONFLICT, "IMPORT_ARTIFACT_ID_HASH_CONFLICT");
    }
    yyjson_mut_val *artifact = yyjson_mut_obj(d);
    char url[96];
    (void)snprintf(url, sizeof(url), "/api/v1/artifacts/%s/content", id);
    bool ok = artifact && bi_string(d, artifact, "artifact_id", id) &&
              bi_string(d, artifact, "content_hash", hash) && bi_string(d, artifact, "media_type", media) &&
              bi_string(d, artifact, "role", role) && bi_string(d, artifact, "content_url", url) &&
              bi_string(d, artifact, "redistribution", redistribution) &&
              yyjson_mut_arr_append(artifacts, artifact);
    bool seen = false;
    for (size_t i = 0; i < yyjson_mut_arr_size(hashes); i++)
        if (!strcmp(yyjson_mut_get_str(yyjson_mut_arr_get(hashes, i)), hash))
            seen = true;
    if (!seen)
        ok = ok && yyjson_mut_arr_add_strcpy(d, hashes, hash);
    return ok ? BC_OK : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
}
static int compare(const void *a, const void *b) {
    return strcmp(bi_text(*(yyjson_val *const *)a, "id"), bi_text(*(yyjson_val *const *)b, "id"));
}
static BcStatus section(BcAllocator *a, yyjson_mut_doc *d, yyjson_mut_val *list, const char *kind,
                        yyjson_val *array, BcError *e) {
    size_t count = yyjson_arr_size(array);
    if (!count)
        return BC_OK;
    yyjson_val **values = bc_alloc(a, count * sizeof(*values));
    if (!values)
        return bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    for (size_t i = 0; i < count; i++)
        values[i] = yyjson_arr_iter_next(&it);
    qsort(values, count, sizeof(*values), compare);
    yyjson_mut_val *v = yyjson_mut_obj(d), *refs = yyjson_mut_arr(d), *payload = yyjson_mut_obj(d);
    bool ok = v && refs && payload;
    for (size_t i = 0; ok && i < count; i++) {
        if (i && !strcmp(bi_text(values[i - 1], "id"), bi_text(values[i], "id"))) {
            bc_free(a, values);
            return bi_error(e, BC_CONFLICT, "IMPORT_RECORD_DUPLICATE");
        }
        yyjson_mut_val *pin = yyjson_mut_obj(d);
        ok = pin && bi_copy(d, pin, "id", get(values[i], "id")) &&
             bi_copy(d, pin, "content_hash", get(values[i], "content_hash")) &&
             yyjson_mut_arr_append(refs, pin);
    }
    ok = ok && yyjson_mut_obj_add_val(d, payload, "records", refs);
    BcJson frozen = {0};
    char hash[65];
    BcStatus status = ok ? bi_freeze(a, d, payload, BC_BASE_IMPORT_RECORD_BYTES, &frozen, e)
                         : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status =
            bc_canonical_digest(a, BC_CANONICAL_BASE, yyjson_doc_get_root(frozen.doc), "record", hash, e);
    if (status == BC_OK) {
        ok =
            bi_string(d, v, "kind", kind) && yyjson_mut_obj_add_uint(d, v, "record_count", count) &&
            yyjson_mut_obj_add_val(d, v, "record_refs",
                                   yyjson_val_mut_copy(d, get(yyjson_doc_get_root(frozen.doc), "records"))) &&
            bi_string(d, v, "section_hash", hash) && yyjson_mut_arr_append(list, v);
        if (!ok)
            status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    bc_json_free(&frozen);
    bc_free(a, values);
    return status;
}
static BcStatus link_records(BcStore *s, const BcClaimedJob *j, const BcRecordRef *dataset,
                             yyjson_val *records, BcError *e) {
    BcStatus status = BC_OK;
    for (size_t k = 0; status == BC_OK && k < BI_ARRAY_COUNT; k++) {
        yyjson_arr_iter it = yyjson_arr_iter_with(get(records, arrays[k]));
        yyjson_val *v;
        while (status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
            BcRecordRef ref = {"base", kinds[k], bi_text(v, "id"), bi_text(v, "content_hash"), "record"};
            status = bc_store_link(s, j->project, dataset, sections[k], &ref, e);
            if (status == BC_OK && k >= 4)
                status = core_dependencies(s, j->project, kinds[k], v, &ref, e);
            if (status == BC_OK && k < 3)
                status = catalog_dependencies(s, j->project, v, &ref, 0, e);
        }
    }
    return status;
}
BcStatus bi_prepare(BcStore *s, BcSchemaRegistry *schemas, const BcWorkerConfig *cfg, const BcClaimedJob *j,
                    yyjson_val *payload, atomic_bool *stop, BcError *e) {
    yyjson_val *metadata = get(payload, "metadata"), *request = get(payload, "request");
    BcBaseImportMetadata m = {bi_text(metadata, "import_id"),  bi_text(metadata, "job_id"),
                              bi_text(metadata, "dataset_id"), bi_text(metadata, "prepared_revision_id"),
                              bi_text(metadata, "created_at"), bi_text(metadata, "created_by"),
                              bi_text(metadata, "expires_at")};
    BcBaseImportSource sources[BC_BASE_IMPORT_MAX_FILES] = {0};
    char ids[BC_BASE_IMPORT_MAX_FILES][37], media[BC_BASE_IMPORT_MAX_FILES][80],
        redistribution[BC_BASE_IMPORT_MAX_FILES][20];
    size_t count = 0;
    const char *p[] = {s->workspace, j->project, m.import_id};
    PGresult *r = NULL;
    BcStatus status = begin(s, j, m.import_id, stop, e);
    BcJson context = {0}, epd = {0}, epd_profile = {0}, replacement = {0};
    BcJson source_receipts[BC_BASE_IMPORT_MAX_FILES] = {0};
    if (status == BC_OK)
        status = bi_ifc_replacement_context(s, j->project, m.import_id, &replacement, e);
    if (status == BC_OK && replacement.doc &&
        (strcmp(bi_text(get(metadata, "ifc_replacement_context_ref"), "id"),
                 bi_text(yyjson_doc_get_root(replacement.doc), "id")) ||
         strcmp(bi_text(get(metadata, "ifc_replacement_context_ref"), "content_hash"),
                 bi_text(yyjson_doc_get_root(replacement.doc), "content_hash"))))
        status = bi_error(e, BC_INVALID_INPUT, "IFC_REPLACEMENT_CAPTURE_BINDING");
    yyjson_val *context_ref = get(metadata, "ifc_support_context_ref");
    if (status == BC_OK && context_ref) {
        BcRecordRef reference = {"quantity", "SupportContext", bi_text(context_ref, "id"),
                                 bi_text(context_ref, "content_hash"), "content_hash"};
        BcString raw = {0};
        status = bc_store_record_get(s, j->project, &reference, &raw, e);
        if (status == BC_OK)
            status = bc_json_parse(s->allocator, raw.data, raw.len, NULL, &context, e);
        bc_string_free(&raw);
        yyjson_val *value = yyjson_doc_get_root(context.doc), *pin = get(payload, "project_revision"),
                   *project = get(value, "project_revision");
        if (status == BC_OK)
            status = bc_quantity_support_validate(s->allocator, schemas, value, e);
        if (status == BC_OK && (strcmp(bi_text(value, "content_hash"), reference.hash) ||
                                strcmp(bi_text(value, "workspace_id"), j->workspace) ||
                                strcmp(bi_text(value, "project_id"), j->project) ||
                                !bc_json_equal(get(pin, "id"), get(project, "id")) ||
                                !bc_json_equal(get(pin, "content_hash"), get(project, "content_hash"))))
            status = bi_error(e, BC_INVALID_INPUT, "IFC_SUPPORT_PROJECT_PIN");
    }
    if (status == BC_OK)
        status = bi_sql(
            s,
            "SELECT x.artifact_id::text,x.sha256,x.byte_length::text,x.media_type,a.redistribution FROM "
            "carbon.base_import_sources x JOIN carbon.artifacts a "
            "ON(a.workspace_id,a.project_id,a.id)=(x.workspace_id,x.project_id,x.artifact_id) WHERE "
            "x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.import_id=$3::uuid ORDER BY ordinal",
            3, p, NULL, NULL, &r, e);
    if (status == BC_OK && (PQntuples(r) < 1 || PQntuples(r) > (int)BC_BASE_IMPORT_MAX_FILES))
        status = bi_error(e, BC_INVALID_INPUT, "IMPORT_SOURCES_INVALID");
    if (status == BC_OK) {
        count = (size_t)PQntuples(r);
        for (size_t i = 0; i < count; i++) {
            (void)snprintf(ids[i], sizeof(ids[i]), "%s", PQgetvalue(r, (int)i, 0));
            (void)snprintf(sources[i].artifact.sha256, sizeof(sources[i].artifact.sha256), "%s",
                           PQgetvalue(r, (int)i, 1));
            sources[i].artifact.byte_length = strtoull(PQgetvalue(r, (int)i, 2), NULL, 10);
            (void)snprintf(media[i], sizeof(media[i]), "%s", PQgetvalue(r, (int)i, 3));
            (void)snprintf(redistribution[i], sizeof(redistribution[i]), "%s", PQgetvalue(r, (int)i, 4));
            sources[i].artifact_id = ids[i];
            sources[i].media_type = media[i];
        }
    }
    PQclear(r);
    r = NULL;
    for (size_t i = 0; status == BC_OK && i < count; ++i)
        status = bi_source_retrieval_load(s, schemas, j->project, m.import_id, &sources[i], &source_receipts[i], e);
    if (status == BC_OK)
        status = bi_epd_contexts_load(s, j->project, m.import_id, &epd, e);
    if (status == BC_OK &&
        !bc_json_equal(yyjson_doc_get_root(epd.doc), get(metadata, "epd_context_captures")))
        status = bi_error(e, BC_STORAGE_FAILURE, "EPD_JOB_CAPTURE_INTENT_MISMATCH");
    if (status == BC_OK && epd.doc && yyjson_arr_size(yyjson_doc_get_root(epd.doc)) != count)
        status = bi_error(e, BC_STORAGE_FAILURE, "EPD_IMPORT_CAPTURE_SOURCE_INTEGRITY");
    if (status == BC_OK)
        status = bc_store_job_progress(s, j, "parsing", 0, (int64_t)count, e);
    if (status == BC_OK)
        status = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    yyjson_mut_doc *d = bi_doc(s->allocator);
    yyjson_mut_val *all = d ? yyjson_mut_obj(d) : NULL, *issues = d ? yyjson_mut_arr(d) : NULL,
                   *artifacts = d ? yyjson_mut_arr(d) : NULL, *hashes = d ? yyjson_mut_arr(d) : NULL;
    bool ok = all && issues && artifacts && hashes;
    for (size_t k = 0; ok && k < BI_ARRAY_COUNT; k++)
        ok = yyjson_mut_obj_add_val(d, all, arrays[k], yyjson_mut_arr(d));
    if(ok)ok=yyjson_mut_obj_add_val(d,all,"ifc_quantity_derivations",yyjson_mut_arr(d));
    if (status == BC_OK && !ok)
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    bool blocked = false;
    size_t added = 0;
    for (size_t i = 0; status == BC_OK && i < count; i++) {
        if (bi_stopped(cfg, stop)) {
            status = bi_error(e, BC_CANCELLED, "WORKER_STOPPED");
            break;
        }
        BcString bytes = {0};
        BcJson records = {0}, problems = {0}, materialized = {0};
        bool normalized = false;
        if (epd.doc) {
            status = begin(s, j, m.import_id, stop, e);
            if (status == BC_OK)
                status = bc_epd_context_materialize(s, schemas, cfg->jobs.artifacts, j->project,
                                                    yyjson_arr_get(yyjson_doc_get_root(epd.doc), i),
                                                    &materialized, &normalized, e);
            if (status == BC_OK)
                status = bc_store_commit(s, e);
            else
                bc_store_rollback(s);
        }
        if (status != BC_OK) {
            bc_json_free(&materialized);
            break;
        }
        status = bc_artifact_read(cfg->jobs.artifacts, &sources[i].artifact, BC_BASE_IMPORT_SOURCE_BYTES,
                                  &bytes, e);
        BcBaseImportParserOptions parser_options = {
            .document_parser_spool_root = cfg->document_parser_spool_root,
            .stop = stop ? stop : cfg->stop,
            .ifc_support_context = yyjson_doc_get_root(context.doc),
            .epd_normalization_context = normalized ? yyjson_doc_get_root(materialized.doc) : NULL,
            .source_retrieval = get(yyjson_doc_get_root(source_receipts[i].doc), "retrieval"),
            .ifc_model_slot_id = replacement.doc ? bi_text(yyjson_doc_get_root(replacement.doc), "model_id") : NULL};
        if (status == BC_OK)
            status = bc_base_import_parse_source_ex(
                s->allocator, schemas, bi_text(request, "import_kind"), j->workspace, &m, &sources[i],
                (BcStringView){bytes.data, bytes.len}, &parser_options, &records, &problems, e);
        bc_string_free(&bytes);
        for (size_t k = 0; status == BC_OK && k < BI_ARRAY_COUNT; k++) {
            yyjson_mut_val *target = yyjson_mut_obj_get(all, arrays[k]);
            yyjson_arr_iter it = yyjson_arr_iter_with(get(yyjson_doc_get_root(records.doc), arrays[k]));
            yyjson_val *v;
            while ((v = yyjson_arr_iter_next(&it))) {
                status = merge_record(d, target, v, &added, e);
                if (status != BC_OK) {
                    break;
                }
            }
        }
        yyjson_arr_iter quantitative=yyjson_arr_iter_with(get(yyjson_doc_get_root(records.doc),"ifc_quantity_derivations"));yyjson_val *quantity_proof;
        while(status==BC_OK && (quantity_proof=yyjson_arr_iter_next(&quantitative))) {
            size_t proof_count=0;
            status=merge_record(d,yyjson_mut_obj_get(all,"ifc_quantity_derivations"),quantity_proof,&proof_count,e);
        }
        if (status == BC_OK && normalized) {
            yyjson_val *value = yyjson_doc_get_root(materialized.doc);
            yyjson_arr_iter old = yyjson_arr_iter_with(get(value, "evidence"));
            yyjson_val *record;
            while (status == BC_OK && (record = yyjson_arr_iter_next(&old)))
                status = merge_record(d, yyjson_mut_obj_get(all, "evidence"), record, &added, e);
            old = yyjson_arr_iter_with(get(value, "artifacts"));
            while (status == BC_OK && (record = yyjson_arr_iter_next(&old)))
                status = merge_artifact(d, artifacts, hashes, bi_text(record, "artifact_id"),
                                        bi_text(record, "content_hash"), bi_text(record, "media_type"),
                                        bi_text(record, "redistribution"), "source_document", e);
            if (status == BC_OK && !epd_profile.doc)
                status = bi_freeze(s->allocator, d, yyjson_val_mut_copy(d, get(value, "profile")), 2097152,
                                   &epd_profile, e);
        }
        yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_doc_get_root(problems.doc));
        yyjson_val *v;
        while (status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
            if (!strcmp(bi_text(v, "severity"), "blocking"))
                blocked = true;
            yyjson_mut_val *problem = yyjson_val_mut_copy(d, v);
            char location[96];
            (void)snprintf(location, sizeof(location), "/files/%zu", i);
            if (yyjson_mut_arr_size(issues) >= 1024)
                status = bi_error(e, BC_RESOURCE_LIMIT, "IMPORT_ISSUE_LIMIT");
            else if (!problem || !bi_string(d, problem, "subject_id", sources[i].artifact_id) ||
                     !yyjson_mut_obj_put(problem, yyjson_mut_str(d, "path"),
                                         yyjson_mut_strcpy(d, location)) ||
                     !yyjson_mut_arr_append(issues, problem))
                status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        }
        if (status == BC_OK)
            status = merge_artifact(
                d, artifacts, hashes, sources[i].artifact_id, sources[i].artifact.sha256,
                sources[i].media_type, redistribution[i],
                !strcmp(bi_text(request, "import_kind"), "ifc") ? "source_model" : "source_document", e);
        bc_json_free(&records);
        bc_json_free(&problems);
        bc_json_free(&materialized);
    }
    BcJson records = {0}, manifest = {0}, preview = {0};
    if (status == BC_OK)
        status = bi_freeze(s->allocator, d, all, BC_BASE_IMPORT_SOURCE_BYTES, &records, e);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *provenance = d ? yyjson_mut_obj(d) : NULL,
                   *section_array = d ? yyjson_mut_arr(d) : NULL;
    bool native_source = cfg->document_parser_spool_root && *cfg->document_parser_spool_root &&
                         (!strcmp(bi_text(request, "import_kind"), "epd_pdf") ||
                          !strcmp(bi_text(request, "import_kind"), "ifc"));
    ok = root && provenance && section_array && bi_string(d, root, "id", m.prepared_revision_id) &&
         bi_string(d, root, "workspace_id", j->workspace) && bi_string(d, root, "created_at", m.created_at) &&
         bi_string(d, root, "created_by", m.created_by) && bi_string(d, root, "dataset_id", m.dataset_id) &&
         bi_string(d, root, "version", "1-prepared") && yyjson_mut_obj_add_bool(d, root, "immutable", true) &&
         bi_string(d, root, "state", "prepared") && bi_string(d, provenance, "import_id", m.import_id) &&
         bi_string(d, provenance, "job_id", j->id) &&
         yyjson_mut_obj_add_val(d, provenance, "source_hashes", hashes) &&
         bi_string(d, provenance, "adapter_id",
                   epd_profile.doc ? "carbon.local.reviewed-structured-epd"
                   : native_source && context.doc && !strcmp(bi_text(request, "import_kind"), "ifc")
                       ? "carbon.local.ifc-core-candidates"
                   : native_source ? "carbon.local.native-source-extraction"
                                   : "carbon.local.source-preservation") &&
         bi_string(d, provenance, "adapter_revision", native_source || epd_profile.doc ? "1.0.0" : "0.1.0") &&
         bi_string(d, provenance, "prepared_at", m.created_at) &&
         bi_string(d, provenance, "source_role", "project_assumption") &&
         yyjson_mut_obj_add_val(d, root, "import_provenance", provenance) &&
         yyjson_mut_obj_add_val(d, root, "sections", section_array) &&
         yyjson_mut_obj_add_val(d, root, "artifacts", artifacts) &&
         yyjson_mut_obj_add_val(d, root, "issues", issues);
    if (status == BC_OK && !ok)
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    for (size_t k = 0; status == BC_OK && k < BI_ARRAY_COUNT; k++)
        status = section(s->allocator, d, section_array, sections[k],
                         get(yyjson_doc_get_root(records.doc), arrays[k]), e);
    if (status == BC_OK && !strcmp(bi_text(request, "import_kind"), "ifc") &&
        yyjson_arr_size(get(yyjson_doc_get_root(records.doc), "model_revisions"))) {
        status = begin(s, j, m.import_id, stop, e);
        if (status == BC_OK)
            status = bi_sql(s,
                            "SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                            "AND namespace='base' AND slot_kind='model' AND slot_id=$2::uuid",
                            2, p, NULL, NULL, &r, e);
        bool active_model = status == BC_OK && PQntuples(r) != 0;
        PQclear(r);
        r = NULL;
        if (status == BC_OK && (active_model || yyjson_arr_size(get(yyjson_doc_get_root(records.doc),
                                                                    "model_revisions")) != 1)) {
            blocked = true;
            status =
                bi_issue(d, issues, replacement.doc ? "IFC_REPLACEMENT_REVIEW_REQUIRED" : "IFC_EXPLICIT_REPLACEMENT_REQUIRED", "blocking", "/files",
                         replacement.doc
                             ? "New immutable IFC candidates are prepared for explicit model-slot replacement. The existing model stays active until the separate replacement command is confirmed and committed."
                             : "This project already has an active model, or this source contains several models. Initial import cannot choose or replace the active model implicitly.",
                         replacement.doc
                             ? "Inspect the replacement preview, review exact identity mappings and new Evidence, then explicitly commit the confirmed transfer or acknowledge discarded bindings."
                             : "Use explicit replacement import with the exact current Project and previous Model revision, and supply one replacement model.",
                         e);
        }
        if (status == BC_OK)
            status = bc_store_commit(s, e);
        else
            bc_store_rollback(s);
    }
    if (status == BC_OK)
        status = bi_seal(s->allocator, d, root, "content_hash", "record", &manifest, e);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "DatasetManifest", yyjson_doc_get_root(manifest.doc), e);
    yyjson_val *mv = yyjson_doc_get_root(manifest.doc);
    root = d ? yyjson_mut_obj(d) : NULL;
    yyjson_mut_val *dataset = d ? yyjson_mut_obj(d) : NULL;
    ok = root && dataset && bi_string(d, root, "id", m.import_id) &&
         bi_string(d, root, "workspace_id", j->workspace) && bi_string(d, root, "created_at", m.created_at) &&
         bi_string(d, root, "created_by", m.created_by) && bi_string(d, root, "project_id", j->project) &&
         bi_copy(d, root, "project_revision", get(payload, "project_revision")) &&
         bi_copy(d, root, "source_hashes", get(get(mv, "import_provenance"), "source_hashes")) &&
         bi_string(d, root, "state", blocked ? "blocked" : "ready") &&
         yyjson_mut_obj_add_uint(d, root, "added_count", added) &&
         yyjson_mut_obj_add_uint(d, root, "removed_count", 0) &&
         yyjson_mut_obj_add_uint(d, root, "changed_count", 0) &&
         bi_copy(d, root, "issues", get(mv, "issues")) &&
         yyjson_mut_obj_add_bool(d, root, "committable", !blocked) &&
         bi_string(d, root, "expires_at", m.expires_at) && bi_copy(d, dataset, "id", get(mv, "id")) &&
         bi_copy(d, dataset, "content_hash", get(mv, "content_hash")) &&
         yyjson_mut_obj_add_val(d, root, "dataset_revision_ref", dataset);
    if (status == BC_OK)
        status = ok ? bi_seal(s->allocator, d, root, "preview_hash", "preview", &preview, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "base", "ImportPreview", yyjson_doc_get_root(preview.doc), e);
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_PREPARED);
    if (status == BC_OK && epd_profile.doc) {
        status = begin(s, j, m.import_id, stop, e);
        if (status == BC_OK)
            status = bi_epd_contexts_check(s, schemas, cfg->jobs.artifacts, j->project, m.import_id, e);
        yyjson_val *profile = yyjson_doc_get_root(epd_profile.doc),
                   *registry = get(profile, "module_registry");
        if (status == BC_OK)
            status = bi_record(s, j->project, "ModuleRegistryRevision", registry, "record", e);
        if (status == BC_OK)
            status = bi_record(s, j->project, "MethodologyProfileRevision", profile, "record", e);
        BcRecordRef from = {"base", "MethodologyProfileRevision", bi_text(profile, "id"),
                            bi_text(profile, "content_hash"), "record"},
                    to = {"base", "ModuleRegistryRevision", bi_text(registry, "id"),
                          bi_text(registry, "content_hash"), "record"};
        if (status == BC_OK)
            status = bc_store_link(s, j->project, &from, "module_registry", &to, e);
        if (status == BC_OK)
            status = bc_store_commit(s, e);
        else
            bc_store_rollback(s);
    }
    yyjson_val *applications =
        get(get(yyjson_doc_get_root(context.doc), "application_requirements_resource"), "payload");
    yyjson_arr_iter application_iterator = yyjson_arr_iter_with(applications);
    yyjson_val *application;
    while (status == BC_OK && (application = yyjson_arr_iter_next(&application_iterator))) {
        status = begin(s, j, m.import_id, stop, e);
        if (status == BC_OK)
            status = bc_schema_validate(schemas, "base", "ApplicationRequirementSet", application, e);
        if (status == BC_OK)
            status = bi_record(s, j->project, "ApplicationRequirementSet", application, "record", e);
        if (status == BC_OK)
            status = bc_store_commit(s, e);
        else
            bc_store_rollback(s);
    }
    if (status == BC_OK)
        status =
            stage(s, schemas, cfg->jobs.artifacts, j, m.import_id, yyjson_doc_get_root(records.doc), stop, e);
    if(status==BC_OK)status=stage_quantity_proofs(s,schemas,j,m.import_id,yyjson_doc_get_root(records.doc),stop,e);
    if (status == BC_OK && cfg->observe)
        cfg->observe(cfg->observe_context, BC_WORKER_BEFORE_COMMIT);
    if (status == BC_OK)
        status = bi_actor(s, j, e);
    if (status == BC_OK)
        status = bi_lock_project(s, j->project, e);
    if (status == BC_OK)
        status = bc_store_job_fence(s, j, e);
    if (status == BC_OK && bi_stopped(cfg, stop))
        status = bi_error(e, BC_CANCELLED, "WORKER_STOPPED");
    if (status == BC_OK)
        status = bi_sources_verify(s, cfg->jobs.artifacts, j->project, m.import_id, e);
    for (size_t i = 0; status == BC_OK && i < count; ++i) {
        BcJson rechecked = {0};
        status = bi_source_retrieval_load(s, schemas, j->project, m.import_id, &sources[i], &rechecked, e);
        if (status == BC_OK &&
            ((!!rechecked.doc != !!source_receipts[i].doc) ||
             (rechecked.doc && !bc_json_equal(yyjson_doc_get_root(rechecked.doc),
                                                yyjson_doc_get_root(source_receipts[i].doc)))))
            status = bi_error(e, BC_STORAGE_FAILURE, "SOURCE_RETRIEVAL_CAPTURE_CHANGED");
        bc_json_free(&rechecked);
    }
    if (status == BC_OK)
        status = bi_epd_contexts_check(s, schemas, cfg->jobs.artifacts, j->project, m.import_id, e);
    if (status == BC_OK)
        status = bi_record(s, j->project, "DatasetManifest", mv, "record", e);
    BcRecordRef ref = {"base", "DatasetManifest", bi_text(mv, "id"), bi_text(mv, "content_hash"), "record"};
    if (status == BC_OK)
        status = link_records(s, j, &ref, yyjson_doc_get_root(records.doc), e);
    if (status == BC_OK && epd_profile.doc) {
        yyjson_val *profile = yyjson_doc_get_root(epd_profile.doc);
        BcRecordRef target = {"base", "MethodologyProfileRevision", bi_text(profile, "id"),
                              bi_text(profile, "content_hash"), "record"};
        status = bc_store_link(s, j->project, &ref, "methodology_profile", &target, e);
    }
    yyjson_val *pv = yyjson_doc_get_root(preview.doc);
    if (status == BC_OK)
        status = bi_record(s, j->project, "ImportPreview", pv, "preview", e);
    const char *pp[] = {j->workspace,
                        j->project,
                        m.import_id,
                        bi_text(pv, "preview_hash"),
                        ref.id,
                        ref.hash,
                        blocked ? "false" : "true"};
    if (status == BC_OK)
        status = bi_sql(
            s,
            "INSERT INTO "
            "carbon.base_import_prepares(workspace_id,project_id,import_id,preview_hash,dataset_revision_id,"
            "dataset_hash,committable) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::uuid,$6,$7::boolean)",
            7, pp, NULL, NULL, &r, e);
    PQclear(r);
    r = NULL;
    char result[256];
    int n = snprintf(result, sizeof(result),
                     "{\"resource_type\":\"import_preview\",\"resource_id\":\"%s\",\"content_hash\":\"%s\"}",
                     m.import_id, bi_text(pv, "preview_hash"));
    if (status == BC_OK)
        status = bc_store_job_progress(s, j, "prepared", (int64_t)count, (int64_t)count, e);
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
    bc_json_free(&records);
    bc_json_free(&context);
    bc_json_free(&epd);
    bc_json_free(&epd_profile);
    bc_json_free(&replacement);
    for (size_t i = 0; i < BC_BASE_IMPORT_MAX_FILES; ++i)
        bc_json_free(&source_receipts[i]);
    bc_json_free(&manifest);
    bc_json_free(&preview);
    yyjson_mut_doc_free(d);
    return status;
}
