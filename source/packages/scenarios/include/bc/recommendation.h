#ifndef BC_RECOMMENDATION_H
#define BC_RECOMMENDATION_H
#include "bc/scenarios.h"

/* All values are borrowed exact immutable server records. A caller resolves the
 * recommendation from its current resource head, verifies both persisted
 * snapshot artifacts and their current source grants, and owns publication. */
typedef struct {
    yyjson_val *revision, *baseline_snapshot, *alternative_snapshot;
    const char *accepted_revision_id;
} BcRecommendationAcceptanceContext;

/* Native scenario preview/commit has already assembled evaluated_bundle from
 * the exact proposed sources with current source approvals. This gate replays
 * both stored snapshots, compares the actual alternative inputs and comparison,
 * and returns an immutable accepted recommendation. It performs no I/O, role
 * mutation or transaction commit. Failure returns no partial document. */
BcStatus bc_recommendation_accept(BcAllocator *, BcSchemaRegistry *,
                                  const BcRecommendationAcceptanceContext *, yyjson_val *create_request,
                                  yyjson_val *scenario_revision, yyjson_val *evaluated_bundle,
                                  const char *created_at, const char *created_by,
                                  const BcScenarioLimits *, BcJson *, BcError *);
#endif
