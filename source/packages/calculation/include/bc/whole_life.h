#ifndef BC_WHOLE_LIFE_H
#define BC_WHOLE_LIFE_H
#include "bc/calculation.h"

/* EXT 0.3 is a separate contract and decimal policy. The engine consumes only
 * the embedded immutable bundle and verified source snapshot. It has no I/O. */
BcStatus bc_calculate_whole_life(BcAllocator *allocator, BcSchemaRegistry *registry,
                                 yyjson_val *bundle, const BcCalculationMetadata *metadata,
                                 BcJson *snapshot, BcError *error);
BcStatus bc_calculate_whole_life_ex(BcAllocator *allocator, BcSchemaRegistry *registry,
                                    yyjson_val *bundle, const BcCalculationMetadata *metadata,
                                    const BcCalculationLimits *limits,
                                    BcCalculationDiagnostics *diagnostics, BcJson *snapshot,
                                    BcError *error);
/* Frozen EXT0.3 requires exactly all frozen plan reports in a result. NULL
 * preserves that default; explicit selections must be nonempty, unique, known
 * and equal the full plan report set. Strict subsets fail explicitly rather
 * than mutating the plan/input hash or emitting semantically invalid totals. */
BcStatus bc_whole_life_validate_report_sets(BcAllocator *, yyjson_val *calculation_plan,
                                             yyjson_val *report_set_ids, BcError *);
BcStatus bc_calculate_whole_life_selected_ex(BcAllocator *, BcSchemaRegistry *, yyjson_val *bundle,
                                             yyjson_val *report_set_ids,
                                             const BcCalculationMetadata *, const BcCalculationLimits *,
                                             BcCalculationDiagnostics *, BcJson *, BcError *);
#endif
