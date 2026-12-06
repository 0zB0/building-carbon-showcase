#ifndef BC_WHOLE_LIFE_IMPORT_H
#define BC_WHOLE_LIFE_IMPORT_H
#include "bc/schema.h"
#define BC_WHOLE_LIFE_IMPORT_BYTES (8u * 1024u * 1024u)
#define BC_WHOLE_LIFE_PREVIEW_BYTES (12u * 1024u * 1024u)
typedef struct {
    const char *import_id, *project_id, *source_artifact_id, *source_sha256, *expires_at;
} BcWholeLifeImportMetadata;
/* Exact canonical payload bytes and explicit fixed metadata are borrowed.
 * No network, DB, time, random identities or automatic acceptance. */
BcStatus bc_whole_life_import_prepare(BcAllocator *, BcSchemaRegistry *, BcStringView, yyjson_val *options,
                                      const BcWholeLifeImportMetadata *, BcJson *preview,
                                      char candidate_hash[65], BcError *);
#endif
