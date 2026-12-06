#ifndef BC_API_TRANSPORT_ALLOCATIONS_H
#define BC_API_TRANSPORT_ALLOCATIONS_H
#include "api.h"
BcStatus bc_api_transport_allocations(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
    const BcApiRequest *, const char *snapshot_id, const char *stable_line_key,
    BcApiResponse *, BcError *);
#endif
