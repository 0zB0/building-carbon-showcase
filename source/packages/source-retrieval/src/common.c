#define _GNU_SOURCE
#include "internal.h"
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

BcStatus sf_error(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Bounded public source retrieval failed");
}
const char *sf_text(yyjson_val *value, const char *name) {
    yyjson_val *v = yyjson_obj_get(value, name);
    return yyjson_is_str(v) && !memchr(yyjson_get_str(v), 0, yyjson_get_len(v)) ? yyjson_get_str(v) : "";
}
BcSourceRetrievalLimits bc_source_retrieval_limits(void) {
    return (BcSourceRetrievalLimits){BC_SOURCE_MAX_BYTES, 20, NULL};
}
BcStatus sf_limits(const BcSourceRetrievalLimits *input, BcSourceRetrievalLimits *out, BcError *e) {
    *out = input ? *input : bc_source_retrieval_limits();
    if (!out->max_bytes || out->max_bytes > BC_SOURCE_MAX_BYTES || !out->wall_seconds ||
        out->wall_seconds > 20)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_LIMIT_CONFIGURATION");
    return BC_OK;
}
void bc_source_retrieval_result_free(BcSourceRetrievalResult *result) {
    if (!result)
        return;
    bc_string_free(&result->bytes);
    bc_json_free(&result->metadata);
    *result = (BcSourceRetrievalResult){0};
}
double sf_clock(void) {
    struct timespec now;
    return clock_gettime(CLOCK_MONOTONIC, &now) ? -1 : (double)now.tv_sec + (double)now.tv_nsec / 1000000000.;
}
BcStatus sf_url(const char *url, char normalized[2049], unsigned *port, bool *tls, BcError *e) {
    if (!url || !*url || strlen(url) > BC_SOURCE_MAX_URL_BYTES)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_URL_INVALID");
    for (const unsigned char *p = (const unsigned char *)url; *p; ++p)
        if (*p <= 32 || *p >= 127 || *p == '\\')
            return sf_error(e, BC_INVALID_INPUT, "SOURCE_URL_INVALID");
    CURLU *parsed = curl_url();
    if (!parsed)
        return sf_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    BcStatus st = curl_url_set(parsed, CURLUPART_URL, url, 0) == CURLUE_OK
                      ? BC_OK
                      : sf_error(e, BC_INVALID_INPUT, "SOURCE_URL_INVALID");
    char *scheme = NULL, *host = NULL, *part = NULL, *full = NULL;
    if (st == BC_OK && (curl_url_get(parsed, CURLUPART_SCHEME, &scheme, 0) ||
                        curl_url_get(parsed, CURLUPART_HOST, &host, 0) || !*host))
        st = sf_error(e, BC_INVALID_INPUT, "SOURCE_URL_INVALID");
    if (st == BC_OK && strcmp(scheme, "http") && strcmp(scheme, "https"))
        st = sf_error(e, BC_INVALID_INPUT, "SOURCE_PROTOCOL_FORBIDDEN");
    const CURLUPart forbidden[] = {CURLUPART_USER, CURLUPART_PASSWORD, CURLUPART_OPTIONS, CURLUPART_FRAGMENT,
                                   CURLUPART_ZONEID};
    for (size_t i = 0; st == BC_OK && i < sizeof(forbidden) / sizeof(forbidden[0]); ++i) {
        CURLUcode found = curl_url_get(parsed, forbidden[i], &part, 0);
        if (found == CURLUE_OK)
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_URL_CREDENTIAL_FRAGMENT_OR_ZONE_FORBIDDEN");
        curl_free(part);
        part = NULL;
    }
    if (st == BC_OK) {
        *tls = !strcmp(scheme, "https");
        *port = *tls ? 443u : 80u;
        CURLUcode found = curl_url_get(parsed, CURLUPART_PORT, &part, 0);
        if (found == CURLUE_OK && strcmp(part, *tls ? "443" : "80"))
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_PORT_FORBIDDEN");
        else if (found != CURLUE_OK && found != CURLUE_NO_PORT)
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_URL_INVALID");
    }
    if (st == BC_OK && (curl_url_get(parsed, CURLUPART_URL, &full, 0) || strlen(full) > 2048))
        st = sf_error(e, BC_INVALID_INPUT, "SOURCE_URL_INVALID");
    if (st == BC_OK)
        memcpy(normalized, full, strlen(full) + 1);
    curl_free(scheme);
    curl_free(host);
    curl_free(part);
    curl_free(full);
    curl_url_cleanup(parsed);
    return st;
}
BcStatus sf_io(int fd, void *data, size_t length, bool writing, double deadline, atomic_bool *stop,
               BcError *e) {
    size_t done = 0;
    unsigned char *bytes = data;
    while (done < length) {
        if (stop && atomic_load(stop))
            return sf_error(e, BC_CANCELLED, "SOURCE_RETRIEVAL_CANCELLED");
        double now = sf_clock();
        if (now < 0 || now >= deadline)
            return sf_error(e, BC_RESOURCE_LIMIT, "SOURCE_RETRIEVAL_TIMEOUT");
        struct pollfd p = {fd, writing ? POLLOUT : POLLIN, 0};
        int ready = poll(&p, 1, 50);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0)
            return sf_error(e, BC_STORAGE_FAILURE, "SOURCE_IPC_FAILURE");
        if (!ready)
            continue;
        ssize_t count = writing ? send(fd, bytes + done, length - done, MSG_NOSIGNAL)
                                : recv(fd, bytes + done, length - done, 0);
        if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (count <= 0)
            return sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_FETCHER_UNAVAILABLE");
        done += (size_t)count;
    }
    return BC_OK;
}
BcStatus sf_eof(int fd, double deadline, atomic_bool *stop, BcError *e) {
    for (;;) {
        if (stop && atomic_load(stop))
            return sf_error(e, BC_CANCELLED, "SOURCE_RETRIEVAL_CANCELLED");
        double now = sf_clock();
        if (now < 0 || now >= deadline)
            return sf_error(e, BC_RESOURCE_LIMIT, "SOURCE_RETRIEVAL_TIMEOUT");
        struct pollfd p = {fd, POLLIN, 0};
        int ready = poll(&p, 1, 50);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0)
            return sf_error(e, BC_STORAGE_FAILURE, "SOURCE_IPC_FAILURE");
        if (!ready)
            continue;
        unsigned char extra;
        ssize_t n = recv(fd, &extra, 1, 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (n == 0)
            return BC_OK;
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_IPC_TRAILING_BYTES");
    }
}
void sf_put32(unsigned char *p, uint32_t n) {
    p[0] = (unsigned char)(n >> 24);
    p[1] = (unsigned char)(n >> 16);
    p[2] = (unsigned char)(n >> 8);
    p[3] = (unsigned char)n;
}
uint32_t sf_get32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static void *allocate(void *a, size_t n) {
    return bc_alloc(a, n);
}
static void *resize(void *a, void *p, size_t old, size_t n) {
    return bc_resize(a, p, old, n);
}
static void release(void *a, void *p) {
    bc_free(a, p);
}
static yyjson_alc allocation(BcAllocator *a) {
    return (yyjson_alc){allocate, resize, release, a};
}
yyjson_mut_doc *sf_doc(BcAllocator *a) {
    yyjson_alc alc = allocation(a);
    return yyjson_mut_doc_new(&alc);
}
BcStatus sf_freeze(BcAllocator *a, yyjson_mut_doc *doc, BcJson *out, BcError *e) {
    yyjson_alc alc = allocation(a);
    size_t length = 0;
    char *bytes = yyjson_mut_write_opts(doc, 0, &alc, &length, NULL);
    if (!bytes)
        return sf_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    BcJsonLimits limits = {BC_SOURCE_METADATA_BYTES, 4096, 16, 4096, 16};
    BcStatus st = bc_json_parse(a, bytes, length, &limits, out, e);
    bc_free(a, bytes);
    return st;
}
BcStatus sf_metadata(BcAllocator *a, BcSchemaRegistry *schemas, const char *url, BcStringView bytes,
                     yyjson_val *meta, BcError *e) {
    (void)a;
    BcStatus st = bc_schema_validate(schemas, "source_rt", "Metadata", meta, e);
    char digest[65] = {0}, normalized[2049];
    unsigned port = 0;
    bool tls = false;
    if (st == BC_OK)
        st = bc_sha256(bytes.data, bytes.len, digest, e);
    if (st == BC_OK &&
        (strcmp(sf_text(meta, "requested_url"), url) || strcmp(sf_text(meta, "sha256"), digest)))
        st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_HASH_OR_URL_MISMATCH");
    BcStringView number = bc_json_number(yyjson_obj_get(meta, "byte_length"));
    size_t size = 0;
    if (st == BC_OK) {
        for (size_t i = 0; i < number.len; ++i) {
            unsigned char c = (unsigned char)number.data[i];
            if (c < '0' || c > '9' || size > (BC_SOURCE_MAX_BYTES - (size_t)(c - '0')) / 10) {
                st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_LENGTH_MISMATCH");
                break;
            }
            size = size * 10 + (size_t)(c - '0');
        }
        if (st == BC_OK && (!number.len || size != bytes.len))
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_LENGTH_MISMATCH");
    }
    if (st == BC_OK)
        st = sf_url(url, normalized, &port, &tls, e);
    yyjson_val *hops = yyjson_obj_get(meta, "hops");
    bool was_tls = tls;
    for (size_t i = 0; st == BC_OK && i < yyjson_arr_size(hops); ++i) {
        yyjson_val *hop = yyjson_arr_get(hops, i);
        char current[2049];
        bool next_tls = false;
        st = sf_url(sf_text(hop, "url"), current, &port, &next_tls, e);
        if (st == BC_OK &&
            (strcmp(current, normalized) || !sf_public_ip(sf_text(hop, "peer_ip")) || (was_tls && !next_tls)))
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_HOP_MISMATCH");
        bool last = i + 1 == yyjson_arr_size(hops);
        BcStringView code = bc_json_number(yyjson_obj_get(hop, "response_status"));
        if (st == BC_OK && last &&
            (code.len != 3 || memcmp(code.data, "200", 3) ||
             !yyjson_is_null(yyjson_obj_get(hop, "redirect_to")) ||
             strcmp(current, sf_text(meta, "final_url"))))
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_FINAL_HOP_MISMATCH");
        if (st == BC_OK && !last) {
            if (code.len != 3 || code.data[0] != '3')
                st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_REDIRECT_MISMATCH");
            else
                st = sf_url(sf_text(hop, "redirect_to"), normalized, &port, &tls, e);
            if (st == BC_OK && next_tls && !tls)
                st = sf_error(e, BC_INVALID_INPUT, "SOURCE_REDIRECT_DOWNGRADE_FORBIDDEN");
        }
        was_tls = next_tls;
    }
    return st;
}
BcStatus sf_socket_path(const char *root, char path[108], int *directory, BcError *e) {
    *directory = -1;
    if (!root || root[0] != '/' || strlen(root) > 90 || strstr(root, "/../") || strstr(root, "/./"))
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_SPOOL_CONFIGURATION");
    int dir = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    struct stat meta;
    if (dir < 0 || fstat(dir, &meta) || !S_ISDIR(meta.st_mode) || meta.st_uid != geteuid() ||
        (meta.st_mode & 0777) != 0700) {
        if (dir >= 0)
            close(dir);
        return sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_SPOOL_UNAVAILABLE");
    }
    int n = snprintf(path, 108, "%s/fetch.sock", root);
    if (n < 0 || n >= 108) {
        close(dir);
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_SPOOL_CONFIGURATION");
    }
    *directory = dir;
    return BC_OK;
}
