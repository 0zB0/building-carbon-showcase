#ifndef BC_WATER_CYCLE_H
#define BC_WATER_CYCLE_H
#include "bc/calculation.h"
#include <stdatomic.h>

#define BC_WATER_CYCLE_MEDIA "application/vnd.building-carbon.water-cycle+json;version=0.1.0"
#define BC_WATER_CYCLE_TOOL "carbon.water-cycle-source"
#define BC_WATER_CYCLE_LOCATOR "water-cycle-document-root-v1"
#define BC_WATER_CYCLE_STRATEGY "water_cycle_external_owners_v1"
#define BC_WATER_CYCLE_SOURCE_BYTES (256u * 1024u)
#define BC_WATER_CYCLE_TOTAL_SOURCE_BYTES (4u * 1024u * 1024u)
#define BC_WATER_CYCLE_MODELS 16u
#define BC_WATER_CYCLE_NODES 512u
#define BC_WATER_CYCLE_TRANSFERS 2048u
#define BC_WATER_CYCLE_PORTS 512u

typedef BcStatus (*BcWaterCycleStep)(void *, BcError *);
typedef struct {
    const char *artifact_id, *sha256, *media_type, *redistribution;
    uint64_t byte_length;
} BcWaterCycleSourcePin;
typedef struct {
    size_t max_operations;
    atomic_bool *stop;
    BcWaterCycleStep step;
    void *step_context;
} BcWaterCycleLimits;
typedef struct {
    const char *id, *workspace_id, *project_id, *created_at, *created_by;
    yyjson_val *project_revision, *profile, *policy, *building_description, *factors, *support_evidence;
    BcWaterCycleSourcePin source;
} BcWaterCycleContext;

BcWaterCycleLimits bc_water_cycle_limits(void);
bool bc_water_cycle_is_model(yyjson_val *);
/* Original UTF-8 bytes are retained verbatim in root Evidence. Preparation
 * builds candidates, not accepted records or reviews. Empty output on failure. */
BcStatus bc_water_cycle_prepare(BcAllocator *, BcSchemaRegistry *, BcStringView,
    const BcWaterCycleContext *, const BcWaterCycleLimits *, BcJson *, BcError *);
/* Pure rebuild and seals for the immutable private preparation. No current
 * grant/head authorization is implied by this captured-content validation. */
BcStatus bc_water_cycle_prepared_validate(BcAllocator *, BcSchemaRegistry *, yyjson_val *,
    const BcWaterCycleLimits *, BcError *);
/* Opt-in only. An original profile without the new rule is a zero-output no-op.
 * Under the rule all selected water owners require exact typed graph,
 * context-bound root Evidence and captured ordinary Evidence approvals.
 * Runtime additionally checks the separate private-model/InputAcceptanceReview
 * authority, current source inputs and original source bytes.
 * The returned owned AttributionView array never contributes another GWP line. */
BcStatus bc_water_cycle_validate_bundle(BcAllocator *, BcSchemaRegistry *, yyjson_val *,
    const BcWaterCycleLimits *, BcJson *, BcError *);
#endif
