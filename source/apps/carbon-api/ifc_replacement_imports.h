#ifndef BC_API_IFC_REPLACEMENT_IMPORTS_H
#define BC_API_IFC_REPLACEMENT_IMPORTS_H
#include "api.h"
BcStatus bc_api_ifc_replacement_import(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                       const BcApiRequest *, const char *, BcApiResponse *, BcError *);
#endif
