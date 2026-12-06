#ifndef BC_DECIMAL_H
#define BC_DECIMAL_H
#include "bc/error.h"
#include "bc/memory.h"
#include <mpdecimal.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { BC_DECIMAL_BASE_V1, BC_DECIMAL_STRICT_V1 } BcDecimalPolicy;
typedef enum {
    BC_DECIMAL_ADD,
    BC_DECIMAL_SUBTRACT,
    BC_DECIMAL_MULTIPLY,
    BC_DECIMAL_DIVIDE
} BcDecimalOperation;
bool bc_decimal_is_canonical(const char *data, size_t len);
bool bc_decimal_status_allowed(uint32_t flags, BcDecimalPolicy policy);
mpd_context_t bc_decimal_context(void);
/* Inputs borrowed, output owned by allocator; exact lexical parse precedes math. */
BcStatus bc_decimal_calculate(BcAllocator *allocator, BcDecimalOperation operation, BcDecimalPolicy policy,
                              BcStringView left, BcStringView right, BcString *result, uint32_t *flags,
                              BcError *error);
/* Used only for JSON-number semantics and structural equality. */
BcStatus bc_decimal_normalize_number(BcAllocator *allocator, BcStringView raw, BcString *out, BcError *error);
BcStatus bc_decimal_compare_numbers(BcStringView left, BcStringView right, int *comparison, BcError *error);
#endif
