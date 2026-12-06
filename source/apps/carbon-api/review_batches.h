#ifndef BC_API_REVIEW_BATCHES_H
#define BC_API_REVIEW_BATCHES_H
#include "api.h"

/* One actual authorized transaction; no implicit approval, numeric promotion,
 * fabricated scenario or latest subject substitution. Every batch is <=200
 * explicit homogeneous ordinary BASE ReviewRequests. */
BcStatus bc_api_review_batch_create(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                    const char *project_id, yyjson_val *body, BcApiResponse *, BcError *);
BcStatus bc_api_review_batch_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                 const char *batch_id, BcApiResponse *, BcError *);

#endif
