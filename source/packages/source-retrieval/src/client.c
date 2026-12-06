#define _GNU_SOURCE
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static BcStatus remote_error(uint32_t code, const char *detail, size_t length, BcError *e) {
    if (!length || length > 64)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_IPC_RESPONSE_INVALID");
    for (size_t i = 0; i < length; ++i)
        if (!((detail[i] >= 'A' && detail[i] <= 'Z') || (detail[i] >= '0' && detail[i] <= '9') ||
              detail[i] == '_'))
            return sf_error(e, BC_INVALID_INPUT, "SOURCE_IPC_RESPONSE_INVALID");
    const BcStatus mapping[] = {BC_OK,        BC_INVALID_INPUT, BC_RESOURCE_LIMIT, BC_CAPABILITY_UNAVAILABLE,
                                BC_CANCELLED, BC_OUT_OF_MEMORY, BC_STORAGE_FAILURE};
    if (code < 1 || code > 6)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_IPC_RESPONSE_INVALID");
    char value[65];
    memcpy(value, detail, length);
    value[length] = 0;
    return sf_error(e, mapping[code], value);
}
static BcStatus retrieve_once(BcAllocator *a, BcSchemaRegistry *schemas,
                              const BcSourceRetrievalConfig *config, const char *url,
                              const BcSourceRetrievalLimits *provided, double deadline,
                              BcSourceRetrievalResult *out, BcError *e) {
    if (out)
        *out = (BcSourceRetrievalResult){0};
    if (!a || !schemas || !config || !out)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_ARGUMENT");
    BcSourceRetrievalLimits limits = {0};
    BcStatus st = sf_limits(provided, &limits, e);
    char normalized[2049], path[108];
    unsigned port = 0;
    bool tls = false;
    if (st == BC_OK)
        st = sf_url(url, normalized, &port, &tls, e);
    if (st == BC_OK && limits.stop && atomic_load(limits.stop))
        st = sf_error(e, BC_CANCELLED, "SOURCE_RETRIEVAL_CANCELLED");
    int directory = -1, fd = -1;
    if (st == BC_OK)
        st = sf_socket_path(config->spool_root, path, &directory, e);
    struct stat socket_info;
    if (st == BC_OK && (fstatat(directory, "fetch.sock", &socket_info, AT_SYMLINK_NOFOLLOW) ||
                        !S_ISSOCK(socket_info.st_mode) || socket_info.st_uid != geteuid() ||
                        (socket_info.st_mode & 0777) != 0600))
        st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_UNAVAILABLE");
    if (st == BC_OK) {
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0)
            st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_UNAVAILABLE");
    }
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    if (st == BC_OK) {
        memcpy(address.sun_path, path, strlen(path) + 1);
        int connected = connect(fd, (struct sockaddr *)&address, sizeof(address));
        if (connected && errno != EINPROGRESS)
            st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_UNAVAILABLE");
        if (st == BC_OK && connected) {
            struct pollfd p = {fd, POLLOUT, 0};
            int ready = poll(&p, 1, 500), error = 0;
            socklen_t size = sizeof(error);
            if (ready <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) || error)
                st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_UNAVAILABLE");
        }
    }
    struct ucred peer = {0};
    socklen_t peer_length = sizeof(peer);
    if (st == BC_OK &&
        (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &peer_length) || peer.uid != geteuid()))
        st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_PEER_INVALID");
    unsigned char request[SF_REQUEST_SIZE] = {0}, response[SF_RESPONSE_SIZE] = {0};
    memcpy(request, "BCSRCQ1\n", 8);
    if (st == BC_OK) {
        sf_put32(request + 8, (uint32_t)strlen(url));
        sf_put32(request + 12, (uint32_t)limits.max_bytes);
        sf_put32(request + 16, limits.wall_seconds);
        st = sf_io(fd, request, sizeof(request), true, deadline, limits.stop, e);
    }
    if (st == BC_OK)
        st = sf_io(fd, (void *)url, strlen(url), true, deadline, limits.stop, e);
    if (st == BC_OK && shutdown(fd, SHUT_WR))
        st = sf_error(e, BC_STORAGE_FAILURE, "SOURCE_IPC_FAILURE");
    if (st == BC_OK)
        st = sf_io(fd, response, sizeof(response), false, deadline, limits.stop, e);
    size_t metadata_length = 0, body_length = 0;
    uint32_t code = 0;
    if (st == BC_OK) {
        code = sf_get32(response + 8);
        metadata_length = sf_get32(response + 12);
        body_length = sf_get32(response + 16);
        if (memcmp(response, "BCSRCR1\n", 8) || code > 6 || !metadata_length ||
            metadata_length > BC_SOURCE_METADATA_BYTES ||
            (!code && (!body_length || body_length > limits.max_bytes)) ||
            (code && (body_length || metadata_length > 64)))
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_IPC_RESPONSE_INVALID");
    }
    char *metadata = NULL;
    if (st == BC_OK) {
        metadata = bc_alloc(a, metadata_length);
        if (!metadata)
            st = sf_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    if (st == BC_OK)
        st = sf_io(fd, metadata, metadata_length, false, deadline, limits.stop, e);
    if (st == BC_OK && code) {
        st = sf_eof(fd, deadline, limits.stop, e);
        if (st == BC_OK)
            st = remote_error(code, metadata, metadata_length, e);
    }
    if (st == BC_OK) {
        out->bytes = (BcString){bc_alloc(a, body_length), body_length, a};
        if (!out->bytes.data)
            st = sf_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    if (st == BC_OK)
        st = sf_io(fd, out->bytes.data, body_length, false, deadline, limits.stop, e);
    if (st == BC_OK)
        st = sf_eof(fd, deadline, limits.stop, e);
    BcJsonLimits json_limits = {BC_SOURCE_METADATA_BYTES, 4096, 16, 4096, 16};
    if (st == BC_OK)
        st = bc_json_parse(a, metadata, metadata_length, &json_limits, &out->metadata, e);
    if (st == BC_OK)
        st = sf_metadata(a, schemas, url, (BcStringView){out->bytes.data, out->bytes.len},
                         yyjson_doc_get_root(out->metadata.doc), e);
    if (fd >= 0)
        close(fd);
    if (directory >= 0)
        close(directory);
    bc_free(a, metadata);
    if (st != BC_OK)
        bc_source_retrieval_result_free(out);
    return st;
}
BcStatus bc_source_retrieve(BcAllocator *a, BcSchemaRegistry *schemas, const BcSourceRetrievalConfig *config,
                            const char *url, const BcSourceRetrievalLimits *provided,
                            BcSourceRetrievalResult *out, BcError *e) {
    if (out)
        *out = (BcSourceRetrievalResult){0};
    if (!a || !schemas || !config || !out)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_ARGUMENT");
    BcSourceRetrievalLimits limits = {0};
    BcStatus st = sf_limits(provided, &limits, e);
    double began = sf_clock(), deadline = began + (double)limits.wall_seconds;
    if (st == BC_OK && began < 0)
        st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CLOCK_UNAVAILABLE");
    while (st == BC_OK) {
        if (limits.stop && atomic_load(limits.stop))
            return sf_error(e, BC_CANCELLED, "SOURCE_RETRIEVAL_CANCELLED");
        double now = sf_clock(), remaining = deadline - now;
        if (now < 0)
            return sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CLOCK_UNAVAILABLE");
        if (remaining <= 0)
            return sf_error(e, BC_RESOURCE_LIMIT, "SOURCE_RETRIEVAL_TIMEOUT");
        unsigned seconds = (unsigned)remaining;
        if ((double)seconds < remaining)
            ++seconds;
        BcSourceRetrievalLimits attempt = limits;
        attempt.wall_seconds = seconds;
        BcError detail = {0};
        st = retrieve_once(a, schemas, config, url, &attempt, deadline, out, &detail);
        /* This status is retryable only after same-UID peer authentication,
         * exact bounded error framing and EOF. No URL was fetched by BUSY.
         * Protocol/reset/upstream errors never enter this branch. */
        if (st != BC_CAPABILITY_UNAVAILABLE || strcmp(detail.code, "SOURCE_FETCHER_BUSY")) {
            if (e)
                *e = detail;
            return st;
        }
        if (poll(NULL, 0, 20) < 0 && errno != EINTR)
            return sf_error(e, BC_STORAGE_FAILURE, "SOURCE_IPC_FAILURE");
        st = BC_OK;
    }
    return st;
}
