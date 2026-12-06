#ifndef BC_AVERAGE_REPLACEMENTS_V2_H
#define BC_AVERAGE_REPLACEMENTS_V2_H
#include "bc/calculation.h"

#define BC_AVERAGE_V2_ENGINE "building-carbon-average-replacements/2.0.0"
#define BC_AVERAGE_V2_SOURCE_ENGINE "building-carbon-source-plan/2.0.0"
#define BC_AVERAGE_V2_COUNT "engineering_average_replacement_count"
#define BC_AVERAGE_V2_SCHEDULE "period_aggregate_no_physical_replacement_schedule"

typedef struct {
    size_t max_records, max_materials, max_reference_checks, max_decimal_operations;
    bool (*cancelled)(void *);
    void *cancellation_context;
} BcAverageV2Limits;
typedef struct {
    const char *id, *created_at, *created_by;
} BcAverageV2Metadata;
typedef struct {
    const char *model_id, *candidate_id, *artifact_id, *evidence_id;
    const char *declaration_revision_id, *product_revision_id, *factor_observation_id;
    const char *created_at, *created_by, *guard_binary_sha256;
} BcAverageV2CandidateMetadata;
typedef struct BcAverageV2Context BcAverageV2Context;
typedef struct {
    const char *definition;
    yyjson_val *value;
} BcAverageV2Record;
typedef struct BcAverageV2AdoptionIndex BcAverageV2AdoptionIndex;
typedef struct {
    /* Use the shared prepared bc_scenario_review_context_dependencies recipe;
     * no second dependency-closure convention is implemented by this module. */
    BcStatus (*dependencies)(void *, const char *, yyjson_val *, BcJson *, BcError *);
    void *context;
} BcAverageV2ReviewClosure;

BcAverageV2Limits bc_average_v2_limits(void);
/* Exact typed immutable facts are borrowed until close. The source artifact is
 * an independently byte-verified caller pin. This proves structure and numeric
 * derivation, never current DB membership, role, ACL or source-file custody.
 * All record and work limits are finite and cumulative across the context. */
BcStatus bc_average_v2_source_index(BcAllocator *, BcSchemaRegistry *, yyjson_val *facts,
                                    yyjson_val *facts_artifact, const BcAverageV2Metadata *,
                                    const BcAverageV2Limits *, BcJson *index, BcError *);
BcStatus bc_average_v2_open(BcAllocator *, BcSchemaRegistry *, yyjson_val *facts,
                            yyjson_val *source_plan_index, const BcAverageV2Limits *, BcAverageV2Context **,
                            BcError *);
void bc_average_v2_close(BcAverageV2Context *);
size_t bc_average_v2_reference_checks(const BcAverageV2Context *);
/* Point lookups always check the requested content hash. Borrowed result. */
BcStatus bc_average_v2_resolve(BcAverageV2Context *, const char *definition, yyjson_val *revision,
                               yyjson_val **record, BcError *);
/* Native ordinal/hash witness against the complete exact lifecycle plan.
 * Missing, duplicate, conditional or nonpositive service lives fail closed. */
BcStatus bc_average_v2_rsl_witness(BcAverageV2Context *, yyjson_val *material_revision,
                                   const BcAverageV2Metadata *, BcJson *, BcError *);
BcStatus bc_average_v2_validate_rsl_witness(BcAverageV2Context *, yyjson_val *, BcError *);
/* The scalar model key excludes material identity, installed Q and client
 * multipliers. A different material independently proves the same key using
 * its actual full-plan witness and genuine native source anchor. */
BcStatus bc_average_v2_formula_key(BcAverageV2Context *, yyjson_val *source_anchor, yyjson_val *rsl_witness,
                                   const char *report_set_id, BcJson *, BcError *);
BcStatus bc_average_v2_prepare(BcAverageV2Context *, yyjson_val *source_anchor, yyjson_val *rsl_witness,
                               const char *report_set_id, const BcAverageV2CandidateMetadata *,
                               BcJson *candidate, BcString *model_source_json, BcError *);
BcStatus bc_average_v2_validate_candidate(BcAverageV2Context *, yyjson_val *candidate,
                                          yyjson_val *representative_anchor,
                                          yyjson_val *representative_witness, BcError *);
/* One prepared adopted-record index can serve an entire binding batch. Prepare
 * or validate each shared Candidate once in the source context before its
 * bindings are checked; this is a request-local native derivation cache only.
 * It is
 * borrowed immutable data, not an authorization cache or acceptance decision. */
BcStatus bc_average_v2_adoption_index(BcAllocator *, BcSchemaRegistry *, const BcAverageV2Record *, size_t,
                                      const BcAverageV2ReviewClosure *, const BcAverageV2Limits *,
                                      BcAverageV2AdoptionIndex **, BcError *);
void bc_average_v2_adoption_index_free(BcAverageV2AdoptionIndex *);
BcStatus bc_average_v2_validate_binding(BcAverageV2Context *, BcAverageV2AdoptionIndex *, yyjson_val *binding,
                                        yyjson_val *source_anchor, yyjson_val *rsl_witness,
                                        yyjson_val *candidate, BcError *);
#endif
