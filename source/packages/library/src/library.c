#include "bc/library.h"
#include <limits.h>
#include <string.h>

static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Exact reviewed profile publication failed");
}
static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *value = yyjson_obj_get(v, key);
    return yyjson_is_str(value) && !memchr(yyjson_get_str(value), 0, yyjson_get_len(value))
               ? yyjson_get_str(value)
               : "";
}
static BcStatus query(BcStore *s, const char *sql, int count, const char *const *values, const int *lengths,
                      const int *formats, PGresult **out, BcError *e) {
    *out = PQexecParams(s->connection, sql, count, NULL, values, lengths, formats, 0);
    if (!*out || (PQresultStatus(*out) != PGRES_TUPLES_OK && PQresultStatus(*out) != PGRES_COMMAND_OK))
        return fail(e, BC_STORAGE_FAILURE, "LIBRARY_DATABASE_OPERATION_FAILED");
    return BC_OK;
}
BcStatus bc_library_profile_publish(BcStore *s, BcSchemaRegistry *schemas, yyjson_val *value, bool *inserted,
                                    BcError *e) {
    if (inserted)
        *inserted = false;
    if (!s || !schemas || !value || !inserted || !s->connection || !s->in_transaction || !s->authorized)
        return fail(e, BC_INVALID_INPUT, "LIBRARY_AUTHORIZED_TRANSACTION_REQUIRED");
    BcStatus st = bc_store_require_role(s, BC_ROLE_REVIEWER, e);
    if (st == BC_OK)
        st = bc_store_require_role(s, BC_ROLE_ADMIN, e);
    if (st == BC_OK)
        st = bc_calculation_validate_profile(s->allocator, schemas, value, e);
    if (st == BC_OK && strcmp(text(value, "workspace_id"), s->workspace))
        st = fail(e, BC_INVALID_INPUT, "LIBRARY_PROFILE_WORKSPACE_MISMATCH");
    const char *status = text(value, "status"), *purpose = text(value, "purpose"),
               *jurisdiction = text(value, "jurisdiction");
    if (st == BC_OK && (strcmp(status, "reviewed") && strcmp(status, "development_ready")))
        st = fail(e, BC_INVALID_INPUT, "LIBRARY_PROFILE_REVIEW_REQUIRED");
    if (st == BC_OK && (!*purpose || !*jurisdiction))
        st = fail(e, BC_INVALID_INPUT, "LIBRARY_PROFILE_SEARCH_METADATA_INVALID");
    BcString canonical = {0};
    if (st == BC_OK)
        st = bc_canonical_encode(s->allocator, BC_CANONICAL_BASE, value, NULL, &canonical, e);
    if (st == BC_OK && canonical.len > INT_MAX)
        st = fail(e, BC_RESOURCE_LIMIT, "LIBRARY_PROFILE_SIZE_LIMIT");
    const char *id = text(value, "id"), *hash = text(value, "content_hash");
    const char *lock[] = {s->workspace, id};
    PGresult *r = NULL;
    if (st == BC_OK)
        st = query(s,
                   "SELECT "
                   "pg_advisory_xact_lock(hashtextextended('carbon.library.profile:'||$1::text||':'||$2::"
                   "text,1840911))",
                   2, lock, NULL, NULL, &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = query(
            s,
            "SELECT content_hash,canonical_bytes FROM carbon.library_records WHERE workspace_id=$1::uuid "
            "AND namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid FOR SHARE",
            2, lock, NULL, NULL, &r, e);
    bool exists = st == BC_OK && PQntuples(r) != 0;
    if (exists) {
        size_t length = 0;
        unsigned char *bytes = PQunescapeBytea((const unsigned char *)PQgetvalue(r, 0, 1), &length);
        if (!bytes)
            st = fail(e, BC_OUT_OF_MEMORY, "LIBRARY_RECORD_MEMORY");
        else if (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), hash) || length != canonical.len ||
                 memcmp(bytes, canonical.data, canonical.len))
            st = fail(e, BC_CONFLICT, "LIBRARY_IMMUTABLE_PROFILE_CONFLICT");
        PQfreemem(bytes);
    }
    PQclear(r);
    r = NULL;
    if (st == BC_OK && !exists) {
        const char *values[] = {s->workspace, id, hash, canonical.data, status, jurisdiction, purpose};
        int lengths[] = {0, 0, 0, (int)canonical.len, 0, 0, 0};
        int formats[] = {0, 0, 0, 1, 0, 0, 0};
        st = query(
            s,
            "INSERT INTO "
            "carbon.library_records(workspace_id,namespace,kind,id,content_hash,raw_bytes,canonical_bytes,"
            "projection) "
            "VALUES($1::uuid,'base','MethodologyProfileRevision',$2::uuid,$3,$4::bytea,$4::bytea,"
            "jsonb_build_object('id',$2::text,'status',$5::text,'jurisdiction',$6::text,'purpose',$7::text))",
            7, values, lengths, formats, &r, e);
        if (st == BC_OK && strcmp(PQcmdTuples(r), "1"))
            st = fail(e, BC_STORAGE_FAILURE, "LIBRARY_PROFILE_NOT_INSERTED");
        PQclear(r);
        r = NULL;
        if (st == BC_OK) {
            const char *audit[] = {s->workspace, s->issuer, s->subject, id, hash};
            st = query(
                s,
                "INSERT INTO "
                "carbon.audit_events(workspace_id,actor_iss,actor_sub,operation,target_id,content_hash) "
                "VALUES($1::uuid,$2,$3,'library.profile.publish',$4,$5)",
                5, audit, NULL, NULL, &r, e);
        }
        PQclear(r);
        r = NULL;
        if (st == BC_OK)
            *inserted = true;
    }
    bc_string_free(&canonical);
    return st;
}
