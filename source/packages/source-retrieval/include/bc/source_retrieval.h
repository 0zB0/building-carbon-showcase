#ifndef BC_SOURCE_RETRIEVAL_H
#define BC_SOURCE_RETRIEVAL_H
#include "bc/schema.h"
#include <stdatomic.h>

#define BC_SOURCE_MAX_BYTES (16u * 1024u * 1024u)
#define BC_SOURCE_MAX_URL_BYTES 2048u
#define BC_SOURCE_METADATA_BYTES 32768u
typedef struct {
    const char *spool_root;
} BcSourceRetrievalConfig;
typedef struct {
    size_t max_bytes;
    unsigned wall_seconds;
    atomic_bool *stop;
} BcSourceRetrievalLimits;
typedef struct {
    BcString bytes;
    BcJson metadata;
} BcSourceRetrievalResult;
BcSourceRetrievalLimits bc_source_retrieval_limits(void);
void bc_source_retrieval_result_free(BcSourceRetrievalResult *);
/* API-side client only. An owned local Unix socket with the same effective UID
 * is required. No direct HTTP fallback, executable, arbitrary file path or
 * identity/credential configuration is accepted. Original bytes are returned
 * only after strict metadata, source SHA/length and complete hop verification. */
BcStatus bc_source_retrieve(BcAllocator *, BcSchemaRegistry *, const BcSourceRetrievalConfig *,
                            const char *url, const BcSourceRetrievalLimits *, BcSourceRetrievalResult *,
                            BcError *);
#endif
