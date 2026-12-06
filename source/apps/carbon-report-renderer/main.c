#define _POSIX_C_SOURCE 200809L
#include "bc/pdf_renderer.h"
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

_Static_assert(ATOMIC_BOOL_LOCK_FREE == 2, "Renderer stop flag must be signal-safe");
static atomic_bool stop;
static void shutdown_renderer(int signal_number) {
    (void)signal_number;
    atomic_store(&stop, true);
}
int main(int argc, char **argv) {
    if (argc < 2 || argc > 4) {
        fputs("usage: carbon-report-renderer --isolation-check | --spool /spool [--once]\n", stderr);
        return 2;
    }
    BcError error = {0};
    BcStatus status = bc_pdf_renderer_isolation(&error);
    if (status != BC_OK) {
        fprintf(stderr, "{\"status\":\"FAILED\",\"code\":\"%s\"}\n", error.code);
        return 1;
    }
    if (status == BC_OK && argc == 2 && !strcmp(argv[1], "--isolation-check")) {
        puts("{\"status\":\"ISOLATED\",\"network_interfaces\":\"loopback_only\",\"rootfs\":\"read_only\","
             "\"privileges\":\"none\"}");
        return 0;
    }
    if (argc < 3 || strcmp(argv[1], "--spool") || (argc == 4 && strcmp(argv[3], "--once")))
        return 2;
    atomic_init(&stop, false);
    struct sigaction action = {.sa_handler = shutdown_renderer};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGTERM, &action, NULL) || sigaction(SIGINT, &action, NULL))
        return 1;
    bool once = argc == 4;
    while (status == BC_OK && !atomic_load(&stop)) {
        bool worked = false;
        status = bc_pdf_renderer_once(argv[2], &stop, &worked, &error);
        if (status != BC_OK) {
            fprintf(stderr, "{\"status\":\"FAILED\",\"code\":\"%s\"}\n", error.code);
            if (!once && worked)
                status = BC_OK;
        }
        if (once)
            break;
        if (!worked) {
            struct timespec pause = {.tv_nsec = 200000000};
            (void)nanosleep(&pause, NULL);
        }
    }
    if (status != BC_OK)
        fprintf(stderr, "{\"status\":\"FAILED\",\"code\":\"%s\"}\n", error.code);
    return status == BC_OK ? 0 : 1;
}
