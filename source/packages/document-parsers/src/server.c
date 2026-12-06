#define _GNU_SOURCE
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

BcStatus bc_document_parser_isolation(BcError *e) {
    if (geteuid() == 0)
        return dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SERVICE_ROOT_FORBIDDEN");
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
        return dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SERVICE_NNP_REQUIRED");
    FILE *f = fopen("/proc/self/status", "re");
    char line[256];
    bool caps = false, nnp = false, seccomp = false;
    if (!f)
        return dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SERVICE_PROC_REQUIRED");
    while (fgets(line, sizeof(line), f)) {
        char *p = NULL;
        if (!strncmp(line, "CapEff:", 7)) {
            p = line + 7;
            while (*p == ' ' || *p == '\t')
                p++;
            caps = !strncmp(p, "0000000000000000", 16);
        }
        if (!strncmp(line, "NoNewPrivs:", 11)) {
            p = line + 11;
            while (*p == ' ' || *p == '\t')
                p++;
            nnp = *p == '1';
        }
        if (!strncmp(line, "Seccomp:", 8)) {
            p = line + 8;
            while (*p == ' ' || *p == '\t')
                p++;
            seccomp = *p == '2';
        }
    }
    fclose(f);
    struct statvfs fs;
    struct ifaddrs *interfaces = NULL;
    if (!caps || !nnp || !seccomp || statvfs("/", &fs) || !(fs.f_flag & ST_RDONLY) || getifaddrs(&interfaces))
        return dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SERVICE_ISOLATION_REQUIRED");
    bool network_none = true;
    for (struct ifaddrs *p = interfaces; p; p = p->ifa_next)
        if (p->ifa_name && strcmp(p->ifa_name, "lo"))
            network_none = false;
    freeifaddrs(interfaces);
    struct stat st;
    if (!network_none || !stat("/run/access", &st) || !stat("/var/lib/carbon/artifacts", &st))
        return dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SERVICE_BOUNDARY_REQUIRED");
    return BC_OK;
}
static BcStatus eof(int fd, double deadline, atomic_bool *stop, BcError *e) {
    while (true) {
        if (stop && atomic_load(stop))
            return dp_error(e, BC_CANCELLED, "DOCUMENT_CANCELLED");
        if (dp_clock() < 0 || dp_clock() >= deadline)
            return dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_TIMEOUT");
        char byte;
        ssize_t n = recv(fd, &byte, 1, MSG_DONTWAIT);
        if (!n)
            return BC_OK;
        if (n > 0)
            return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_TRAILING_INPUT");
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
            return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_IPC_FAILURE");
        struct pollfd p = {fd, POLLIN, 0};
        (void)poll(&p, 1, 50);
    }
}
static bool executable(const char *path) {
    if (!path || *path != '/' || strlen(path) > 4096)
        return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    struct stat st;
    bool ok = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_nlink == 1 && (st.st_mode & 0111) &&
              !(st.st_mode & 0022);
    if (fd >= 0)
        close(fd);
    return ok;
}
static void close_extra(void) {
#ifdef SYS_close_range
    if (!syscall(SYS_close_range, 3u, ~0u, 0))
        return;
#endif
    for (int fd = 3; fd < 65536; fd++)
        close(fd);
}
static BcStatus run_child(const BcDocumentServerConfig *config, int client, int source_fd,
                          BcDocumentKind kind, size_t input_length, const char hash[65],
                          const BcDocumentLimits *limits, BcString *output, BcError *e) {
    const char *program = kind == BC_DOCUMENT_PDF ? config->pdf_executable : config->ifc_executable;
    if (!executable(program))
        return dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_HELPER_UNAVAILABLE");
    int pipes[2];
    if (pipe2(pipes, O_CLOEXEC | O_NONBLOCK))
        return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_PIPE_UNAVAILABLE");
    char length[32], pages[32], records[32], text[32];
    (void)snprintf(length, sizeof(length), "%zu", input_length);
    (void)snprintf(pages, sizeof(pages), "%zu", limits->max_pages);
    (void)snprintf(records, sizeof(records), "%zu", limits->max_records);
    (void)snprintf(text, sizeof(text), "%zu", limits->max_text_bytes);
    pid_t expected_parent = getpid();
    pid_t pid = fork();
    if (pid < 0) {
        close(pipes[0]);
        close(pipes[1]);
        return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_FORK_UNAVAILABLE");
    }
    if (pid == 0) {
        if (setpgid(0, 0) || prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0) || getppid() != expected_parent)
            _exit(126);
        struct rlimit memory = {768u * 1024u * 1024u, 768u * 1024u * 1024u},
                      cpu = {limits->wall_seconds, limits->wall_seconds}, nofile = {32, 32}, none = {0, 0};
        if (setrlimit(RLIMIT_AS, &memory) || setrlimit(RLIMIT_CPU, &cpu) ||
            setrlimit(RLIMIT_NOFILE, &nofile) || setrlimit(RLIMIT_CORE, &none) ||
            setrlimit(RLIMIT_NPROC, &none) || setrlimit(RLIMIT_FSIZE, &none))
            _exit(126);
        int sink = open("/dev/null", O_WRONLY | O_CLOEXEC), flags = fcntl(pipes[1], F_GETFL);
        if (sink < 0 || flags < 0 || fcntl(pipes[1], F_SETFL, flags & ~O_NONBLOCK) ||
            lseek(source_fd, 0, SEEK_SET) < 0 || dup2(source_fd, 0) < 0 || dup2(pipes[1], 1) < 0 ||
            dup2(sink, 2) < 0)
            _exit(126);
        close_extra();
        char *const argv[] = {(char *)program, "--extract", length, pages, records, text, (char *)hash, NULL};
        char *const env[] = {"LANG=C.UTF-8", "LC_ALL=C", "TZ=UTC", NULL};
        execve(program, argv, env);
        _exit(126);
    }
    (void)setpgid(pid, pid);
    close(pipes[1]);
    BcStatus status = BC_OK;
    char *bytes = bc_alloc(&bc_system_allocator, BC_DOCUMENT_OUTPUT_BYTES);
    if (!bytes)
        status = dp_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    size_t used = 0;
    bool ended = false, reaped = false;
    int wait_status = 0;
    double deadline = dp_clock() + (double)limits->wall_seconds;
    while (status == BC_OK && (!ended || !reaped)) {
        if (config->stop && atomic_load(config->stop)) {
            status = dp_error(e, BC_CANCELLED, "DOCUMENT_CANCELLED");
            break;
        }
        double now = dp_clock();
        if (now < 0 || now >= deadline) {
            status = dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_CHILD_TIMEOUT");
            break;
        }
        struct pollfd descriptors[2] = {{pipes[0], POLLIN, 0}, {client, 0, 0}};
        int ready = poll(descriptors, 2, 25);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0) {
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_PIPE_FAILURE");
            break;
        }
        if (descriptors[1].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            status = dp_error(e, BC_CANCELLED, "DOCUMENT_CLIENT_CLOSED");
            break;
        }
        if (!ended && (descriptors[0].revents & (POLLIN | POLLHUP))) {
            char extra;
            char *target = used < BC_DOCUMENT_OUTPUT_BYTES ? bytes + used : &extra;
            size_t remaining = used < BC_DOCUMENT_OUTPUT_BYTES ? BC_DOCUMENT_OUTPUT_BYTES - used : 1;
            ssize_t n = read(pipes[0], target, remaining);
            if (n == 0)
                ended = true;
            else if (n > 0) {
                if (used >= BC_DOCUMENT_OUTPUT_BYTES) {
                    status = dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_OUTPUT_LIMIT");
                    break;
                }
                used += (size_t)n;
            } else if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
                status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_PIPE_FAILURE");
                break;
            }
        }
        if (!reaped) {
            pid_t r = waitpid(pid, &wait_status, WNOHANG);
            if (r == pid)
                reaped = true;
            else if (r < 0 && errno != EINTR) {
                status = dp_error(e, BC_INTERNAL_ERROR, "DOCUMENT_CHILD_WAIT_FAILED");
                break;
            }
        }
    }
    if (status != BC_OK) {
        (void)kill(-pid, SIGKILL);
        (void)kill(pid, SIGKILL);
    }
    if (!reaped)
        while (waitpid(pid, &wait_status, 0) < 0 && errno == EINTR) {
        }
    close(pipes[0]);
    if (status == BC_OK) {
        if (!WIFEXITED(wait_status))
            status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_CHILD_CRASHED");
        else if (WEXITSTATUS(wait_status) == 2)
            status = dp_error(e, BC_INVALID_INPUT, "DOCUMENT_SOURCE_INVALID");
        else if (WEXITSTATUS(wait_status) == 3)
            status = dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_CHILD_LIMIT");
        else if (WEXITSTATUS(wait_status) || !used)
            status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_CHILD_FAILED");
    }
    if (status == BC_OK)
        *output = (BcString){bytes, used, &bc_system_allocator};
    else
        bc_free(&bc_system_allocator, bytes);
    return status;
}
static BcStatus source_file(BcStringView source, int *out, BcError *e) {
    *out = memfd_create("carbon-document-source", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (*out < 0)
        return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOURCE_FD_UNAVAILABLE");
    size_t used = 0;
    while (used < source.len) {
        ssize_t n = write(*out, source.data + used, source.len - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOURCE_FD_FAILURE");
        used += (size_t)n;
    }
    if (fcntl(*out, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL))
        return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOURCE_SEAL_FAILED");
    return BC_OK;
}
static void request(const BcDocumentServerConfig *config, int client) {
    BcError e = {0};
    unsigned char header[DP_REQUEST_SIZE] = {0};
    BcDocumentKind kind = 0;
    BcDocumentLimits limits = bc_document_limits_default();
    char hash[65] = {0};
    size_t length = 0;
    double deadline = dp_clock() + 5;
    BcStatus status = dp_io(client, header, sizeof(header), false, deadline, config->stop, &e);
    if (status == BC_OK)
        status = dp_request(header, &kind, &length, &limits, hash, &e);
    deadline = dp_clock() + (double)limits.wall_seconds;
    char *bytes = NULL;
    int source_fd = -1;
    BcString output = {0};
    BcJson parsed = {0};
    if (status == BC_OK) {
        bytes = bc_alloc(&bc_system_allocator, length);
        if (!bytes)
            status = dp_error(&e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    if (status == BC_OK)
        status = dp_io(client, bytes, length, false, deadline, config->stop, &e);
    if (status == BC_OK)
        status = eof(client, deadline, config->stop, &e);
    char actual[65];
    if (status == BC_OK)
        status = bc_sha256(bytes, length, actual, &e);
    if (status == BC_OK && strcmp(actual, hash))
        status = dp_error(&e, BC_INVALID_INPUT, "DOCUMENT_SOURCE_HASH_MISMATCH");
    if (status == BC_OK)
        status = source_file((BcStringView){bytes, length}, &source_fd, &e);
    if (status == BC_OK)
        status = run_child(config, client, source_fd, kind, length, hash, &limits, &output, &e);
    if (status == BC_OK) {
        status = bc_json_parse(&bc_system_allocator, output.data, output.len, NULL, &parsed, &e);
        if (status == BC_OK)
            status = bc_document_validate(kind, (BcStringView){bytes, length}, hash, &limits,
                                          yyjson_doc_get_root(parsed.doc), &e);
        if (status != BC_OK && status != BC_OUT_OF_MEMORY && status != BC_CANCELLED)
            status = dp_error(&e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_HELPER_PROTOCOL_INVALID");
    }
    unsigned char response[DP_RESPONSE_SIZE] = {0};
    memcpy(response, "BCDOCR1\n", 8);
    uint32_t code = status == BC_OK               ? 0
                    : status == BC_INVALID_INPUT  ? 1
                    : status == BC_RESOURCE_LIMIT ? 2
                    : status == BC_CANCELLED      ? 4
                                                  : 3;
    dp_put32(response + 8, code);
    dp_put32(response + 12, status == BC_OK ? (uint32_t)output.len : 0);
    double send_deadline = dp_clock() + 5;
    BcError ignored = {0};
    BcStatus sent = dp_io(client, response, sizeof(response), true, send_deadline, NULL, &ignored);
    if (sent == BC_OK && status == BC_OK)
        (void)dp_io(client, output.data, output.len, true, send_deadline, config->stop, &ignored);
    bc_json_free(&parsed);
    bc_string_free(&output);
    if (source_fd >= 0)
        close(source_fd);
    bc_free(&bc_system_allocator, bytes);
}
BcStatus bc_document_parser_serve(const BcDocumentServerConfig *config, bool once, BcError *e) {
    if (!config || !executable(config->pdf_executable) || !executable(config->ifc_executable))
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_SERVICE_CONFIGURATION");
    BcStatus status = bc_document_parser_isolation(e);
    char path[108];
    int dir = -1, lock = -1, server = -1;
    bool bound = false;
    if (status == BC_OK)
        status = dp_socket_path(config->spool_root, path, &dir, e);
    if (status == BC_OK) {
        lock = openat(dir, ".service.lock", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
        struct stat st;
        if (lock < 0 || fstat(lock, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
            st.st_nlink != 1 || st.st_size || flock(lock, LOCK_EX | LOCK_NB))
            status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SERVICE_BUSY");
    }
    if (status == BC_OK) {
        struct stat st;
        if (!fstatat(dir, "parser.sock", &st, AT_SYMLINK_NOFOLLOW)) {
            if (!S_ISSOCK(st.st_mode) || st.st_uid != geteuid() || unlinkat(dir, "parser.sock", 0))
                status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SOCKET_PATH_INVALID");
        } else if (errno != ENOENT)
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOCKET_PATH_INVALID");
    }
    if (status == BC_OK) {
        server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (server < 0)
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOCKET_UNAVAILABLE");
    }
    if (status == BC_OK) {
        struct sockaddr_un address = {.sun_family = AF_UNIX};
        memcpy(address.sun_path, path, strlen(path) + 1);
        if (bind(server, (struct sockaddr *)&address, sizeof(address)))
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOCKET_BIND_FAILED");
        else
            bound = true;
        if (status == BC_OK && (fchmodat(dir, "parser.sock", 0600, 0) || listen(server, 8)))
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOCKET_BIND_FAILED");
    }
    while (status == BC_OK && !(config->stop && atomic_load(config->stop))) {
        struct pollfd p = {server, POLLIN, 0};
        int ready = poll(&p, 1, 100);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0) {
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOCKET_FAILURE");
            break;
        }
        if (!ready)
            continue;
        int client = accept4(server, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (client < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (client < 0) {
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_ACCEPT_FAILED");
            break;
        }
        struct ucred peer = {0};
        socklen_t size = sizeof(peer);
        if (!getsockopt(client, SOL_SOCKET, SO_PEERCRED, &peer, &size) && peer.uid == geteuid())
            request(config, client);
        close(client);
        if (once)
            break;
    }
    if (server >= 0)
        close(server);
    if (bound)
        (void)unlinkat(dir, "parser.sock", 0);
    if (lock >= 0)
        close(lock);
    if (dir >= 0)
        close(dir);
    return status;
}
