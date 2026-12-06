#ifndef BC_PHYSICAL_ID_H
#define BC_PHYSICAL_ID_H
#include "bc/error.h"
#include "bc/memory.h"
/* UUIDv5 inventory row identity from the QI0.2 contract, not an access token/key.
 * Input strings are borrowed exact UTF-8 bytes; no casefold/Unicode normalization. */
BcStatus bc_quantity_physical_id(BcAllocator *allocator, BcStringView workspace, BcStringView project,
                                 BcStringView inventory, BcStringView source_item, char out[37],
                                 BcError *error);
#endif
