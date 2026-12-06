#define _POSIX_C_SOURCE 200809L
#include "bc/document_parser.h"
#include <signal.h>
#include <stdio.h>
#include <string.h>

#ifndef BC_DOCUMENT_PDF_EXECUTABLE
#define BC_DOCUMENT_PDF_EXECUTABLE "/opt/carbon/bin/carbon-pdf-parser"
#endif
#ifndef BC_DOCUMENT_IFC_EXECUTABLE
#define BC_DOCUMENT_IFC_EXECUTABLE "/opt/carbon/bin/carbon-ifc-parser"
#endif
_Static_assert(ATOMIC_BOOL_LOCK_FREE == 2, "Parser stop flag must be signal-safe");
static atomic_bool stop;
static void shutdown_parser(int signal_number) {
    (void)signal_number;
    atomic_store(&stop, true);
}
int main(int argc, char **argv) {
    BcError error = {0};
    BcStatus status = bc_document_parser_isolation(&error);
    if (status != BC_OK) {
        fprintf(stderr, "{\"status\":\"FAILED\",\"code\":\"%s\"}\n", error.code);
        return 1;
    }
    if (argc == 2 && !strcmp(argv[1], "--isolation-check")) {
        puts("{\"status\":\"ISOLATED\",\"network_interfaces\":\"loopback_only\",\"rootfs\":\"read_only\","
             "\"privileges\":\"none\"}");
        return 0;
    }
    if ((argc != 3 && argc != 4) || strcmp(argv[1], "--spool") || (argc == 4 && strcmp(argv[3], "--once")))
        return 2;
    atomic_init(&stop, false);
    struct sigaction action = {.sa_handler = shutdown_parser};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGTERM, &action, NULL) || sigaction(SIGINT, &action, NULL))
        return 1;
    BcDocumentServerConfig config = {argv[2], BC_DOCUMENT_PDF_EXECUTABLE, BC_DOCUMENT_IFC_EXECUTABLE, &stop};
    status = bc_document_parser_serve(&config, argc == 4, &error);
    if (status != BC_OK)
        fprintf(stderr, "{\"status\":\"FAILED\",\"code\":\"%s\"}\n", error.code);
    return status == BC_OK ? 0 : 1;
}
