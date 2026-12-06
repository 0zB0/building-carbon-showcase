#ifndef BC_QUANTITY_JOBS_INTERNAL_H
#define BC_QUANTITY_JOBS_INTERNAL_H
#include "internal.h"

#define JOB_BUNDLE_MAX (64u * 1024u * 1024u)
BcStatus jobs_json_artifact(BcAllocator *, BcArtifactStore *, const BcArtifact *, BcJson *, BcError *);
BcStatus jobs_artifact_ref_put(BcStore *, const char *, const char *, const char *, const BcArtifact *, BcError *);
BcStatus jobs_source_permissions(BcStore *, const char *, yyjson_val *, BcError *);
BcStatus jobs_previous_acl(BcStore *, const char *, yyjson_val *, BcError *);
BcStatus jobs_bundle_acl(BcStore *, const char *, yyjson_val *, BcError *);
BcStatus jobs_bundle_validate(BcStore *, BcSchemaRegistry *, const char *, yyjson_val *, bool, BcError *);
BcStatus jobs_quantity_publish(BcStore *, const BcWorkerConfig *, const BcClaimedJob *,
    BcSchemaRegistry *, yyjson_val *, yyjson_val *, const BcArtifact *, atomic_bool *, BcError *);
BcStatus jobs_claim_begin(BcStore *, const BcClaimedJob *, BcError *);
BcStatus jobs_removed_targets(BcAllocator *, yyjson_val *, yyjson_val *, BcJson *, BcError *);
BcStatus jobs_removed_dependencies(BcStore *, const char *, yyjson_val *, BcJson *, BcError *);
#endif
