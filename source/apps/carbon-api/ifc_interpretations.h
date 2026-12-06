#ifndef BC_API_IFC_INTERPRETATIONS_H
#define BC_API_IFC_INTERPRETATIONS_H
#include "api.h"
#include "bc/ifc_interpretation.h"
#include "bc/ifc_quantities.h"
BcStatus bc_api_ifc_interpretation_create(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const BcApiRequest *, const char *, yyjson_val *, BcApiResponse *,
                                          BcError *);
BcStatus bc_api_ifc_interpretation_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                       const BcApiRequest *, const char *, BcApiResponse *, BcError *);
BcStatus bc_api_ifc_quantity_interpretation_create(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                                   const BcApiRequest *, const char *, yyjson_val *,
                                                   BcApiResponse *, BcError *);
BcStatus bc_api_ifc_quantity_interpretation_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                                const BcApiRequest *, const char *, BcApiResponse *,
                                                BcError *);
BcStatus bc_api_ifc_quantity_derivation_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                            const BcApiRequest *, const char *, BcApiResponse *, BcError *);
#endif
