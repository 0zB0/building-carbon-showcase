#ifndef BC_WHOLE_LIFE_JOBS_H
#define BC_WHOLE_LIFE_JOBS_H
#include "bc/calculation_jobs.h"
/* Frozen whole-life inputs are private immutable FS documents; the caller
 * passes bytes read from their exact stored descriptor, never client JSON. */
BcStatus bc_whole_life_jobs_enqueue(BcStore *, BcSchemaRegistry *, const BcJobsConfig *,
                                    const char *project_id, const char *idempotency_key, yyjson_val *request,
                                    yyjson_val *frozen_bundle, const BcCalculationJobMetadata *,
                                    BcJson *full_job, BcError *);
BcStatus bc_whole_life_calculation_worker_once(const BcWorkerConfig *, bool *, BcError *);
#endif
