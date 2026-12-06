#ifndef BC_API_WHOLE_LIFE_IMPORT_INTERNAL_H
#define BC_API_WHOLE_LIFE_IMPORT_INTERNAL_H
#include "bc/whole_life_import.h"
#include "whole_life_imports.h"
#include "whole_life_internal.h"
typedef struct {
    char project[37], job[37], source_id[37], base_snapshot[37], created[32], expires[32], candidate_hash[65],
        preview_hash[65];
    BcArtifact source, preview;
    BcJson options;
    bool prepared, committed, expired;
    char resource_id[37], resource_hash[65];
} WliIntent;
BcStatus wli_load(BcStore *, const char *, WliIntent *, BcError *);
void wli_free(WliIntent *);
BcStatus wli_access(BcStore *, const char *, const WliIntent *, BcError *);
BcStatus wli_preview_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *, WliIntent *,
                          BcJson *, BcError *);
BcStatus wli_candidate_write(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *, yyjson_val *,
                             yyjson_val *, BcApiResponse *, BcError *);
BcStatus wli_validate_candidate(BcStore *, BcSchemaRegistry *, const char *, const WliIntent *, yyjson_val *,
                                PGresult **, BcError *);
BcStatus wli_store_sources(BcStore *, const char *, const char *, PGresult *, BcError *);
#endif
