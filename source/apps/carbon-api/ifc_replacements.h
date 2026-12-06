#ifndef BC_API_IFC_REPLACEMENTS_H
#define BC_API_IFC_REPLACEMENTS_H
#include "api.h"
BcStatus bc_api_ifc_replacement_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                     const char *definition, const char *id, BcApiResponse *, BcError *);
BcStatus bc_api_ifc_replacement_write(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                      const BcApiRequest *, const char *operation, const char *target_id,
                                      yyjson_val *, BcApiResponse *, BcError *);
#endif
