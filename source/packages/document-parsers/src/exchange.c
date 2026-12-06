#define _GNU_SOURCE
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

BcStatus bc_document_extract(BcAllocator *a, const BcDocumentParserConfig *config, BcDocumentKind kind,
                             BcStringView source, const char *expected, const BcDocumentLimits *provided,
                             BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!a || !config || !out || !source.data || !source.len || !dp_hash(expected) ||
        (kind != BC_DOCUMENT_PDF && kind != BC_DOCUMENT_IFC))
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_ARGUMENT_INVALID");
    BcDocumentLimits limits;
    BcStatus status = dp_limits(provided, &limits, e);
    if (status == BC_OK && source.len > limits.max_input_bytes)
        status = dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_INPUT_LIMIT");
    char hash[65];
    if (status == BC_OK)
        status = bc_sha256(source.data, source.len, hash, e);
    if (status == BC_OK && strcmp(hash, expected))
        status = dp_error(e, BC_INVALID_INPUT, "DOCUMENT_SOURCE_HASH_MISMATCH");
    if (status == BC_OK && limits.stop && atomic_load(limits.stop))
        status = dp_error(e, BC_CANCELLED, "DOCUMENT_CANCELLED");
    char path[108];
    int dir = -1, fd = -1;
    if (status == BC_OK)
        status = dp_socket_path(config->spool_root, path, &dir, e);
    struct stat st;
    if (status == BC_OK && (fstatat(dir, "parser.sock", &st, AT_SYMLINK_NOFOLLOW) || !S_ISSOCK(st.st_mode) ||
                            st.st_uid != geteuid()))
        status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_PARSER_UNAVAILABLE");
    if (status == BC_OK) {
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0)
            status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_SOCKET_UNAVAILABLE");
    }
    double deadline = dp_clock() + (double)limits.wall_seconds;
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    if (status == BC_OK) {
        memcpy(address.sun_path, path, strlen(path) + 1);
        int connected = connect(fd, (struct sockaddr *)&address, sizeof(address));
        if (connected && errno != EINPROGRESS)
            status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_PARSER_UNAVAILABLE");
        if (status == BC_OK && connected) {
            struct pollfd p = {fd, POLLOUT, 0};
            int ready = poll(&p, 1, 1000), error = 0;
            socklen_t size = sizeof(error);
            if (ready <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) || error)
                status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_PARSER_UNAVAILABLE");
        }
    }
    struct ucred peer = {0};
    socklen_t peer_size = sizeof(peer);
    if (status == BC_OK && (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &peer_size) ||
                            peer.uid != geteuid()))
        status = dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_PEER_INVALID");
    unsigned char request[DP_REQUEST_SIZE] = {0}, response[DP_RESPONSE_SIZE] = {0};
    memcpy(request, "BCDOCV1\n", 8);
    dp_put32(request + 8, (uint32_t)kind);
    dp_put32(request + 12, (uint32_t)source.len);
    dp_put32(request + 16, (uint32_t)limits.max_pages);
    dp_put32(request + 20, (uint32_t)limits.max_records);
    dp_put32(request + 24, (uint32_t)limits.max_text_bytes);
    dp_put32(request + 28, limits.wall_seconds);
    memcpy(request + 32, expected, 64);
    if (status == BC_OK)
        status = dp_io(fd, request, sizeof(request), true, deadline, limits.stop, e);
    if (status == BC_OK)
        status = dp_io(fd, (void *)source.data, source.len, true, deadline, limits.stop, e);
    if (status == BC_OK && shutdown(fd, SHUT_WR))
        status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_IPC_FAILURE");
    if (status == BC_OK)
        status = dp_io(fd, response, sizeof(response), false, deadline, limits.stop, e);
    size_t length = 0;
    if (status == BC_OK) {
        uint32_t code = dp_get32(response + 8);
        length = dp_get32(response + 12);
        if (memcmp(response, "BCDOCR1\n", 8) || code > 4 || (!code && !length) || (code && length))
            status = dp_error(e, BC_INVALID_INPUT, "DOCUMENT_RESPONSE_INVALID");
        else if (code)
            status = dp_error(e,
                              code == 1   ? BC_INVALID_INPUT
                              : code == 2 ? BC_RESOURCE_LIMIT
                              : code == 4 ? BC_CANCELLED
                                          : BC_CAPABILITY_UNAVAILABLE,
                              code == 1   ? "DOCUMENT_SOURCE_INVALID"
                              : code == 2 ? "DOCUMENT_CHILD_LIMIT"
                              : code == 4 ? "DOCUMENT_CANCELLED"
                                          : "DOCUMENT_CHILD_FAILED");
        else if (length > limits.max_output_bytes)
            status = dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_OUTPUT_LIMIT");
    }
    char *bytes = NULL;
    if (status == BC_OK) {
        bytes = bc_alloc(a, length);
        if (!bytes)
            status = dp_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    if (status == BC_OK)
        status = dp_io(fd, bytes, length, false, deadline, limits.stop, e);
    if (status == BC_OK) {
        while (true) {
            if (limits.stop && atomic_load(limits.stop)) {
                status = dp_error(e, BC_CANCELLED, "DOCUMENT_CANCELLED");
                break;
            }
            double now = dp_clock();
            if (now < 0 || now >= deadline) {
                status = dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_TIMEOUT");
                break;
            }
            char trailing;
            ssize_t n = recv(fd, &trailing, 1, MSG_DONTWAIT);
            if (!n)
                break;
            if (n > 0) {
                status = dp_error(e, BC_INVALID_INPUT, "DOCUMENT_TRAILING_OUTPUT");
                break;
            }
            if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
                status = dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_IPC_FAILURE");
                break;
            }
            struct pollfd p = {fd, POLLIN, 0};
            (void)poll(&p, 1, 50);
        }
    }
    if (status == BC_OK)
        status = bc_json_parse(a, bytes, length, NULL, out, e);
    if (status == BC_OK)
        status = dp_validate(a, kind, source, expected, &limits, yyjson_doc_get_root(out->doc), e);
    if (status != BC_OK)
        bc_json_free(out);
    bc_free(a, bytes);
    if (fd >= 0)
        close(fd);
    if (dir >= 0)
        close(dir);
    return status;
}
