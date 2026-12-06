#include "bc/average_v2_application.h"
#include "bc/average_v2_capture.h"
#include "internal.h"
#include <errno.h>

typedef struct {
    Av2 w;
    PGconn *connection;
    BcArtifactStore *files;
    const char *workspace, *project;
    BcAverageV2StoreLimits limits;
    size_t work;
    bool reference_limit;
    uint64_t bytes;
} Replay;
typedef struct {
    BcRecordRef ref;
    yyjson_val *value;
} ReplayRecord;
typedef struct {
    const char *id;
    yyjson_val *value;
} ReplayArtifact;

static BcStatus reject(Replay *r, BcStatus status, const char *code) {
    return av2_fail(&r->w, status, code,
                    "Exact immutable average capture or original source custody differs");
}
/* Every nested native context borrows the same caller cancellation and work
 * budget. Opening a new Plan, application or page never renews that budget. */
static bool cancelled(void *context) {
    Replay *r = context;
    if ((r->limits.pure.cancelled && r->limits.pure.cancelled(r->limits.pure.cancellation_context)) ||
        (r->limits.source.cancelled && r->limits.source.cancelled(r->limits.source.cancellation_context)))
        return true;
    if (r->work >= r->limits.pure.max_reference_checks) {
        r->reference_limit = true;
        return true;
    }
    r->work++;
    return false;
}
static PGresult *query(Replay *r, const char *sql, int count, const char *const *parameters, int format) {
    if (!av2_step(&r->w))
        return NULL;
    PGresult *rows = PQexecParams(r->connection, sql, count, NULL, parameters, NULL, NULL, format);
    if (!rows || PQresultStatus(rows) != PGRES_TUPLES_OK) {
        PQclear(rows);
        (void)reject(r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_DATABASE");
        return NULL;
    }
    return rows;
}
static void *allocate(Replay *r, size_t count, size_t width) {
    size_t bytes = 0;
    if (!av2_step(&r->w))
        return NULL;
    if (!bc_size_multiply(count, width, &bytes)) {
        (void)reject(r, BC_RESOURCE_LIMIT, "AVERAGE_V2_CAPTURE_SIZE");
        return NULL;
    }
    void *value = bc_alloc(r->w.a, bytes ? bytes : 1);
    if (!value)
        av2_memory(&r->w);
    return value;
}
static void scope(Replay *r, yyjson_val *value) {
    if (r->w.status == BC_OK &&
        (!ai(af(value, "workspace_id"), r->workspace) || !ai(af(value, "project_id"), r->project)))
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_SCOPE");
}
static void digest(Replay *r, BcCanonicalProfile profile, yyjson_val *value, const char *kind,
                   char hash[65]) {
    if (!av2_step(&r->w))
        return;
    if (!*kind) {
        /* Full values, including the ordered attribution array, have no
         * record preimage or excluded fields. The record digest API requires
         * an object and cannot express this private byte-hash convention. */
        BcString canonical = {0};
        r->w.status = bc_canonical_encode_ex(r->w.a, profile, value, "",
                                             BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &canonical, r->w.error);
        if (r->w.status == BC_OK)
            r->w.status = bc_sha256(canonical.data, canonical.len, hash, r->w.error);
        bc_string_free(&canonical);
    } else
        r->w.status = bc_canonical_digest_ex(r->w.a, profile, value, kind,
                                             BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, r->w.error);
}
static void same(Replay *r, BcCanonicalProfile profile, yyjson_val *left, yyjson_val *right) {
    char a[65], b[65];
    digest(r, profile, left, "", a);
    digest(r, profile, right, "", b);
    if (r->w.status == BC_OK && strcmp(a, b))
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_CONTENT");
}
static const char *definition(const char *kind) {
    static const char *const kinds[] = {BC_AVERAGE_V2_PLAN_KIND,      BC_AVERAGE_V2_ANCHOR_KIND,
                                        BC_AVERAGE_V2_WITNESS_KIND,   BC_AVERAGE_V2_MODEL_KIND,
                                        BC_AVERAGE_V2_CANDIDATE_KIND, BC_AVERAGE_V2_BINDING_KIND,
                                        BC_AVERAGE_V2_CAPTURE_KIND};
    static const char *const definitions[] = {"SourcePlanIndex",     "SourceAnchor", "RslWitness",
                                              "FactorModel",         "Candidate",    "Binding",
                                              "SnapshotCaptureIndex"};
    for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds); i++)
        if (!strcmp(kind, kinds[i]))
            return definitions[i];
    return NULL;
}
static bool snapshot_index(const BcRecordRef *ref) {
    return (!strcmp(ref->namespace_name, "base") && !strcmp(ref->kind, "CalculationSnapshotIndex")) ||
           (!strcmp(ref->namespace_name, "whole_life") &&
            !strcmp(ref->kind, "ExtendedCalculationSnapshotIndex"));
}
static BcJson record(Replay *r, const BcRecordRef *ref) {
    BcJson out = {0};
    PGresult *rows =
        query(r,
              "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
              "AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 "
              "AND octet_length(raw_bytes)<=16777216",
              6,
              (const char *[]){r->workspace, r->project, ref->namespace_name, ref->kind, ref->id, ref->hash},
              1);
    if (r->w.status == BC_OK && PQntuples(rows) != 1)
        (void)reject(r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_RECORD_MISSING");
    if (r->w.status == BC_OK)
        r->w.status = bc_json_parse(r->w.a, PQgetvalue(rows, 0, 0), (size_t)PQgetlength(rows, 0, 0), NULL,
                                    &out, r->w.error);
    PQclear(rows);
    yyjson_val *value = yyjson_doc_get_root(out.doc);
    const char *name = definition(ref->kind);
    if (r->w.status == BC_OK && !snapshot_index(ref))
        r->w.status = bc_schema_validate_ex(r->w.schemas, name ? "average_v2_rt" : ref->namespace_name,
                                            name ? name : ref->kind, value,
                                            BC_CALCULATION_PRIVATE_SCHEMA_STEPS, r->w.error);
    char hash[65];
    digest(r, !strcmp(ref->namespace_name, "whole_life") ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE, value,
           ref->hash_kind, hash);
    if (r->w.status == BC_OK &&
        (strcmp(hash, ref->hash) || !ai(af(value, "id"), ref->id) ||
         (af(value, "content_hash") && !ai(af(value, "content_hash"), ref->hash)) ||
         (af(value, "workspace_id") && !ai(af(value, "workspace_id"), r->workspace)) ||
         (af(value, "project_id") && !ai(af(value, "project_id"), r->project))))
        (void)reject(r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_RECORD_INTEGRITY");
    return out;
}
static void link(Replay *r, const BcRecordRef *owner, const char *relation, const BcRecordRef *target,
                 bool unique) {
    PGresult *rows = query(
        r,
        "SELECT target_namespace,target_kind,target_id::text,target_hash FROM carbon.record_edges "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace=$3 AND source_kind=$4 "
        "AND source_id=$5::uuid AND source_hash=$6 AND relation=$7",
        7,
        (const char *[]){r->workspace, r->project, owner->namespace_name, owner->kind, owner->id, owner->hash,
                         relation},
        0);
    bool found = false;
    for (int i = 0; r->w.status == BC_OK && i < PQntuples(rows) && av2_step(&r->w); i++)
        found |= !strcmp(PQgetvalue(rows, i, 0), target->namespace_name) &&
                 !strcmp(PQgetvalue(rows, i, 1), target->kind) &&
                 !strcmp(PQgetvalue(rows, i, 2), target->id) && !strcmp(PQgetvalue(rows, i, 3), target->hash);
    if (r->w.status == BC_OK && (!found || (unique && PQntuples(rows) != 1)))
        (void)reject(r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_EDGE_MISSING");
    PQclear(rows);
}
static bool decimal_u64(const char *value, uint64_t *out) {
    *out = 0;
    if (!value || !*value)
        return false;
    for (; *value; value++) {
        unsigned char digit = (unsigned char)*value;
        if (digit < '0' || digit > '9' || *out > (UINT64_MAX - (uint64_t)(digit - '0')) / 10)
            return false;
        *out = *out * 10 + (uint64_t)(digit - '0');
    }
    return true;
}
static BcJson file_read(Replay *r, const BcArtifact *artifact) {
    BcJson out = {0};
    if (r->w.status == BC_OK &&
        (!artifact->byte_length || artifact->byte_length > BC_CALCULATION_PRIVATE_CANONICAL_BYTES ||
         r->bytes > r->limits.max_source_bytes ||
         artifact->byte_length > r->limits.max_source_bytes - r->bytes))
        (void)reject(r, BC_RESOURCE_LIMIT, "AVERAGE_V2_CAPTURE_BYTE_LIMIT");
    if (r->w.status == BC_OK)
        r->bytes += artifact->byte_length;
    BcArtifactStore files = *r->files;
    files.allocator = r->w.a;
    BcString bytes = {0};
    if (av2_step(&r->w))
        r->w.status =
            bc_artifact_read(&files, artifact, BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &bytes, r->w.error);
    if (r->w.status == BC_OK)
        r->w.status = bc_calculation_private_parse(r->w.a, bytes.data, bytes.len, &out, r->w.error);
    bc_string_free(&bytes);
    return out;
}
static BcJson artifact(Replay *r, yyjson_val *pin, const char *type) {
    BcJson out = {0};
    av2_schema(&r->w, "average_v2_rt", "SourceArtifact", pin);
    PGresult *rows = query(
        r,
        "SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4",
        4, (const char *[]){r->workspace, r->project, as(af(pin, "artifact_id")), as(af(pin, "sha256"))}, 0);
    BcArtifact metadata = {0};
    if (r->w.status == BC_OK &&
        (PQntuples(rows) != 1 || !decimal_u64(PQgetvalue(rows, 0, 0), &metadata.byte_length) ||
         metadata.byte_length != (uint64_t)av2_size(&r->w, af(pin, "byte_length")) ||
         strcmp(PQgetvalue(rows, 0, 1), as(af(pin, "media_type"))) ||
         strcmp(PQgetvalue(rows, 0, 2), as(af(pin, "redistribution")))))
        (void)reject(r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_ARTIFACT_METADATA");
    PQclear(rows);
    (void)snprintf(metadata.sha256, sizeof(metadata.sha256), "%s", as(af(pin, "sha256")));
    if (r->w.status == BC_OK)
        out = file_read(r, &metadata);
    yyjson_val *value = yyjson_doc_get_root(out.doc);
    if (r->w.status == BC_OK)
        av2_schema(&r->w, "average_v2_rt", type, value);
    if (r->w.status == BC_OK) {
        av2_check_seal(&r->w, value);
        scope(r, value);
    }
    return out;
}
static bool snapshot_pin(yyjson_val *pin, yyjson_val *snapshot, bool extended) {
    return ai(af(pin, "namespace"), extended ? "whole_life" : "base") &&
           ae(af(pin, "id"), af(snapshot, "id")) &&
           ae(af(pin, "input_hash"), af(af(snapshot, "input_bundle"), "input_hash")) &&
           ae(af(pin, "result_hash"), af(snapshot, "result_hash"));
}
static void index_semantics(Replay *r, yyjson_val *index, yyjson_val *snapshot, bool extended) {
    BcCanonicalProfile profile = extended ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE;
    yyjson_val *input = af(snapshot, "input_bundle");
    if (r->w.status == BC_OK)
        r->w.status = bc_schema_validate_ex(r->w.schemas, extended ? "whole_life" : "base",
                                            extended ? "ExtendedCalculationSnapshot" : "CalculationSnapshot",
                                            snapshot, BC_CALCULATION_PRIVATE_SCHEMA_STEPS, r->w.error);
    /* Frozen BASE snapshots carry workspace_id and bind their Project through
     * the exact input bundle; EXT additionally has a top-level project_id. */
    if (extended)
        scope(r, snapshot);
    else if (r->w.status == BC_OK && !ai(af(snapshot, "workspace_id"), r->workspace))
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_SCOPE");
    scope(r, input);
    char hash[65];
    digest(r, profile, input, "input", hash);
    if (r->w.status == BC_OK && !ai(af(input, "input_hash"), hash))
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_INPUT_HASH");
    digest(r, profile, snapshot, "result", hash);
    if (r->w.status == BC_OK &&
        (!ai(af(snapshot, "result_hash"), hash) || !ae(af(index, "id"), af(snapshot, "id")) ||
         !ae(af(index, "result_hash"), af(snapshot, "result_hash")) ||
         !ae(af(index, "input_hash"), af(input, "input_hash")) ||
         !ae(af(index, "job_id"), af(af(snapshot, "publication_guard"), "job_id")) ||
         !ap(af(index, "scenario_revision"), af(input, "scenario_revision")) ||
         !ae(af(index, "assessment_revision_ref"), af(snapshot, "assessment_revision_ref"))))
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_SNAPSHOT_BINDING");
    scope(r, index);
    PGresult *rows = query(
        r,
        "SELECT "
        "index_hash,input_hash,result_hash,job_id::text,artifact_sha256,artifact_length::text,namespace "
        "FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "snapshot_id=$3::uuid",
        3, (const char *[]){r->workspace, r->project, as(af(snapshot, "id"))}, 0);
    BcArtifact metadata = {0};
    if (r->w.status == BC_OK &&
        (PQntuples(rows) != 1 || strcmp(PQgetvalue(rows, 0, 0), as(af(index, "content_hash"))) ||
         strcmp(PQgetvalue(rows, 0, 1), as(af(index, "input_hash"))) ||
         strcmp(PQgetvalue(rows, 0, 2), as(af(index, "result_hash"))) ||
         strcmp(PQgetvalue(rows, 0, 3), as(af(index, "job_id"))) ||
         strcmp(PQgetvalue(rows, 0, 4), as(af(af(index, "artifact"), "sha256"))) ||
         !decimal_u64(PQgetvalue(rows, 0, 5), &metadata.byte_length) ||
         metadata.byte_length != (uint64_t)av2_size(&r->w, af(af(index, "artifact"), "byte_length")) ||
         strcmp(PQgetvalue(rows, 0, 6), extended ? "whole_life_inputs_0_3" : "base")))
        (void)reject(r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_SNAPSHOT_ROW");
    if (r->w.status == BC_OK)
        (void)snprintf(metadata.sha256, sizeof(metadata.sha256), "%s", PQgetvalue(rows, 0, 4));
    PQclear(rows);
    BcJson actual = {0};
    if (r->w.status == BC_OK)
        actual = file_read(r, &metadata);
    if (r->w.status == BC_OK)
        same(r, profile, snapshot, yyjson_doc_get_root(actual.doc));
    bc_json_free(&actual);
}
static int record_order(const void *left, const void *right) {
    const BcRecordRef *a = &((const ReplayRecord *)left)->ref, *b = &((const ReplayRecord *)right)->ref;
    int order = strcmp(a->namespace_name, b->namespace_name);
    if (!order)
        order = strcmp(a->kind, b->kind);
    if (!order)
        order = strcmp(a->id, b->id);
    if (!order)
        order = strcmp(a->hash_kind, b->hash_kind);
    return order;
}
static size_t records_unique(Replay *r, ReplayRecord *records, size_t count, bool reject_duplicates) {
    qsort(records, count, sizeof(*records), record_order);
    size_t used = 0;
    for (size_t i = 0; i < count && av2_step(&r->w); i++) {
        if (used && !record_order(&records[used - 1], &records[i])) {
            if (reject_duplicates || strcmp(records[used - 1].ref.hash, records[i].ref.hash))
                (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_RECORD_DUPLICATE");
        } else
            records[used++] = records[i];
    }
    return used;
}
static int artifact_order(const void *left, const void *right) {
    return strcmp(((const ReplayArtifact *)left)->id, ((const ReplayArtifact *)right)->id);
}
static void artifacts_equal(Replay *r, yyjson_val *actual, yyjson_val *expected) {
    size_t count = yyjson_arr_size(actual);
    if (r->w.status == BC_OK && (count != yyjson_arr_size(expected) || count > 160000))
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_SOURCE_SET");
    ReplayArtifact *a = allocate(r, count, sizeof(*a)), *b = allocate(r, count, sizeof(*b));
    for (size_t i = 0; i < count && av2_step(&r->w); i++) {
        a[i] = (ReplayArtifact){as(af(yyjson_arr_get(actual, i), "artifact_id")), yyjson_arr_get(actual, i)};
        b[i] =
            (ReplayArtifact){as(af(yyjson_arr_get(expected, i), "artifact_id")), yyjson_arr_get(expected, i)};
    }
    if (r->w.status == BC_OK) {
        qsort(a, count, sizeof(*a), artifact_order);
        qsort(b, count, sizeof(*b), artifact_order);
    }
    for (size_t i = 0; i < count && av2_step(&r->w); i++) {
        if (strcmp(a[i].id, b[i].id) ||
            (i && (!strcmp(a[i - 1].id, a[i].id) || !strcmp(b[i - 1].id, b[i].id))))
            (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_SOURCE_SET");
        else
            same(r, BC_CANONICAL_JSON, a[i].value, b[i].value);
    }
    bc_free(r->w.a, a);
    bc_free(r->w.a, b);
}
static void refs_equal(Replay *r, yyjson_val *actual, yyjson_val **expected, size_t count) {
    size_t n = yyjson_arr_size(actual);
    ReplayRecord *a = allocate(r, n, sizeof(*a)), *b = allocate(r, count, sizeof(*b));
    for (size_t i = 0; i < n && av2_step(&r->w); i++) {
        yyjson_val *pin = yyjson_arr_get(actual, i);
        a[i] = (ReplayRecord){{"base", "ref", as(af(pin, "id")), as(af(pin, "content_hash")), "record"}, pin};
    }
    for (size_t i = 0; i < count && av2_step(&r->w); i++)
        b[i] = (ReplayRecord){
            {"base", "ref", as(af(expected[i], "id")), as(af(expected[i], "content_hash")), "record"},
            expected[i]};
    if (r->w.status == BC_OK) {
        n = records_unique(r, a, n, true);
        count = records_unique(r, b, count, false);
    }
    if (r->w.status == BC_OK && n != count)
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_GROUP_SET");
    for (size_t i = 0; i < n && av2_step(&r->w); i++)
        if (record_order(&a[i], &b[i]) || strcmp(a[i].ref.hash, b[i].ref.hash))
            (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_GROUP_SET");
    bc_free(r->w.a, a);
    bc_free(r->w.a, b);
}
static void records_equal(Replay *r, yyjson_val *pins, ReplayRecord *expected, size_t count,
                          const BcRecordRef *capture) {
    size_t n = yyjson_arr_size(pins);
    ReplayRecord *actual = allocate(r, n, sizeof(*actual));
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    for (size_t i = 0; i < n && av2_step(&r->w); i++) {
        yyjson_val *pin = yyjson_arr_iter_next(&it);
        actual[i] = (ReplayRecord){{as(af(pin, "namespace")), as(af(pin, "kind")), as(af(pin, "id")),
                                    as(af(pin, "content_hash")), as(af(pin, "hash_kind"))},
                                   pin};
    }
    if (r->w.status == BC_OK) {
        n = records_unique(r, actual, n, true);
        count = records_unique(r, expected, count, false);
    }
    if (r->w.status == BC_OK && n != count)
        (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_RECORD_SET");
    for (size_t i = 0; i < n && av2_step(&r->w); i++)
        if (record_order(&actual[i], &expected[i]) || strcmp(actual[i].ref.hash, expected[i].ref.hash))
            (void)reject(r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_RECORD_SET");
    BcString raw = {0};
    if (r->w.status == BC_OK)
        r->w.status = bc_canonical_encode_ex(r->w.a, BC_CANONICAL_JSON, pins, "",
                                             BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &raw, r->w.error);
    PGresult *rows = query(
        r,
        /* Both directions remain exact typed set equality. The full source
         * set can contain 140k pins; correlated scans of a materialized edge
         * set have quadratic cost when the JSON cardinality estimate is 100.
         * EXCEPT uses bounded set operations and keeps the independent scoped
         * stored-record existence check. Duplicate pins were refused above. */
        "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($7::jsonb) AS w(namespace text,kind "
        "text,id uuid,content_hash text,hash_kind text)), edges AS MATERIALIZED(SELECT "
        "e.target_namespace AS namespace,e.target_kind AS kind,e.target_id AS id,e.target_hash AS content_hash "
        "FROM carbon.record_edges e WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid "
        "AND e.source_namespace=$3 AND e.source_kind=$4 AND e.source_id=$5::uuid AND e.source_hash=$6 AND "
        "e.relation='source'), missing AS ((SELECT namespace,kind,id,content_hash FROM wanted "
        "EXCEPT SELECT namespace,kind,id,content_hash FROM edges) UNION ALL "
        "(SELECT namespace,kind,id,content_hash FROM edges EXCEPT SELECT namespace,kind,id,content_hash FROM wanted) "
        "UNION ALL (SELECT namespace,kind,id,content_hash FROM wanted EXCEPT SELECT namespace,kind,id,content_hash "
        "FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid)) "
        "SELECT (NOT EXISTS(SELECT 1 FROM missing))::text",
        7,
        (const char *[]){r->workspace, r->project, capture->namespace_name, capture->kind, capture->id,
                         capture->hash, raw.data},
        0);
    if (r->w.status == BC_OK && (PQntuples(rows) != 1 || strcmp(PQgetvalue(rows, 0, 0), "true")))
        (void)reject(r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_SOURCE_EDGES");
    PQclear(rows);
    bc_string_free(&raw);
    bc_free(r->w.a, actual);
}

BcStatus bc_average_v2_capture_captured_validate_ex(PGconn *connection, BcAllocator *allocator,
                                                    BcSchemaRegistry *schemas, BcArtifactStore *files,
                                                    const char *workspace, const char *project,
                                                    yyjson_val *capture_index, yyjson_val *snapshot,
                                                    yyjson_val *index, const BcAverageV2StoreLimits *policy,
                                                    BcError *error) {
    if (!connection || PQstatus(connection) != CONNECTION_OK || !allocator || !schemas || !files ||
        !workspace || strlen(workspace) != 36 || !project || strlen(project) != 36 || !capture_index ||
        !snapshot || !index || PQtransactionStatus(connection) == PQTRANS_ACTIVE ||
        PQtransactionStatus(connection) == PQTRANS_INERROR)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_REPLAY_ARGUMENT", "",
                        "Actual captured owner connection and snapshot are required");
    Replay r = {.w = {.a = allocator, .schemas = schemas, .error = error},
                .connection = connection,
                .files = files,
                .workspace = workspace,
                .project = project,
                .limits = policy ? *policy : bc_average_v2_store_limits()};
    BcAverageV2StoreLimits limits = r.limits;
    limits.pure.cancelled = cancelled;
    limits.pure.cancellation_context = &r;
    limits.source.cancelled = cancelled;
    limits.source.cancellation_context = &r;
    r.w.limits = limits.pure;
    av2_begin(&r.w, error);
    av2_schema(&r.w, "average_v2_rt", "SnapshotCaptureIndex", capture_index);
    av2_check_seal(&r.w, capture_index);
    scope(&r, capture_index);
    bool extended = af(af(snapshot, "input_bundle"), "base_bundle") != NULL;
    BcRecordRef cap = {"base", BC_AVERAGE_V2_CAPTURE_KIND, as(af(capture_index, "id")),
                       as(af(capture_index, "content_hash")), "record"};
    BcRecordRef owner = {extended ? "whole_life" : "base",
                         extended ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex",
                         as(af(index, "id")), as(af(index, "content_hash")), "record"};
    BcJson stored_cap = record(&r, &cap), stored_owner = record(&r, &owner);
    if (r.w.status == BC_OK) {
        same(&r, BC_CANONICAL_BASE, capture_index, yyjson_doc_get_root(stored_cap.doc));
        same(&r, extended ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE, index,
             yyjson_doc_get_root(stored_owner.doc));
    }
    index_semantics(&r, index, snapshot, extended);
    if (r.w.status == BC_OK && !snapshot_pin(af(capture_index, "snapshot"), snapshot, extended))
        (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_SNAPSHOT_PIN");
    link(&r, &owner, "average_replacement_capture_v2", &cap, true);
    link(&r, &cap, "average_snapshot_v2", &owner, true);
    BcJson custody = artifact(&r, af(capture_index, "custody_document"), "CaptureCustodyDocument");
    yyjson_val *custody_value = yyjson_doc_get_root(custody.doc);
    if (r.w.status == BC_OK &&
        (!ai(af(custody_value, "content_hash"), as(af(capture_index, "custody_content_hash"))) ||
         !snapshot_pin(af(custody_value, "snapshot"), snapshot, extended)))
        (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_CUSTODY_PIN");
    yyjson_val *input = af(snapshot, "input_bundle"), *base = extended ? af(input, "base_bundle") : input;
    BcJson base_index = {0}, base_capture = {0};
    BcRecordRef inherited[2] = {{0}};
    size_t inherited_count = 0;
    if (extended && r.w.status == BC_OK) {
        yyjson_val *base_snapshot = af(input, "base_calculation_snapshot");
        PGresult *rows =
            query(&r,
                  "SELECT index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid "
                  "AND project_id=$2::uuid AND snapshot_id=$3::uuid AND namespace='base'",
                  3, (const char *[]){workspace, project, as(af(base_snapshot, "id"))}, 0);
        if (r.w.status == BC_OK && PQntuples(rows) != 1)
            (void)reject(&r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_BASE_INDEX_MISSING");
        if (r.w.status == BC_OK) {
            BcRecordRef ref = {"base", "CalculationSnapshotIndex", as(af(base_snapshot, "id")),
                               PQgetvalue(rows, 0, 0), "record"};
            base_index = record(&r, &ref);
        }
        PQclear(rows);
        yyjson_val *value = yyjson_doc_get_root(base_index.doc);
        inherited[inherited_count++] = (BcRecordRef){"base", "CalculationSnapshotIndex", as(af(value, "id")),
                                                     as(af(value, "content_hash")), "record"};
        index_semantics(&r, value, base_snapshot, false);
        rows =
            query(&r,
                  "SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid "
                  "AND project_id=$2::uuid AND source_namespace='base' AND "
                  "source_kind='CalculationSnapshotIndex' AND source_id=$3::uuid "
                  "AND source_hash=$4 AND relation='average_replacement_capture_v2' AND "
                  "target_namespace='base' AND target_kind=$5",
                  5,
                  (const char *[]){workspace, project, inherited[0].id, inherited[0].hash,
                                   BC_AVERAGE_V2_CAPTURE_KIND},
                  0);
        if (r.w.status == BC_OK && PQntuples(rows) != 1)
            (void)reject(&r, BC_STORAGE_FAILURE, "AVERAGE_V2_CAPTURE_BASE_CAPTURE_MISSING");
        if (r.w.status == BC_OK) {
            BcRecordRef ref = {"base", BC_AVERAGE_V2_CAPTURE_KIND, PQgetvalue(rows, 0, 0),
                               PQgetvalue(rows, 0, 1), "record"};
            base_capture = record(&r, &ref);
        }
        PQclear(rows);
        value = yyjson_doc_get_root(base_capture.doc);
        inherited[inherited_count++] = (BcRecordRef){"base", BC_AVERAGE_V2_CAPTURE_KIND, as(af(value, "id")),
                                                     as(af(value, "content_hash")), "record"};
        if (r.w.status == BC_OK && !snapshot_pin(af(value, "snapshot"), base_snapshot, false))
            (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_BASE_CAPTURE_PIN");
        link(&r, &inherited[0], "average_replacement_capture_v2", &inherited[1], true);
        link(&r, &inherited[1], "average_snapshot_v2", &inherited[0], true);
        link(&r, &cap, "inherited_base_snapshot_v2", &inherited[0], true);
        link(&r, &cap, "inherited_average_capture_v2", &inherited[1], true);
    }
    BcAverageV2ReadContext *context = NULL;
    if (r.w.status == BC_OK)
        r.w.status = bc_average_v2_store_bindings_captured_open(
            connection, allocator, schemas, files, workspace, project, af(custody_value, "binding_refs"),
            &limits, &context, error);
    size_t count = bc_average_v2_store_bindings_count(context);
    if (r.w.status == BC_OK && (!count || count > 10000))
        (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_BINDING_COUNT");
    BcAverageV2PeriodSource *period_sources = allocate(&r, count, sizeof(*period_sources));
    BcAverageV2ApplicationSource *application_sources = allocate(&r, count, sizeof(*application_sources));
    yyjson_val **plans = allocate(&r, count, sizeof(*plans)),
               **candidates = allocate(&r, count, sizeof(*candidates));
    for (size_t i = 0; i < count && av2_step(&r.w); i++) {
        BcAverageV2BindingView view = {0};
        r.w.status = bc_average_v2_store_binding_at(context, i, &view, error);
        const char *label = as(af(view.quantity, "source_path"));
        if (!*label || strlen(label) > 2000)
            label = as(af(view.source_product, "name"));
        period_sources[i] = (BcAverageV2PeriodSource){view.binding, view.source_anchor, view.rsl_witness,
                                                      view.candidate, label};
        application_sources[i] =
            (BcAverageV2ApplicationSource){view.binding, view.source_anchor, view.rsl_witness, view.candidate,
                                           af(view.source_facts, "project_revision")};
        plans[i] = view.source_plan_index;
        candidates[i] = view.candidate;
    }
    refs_equal(&r, af(custody_value, "source_plan_refs"), plans, count);
    refs_equal(&r, af(custody_value, "candidate_refs"), candidates, count);
    artifacts_equal(&r, af(custody_value, "source_artifacts"),
                    bc_average_v2_store_bindings_artifacts(context));
    size_t source_records = bc_average_v2_store_bindings_record_count(context);
    ReplayRecord *expected = NULL;
    if (source_records > 640000)
        (void)reject(&r, BC_RESOURCE_LIMIT, "AVERAGE_V2_CAPTURE_RECORD_LIMIT");
    else
        expected = allocate(&r, source_records + 3, sizeof(*expected));
    for (size_t i = 0; i < source_records && av2_step(&r.w); i++)
        r.w.status =
            bc_average_v2_store_bindings_record_at(context, i, &expected[i].ref, &expected[i].value, error);
    if (r.w.status == BC_OK) {
        expected[source_records++] = (ReplayRecord){owner, index};
        for (size_t i = 0; i < inherited_count; i++)
            expected[source_records++] = (ReplayRecord){inherited[i], NULL};
        records_equal(&r, af(custody_value, "record_pins"), expected, source_records, &cap);
    }
    yyjson_val *lifecycle = NULL;
    yyjson_arr_iter resources = yyjson_arr_iter_with(af(base, "resource_revisions"));
    yyjson_val *value;
    while (r.w.status == BC_OK && (value = yyjson_arr_iter_next(&resources)) && av2_step(&r.w))
        if (ai(af(value, "resource_type"), "lifecycle_plan") &&
            ap(af(af(period_sources[0].binding, "selection"), "lifecycle_resource_revision"), value)) {
            if (lifecycle)
                (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_RESOURCE_AMBIGUOUS");
            lifecycle = value;
        }
    BcAverageV2Application *application = NULL;
    if (r.w.status == BC_OK && !lifecycle)
        (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_RESOURCE_MISSING");
    if (r.w.status == BC_OK)
        r.w.status =
            bc_average_v2_application_create(allocator, schemas, af(base, "methodology_profile"), lifecycle,
                                             application_sources, count, &limits.pure, &application, error);
    size_t checks = 0;
    if (r.w.status == BC_OK)
        r.w.status = bc_average_v2_application_gate(application, allocator, schemas, base, &limits.pure,
                                                    &checks, error);
    BcJson rebuilt = {0};
    if (r.w.status == BC_OK)
        r.w.status = bc_average_v2_period_rows(allocator, schemas, snapshot, input, period_sources, count,
                                               &limits.pure, &rebuilt, error);
    size_t total = av2_size(&r.w, af(capture_index, "attribution_count"));
    yyjson_val *page_pins = af(capture_index, "pages");
    size_t page_count = yyjson_arr_size(page_pins);
    if (r.w.status == BC_OK &&
        (page_count != (total + 199) / 200 || yyjson_arr_size(yyjson_doc_get_root(rebuilt.doc)) != total))
        (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_ROW_COUNT");
    yyjson_mut_val *all_rows = aa(&r.w);
    size_t ordinal = 0;
    for (size_t i = 0; i < page_count && av2_step(&r.w); i++) {
        yyjson_val *pin = yyjson_arr_get(page_pins, i);
        size_t rows = total - ordinal < 200 ? total - ordinal : 200;
        if (av2_size(&r.w, af(pin, "page_index")) != i ||
            av2_size(&r.w, af(pin, "start_ordinal")) != ordinal ||
            av2_size(&r.w, af(pin, "row_count")) != rows)
            (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_PAGE_ORDINAL");
        BcJson page = artifact(&r, af(pin, "artifact"), "AttributionPage");
        value = yyjson_doc_get_root(page.doc);
        if (r.w.status == BC_OK && (!ai(af(value, "capture_id"), cap.id) ||
                                    !snapshot_pin(af(value, "snapshot"), snapshot, extended) ||
                                    !ai(af(value, "content_hash"), as(af(pin, "content_hash"))) ||
                                    av2_size(&r.w, af(value, "page_index")) != i ||
                                    av2_size(&r.w, af(value, "start_ordinal")) != ordinal ||
                                    yyjson_arr_size(af(value, "rows")) != rows))
            (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_PAGE_BINDING");
        for (size_t j = 0; j < rows && av2_step(&r.w); j++)
            av2_append(&r.w, all_rows, ac(&r.w, yyjson_arr_get(af(value, "rows"), j)));
        ordinal += rows;
        bc_json_free(&page);
    }
    yyjson_doc *joined = av2_imut(&r.w, all_rows);
    char rows_hash[65];
    digest(&r, BC_CANONICAL_JSON, yyjson_doc_get_root(joined), "", rows_hash);
    if (r.w.status == BC_OK && !ai(af(capture_index, "complete_attribution_hash"), rows_hash))
        (void)reject(&r, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURE_COMPLETE_HASH");
    if (r.w.status == BC_OK)
        same(&r, BC_CANONICAL_JSON, yyjson_doc_get_root(joined), yyjson_doc_get_root(rebuilt.doc));
    yyjson_doc_free(joined);
    bc_json_free(&rebuilt);
    bc_average_v2_application_free(application);
    bc_free(allocator, expected);
    bc_free(allocator, plans);
    bc_free(allocator, candidates);
    bc_free(allocator, period_sources);
    bc_free(allocator, application_sources);
    bc_average_v2_store_bindings_close(context);
    bc_json_free(&base_capture);
    bc_json_free(&base_index);
    bc_json_free(&custody);
    bc_json_free(&stored_owner);
    bc_json_free(&stored_cap);
    yyjson_mut_doc_free(r.w.doc);
    if (r.reference_limit)
        return bc_error(error, BC_RESOURCE_LIMIT, "AVERAGE_V2_REFERENCE_LIMIT", "average_replacements_v2",
                        "Cumulative captured source work exceeds its bound");
    return r.w.status;
}

BcStatus bc_average_v2_capture_captured_validate(PGconn *connection, BcAllocator *allocator,
                                                 BcSchemaRegistry *schemas, BcArtifactStore *files,
                                                 const char *workspace, const char *project,
                                                 yyjson_val *capture_index, yyjson_val *snapshot,
                                                 yyjson_val *index, BcError *error) {
    return bc_average_v2_capture_captured_validate_ex(connection, allocator, schemas, files, workspace,
                                                      project, capture_index, snapshot, index, NULL, error);
}
