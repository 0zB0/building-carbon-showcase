#ifndef BC_API_COMPARISONS_H
#define BC_API_COMPARISONS_H
#include "internal.h"
/* Frozen POST returns full Comparison through verified FD. Additive UI POST
 * returns its separately schema-checked bounded summary. Same atomic publisher. */
BcStatus bc_api_compare(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                        yyjson_val *, bool summary, BcApiResponse *, BcError *);
BcStatus bc_api_comparison_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                const char *, const char *, BcApiResponse *, BcError *);
#endif
