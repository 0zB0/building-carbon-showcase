#ifndef BC_EPD_SOURCE_SETS_H
#define BC_EPD_SOURCE_SETS_H
#include "bc/canonical.h"
#include "bc/schema.h"

typedef struct { const char *definition; yyjson_val *value; } BcEpdSourceSetRecord;
typedef struct {
    const char *workspace_id, *project_id;
    const BcEpdSourceSetRecord *records;
    size_t record_count;
    /* Exact artifact descriptors independently authorized and byte-verified by
     * the caller. ReviewDecision records are current heads only. */
    yyjson_val *source_artifacts;
} BcEpdSourceSetSources;
typedef struct { const char *id, *created_at, *created_by; } BcEpdSourceSetMetadata;

/* Pure local bounded identity/cell comparison. Original observations stay
 * untouched. No network, database, clock, fuzzy identity or numeric approval. */
BcStatus bc_epd_source_set_build(BcAllocator *, BcSchemaRegistry *, const BcEpdSourceSetSources *,
                                 yyjson_val *input, const BcEpdSourceSetMetadata *, BcJson *, BcError *);
BcStatus bc_epd_source_set_review(BcAllocator *, BcSchemaRegistry *, const BcEpdSourceSetSources *,
                                  yyjson_val *source_set, yyjson_val *input, yyjson_val *previous_review,
                                  const BcEpdSourceSetMetadata *, BcJson *, BcError *);
BcStatus bc_epd_source_set_identity(BcAllocator *, yyjson_val *declaration_identity, char out[37], BcError *);
/* Facts are an authorized immutable array of SourceSetDetails captured outside
 * the frozen numeric bundle. Associated sources need exact adjudication and a
 * separately evidenced active programme status. A non-selected observation is
 * excluded from factor selection, not changed into zero or removed from history. */
BcStatus bc_epd_source_set_eligibility(BcAllocator *, BcSchemaRegistry *, yyjson_val *facts,
                                       yyjson_val *declaration, yyjson_val *product, yyjson_val *impact,
                                       bool *associated, bool *selected, BcError *);
BcStatus bc_epd_source_set_gate_bundle(BcAllocator *, BcSchemaRegistry *, yyjson_val *facts,
                                       yyjson_val *bundle, BcError *);
BcStatus bc_epd_source_set_bundle_declarations(BcAllocator *,yyjson_val *bundle,BcJson *,BcError *);
#endif
