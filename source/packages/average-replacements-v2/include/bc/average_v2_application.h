#ifndef BC_AVERAGE_V2_APPLICATION_H
#define BC_AVERAGE_V2_APPLICATION_H
#include "bc/average_replacements_v2.h"

typedef struct BcAverageV2Application BcAverageV2Application;
typedef struct {
    yyjson_val *binding, *source_anchor, *rsl_witness, *candidate;
    yyjson_val *source_project;
} BcAverageV2ApplicationSource;
/* This request-local projection borrows already natively validated bindings;
 * the store reader owns role/current review/ACL/FS authority. It is never an
 * HTTP DTO, persisted approval or substitute for source-plan rederivation. */
BcStatus bc_average_v2_application_create(BcAllocator *, BcSchemaRegistry *, yyjson_val *actual_profile,
                                          yyjson_val *actual_lifecycle_resource,
                                          const BcAverageV2ApplicationSource *, size_t,
                                          const BcAverageV2Limits *, BcAverageV2Application **, BcError *);
void bc_average_v2_application_free(BcAverageV2Application *);
size_t bc_average_v2_application_count(const BcAverageV2Application *);
bool bc_average_v2_profile(yyjson_val *profile);
/* Exact indexed MU lookup. Missing binding returns BC_OK/null; the existing
 * physical source factory turns it into its explicit incomplete-state error.
 * A present binding must retain the actual profile/Resource/MU content pins. */
BcStatus bc_average_v2_application_binding(const BcAverageV2Application *, yyjson_val *material,
                                           yyjson_val *actual_profile, yyjson_val *actual_lifecycle_resource,
                                           yyjson_val **binding, BcError *);
BcStatus bc_average_v2_application_apply(const BcAverageV2Application *, BcAllocator *, BcSchemaRegistry *,
                                         yyjson_mut_doc *, yyjson_mut_val *actual_base_bundle,
                                         const BcAverageV2Limits *, size_t *checks, BcError *);
BcStatus bc_average_v2_application_gate(const BcAverageV2Application *, BcAllocator *, BcSchemaRegistry *,
                                        yyjson_val *actual_base_bundle, const BcAverageV2Limits *,
                                        size_t *checks, BcError *);
#endif
