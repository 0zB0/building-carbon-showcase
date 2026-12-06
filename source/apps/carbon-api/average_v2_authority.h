#ifndef BC_API_AVERAGE_V2_AUTHORITY_H
#define BC_API_AVERAGE_V2_AUTHORITY_H
#include "bc/average_v2_store.h"
#include "scenario_store.h"

/* Handler owns the request deadline, heavy guard, current Project CAS and
 * idempotency envelope. This adapter calls the existing active graph/source
 * recipes once. It never creates a Scenario or source approval. Borrowed
 * current_project must outlive this context. */
typedef struct {
    BcDomainGraph graph;
    BcStoredScenarioSources sources;
} BcApiAverageV2Authority;
BcStatus bc_api_average_v2_authority_load(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const char *project_id, yyjson_val *current_project,
                                          BcApiAverageV2Authority *, BcError *);
void bc_api_average_v2_authority_free(BcApiAverageV2Authority *);
/* Publish only any proposed/library materialization through the existing
 * graph recipe. The owner store links every exact captured factual source in
 * bounded batches, including already-persisted rows. The numerical graph stops
 * at the private SourcePlanIndex. Same transaction as store_plan_prepare. */
BcStatus bc_api_average_v2_authority_publish(BcApiAverageV2Authority *, yyjson_val *source_plan_summary,
                                             BcError *);
#endif
