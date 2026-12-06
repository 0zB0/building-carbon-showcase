#ifndef BC_API_HISTORY_H
#define BC_API_HISTORY_H
#include "api.h"
/* Caller owns a current authorized Reader transaction. kind is exactly jobs,
 * imports, calculations or reports. This metadata facade never opens source or
 * calculation JSON artifacts. Cached views grant no access; ACL is rechecked on
 * every page before ordinal pagination. */
BcStatus bc_api_history(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *project_id,
                        const char *kind, BcApiResponse *, BcError *);
#endif
