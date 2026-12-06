#include "internal.h"
#include <stdio.h>
#include <string.h>

BcStatus bc_api_guest_access(BcStore *s, const BcApiRequest *req, yyjson_val *body,
                             BcApiResponse *out, BcError *e) {
    PGresult *r = NULL;
    BcStatus st = BC_OK;
    if (!strcmp(req->method, "PUT")) {
        yyjson_val *project = yyjson_obj_get(body, "project_id");
        yyjson_val *previous = yyjson_obj_get(body, "previous_project_id");
        if (!yyjson_is_obj(body) || yyjson_obj_size(body) != 2 ||
            !yyjson_is_str(project) || yyjson_get_len(project) != 36 ||
            !bc_api_identifier(yyjson_get_str(project)) ||
            !(yyjson_is_null(previous) || (yyjson_is_str(previous) &&
              yyjson_get_len(previous) == 36 && bc_api_identifier(yyjson_get_str(previous)))))
            return bc_api_error(e, BC_INVALID_INPUT, "GUEST_SELECTION_INVALID");
        const char *p[] = {s->workspace, yyjson_get_str(project), yyjson_get_str(previous)};
        st = bc_api_db_query(s, "SELECT carbon.select_public_guest_project($1::uuid,$2::uuid,$3::uuid)",
                             3, p, &r, e);
        if (st == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), "OK"))) {
            const char *code = PQntuples(r) == 1 ? PQgetvalue(r, 0, 0) : "GUEST_SELECTION_FAILED";
            st = bc_api_error(e, !strcmp(code, "GUEST_SELECTION_CONFLICT") ? BC_CONFLICT : BC_INVALID_INPUT, code);
        }
        PQclear(r);
        r = NULL;
    }
    const char *p[] = {s->workspace, s->issuer, s->subject};
    if (st == BC_OK)
        st = bc_api_db_query(s,
            "SELECT (SELECT project_id::text FROM carbon.actor_project_limits WHERE public_guest "
            "AND workspace_id=$1::uuid), EXISTS(SELECT 1 FROM carbon.memberships WHERE "
            "workspace_id=$1::uuid AND actor_iss=$2 AND actor_sub=$3 AND active AND "
            "'workspace_admin'=ANY(roles)), EXISTS(SELECT 1 FROM carbon.actor_project_limits "
            "WHERE actor_iss=$2 AND actor_sub=$3)", 3, p, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_STORAGE_FAILURE, "GUEST_SELECTION_FAILED");
    yyjson_mut_doc *d = NULL;
    if (st == BC_OK) {
        d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
        if (d) yyjson_mut_doc_set_root(d, root);
        bool ok = root && (PQgetisnull(r, 0, 0)
            ? yyjson_mut_obj_add_null(d, root, "project_id")
            : bc_api_put_string(d, root, "project_id", PQgetvalue(r, 0, 0))) &&
            yyjson_mut_obj_add_bool(d, root, "can_manage", !strcmp(PQgetvalue(r, 0, 1), "t")) &&
            yyjson_mut_obj_add_bool(d, root, "project_limited", !strcmp(PQgetvalue(r, 0, 2), "t"));
        st = ok ? bc_api_serialize(d, &out->body, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "GUEST_SELECTION_MEMORY");
        if (st == BC_OK) {
            out->status = 200;
            (void)snprintf(out->content_type, sizeof(out->content_type), "application/json");
        }
    }
    yyjson_mut_doc_free(d);
    PQclear(r);
    return st;
}
