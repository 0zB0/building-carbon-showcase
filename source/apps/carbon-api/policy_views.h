#ifndef BC_API_POLICY_VIEWS_H
#define BC_API_POLICY_VIEWS_H
#include "api.h"
/* Bounded exact historical policy dependencies, never current resource slots. */
BcStatus bc_api_policy_bindings(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *policy_id,
                                const char *kind, BcApiResponse *, BcError *);
#endif
