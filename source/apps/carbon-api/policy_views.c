#include "policy_views.h"
#include "whole_life_internal.h"
#include "whole_life_resources.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PB_ITEMS 50000u
#define PB_PAGE_BYTES (4u * 1024u * 1024u)
typedef struct { const char *wire, *definition, *family; bool review; } BindingKind;
static const BindingKind kinds[] = {
    {"energy_source_allocation", "EnergySourceAllocation", "whole_life", false},
    {"module_mapping", "ModuleMapping", "whole_life", false},
    {"input_review_decision", "InputReviewDecision", "whole_life", true},
    {"input_acceptance_review", "InputAcceptanceReview", "whole_life_rt", true},
};
static BcStatus failure(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Exact policy bindings cannot be read");
}
static bool hash_valid(const char *v) {
    if (!v || strlen(v) != 64) return false;
    for (size_t i = 0; i < 64; i++)
        if (!((v[i] >= '0' && v[i] <= '9') || (v[i] >= 'a' && v[i] <= 'f'))) return false;
    return true;
}
static BcStatus digest_field(EVP_MD_CTX *d, const char *v, BcError *e) {
    return EVP_DigestUpdate(d, v, strlen(v) + 1) == 1 ? BC_OK
        : failure(e, BC_INTERNAL_ERROR, "POLICY_BINDING_TOKEN_FAILED");
}
static BcStatus token(BcStore *s, const char *project, const char *id, const char *hash,
                       const BindingKind *kind, PGresult *rows, char out[65], BcError *e) {
    EVP_MD_CTX *d = EVP_MD_CTX_new();
    if (!d) return failure(e, BC_OUT_OF_MEMORY, "POLICY_BINDING_MEMORY");
    BcStatus st = EVP_DigestInit_ex(d, EVP_sha256(), NULL) == 1 ? BC_OK
        : failure(e, BC_INTERNAL_ERROR, "POLICY_BINDING_TOKEN_FAILED");
    const char *fields[] = {"building-carbon:policy-bindings:v1", s->workspace, s->issuer,
                            s->subject, project, id, hash, kind->wire};
    for (size_t i = 0; st == BC_OK && i < sizeof(fields) / sizeof(*fields); i++)
        st = digest_field(d, fields[i], e);
    for (int i = 0; st == BC_OK && i < PQntuples(rows); i++) {
        if (PQgetisnull(rows, i, 2) || !bc_api_identifier(PQgetvalue(rows, i, 0)) ||
            !hash_valid(PQgetvalue(rows, i, 1)) || (i && strcmp(PQgetvalue(rows, i-1, 0), PQgetvalue(rows, i, 0)) >= 0)) {
            st = failure(e, BC_STORAGE_FAILURE, "POLICY_BINDING_RECORD_MISSING"); break;
        }
        for (int j = 0; st == BC_OK && j < 4; j++) st = digest_field(d, PQgetvalue(rows, i, j), e);
    }
    unsigned char bytes[32]; unsigned length = 0;
    if (st == BC_OK && (EVP_DigestFinal_ex(d, bytes, &length) != 1 || length != sizeof(bytes)))
        st = failure(e, BC_INTERNAL_ERROR, "POLICY_BINDING_TOKEN_FAILED");
    if (st == BC_OK) {
        static const char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < sizeof(bytes); i++) { out[i*2] = hex[bytes[i] >> 4]; out[i*2+1] = hex[bytes[i] & 15]; }
        out[64] = 0;
    }
    EVP_MD_CTX_free(d); return st;
}
static yyjson_mut_val *pin(yyjson_mut_doc *d, const char *id, const char *hash) {
    yyjson_mut_val *v = yyjson_mut_obj(d);
    return v && bc_api_put_string(d, v, "id", id) && bc_api_put_string(d, v, "content_hash", hash) ? v : NULL;
}
static BcStatus review_head(BcStore *s, const char *project, const BindingKind *kind,
                            yyjson_val *record, const char *hash, bool expected, BcError *e) {
    const char *subject_kind, *subject_id;
    if (!strcmp(kind->definition, "InputAcceptanceReview")) {
        yyjson_val *subject = wl_get(record, "subject");
        subject_kind = wl_text(subject, "definition");
        subject_id = wl_text(wl_get(subject, "revision"), "id");
    } else {
        yyjson_val *subject = wl_get(record, "reviewed_subject");
        subject_kind = wl_text(subject, "definition"); subject_id = wl_text(subject, "id");
    }
    PGresult *r = NULL;
    BcStatus st = wl_sql(s, "SELECT EXISTS(SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='whole_life' AND slot_kind='review.'||$3 AND slot_id=$4::uuid "
        "AND record_kind=$5 AND record_id=$6::uuid AND content_hash=$7)", 7,
        (const char *[]){s->workspace, project, subject_kind, subject_id, kind->definition, wl_text(record, "id"), hash}, &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || (!strcmp(PQgetvalue(r, 0, 0), "t")) != expected))
        st = failure(e, BC_CONFLICT, "POLICY_BINDING_LIST_CHANGED");
    PQclear(r); return st;
}
BcStatus bc_api_policy_bindings(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                 const char *policy_id, const char *wire_kind, BcApiResponse *out,
                                 BcError *e) {
    if (!s || !s->authorized || !schemas || !req || !out || !bc_api_identifier(policy_id))
        return failure(e, BC_INVALID_INPUT, "POLICY_BINDING_ARGUMENT_INVALID");
    const BindingKind *kind = NULL;
    for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds); i++)
        if (wire_kind && !strcmp(wire_kind, kinds[i].wire)) kind = &kinds[i];
    if (!kind) return failure(e, BC_INVALID_INPUT, "POLICY_BINDING_KIND_UNSUPPORTED");
    size_t limit = req->limit ? req->limit : 50;
    if (limit > 200) return failure(e, BC_INVALID_INPUT, "POLICY_BINDING_PAGE_LIMIT");
    for (size_t i = 0; i < req->query_count; i++)
        if (strcmp(req->queries[i].name, "cursor") && strcmp(req->queries[i].name, "limit"))
            return failure(e, BC_INVALID_INPUT, "QUERY_PARAMETER_UNSUPPORTED");
    BcStatus st = bc_store_require_role(s, BC_ROLE_READ, e);
    PGresult *p = NULL, *rows = NULL;
    if (st == BC_OK) st = wl_sql(s, "SELECT project_id::text,content_hash FROM carbon.whole_life_policies "
        "WHERE workspace_id=$1::uuid AND id=$2::uuid ORDER BY project_id LIMIT 2", 2,
        (const char *[]){s->workspace, policy_id}, &p, e);
    if (st == BC_OK && PQntuples(p) != 1)
        st = failure(e, PQntuples(p) ? BC_CONFLICT : BC_INVALID_INPUT,
                      PQntuples(p) ? "POLICY_SCOPE_AMBIGUOUS" : "POLICY_NOT_FOUND");
    char project[37] = {0}, policy_hash[65] = {0};
    if (st == BC_OK) {
        if (!bc_api_identifier(PQgetvalue(p, 0, 0)) || !hash_valid(PQgetvalue(p, 0, 1)))
            st = failure(e, BC_STORAGE_FAILURE, "POLICY_BINDING_POLICY_INVALID");
        else { (void)snprintf(project, sizeof(project), "%s", PQgetvalue(p, 0, 0));
               (void)snprintf(policy_hash, sizeof(policy_hash), "%s", PQgetvalue(p, 0, 1)); }
    }
    PQclear(p);
    BcRecordRef root = {"whole_life", "ExtensionPolicy", policy_id, policy_hash, "record"};
    /* The complete exact dependency closure is authorized before pagination or BYTEA reads. */
    if (st == BC_OK) st = bc_api_whole_life_record_access(s, project, &root, e);
    if (st == BC_OK) st = wl_sql(s,
        "WITH RECURSIVE selected(namespace,kind,id,hash) AS(SELECT 'whole_life'::text,'ExtensionPolicy'::text,"
        "$3::uuid,$4::text UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash "
        "FROM carbon.record_edges e JOIN selected x ON(x.namespace,x.kind,x.id,x.hash)="
        "(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid "
        "AND e.project_id=$2::uuid) SELECT x.id::text,x.hash,octet_length(r.raw_bytes)::text,EXISTS("
        "SELECT 1 FROM carbon.heads h WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND "
        "h.namespace='whole_life' AND h.record_kind=x.kind AND h.record_id=x.id AND h.content_hash=x.hash) "
        "FROM selected x LEFT JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,"
        "r.content_hash)=($1::uuid,$2::uuid,x.namespace,x.kind,x.id,x.hash) WHERE x.namespace='whole_life' "
        "AND x.kind=$5 ORDER BY x.id LIMIT 50001", 5,
        (const char *[]){s->workspace, project, policy_id, policy_hash, kind->definition}, &rows, e);
    if (st == BC_OK && (size_t)PQntuples(rows) > PB_ITEMS)
        st = failure(e, BC_RESOURCE_LIMIT, "POLICY_BINDING_ITEM_LIMIT");
    char snapshot[65] = {0}, after[37] = {0};
    if (st == BC_OK) st = token(s, project, policy_id, policy_hash, kind, rows, snapshot, e);
    if (st == BC_OK && req->cursor) {
        if (strlen(req->cursor) != 107 || strncmp(req->cursor, "wlpb1:", 6) || req->cursor[70] != ':' ||
            !bc_api_identifier(req->cursor + 71)) st = failure(e, BC_INVALID_INPUT, "POLICY_BINDING_CURSOR_INVALID");
        else if (strncmp(req->cursor + 6, snapshot, 64)) st = failure(e, BC_CONFLICT, "POLICY_BINDING_LIST_CHANGED");
        else (void)snprintf(after, sizeof(after), "%s", req->cursor + 71);
    }
    size_t start = 0, total = st == BC_OK ? (size_t)PQntuples(rows) : 0;
    if (st == BC_OK && after[0]) {
        while (start < total && strcmp(PQgetvalue(rows, (int)start, 0), after)) start++;
        if (start == total) st = failure(e, BC_INVALID_INPUT, "POLICY_BINDING_CURSOR_INVALID");
        else start++;
    }
    size_t included = 0, budget = 4096;
    while (st == BC_OK && start + included < total && included < limit) {
        uint64_t bytes = strtoull(PQgetvalue(rows, (int)(start+included), 2), NULL, 10);
        if (!bytes || bytes > PB_PAGE_BYTES - 4096u - 512u) {
            st = failure(e, BC_RESOURCE_LIMIT, "POLICY_BINDING_RECORD_BYTE_LIMIT"); break;
        }
        if (bytes + 512u > PB_PAGE_BYTES - budget) break;
        budget += (size_t)bytes + 512u; included++;
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *items = d ? yyjson_mut_arr(d) : NULL;
    if (d) yyjson_mut_doc_set_root(d, v);
    bool ok = v && items && yyjson_mut_obj_add_val(d, v, "policy_revision", pin(d, policy_id, policy_hash)) &&
        bc_api_put_string(d, v, "workspace_id", s->workspace) && bc_api_put_string(d, v, "project_id", project) &&
        bc_api_put_string(d, v, "kind", kind->wire) && bc_api_put_string(d, v, "list_snapshot_token", snapshot) &&
        yyjson_mut_obj_add_uint(d, v, "total_items", (uint64_t)total) && yyjson_mut_obj_add_val(d, v, "items", items);
    if (st == BC_OK && !ok) st = failure(e, BC_OUT_OF_MEMORY, "POLICY_BINDING_MEMORY");
    for (size_t i = 0; st == BC_OK && i < included; i++) {
        int row = (int)(start+i);
        const char *id = PQgetvalue(rows, row, 0), *hash = PQgetvalue(rows, row, 1);
        BcRecordRef selected = {"whole_life", kind->definition, id, hash, "record"};
        BcString bytes = {0}; BcJson json = {0}; char actual[65] = {0};
        st = bc_store_record_get(s, project, &selected, &bytes, e);
        if (st == BC_OK && bytes.len != strtoull(PQgetvalue(rows, row, 2), NULL, 10))
            st = failure(e, BC_STORAGE_FAILURE, "POLICY_BINDING_RECORD_CHANGED");
        BcJsonLimits limits = bc_json_limits(); limits.max_bytes = PB_PAGE_BYTES;
        if (st == BC_OK) st = bc_json_parse(s->allocator, bytes.data, bytes.len, &limits, &json, e);
        yyjson_val *record = yyjson_doc_get_root(json.doc);
        if (st == BC_OK) st = bc_schema_validate(schemas, kind->family, kind->definition, record, e);
        if (st == BC_OK) st = bc_canonical_digest(s->allocator, BC_CANONICAL_WHOLE_LIFE, record, "record", actual, e);
        yyjson_val *embedded = wl_get(record, "content_hash");
        if (st == BC_OK && (strcmp(actual, hash) || strcmp(wl_text(record, "id"), id) ||
            (embedded && strcmp(wl_text(record, "content_hash"), hash))))
            st = failure(e, BC_STORAGE_FAILURE, "POLICY_BINDING_RECORD_INTEGRITY");
        if (st == BC_OK && !strcmp(kind->definition, "InputAcceptanceReview") &&
            (strcmp(wl_text(record, "workspace_id"), s->workspace) || strcmp(wl_text(record, "project_id"), project)))
            st = failure(e, BC_STORAGE_FAILURE, "POLICY_BINDING_RECORD_SCOPE");
        bool current = !strcmp(PQgetvalue(rows, row, 3), "t");
        if (st == BC_OK && kind->review) st = review_head(s, project, kind, record, hash, current, e);
        if (st == BC_OK) {
            yyjson_mut_val *item = yyjson_mut_obj(d);
            ok = ok && item && yyjson_mut_obj_add_val(d, item, "revision", pin(d, id, hash)) &&
                yyjson_mut_obj_add_val(d, item, "record", yyjson_val_mut_copy(d, record)) &&
                (!kind->review || yyjson_mut_obj_add_bool(d, item, "current_head", current)) &&
                yyjson_mut_arr_append(items, item);
            if (!ok) st = failure(e, BC_OUT_OF_MEMORY, "POLICY_BINDING_MEMORY");
        }
        bc_json_free(&json); bc_string_free(&bytes);
    }
    if (st == BC_OK && start + included < total) {
        char cursor[110];
        (void)snprintf(cursor, sizeof(cursor), "wlpb1:%s:%s", snapshot, PQgetvalue(rows, (int)(start+included-1), 0));
        ok = ok && bc_api_put_string(d, v, "next_cursor", cursor);
    } else if (st == BC_OK) ok = ok && yyjson_mut_obj_add_null(d, v, "next_cursor");
    if (st == BC_OK) st = ok ? bc_api_mut_response_for(schemas, "policy_rt", "PolicyBindingPage", d, 200, out, e)
        : failure(e, BC_OUT_OF_MEMORY, "POLICY_BINDING_MEMORY");
    if (st == BC_OK) {
        if (out->body.len > PB_PAGE_BYTES) { bc_api_response_free(out); st = failure(e, BC_RESOURCE_LIMIT, "POLICY_BINDING_PAGE_BYTES"); }
        else (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    }
    yyjson_mut_doc_free(d); PQclear(rows); return st;
}
