#ifndef BC_AVERAGE_V2_PERIOD_H
#define BC_AVERAGE_V2_PERIOD_H
#include "bc/average_replacements_v2.h"

typedef struct {
    yyjson_val *binding, *source_anchor, *rsl_witness, *candidate;
    const char *material_label;
} BcAverageV2PeriodSource;

/* Borrowed already validated native source contexts. Independently joins their
 * exact once-only ownership to the actual immutable input/ledger; preserves
 * inherited BASE line pins in EXT. No DB, file permission or approval is granted.
 * One bounded index per input avoids scanning all flows for every material. */
BcStatus bc_average_v2_period_rows(
    BcAllocator *, BcSchemaRegistry *, yyjson_val *sealed_snapshot,
    yyjson_val *actual_input_bundle, const BcAverageV2PeriodSource *, size_t count,
    const BcAverageV2Limits *, BcJson *rows, BcError *);
/* Version2 profile or an actually selected version2 model marker requires the
 * private capture. Unselected catalog candidates cannot change legacy access. */
BcStatus bc_average_v2_period_required(BcAllocator *, yyjson_val *actual_base_bundle,
    const BcAverageV2Limits *, bool *required, BcError *);

#endif
