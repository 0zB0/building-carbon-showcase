#ifndef BC_API_WHOLE_LIFE_COMPARISONS_H
#define BC_API_WHOLE_LIFE_COMPARISONS_H
#include "api.h"
BcStatus bc_api_whole_life_compare(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                   const BcApiRequest *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_comparison_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                           const BcApiRequest *, const char *, BcApiResponse *, BcError *);
#endif
