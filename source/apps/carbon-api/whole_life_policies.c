#include "whole_life_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static BcStatus profile_check(BcStore *s, const char *project, yyjson_val *body, BcJson *profile,
                              BcError *e) {
    BcStatus st = wl_exact(s, project, "base", "MethodologyProfileRevision",
                           wl_get(body, "base_methodology_profile_ref"), profile, e);
    bool matched = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(wl_get(yyjson_doc_get_root(profile->doc), "allowed_methods"));
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (bc_json_equal(v, wl_get(body, "method")))
            matched = true;
    if (st == BC_OK && !matched)
        st = bc_api_error(e, BC_INVALID_INPUT, "POLICY_METHOD_PROFILE_MISMATCH");
    if (st == BC_OK) {
        yyjson_val *p = yyjson_doc_get_root(profile->doc);
        BcRecordRef ref = {"base", "MethodologyProfileRevision", wl_text(p, "id"), wl_text(p, "content_hash"),
                           "record"};
        st = bc_api_whole_life_record_access(s, project, &ref, e);
    }
    return st;
}
static BcStatus policy_make(BcStore *s, BcSchemaRegistry *schemas, const char *project, yyjson_val *body,
                            yyjson_val *maps, BcJson *out, BcError *e) {
    BcJson profile = {0};
    BcStatus st = profile_check(s, project, body, &profile, e);
    char id[37] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, body) : NULL;
    bool ok = v && bc_api_put_string(d, v, "id", id) &&
              yyjson_mut_obj_add_val(d, v, "module_mappings",
                                     maps ? yyjson_val_mut_copy(d, maps) : yyjson_mut_arr(d));
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? wl_seal(d, "content_hash", "record", out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_val *p = yyjson_doc_get_root(out->doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionPolicy", p, e);
    if (st == BC_OK)
        st = wl_record(s, project, "ExtensionPolicy", p, "content_hash", e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = wl_sql(
            s,
            "INSERT INTO carbon.whole_life_policies(workspace_id,project_id,id,content_hash,created_at) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::timestamptz)",
            5, (const char *[]){s->workspace, project, id, wl_text(p, "content_hash"), now}, &r, e);
    PQclear(r);
    if (st == BC_OK) {
        yyjson_val *ref = wl_get(p, "base_methodology_profile_ref");
        BcRecordRef from = {"whole_life", "ExtensionPolicy", id, wl_text(p, "content_hash"), "record"},
                    to = {"base", "MethodologyProfileRevision", wl_text(ref, "id"),
                          wl_text(ref, "content_hash"), "record"};
        st = bc_store_link(s, project, &from, "base_methodology", &to, e);
    }
    bc_json_free(&profile);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus replay_access(BcStore *s, const char *project, BcApiResponse *out, BcError *e) {
    BcJson j = {0};
    BcStatus st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &j, e);
    if (st == BC_OK)
        st = wl_access(s, project, "ExtensionPolicy", yyjson_doc_get_root(j.doc), e);
    bc_json_free(&j);
    return st;
}
static BcStatus create(BcArtifactStore *artifacts, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req, const char *project,
                       yyjson_val *body, bool configure, BcApiResponse *out, BcError *e) {
    const char *operation = configure ? "configureWholeLifePolicy" : "createWholeLifePolicy";
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK && configure)
        st = bc_store_require_role(s, BC_ROLE_REVIEWER, e);
    if (st == BC_OK)
        st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, configure ? "whole_life_rt" : "whole_life",
                                configure ? "PolicyConfigureRequest" : "PolicyWriteRequest", body, e);
    char hash[65] = {0};
    bool replayed = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, operation, req->path, body, hash, &replayed, out, e);
    if (st == BC_OK && replayed)
        return replay_access(s, project, out, e);
    if (st != BC_OK)
        return st;
    BcJson current = {0}, policy = {0};
    st = wl_project_lock(s, project, &current, e);
    yyjson_val *request = configure ? wl_get(body, "policy") : body,
               *maps = configure ? wl_get(body, "module_mappings") : NULL;
    if (st == BC_OK)
        st = policy_make(s, schemas, project, request, maps, &policy, e);
    BcApiResponse resource = {0};
    BcWholeLifeExtraEntity *extra = NULL;
    size_t count = yyjson_arr_size(maps) + yyjson_arr_size(wl_get(body, "energy_source_allocations"));
    if (st == BC_OK && configure) {
        if (count > 20000)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "POLICY_PROOF_LIMIT");
        else if (count) {
            extra = calloc(count, sizeof(*extra));
            if (!extra)
                st = bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
        }
        size_t n = 0;
        const char *keys[] = {"module_mappings", "energy_source_allocations"},
                   *kinds[] = {"ModuleMapping", "EnergySourceAllocation"};
        for (size_t k = 0; st == BC_OK && k < 2; k++) {
            yyjson_arr_iter it = yyjson_arr_iter_with(wl_get(body, keys[k]));
            yyjson_val *v;
            while ((v = yyjson_arr_iter_next(&it)))
                extra[n++] = (BcWholeLifeExtraEntity){kinds[k], v};
        }
        if (st == BC_OK)
            st = bc_api_whole_life_resource_configure_with_sources(artifacts, s, schemas, req, project,
                                                      wl_get(body, "review_resource"), extra, count,
                                                      wl_get(request, "units"), &resource, e);
    }
    yyjson_val *p = yyjson_doc_get_root(policy.doc);
    BcJson configured_resource = {0};
    if (st == BC_OK && configure) {
        st =
            bc_json_parse(s->allocator, resource.body.data, resource.body.len, NULL, &configured_resource, e);
        yyjson_val *written = yyjson_doc_get_root(configured_resource.doc);
        BcRecordRef from = {"whole_life", "ExtensionPolicy", wl_text(p, "id"), wl_text(p, "content_hash"),
                            "record"},
                    to = {"whole_life", "ExtensionResourceRevision", wl_text(written, "id"),
                          wl_text(written, "content_hash"), "record"};
        if (st == BC_OK)
            st = bc_store_link(s, project, &from, "configured_review_resource", &to, e);
        yyjson_arr_iter allocations = yyjson_arr_iter_with(wl_get(body, "energy_source_allocations"));
        yyjson_val *allocation;
        while (st == BC_OK && (allocation = yyjson_arr_iter_next(&allocations))) {
            char digest[65];
            st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, allocation, "record", digest, e);
            BcRecordRef proof = {"whole_life", "EnergySourceAllocation", wl_text(allocation, "id"), digest,
                                 "record"};
            if (st == BC_OK)
                st = bc_store_link(s, project, &from, "energy_source_allocation", &proof, e);
        }
        yyjson_arr_iter it = yyjson_arr_iter_with(maps);
        yyjson_val *v;
        while (st == BC_OK && (v = yyjson_arr_iter_next(&it))) {
            char digest[65];
            st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, v, "record", digest, e);
            BcRecordRef mapping = {"whole_life", "ModuleMapping", wl_text(v, "id"), digest, "record"};
            if (st == BC_OK)
                st = bc_store_link(s, project, &from, "module_mapping", &mapping, e);
        }
    }
    if (st == BC_OK && !configure)
        st = bc_api_project_advance(s, schemas, project, &current, e);
    if (st == BC_OK)
        st = wl_access(s, project, "ExtensionPolicy", p, e);
    if (st == BC_OK)
        st = wl_response(schemas, "ExtensionPolicy", &policy, 201, out, e);
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, operation, req->path, req->idempotency_key, hash, 201,
                                         (BcStringView){out->body.data, out->body.len}, e);
    if (st == BC_OK) {
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/whole-life-inputs/0.3.0/policies/%s", wl_text(p, "id"));
    }
    free(extra);
    bc_json_free(&configured_resource);
    bc_api_response_free(&resource);
    bc_json_free(&policy);
    bc_json_free(&current);
    return st;
}
BcStatus bc_api_whole_life_policy_configure(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                            const char *project, yyjson_val *body, BcApiResponse *out,
                                            BcError *e) {
    return create(NULL, s, schemas, req, project, body, true, out, e);
}
BcStatus bc_api_whole_life_policy_configure_with_sources(
    BcArtifactStore *artifacts, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
    const char *project, yyjson_val *body, BcApiResponse *out, BcError *e) {
    return create(artifacts, s, schemas, req, project, body, true, out, e);
}
BcStatus bc_api_whole_life_policy_read(BcStore *s, BcSchemaRegistry *schemas, const char *id,
                                       BcApiResponse *out, BcError *e) {
    BcJson p = {0};
    char project[37] = {0};
    BcStatus st = wl_lookup(s, "ExtensionPolicy", id, &p, project, e);
    if (st == BC_OK)
        st = wl_access(s, project, "ExtensionPolicy", yyjson_doc_get_root(p.doc), e);
    if (st == BC_OK)
        st = wl_response(schemas, "ExtensionPolicy", &p, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&p);
    return st;
}
BcStatus bc_api_whole_life_policies(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                    const char *project, yyjson_val *body, BcApiResponse *out, BcError *e) {
    if (!bc_api_identifier(project))
        return bc_api_error(e, BC_INVALID_INPUT, "PROJECT_ID_INVALID");
    if (!strcmp(req->method, "POST"))
        return create(NULL, s, schemas, req, project, body, false, out, e);
    size_t limit = req->limit ? req->limit : 50;
    if (limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
    for (size_t i = 0; i < req->query_count; i++)
        if (strcmp(req->queries[i].name, "cursor") && strcmp(req->queries[i].name, "limit"))
            return bc_api_error(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    char after[37] = {0}, expected[90], count[16];
    (void)snprintf(expected, sizeof(expected), "wlp1:%s:", project);
    if (req->cursor) {
        size_t n = strlen(expected);
        if (strncmp(req->cursor, expected, n) || !bc_api_identifier(req->cursor + n))
            return bc_api_error(e, BC_CONFLICT, "POLICY_CURSOR_INVALID");
        strcpy(after, req->cursor + n);
    }
    PGresult *r = NULL;
    BcStatus st =
        wl_sql(s,
               "SELECT r.raw_bytes,p.id::text FROM carbon.whole_life_policies p JOIN carbon.records r "
               "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(p.workspace_id,p."
               "project_id,'whole_life','ExtensionPolicy',p.id,p.content_hash) WHERE p.workspace_id=$1::uuid "
               "AND p.project_id=$2::uuid AND "
               "carbon.whole_life_access($1::uuid,$2::uuid,$3,$4,'ExtensionPolicy',p.id,p.content_hash) "
               "AND($5='' OR(p.created_at,p.id)>(SELECT x.created_at,x.id FROM carbon.whole_life_policies x "
               "WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.id=CAST(NULLIF($5,'') AS "
               "uuid))) ORDER BY p.created_at,p.id LIMIT $6::int",
               6,
               (const char *[]){s->workspace, project, s->issuer, s->subject, after,
                                ((void)snprintf(count, sizeof(count), "%zu", limit + 1), count)},
               &r, e);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && items && yyjson_mut_obj_add_val(d, root, "items", items);
    for (int i = 0; st == BC_OK && i < PQntuples(r) && (size_t)i < limit; i++) {
        BcJson item = {0};
        st = bc_api_bytea_json(r, i, 0, &item, e);
        if (st == BC_OK)
            ok = ok && yyjson_mut_arr_append(items, yyjson_val_mut_copy(d, yyjson_doc_get_root(item.doc)));
        bc_json_free(&item);
    }
    if (st == BC_OK && (size_t)PQntuples(r) > limit) {
        char cursor[130];
        (void)snprintf(cursor, sizeof(cursor), "%s%s", expected, PQgetvalue(r, (int)limit - 1, 1));
        ok = ok && bc_api_put_string(d, root, "next_cursor", cursor);
    } else if (st == BC_OK)
        ok = ok && yyjson_mut_obj_add_null(d, root, "next_cursor");
    if (d)
        yyjson_mut_doc_set_root(d, root);
    if (st == BC_OK)
        st = ok ? bc_api_mut_response_for(schemas, "whole_life", "PolicyPage", d, 200, out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    PQclear(r);
    yyjson_mut_doc_free(d);
    return st;
}
