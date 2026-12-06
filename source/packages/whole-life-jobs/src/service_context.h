#ifndef BC_WHOLE_LIFE_SERVICE_CONTEXT_H
#define BC_WHOLE_LIFE_SERVICE_CONTEXT_H
#include "bc/calculation.h"

/* Private, pure comparison of already verified frozen snapshots. Only selected
 * B6 origins and their explicit captured links participate. No current heads,
 * energy/factor equality, or inferred service facts enter this gate. */
enum {
    BC_SERVICE_CONTEXT_PURPOSE = 1u,
    BC_SERVICE_CONTEXT_NATURE = 2u,
    BC_SERVICE_CONTEXT_REQUIREMENTS = 4u
};
BcStatus bc_whole_life_service_context(BcAllocator *, yyjson_val *baseline,
                                       yyjson_val *alternative, const char *report_set_id,
                                       const BcCalculationLimits *, unsigned *differences,
                                       BcError *);
#endif
