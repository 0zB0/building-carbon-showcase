#define _POSIX_C_SOURCE 200809L
#include "pg_internal.h"

BcAverageV2StoreLimits bc_average_v2_store_limits(void) {
    BcScenarioLimits source = bc_scenario_limits();
    source.max_records = 160000;
    source.max_events = 10000;
    source.max_reference_checks = 8000000;
    return (BcAverageV2StoreLimits){bc_average_v2_limits(), source, 200, UINT64_C(536870912)};
}
void v2pg_done(V2Pg *p) {
    bc_average_v2_adoption_index_free(p->adoption);
    bc_scenario_review_context_free(p->review_context);
    bc_free(p->allocator, p->adoption_records);
    bc_free(p->allocator, p->current_records);
    bc_free(p->allocator, p->head_pins);
    for(size_t i=0;i<p->normalized_count;i++)bc_json_free(&p->normalized_records[i]);
    bc_free(p->allocator,p->normalized_records);
    bc_free(p->allocator,p->normalized_sources);
    bc_scenario_source_plan_v2_free(p->current_native);
    bc_json_free(&p->current_selection);
    p->current_native = NULL;
    p->current_sources = NULL;
    p->adoption = NULL;
    p->review_context = NULL;
    p->adoption_records = NULL;
    p->current_records = NULL;
    p->head_pins = NULL;
    p->head_count = p->head_capacity = 0;
    p->normalized_records = NULL;
    p->normalized_sources = NULL;
    p->normalized_count = 0;
}
BcStatus v2pg_uuid(V2Pg *p, const char *kind, const char *parent, yyjson_val *subject, char out[37]) {
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    yyjson_mut_val *key = aa(&w);
    const char *values[] = {"building-carbon:average-replacements:v2:private-record", kind, parent};
    for (size_t i = 0; i < 3; ++i)
        av2_append(&w, key, w.status == BC_OK ? yyjson_mut_strcpy(w.doc, values[i]) : NULL);
    if (subject)
        av2_append(&w, key, ac(&w, subject));
    yyjson_doc *document = av2_imut(&w, key);
    BcString raw = {0};
    char hash[65];
    if (w.status == BC_OK)
        w.status = bc_canonical_encode(p->allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(document), "",
                                       &raw, p->error);
    if (w.status == BC_OK)
        w.status = bc_sha256(raw.data, raw.len, hash, p->error);
    if (w.status == BC_OK) {
        hash[12] = '8';
        unsigned value = (unsigned)(hash[16] <= '9' ? hash[16] - '0' : hash[16] - 'a' + 10);
        hash[16] = "89ab"[value & 3u];
        (void)snprintf(out, 37, "%.8s-%.4s-%.4s-%.4s-%.12s", hash, hash + 8, hash + 12, hash + 16, hash + 20);
    }
    bc_string_free(&raw);
    yyjson_doc_free(document);
    yyjson_mut_doc_free(w.doc);
    return w.status;
}
BcStatus v2pg_fail(V2Pg *p, BcStatus status, const char *code) {
    return bc_error(p->error, status, code, "average_replacements_v2",
                    "Exact native average source authority or custody is unavailable");
}
BcStatus v2pg_step(V2Pg *p) {
    if ((p->limits.pure.cancelled && p->limits.pure.cancelled(p->limits.pure.cancellation_context)) ||
        (p->limits.source.cancelled &&
         (p->limits.source.cancelled != p->limits.pure.cancelled ||
          p->limits.source.cancellation_context != p->limits.pure.cancellation_context) &&
         p->limits.source.cancelled(p->limits.source.cancellation_context)))
        return v2pg_fail(p, BC_CANCELLED, "AVERAGE_V2_CANCELLED");
    if (p->checks++ >= p->limits.pure.max_reference_checks)
        return v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_REFERENCE_LIMIT");
    return BC_OK;
}
BcStatus v2pg_record_bytes(V2Pg *p, size_t length) {
    if (p->record_bytes > p->limits.max_source_bytes || length > p->limits.max_source_bytes - p->record_bytes)
        return v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_BYTE_LIMIT");
    p->record_bytes += length;
    return BC_OK;
}
BcStatus v2pg_start(V2Pg *p, BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                    const char *project, const BcAverageV2StoreLimits *limits, BcRole role, BcError *error) {
    if (!p || !store || !schemas || !files || !project || !store->in_transaction || !store->authorized)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_STORE_ARGUMENT", "",
                        "One authorized transaction and exact private source store are required");
    *p = (V2Pg){.store = store,
                .connection = store->connection,
                .allocator = store->allocator,
                .workspace = store->workspace,
                .issuer = store->issuer,
                .subject = store->subject,
                .schemas = schemas,
                .files = files,
                .project = project,
                .limits = limits ? *limits : bc_average_v2_store_limits(),
                .error = error};
    if (!p->limits.max_batch_items || p->limits.max_batch_items > 200)
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_BATCH_POLICY");
    BcStatus status = v2pg_step(p);
    /* require_role updates the transaction's admitted operation role. Nested
     * readers must recheck the actual caller role without downgrading an
     * authorized editor before its remaining atomic writes. */
    if (status == BC_OK)
        status = bc_store_require_role(store, role == BC_ROLE_READ ? store->role : role, error);
    return status;
}
BcStatus v2pg_query(V2Pg *p, const char *sql, int n, const char *const *parameters, PGresult **out) {
    *out = NULL;
    BcStatus status = v2pg_step(p);
    if (status != BC_OK)
        return status;
    *out = PQexecParams(p->connection, sql, n, NULL, parameters, NULL, NULL, 1);
    if (!*out || (PQresultStatus(*out) != PGRES_TUPLES_OK && PQresultStatus(*out) != PGRES_COMMAND_OK)) {
        PQclear(*out);
        *out = NULL;
        return v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_DATABASE");
    }
    return BC_OK;
}
const char *v2pg_definition(const char *kind) {
    static const char *const kinds[] = {BC_AVERAGE_V2_PLAN_KIND,      BC_AVERAGE_V2_ANCHOR_KIND,
                                        BC_AVERAGE_V2_WITNESS_KIND,   BC_AVERAGE_V2_MODEL_KIND,
                                        BC_AVERAGE_V2_CANDIDATE_KIND, BC_AVERAGE_V2_BINDING_KIND,
                                        BC_AVERAGE_V2_CAPTURE_KIND};
    static const char *const defs[] = {"SourcePlanIndex",     "SourceAnchor", "RslWitness",
                                       "FactorModel",         "Candidate",    "Binding",
                                       "SnapshotCaptureIndex"};
    for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds); ++i)
        if (!strcmp(kind, kinds[i]))
            return defs[i];
    return NULL;
}
BcStatus v2pg_get(V2Pg *p, const BcRecordRef *ref, BcJson *out) {
    *out = (BcJson){0};
    PGresult *rows = NULL;
    const char *sql =
        p->captured
            ? "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
              "AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND "
              "octet_length(raw_bytes)<=16777216"
            : "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
              "AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND "
              "octet_length(raw_bytes)<=16777216 FOR SHARE";
    BcStatus status = v2pg_query(
        p, sql, 6,
        (const char *[]){p->workspace, p->project, ref->namespace_name, ref->kind, ref->id, ref->hash},
        &rows);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_RECORD_MISSING");
    if (status == BC_OK)
        status = v2pg_record_bytes(p, (size_t)PQgetlength(rows, 0, 0));
    if (status == BC_OK)
        status = bc_json_parse(p->allocator, PQgetvalue(rows, 0, 0), (size_t)PQgetlength(rows, 0, 0), NULL,
                               out, p->error);
    PQclear(rows);
    yyjson_val *value = yyjson_doc_get_root(out->doc);
    const char *definition = v2pg_definition(ref->kind);
    bool snapshot_index = !strcmp(ref->kind, "CalculationSnapshotIndex") ||
                          !strcmp(ref->kind, "ExtendedCalculationSnapshotIndex");
    if (status == BC_OK && !snapshot_index)
        status = bc_schema_validate_ex(p->schemas, definition ? "average_v2_rt" : ref->namespace_name,
                                       definition ? definition : ref->kind, value,
                                       BC_CALCULATION_PRIVATE_SCHEMA_STEPS, p->error);
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest_ex(
            p->allocator,
            !strcmp(ref->namespace_name, "whole_life") ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE, value,
            "record", BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, p->error);
    if (status == BC_OK && (strcmp(hash, ref->hash) || !ai(af(value, "id"), ref->id) ||
                            (af(value, "content_hash") && !ai(af(value, "content_hash"), hash)) ||
                            (af(value, "workspace_id") && !ai(af(value, "workspace_id"), p->workspace)) ||
                            (af(value, "project_id") && !ai(af(value, "project_id"), p->project))))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_RECORD_INTEGRITY");
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus v2pg_put(V2Pg *p, const char *kind, yyjson_val *value) {
    if (p->captured || !p->store)
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_READ_ONLY_CONTEXT");
    const char *definition = v2pg_definition(kind);
    BcStatus status = v2pg_step(p);
    if (status == BC_OK)
        status = bc_schema_validate_ex(p->schemas, definition ? "average_v2_rt" : "base",
                                       definition ? definition : kind, value,
                                       BC_CALCULATION_PRIVATE_SCHEMA_STEPS, p->error);
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, value, "record", hash, p->error);
    if (status == BC_OK && (!ai(af(value, "workspace_id"), p->workspace) ||
                            (af(value, "project_id") && !ai(af(value, "project_id"), p->project)) ||
                            (af(value, "content_hash") && !ai(af(value, "content_hash"), hash))))
        status = v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_RECORD_SCOPE");
    BcString raw = {0};
    if (status == BC_OK)
        status = bc_canonical_encode(p->allocator, BC_CANONICAL_BASE, value, "", &raw, p->error);
    BcRecordRef ref = {"base", kind, as(af(value, "id")), hash, "record"};
    if (status == BC_OK)
        status = bc_store_record_put(p->store, p->project, &ref, (BcStringView){raw.data, raw.len}, p->error);
    bc_string_free(&raw);
    return status;
}
BcStatus v2pg_link(V2Pg *p, const char *owner_kind, yyjson_val *owner, const char *relation,
                   const char *target_kind, yyjson_val *target) {
    if (p->captured || !p->store)
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_READ_ONLY_CONTEXT");
    BcRecordRef source = v2pg_ref(owner_kind, owner), next = v2pg_ref(target_kind, target);
    char target_hash[65];
    BcStatus status = v2pg_step(p);
    if (status == BC_OK)
        status =
            bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, target, "record", target_hash, p->error);
    next.hash = target_hash;
    if (status == BC_OK)
        status = bc_store_link(p->store, p->project, &source, relation, &next, p->error);
    return status;
}
static bool decimal_uint(const char *text, uint64_t *out) {
    *out = 0;
    if (!*text)
        return false;
    for (const char *p = text; *p; ++p) {
        unsigned char digit = (unsigned char)*p;
        if (digit < '0' || digit > '9' || *out > (UINT64_MAX - (uint64_t)(digit - '0')) / 10)
            return false;
        *out = *out * 10 + (uint64_t)(digit - '0');
    }
    return true;
}
BcStatus v2pg_artifact(V2Pg *p, yyjson_val *pin, bool verify_bytes) {
    const char *hash = as(af(pin, af(pin, "sha256") ? "sha256" : "content_hash"));
    PGresult *rows = NULL;
    const char *scoped =
        "SELECT a.byte_length::text,a.media_type,a.redistribution FROM carbon.artifacts a WHERE "
        "a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4";
    const char *authorized =
        "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR "
        "SHARE) "
        "SELECT a.byte_length::text,a.media_type,a.redistribution FROM carbon.artifacts a WHERE "
        "a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 "
        "AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) "
        "FOR SHARE OF a";
    BcStatus status = v2pg_query(
        p, p->captured ? scoped : authorized, p->captured ? 4 : 6,
        (const char *[]){p->workspace, p->project, as(af(pin, "artifact_id")), hash, p->issuer, p->subject},
        &rows);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = v2pg_fail(p, p->captured ? BC_STORAGE_FAILURE : BC_INVALID_INPUT,
                           p->captured ? "AVERAGE_V2_ARTIFACT_MISSING" : "SOURCE_ACCESS_DENIED");
    BcArtifact artifact = {0};
    if (status == BC_OK && (!decimal_uint(PQgetvalue(rows, 0, 0), &artifact.byte_length) ||
                            !artifact.byte_length || artifact.byte_length > UINT64_C(268435456) ||
                            strcmp(as(af(pin, "media_type")), PQgetvalue(rows, 0, 1)) ||
                            strcmp(as(af(pin, "redistribution")), PQgetvalue(rows, 0, 2))))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_ARTIFACT_METADATA");
    if (status == BC_OK && af(pin, "byte_length")) {
        Av2 w = v2pg_work(p);
        if (av2_size(&w, af(pin, "byte_length")) != artifact.byte_length)
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_ARTIFACT_METADATA");
        if (w.status != BC_OK)
            status = w.status;
    }
    if (status == BC_OK && verify_bytes) {
        if (p->source_bytes > p->limits.max_source_bytes ||
            artifact.byte_length > p->limits.max_source_bytes - p->source_bytes)
            status = v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_SOURCE_BYTE_LIMIT");
        else
            p->source_bytes += artifact.byte_length;
    }
    (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", hash);
    int fd = -1;
    if (status == BC_OK && verify_bytes)
        status = bc_artifact_open_verified(p->files, &artifact, &fd, p->error);
    if (fd >= 0)
        (void)close(fd);
    PQclear(rows);
    return status;
}
BcStatus v2pg_source_artifact(V2Pg *p, yyjson_val *source, BcJson *out) {
    *out = (BcJson){0};
    bool evidence = af(source, "source_document_id") != NULL;
    const char *id = as(af(source, evidence ? "source_document_id" : "artifact_id")),
               *hash = as(af(source, evidence ? "source_content_hash"
                                              : (af(source, "sha256") ? "sha256" : "content_hash")));
    PGresult *rows = NULL;
    BcStatus status =
        v2pg_query(p,
                   p->captured ? "SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts "
                                 "WHERE workspace_id=$1::uuid "
                                 "AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4"
                               : "SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts "
                                 "WHERE workspace_id=$1::uuid "
                                 "AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4 FOR SHARE",
                   4, (const char *[]){p->workspace, p->project, id, hash}, &rows);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_ARTIFACT_MISSING");
    uint64_t length = 0;
    if (status == BC_OK &&
        (!decimal_uint(PQgetvalue(rows, 0, 0), &length) || !length || length > UINT64_C(268435456) ||
         (!evidence && (!ai(af(source, "media_type"), PQgetvalue(rows, 0, 1)) ||
                        !ai(af(source, "redistribution"), PQgetvalue(rows, 0, 2))))))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_ARTIFACT_METADATA");
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    w.status = status == BC_OK ? w.status : status;
    yyjson_mut_val *artifact = ao(&w);
    at(&w, artifact, "artifact_id", id);
    at(&w, artifact, "sha256", hash);
    an(&w, artifact, "byte_length", (size_t)length);
    if (status == BC_OK) {
        at(&w, artifact, "media_type", PQgetvalue(rows, 0, 1));
        at(&w, artifact, "redistribution", PQgetvalue(rows, 0, 2));
    }
    PQclear(rows);
    status = av2_finish(&w, artifact, "SourceArtifact", out);
    if (status == BC_OK)
        status = v2pg_artifact(p, yyjson_doc_get_root(out->doc), true);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus v2pg_artifacts(V2Pg *p, yyjson_val *pins) {
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *pin;
    BcStatus status = BC_OK;
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&it)))
        status = v2pg_artifact(p, pin, true);
    return status;
}
BcStatus v2pg_artifact_publish(V2Pg *p, yyjson_val *metadata, const char *project_revision) {
    if (p->captured || !p->store)
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_READ_ONLY_CONTEXT");
    Av2 w = v2pg_work(p);
    av2_schema(&w, "average_v2_rt", "SourceArtifact", metadata);
    char length[32];
    (void)snprintf(length, sizeof(length), "%zu", av2_size(&w, af(metadata, "byte_length")));
    PGresult *rows = NULL;
    BcStatus status = w.status;
    if (status == BC_OK)
        status = v2pg_query(
            p,
            "INSERT INTO carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,"
            "parent_namespace,parent_kind,parent_id,redistribution) VALUES($1::uuid,$2::uuid,$3::uuid,"
            "$4,$5::bigint,$6,'base','Project',$7::uuid,$8) RETURNING 1",
            8,
            (const char *[]){p->workspace, p->project, as(af(metadata, "artifact_id")),
                             as(af(metadata, "sha256")), length, as(af(metadata, "media_type")),
                             project_revision, as(af(metadata, "redistribution"))},
            &rows);
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = v2pg_query(
            p,
            "INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING 1",
            5,
            (const char *[]){p->workspace, p->project, as(af(metadata, "artifact_id")), p->issuer,
                             p->subject},
            &rows);
    PQclear(rows);
    return status;
}
void v2pg_plan_free(V2Plan *plan) {
    bc_average_v2_close(plan->pure);
    bc_scenario_source_plan_v2_free(plan->native);
    bc_json_free(&plan->facts);
    bc_json_free(&plan->index);
    memset(plan, 0, sizeof(*plan));
}
BcStatus v2pg_plan_open(V2Pg *p, const BcRecordRef *ref, V2Plan *out) {
    memset(out, 0, sizeof(*out));
    if (strcmp(ref->namespace_name, "base") || strcmp(ref->kind, BC_AVERAGE_V2_PLAN_KIND))
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_PLAN_REFERENCE");
    BcStatus status = v2pg_get(p, ref, &out->index);
    yyjson_val *index = yyjson_doc_get_root(out->index.doc);
    if (status == BC_OK)
        status = v2pg_artifact(p, af(index, "facts_document"), false);
    BcArtifactStore owner_files = *p->files;
    owner_files.allocator = p->allocator;
    if (status == BC_OK)
        status = bc_average_v2_source_store_open(&owner_files, p->schemas, index, &p->limits.pure,
                                                 &out->facts, &out->pure, p->error);
    yyjson_val *facts = yyjson_doc_get_root(out->facts.doc);
    if (status == BC_OK)
        status = v2pg_artifacts(p, af(facts, "source_artifacts"));
    if (status == BC_OK)
        status = v2pg_facts_records(p, facts);
    if (status == BC_OK)
        status = v2pg_facts_edges(p, index, facts);
    if (status == BC_OK)
        status = bc_scenario_source_plan_v2_reopen(p->allocator, p->schemas, facts, &p->limits.source,
                                                   &out->native, p->error);
    if (status != BC_OK)
        v2pg_plan_free(out);
    return status;
}
