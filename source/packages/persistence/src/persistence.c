#include "bc/persistence.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static BcStatus fail(BcError *e, BcStatus s, const char *code) {
    return bc_error(e, s, code, "", "Persistence operation rejected");
}
static bool bounded(const char *s, size_t max) {
    return s && *s && strlen(s) <= max;
}
static bool uuid(const char *s) {
    if (!s || strlen(s) != 36)
        return false;
    for (size_t i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-')
                return false;
        } else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    }
    return true;
}
static bool digest(const char *s) {
    if (!s || strlen(s) != 64)
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    return true;
}
static BcStatus db_error(PGresult *r, BcError *e) {
    const char *state = r ? PQresultErrorField(r, PG_DIAG_SQLSTATE) : NULL;
    if (state && (!strcmp(state, "40001") || !strcmp(state, "40P01") || !strcmp(state, "55P03")))
        return fail(e, BC_CONFLICT, "DB_RETRY_TRANSACTION");
    if (state && (!strcmp(state, "23505") || !strcmp(state, "23503")))
        return fail(e, BC_CONFLICT, "DB_REFERENCE_CONFLICT");
    return fail(e, BC_STORAGE_FAILURE, "DB_OPERATION_FAILED");
}
static BcStatus query(BcStore *s, const char *sql, int n, const char *const *values, const int *lengths,
                      const int *formats, PGresult **out, BcError *e) {
    *out = NULL;
    if (!s || !s->connection || PQstatus(s->connection) != CONNECTION_OK)
        return fail(e, BC_STORAGE_FAILURE, "DB_DISCONNECTED");
    PGresult *r = PQexecParams(s->connection, sql, n, NULL, values, lengths, formats, 0);
    if (!r || (PQresultStatus(r) != PGRES_TUPLES_OK && PQresultStatus(r) != PGRES_COMMAND_OK)) {
        BcStatus status = db_error(r, e);
        PQclear(r);
        return status;
    }
    *out = r;
    return BC_OK;
}
static BcStatus command(BcStore *s, const char *sql, BcError *e) {
    PGresult *r = NULL;
    BcStatus status = query(s, sql, 0, NULL, NULL, NULL, &r, e);
    PQclear(r);
    return status;
}
static void clear_scope(BcStore *s) {
    s->in_transaction = false;
    s->authorized = false;
    memset(s->workspace, 0, sizeof(s->workspace));
    memset(s->issuer, 0, sizeof(s->issuer));
    memset(s->subject, 0, sizeof(s->subject));
}
static BcStatus authorized(BcStore *s, bool write, BcError *e) {
    if (!s || !s->in_transaction || !s->authorized ||
        (write && s->role != BC_ROLE_EDITOR && s->role != BC_ROLE_REVIEWER && s->role != BC_ROLE_APPROVER &&
         s->role != BC_ROLE_ISSUER && s->role != BC_ROLE_ADMIN))
        return fail(e, BC_INVALID_INPUT, "DB_AUTHORIZATION_REQUIRED");
    return BC_OK;
}
static BcStatus editor(BcStore *s, BcError *e) {
    BcStatus status = authorized(s, true, e);
    if (status == BC_OK && s->role != BC_ROLE_EDITOR)
        return fail(e, BC_INVALID_INPUT, "DB_EDITOR_REQUIRED");
    return status;
}
BcStatus bc_store_open(BcAllocator *a, const char *conninfo, BcStore *out, BcError *e) {
    if (!out)
        return fail(e, BC_INVALID_INPUT, "DB_ARGUMENT");
    memset(out, 0, sizeof(*out));
    if (!a || !conninfo || !*conninfo)
        return fail(e, BC_INVALID_INPUT, "DB_CONFIGURATION_REQUIRED");
    out->allocator = a;
    const char *keywords[] = {"dbname", "connect_timeout", "tcp_user_timeout", "application_name", NULL};
    const char *values[] = {conninfo, "3", "5000", "building-carbon", NULL};
    out->connection = PQconnectdbParams(keywords, values, 1);
    if (!out->connection || PQstatus(out->connection) != CONNECTION_OK) {
        bc_store_close(out);
        return fail(e, BC_STORAGE_FAILURE, "DB_CONNECTION_FAILED");
    }
    if (PQserverVersion(out->connection) < 180000 || PQserverVersion(out->connection) >= 190000) {
        bc_store_close(out);
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "DB_VERSION_UNSUPPORTED");
    }
    if (PQsetClientEncoding(out->connection, "UTF8") != 0 ||
        command(out, "SET statement_timeout='15s'", e) != BC_OK ||
        command(out, "SET lock_timeout='3s'", e) != BC_OK ||
        command(out, "SET idle_in_transaction_session_timeout='30s'", e) != BC_OK) {
        bc_store_close(out);
        return fail(e, BC_STORAGE_FAILURE, "DB_SESSION_FAILED");
    }
    return BC_OK;
}
void bc_store_rollback(BcStore *s) {
    if (!s)
        return;
    if (s->connection && PQtransactionStatus(s->connection) != PQTRANS_IDLE) {
        PGresult *r = PQexec(s->connection, "ROLLBACK");
        PQclear(r);
    }
    clear_scope(s);
}
void bc_store_close(BcStore *s) {
    if (!s)
        return;
    bc_store_rollback(s);
    PQfinish(s->connection);
    memset(s, 0, sizeof(*s));
}
BcStatus bc_store_require_role(BcStore *s, BcRole role, BcError *e) {
    static const char *const names[] = {"reader",   "editor", "reviewer",
                                        "approver", "issuer", "workspace_admin"};
    BcStatus status = authorized(s, false, e);
    if (status != BC_OK)
        return status;
    if (role < BC_ROLE_READ || role > BC_ROLE_ADMIN)
        return fail(e, BC_INVALID_INPUT, "DB_ROLE_ARGUMENT");
    const char *p[] = {s->workspace, s->issuer, s->subject, names[role]};
    PGresult *r = NULL;
    status = query(
        s,
        "SELECT 1 FROM carbon.memberships WHERE workspace_id=$1::uuid AND actor_iss=$2 "
        "AND actor_sub=$3 AND active AND (CASE WHEN $4='reader' THEN roles && "
        "ARRAY['reader','editor','reviewer','approver','issuer']::text[] ELSE $4=ANY(roles) END) FOR SHARE",
        4, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_INVALID_INPUT, "MEMBERSHIP_DENIED");
    if (status == BC_OK)
        s->role = role;
    PQclear(r);
    return status;
}
BcStatus bc_store_jobs_available(BcStore *s, const char *workspace, const char *kind, bool *available,
                                 BcError *e) {
    if (available)
        *available = false;
    if (!s || !s->connection || !uuid(workspace) || !bounded(kind, 100) || !available)
        return fail(e, BC_INVALID_INPUT, "DB_QUEUE_HINT_ARGUMENT");
    const char *p[] = {workspace, kind};
    PGresult *r = NULL;
    BcStatus status =
        query(s,
              "SELECT EXISTS(SELECT 1 FROM carbon.jobs WHERE workspace_id=$1::uuid AND kind=$2 AND "
              "((status='queued' AND next_attempt_at<=statement_timestamp()) OR "
              "(status='running' AND lease_until<=statement_timestamp())))",
              2, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_STORAGE_FAILURE, "DB_QUEUE_HINT_FAILED");
    if (status == BC_OK)
        *available = !strcmp(PQgetvalue(r, 0, 0), "t");
    PQclear(r);
    return status;
}
BcStatus bc_store_migrate(BcStore *s, const char *sql, BcError *e) {
    if (!s || !s->connection || !sql || s->in_transaction)
        return fail(e, BC_INVALID_INPUT, "DB_MIGRATION_ARGUMENT");
    PGresult *r = PQexec(s->connection, sql);
    BcStatus status = (!r || PQresultStatus(r) != PGRES_COMMAND_OK) ? db_error(r, e) : BC_OK;
    PQclear(r);
    if (status != BC_OK)
        bc_store_rollback(s);
    return status;
}
BcStatus bc_store_begin(BcStore *s, const BcActorScope *actor, BcRole role, BcError *e) {
    static const char *const roles[] = {"reader",   "editor", "reviewer",
                                        "approver", "issuer", "workspace_admin"};
    if (!s || s->in_transaction || !actor || !uuid(actor->workspace_id) || !bounded(actor->issuer, 2048) ||
        !bounded(actor->subject, 800) || role < BC_ROLE_READ || role > BC_ROLE_ADMIN)
        return fail(e, BC_INVALID_INPUT, "DB_SCOPE_ARGUMENT");
    BcStatus status = command(s, "BEGIN", e);
    if (status != BC_OK)
        return status;
    s->in_transaction = true;
    const char *p[] = {actor->workspace_id, actor->issuer, actor->subject, roles[role]};
    PGresult *r = NULL;
    status = query(
        s,
        "SELECT 1 FROM carbon.memberships WHERE workspace_id=$1::uuid AND actor_iss=$2 "
        "AND actor_sub=$3 AND active AND (CASE WHEN $4='reader' THEN roles && "
        "ARRAY['reader','editor','reviewer','approver','issuer']::text[] ELSE $4=ANY(roles) END) FOR SHARE",
        4, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_INVALID_INPUT, "MEMBERSHIP_DENIED");
    PQclear(r);
    /* Only verified, active members reach the transaction-local RLS context.
     * COMMIT/ROLLBACK clears it before a connection can serve another actor. */
    if (status == BC_OK) {
        status = query(s,
                       "SELECT set_config('carbon.actor_iss',$1,true), "
                       "set_config('carbon.actor_sub',$2,true)",
                       2, p + 1, NULL, NULL, &r, e);
        PQclear(r);
    }
    if (status != BC_OK) {
        bc_store_rollback(s);
        return status;
    }
    memcpy(s->workspace, actor->workspace_id, 37);
    strcpy(s->issuer, actor->issuer);
    strcpy(s->subject, actor->subject);
    s->role = role;
    s->authorized = true;
    return BC_OK;
}
BcStatus bc_store_commit(BcStore *s, BcError *e) {
    if (!s || !s->in_transaction)
        return fail(e, BC_INVALID_INPUT, "DB_TRANSACTION_REQUIRED");
    if (PQtransactionStatus(s->connection) != PQTRANS_INTRANS) {
        bc_store_rollback(s);
        return fail(e, BC_STORAGE_FAILURE, "DB_TRANSACTION_FAILED");
    }
    BcStatus status = command(s, "COMMIT", e);
    if (status != BC_OK)
        bc_store_rollback(s);
    else
        clear_scope(s);
    return status;
}
BcStatus bc_store_project_create(BcStore *s, const char *id, BcError *e) {
    BcStatus status = editor(s, e);
    if (status != BC_OK)
        return status;
    if (!uuid(id))
        return fail(e, BC_INVALID_INPUT, "PROJECT_ID_INVALID");
    const char *p[] = {s->workspace, id};
    PGresult *r = NULL;
    status = query(s, "INSERT INTO carbon.projects(workspace_id,id) VALUES($1::uuid,$2::uuid)", 2, p, NULL,
                   NULL, &r, e);
    PQclear(r);
    return status;
}
static bool ref_valid(const BcRecordRef *r) {
    return r && bounded(r->namespace_name, 20) && bounded(r->kind, 100) && uuid(r->id) && digest(r->hash) &&
           (!strcmp(r->namespace_name, "base") || !strcmp(r->namespace_name, "whole_life") ||
            !strcmp(r->namespace_name, "quantity") || !strcmp(r->namespace_name, "epd_rt") ||
            !strcmp(r->namespace_name, "ifc_rt"));
}
static BcCanonicalProfile profile(const char *ns) {
    return (!strcmp(ns, "base") || !strcmp(ns, "epd_rt") || !strcmp(ns, "ifc_rt")) ? BC_CANONICAL_BASE
           : !strcmp(ns, "whole_life")                                             ? BC_CANONICAL_WHOLE_LIFE
                                                                                   : BC_CANONICAL_QUANTITY;
}
static BcStatus metadata_projection(BcAllocator *a, yyjson_val *source, BcString *out, BcError *e) {
    /* PostgreSQL JSONB cannot represent U+0000. Only a bounded, optional scalar
     * search projection enters JSONB; authoritative documents remain BYTEA. */
    static const char *const names[] = {"id",
                                        "project_id",
                                        "scenario_id",
                                        "job_id",
                                        "source_inventory_id",
                                        "workspace_id",
                                        "content_hash",
                                        "status",
                                        "resource_type",
                                        "version",
                                        "dataset_id",
                                        "product_variant_id",
                                        "material_use_id",
                                        "source_document_id",
                                        "source_content_hash",
                                        "source_artifact_id",
                                        "source_hash",
                                        "declaration_revision_id",
                                        "profile_id",
                                        "jurisdiction",
                                        "purpose"};
    memset(out, 0, sizeof(*out));
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc)
        return fail(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    bool ok = root != NULL;
    for (size_t i = 0; ok && i < sizeof(names) / sizeof(names[0]); i++) {
        yyjson_val *v = yyjson_obj_get(source, names[i]);
        if (yyjson_is_str(v) && yyjson_get_len(v) <= 2048 && !memchr(yyjson_get_str(v), 0, yyjson_get_len(v)))
            ok = yyjson_mut_obj_add_val(doc, root, names[i], yyjson_val_mut_copy(doc, v));
        else if (yyjson_is_num(v) || yyjson_is_raw(v))
            ok = yyjson_mut_obj_add_val(doc, root, names[i], yyjson_val_mut_copy(doc, v));
    }
    yyjson_val *base = yyjson_obj_get(source, "base_project_revision");
    const char *base_id = yyjson_get_str(yyjson_obj_get(base, "id")),
               *base_hash = yyjson_get_str(yyjson_obj_get(base, "content_hash"));
    if (ok && uuid(base_id) && digest(base_hash))
        ok = yyjson_mut_obj_add_strcpy(doc, root, "base_project_revision_id", base_id) &&
             yyjson_mut_obj_add_strcpy(doc, root, "base_project_revision_hash", base_hash);
    size_t length = 0;
    char *text = ok ? yyjson_mut_write(doc, 0, &length) : NULL;
    yyjson_mut_doc_free(doc);
    if (!text)
        return fail(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    char *owned = bc_alloc(a, length + 1);
    if (!owned) {
        free(text);
        return fail(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    }
    memcpy(owned, text, length + 1);
    free(text);
    *out = (BcString){owned, length, a};
    return BC_OK;
}
static BcStatus record_put(BcStore *s, const char *project, const BcRecordRef *ref, BcStringView raw,
                           const BcJsonLimits *limits, size_t canonical_limit, BcError *e) {
    BcStatus status = authorized(s, true, e);
    if (status != BC_OK)
        return status;
    if (!uuid(project) || !ref_valid(ref) || !raw.data || !raw.len || raw.len > INT_MAX)
        return fail(e, BC_INVALID_INPUT, "RECORD_ARGUMENT");
    BcJson json = {0};
    BcString canonical = {0};
    char hash[65];
    status = bc_json_parse(s->allocator, raw.data, raw.len, limits, &json, e);
    if (status != BC_OK)
        return status;
    yyjson_val *root = yyjson_doc_get_root(json.doc), *id = yyjson_obj_get(root, "id");
    if (!yyjson_is_str(id) || yyjson_get_len(id) != 36 || memcmp(yyjson_get_str(id), ref->id, 36)) {
        status = fail(e, BC_INVALID_INPUT, "RECORD_ID_MISMATCH");
        goto done;
    }
    yyjson_val *project_field = yyjson_obj_get(root, "project_id");
    yyjson_val *workspace_field = yyjson_obj_get(root, "workspace_id");
    if ((project_field && (!yyjson_is_str(project_field) || yyjson_get_len(project_field) != 36 ||
                           memcmp(yyjson_get_str(project_field), project, 36))) ||
        (workspace_field && (!yyjson_is_str(workspace_field) || yyjson_get_len(workspace_field) != 36 ||
                             memcmp(yyjson_get_str(workspace_field), s->workspace, 36)))) {
        status = fail(e, BC_INVALID_INPUT, "RECORD_SCOPE_MISMATCH");
        goto done;
    }
    status = bc_canonical_digest_ex(s->allocator, profile(ref->namespace_name), root,
                                    ref->hash_kind ? ref->hash_kind : "record", canonical_limit, hash, e);
    if (status != BC_OK)
        goto done;
    if (strcmp(hash, ref->hash)) {
        status = fail(e, BC_INVALID_INPUT, "RECORD_HASH_MISMATCH");
        goto done;
    }
    const char *hash_member = ref->hash_kind && !strcmp(ref->hash_kind, "result")    ? "result_hash"
                              : ref->hash_kind && !strcmp(ref->hash_kind, "state")   ? "state_hash"
                              : ref->hash_kind && !strcmp(ref->hash_kind, "input")   ? "input_hash"
                              : ref->hash_kind && !strcmp(ref->hash_kind, "preview") ? "preview_hash"
                                                                                     : "content_hash";
    yyjson_val *sealed = yyjson_obj_get(root, hash_member);
    if (sealed && (!yyjson_is_str(sealed) || yyjson_get_len(sealed) != 64 ||
                   memcmp(yyjson_get_str(sealed), hash, 64))) {
        status = fail(e, BC_INVALID_INPUT, "RECORD_SEAL_MISMATCH");
        goto done;
    }
    status = bc_canonical_encode_ex(s->allocator, profile(ref->namespace_name), root, NULL, canonical_limit,
                                    &canonical, e);
    if (status != BC_OK)
        goto done;
    if (canonical.len > INT_MAX) {
        status = fail(e, BC_RESOURCE_LIMIT, "RECORD_TOO_LARGE");
        goto done;
    }
    BcString projection = {0};
    status = metadata_projection(s->allocator, root, &projection, e);
    if (status != BC_OK)
        goto done;
    const char *p[] = {s->workspace, project,  ref->namespace_name, ref->kind,      ref->id,
                       ref->hash,    raw.data, canonical.data,      projection.data};
    int len[] = {0, 0, 0, 0, 0, 0, (int)raw.len, (int)canonical.len, 0};
    int fmt[] = {0, 0, 0, 0, 0, 0, 1, 1, 0};
    PGresult *r = NULL;
    status = query(s,
                   "INSERT INTO "
                   "carbon.records(workspace_id,project_id,namespace,kind,id,content_hash,raw_bytes,"
                   "canonical_bytes,projection) "
                   "VALUES($1::uuid,$2::uuid,$3,$4,$5::uuid,$6,$7::bytea,$8::bytea,$9::jsonb) ON CONFLICT DO "
                   "NOTHING RETURNING id",
                   9, p, len, fmt, &r, e);
    bool inserted = status == BC_OK && PQntuples(r) == 1;
    PQclear(r);
    if (status == BC_OK && !inserted) {
        const char *same[] = {s->workspace, project,   ref->namespace_name, ref->kind,
                              ref->id,      ref->hash, canonical.data};
        int same_lengths[] = {0, 0, 0, 0, 0, 0, (int)canonical.len}, same_formats[] = {0, 0, 0, 0, 0, 0, 1};
        status = query(s,
                       "SELECT 1 FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                       "AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND "
                       "canonical_bytes=$7::bytea",
                       7, same, same_lengths, same_formats, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = fail(e, BC_CONFLICT, "IMMUTABLE_RECORD_CONFLICT");
        PQclear(r);
    }
    bc_string_free(&projection);
done:
    bc_json_free(&json);
    bc_string_free(&canonical);
    return status;
}
BcStatus bc_store_record_put(BcStore *s, const char *project, const BcRecordRef *ref, BcStringView raw,
                             BcError *e) {
    return record_put(s, project, ref, raw, NULL, 32u * 1024u * 1024u, e);
}
BcStatus bc_store_record_put_ex(BcStore *s, const char *project, const BcRecordRef *ref, BcStringView raw,
                                const BcJsonLimits *limits, size_t canonical_limit, BcError *e) {
    if (!limits || !limits->max_bytes || limits->max_bytes > 256u * 1024u * 1024u || !limits->max_nodes ||
        limits->max_nodes > 12000000u || !limits->max_depth || limits->max_depth > 64u ||
        !limits->max_string_bytes || limits->max_string_bytes > 2u * 1024u * 1024u ||
        !limits->max_number_bytes || limits->max_number_bytes > 1024u || !canonical_limit ||
        canonical_limit > 256u * 1024u * 1024u)
        return fail(e, BC_INVALID_INPUT, "GENERATED_RECORD_POLICY_INVALID");
    return record_put(s, project, ref, raw, limits, canonical_limit, e);
}
static BcStatus copy_bytea(BcStore *s, PGresult *r, int row, int col, BcString *out, BcError *e) {
    memset(out, 0, sizeof(*out));
    size_t n = 0;
    unsigned char *bytes = PQunescapeBytea((unsigned char *)PQgetvalue(r, row, col), &n);
    if (!bytes)
        return fail(e, BC_OUT_OF_MEMORY, "DB_RESULT_MEMORY");
    if (n == SIZE_MAX) {
        PQfreemem(bytes);
        return fail(e, BC_RESOURCE_LIMIT, "DB_RESULT_TOO_LARGE");
    }
    char *data = bc_alloc(s->allocator, n + 1);
    if (!data) {
        PQfreemem(bytes);
        return fail(e, BC_OUT_OF_MEMORY, "DB_RESULT_MEMORY");
    }
    memcpy(data, bytes, n);
    data[n] = 0;
    PQfreemem(bytes);
    *out = (BcString){data, n, s->allocator};
    return BC_OK;
}
BcStatus bc_store_record_get(BcStore *s, const char *project, const BcRecordRef *ref, BcString *out,
                             BcError *e) {
    if (out)
        memset(out, 0, sizeof(*out));
    BcStatus status = authorized(s, false, e);
    if (status != BC_OK)
        return status;
    if (!out || !uuid(project) || !ref_valid(ref))
        return fail(e, BC_INVALID_INPUT, "RECORD_ARGUMENT");
    const char *p[] = {s->workspace, project, ref->namespace_name, ref->kind, ref->id, ref->hash};
    PGresult *r = NULL;
    status = query(s,
                   "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                   "AND namespace=$3 "
                   "AND kind=$4 AND id=$5::uuid AND content_hash=$6",
                   6, p, NULL, NULL, &r, e);
    if (status == BC_OK)
        status = PQntuples(r) == 1 ? copy_bytea(s, r, 0, 0, out, e)
                                   : fail(e, BC_INVALID_INPUT, "RECORD_NOT_FOUND");
    PQclear(r);
    return status;
}
static bool slot_valid(const BcSlot *slot) {
    return slot && bounded(slot->namespace_name, 20) && bounded(slot->kind, 100) && uuid(slot->id);
}
BcStatus bc_store_link(BcStore *s, const char *project, const BcRecordRef *source, const char *relation,
                       const BcRecordRef *target, BcError *e) {
    BcStatus status = authorized(s, true, e);
    if (status != BC_OK)
        return status;
    if (!uuid(project) || !ref_valid(source) || !ref_valid(target) || !bounded(relation, 128))
        return fail(e, BC_INVALID_INPUT, "REFERENCE_EDGE_ARGUMENT");
    const char *p[] = {s->workspace, project,  source->namespace_name, source->kind, source->id,
                       source->hash, relation, target->namespace_name, target->kind, target->id,
                       target->hash};
    PGresult *r = NULL;
    status = query(s,
                   "INSERT INTO "
                   "carbon.record_edges(workspace_id,project_id,source_namespace,source_kind,source_id,"
                   "source_hash,relation,"
                   "target_namespace,target_kind,target_id,target_hash) "
                   "VALUES($1::uuid,$2::uuid,$3,$4,$5::uuid,$6,$7,$8,$9,$10::uuid,$11) "
                   "ON CONFLICT DO NOTHING RETURNING source_id",
                   11, p, NULL, NULL, &r, e);
    bool inserted = status == BC_OK && PQntuples(r) == 1;
    PQclear(r);
    if (status == BC_OK && !inserted) {
        status = query(s,
                       "SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid AND "
                       "project_id=$2::uuid AND source_namespace=$3 "
                       "AND source_kind=$4 AND source_id=$5::uuid AND source_hash=$6 AND relation=$7 AND "
                       "target_namespace=$8 AND target_kind=$9 "
                       "AND target_id=$10::uuid AND target_hash=$11",
                       11, p, NULL, NULL, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = fail(e, BC_CONFLICT, "REFERENCE_EDGE_CONFLICT");
        PQclear(r);
    }
    return status;
}
BcStatus bc_store_head_cas(BcStore *s, const char *project, const BcSlot *slot, const BcRecordRef *expected,
                           const BcRecordRef *next, BcError *e) {
    BcStatus status = authorized(s, true, e);
    if (status != BC_OK)
        return status;
    if (!uuid(project) || !slot_valid(slot) || !ref_valid(next) || (expected && !ref_valid(expected)) ||
        strcmp(slot->namespace_name, next->namespace_name) ||
        (expected && strcmp(slot->namespace_name, expected->namespace_name)))
        return fail(e, BC_INVALID_INPUT, "HEAD_ARGUMENT");
    const char *p[] = {s->workspace,
                       project,
                       slot->namespace_name,
                       slot->kind,
                       slot->id,
                       next->kind,
                       next->id,
                       next->hash,
                       expected ? expected->kind : NULL,
                       expected ? expected->id : NULL,
                       expected ? expected->hash : NULL};
    PGresult *r = NULL;
    if (!expected)
        status = query(s,
                       "INSERT INTO "
                       "carbon.heads(workspace_id,project_id,namespace,slot_kind,slot_id,record_kind,record_"
                       "id,content_hash,generation) "
                       "VALUES($1::uuid,$2::uuid,$3,$4,$5::uuid,$6,$7::uuid,$8,1) ON CONFLICT DO NOTHING "
                       "RETURNING generation",
                       8, p, NULL, NULL, &r, e);
    else
        status = query(s,
                       "UPDATE carbon.heads SET "
                       "record_kind=$6,record_id=$7::uuid,content_hash=$8,generation=generation+1 "
                       "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$3 AND "
                       "slot_kind=$4 AND slot_id=$5::uuid "
                       "AND record_kind=$9 AND record_id=$10::uuid AND content_hash=$11 RETURNING generation",
                       11, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_CONFLICT, "STALE_HEAD");
    PQclear(r);
    if (status == BC_OK) {
        const char *audit[] = {s->workspace, project,    s->issuer, s->subject, slot->kind,
                               next->id,     next->hash, slot->id,  next->kind, slot->namespace_name};
        status =
            query(s,
                  "WITH a AS (INSERT INTO "
                  "carbon.audit_events(workspace_id,project_id,actor_iss,actor_sub,operation,target_id,"
                  "content_hash) "
                  "VALUES($1::uuid,$2::uuid,$3,$4,'head_published',$6,$7) RETURNING workspace_id,project_id) "
                  "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
                  "SELECT "
                  "workspace_id,project_id,'head_published',$6::uuid,convert_to(json_build_object('slot_kind'"
                  ",$5::text,"
                  "'slot_id',$8::text,'record_kind',$9::text,'namespace',$10::text,'id',$6::text,'content_"
                  "hash',$7::text)::text,'UTF8') FROM a RETURNING sequence",
                  10, audit, NULL, NULL, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = fail(e, BC_STORAGE_FAILURE, "DB_AUDIT_FAILED");
        PQclear(r);
    }
    return status;
}
BcStatus bc_store_head_get(BcStore *s, const char *project, const BcSlot *slot, BcString *out, BcError *e) {
    if (out)
        memset(out, 0, sizeof(*out));
    BcStatus status = authorized(s, false, e);
    if (status != BC_OK)
        return status;
    if (!out || !uuid(project) || !slot_valid(slot))
        return fail(e, BC_INVALID_INPUT, "HEAD_ARGUMENT");
    const char *p[] = {s->workspace, project, slot->namespace_name, slot->kind, slot->id};
    PGresult *r = NULL;
    status = query(s,
                   "SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r ON "
                   "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
                   "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
                   "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace=$3 AND "
                   "h.slot_kind=$4 AND h.slot_id=$5::uuid",
                   5, p, NULL, NULL, &r, e);
    if (status == BC_OK)
        status =
            PQntuples(r) == 1 ? copy_bytea(s, r, 0, 0, out, e) : fail(e, BC_INVALID_INPUT, "HEAD_NOT_FOUND");
    PQclear(r);
    return status;
}
BcStatus bc_store_idempotency(BcStore *s, const char *op, const char *target, const char *key,
                              const char *hash, bool *replayed, int *http_status, BcString *response,
                              BcError *e) {
    if (response)
        memset(response, 0, sizeof(*response));
    if (replayed)
        *replayed = false;
    if (http_status)
        *http_status = 0;
    BcStatus status = authorized(s, true, e);
    if (status != BC_OK)
        return status;
    if (!replayed || !http_status || !response || !bounded(op, 200) || !bounded(target, 200) ||
        !bounded(key, 200) || !digest(hash))
        return fail(e, BC_INVALID_INPUT, "IDEMPOTENCY_ARGUMENT");
    const char *p[] = {s->workspace, s->issuer, s->subject, op, target, key, hash};
    PGresult *r = NULL;
    status = query(
        s,
        "INSERT INTO "
        "carbon.idempotency_records(workspace_id,actor_iss,actor_sub,operation,target_id,key,request_hash) "
        "VALUES($1::uuid,$2,$3,$4,$5,$6,$7) ON CONFLICT DO NOTHING RETURNING key",
        7, p, NULL, NULL, &r, e);
    bool inserted = status == BC_OK && PQntuples(r) == 1;
    PQclear(r);
    if (status != BC_OK || inserted)
        return status;
    status = query(s,
                   "SELECT request_hash,response,http_status FROM carbon.idempotency_records "
                   "WHERE workspace_id=$1::uuid AND actor_iss=$2 AND actor_sub=$3 AND operation=$4 AND "
                   "target_id=$5 AND key=$6 FOR UPDATE",
                   6, p, NULL, NULL, &r, e);
    if (status == BC_OK) {
        if (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), hash))
            status = fail(e, BC_CONFLICT, "IDEMPOTENCY_PAYLOAD_CONFLICT");
        else if (PQgetisnull(r, 0, 1))
            status = fail(e, BC_CONFLICT, "IDEMPOTENCY_PENDING");
        else {
            status = copy_bytea(s, r, 0, 1, response, e);
            if (status == BC_OK) {
                *replayed = true;
                *http_status = atoi(PQgetvalue(r, 0, 2));
            }
        }
    }
    PQclear(r);
    return status;
}
BcStatus bc_store_idempotency_finish(BcStore *s, const char *op, const char *target, const char *key,
                                     const char *hash, int http_status, BcStringView response, BcError *e) {
    BcStatus status = authorized(s, true, e);
    if (status != BC_OK)
        return status;
    if (!bounded(op, 200) || !bounded(target, 200) || !bounded(key, 200) || !digest(hash) ||
        http_status < 200 || http_status > 299 || !response.data || !response.len || response.len > INT_MAX)
        return fail(e, BC_INVALID_INPUT, "IDEMPOTENCY_ARGUMENT");
    char code[4];
    (void)snprintf(code, sizeof(code), "%d", http_status);
    const char *p[] = {s->workspace, s->issuer, s->subject, op, target, key, hash, response.data, code};
    int lengths[] = {0, 0, 0, 0, 0, 0, 0, (int)response.len, 0}, formats[] = {0, 0, 0, 0, 0, 0, 0, 1, 0};
    PGresult *r = NULL;
    status = query(s,
                   "UPDATE carbon.idempotency_records SET response=$8::bytea,http_status=$9::integer "
                   "WHERE workspace_id=$1::uuid AND actor_iss=$2 AND actor_sub=$3 AND operation=$4 AND "
                   "target_id=$5 AND key=$6 "
                   "AND request_hash=$7 AND response IS NULL RETURNING key",
                   9, p, lengths, formats, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_CONFLICT, "IDEMPOTENCY_FINISH_CONFLICT");
    PQclear(r);
    return status;
}
BcStatus bc_store_enqueue(BcStore *s, const char *project, const char *id, const char *kind,
                          BcStringView payload, const char *hash, int attempts, BcError *e) {
    BcStatus status = editor(s, e);
    if (status != BC_OK)
        return status;
    if (!uuid(project) || !uuid(id) || !bounded(kind, 100) || !digest(hash) || !payload.data ||
        !payload.len || payload.len > INT_MAX || attempts < 1 || attempts > 20)
        return fail(e, BC_INVALID_INPUT, "JOB_ARGUMENT");
    char count[4];
    (void)snprintf(count, sizeof(count), "%d", attempts);
    const char *p[] = {s->workspace, project, id, s->issuer, s->subject, kind, payload.data, hash, count};
    int lengths[] = {0, 0, 0, 0, 0, 0, (int)payload.len, 0, 0}, formats[] = {0, 0, 0, 0, 0, 0, 1, 0, 0};
    PGresult *r = NULL;
    status = query(
        s,
        "WITH j AS (INSERT INTO "
        "carbon.jobs(workspace_id,project_id,id,actor_iss,actor_sub,kind,payload,input_hash,max_attempts) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5,$6,$7::bytea,$8,$9::integer) RETURNING *), "
        "e AS (INSERT INTO carbon.job_events(workspace_id,project_id,job_id,kind,data) SELECT "
        "workspace_id,project_id,id,'queued','{}'::bytea FROM j RETURNING sequence) "
        "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) SELECT "
        "workspace_id,project_id,'job_enqueued',id,payload FROM j",
        9, p, lengths, formats, &r, e);
    PQclear(r);
    return status;
}
void bc_claimed_job_free(BcClaimedJob *j) {
    if (j) {
        bc_string_free(&j->payload);
        memset(j, 0, sizeof(*j));
    }
}
static BcStatus claim_job(BcStore *s, const char *workspace, const char *kind, const char *owner, int seconds,
                          BcClaimedJob *out, bool *found, BcError *e) {
    if (out)
        memset(out, 0, sizeof(*out));
    if (found)
        *found = false;
    if (!s || s->in_transaction || !out || !found || !uuid(owner) || seconds < 1 || seconds > 3600)
        return fail(e, BC_INVALID_INPUT, "CLAIM_ARGUMENT");
    char lease[5];
    (void)snprintf(lease, sizeof(lease), "%d", seconds);
    const char *p[] = {owner, lease, workspace, kind};
    PGresult *r = NULL;
    BcStatus status = command(s, "BEGIN", e);
    if (status != BC_OK)
        return status;
    s->in_transaction = true;
    status = query(
        s,
        "WITH candidate AS (SELECT j.workspace_id,j.project_id,j.id FROM carbon.jobs j "
        "WHERE j.attempts<j.max_attempts AND ((j.status='queued' AND j.next_attempt_at<=clock_timestamp()) "
        "OR (j.status='running' AND j.lease_until<=clock_timestamp())) "
        "AND ($3::uuid IS NULL OR j.workspace_id=$3::uuid) AND ($4::text IS NULL OR j.kind=$4) "
        "AND EXISTS(SELECT 1 FROM carbon.memberships m WHERE m.workspace_id=j.workspace_id AND "
        "m.actor_iss=j.actor_iss "
        "AND m.actor_sub=j.actor_sub AND m.active AND 'editor'=ANY(m.roles)) "
        "ORDER BY j.next_attempt_at,j.created_at,j.id FOR UPDATE OF j SKIP LOCKED LIMIT 1) "
        "UPDATE carbon.jobs j SET "
        "status='running',owner=$1::uuid,lease_until=clock_timestamp()+make_interval(secs=>$2::integer),"
        "attempts=attempts+1,fencing_generation=fencing_generation+1 FROM candidate c "
        "WHERE (j.workspace_id,j.project_id,j.id)=(c.workspace_id,c.project_id,c.id) "
        "RETURNING "
        "j.workspace_id::text,j.project_id::text,j.id::text,j.actor_iss,j.actor_sub,j.kind,j.fencing_"
        "generation::text,j.payload",
        4, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) == 1) {
        const size_t sizes[] = {sizeof(out->workspace), sizeof(out->project), sizeof(out->id),
                                sizeof(out->issuer),    sizeof(out->subject), sizeof(out->kind)};
        char *dest[] = {out->workspace, out->project, out->id, out->issuer, out->subject, out->kind};
        for (int i = 0; i < 6; i++) {
            size_t len = (size_t)PQgetlength(r, 0, i);
            if (len >= sizes[i]) {
                status = fail(e, BC_STORAGE_FAILURE, "JOB_STORED_SCOPE_INVALID");
                break;
            }
            memcpy(dest[i], PQgetvalue(r, 0, i), len + 1);
        }
        errno = 0;
        char *end = NULL;
        long long gen = strtoll(PQgetvalue(r, 0, 6), &end, 10);
        if (errno || !end || *end || gen <= 0)
            status = fail(e, BC_STORAGE_FAILURE, "JOB_GENERATION_INVALID");
        if (status == BC_OK) {
            out->generation = (int64_t)gen;
            memcpy(out->owner, owner, 37);
            status = copy_bytea(s, r, 0, 7, &out->payload, e);
        }
        if (status == BC_OK)
            *found = true;
    }
    PQclear(r);
    if (status == BC_OK && *found) {
        const char *event[] = {out->workspace, out->project, out->id};
        status = query(s,
                       "INSERT INTO carbon.job_events(workspace_id,project_id,job_id,kind,data) "
                       "VALUES($1::uuid,$2::uuid,$3::uuid,'running','{}'::bytea)",
                       3, event, NULL, NULL, &r, e);
        PQclear(r);
    }
    if (status == BC_OK)
        status = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    if (status != BC_OK) {
        *found = false;
        bc_claimed_job_free(out);
    }
    return status;
}
BcStatus bc_store_claim(BcStore *s, const char *owner, int seconds, BcClaimedJob *out, bool *found,
                        BcError *e) {
    return claim_job(s, NULL, NULL, owner, seconds, out, found, e);
}
BcStatus bc_store_claim_kind(BcStore *s, const char *workspace, const char *kind, const char *owner,
                             int seconds, BcClaimedJob *out, bool *found, BcError *e) {
    if (!uuid(workspace) || !bounded(kind, 100))
        return fail(e, BC_INVALID_INPUT, "CLAIM_SCOPE_ARGUMENT");
    return claim_job(s, workspace, kind, owner, seconds, out, found, e);
}
static BcStatus job_owned(BcStore *s, const BcClaimedJob *job, BcError *e) {
    BcStatus status = editor(s, e);
    if (status != BC_OK)
        return status;
    if (!job || !uuid(job->project) || !uuid(job->id) || !uuid(job->owner) || job->generation <= 0 ||
        strcmp(s->workspace, job->workspace) || strcmp(s->issuer, job->issuer) ||
        strcmp(s->subject, job->subject))
        return fail(e, BC_INVALID_INPUT, "JOB_SCOPE_MISMATCH");
    return BC_OK;
}
BcStatus bc_store_heartbeat(BcStore *s, const BcClaimedJob *job, int seconds, BcError *e) {
    BcStatus status = job_owned(s, job, e);
    if (status != BC_OK)
        return status;
    if (seconds < 1 || seconds > 3600)
        return fail(e, BC_INVALID_INPUT, "LEASE_ARGUMENT");
    char gen[24], lease[5];
    (void)snprintf(gen, sizeof(gen), "%lld", (long long)job->generation);
    (void)snprintf(lease, sizeof(lease), "%d", seconds);
    const char *p[] = {s->workspace, job->project, job->id, job->owner, gen, lease};
    PGresult *r = NULL;
    status = query(s,
                   "UPDATE carbon.jobs SET lease_until=clock_timestamp()+make_interval(secs=>$6::integer) "
                   "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND owner=$4::uuid "
                   "AND fencing_generation=$5::bigint "
                   "AND status='running' AND lease_until>clock_timestamp() RETURNING id",
                   6, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_CONFLICT, "STALE_JOB_FENCE");
    PQclear(r);
    return status;
}
BcStatus bc_store_job_finish(BcStore *s, const BcClaimedJob *job, BcStringView result, BcError *e) {
    BcStatus status = job_owned(s, job, e);
    if (status != BC_OK)
        return status;
    if (!result.data || !result.len || result.len > INT_MAX)
        return fail(e, BC_INVALID_INPUT, "JOB_RESULT_ARGUMENT");
    char gen[24];
    (void)snprintf(gen, sizeof(gen), "%lld", (long long)job->generation);
    const char *p[] = {s->workspace, job->project, job->id, job->owner, gen, result.data};
    int lengths[] = {0, 0, 0, 0, 0, (int)result.len}, formats[] = {0, 0, 0, 0, 0, 1};
    PGresult *r = NULL;
    status =
        query(s,
              "WITH j AS (UPDATE carbon.jobs SET "
              "status='succeeded',result=$6::bytea,completed_owner=owner,owner=NULL,lease_until=NULL "
              "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND owner=$4::uuid AND "
              "fencing_generation=$5::bigint "
              "AND status='running' AND lease_until>clock_timestamp() RETURNING *), "
              "e AS (INSERT INTO carbon.job_events(workspace_id,project_id,job_id,kind,data) SELECT "
              "workspace_id,project_id,id,'succeeded',result FROM j RETURNING sequence) "
              "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
              "SELECT workspace_id,project_id,'job_succeeded',id,result FROM j RETURNING sequence",
              6, p, lengths, formats, &r, e);
    bool completed = status == BC_OK && PQntuples(r) == 1;
    PQclear(r);
    if (status == BC_OK && !completed) {
        status = query(s,
                       "SELECT 1 FROM carbon.jobs WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                       "AND id=$3::uuid AND completed_owner=$4::uuid AND fencing_generation=$5::bigint "
                       "AND status='succeeded' AND result=$6::bytea",
                       6, p, lengths, formats, &r, e);
        if (status == BC_OK && PQntuples(r) != 1)
            status = fail(e, BC_CONFLICT, "STALE_JOB_FENCE");
        PQclear(r);
    }
    return status;
}
BcStatus bc_store_job_cancel(BcStore *s, const char *project, const char *id, BcError *e) {
    BcStatus status = editor(s, e);
    if (status != BC_OK)
        return status;
    if (!uuid(project) || !uuid(id))
        return fail(e, BC_INVALID_INPUT, "JOB_ARGUMENT");
    const char *p[] = {s->workspace, project, id};
    PGresult *r = NULL;
    status = query(s,
                   "WITH j AS (UPDATE carbon.jobs SET status='cancelled',owner=NULL,lease_until=NULL "
                   "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND status IN "
                   "('queued','running') RETURNING *), "
                   "e AS (INSERT INTO carbon.job_events(workspace_id,project_id,job_id,kind,data) SELECT "
                   "workspace_id,project_id,id,'cancelled','{}'::bytea FROM j RETURNING sequence) "
                   "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) "
                   "SELECT workspace_id,project_id,'job_cancelled',id,'{}'::bytea FROM j RETURNING sequence",
                   3, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_CONFLICT, "JOB_NOT_CANCELLABLE");
    PQclear(r);
    return status;
}

static BcStatus job_fence(BcStore *s, const BcClaimedJob *job, bool take_lock, BcError *e) {
    BcStatus status = job_owned(s, job, e);
    if (status != BC_OK)
        return status;
    char generation[24];
    (void)snprintf(generation, sizeof(generation), "%lld", (long long)job->generation);
    const char *p[] = {s->workspace, job->project, job->id, job->owner, generation};
    PGresult *r = NULL;
    status =
        query(s, take_lock
              ? "SELECT 1 FROM carbon.jobs WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                "AND id=$3::uuid AND owner=$4::uuid AND fencing_generation=$5::bigint AND status='running' "
                "AND lease_until>clock_timestamp() FOR UPDATE"
              : "SELECT 1 FROM carbon.jobs WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                "AND id=$3::uuid AND owner=$4::uuid AND fencing_generation=$5::bigint AND status='running' "
                "AND lease_until>clock_timestamp()",
              5, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_CONFLICT, "STALE_JOB_FENCE");
    PQclear(r);
    return status;
}
BcStatus bc_store_job_fence(BcStore *s, const BcClaimedJob *job, BcError *e) {
    return job_fence(s, job, true, e);
}
BcStatus bc_store_job_check(BcStore *s, const BcClaimedJob *job, BcError *e) {
    return job_fence(s, job, false, e);
}
BcStatus bc_store_job_progress(BcStore *s, const BcClaimedJob *job, const char *stage, int64_t completed,
                               int64_t total, BcError *e) {
    BcStatus status = job_owned(s, job, e);
    if (status != BC_OK)
        return status;
    if (!bounded(stage, 100) || completed < 0 || total < 0 || (total && completed > total))
        return fail(e, BC_INVALID_INPUT, "JOB_PROGRESS_ARGUMENT");
    for (const unsigned char *c = (const unsigned char *)stage; *c; ++c)
        if (!((*c >= 'a' && *c <= 'z') || *c == '_'))
            return fail(e, BC_INVALID_INPUT, "JOB_PROGRESS_ARGUMENT");
    char generation[24], done[24], maximum[24];
    (void)snprintf(generation, sizeof(generation), "%lld", (long long)job->generation);
    (void)snprintf(done, sizeof(done), "%lld", (long long)completed);
    (void)snprintf(maximum, sizeof(maximum), "%lld", (long long)total);
    const char *p[] = {s->workspace, job->project, job->id, job->owner, generation, stage, done, maximum};
    PGresult *r = NULL;
    status = query(s,
                   "WITH j AS (UPDATE carbon.jobs SET progress_stage=$6,completed_units=$7::bigint, "
                   "total_units=CASE WHEN $8::bigint=0 THEN NULL ELSE $8::bigint END "
                   "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND owner=$4::uuid "
                   "AND fencing_generation=$5::bigint AND status='running' AND lease_until>clock_timestamp() "
                   "RETURNING *) "
                   "INSERT INTO carbon.job_events(workspace_id,project_id,job_id,kind,data) SELECT "
                   "workspace_id,project_id,id,'progress', "
                   "convert_to(jsonb_build_object('stage',progress_stage,'completed_units',completed_units,'"
                   "total_units',total_units)::text,'UTF8') "
                   "FROM j RETURNING sequence",
                   8, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_CONFLICT, "STALE_JOB_FENCE");
    PQclear(r);
    return status;
}
BcStatus bc_store_job_fail(BcStore *s, const BcClaimedJob *job, const char *code, const char *error_class,
                           bool retry, int backoff, BcError *e) {
    BcStatus status = job_owned(s, job, e);
    if (status != BC_OK)
        return status;
    static const char *classes[] = {"transient", "permanent", "access", "limit", "cancelled", "unknown"};
    bool valid = false;
    for (size_t i = 0; i < 6; ++i)
        if (error_class && !strcmp(error_class, classes[i]))
            valid = true;
    if (!valid || !bounded(code, 63) || backoff < 0 || backoff > 60000 ||
        (retry && strcmp(error_class, "transient")))
        return fail(e, BC_INVALID_INPUT, "JOB_FAILURE_ARGUMENT");
    char generation[24], delay[16];
    (void)snprintf(generation, sizeof(generation), "%lld", (long long)job->generation);
    (void)snprintf(delay, sizeof(delay), "%d", backoff);
    const char *p[] = {s->workspace, job->project, job->id,     job->owner,
                       generation,   code,         error_class, retry ? "true" : "false",
                       delay};
    PGresult *r = NULL;
    status =
        query(s,
              "WITH j AS (UPDATE carbon.jobs SET error_code=$6,error_class=$7,owner=NULL,lease_until=NULL, "
              "status=CASE WHEN $8::boolean AND attempts<max_attempts THEN 'queued' ELSE 'failed' END, "
              "next_attempt_at=clock_timestamp()+($9::integer*interval '1 millisecond') "
              "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND owner=$4::uuid "
              "AND fencing_generation=$5::bigint AND status='running' AND lease_until>clock_timestamp() "
              "RETURNING *), "
              "e AS (INSERT INTO carbon.job_events(workspace_id,project_id,job_id,kind,data) SELECT "
              "workspace_id,project_id,id,status,'{}'::bytea FROM j RETURNING sequence) "
              "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) SELECT "
              "workspace_id,project_id,'job_'||status,id,'{}'::bytea FROM j RETURNING sequence",
              9, p, NULL, NULL, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = fail(e, BC_CONFLICT, "STALE_JOB_FENCE");
    PQclear(r);
    return status;
}
BcStatus bc_store_jobs_reap(BcStore *s, const char *workspace, size_t limit, size_t *changed, BcError *e) {
    if (changed)
        *changed = 0;
    if (!s || s->in_transaction || !changed || !uuid(workspace) || !limit || limit > 100)
        return fail(e, BC_INVALID_INPUT, "JOB_REAPER_ARGUMENT");
    BcStatus status = command(s, "BEGIN", e);
    if (status != BC_OK)
        return status;
    s->in_transaction = true;
    char count[8];
    (void)snprintf(count, sizeof(count), "%zu", limit);
    const char *p[] = {workspace, count};
    PGresult *r = NULL;
    status = query(
        s,
        "WITH candidates AS (SELECT j.workspace_id,j.project_id,j.id, "
        "NOT EXISTS(SELECT 1 FROM carbon.memberships m WHERE m.workspace_id=j.workspace_id AND "
        "m.actor_iss=j.actor_iss "
        "AND m.actor_sub=j.actor_sub AND m.active AND 'editor'=ANY(m.roles)) revoked FROM carbon.jobs j "
        "WHERE j.workspace_id=$1::uuid AND j.status IN ('queued','running') AND "
        "((j.status='running' AND j.lease_until<=clock_timestamp() AND j.attempts>=j.max_attempts) OR "
        "NOT EXISTS(SELECT 1 FROM carbon.memberships m WHERE m.workspace_id=j.workspace_id AND "
        "m.actor_iss=j.actor_iss "
        "AND m.actor_sub=j.actor_sub AND m.active AND 'editor'=ANY(m.roles))) "
        "ORDER BY j.created_at,j.id FOR UPDATE OF j SKIP LOCKED LIMIT $2::integer), "
        "j AS (UPDATE carbon.jobs j SET status=CASE WHEN c.revoked THEN 'cancelled' ELSE 'failed' END, "
        "error_code=CASE WHEN c.revoked THEN 'MEMBERSHIP_REVOKED' ELSE 'JOB_ATTEMPTS_EXHAUSTED' END, "
        "error_class=CASE WHEN c.revoked THEN 'access' ELSE 'limit' END,owner=NULL,lease_until=NULL FROM "
        "candidates c "
        "WHERE (j.workspace_id,j.project_id,j.id)=(c.workspace_id,c.project_id,c.id) RETURNING j.*), "
        "e AS (INSERT INTO carbon.job_events(workspace_id,project_id,job_id,kind,data) SELECT "
        "workspace_id,project_id,id,status,'{}'::bytea FROM j RETURNING sequence) "
        "INSERT INTO carbon.outbox(workspace_id,project_id,kind,aggregate_id,payload) SELECT "
        "workspace_id,project_id,'job_'||status,id,'{}'::bytea FROM j RETURNING sequence",
        2, p, NULL, NULL, &r, e);
    if (status == BC_OK)
        *changed = (size_t)PQntuples(r);
    PQclear(r);
    if (status == BC_OK)
        status = bc_store_commit(s, e);
    else
        bc_store_rollback(s);
    return status;
}
