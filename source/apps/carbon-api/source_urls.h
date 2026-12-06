#ifndef BC_API_SOURCE_URLS_H
#define BC_API_SOURCE_URLS_H
#include "imports.h"
/* Called only after reservation of the original request fingerprint and the
 * current project CAS. Existing stored sources have already passed source ACL. */
BcStatus bc_api_source_urls_resolve(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *,
                                    yyjson_val *, BcBaseImportSource[8], char[8][80], char[8][37], BcJson[8],
                                    BcJson *, BcError *);
BcStatus bc_api_source_urls_publish(BcStore *, BcSchemaRegistry *, const char *, const char *,
                                    const BcBaseImportSource[8], size_t, BcJson[8], BcError *);
BcStatus bc_api_source_retrieval_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                     const char *, BcApiResponse *, BcError *);
BcStatus bc_api_source_retrieval_capabilities(const BcApiConfig *, BcSchemaRegistry *, const BcApiRequest *,
                                              BcApiResponse *, BcError *);
#endif
