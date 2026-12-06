#ifndef BC_SCENARIOS_H
#define BC_SCENARIOS_H
#include "bc/calculation.h"
typedef struct BcAverageV2Application BcAverageV2Application;

/* Borrowed immutable domain records, decoded with bc_json_parse. Definitions
 * are exact core schema names. Only pinned resource/dataset content enters a
 * bundle; auxiliary mapping/rule/conversion/review records are resolved here. */
typedef struct {
    const char *definition;
    yyjson_val *value;
} BcScenarioRecord;
typedef struct {
    yyjson_val *project_revision;
    yyjson_val *methodology_profile;
    yyjson_val *scenario_revision;
    const BcScenarioRecord *records;
    size_t record_count;
    /* Array of {artifact_id,content_hash,media_type,redistribution}; bytes are
     * already independently SHA-verified by the caller's artifact store. */
    yyjson_val *source_artifacts;
    /* Null for non-IFC quantity publications. Never invent an IFC revision. */
    yyjson_val *active_model_revision;
    /* Closed server-owned anchor facts extracted from byte/ACL-verified frozen
     * snapshots. Never accepted from HTTP or inserted into a frozen BASE union. */
    yyjson_val *physical_source_facts;
    /* Server-verified immutable private bindings attached to exact lifecycle
     * resource revisions in this source graph. The factory selects only its
     * resolved plan/resource pair; there is no latest-binding fallback. */
    yyjson_val *maintenance_bindings;
    /* Server-verified period-average source bindings. Their installed-flow
     * anchor is provenance; they never describe a physical replacement date. */
    yyjson_val *average_bindings;
    /* Request-local normalized native V2 source. Its verified reader/application
     * owner outlives the source factory; no full factual context is copied per MU. */
    const BcAverageV2Application *average_v2_application;
} BcScenarioSources;
typedef struct {
    const char *bundle_id;
    const char *created_at;
    const char *created_by;
    const char *engine_version;
} BcScenarioMetadata;
typedef struct {
    size_t max_records;
    size_t max_events;
    size_t max_reference_checks;
    bool (*cancelled)(void *context);
    void *cancellation_context;
} BcScenarioLimits;
BcScenarioLimits bc_scenario_limits(void);

/* Sorted unique direct immutable dependency hashes for the exact subject.
 * The result is a JSON array, owned by allocator. The recipe is shared by the
 * review endpoint and assembler: base_review_exact_record_v1. Subject digest
 * is canonical BASE record digest; dependency_hashes must equal this array.
 * Supported subjects: Evidence, QuantityObservation, ImpactObservation,
 * MappingDecision, MethodologyProfileRevision. Record resolution is exact;
 * missing/ambiguous dependencies fail, with no partial output. */
BcStatus bc_scenario_review_dependencies(BcAllocator *allocator, BcSchemaRegistry *registry,
                                         const BcScenarioRecord *records, size_t record_count,
                                         yyjson_val *source_artifacts, const char *definition,
                                         yyjson_val *subject, BcJson *dependencies, BcError *error);
/* A request-local prepared index for many exact review subjects. All records,
 * artifacts and the registry are borrowed immutable data and must stay alive
 * unchanged until free. Work/cancellation budget is cumulative across calls. */
typedef struct BcScenarioReviewContext BcScenarioReviewContext;
BcStatus bc_scenario_review_context_create(BcAllocator *, BcSchemaRegistry *, const BcScenarioRecord *,
                                           size_t, yyjson_val *source_artifacts, const BcScenarioLimits *,
                                           BcScenarioReviewContext **, BcError *);
BcStatus bc_scenario_review_context_dependencies(BcScenarioReviewContext *, const char *definition,
                                                 yyjson_val *subject, BcJson *dependencies, BcError *);
void bc_scenario_review_context_free(BcScenarioReviewContext *);

/* Derive actual physical flows and factor selections from pinned source
 * records. No precomputed PhysicalFlow or FactorSelection input is accepted.
 * Unsupported causal expansion returns CAPABILITY_UNAVAILABLE, never a zero.
 * Caller owns the returned CalculationInputBundle (bc_json_free). */
BcStatus bc_scenario_build_base(BcAllocator *allocator, BcSchemaRegistry *registry,
                                const BcScenarioSources *sources, const BcScenarioMetadata *metadata,
                                const BcScenarioLimits *limits, BcJson *bundle, BcError *error);
typedef struct {
    size_t source_records, selected_records, reference_checks, physical_flows;
    const char *stage;
} BcScenarioDiagnostics;
BcStatus bc_scenario_build_base_ex(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                   const BcScenarioMetadata *, const BcScenarioLimits *,
                                   BcScenarioDiagnostics *, BcJson *, BcError *);
/* Prospective source-set adjudication only affects explicit factor selection.
 * Original product/factor pools and the frozen numeric contract stay intact. */
BcStatus bc_scenario_build_base_with_epd_sources(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                                const BcScenarioMetadata *, const BcScenarioLimits *,
                                                yyjson_val *epd_source_sets, BcScenarioDiagnostics *,
                                                BcJson *, BcError *);
/* Exact selected primitive source closure, including typed changes and ancestry.
 * This descriptor does not derive flows or approve a missing mapping. */
BcStatus bc_scenario_describe_base(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                   const BcScenarioMetadata *, const BcScenarioLimits *, BcJson *, BcError *);

/* Expand automatic_rsl and explicit LifecycleEventExtension records from exact
 * equipment records and decimal reference period. Output is an internal
 * PhysicalSource ledger with numeric-time/phase/instance/event ordering. It
 * does not relabel an incomplete lifecycle calculation as whole_life. */
BcStatus bc_scenario_expand_events(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *equipment,
                                   yyjson_val *events, BcStringView reference_period_years,
                                   const BcScenarioLimits *limits, BcJson *physical_sources, BcError *error);

/* Freeze EXT 0.3 from exact base snapshot, scenario/policy/resources, selected
 * CalculationPlan and support records. Inputs are borrowed. The resources and
 * plan are immutable selections, never current-head lookups. */
BcStatus bc_scenario_build_whole_life(BcAllocator *allocator, BcSchemaRegistry *registry,
                                      yyjson_val *base_snapshot, yyjson_val *scenario, yyjson_val *policy,
                                      yyjson_val *resources, yyjson_val *plan,
                                      yyjson_val *base_support_records, const BcScenarioMetadata *metadata,
                                      const BcScenarioLimits *limits, BcJson *bundle, BcError *error);
/* Explicit request purpose. Draft validation preserves schema-valid unresolved
 * selected inputs while still checking all scopes, exact pins, seals, units and
 * resolvable typed dependencies. It never produces a calculable numeric bundle.
 * The original entry point above remains calculation_input-only. */
BcStatus bc_scenario_build_whole_life_purpose(BcAllocator *, BcSchemaRegistry *, yyjson_val *base_snapshot,
                                              yyjson_val *scenario, yyjson_val *policy, yyjson_val *resources,
                                              yyjson_val *plan, yyjson_val *base_support_records,
                                              const char *purpose, const BcScenarioMetadata *,
                                              const BcScenarioLimits *, BcJson *bundle, BcError *);
#endif
