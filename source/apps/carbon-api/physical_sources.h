#ifndef BC_API_PHYSICAL_SOURCES_H
#define BC_API_PHYSICAL_SOURCES_H
#include "domain_store.h"
BcStatus bc_api_physical_sources_prepare(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                         yyjson_val *,BcDomainGraph *,BcJson *,BcError *);
BcStatus bc_api_physical_sources_publish(BcStore *,const char *,yyjson_val *,BcError *);
BcStatus bc_api_physical_sources_access(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                        yyjson_val *,BcError *);
BcStatus bc_api_override_sources_prepare(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                         yyjson_val *,BcDomainGraph *,BcJson *,BcError *);
BcStatus bc_api_override_sources_access(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                        yyjson_val *,BcError *);
BcStatus bc_api_override_sources_load(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                      yyjson_val *,BcDomainGraph *,BcError *);
BcStatus bc_api_override_sources_selected(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                          yyjson_val *,yyjson_val *,BcDomainGraph *,BcJson *,BcError *);
BcStatus bc_api_physical_snapshot_read(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                      const char *,size_t *,BcJson *,BcError *);
BcStatus bc_api_physical_sources_facts(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,yyjson_val *,BcJson *,BcError *);
#endif
