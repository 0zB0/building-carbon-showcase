#ifndef BC_API_CALCULATIONS_H
#define BC_API_CALCULATIONS_H
#include "api.h"
#include "bc/calculation_jobs.h"
BcStatus bc_api_calculation_enqueue(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
    const BcApiRequest *, const char *scenario_id, yyjson_val *body, BcApiResponse *, BcError *);
BcStatus bc_api_calculation_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
    const BcApiRequest *, const char *snapshot_id, bool lines, BcApiResponse *, BcError *);
BcStatus bc_api_calculation_worker_once(const BcWorkerConfig *, bool *, BcError *);
#endif
