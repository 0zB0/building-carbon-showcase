#define _GNU_SOURCE
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static uint32_t result_code(BcStatus status) {
    return status == BC_OK                                       ? 0u
           : status == BC_INVALID_INPUT || status == BC_CONFLICT ? 1u
           : status == BC_RESOURCE_LIMIT                         ? 2u
           : status == BC_CANCELLED                              ? 4u
           : status == BC_OUT_OF_MEMORY                          ? 5u
           : status == BC_STORAGE_FAILURE                        ? 6u
                                                                 : 3u;
}
static BcStatus send_result(int fd, BcAllocator *a, BcStatus status, BcSourceRetrievalResult *result,
                            const BcError *source, double deadline, BcError *e) {
    BcString metadata = {0};
    char detail[65];
    size_t detail_length = 0;
    if (status == BC_OK)
        status = bc_canonical_encode(a, BC_CANONICAL_JSON, yyjson_doc_get_root(result->metadata.doc), NULL,
                                     &metadata, e);
    if (status != BC_OK) {
        const char *code = source && source->code[0] ? source->code : "SOURCE_FETCHER_FAILED";
        detail_length = strnlen(code, 64);
        memcpy(detail, code, detail_length);
        detail[detail_length] = 0;
    }
    unsigned char response[SF_RESPONSE_SIZE] = {0};
    memcpy(response, "BCSRCR1\n", 8);
    sf_put32(response + 8, result_code(status));
    sf_put32(response + 12, (uint32_t)(status == BC_OK ? metadata.len : detail_length));
    sf_put32(response + 16, (uint32_t)(status == BC_OK ? result->bytes.len : 0));
    BcStatus sent = sf_io(fd, response, sizeof(response), true, deadline, NULL, e);
    if (sent == BC_OK)
        sent = sf_io(fd, status == BC_OK ? metadata.data : detail,
                     status == BC_OK ? metadata.len : detail_length, true, deadline, NULL, e);
    if (sent == BC_OK && status == BC_OK)
        sent = sf_io(fd, result->bytes.data, result->bytes.len, true, deadline, NULL, e);
    bc_string_free(&metadata);
    return sent;
}
static BcStatus receive_request(int fd, double deadline, BcSourceRetrievalLimits *limits, char url[2049],
                                BcError *e) {
    unsigned char request[SF_REQUEST_SIZE] = {0};
    BcStatus st = sf_io(fd, request, sizeof(request), false, deadline, NULL, e);
    size_t length = 0;
    if (st == BC_OK) {
        length = sf_get32(request + 8);
        *limits = (BcSourceRetrievalLimits){sf_get32(request + 12), sf_get32(request + 16), NULL};
        if (memcmp(request, "BCSRCQ1\n", 8) || !length || length > 2048)
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_IPC_REQUEST_INVALID");
        if (st == BC_OK)
            st = sf_limits(limits, limits, e);
    }
    if (st == BC_OK)
        st = sf_io(fd, url, length, false, deadline, NULL, e);
    if (st == BC_OK && memchr(url, 0, length))
        st = sf_error(e, BC_INVALID_INPUT, "SOURCE_IPC_REQUEST_INVALID");
    if (st == BC_OK)
        st = sf_eof(fd, deadline, NULL, e);
    if (st == BC_OK) {
        char normalized[2049];
        unsigned port = 0;
        bool tls = false;
        st = sf_url(url, normalized, &port, &tls, e);
    }
    return st;
}
static bool process_limits(void) {
    struct rlimit cpu = {10, 10}, files = {64, 64}, core = {0, 0};
    if (setrlimit(RLIMIT_CPU, &cpu) || setrlimit(RLIMIT_NOFILE, &files) || setrlimit(RLIMIT_CORE, &core))
        return false;
#if !defined(__SANITIZE_ADDRESS__)
    /* ASan requires a large virtual shadow map. Instrumented direct/IPC tests
     * retain all body/time/CPU limits; the release OCI adds its memory cgroup. */
    struct rlimit memory = {192u * 1024u * 1024u, 192u * 1024u * 1024u};
    if (setrlimit(RLIMIT_AS, &memory))
        return false;
#endif
    return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0;
}
static void child(BcAllocator *a, BcSchemaRegistry *schemas, int fd, double started) {
    BcError error = {0}, transport = {0};
    BcSourceRetrievalResult result = {0};
    BcStatus status = process_limits()
                          ? BC_OK
                          : sf_error(&error, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CHILD_LIMIT_CONFIGURATION");
    /* No application configuration, credentials or caller HTTP headers enter
     * this process. Proxy/netrc/cookie/auth are separately disabled in curl. */
    if (clearenv())
        status = sf_error(&error, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CHILD_ENVIRONMENT");
    char url[2049] = {0};
    double deadline = started + 20.;
    BcSourceRetrievalLimits limits = {0};
    if (status == BC_OK)
        status = receive_request(fd, started + 2., &limits, url, &error);
    if (status == BC_OK)
        deadline = started + (double)limits.wall_seconds;
    if (status == BC_OK)
        status = sf_fetch(a, schemas, url, &limits, &result, &error);
    (void)send_result(fd, a, status, &result, &error, deadline, &transport);
    bc_source_retrieval_result_free(&result);
    /* Keep response EOF coupled to completed cleanup and the immediate _exit
     * in our caller; the parent reaps again before accepting a new child. */
}
static bool same_socket(int dir, const struct stat *original) {
    struct stat now;
    return !fstatat(dir, "fetch.sock", &now, AT_SYMLINK_NOFOLLOW) && S_ISSOCK(now.st_mode) &&
           now.st_uid == geteuid() && now.st_dev == original->st_dev && now.st_ino == original->st_ino;
}
BcStatus sf_serve(BcAllocator *a, BcSchemaRegistry *schemas, const char *root, atomic_bool *stop,
                  BcError *e) {
    if (!a || !schemas || !stop || geteuid() == 0)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_NONROOT_SERVICE_REQUIRED");
    char path[108];
    int directory = -1, listener = -1, lock = -1;
    struct stat own = {0};
    bool bound = false;
    BcStatus st = sf_socket_path(root, path, &directory, e);
    if (st == BC_OK) {
        lock = openat(directory, ".fetch.lock", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        struct stat info;
        if (lock < 0 || fstat(lock, &info) || !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
            (info.st_mode & 0777) != 0600 || info.st_size != 0 || info.st_nlink != 1)
            st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_SERVICE_LOCK_INVALID");
        else if (flock(lock, LOCK_EX | LOCK_NB))
            st = sf_error(e, BC_CONFLICT, "SOURCE_SERVICE_ALREADY_RUNNING");
    }
    if (st == BC_OK) {
        struct stat previous;
        if (!fstatat(directory, "fetch.sock", &previous, AT_SYMLINK_NOFOLLOW)) {
            if (!S_ISSOCK(previous.st_mode) || previous.st_uid != geteuid() ||
                (previous.st_mode & 0777) != 0600)
                st = sf_error(e, BC_CONFLICT, "SOURCE_SOCKET_ALREADY_EXISTS");
            else {
                int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
                struct sockaddr_un address = {.sun_family = AF_UNIX};
                memcpy(address.sun_path, path, strlen(path) + 1);
                int connected = probe < 0 ? -1 : connect(probe, (struct sockaddr *)&address, sizeof(address));
                int error = errno;
                if (probe >= 0)
                    close(probe);
                if (probe < 0 || !connected || (error != ECONNREFUSED && error != ENOENT))
                    st = sf_error(e, BC_CONFLICT, "SOURCE_SOCKET_ACTIVE_OR_UNCERTAIN");
                else if (!same_socket(directory, &previous) || unlinkat(directory, "fetch.sock", 0))
                    st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_STALE_SOCKET_CHANGED");
            }
        } else if (errno != ENOENT)
            st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_SOCKET_INSPECTION_FAILED");
    }
    if (st == BC_OK) {
        listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (listener < 0)
            st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_SOCKET_CREATION_FAILED");
    }
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    if (st == BC_OK) {
        memcpy(address.sun_path, path, strlen(path) + 1);
        mode_t previous = umask(0177);
        int status = bind(listener, (struct sockaddr *)&address, sizeof(address));
        umask(previous);
        if (status)
            st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_SOCKET_BIND_FAILED");
        else
            bound = true;
    }
    if (st == BC_OK &&
        (fstatat(directory, "fetch.sock", &own, AT_SYMLINK_NOFOLLOW) || !S_ISSOCK(own.st_mode) ||
         own.st_uid != geteuid() || (own.st_mode & 0777) != 0600 || listen(listener, 4)))
        st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_SOCKET_LISTEN_FAILED");
    pid_t running = -1;
    double began = 0;
    while (st == BC_OK && !atomic_load(stop)) {
        if (running > 0) {
            int status = 0;
            pid_t ended = waitpid(running, &status, WNOHANG);
            if (ended == running)
                running = -1;
            else if (ended < 0 && errno != EINTR) {
                st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_CHILD_WAIT_FAILED");
                break;
            } else if (sf_clock() - began >= 20.) {
                (void)kill(running, SIGKILL);
                while (waitpid(running, &status, 0) < 0 && errno == EINTR) {
                }
                running = -1;
            }
        }
        struct pollfd ready = {listener, POLLIN, 0};
        int found = poll(&ready, 1, 50);
        if (found < 0 && errno == EINTR)
            continue;
        if (found < 0) {
            st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_SOCKET_POLL_FAILED");
            break;
        }
        if (!found)
            continue;
        int fd = accept4(listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (fd < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (fd < 0) {
            st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_SOCKET_ACCEPT_FAILED");
            break;
        }
        struct ucred peer = {0};
        socklen_t size = sizeof(peer);
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) || peer.uid != geteuid()) {
            close(fd);
            continue;
        }
        if (running > 0) {
            int status = 0;
            pid_t ended = waitpid(running, &status, WNOHANG);
            if (ended == running)
                running = -1;
            else if (ended < 0 && errno != EINTR) {
                close(fd);
                st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_CHILD_WAIT_FAILED");
                break;
            }
        }
        if (running > 0) {
            BcSourceRetrievalResult empty = {0};
            BcError busy = {0}, transport = {0};
            BcSourceRetrievalLimits discarded = {0};
            char discarded_url[2049] = {0};
            /* Closing an unread request resets a Unix stream and makes BUSY
             * indistinguishable from damaged framing. Drain only a complete,
             * valid bounded request+EOF; never weaken the client's EOF check. */
            BcStatus read = receive_request(fd, sf_clock() + .1, &discarded, discarded_url, &busy);
            if (read == BC_OK)
                read = sf_error(&busy, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_BUSY");
            (void)send_result(fd, a, read, &empty, &busy, sf_clock() + .02, &transport);
            close(fd);
            continue;
        }
        began = sf_clock();
        pid_t pid = fork();
        if (pid == 0) {
            close(listener);
            close(directory);
            close(lock);
            child(a, schemas, fd, began);
            _exit(0);
        }
        close(fd);
        if (pid < 0) {
            st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CHILD_CREATION_FAILED");
            break;
        }
        running = pid;
    }
    if (running > 0) {
        int status;
        (void)kill(running, SIGKILL);
        while (waitpid(running, &status, 0) < 0 && errno == EINTR) {
        }
    }
    if (listener >= 0)
        close(listener);
    if (bound && directory >= 0 && same_socket(directory, &own))
        (void)unlinkat(directory, "fetch.sock", 0);
    if (lock >= 0)
        close(lock);
    if (directory >= 0)
        close(directory);
    return st;
}
