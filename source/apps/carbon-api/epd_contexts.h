#ifndef BC_API_EPD_CONTEXTS_H
#define BC_API_EPD_CONTEXTS_H
#include "api.h"
#include "bc/epd_context.h"
/* GET/POST project collection, GET detail, POST independent context review. */
BcStatus bc_api_epd_contexts(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                             const char *project_id, yyjson_val *body, BcApiResponse *, BcError *);
BcStatus bc_api_epd_context(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                            const char *context_id, BcApiResponse *, BcError *);
BcStatus bc_api_epd_context_review(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                   const char *context_id, yyjson_val *body, BcApiResponse *, BcError *);
#endif
