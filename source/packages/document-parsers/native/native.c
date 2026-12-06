#define _POSIX_C_SOURCE 200809L
#include "native.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

bool dn_stringn(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k, const char *s, size_t n) {
    return yyjson_mut_obj_add_strncpy(d, v, k, s, n);
}
bool dn_string(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k, const char *s) {
    return s && dn_stringn(d, v, k, s, strlen(s));
}
bool dn_number(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k, size_t n) {
    return yyjson_mut_obj_add_uint(d, v, k, (uint64_t)n);
}
bool dn_decimal(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k, double x) {
    if (!isfinite(x) || x < 0 || x > 1000000)
        return false;
    char s[64];
    int n = snprintf(s, sizeof(s), "%.9f", x);
    if (n < 0 || (size_t)n >= sizeof(s))
        return false;
    while (n > 0 && s[n - 1] == '0')
        s[--n] = 0;
    if (n > 0 && s[n - 1] == '.')
        s[--n] = 0;
    return dn_string(d, v, k, s);
}
bool dn_issue(DpNative *p, const char *code, const char *severity, const char *message) {
    if (yyjson_mut_arr_size(p->issues) >= 64)
        return false;
    yyjson_mut_val *v = yyjson_mut_obj(p->doc);
    return v && dn_string(p->doc, v, "code", code) && dn_string(p->doc, v, "severity", severity) &&
           dn_string(p->doc, v, "message", message) && yyjson_mut_arr_append(p->issues, v);
}
static bool size_arg(const char *s, size_t maximum, size_t *out) {
    if (!s || !*s)
        return false;
    size_t n = 0;
    for (size_t i = 0; s[i]; i++) {
        if (s[i] < '0' || s[i] > '9' || n > (maximum - (size_t)(s[i] - '0')) / 10)
            return false;
        n = n * 10 + (size_t)(s[i] - '0');
    }
    *out = n;
    return n > 0 && n <= maximum;
}
bool dn_hash(const void *bytes, size_t n, char out[65]) {
    unsigned char raw[32];
    unsigned int len = 0;
    if (!EVP_Digest(bytes, n, raw, &len, EVP_sha256(), NULL) || len != 32)
        return false;
    const char h[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; i++) {
        out[i * 2] = h[raw[i] >> 4];
        out[i * 2 + 1] = h[raw[i] & 15];
    }
    out[64] = 0;
    return true;
}
static bool executable_hash(char out[65]) {
    int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    bool ok = ctx && EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
    unsigned char b[32768], raw[32];
    size_t total = 0;
    ssize_t n = 0;
    while (ok && (n = read(fd, b, sizeof(b))) > 0) {
        total += (size_t)n;
        ok = total <= 64u * 1024u * 1024u && EVP_DigestUpdate(ctx, b, (size_t)n);
    }
    unsigned int length = 0;
    ok = ok && n == 0 && EVP_DigestFinal_ex(ctx, raw, &length) && length == 32;
    EVP_MD_CTX_free(ctx);
    close(fd);
    if (ok) {
        const char h[] = "0123456789abcdef";
        for (size_t i = 0; i < 32; i++) {
            out[i * 2] = h[raw[i] >> 4];
            out[i * 2 + 1] = h[raw[i] & 15];
        }
        out[64] = 0;
    }
    return ok;
}
bool dn_init(DpNative *p, int argc, char **argv, const char *kind, const char *name, const char *version) {
    memset(p, 0, sizeof(*p));
    if (argc != 7 || strcmp(argv[1], "--extract") || strlen(argv[6]) != 64 ||
        !size_arg(argv[2], 16u * 1024u * 1024u, &p->length) || !size_arg(argv[3], 512, &p->max_pages) ||
        !size_arg(argv[4], 4096, &p->max_records) || !size_arg(argv[5], 2u * 1024u * 1024u, &p->max_text))
        return false;
    p->bytes = malloc(p->length);
    if (!p->bytes)
        return false;
    size_t read_count = 0;
    while (read_count < p->length) {
        ssize_t n = read(0, p->bytes + read_count, p->length - read_count);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        read_count += (size_t)n;
    }
    char sha[65], binary[65];
    if (!dn_hash(p->bytes, p->length, sha) || strcmp(sha, argv[6]) || !executable_hash(binary))
        return false;
    p->doc = yyjson_mut_doc_new(NULL);
    p->root = p->doc ? yyjson_mut_obj(p->doc) : NULL;
    p->records = p->doc ? yyjson_mut_arr(p->doc) : NULL;
    p->issues = p->doc ? yyjson_mut_arr(p->doc) : NULL;
    yyjson_mut_val *adapter = p->doc ? yyjson_mut_obj(p->doc) : NULL;
    bool ok = p->root && p->records && p->issues && adapter &&
              dn_string(p->doc, p->root, "protocol", "carbon-document-extract-v1") &&
              dn_string(p->doc, p->root, "kind", kind) && dn_string(p->doc, p->root, "source_sha256", sha) &&
              dn_number(p->doc, p->root, "source_byte_length", p->length) &&
              dn_string(p->doc, adapter, "name", name) && dn_string(p->doc, adapter, "version", version) &&
              dn_string(p->doc, adapter, "binary_sha256", binary) &&
              yyjson_mut_obj_add_val(p->doc, p->root, "adapter", adapter) &&
              yyjson_mut_obj_add_val(p->doc, p->root, "records", p->records) &&
              yyjson_mut_obj_add_val(p->doc, p->root, "issues", p->issues);
    if (ok)
        yyjson_mut_doc_set_root(p->doc, p->root);
    return ok;
}
int dn_end(DpNative *p, int code) {
    if (code == 0) {
        size_t size = 0;
        char *b = yyjson_mut_write(p->doc, YYJSON_WRITE_NOFLAG, &size);
        if (!b || !size || size > 16u * 1024u * 1024u)
            code = 3;
        else {
            size_t done = 0;
            while (done < size) {
                ssize_t n = write(1, b + done, size - done);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0) {
                    code = 4;
                    break;
                }
                done += (size_t)n;
            }
        }
        free(b);
    }
    yyjson_mut_doc_free(p->doc);
    free(p->bytes);
    memset(p, 0, sizeof(*p));
    return code;
}
