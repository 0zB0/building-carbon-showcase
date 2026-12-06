#ifndef BC_API_MAPPING_CONTEXT_H
#define BC_API_MAPPING_CONTEXT_H
#include "bc/mapping.h"
/* Project only the ImpactObservation membership selected by the exact immutable
 * Scenario resource/dataset pins. The caller retains the complete validated
 * source graph, ACL/FS checks and fingerprint; review status is not a selector.
 * Other record kinds retain their original order and contents. */
BcStatus bc_api_mapping_selected_records(BcAllocator *, const BcScenarioSources *,
    const BcMappingLimits *, BcScenarioRecord **, size_t *, size_t *, BcError *);
/* For a new intent, target Product factor membership comes from the exact
 * current Project source pins. Other factor membership remains Scenario-bound.
 * The API owns current-head/CAS checks and seals context into private job bytes. */
BcStatus bc_api_mapping_intent_records(BcAllocator *, const BcScenarioSources *,
    yyjson_val *request, yyjson_val *context, const BcMappingLimits *,
    BcScenarioRecord **, size_t *, size_t *, BcError *);
#endif
