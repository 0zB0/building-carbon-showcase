#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <curl/curl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

static atomic_bool stopping;
static void stop_requested(int number) {
    (void)number;
    atomic_store(&stopping, true);
}
int main(int argc, char **argv) {
    if (argc != 3 || strcmp(argv[1], "--spool")) {
        fputs("Usage: carbon-source-fetcher --spool EXISTING_OWNED_DIRECTORY\n", stderr);
        return 2;
    }
    atomic_init(&stopping, false);
    struct sigaction action = {0};
    action.sa_handler = stop_requested;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) || sigaction(SIGTERM, &action, NULL) ||
        curl_global_init(CURL_GLOBAL_DEFAULT)) {
        fputs("SOURCE_SERVICE_INITIALIZATION\n", stderr);
        return 1;
    }
    BcError error = {0};
    BcSchemaRegistry *schemas = NULL;
    BcStatus st = bc_schema_registry_create(&bc_system_allocator, &schemas, &error);
    if (st == BC_OK)
        st = sf_serve(&bc_system_allocator, schemas, argv[2], &stopping, &error);
    if (st != BC_OK)
        fprintf(stderr, "%s\n", error.code);
    bc_schema_registry_free(schemas);
    curl_global_cleanup();
    return st == BC_OK ? 0 : 1;
}
