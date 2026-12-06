#define _POSIX_C_SOURCE 200809L
#include "completeness.h"
#include "whole_life_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define INVENTORY_SOURCE_BYTES (4u * 1024u * 1024u)
#define INVENTORY_SUPPORT_LIMIT 20000u
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *s = get(v, key);
    return yyjson_is_str(s) && !memchr(yyjson_get_str(s), 0, yyjson_get_len(s)) ? yyjson_get_str(s) : "";
}
static BcStatus memory(BcError *e) {
    return bc_api_error(e, BC_OUT_OF_MEMORY, "INVENTORY_MEMORY");
}
static BcStatus integer(yyjson_val *v, const char *key, uint64_t minimum, uint64_t maximum, uint64_t *out,
                        BcError *e) {
    BcStringView raw = bc_json_number(get(v, key));
    if (!raw.data || !raw.len || raw.len > 20)
        return bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_INTEGER_INVALID");
    uint64_t value = 0;
    for (size_t i = 0; i < raw.len; ++i) {
        if (raw.data[i] < '0' || raw.data[i] > '9')
            return bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_INTEGER_INVALID");
        uint64_t digit = (uint64_t)(raw.data[i] - '0');
        if (digit > maximum || value > (maximum - digit) / 10u)
            return bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_INTEGER_INVALID");
        value = value * 10u + digit;
    }
    if (value < minimum)
        return bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_INTEGER_INVALID");
    *out = value;
    return BC_OK;
}
static yyjson_mut_val *pin(yyjson_mut_doc *d, yyjson_val *v) {
    yyjson_mut_val *p = yyjson_mut_obj(d);
    return p && bc_api_copy_member(d, p, "id", v) && bc_api_copy_member(d, p, "content_hash", v) ? p : NULL;
}
static bool metadata(yyjson_mut_doc *d, yyjson_mut_val *v, BcStore *s, const char *id, const char *now) {
    return v && bc_api_put_string(d, v, "id", id) && bc_api_put_string(d, v, "workspace_id", s->workspace) &&
           bc_api_put_string(d, v, "created_at", now) && bc_api_put_string(d, v, "created_by", s->subject);
}
static BcStatus seal(BcSchemaRegistry *schemas, const char *family, const char *kind, yyjson_mut_doc *d,
                     BcJson *out, BcError *e) {
    char hash[65];
    BcStatus st = bc_api_seal(d, hash, e);
    if (st == BC_OK)
        st = wl_freeze(d, out, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, family, kind, yyjson_doc_get_root(out->doc), e);
    return st;
}
static BcRecordRef ref(const char *kind, yyjson_val *v) {
    return (BcRecordRef){"base", kind, text(v, "id"), text(v, "content_hash"), "record"};
}
static BcStatus put(BcStore *s, const char *project, const char *kind, yyjson_val *v, BcError *e) {
    BcString b = {0};
    BcStatus st = bc_canonical_encode(s->allocator, BC_CANONICAL_JSON, v, NULL, &b, e);
    BcRecordRef r = ref(kind, v);
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &r, (BcStringView){b.data, b.len}, e);
    bc_string_free(&b);
    return st;
}
void bc_api_inventory_sources_free(BcInventorySources *s) {
    if (!s)
        return;
    bc_domain_graph_free(&s->graph);
    bc_json_free(&s->base_context);
    bc_json_free(&s->resources);
    bc_json_free(&s->support);
    bc_json_free(&s->artifacts);
    *s = (BcInventorySources){0};
}
/* These roots are current EXT resource slots. Historical scenario/review
 * ancestry never supplies current member facts. Stop at BASE and add only its
 * Evidence anchors; their current exact review heads are queried separately. */
static const char ext_closure[] =
    "WITH RECURSIVE x(namespace,kind,id,hash) AS(SELECT namespace,record_kind,record_id,content_hash "
    "FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='whole_life' "
    "AND slot_kind LIKE 'resource.%' UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash "
    "FROM carbon.record_edges e JOIN x ON(x.namespace,x.kind,x.id,x.hash)="
    "(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid "
    "AND e.project_id=$2::uuid AND x.namespace='whole_life' AND x.kind NOT IN"
    "('InputAcceptanceReview','InputReviewDecision')) ";
static BcStatus ext_resources(BcStore *s, BcSchemaRegistry *schemas, const char *project, BcJson *out,
                              BcError *e) {
    PGresult *rows = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "SELECT r.raw_bytes,r.content_hash FROM carbon.heads h JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='whole_life' "
        "AND h.slot_kind LIKE 'resource.%' ORDER BY h.slot_kind LIMIT 9",
        2, (const char *[]){s->workspace, project}, &rows, e);
    if (st == BC_OK && PQntuples(rows) > 7)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "INVENTORY_RESOURCE_LIMIT");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *a = d ? yyjson_mut_arr(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, a);
    if (st == BC_OK && !a)
        st = memory(e);
    for (int i = 0; st == BC_OK && i < PQntuples(rows); ++i) {
        BcJson j = {0};
        st = bc_api_bytea_json(rows, i, 0, &j, e);
        yyjson_val *v = yyjson_doc_get_root(j.doc);
        char hash[65];
        if (st == BC_OK)
            st = bc_schema_validate(schemas, "whole_life", "ExtensionResourceRevision", v, e);
        if (st == BC_OK)
            st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, v, "record", hash, e);
        if (st == BC_OK && (strcmp(hash, PQgetvalue(rows, i, 1)) || strcmp(hash, text(v, "content_hash"))))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_RESOURCE_INTEGRITY");
        if (st == BC_OK)
            st = wl_access(s, project, "ExtensionResourceRevision", v, e);
        if (st == BC_OK && !yyjson_mut_arr_append(a, yyjson_val_mut_copy(d, v)))
            st = memory(e);
        bc_json_free(&j);
    }
    if (st == BC_OK)
        st = wl_freeze(d, out, e);
    yyjson_mut_doc_free(d);
    PQclear(rows);
    return st;
}
static BcStatus ext_support(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                            BcInventorySources *out, BcError *e) {
    char sql[6000];
    (void)snprintf(
        sql, sizeof(sql),
        "%s , anchors AS(SELECT r.kind,r.id,r.content_hash,r.raw_bytes "
        "FROM x JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "($1::uuid,$2::uuid,x.namespace,x.kind,x.id,x.hash) WHERE x.namespace='base' AND x.kind='Evidence'), "
        "selected AS(SELECT kind,id,content_hash,raw_bytes FROM anchors UNION SELECT "
        "r.kind,r.id,r.content_hash,r.raw_bytes "
        "FROM anchors a JOIN carbon.heads h "
        "ON(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id)="
        "($1::uuid,$2::uuid,'base','review.Evidence',a.id) JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) JOIN "
        "carbon.record_edges e "
        "ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) WHERE e.relation='subject' "
        "AND(e.target_namespace,e.target_kind,e.target_id,e.target_hash)=('base','Evidence',a.id,a.content_"
        "hash) "
        "AND r.kind='ReviewDecision') SELECT kind,content_hash,raw_bytes FROM selected ORDER BY kind,id "
        "LIMIT 20001",
        ext_closure);
    PGresult *rows = NULL;
    BcStatus st = bc_api_db_query(s, sql, 2, (const char *[]){s->workspace, project}, &rows, e);
    if (st == BC_OK && (unsigned)PQntuples(rows) > INVENTORY_SUPPORT_LIMIT)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "INVENTORY_SUPPORT_LIMIT");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *a = d ? yyjson_mut_arr(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, a);
    if (st == BC_OK && !a)
        st = memory(e);
    size_t total = 0;
    for (int i = 0; st == BC_OK && i < PQntuples(rows); ++i) {
        BcJson j = {0};
        st = bc_api_bytea_json(rows, i, 2, &j, e);
        yyjson_val *v = yyjson_doc_get_root(j.doc);
        const char *kind = PQgetvalue(rows, i, 0);
        char hash[65];
        if (st == BC_OK)
            st = bc_schema_validate(schemas, "base", kind, v, e);
        if (st == BC_OK)
            st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
        if (st == BC_OK && strcmp(hash, PQgetvalue(rows, i, 1)))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_SUPPORT_INTEGRITY");
        size_t size = j.doc ? yyjson_doc_get_read_size(j.doc) : 0;
        if (size > INVENTORY_SOURCE_BYTES || total > 64u * 1024u * 1024u - size)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "INVENTORY_SUPPORT_LIMIT");
        total += size;
        yyjson_mut_val *item = d ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK && !(item && bc_api_put_string(d, item, "definition", kind) &&
                             yyjson_mut_obj_add_val(d, item, "record", yyjson_val_mut_copy(d, v)) &&
                             yyjson_mut_arr_append(a, item)))
            st = memory(e);
        bc_json_free(&j);
    }
    if (st == BC_OK)
        st = wl_freeze(d, &out->support, e);
    yyjson_mut_doc_free(d);
    PQclear(rows);
    yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_doc_get_root(out->support.doc));
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it)))
        st = bc_domain_graph_add(&out->graph, "base", text(v, "definition"), get(v, "record"), false, false,
                                 e);
    return st;
}
static BcStatus source_artifacts(const BcApiConfig *cfg, BcStore *s, const char *project,
                                 BcInventorySources *out, BcError *e) {
    /* Bounded UUID syntax comes from already validated Evidence records. The
     * query binds the array as data and locks every current per-actor grant. */
    if (out->graph.count > 160000u)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "INVENTORY_SOURCE_LIMIT");
    char *ids = malloc(out->graph.count * 37u + 3u);
    if (!ids)
        return memory(e);
    size_t used = 0, count = 0;
    ids[used++] = '{';
    for (size_t i = 0; i < out->graph.count; ++i) {
        const BcDomainEntry *entry = out->graph.entries + i;
        if (strcmp(entry->namespace_name, "base") || strcmp(entry->kind, "Evidence"))
            continue;
        const char *id = text(entry->value, "source_document_id");
        if (!bc_api_identifier(id)) {
            free(ids);
            return bc_api_error(e, BC_INVALID_INPUT, "INVENTORY_SOURCE_ID_INVALID");
        }
        if (count++)
            ids[used++] = ',';
        memcpy(ids + used, id, 36);
        used += 36;
    }
    ids[used++] = '}';
    ids[used] = 0;
    PGresult *rows = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "WITH requested AS(SELECT DISTINCT unnest($3::uuid[]) id), grants AS MATERIALIZED(SELECT artifact_id "
        "FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$4 "
        "AND actor_sub=$5 AND active FOR SHARE) SELECT "
        "a.id::text,a.sha256,a.byte_length::text,a.media_type,a.redistribution "
        "FROM requested x LEFT JOIN carbon.artifacts a "
        "ON(a.workspace_id,a.project_id,a.id)=($1::uuid,$2::uuid,x.id) "
        "AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) "
        "ORDER BY x.id",
        5, (const char *[]){s->workspace, project, ids, s->issuer, s->subject}, &rows, e);
    free(ids);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *a = d ? yyjson_mut_arr(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, a);
    if (st == BC_OK && !a)
        st = memory(e);
    for (int i = 0; st == BC_OK && i < PQntuples(rows); ++i) {
        if (PQgetisnull(rows, i, 0)) {
            st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
            break;
        }
        BcArtifact artifact = {0};
        (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", PQgetvalue(rows, i, 1));
        artifact.byte_length = strtoull(PQgetvalue(rows, i, 2), NULL, 10);
        if (cfg) {
            int fd = -1;
            st = bc_artifact_open_verified(cfg->artifacts, &artifact, &fd, e);
            if (fd >= 0)
                (void)close(fd);
        }
        yyjson_mut_val *item = d ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK && !(item && bc_api_put_string(d, item, "artifact_id", PQgetvalue(rows, i, 0)) &&
                             bc_api_put_string(d, item, "content_hash", artifact.sha256) &&
                             bc_api_put_string(d, item, "media_type", PQgetvalue(rows, i, 3)) &&
                             bc_api_put_string(d, item, "redistribution", PQgetvalue(rows, i, 4)) &&
                             yyjson_mut_arr_append(a, item)))
            st = memory(e);
    }
    if (st == BC_OK)
        st = wl_freeze(d, &out->artifacts, e);
    yyjson_mut_doc_free(d);
    PQclear(rows);
    return st;
}
BcStatus bc_api_inventory_sources_load(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                       const char *project, yyjson_val *current, BcInventorySources *out,
                                       BcError *e) {
    *out = (BcInventorySources){0};
    if ((cfg && !cfg->artifacts) || !s || !s->authorized || !s->in_transaction || !bc_api_identifier(project))
        return bc_api_error(e, BC_INVALID_INPUT, "INVENTORY_SOURCE_ARGUMENT");
    BcStatus st = bc_domain_graph_load(s, schemas, project, current, &out->graph, e);
    if (st == BC_OK)
        st = ext_resources(s, schemas, project, &out->resources, e);
    if (st == BC_OK)
        st = ext_support(s, schemas, project, out, e);
    if (st == BC_OK)
        st = source_artifacts(cfg, s, project, out, e);
    const BcDomainEntry *profile = bc_domain_graph_find(&out->graph, "base", "MethodologyProfileRevision",
                                                        text(current, "methodology_profile_revision_id"));
    yyjson_val *scope = NULL;
    for (size_t i = 0; st == BC_OK && i < out->graph.count; ++i) {
        const BcDomainEntry *entry = out->graph.entries + i;
        if (!strcmp(entry->namespace_name, "base") && !strcmp(entry->kind, "RevisionedResource") &&
            !strcmp(text(entry->value, "resource_type"), "assessment_scope")) {
            if (scope)
                st = bc_api_error(e, BC_CONFLICT, "INVENTORY_SCOPE_AMBIGUOUS");
            scope = get(entry->value, "payload");
        }
    }
    if (st == BC_OK && (!profile || !scope))
        st = bc_api_error(e, BC_INVALID_INPUT, "INVENTORY_PROFILE_SCOPE_REQUIRED");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    bool ok = v && bc_api_put_string(d, v, "workspace_id", s->workspace) &&
              bc_api_put_string(d, v, "project_id", project);
    if (st == BC_OK)
        ok = ok && yyjson_mut_obj_add_val(d, v, "project_revision", yyjson_val_mut_copy(d, current)) &&
             yyjson_mut_obj_add_val(d, v, "methodology_profile", yyjson_val_mut_copy(d, profile->value)) &&
             yyjson_mut_obj_add_val(d, v, "assessment_scope", yyjson_val_mut_copy(d, scope)) &&
             yyjson_mut_obj_add_val(d, v, "source_artifacts",
                                    yyjson_val_mut_copy(d, yyjson_doc_get_root(out->artifacts.doc)));
    const char *arrays[] = {"material_uses", "evidence", "review_decisions"};
    const char *kinds[] = {"MaterialUseRevision", "Evidence", "ReviewDecision"};
    for (size_t k = 0; st == BC_OK && k < 3; ++k) {
        yyjson_mut_val *a = d ? yyjson_mut_arr(d) : NULL;
        ok = ok && a;
        for (size_t i = 0; ok && i < out->graph.count; ++i) {
            const BcDomainEntry *entry = out->graph.entries + i;
            if (!strcmp(entry->namespace_name, "base") && !strcmp(entry->kind, kinds[k]))
                ok = yyjson_mut_arr_append(a, yyjson_val_mut_copy(d, entry->value));
        }
        ok = ok && yyjson_mut_obj_add_val(d, v, arrays[k], a);
    }
    if (st == BC_OK)
        st = ok ? wl_freeze(d, &out->base_context, e) : memory(e);
    yyjson_mut_doc_free(d);
    if (st != BC_OK)
        bc_api_inventory_sources_free(out);
    return st;
}
static BcStatus catalog_next(BcStore *s, BcSchemaRegistry *schemas, BcInventorySources *sources,
                             const char *project, const char *id, const char *now, yyjson_val *evidence,
                             BcJson *out, BcRecordRef *previous, BcError *e) {
    yyjson_val *old = NULL;
    for (size_t i = 0; i < sources->graph.count; ++i) {
        const BcDomainEntry *entry = sources->graph.entries + i;
        if (!strcmp(entry->namespace_name, "base") && !strcmp(entry->kind, "RevisionedResource") &&
            !strcmp(text(entry->value, "resource_type"), "manual_catalog")) {
            if (old)
                return bc_api_error(e, BC_CONFLICT, "INVENTORY_CATALOG_AMBIGUOUS");
            old = entry->value;
        }
    }
    uint64_t version = 0;
    if (old) {
        BcStatus status = integer(old, "version", 1, 9007199254740990ULL, &version, e);
        if (status != BC_OK)
            return status;
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    yyjson_mut_val *payload =
        d ? (old ? yyjson_val_mut_copy(d, get(old, "payload")) : yyjson_mut_obj(d)) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    bool ok = metadata(d, v, s, id, now) && payload && bc_api_put_string(d, v, "project_id", project) &&
              bc_api_put_string(d, v, "resource_type", "manual_catalog") &&
              yyjson_mut_obj_add_uint(d, v, "version", version + 1) &&
              yyjson_mut_obj_add_val(d, v, "previous_revision", old ? pin(d, old) : yyjson_mut_null(d));
    if (!old) {
        const char *keys[] = {"products", "declarations", "impacts", "evidence"};
        for (size_t i = 0; ok && i < 4; ++i)
            ok = yyjson_mut_obj_add_arr(d, payload, keys[i]) != NULL;
    }
    ok = ok &&
         yyjson_mut_arr_append(yyjson_mut_obj_get(payload, "evidence"), yyjson_val_mut_copy(d, evidence)) &&
         yyjson_mut_obj_add_val(d, v, "payload", payload);
    BcStatus st = ok ? seal(schemas, "base", "RevisionedResource", d, out, e) : memory(e);
    yyjson_mut_doc_free(d);
    *previous = old ? ref("RevisionedResource", old) : (BcRecordRef){0};
    return st;
}
static BcStatus register_source(BcStore *s, const char *project, yyjson_val *current, const char *artifact_id,
                                const BcArtifact *source, BcError *e) {
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)source->byte_length);
    PGresult *rows = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "INSERT INTO "
        "carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,visibility,redistribution,"
        "parent_namespace,parent_kind,parent_id) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,'restricted','unknown',"
        "'base','Project',$7::uuid) RETURNING id",
        7,
        (const char *[]){s->workspace, project, artifact_id, source->sha256, length,
                         BC_INVENTORY_DECLARATION_MEDIA_TYPE, text(current, "id")},
        &rows, e);
    PQclear(rows);
    rows = NULL;
    if (st == BC_OK)
        st = bc_api_db_query(
            s,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING artifact_id",
            5, (const char *[]){s->workspace, project, artifact_id, s->issuer, s->subject}, &rows, e);
    PQclear(rows);
    return st;
}
static BcStatus evidence_next(BcStore *s, BcSchemaRegistry *schemas, const char *id, const char *artifact_id,
                              const char *now, const BcArtifact *source, const BcString *bytes, BcJson *out,
                              BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    yyjson_mut_val *locator = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    bool ok = metadata(d, v, s, id, now) && locator && bc_api_put_string(d, locator, "kind", "json") &&
              bc_api_put_string(d, locator, "pointer", "") &&
              yyjson_mut_obj_add_val(d, v, "locator", locator) &&
              bc_api_put_string(d, v, "source_document_id", artifact_id) &&
              bc_api_put_string(d, v, "source_content_hash", source->sha256) &&
              yyjson_mut_obj_add_strncpy(d, v, "source_text", bytes->data, bytes->len) &&
              bc_api_put_string(d, v, "supported_claim",
                                "Project-authored inventory declaration; source anchor and ProjectContext "
                                "acceptance require separate reviews.");
    BcStatus st = ok ? seal(schemas, "base", "Evidence", d, out, e) : memory(e);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus receipt_next(BcStore *s, BcSchemaRegistry *schemas, const char *project, const char *id,
                             const char *artifact_id, const char *now, const BcArtifact *source,
                             yyjson_val *before, yyjson_val *after, yyjson_val *evidence, yyjson_val *catalog,
                             yyjson_val *input, BcJson *out, BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *a = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    bool ok = metadata(d, v, s, id, now) && bc_api_put_string(d, v, "project_id", project) && a &&
              bc_api_put_string(d, a, "artifact_id", artifact_id) &&
              bc_api_put_string(d, a, "content_hash", source->sha256) &&
              yyjson_mut_obj_add_uint(d, a, "byte_length", source->byte_length) &&
              bc_api_put_string(d, a, "media_type", BC_INVENTORY_DECLARATION_MEDIA_TYPE) &&
              yyjson_mut_obj_add_val(d, v, "source", a) &&
              yyjson_mut_obj_add_val(d, v, "source_project_revision", pin(d, before)) &&
              yyjson_mut_obj_add_val(d, v, "project_revision", pin(d, after)) &&
              yyjson_mut_obj_add_val(d, v, "evidence_revision", pin(d, evidence)) &&
              yyjson_mut_obj_add_val(d, v, "catalog_resource_revision", pin(d, catalog)) &&
              bc_api_copy_member(d, v, "reason", input);
    BcStatus st = ok ? seal(schemas, "inventory_rt", "Receipt", d, out, e) : memory(e);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus provenance(BcStore *s, const char *project, yyjson_val *receipt, yyjson_val *closure,
                           BcError *e) {
    BcRecordRef owner = ref("InventoryDeclarationReceipt", receipt);
    yyjson_val *anchor = get(receipt, "evidence_revision");
    BcRecordRef evidence = {"base", "Evidence", text(anchor, "id"), text(anchor, "content_hash"), "record"};
    BcStatus st = bc_store_link(s, project, &owner, "source_anchor", &evidence, e);
    yyjson_arr_iter it;
    yyjson_val *v;
    const char *arrays[] = {"member_refs", "support_refs"};
    const char *relations[] = {"inventory_member", "inventory_scope_support"};
    for (size_t k = 0; st == BC_OK && k < 2; ++k) {
        it = yyjson_arr_iter_with(get(closure, arrays[k]));
        while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
            yyjson_val *revision = get(v, "revision");
            const char *ns = !strcmp(text(v, "namespace"), "base") ? "base" : "whole_life";
            BcRecordRef target = {ns, text(v, "definition"), text(revision, "id"),
                                  text(revision, "content_hash"), "record"};
            st = bc_store_link(s, project, &owner, relations[k], &target, e);
        }
    }
    it = yyjson_arr_iter_with(get(closure, "evidence_refs"));
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        BcRecordRef target = {"base", "Evidence", text(v, "id"), text(v, "content_hash"), "record"};
        st = bc_store_link(s, project, &owner, "justification", &target, e);
    }
    it = yyjson_arr_iter_with(get(closure, "review_refs"));
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        BcRecordRef target = {"base", "ReviewDecision", text(v, "id"), text(v, "content_hash"), "record"};
        st = bc_store_link(s, project, &owner, "source_approval_at_authoring", &target, e);
    }
    return st;
}
static void response_headers(yyjson_val *v, BcApiResponse *out) {
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", text(v, "project_id"));
    (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/completeness/0.1.0/declarations/%s",
                   text(v, "id"));
    (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", text(v, "content_hash"));
}
static BcStatus receipt_access(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const char *id,
                               BcJson *receipt, char project[37], BcError *e) {
    BcStatus st = bc_api_record_lookup(s, "base", "InventoryDeclarationReceipt", id, receipt, project, e);
    yyjson_val *v = yyjson_doc_get_root(receipt->doc);
    char hash[65];
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "inventory_rt", "Receipt", v, e);
    if (st == BC_OK)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
    if (st == BC_OK && strcmp(hash, text(v, "content_hash")))
        st = bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_RECEIPT_INTEGRITY");
    BcRecordRef r = ref("InventoryDeclarationReceipt", v);
    if (st == BC_OK)
        st = bc_api_whole_life_record_access(s, project, &r, e);
    BcArtifact artifact = {0};
    yyjson_val *source = get(v, "source");
    (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", text(source, "content_hash"));
    if (st == BC_OK)
        st = integer(source, "byte_length", 1, 16u * 1024u * 1024u, &artifact.byte_length, e);
    if (st == BC_OK) {
        int fd = -1;
        st = bc_artifact_open_verified(cfg->artifacts, &artifact, &fd, e);
        if (fd >= 0)
            (void)close(fd);
    }
    return st;
}
BcStatus bc_api_inventory_declaration_get(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                          const BcApiRequest *req, const char *id, BcApiResponse *out,
                                          BcError *e) {
    if (!cfg || !cfg->artifacts || !req || req->query_count || !bc_api_identifier(id))
        return bc_api_error(e, BC_INVALID_INPUT, "INVENTORY_ARGUMENT");
    BcJson receipt = {0};
    BcStatus st = receipt_access(cfg, s, schemas, id, &receipt, out->authorized_project, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "inventory_rt", "Receipt", &receipt, 200, out, e);
    if (st == BC_OK)
        response_headers(yyjson_doc_get_root(receipt.doc), out);
    bc_json_free(&receipt);
    return st;
}
BcStatus bc_api_inventory_declaration_create(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                             const BcApiRequest *req, const char *project, yyjson_val *input,
                                             BcApiResponse *out, BcError *e) {
    if (!cfg || !cfg->artifacts || !req || req->query_count || !bc_api_identifier(project))
        return bc_api_error(e, BC_INVALID_INPUT, "INVENTORY_ARGUMENT");
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "inventory_rt", "Input", input, e);
    char request_hash[65] = {0};
    bool repeated = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "authorInventoryDeclaration", req->path, input, request_hash, &repeated,
                           out, e);
    if (st == BC_OK && repeated) {
        BcJson old = {0}, verified = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &old, e);
        yyjson_val *v = yyjson_doc_get_root(old.doc);
        if (st == BC_OK)
            st = receipt_access(cfg, s, schemas, text(v, "id"), &verified, out->authorized_project, e);
        if (st == BC_OK &&
            strcmp(text(v, "content_hash"), text(yyjson_doc_get_root(verified.doc), "content_hash")))
            st = bc_api_error(e, BC_STORAGE_FAILURE, "INVENTORY_RECEIPT_REPLAY_PIN");
        if (st == BC_OK)
            response_headers(yyjson_doc_get_root(verified.doc), out);
        bc_json_free(&old);
        bc_json_free(&verified);
        return st;
    }
    BcJson current = {0}, closure = {0}, evidence = {0}, catalog = {0}, next = {0}, receipt = {0};
    BcInventorySources sources = {0};
    BcString bytes = {0};
    if (st == BC_OK)
        st = bc_api_project_guard(s, req, project, true, &current, e);
    yyjson_val *before = yyjson_doc_get_root(current.doc),
               *expected = get(input, "expected_project_revision");
    if (st == BC_OK && (strcmp(text(before, "id"), text(expected, "id")) ||
                        strcmp(text(before, "content_hash"), text(expected, "content_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "STALE_PROJECT");
    if (st == BC_OK)
        st = bc_api_inventory_sources_load(cfg, s, schemas, project, before, &sources, e);
    BcCalculationDiagnostics diagnostics = {0};
    if (st == BC_OK)
        st = bc_inventory_declaration_closure(
            s->allocator, schemas, get(input, "declaration"), yyjson_doc_get_root(sources.base_context.doc),
            yyjson_doc_get_root(sources.resources.doc), NULL, NULL, &diagnostics, &closure, e);
    if (st == BC_OK)
        st = bc_canonical_encode_ex(s->allocator, BC_CANONICAL_JSON, get(input, "declaration"), NULL,
                                    INVENTORY_SOURCE_BYTES, &bytes, e);
    char ids[4][37] = {{0}}, now[32] = {0};
    for (size_t i = 0; st == BC_OK && i < 4; ++i)
        st = bc_api_new_id(ids[i], e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcArtifact source = {0};
    if (st == BC_OK)
        st = bc_artifact_put(cfg->artifacts, bytes.data, bytes.len, &source, e);
    if (st == BC_OK)
        st = register_source(s, project, before, ids[1], &source, e);
    if (st == BC_OK)
        st = evidence_next(s, schemas, ids[2], ids[1], now, &source, &bytes, &evidence, e);
    BcRecordRef previous = {0};
    if (st == BC_OK)
        st = catalog_next(s, schemas, &sources, project, ids[3], now, yyjson_doc_get_root(evidence.doc),
                          &catalog, &previous, e);
    yyjson_val *cv = yyjson_doc_get_root(catalog.doc);
    BcRecordRef cr = ref("RevisionedResource", cv);
    if (st == BC_OK)
        st = put(s, project, "RevisionedResource", cv, e);
    if (st == BC_OK)
        st = bc_domain_payload_add(&sources.graph, "manual_catalog", get(cv, "payload"), e);
    if (st == BC_OK)
        st = bc_domain_graph_publish(&sources.graph, &cr, e);
    BcSlot slot = {"base", "resource.manual_catalog", project};
    if (st == BC_OK)
        st = bc_store_head_cas(s, project, &slot, previous.id ? &previous : NULL, &cr, e);
    if (st == BC_OK)
        st = bc_api_project_advance(s, schemas, project, &current, e);
    if (st == BC_OK)
        st = bc_api_get_project(s, project, &next, e);
    if (st == BC_OK)
        st = receipt_next(s, schemas, project, ids[0], ids[1], now, &source, before,
                          yyjson_doc_get_root(next.doc), yyjson_doc_get_root(evidence.doc), cv, input,
                          &receipt, e);
    if (st == BC_OK)
        st = put(s, project, "InventoryDeclarationReceipt", yyjson_doc_get_root(receipt.doc), e);
    if (st == BC_OK)
        st = provenance(s, project, yyjson_doc_get_root(receipt.doc), yyjson_doc_get_root(closure.doc), e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "inventory_rt", "Receipt", &receipt, 201, out, e);
    if (st == BC_OK)
        response_headers(yyjson_doc_get_root(receipt.doc), out);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "authorInventoryDeclaration", req->path, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    bc_string_free(&bytes);
    bc_api_inventory_sources_free(&sources);
    bc_json_free(&current);
    bc_json_free(&closure);
    bc_json_free(&evidence);
    bc_json_free(&catalog);
    bc_json_free(&next);
    bc_json_free(&receipt);
    return st;
}
