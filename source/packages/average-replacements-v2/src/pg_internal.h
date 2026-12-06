#ifndef BC_AVERAGE_V2_PG_INTERNAL_H
#define BC_AVERAGE_V2_PG_INTERNAL_H
#include "bc/average_v2_store.h"
#include "internal.h"
#include <errno.h>
#include <unistd.h>

typedef struct {
    char slot[128], slot_id[37], kind[101], id[37], hash[65];
} V2HeadPin;
typedef struct {
    BcStore *store;
    PGconn *connection;
    BcAllocator *allocator;
    const char *workspace, *issuer, *subject;
    bool captured;
    BcSchemaRegistry *schemas;
    BcArtifactStore *files;
    const char *project;
    BcAverageV2StoreLimits limits;
    BcError *error;
    uint64_t source_bytes;
    uint64_t record_bytes;
    size_t checks;
    const BcScenarioSources *current_sources;
    BcJson current_selection;
    BcScenarioSourcePlanV2 *current_native;
    BcScenarioReviewContext *review_context;
    BcAverageV2AdoptionIndex *adoption;
    BcAverageV2Record *adoption_records;
    BcJson *normalized_records;
    BcScenarioRecord *normalized_sources;
    size_t normalized_count;
    Av2Entry *current_records;
    size_t current_record_count;
    /* Only an actual current Reader records these successful locked checks.
     * The journal never outlives its authorized transaction. */
    V2HeadPin *head_pins;
    size_t head_count, head_capacity;
    bool remember_heads;
} V2Pg;
typedef struct {
    BcJson index, facts;
    BcAverageV2Context *pure;
    BcScenarioSourcePlanV2 *native;
} V2Plan;
typedef struct {
    BcJson candidate, anchor, witness, model;
    V2Plan plan;
    bool plan_borrowed;
} V2Candidate;

BcStatus v2pg_fail(V2Pg *, BcStatus, const char *);
BcStatus v2pg_step(V2Pg *);
BcStatus v2pg_record_bytes(V2Pg *, size_t);
void v2pg_done(V2Pg *);
BcStatus v2pg_uuid(V2Pg *, const char *kind, const char *parent, yyjson_val *subject, char[37]);
BcStatus v2pg_start(V2Pg *, BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *,
                    const BcAverageV2StoreLimits *, BcRole, BcError *);
BcStatus v2pg_query(V2Pg *, const char *, int, const char *const *, PGresult **);
const char *v2pg_definition(const char *);
BcStatus v2pg_get(V2Pg *, const BcRecordRef *, BcJson *);
BcStatus v2pg_put(V2Pg *, const char *, yyjson_val *);
BcStatus v2pg_link(V2Pg *, const char *, yyjson_val *, const char *, const char *, yyjson_val *);
BcStatus v2pg_artifact(V2Pg *, yyjson_val *, bool verify_bytes);
BcStatus v2pg_artifacts(V2Pg *, yyjson_val *);
BcStatus v2pg_artifact_publish(V2Pg *, yyjson_val *metadata, const char *project_revision_id);
BcStatus v2pg_source_artifact(V2Pg *, yyjson_val *source_pin_or_evidence, BcJson *exact_metadata);
BcStatus v2pg_source_selection(V2Pg *, const BcScenarioSources *, BcJson *);
BcStatus v2pg_facts_records(V2Pg *, yyjson_val *);
BcStatus v2pg_facts_links(V2Pg *, yyjson_val *source_plan_index, yyjson_val *facts);
BcStatus v2pg_facts_edges(V2Pg *, yyjson_val *source_plan_index, yyjson_val *facts);
BcStatus v2pg_proven_legacy(V2Pg *, const BcRecordRef *snapshot_index, yyjson_val *sealed_index,
                            bool *legacy);
BcStatus v2pg_plan_open(V2Pg *, const BcRecordRef *, V2Plan *);
void v2pg_plan_free(V2Plan *);
BcStatus v2pg_candidate_open(V2Pg *, const BcRecordRef *, V2Candidate *);
BcStatus v2pg_candidate_open_shared(V2Pg *, const BcRecordRef *, V2Plan *, V2Candidate *);
void v2pg_candidate_free(V2Candidate *);
BcStatus v2pg_current(V2Pg *, const BcScenarioSources *, yyjson_val *request, V2Plan *,
                      yyjson_val *material_ref, yyjson_val *factor_ref, yyjson_val *quantity_ref);
BcStatus v2pg_adoption(V2Pg *, const BcScenarioRecord *, size_t, yyjson_val *source_artifacts);
BcStatus v2pg_approval(V2Pg *, const char *definition, yyjson_val *subject, const char *scope,
                       const char *subject_type, bool current, yyjson_val **review);
BcStatus v2pg_native_anchor(V2Pg *, V2Plan *, yyjson_val *anchor);
BcStatus v2pg_witness_current(V2Pg *, yyjson_val *witness);
BcStatus v2pg_head(V2Pg *, const char *slot_kind, const char *slot_id, const char *kind, yyjson_val *pin);
BcStatus v2pg_binding_validate(V2Pg *, yyjson_val *, V2Candidate *, bool require_current);
BcStatus v2pg_binding_owner(V2Pg *, yyjson_val *binding, bool reserve);
BcStatus v2pg_binding_dependencies(V2Pg *, yyjson_val *binding, yyjson_val *subject);
BcStatus v2pg_adopted(V2Pg *, const char *kind, yyjson_val *pin, yyjson_val **out);

static inline BcRecordRef v2pg_ref(const char *kind, yyjson_val *value) {
    return (BcRecordRef){"base", kind, as(af(value, "id")), as(af(value, "content_hash")), "record"};
}
static inline BcRecordRef v2pg_pin_ref(const char *kind, yyjson_val *pin) {
    return (BcRecordRef){"base", kind, as(af(pin, "id")), as(af(pin, "content_hash")), "record"};
}
static inline Av2 v2pg_work(V2Pg *p) {
    return (Av2){.a = p->allocator, .schemas = p->schemas, .limits = p->limits.pure, .error = p->error};
}
#endif
