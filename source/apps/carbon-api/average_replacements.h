#ifndef BC_API_AVERAGE_REPLACEMENTS_H
#define BC_API_AVERAGE_REPLACEMENTS_H
#include "api.h"

/* Preparation borrows the exact current Project source graph and requires an
 * ordinary reviewed source Mapping. Its input has no Scenario or numeric
 * snapshot dependency, and it does not publish a calculation. */
BcStatus bc_api_average_replacement_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                            const BcApiRequest *, const char *project_id, yyjson_val *body,
                                            BcApiResponse *, BcError *);
BcStatus bc_api_average_replacement_proposal_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                                 const BcApiRequest *, const char *proposal_id,
                                                 BcApiResponse *, BcError *);
BcStatus bc_api_average_replacement_bind(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                         const BcApiRequest *, const char *project_id, yyjson_val *body,
                                         BcApiResponse *, BcError *);
BcStatus bc_api_average_replacement_binding_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                                const BcApiRequest *, const char *binding_id, BcApiResponse *,
                                                BcError *);
BcStatus bc_api_average_replacement_attributions_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                                     const BcApiRequest *, const char *snapshot_id,
                                                     BcApiResponse *, BcError *);
#endif
