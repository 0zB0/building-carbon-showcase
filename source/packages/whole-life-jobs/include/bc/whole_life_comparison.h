#ifndef BC_WHOLE_LIFE_COMPARISON_H
#define BC_WHOLE_LIFE_COMPARISON_H
#include "bc/whole_life.h"
/* Pure comparison. Both borrowed source snapshots are schema/seal checked and
 * replayed through the native engine before any alignment or decimal total.
 * Report sets remain isolated. Limits include cancellation and finite work. */
BcStatus bc_whole_life_compare(BcAllocator *, BcSchemaRegistry *, const char *comparison_id,
                               yyjson_val *request, yyjson_val *baseline, yyjson_val *alternative,
                               const BcCalculationLimits *, BcJson *, BcError *);
#endif
