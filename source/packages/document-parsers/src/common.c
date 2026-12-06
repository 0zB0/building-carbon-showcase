#define _GNU_SOURCE
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

BcStatus dp_error(BcError *e, BcStatus s, const char *code) {
    return bc_error(e, s, code, "", "Native document extraction failed");
}
BcDocumentLimits bc_document_limits_default(void) {
    return (BcDocumentLimits){BC_DOCUMENT_INPUT_BYTES,
                              BC_DOCUMENT_OUTPUT_BYTES,
                              BC_DOCUMENT_MAX_PAGES,
                              BC_DOCUMENT_MAX_RECORDS,
                              BC_DOCUMENT_TEXT_BYTES,
                              30,
                              NULL};
}
BcStatus dp_limits(const BcDocumentLimits *provided, BcDocumentLimits *out, BcError *e) {
    *out = provided ? *provided : bc_document_limits_default();
    if (!out->max_input_bytes || out->max_input_bytes > BC_DOCUMENT_INPUT_BYTES || !out->max_output_bytes ||
        out->max_output_bytes > BC_DOCUMENT_OUTPUT_BYTES || !out->max_pages ||
        out->max_pages > BC_DOCUMENT_MAX_PAGES || !out->max_records ||
        out->max_records > BC_DOCUMENT_MAX_RECORDS || !out->max_text_bytes ||
        out->max_text_bytes > BC_DOCUMENT_TEXT_BYTES || !out->wall_seconds || out->wall_seconds > 60)
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_LIMIT_CONFIGURATION");
    return BC_OK;
}
bool dp_hash(const char *s) {
    if (!s || strlen(s) != 64)
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    return true;
}
double dp_clock(void) {
    struct timespec t;
    return clock_gettime(CLOCK_MONOTONIC, &t) ? -1 : (double)t.tv_sec + (double)t.tv_nsec / 1000000000.;
}
BcStatus dp_io(int fd, void *data, size_t length, bool writing, double deadline, atomic_bool *stop,
               BcError *e) {
    unsigned char *p = data;
    size_t done = 0;
    while (done < length) {
        if (stop && atomic_load(stop))
            return dp_error(e, BC_CANCELLED, "DOCUMENT_CANCELLED");
        double now = dp_clock();
        if (now < 0 || now >= deadline)
            return dp_error(e, BC_RESOURCE_LIMIT, "DOCUMENT_TIMEOUT");
        struct pollfd poller = {fd, writing ? POLLOUT : POLLIN, 0};
        int ready = poll(&poller, 1, 50);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0)
            return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_IPC_FAILURE");
        if (!ready)
            continue;
        ssize_t n =
            writing ? send(fd, p + done, length - done, MSG_NOSIGNAL) : recv(fd, p + done, length - done, 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (n <= 0)
            return dp_error(e, BC_STORAGE_FAILURE, "DOCUMENT_IPC_CLOSED");
        done += (size_t)n;
    }
    return BC_OK;
}
void dp_put32(unsigned char *p, uint32_t n) {
    p[0] = (unsigned char)(n >> 24);
    p[1] = (unsigned char)(n >> 16);
    p[2] = (unsigned char)(n >> 8);
    p[3] = (unsigned char)n;
}
uint32_t dp_get32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
BcStatus dp_request(const unsigned char b[DP_REQUEST_SIZE], BcDocumentKind *kind, size_t *length,
                    BcDocumentLimits *limits, char hash[65], BcError *e) {
    if (memcmp(b, "BCDOCV1\n", 8))
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_PROTOCOL_INVALID");
    uint32_t k = dp_get32(b + 8);
    if (k != BC_DOCUMENT_PDF && k != BC_DOCUMENT_IFC)
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_KIND_INVALID");
    *kind = (BcDocumentKind)k;
    *length = (size_t)dp_get32(b + 12);
    *limits = bc_document_limits_default();
    limits->max_pages = dp_get32(b + 16);
    limits->max_records = dp_get32(b + 20);
    limits->max_text_bytes = dp_get32(b + 24);
    limits->wall_seconds = dp_get32(b + 28);
    memcpy(hash, b + 32, 64);
    hash[64] = 0;
    BcStatus status = dp_limits(limits, limits, e);
    if (status == BC_OK && (!*length || *length > BC_DOCUMENT_INPUT_BYTES || !dp_hash(hash)))
        status = dp_error(e, BC_INVALID_INPUT, "DOCUMENT_REQUEST_INVALID");
    return status;
}
BcStatus dp_socket_path(const char *root, char path[108], int *dir, BcError *e) {
    *dir = -1;
    if (!root || *root != '/' || strlen(root) > 85)
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_SPOOL_INVALID");
    int fd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 077) != 0) {
        if (fd >= 0)
            close(fd);
        return dp_error(e, BC_CAPABILITY_UNAVAILABLE, "DOCUMENT_SPOOL_UNAVAILABLE");
    }
    int n = snprintf(path, 108, "%s/parser.sock", root);
    if (n < 0 || n >= 108) {
        close(fd);
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_SPOOL_INVALID");
    }
    *dir = fd;
    return BC_OK;
}
