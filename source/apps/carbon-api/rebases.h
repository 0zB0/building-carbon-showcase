#ifndef BC_API_REBASES_H
#define BC_API_REBASES_H
#include "api.h"
BcStatus bc_api_rebase_preview(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                               const char *project, const char *scenario, yyjson_val *, BcApiResponse *,
                               BcError *);
BcStatus bc_api_rebase_commit(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                              const char *preview_id, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_rebase_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                            const char *kind, const char *id, BcApiResponse *, BcError *);
BcStatus bc_api_rebases(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                        const char *project, BcApiResponse *, BcError *);
#endif
