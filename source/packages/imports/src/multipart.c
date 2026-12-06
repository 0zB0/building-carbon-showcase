#include "bc/multipart.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

static BcStatus fail(BcError *e, const char *code) {
    return bc_error(e, BC_INVALID_INPUT, code, "", "CSV upload requires exact file and JSON options parts");
}
static bool prefix(BcStringView v, const char *s) {
    size_t n = strlen(s);
    return v.len >= n && !memcmp(v.data, s, n);
}
static size_t find(BcStringView v, const char *s, size_t n) {
    size_t failure[80] = {0};
    if (!n || n > sizeof(failure) / sizeof(failure[0]))
        return SIZE_MAX;
    for (size_t i = 1, matched = 0; i < n; i++) {
        while (matched && s[i] != s[matched])
            matched = failure[matched - 1];
        if (s[i] == s[matched])
            matched++;
        failure[i] = matched;
    }
    for (size_t i = 0, matched = 0; i < v.len; i++) {
        while (matched && v.data[i] != s[matched])
            matched = failure[matched - 1];
        if (v.data[i] == s[matched])
            matched++;
        if (matched == n)
            return i + 1 - n;
    }
    return SIZE_MAX;
}
static void skip_space(const char **p) {
    while (**p == ' ' || **p == '\t')
        (*p)++;
}
static bool parameter(const char **p, char *key, size_t key_cap, char *value, size_t value_cap) {
    skip_space(p);
    size_t n = 0;
    while (isalnum((unsigned char)**p) || **p == '_' || **p == '-') {
        if (n + 1 >= key_cap)
            return false;
        key[n++] = *(*p)++;
    }
    key[n] = 0;
    skip_space(p);
    if (!n || *(*p)++ != '=')
        return false;
    skip_space(p);
    n = 0;
    bool quoted = **p == '"';
    if (quoted)
        (*p)++;
    while (**p && (quoted ? **p != '"' : **p != ';' && **p != ' ' && **p != '\t')) {
        unsigned char c = (unsigned char)**p;
        if (c < 32 || c == 127 || c == '\\' || n + 1 >= value_cap)
            return false;
        value[n++] = *(*p)++;
    }
    if (quoted && *(*p)++ != '"')
        return false;
    value[n] = 0;
    skip_space(p);
    return **p == ';' || !**p;
}
static bool boundary(const char *type, char out[71]) {
    if (!type || strncasecmp(type, "multipart/form-data", 19))
        return false;
    const char *p = type + 19;
    skip_space(&p);
    if (*p++ != ';')
        return false;
    char key[16];
    if (!parameter(&p, key, sizeof(key), out, 71) || strcasecmp(key, "boundary") || *p || !*out)
        return false;
    for (const unsigned char *c = (const unsigned char *)out; *c; c++)
        if (!isalnum(*c) && !strchr("'()+_,-./:=?", (int)*c))
            return false;
    return true;
}
static bool disposition(const char *value, char name[8]) {
    if (strncasecmp(value, "form-data", 9))
        return false;
    const char *p = value + 9;
    skip_space(&p);
    bool named = false, filename = false;
    while (*p) {
        if (*p++ != ';')
            return false;
        char key[32], v[1025];
        if (!parameter(&p, key, sizeof(key), v, sizeof(v)))
            return false;
        if (!strcasecmp(key, "name")) {
            if (named || (strcmp(v, "file") && strcmp(v, "options")))
                return false;
            strcpy(name, v);
            named = true;
        } else if (!strcasecmp(key, "filename")) {
            if (filename)
                return false;
            filename = true; /* Browser filename never controls a filesystem path. */
        } else
            return false;
    }
    return named;
}
static bool media_type(const char *value, const char *expected) {
    size_t n = strlen(expected);
    if (strncasecmp(value, expected, n))
        return false;
    const char *p = value + n;
    skip_space(&p);
    if (!*p)
        return true;
    if (*p++ != ';')
        return false;
    char key[16], v[16];
    return parameter(&p, key, sizeof(key), v, sizeof(v)) && !*p && !strcasecmp(key, "charset") &&
           !strcasecmp(v, "utf-8");
}
BcStatus bc_file_options_multipart(const char *content_type, BcStringView body, const char *file_media_type,
                                   size_t max_file_bytes, BcFileOptionsMultipart *out, BcError *error) {
    if (out)
        memset(out, 0, sizeof(*out));
    bool binary = file_media_type && !strcmp(file_media_type, "application/octet-stream");
    size_t maximum = (binary ? 16u : 10u) * 1024u * 1024u;
    if (!out || !body.data || !file_media_type || !max_file_bytes || max_file_bytes > maximum ||
        (!binary && strcmp(file_media_type, "text/csv") && strcmp(file_media_type, "application/json")))
        return fail(error, "MULTIPART_BODY_INVALID");
    if (body.len > max_file_bytes + 1024u * 1024u)
        return bc_error(error, BC_RESOURCE_LIMIT, "MULTIPART_BODY_LIMIT", "",
                        "CSV upload body exceeds its finite limit");
    char marker[75] = "--", delimiter[77] = "\r\n--", boundary_text[71];
    if (!boundary(content_type, boundary_text))
        return fail(error, "MULTIPART_BOUNDARY_INVALID");
    strcat(marker, boundary_text);
    strcat(delimiter, boundary_text);
    size_t marker_len = strlen(marker), delimiter_len = strlen(delimiter);
    BcStringView remaining = body;
    for (size_t part = 0; part < 2; part++) {
        if (!prefix(remaining, marker) || remaining.len < marker_len + 2 ||
            memcmp(remaining.data + marker_len, "\r\n", 2))
            return fail(error, "MULTIPART_FRAMING");
        remaining.data += marker_len + 2;
        remaining.len -= marker_len + 2;
        size_t header_len = find(remaining, "\r\n\r\n", 4);
        if (header_len == SIZE_MAX || header_len > 4096 || memchr(remaining.data, 0, header_len))
            return fail(error, "MULTIPART_HEADERS_LIMIT");
        char headers[4097], name[8] = {0}, type[128] = {0};
        memcpy(headers, remaining.data, header_len);
        headers[header_len] = 0;
        bool disposition_seen = false, type_seen = false;
        char *line = headers;
        while (*line) {
            char *end = strstr(line, "\r\n");
            if (end)
                *end = 0;
            char *colon = strchr(line, ':');
            if (!colon || line[0] == ' ' || line[0] == '\t')
                return fail(error, "MULTIPART_HEADER_INVALID");
            *colon++ = 0;
            while (*colon == ' ' || *colon == '\t')
                colon++;
            if (!strcasecmp(line, "Content-Disposition")) {
                if (disposition_seen || !disposition(colon, name))
                    return fail(error, "MULTIPART_DISPOSITION_INVALID");
                disposition_seen = true;
            } else if (!strcasecmp(line, "Content-Type")) {
                if (type_seen || strlen(colon) >= sizeof(type))
                    return fail(error, "MULTIPART_MEDIA_TYPE");
                strcpy(type, colon);
                type_seen = true;
            } else
                return fail(error, "MULTIPART_HEADER_UNSUPPORTED");
            if (!end)
                break;
            line = end + 2;
        }
        if (!disposition_seen || !type_seen ||
            !media_type(type, !strcmp(name, "file") ? file_media_type : "application/json"))
            return fail(error, "MULTIPART_PART_REQUIRED");
        remaining.data += header_len + 4;
        remaining.len -= header_len + 4;
        size_t payload_len = find(remaining, delimiter, delimiter_len);
        if (payload_len == SIZE_MAX)
            return fail(error, "MULTIPART_CLOSING_REQUIRED");
        BcStringView *destination = !strcmp(name, "file") ? &out->file : &out->options;
        size_t limit = !strcmp(name, "file") ? max_file_bytes : 65536u;
        if (payload_len > limit)
            return bc_error(error, BC_RESOURCE_LIMIT, "MULTIPART_PART_LIMIT", "",
                            "CSV upload part exceeds its finite limit");
        if (destination->data || !payload_len)
            return fail(error, "MULTIPART_PART_EMPTY_OR_DUPLICATE");
        *destination = (BcStringView){remaining.data, payload_len};
        remaining.data += payload_len + 2;
        remaining.len -= payload_len + 2;
    }
    if (!out->file.data || !out->options.data || !prefix(remaining, marker) ||
        remaining.len < marker_len + 2 || memcmp(remaining.data + marker_len, "--", 2))
        return fail(error, "MULTIPART_CLOSING_INVALID");
    size_t tail = remaining.len - marker_len - 2;
    if (tail && (tail != 2 || memcmp(remaining.data + marker_len + 2, "\r\n", 2)))
        return fail(error, "MULTIPART_EPILOGUE_UNSUPPORTED");
    return BC_OK;
}
BcStatus bc_quantity_multipart(const char *content_type, BcStringView body, BcQuantityMultipart *out,
                               BcError *error) {
    return bc_file_options_multipart(content_type, body, "text/csv", 10u * 1024u * 1024u, out, error);
}
