#ifndef BC_MAPPING_H
#define BC_MAPPING_H
#include "bc/scenarios.h"

/* Publication identities are caller-supplied data IDs. No clock, database,
 * filesystem, network, random state or AI is accessed by this pure engine. */
typedef BcStatus (*BcMappingRecordId)(void *, const char *kind, const char *material_id,
                                     const char *rule_id, char out[37], BcError *);
typedef struct {
    const char *preview_id, *created_at, *created_by, *expires_at, *checked_at;
    BcMappingRecordId record_id;
    void *record_id_context;
    /* Private current source-set facts; never serialized into a frozen DTO. */
    yyjson_val *epd_source_sets;
} BcMappingMetadata;
typedef struct {
    size_t max_records, max_decisions, max_reference_checks;
    bool (*cancelled)(void *);
    void *cancellation_context;
} BcMappingLimits;
typedef struct {
    BcJson preview; /* Actual frozen MappingPreview; accepted decisions use new identities. */
    BcJson reviews; /* Internal array of actual frozen ReviewDecision records. */
    BcJson rules; /* Internal generated exact per-material MappingRule records. */
} BcMappingPublication;
BcMappingLimits bc_mapping_limits(void);
void bc_mapping_publication_free(BcMappingPublication *);
BcStatus bc_mapping_preview(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                            yyjson_val *request, const BcMappingMetadata *, const BcMappingLimits *,
                            BcJson *preview, BcError *);
/* Same frozen preview, plus generated candidate rules for atomic publication. */
BcStatus bc_mapping_preview_publication(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                        yyjson_val *, const BcMappingMetadata *, const BcMappingLimits *,
                                        BcMappingPublication *, BcError *);
/* Private transport preparation. Runs the same native preview recipe and returns
 * exact typed source rows plus quantity/factor membership witnesses. This is
 * source custody, never a mapping approval. Original catalogue containers and
 * the full selected Scenario remain immutable caller-owned sources. */
BcStatus bc_mapping_source_closure(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                   yyjson_val *request, yyjson_val *original_preview,
                                   const BcMappingMetadata *, const BcMappingLimits *,
                                   BcJson *closure, BcError *);
/* Re-evaluates exact current sources and the original request before accepting
 * explicitly selected compatible decisions. Caller must separately enforce fresh
 * Editor+Reviewer membership, source ACL/bytes, job fence and atomic publication. */
BcStatus bc_mapping_commit(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                           yyjson_val *original_request, yyjson_val *preview, yyjson_val *command,
                           const BcMappingMetadata *, const BcMappingLimits *,
                           BcMappingPublication *, BcError *);
#endif
