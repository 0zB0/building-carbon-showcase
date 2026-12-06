#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <arpa/inet.h>
#include <curl/curl.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    BcAllocator *allocator;
    BcSourceRetrievalLimits limits;
    BcStatus status;
    BcError *error;
    char *bytes;
    size_t used, capacity, headers, received;
    unsigned port, locations;
    bool length_seen;
    size_t declared_length;
    char media_type[256], content_type[256];
    double deadline;
} Transfer;
typedef struct {
    char url[2049], peer[64], redirect[2049];
    long status;
} Hop;
static bool problem(Transfer *t, BcStatus status, const char *code) {
    if (t->status == BC_OK)
        t->status = sf_error(t->error, status, code);
    return false;
}
static curl_socket_t open_socket(void *context, curlsocktype purpose, struct curl_sockaddr *address) {
    Transfer *t = context;
    if (t->status != BC_OK)
        return CURL_SOCKET_BAD;
    if (purpose != CURLSOCKTYPE_IPCXN || !sf_public_address(&address->addr, (socklen_t)address->addrlen)) {
        (void)problem(t, BC_INVALID_INPUT, "SOURCE_NETWORK_TARGET_FORBIDDEN");
        return CURL_SOCKET_BAD;
    }
    unsigned port = address->family == AF_INET ? ntohs(((struct sockaddr_in *)&address->addr)->sin_port)
                                               : ntohs(((struct sockaddr_in6 *)&address->addr)->sin6_port);
    if (port != t->port) {
        (void)problem(t, BC_INVALID_INPUT, "SOURCE_NETWORK_PORT_FORBIDDEN");
        return CURL_SOCKET_BAD;
    }
    int fd = socket(address->family, address->socktype | SOCK_CLOEXEC, address->protocol);
    /* A host without IPv6 may still have a valid public IPv4 alternative.
     * OS socket failure does not erase a policy rejection or poison fallback. */
    return fd;
}
static size_t body(char *data, size_t size, size_t count, void *context) {
    Transfer *t = context;
    size_t n = 0;
    if (!bc_size_multiply(size, count, &n) || n > t->limits.max_bytes - t->used ||
        n > t->limits.max_bytes - t->received) {
        (void)problem(t, BC_RESOURCE_LIMIT, "SOURCE_RESPONSE_SIZE_LIMIT");
        return 0;
    }
    if (t->status != BC_OK)
        return 0;
    if (t->limits.stop && atomic_load(t->limits.stop)) {
        (void)problem(t, BC_CANCELLED, "SOURCE_RETRIEVAL_CANCELLED");
        return 0;
    }
    size_t needed = t->used + n;
    if (needed > t->capacity) {
        size_t next = t->capacity ? t->capacity : 4096;
        while (next < needed)
            next = next > t->limits.max_bytes / 2 ? t->limits.max_bytes : next * 2;
        if (next > t->limits.max_bytes)
            next = t->limits.max_bytes;
        char *replacement = bc_resize(t->allocator, t->bytes, t->capacity, next);
        if (!replacement) {
            (void)problem(t, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
            return 0;
        }
        t->bytes = replacement;
        t->capacity = next;
    }
    if (n)
        memcpy(t->bytes + t->used, data, n);
    t->used += n;
    t->received += n;
    return n;
}
static size_t header(char *data, size_t size, size_t count, void *context) {
    Transfer *t = context;
    size_t n = 0;
    if (!bc_size_multiply(size, count, &n) || n > 8192 || n > 65536 - t->headers) {
        (void)problem(t, BC_RESOURCE_LIMIT, "SOURCE_RESPONSE_HEADER_LIMIT");
        return 0;
    }
    t->headers += n;
    for (size_t i = 0; i < n; ++i)
        if (!data[i] ||
            ((unsigned char)data[i] < 32 && data[i] != '\r' && data[i] != '\n' && data[i] != '\t')) {
            (void)problem(t, BC_INVALID_INPUT, "SOURCE_RESPONSE_HEADER_INVALID");
            return 0;
        }
    if (n >= 5 && !memcmp(data, "HTTP/", 5)) {
        t->locations = 0;
        t->length_seen = false;
        t->declared_length = 0;
        t->media_type[0] = 0;
        t->content_type[0] = 0;
        return n;
    }
    const char *colon = memchr(data, ':', n);
    if (!colon)
        return n;
    size_t key = (size_t)(colon - data), start = key + 1, end = n;
    while (start < end && (data[start] == ' ' || data[start] == '\t'))
        ++start;
    while (end > start &&
           (data[end - 1] == '\r' || data[end - 1] == '\n' || data[end - 1] == ' ' || data[end - 1] == '\t'))
        --end;
    size_t length = end - start;
    if (key == 8 && !strncasecmp(data, "location", 8)) {
        if (++t->locations != 1 || !length || length > 2048) {
            (void)problem(t, BC_INVALID_INPUT, "SOURCE_REDIRECT_HEADER_INVALID");
            return 0;
        }
    } else if (key == 14 && !strncasecmp(data, "content-length", 14)) {
        size_t value = 0;
        if (!length) {
            (void)problem(t, BC_INVALID_INPUT, "SOURCE_RESPONSE_LENGTH_INVALID");
            return 0;
        }
        for (size_t i = start; i < end; ++i) {
            unsigned char c = (unsigned char)data[i];
            if (c < '0' || c > '9' || value > t->limits.max_bytes / 10 ||
                (value == t->limits.max_bytes / 10 && (size_t)(c - '0') > t->limits.max_bytes % 10)) {
                (void)problem(t, BC_RESOURCE_LIMIT, "SOURCE_RESPONSE_SIZE_LIMIT");
                return 0;
            }
            value = value * 10 + (size_t)(c - '0');
        }
        if (t->length_seen && value != t->declared_length) {
            (void)problem(t, BC_INVALID_INPUT, "SOURCE_RESPONSE_LENGTH_INVALID");
            return 0;
        }
        t->length_seen = true;
        t->declared_length = value;
    } else if (key == 16 && !strncasecmp(data, "content-encoding", 16)) {
        if (length != 8 || strncasecmp(data + start, "identity", 8)) {
            (void)problem(t, BC_INVALID_INPUT, "SOURCE_COMPRESSED_HTTP_ENCODING_FORBIDDEN");
            return 0;
        }
    } else if (key == 12 && !strncasecmp(data, "content-type", 12)) {
        if (t->media_type[0] || !length || length > 255) {
            (void)problem(t, BC_INVALID_INPUT, "SOURCE_RESPONSE_MEDIA_TYPE_INVALID");
            return 0;
        }
        memcpy(t->content_type, data + start, length);
        t->content_type[length] = 0;
        size_t used = 0;
        while (start < end && data[start] != ';' && data[start] != ' ' && data[start] != '\t') {
            unsigned char c = (unsigned char)data[start++];
            if (c < 33 || c > 126) {
                (void)problem(t, BC_INVALID_INPUT, "SOURCE_RESPONSE_MEDIA_TYPE_INVALID");
                return 0;
            }
            t->media_type[used++] = (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
        }
        t->media_type[used] = 0;
        if (!used || !strchr(t->media_type, '/')) {
            (void)problem(t, BC_INVALID_INPUT, "SOURCE_RESPONSE_MEDIA_TYPE_INVALID");
            return 0;
        }
    }
    return t->status == BC_OK ? n : 0;
}
static int progress(void *context, curl_off_t total, curl_off_t now, curl_off_t upload_total,
                    curl_off_t upload_now) {
    (void)total;
    (void)now;
    (void)upload_total;
    (void)upload_now;
    Transfer *t = context;
    if (t->limits.stop && atomic_load(t->limits.stop))
        return problem(t, BC_CANCELLED, "SOURCE_RETRIEVAL_CANCELLED") ? 0 : 1;
    double clock = sf_clock();
    if (clock < 0 || clock >= t->deadline)
        return problem(t, BC_RESOURCE_LIMIT, "SOURCE_RETRIEVAL_TIMEOUT") ? 0 : 1;
    return t->status == BC_OK ? 0 : 1;
}
static bool put(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, const char *value) {
    return yyjson_mut_obj_add_strcpy(d, v, key, value);
}
static BcStatus metadata(BcAllocator *a, BcSchemaRegistry *schemas, const char *url, Transfer *transfer,
                         Hop hops[4], size_t count, BcSourceRetrievalResult *out, BcError *e) {
    char sha[65], now[32];
    time_t stamp = time(NULL);
    struct tm utc;
    BcStatus st = bc_sha256(transfer->bytes, transfer->used, sha, e);
    if (st == BC_OK && (stamp == (time_t)-1 || !gmtime_r(&stamp, &utc) ||
                        strftime(now, sizeof(now), "%Y-%m-%dT%H:%M:%SZ", &utc) != 20))
        st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CLOCK_UNAVAILABLE");
    yyjson_mut_doc *d = st == BC_OK ? sf_doc(a) : NULL;
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *list = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && list && put(d, root, "format", "building-carbon-public-source-retrieval-v1") &&
              put(d, root, "engine_revision", "building-carbon-source-retrieval/1.0.0") &&
              put(d, root, "network_policy_revision", "public-unicast-http-2025-10-09/v1") &&
              put(d, root, "libcurl_version", curl_version_info(CURLVERSION_NOW)->version) &&
              put(d, root, "requested_url", url) && put(d, root, "final_url", hops[count - 1].url) &&
              put(d, root, "retrieved_at", now) &&
              put(d, root, "media_type",
                  transfer->media_type[0] ? transfer->media_type : "application/octet-stream") &&
              yyjson_mut_obj_add_val(d, root, "content_type",
                                     transfer->content_type[0] ? yyjson_mut_strcpy(d, transfer->content_type)
                                                               : yyjson_mut_null(d)) &&
              put(d, root, "sha256", sha) &&
              yyjson_mut_obj_add_uint(d, root, "byte_length", transfer->used) &&
              yyjson_mut_obj_add_val(d, root, "hops", list);
    for (size_t i = 0; ok && i < count; ++i) {
        yyjson_mut_val *hop = yyjson_mut_obj(d);
        ok = hop && put(d, hop, "url", hops[i].url) && put(d, hop, "peer_ip", hops[i].peer) &&
             yyjson_mut_obj_add_uint(d, hop, "response_status", (uint64_t)hops[i].status) &&
             yyjson_mut_obj_add_val(d, hop, "redirect_to",
                                    hops[i].redirect[0] ? yyjson_mut_strcpy(d, hops[i].redirect)
                                                        : yyjson_mut_null(d)) &&
             yyjson_mut_arr_append(list, hop);
    }
    if (d)
        yyjson_mut_doc_set_root(d, root);
    if (st == BC_OK)
        st = ok ? sf_freeze(a, d, &out->metadata, e) : sf_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = sf_metadata(a, schemas, url, (BcStringView){transfer->bytes, transfer->used},
                         yyjson_doc_get_root(out->metadata.doc), e);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus sf_fetch(BcAllocator *a, BcSchemaRegistry *schemas, const char *url,
                  const BcSourceRetrievalLimits *provided, BcSourceRetrievalResult *out, BcError *e) {
    if (out)
        *out = (BcSourceRetrievalResult){0};
    if (!a || !schemas || !out)
        return sf_error(e, BC_INVALID_INPUT, "SOURCE_RETRIEVAL_ARGUMENT");
    Transfer t = {.allocator = a, .error = e};
    BcStatus st = sf_limits(provided, &t.limits, e);
    char current[2049];
    bool tls = false;
    if (st == BC_OK)
        st = sf_url(url, current, &t.port, &tls, e);
    double clock = sf_clock();
    t.deadline = clock + (double)t.limits.wall_seconds;
    if (st == BC_OK && clock < 0)
        st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CLOCK_UNAVAILABLE");
    Hop hops[4] = {0};
    size_t count = 0;
    for (; st == BC_OK && count < 4; ++count) {
        CURL *curl = curl_easy_init();
        if (!curl) {
            st = sf_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
            break;
        }
        t.used = 0;
        t.headers = 0;
        t.locations = 0;
        t.media_type[0] = 0;
        t.content_type[0] = 0;
        t.length_seen = false;
        t.status = BC_OK;
        memcpy(hops[count].url, current, strlen(current) + 1);
        long milliseconds = (long)((t.deadline - sf_clock()) * 1000.);
        if (milliseconds < 1) {
            curl_easy_cleanup(curl);
            st = sf_error(e, BC_RESOURCE_LIMIT, "SOURCE_RETRIEVAL_TIMEOUT");
            break;
        }
#define SET(option, value)                                                                                   \
    do {                                                                                                     \
        if (curl_easy_setopt(curl, option, value) != CURLE_OK) {                                             \
            st = sf_error(e, BC_CAPABILITY_UNAVAILABLE, "SOURCE_CURL_CONFIGURATION");                        \
            goto transfer_done;                                                                              \
        }                                                                                                    \
    } while (0)
        SET(CURLOPT_URL, current);
        SET(CURLOPT_PROTOCOLS_STR, "http,https");
        SET(CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
        SET(CURLOPT_FOLLOWLOCATION, 0L);
        SET(CURLOPT_MAXREDIRS, 0L);
        SET(CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
        SET(CURLOPT_PROXY, "");
        SET(CURLOPT_NOPROXY, "*");
        SET(CURLOPT_NETRC, (long)CURL_NETRC_IGNORED);
        SET(CURLOPT_HTTPAUTH, (long)CURLAUTH_NONE);
        SET(CURLOPT_UNRESTRICTED_AUTH, 0L);
        SET(CURLOPT_AUTOREFERER, 0L);
        SET(CURLOPT_ACCEPT_ENCODING, "identity");
        SET(CURLOPT_HTTP_CONTENT_DECODING, 0L);
        SET(CURLOPT_HTTP09_ALLOWED, 0L);
        SET(CURLOPT_USERAGENT, "BuildingCarbon/0.2 public-source-retrieval");
        SET(CURLOPT_SSL_VERIFYPEER, 1L);
        SET(CURLOPT_SSL_VERIFYHOST, 2L);
        SET(CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
        SET(CURLOPT_FRESH_CONNECT, 1L);
        SET(CURLOPT_FORBID_REUSE, 1L);
        SET(CURLOPT_DNS_CACHE_TIMEOUT, 0L);
        SET(CURLOPT_NOSIGNAL, 1L);
        SET(CURLOPT_CONNECTTIMEOUT_MS, milliseconds < 5000 ? milliseconds : 5000L);
        SET(CURLOPT_TIMEOUT_MS, milliseconds);
        SET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)t.limits.max_bytes);
        SET(CURLOPT_OPENSOCKETFUNCTION, open_socket);
        SET(CURLOPT_OPENSOCKETDATA, &t);
        SET(CURLOPT_WRITEFUNCTION, body);
        SET(CURLOPT_WRITEDATA, &t);
        SET(CURLOPT_HEADERFUNCTION, header);
        SET(CURLOPT_HEADERDATA, &t);
        SET(CURLOPT_NOPROGRESS, 0L);
        SET(CURLOPT_XFERINFOFUNCTION, progress);
        SET(CURLOPT_XFERINFODATA, &t);
        CURLcode code = curl_easy_perform(curl);
        if (t.status != BC_OK)
            st = t.status;
        else if (code != CURLE_OK)
            st = sf_error(e,
                          code == CURLE_OUT_OF_MEMORY ? BC_OUT_OF_MEMORY
                          : code == CURLE_OPERATION_TIMEDOUT || code == CURLE_FILESIZE_EXCEEDED
                              ? BC_RESOURCE_LIMIT
                          : code == CURLE_PEER_FAILED_VERIFICATION ? BC_INVALID_INPUT
                                                                   : BC_CAPABILITY_UNAVAILABLE,
                          code == CURLE_OPERATION_TIMEDOUT         ? "SOURCE_RETRIEVAL_TIMEOUT"
                          : code == CURLE_PEER_FAILED_VERIFICATION ? "SOURCE_TLS_VERIFICATION_FAILED"
                          : code == CURLE_FILESIZE_EXCEEDED        ? "SOURCE_RESPONSE_SIZE_LIMIT"
                                                                   : "SOURCE_UPSTREAM_UNAVAILABLE");
        char *peer = NULL, *redirect = NULL;
        long port = 0;
        if (st == BC_OK && (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &hops[count].status) ||
                            curl_easy_getinfo(curl, CURLINFO_PRIMARY_IP, &peer) || !peer ||
                            strlen(peer) > 63 || !sf_public_ip(peer) ||
                            curl_easy_getinfo(curl, CURLINFO_PRIMARY_PORT, &port) || port != (long)t.port))
            st = sf_error(e, BC_INVALID_INPUT, "SOURCE_CONNECTED_PEER_MISMATCH");
        if (st == BC_OK)
            memcpy(hops[count].peer, peer, strlen(peer) + 1);
        if (st == BC_OK && hops[count].status == 200) {
            if (!t.used)
                st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RESPONSE_EMPTY");
            else if (t.length_seen && t.declared_length != t.used)
                st = sf_error(e, BC_INVALID_INPUT, "SOURCE_RESPONSE_LENGTH_MISMATCH");
            else
                st = metadata(a, schemas, url, &t, hops, count + 1, out, e);
            curl_easy_cleanup(curl);
            break;
        }
        if (st == BC_OK) {
            long status = hops[count].status;
            if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308)
                st =
                    sf_error(e, status == 429 || status >= 500 ? BC_CAPABILITY_UNAVAILABLE : BC_INVALID_INPUT,
                             "SOURCE_HTTP_STATUS_UNSUPPORTED");
            else if (count == 3)
                st = sf_error(e, BC_RESOURCE_LIMIT, "SOURCE_REDIRECT_LIMIT");
            else if (t.locations != 1 || curl_easy_getinfo(curl, CURLINFO_REDIRECT_URL, &redirect) ||
                     !redirect)
                st = sf_error(e, BC_INVALID_INPUT, "SOURCE_REDIRECT_HEADER_INVALID");
            else {
                bool next_tls = false;
                st = sf_url(redirect, current, &t.port, &next_tls, e);
                if (st == BC_OK && tls && !next_tls)
                    st = sf_error(e, BC_INVALID_INPUT, "SOURCE_REDIRECT_DOWNGRADE_FORBIDDEN");
                if (st == BC_OK) {
                    tls = next_tls;
                    memcpy(hops[count].redirect, current, strlen(current) + 1);
                }
            }
        }
    transfer_done:
        curl_easy_cleanup(curl);
#undef SET
    }
    if (st == BC_OK) {
        out->bytes = (BcString){t.bytes, t.used, a};
        t.bytes = NULL;
    } else
        bc_source_retrieval_result_free(out);
    bc_free(a, t.bytes);
    return st;
}
