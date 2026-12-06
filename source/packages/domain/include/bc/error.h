#ifndef BC_ERROR_H
#define BC_ERROR_H
#include <stddef.h>
typedef enum {
    BC_OK = 0,
    BC_INVALID_INPUT,
    BC_CONFLICT,
    BC_CAPABILITY_UNAVAILABLE,
    BC_RESOURCE_LIMIT,
    BC_CANCELLED,
    BC_STORAGE_FAILURE,
    BC_OUT_OF_MEMORY,
    BC_INTERNAL_ERROR
} BcStatus;
typedef struct {
    BcStatus status;
    char code[64];
    char path[1024];
    char message[192];
} BcError;
/* Error output owns no dynamic memory and never includes the input value. */
BcStatus bc_error(BcError *error, BcStatus status, const char *code, const char *path, const char *message);
const char *bc_status_name(BcStatus status);
#endif
