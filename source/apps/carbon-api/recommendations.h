#ifndef BC_API_RECOMMENDATIONS_H
#define BC_API_RECOMMENDATIONS_H
#include "scenario_store.h"
typedef struct {
    BcRecommendationAcceptanceContext context;
    BcJson baseline, alternative, accepted_resource;
    yyjson_val *resource;
    char accepted_id[37];
} BcStoredRecommendation;
void bc_api_recommendation_free(BcStoredRecommendation *);
/* On PUT resolve cited immutable scenario sources without importing historical
 * review heads. On reads/replays (graph=NULL) recheck every snapshot source ACL. */
BcStatus bc_api_recommendation_resource_sources(BcStore *, BcSchemaRegistry *, const char *, yyjson_val *,
                                                BcDomainGraph *, BcError *);
BcStatus bc_api_recommendation_links(BcStore *, const char *, yyjson_val *, BcError *);
BcStatus bc_api_recommendation_load(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *,
                                    yyjson_val *, BcDomainGraph *, BcStoredRecommendation *, BcError *);
BcStatus bc_api_recommendation_publish(BcStore *, BcSchemaRegistry *, const char *, BcJson *, BcDomainGraph *,
                                       BcStoredRecommendation *, yyjson_val *, const BcRecordRef *, BcError *);
#endif
