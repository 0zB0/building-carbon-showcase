#ifndef BC_API_COMPLETENESS_H
#define BC_API_COMPLETENESS_H
#include "bc/completeness.h"
#include "domain_store.h"
typedef struct {
    BcDomainGraph graph;
    BcJson base_context, resources, support, artifacts;
} BcInventorySources;
/* Exact current server-owned source descriptor. It never accepts a posted
 * bundle, approval, membership or filesystem path. Caller owns the Project
 * lock and a fresh authorized transaction. Used by declaration authoring and
 * the separate ProjectContext acceptance hook. A NULL config selects the
 * existing metadata-only typed-resource authorization boundary. Declaration
 * authoring passes the real artifact store and verifies every source byte. */
BcStatus bc_api_inventory_sources_load(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *,
                                       yyjson_val *, BcInventorySources *, BcError *);
void bc_api_inventory_sources_free(BcInventorySources *);
BcStatus bc_api_inventory_declaration_create(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                             const BcApiRequest *, const char *, yyjson_val *,
                                             BcApiResponse *, BcError *);
BcStatus bc_api_inventory_declaration_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const BcApiRequest *, const char *, BcApiResponse *, BcError *);
#endif
