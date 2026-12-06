#ifndef BC_API_WORKBENCH_H
#define BC_API_WORKBENCH_H
#include "internal.h"
/* Additive preparatory state. It never creates reviews or calculation inputs. */
BcStatus bc_api_workbench(const BcApiConfig *, BcStore *, const BcApiRequest *,
                           const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_workbench_jobs(const BcApiConfig *, BcStore *, const BcApiRequest *,
                                const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_workbench_worker_once(const BcWorkerConfig *, bool *, BcError *);
#endif
