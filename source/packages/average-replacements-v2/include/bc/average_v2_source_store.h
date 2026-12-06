#ifndef BC_AVERAGE_V2_SOURCE_STORE_H
#define BC_AVERAGE_V2_SOURCE_STORE_H
#include "bc/artifact.h"
#include "bc/average_replacements_v2.h"

/* Private artifact-backed preparation storage only. No DB record, grant,
 * permission, review, head or numeric publication is created here. The caller
 * gates source custody and holds its own authorized transaction. Canonical
 * shared facts are written once; the small index pins their actual bytes. */
BcStatus bc_average_v2_source_store_write(BcArtifactStore *, BcSchemaRegistry *, yyjson_val *facts,
                                          const char *artifact_id, const BcAverageV2Metadata *,
                                          const BcAverageV2Limits *, BcJson *source_plan_index, BcError *);
/* The returned facts own their bytes. The context borrows facts/index: close
 * context before freeing facts or the caller's index. Source FS is always
 * hash/length checked before parsing; no unverified cross-request cache. */
BcStatus bc_average_v2_source_store_open(BcArtifactStore *, BcSchemaRegistry *, yyjson_val *index,
                                         const BcAverageV2Limits *, BcJson *facts,
                                         BcAverageV2Context **context, BcError *);
#endif
