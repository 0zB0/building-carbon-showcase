#include "bc/error.h"
#include <stdio.h>
BcStatus bc_error(BcError *e, BcStatus s, const char *code, const char *path, const char *message) {
    if (e) {
        e->status = s;
        (void)snprintf(e->code, sizeof(e->code), "%s", code ? code : "");
        (void)snprintf(e->path, sizeof(e->path), "%s", path ? path : "");
        (void)snprintf(e->message, sizeof(e->message), "%s", message ? message : "");
    }
    return s;
}
const char *bc_status_name(BcStatus s) {
    static const char *const names[] = {
        "ok",        "invalid_input",   "conflict",      "capability_unavailable", "resource_limit",
        "cancelled", "storage_failure", "out_of_memory", "internal_error"};
    return (unsigned int)s < sizeof(names) / sizeof(names[0]) ? names[s] : "unknown_status";
}
