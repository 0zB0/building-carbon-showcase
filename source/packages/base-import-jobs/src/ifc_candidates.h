#ifndef BC_IFC_CANDIDATES_H
#define BC_IFC_CANDIDATES_H
#include "bc/base_import_jobs.h"
/* Exact validated native extraction and sealed QI SupportContext are borrowed.
 * Append frozen candidate core records to the existing output document. */
BcStatus bi_ifc_candidates(BcAllocator *, BcSchemaRegistry *, const char *,
    const BcBaseImportMetadata *, const BcBaseImportSource *, BcStringView bytes, const char *model_slot_id, yyjson_val *support,
    yyjson_val *extraction, yyjson_mut_doc *, yyjson_mut_val *records,
    yyjson_mut_val *issues, BcError *);
#endif
