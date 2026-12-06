#include "bc/support_context.h"
#include "domain_store.h"
#include "recommendations.h"
#include "physical_sources.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *str(yyjson_val *root, const char *key) {
    return yyjson_get_str(yyjson_obj_get(root, key));
}
static BcStatus revision(yyjson_val *root, uint64_t *version, BcError *e) {
    BcStringView raw = bc_json_number(yyjson_obj_get(root, "version"));
    char text[32];
    if (!raw.data || raw.len >= sizeof(text))
        return bc_api_error(e, BC_STORAGE_FAILURE, "REVISION_VERSION_INVALID");
    memcpy(text, raw.data, raw.len);
    text[raw.len] = 0;
    errno = 0;
    char *end = NULL;
    unsigned long long n = strtoull(text, &end, 10);
    if (errno || !end || *end || !n || n >= 9007199254740991ULL)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "REVISION_VERSION_LIMIT");
    *version = (uint64_t)n;
    return BC_OK;
}
BcStatus bc_api_project_guard(BcStore *s, const BcApiRequest *req, const char *project, bool require_active,
                              BcJson *current, BcError *e) {
    if (!req->if_match || !req->if_match[0])
        return bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    const char *p[] = {s->workspace, project};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        "SELECT record_id FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace='base' AND slot_kind='project' AND slot_id=$2::uuid FOR UPDATE",
        2, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(r);
    if (st == BC_OK)
        st = bc_api_get_project(s, project, current, e);
    if (st == BC_OK) {
        yyjson_val *root = yyjson_doc_get_root(current->doc);
        char etag[68];
        (void)snprintf(etag, sizeof(etag), "\"%s\"", str(root, "content_hash"));
        if (strcmp(etag, req->if_match))
            st = bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
        else if (require_active && strcmp(str(root, "status"), "active"))
            st = bc_api_error(e, BC_CONFLICT, "PROJECT_NOT_ACTIVE");
    }
    return st;
}
BcStatus bc_api_project_advance(BcStore *s, BcSchemaRegistry *schemas, const char *project, BcJson *current,
                                BcError *e) {
    yyjson_val *old = yyjson_doc_get_root(current->doc);
    uint64_t version = 0;
    BcStatus st = revision(old, &version, e);
    char id[37], now[32], hash[65];
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    yyjson_mut_doc *doc = st == BC_OK ? yyjson_doc_mut_copy(current->doc, NULL) : NULL;
    BcString bytes = {0};
    if (st == BC_OK && !doc)
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    if (st == BC_OK) {
        yyjson_mut_val *root = yyjson_mut_doc_get_root(doc);
        bool ok = bc_api_put_string(doc, root, "id", id) && bc_api_put_string(doc, root, "created_at", now) &&
                  bc_api_put_string(doc, root, "updated_at", now) &&
                  bc_api_put_string(doc, root, "created_by", s->subject) &&
                  yyjson_mut_obj_put(root, yyjson_mut_str(doc, "version"), yyjson_mut_uint(doc, version + 1));
        st = ok ? bc_api_seal(doc, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    }
    if (st == BC_OK)
        st = bc_api_serialize(doc, &bytes, e);
    BcRecordRef previous = {"base", "Project", str(old, "id"), str(old, "content_hash"), "record"};
    BcRecordRef next = {"base", "Project", id, hash, "record"};
    BcSlot slot = {"base", "project", project};
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &next, (BcStringView){bytes.data, bytes.len}, e);
    if (st == BC_OK) {
        const char *p[] = {s->workspace, project, previous.id, previous.hash};
        PGresult *r = NULL;
        st = bc_api_db_query(
            s,
            "SELECT relation,target_namespace,target_kind,target_id,target_hash FROM carbon.record_edges "
            "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' "
            "AND source_kind='Project' AND source_id=$3::uuid AND source_hash=$4",
            4, p, &r, e);
        for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
            BcRecordRef target = {PQgetvalue(r, i, 1), PQgetvalue(r, i, 2), PQgetvalue(r, i, 3),
                                  PQgetvalue(r, i, 4), "record"};
            st = bc_store_link(s, project, &next, PQgetvalue(r, i, 0), &target, e);
        }
        PQclear(r);
    }
    if (st == BC_OK)
        st = bc_store_head_cas(s, project, &slot, &previous, &next, e);
    if (st == BC_OK)
        st = bc_jobs_support_refresh(s, schemas, project, e);
    yyjson_mut_doc_free(doc);
    bc_string_free(&bytes);
    return st;
}
static bool allowed_resource(const char *name) {
    const char *types[] = {
        "assessment_scope", "application_requirements", "quantity_selections", "manual_catalog",
        "transport_plan",   "lifecycle_plan",           "energy_inputs",       "water_inputs",
        "biogenic_stocks",  "recommendation_revisions"};
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++)
        if (!strcmp(name, types[i]))
            return true;
    return false;
}
static BcStatus resource_get(BcStore *s, const char *project, const char *resource, const char *revision_id,
                             BcJson *json, bool *found, BcError *e) {
    char slot[100];
    (void)snprintf(slot, sizeof(slot), "resource.%s", resource);
    const char *p[] = {s->workspace, project, revision_id ? revision_id : slot, resource};
    PGresult *r = NULL;
    BcStatus st = bc_api_db_query(
        s,
        revision_id
            ? "SELECT raw_bytes,octet_length(raw_bytes) FROM carbon.records WHERE workspace_id=$1::uuid "
              "AND project_id=$2::uuid AND namespace='base' AND kind='RevisionedResource' AND id=$3::uuid "
              "AND projection->>'resource_type'=$4 AND octet_length(raw_bytes)<=16777216"
            : "SELECT r.raw_bytes,octet_length(r.raw_bytes) FROM carbon.heads h JOIN carbon.records r "
              "ON (r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
              "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
              "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' "
              "AND h.slot_kind=$3 AND h.slot_id=$2::uuid AND octet_length(r.raw_bytes)<=16777216",
        revision_id ? 4 : 3, p, &r, e);
    *found = st == BC_OK && PQntuples(r) == 1;
    if (*found)
        st = bc_api_bytea_json(r, 0, 0, json, e);
    PQclear(r);
    return st;
}
static BcStatus project_resource(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                 const char *project, const char *resource, yyjson_val *body,yyjson_val *physical_choices,
                                 BcApiResponse *out, BcError *e) {
    if (!bc_api_identifier(project) || !allowed_resource(resource))
        return bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_NOT_FOUND");
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bool writing = !strcmp(req->method, "PUT"), found = false;
    const char *revision_id = NULL;
    for (size_t i = 0; i < req->query_count; i++)
        if (!strcmp(req->queries[i].name, "revision_id"))
            revision_id = req->queries[i].value;
    if (revision_id && !bc_api_identifier(revision_id))
        return bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_REVISION_INVALID");
    BcJson old = {0}, current = {0};
    BcStatus st = writing ? bc_schema_validate(schemas, "base", "ResourceWriteRequest", body, e) : BC_OK;
    if (st == BC_OK && writing &&
        (!str(body, "resource_type") || strcmp(str(body, "resource_type"), resource)))
        st = bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_TYPE_MISMATCH");
    char request_hash[65];
    bool repeated = false;
    if (st == BC_OK && writing)
        st = bc_api_replay(s, req, "putProjectResource", req->path, body, request_hash, &repeated, out, e);
    if (st == BC_OK && repeated && !strcmp(resource, "recommendation_revisions")) {
        BcJson receipt = {0};
        st = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &receipt, e);
        if (st == BC_OK)
            st = bc_api_recommendation_resource_sources(s, schemas, project,
                yyjson_obj_get(yyjson_doc_get_root(receipt.doc), "payload"), NULL, e);
        bc_json_free(&receipt);
    }
    if(st==BC_OK&&repeated&&!strcmp(resource,"transport_plan")){
        BcJson receipt={0};st=bc_json_parse(s->allocator,out->body.data,out->body.len,NULL,&receipt,e);
        if(st==BC_OK)st=bc_api_physical_sources_access(cfg,s,schemas,project,yyjson_obj_get(yyjson_doc_get_root(receipt.doc),"payload"),e);
        bc_json_free(&receipt);
    }
    if(st==BC_OK&&repeated&&!strcmp(resource,"lifecycle_plan")){
        BcJson receipt={0};st=bc_json_parse(s->allocator,out->body.data,out->body.len,NULL,&receipt,e);
        if(st==BC_OK)st=bc_api_override_sources_access(cfg,s,schemas,project,yyjson_obj_get(yyjson_doc_get_root(receipt.doc),"payload"),e);
        bc_json_free(&receipt);
    }
    if (st != BC_OK || repeated)
        return st;
    if (writing)
        st = bc_api_project_guard(s, req, project, true, &current, e);
    if (st == BC_OK)
        st = resource_get(s, project, resource, writing ? NULL : revision_id, &old, &found, e);
    if (st == BC_OK && !writing && found && !strcmp(resource, "recommendation_revisions"))
        st = bc_api_recommendation_resource_sources(s, schemas, project,
            yyjson_obj_get(yyjson_doc_get_root(old.doc), "payload"), NULL, e);
    if(st==BC_OK&&!writing&&found&&!strcmp(resource,"transport_plan"))
        st=bc_api_physical_sources_access(cfg,s,schemas,project,yyjson_obj_get(yyjson_doc_get_root(old.doc),"payload"),e);
    if(st==BC_OK&&!writing&&found&&!strcmp(resource,"lifecycle_plan"))
        st=bc_api_override_sources_access(cfg,s,schemas,project,yyjson_obj_get(yyjson_doc_get_root(old.doc),"payload"),e);
    if (st == BC_OK && !writing)
        st = found ? bc_api_json_response(schemas, "RevisionedResource", &old, 200, out, e)
                   : bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_NOT_FOUND");
    yyjson_val *previous = body ? yyjson_obj_get(body, "previous_revision") : NULL;
    yyjson_val *old_root = old.doc ? yyjson_doc_get_root(old.doc) : NULL;
    if (st == BC_OK && writing &&
        ((found && (!yyjson_is_obj(previous) || strcmp(str(previous, "id"), str(old_root, "id")) ||
                    strcmp(str(previous, "content_hash"), str(old_root, "content_hash")))) ||
         (!found && !yyjson_is_null(previous))))
        st = bc_api_error(e, BC_CONFLICT, "RESOURCE_PREVIOUS_REVISION_MISMATCH");
    yyjson_mut_doc *doc = NULL;
    BcDomainGraph graph = {0};
    BcJson physical_sources={0};
    char id[37] = {0}, now[32], hash[65] = {0};
    uint64_t version = 0;
    if (st == BC_OK && writing && found)
        st = revision(old_root, &version, e);
    if (st == BC_OK && writing)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && writing && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (st == BC_OK && writing) {
        doc = yyjson_mut_doc_new(NULL);
        if (!doc)
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
        else {
            yyjson_mut_val *root = yyjson_mut_obj(doc);
            yyjson_mut_doc_set_root(doc, root);
            bool ok = root && bc_api_put_string(doc, root, "id", id) &&
                      bc_api_put_string(doc, root, "project_id", project) &&
                      bc_api_put_string(doc, root, "workspace_id", s->workspace) &&
                      bc_api_put_string(doc, root, "created_by", s->subject) &&
                      bc_api_put_string(doc, root, "created_at", now) &&
                      bc_api_put_string(doc, root, "resource_type", resource) &&
                      yyjson_mut_obj_add_uint(doc, root, "version", version + 1) &&
                      bc_api_copy_member(doc, root, "previous_revision", body) &&
                      bc_api_copy_member(doc, root, "payload", body);
            st = ok ? bc_api_seal(doc, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
        }
        if (st == BC_OK)
            st = bc_api_mut_response(schemas, "RevisionedResource", doc, 201, out, e);
    }
    BcRecordRef next = {"base", "RevisionedResource", id, hash, "record"};
    if (st == BC_OK && writing)
        st = bc_domain_graph_load(s, schemas, project, yyjson_doc_get_root(current.doc), &graph, e);
    if (st == BC_OK && writing && !strcmp(resource, "recommendation_revisions"))
        st = bc_api_recommendation_resource_sources(s, schemas, project, yyjson_obj_get(body, "payload"), &graph, e);
    if(st==BC_OK&&writing&&!strcmp(resource,"transport_plan"))
        st=bc_api_physical_sources_prepare(cfg,s,schemas,project,yyjson_obj_get(body,"payload"),&graph,&physical_sources,e);
    if(st==BC_OK&&writing&&!strcmp(resource,"lifecycle_plan"))
        st=physical_choices?bc_api_override_sources_selected(cfg,s,schemas,project,yyjson_obj_get(body,"payload"),yyjson_obj_get(physical_choices,"source_line_choices"),&graph,&physical_sources,e):bc_api_override_sources_prepare(cfg,s,schemas,project,yyjson_obj_get(body,"payload"),&graph,&physical_sources,e);
    if (st == BC_OK && writing)
        st = bc_domain_payload_add(&graph, resource, yyjson_obj_get(body, "payload"), e);
    if (st == BC_OK && writing)
        st = bc_store_record_put(s, project, &next, (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK && writing)
        st = bc_domain_graph_publish(&graph, &next, e);
    if(st==BC_OK&&writing&&(!strcmp(resource,"transport_plan")||!strcmp(resource,"lifecycle_plan")))
        st=bc_api_physical_sources_publish(s,project,yyjson_doc_get_root(physical_sources.doc),e);
    if(st==BC_OK&&writing&&physical_choices){
        yyjson_val *plan=yyjson_obj_get(body,"payload"),*details=yyjson_obj_get(physical_choices,"details_revision");
        BcRecordRef owner={"base","LifecyclePlan",str(plan,"id"),str(plan,"content_hash"),"record"},target={"base","PhysicalPreviewDetails",str(details,"id"),str(details,"content_hash"),"record"};
        st=bc_store_link(s,project,&owner,"physical_preview_details",&target,e);
    }
    if (st == BC_OK && writing && !strcmp(resource, "recommendation_revisions"))
        st = bc_api_recommendation_links(s, project, yyjson_obj_get(body, "payload"), e);
    if (st == BC_OK && writing) {
        char kind[100];
        (void)snprintf(kind, sizeof(kind), "resource.%s", resource);
        BcSlot slot = {"base", kind, project};
        BcRecordRef expected = {"base", "RevisionedResource", found ? str(old_root, "id") : NULL,
                                found ? str(old_root, "content_hash") : NULL, "record"};
        st = bc_store_head_cas(s, project, &slot, found ? &expected : NULL, &next, e);
    }
    if (st == BC_OK && writing)
        st = bc_api_project_advance(s, schemas, project, &current, e);
    if (st == BC_OK && writing)
        st = bc_store_idempotency_finish(s, "putProjectResource", req->path, req->idempotency_key,
                                         request_hash, 201, (BcStringView){out->body.data, out->body.len}, e);
    bc_domain_graph_free(&graph);
    bc_json_free(&physical_sources);
    yyjson_mut_doc_free(doc);
    bc_json_free(&current);
    bc_json_free(&old);
    return st;
}

BcStatus bc_api_project_resource(BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *project,const char *resource,yyjson_val *body,BcApiResponse *out,BcError *e) {
    return bc_api_project_resource_with_config(NULL,s,schemas,req,project,resource,body,out,e);
}

BcStatus bc_api_project_resource_with_config(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *project,const char *resource,yyjson_val *body,BcApiResponse *out,BcError *e){return project_resource(cfg,s,schemas,req,project,resource,body,NULL,out,e);}
BcStatus bc_api_project_resource_with_physical_choices(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *project,yyjson_val *body,yyjson_val *choices,BcApiResponse *out,BcError *e){return project_resource(cfg,s,schemas,req,project,"lifecycle_plan",body,choices,out,e);}
