#ifndef BC_AVERAGE_V2_JOBS_INTERNAL_H
#define BC_AVERAGE_V2_JOBS_INTERNAL_H
#include "bc/average_replacements_v2_sources.h"
#define BC_AVERAGE_V2_SELECTION_MEDIA "application/vnd.building-carbon.average-binding-selection+json"
#define BC_AVERAGE_V2_SELECTION_BYTES (2u * 1024u * 1024u)
struct BcAverageV2EnqueueContext {
    BcStore *store;
    BcSchemaRegistry *schemas;
    BcArtifactStore *files;
    BcAverageV2ReadContext *reader;
    yyjson_val *bundle;
    BcJson refs;
    char project[37], input_hash[65], resource_id[37], resource_hash[65];
};
BcStatus av2j_enqueue_recheck(BcAverageV2EnqueueContext *, BcStore *, BcSchemaRegistry *,
                              BcArtifactStore *, const char *, yyjson_val *, BcError *);
BcStatus av2j_sources_enqueue(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *,
                              yyjson_val *, const char *, const char *, const char *,
                              BcAverageV2EnqueueContext *, BcJson *, bool *, BcError *);
BcStatus av2j_sources_current(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *,
                              yyjson_val *, yyjson_val *, BcAverageV2EnqueueContext *, bool *, BcError *);
BcStatus av2j_selection_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project,
                             yyjson_val *selector_artifact, const char *job_id, yyjson_val *actual_bundle,
                             BcJson *selection_index, BcError *);
#endif
