#include "bc/base_import_jobs.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

static BcStatus fail(BcError *e, const char *code) {
    return bc_error(e, BC_INVALID_INPUT, code, "", "Source upload requires the frozen BASE multipart form");
}
static size_t find(BcStringView v, const char *needle, size_t n) {
    size_t failure[80] = {0};
    if (!n || n > 80)
        return SIZE_MAX;
    for (size_t i = 1, j = 0; i < n; i++) {
        while (j && needle[i] != needle[j])
            j = failure[j - 1];
        if (needle[i] == needle[j])
            j++;
        failure[i] = j;
    }
    for (size_t i = 0, j = 0; i < v.len; i++) {
        while (j && v.data[i] != needle[j])
            j = failure[j - 1];
        if (v.data[i] == needle[j])
            j++;
        if (j == n)
            return i + 1 - n;
    }
    return SIZE_MAX;
}
static void spaces(const char **p) {
    while (**p == ' ' || **p == '\t')
        (*p)++;
}
static bool parameter(const char **p, char *key, size_t kc, char *value, size_t vc) {
    spaces(p);
    size_t n = 0;
    while (isalnum((unsigned char)**p) || **p == '_' || **p == '-') {
        if (n + 1 >= kc)
            return false;
        key[n++] = *(*p)++;
    }
    key[n] = 0;
    spaces(p);
    if (!n || !*(*p) || *(*p)++ != '=')
        return false;
    spaces(p);
    n = 0;
    bool quote = **p == '"';
    if (quote)
        (*p)++;
    while (**p && (quote ? **p != '"' : **p != ';' && **p != ' ' && **p != '\t')) {
        unsigned char c = (unsigned char)**p;
        if (c < 32 || c == 127 || c == '\\' || n + 1 >= vc)
            return false;
        value[n++] = *(*p)++;
    }
    if (quote) {
        if (**p != '"')
            return false;
        (*p)++;
    }
    value[n] = 0;
    spaces(p);
    return !**p || **p == ';';
}
static bool boundary(const char *type, char out[71]) {
    if (!type || strncasecmp(type, "multipart/form-data", 19))
        return false;
    const char *p = type + 19;
    spaces(&p);
    if (*p != ';')
        return false;
    p++;
    char key[20];
    if (!parameter(&p, key, sizeof(key), out, 71) || strcasecmp(key, "boundary") || *p || !*out)
        return false;
    for (const unsigned char *v = (const unsigned char *)out; *v; v++)
        if (!isalnum(*v) && !strchr("'()+_,-./:=?", (int)*v))
            return false;
    return true;
}
static bool disposition(const char *value, char name[40], bool *file) {
    if (strncasecmp(value, "form-data", 9))
        return false;
    const char *p = value + 9;
    spaces(&p);
    bool named = false;
    *file = false;
    while (*p) {
        if (*p++ != ';')
            return false;
        char key[32], v[1025];
        if (!parameter(&p, key, sizeof(key), v, sizeof(v)))
            return false;
        if (!strcasecmp(key, "name")) {
            if (named || strlen(v) >= 40)
                return false;
            strcpy(name, v);
            named = true;
        } else if (!strcasecmp(key, "filename")) {
            if (*file)
                return false;
            *file = true;
        } else
            return false;
    }
    return named;
}
static bool type(const char *raw, char out[80], bool file) {
    const char *p = raw;
    size_t n = 0;
    while (*p && *p != ';' && *p != ' ' && *p != '\t') {
        unsigned char c = (unsigned char)*p;
        if (c < 33 || c > 126 || n + 1 >= 80)
            return false;
        out[n++] = (char)tolower(c);
        p++;
    }
    out[n] = 0;
    spaces(&p);
    if (*p) {
        if (*p++ != ';')
            return false;
        char k[20], v[20];
        if (!parameter(&p, k, sizeof(k), v, sizeof(v)) || *p || strcasecmp(k, "charset") ||
            strcasecmp(v, "utf-8"))
            return false;
    }
    if (!file)
        return !n || !strcmp(out, "text/plain");
    return !strcmp(out, "application/pdf") || !strcmp(out, "application/json") ||
           !strcmp(out, "application/xml") || !strcmp(out, "text/xml") ||
           !strcmp(out, "application/octet-stream") || !strcmp(out, "application/x-step") ||
           !strcmp(out, "model/ifc");
}
static bool utf8(BcStringView v) {
    for (size_t i = 0; i < v.len;) {
        unsigned char c = (unsigned char)v.data[i++];
        if (!c)
            return false;
        if (c < 128)
            continue;
        unsigned count;
        uint32_t cp;
        if (c >= 0xc2 && c <= 0xdf) {
            count = 1;
            cp = c & 31u;
        } else if (c >= 0xe0 && c <= 0xef) {
            count = 2;
            cp = c & 15u;
        } else if (c >= 0xf0 && c <= 0xf4) {
            count = 3;
            cp = c & 7u;
        } else
            return false;
        if (count > v.len - i)
            return false;
        for (unsigned j = 0; j < count; j++) {
            unsigned char x = (unsigned char)v.data[i++];
            if ((x & 0xc0u) != 0x80u)
                return false;
            cp = (cp << 6) | (x & 63u);
        }
        if ((count == 1 && cp < 128) || (count == 2 && cp < 2048) || (count == 3 && cp < 65536) ||
            cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
            return false;
    }
    return true;
}
BcStatus bc_base_import_multipart(const char *content_type, BcStringView body, size_t maximum,
                                  BcBaseImportMultipart *out, BcError *e) {
    if (out)
        memset(out, 0, sizeof(*out));
    if (!out || !body.data || !maximum || maximum > BC_BASE_IMPORT_SOURCE_BYTES)
        return fail(e, "MULTIPART_ARGUMENT");
    if (body.len > maximum)
        return bc_error(e, BC_RESOURCE_LIMIT, "UPLOAD_TOO_LARGE", "",
                        "Source upload exceeds its finite body limit");
    char b[71], marker[75] = "--", delimiter[77] = "\r\n--";
    if (!boundary(content_type, b))
        return fail(e, "MULTIPART_BOUNDARY_INVALID");
    strcat(marker, b);
    strcat(delimiter, b);
    size_t mn = strlen(marker), dn = strlen(delimiter);
    BcStringView remaining = body;
    bool seen[3] = {false};
    size_t total = 0;
    for (size_t part = 0; part < BC_BASE_IMPORT_MAX_FILES + 3; part++) {
        if (remaining.len < mn + 2 || memcmp(remaining.data, marker, mn))
            return fail(e, "MULTIPART_FRAMING");
        remaining.data += mn;
        remaining.len -= mn;
        if (remaining.data[0] == '-' && remaining.data[1] == '-')
            return fail(e, "MULTIPART_PART_REQUIRED");
        if (memcmp(remaining.data, "\r\n", 2))
            return fail(e, "MULTIPART_FRAMING");
        remaining.data += 2;
        remaining.len -= 2;
        size_t hn = find(remaining, "\r\n\r\n", 4);
        if (hn == SIZE_MAX || hn > 4096 || memchr(remaining.data, 0, hn))
            return fail(e, "MULTIPART_HEADERS_LIMIT");
        char headers[4097], name[40] = {0}, media[128] = {0};
        memcpy(headers, remaining.data, hn);
        headers[hn] = 0;
        bool cd = false, ct = false, file = false;
        char *line = headers;
        while (*line) {
            char *end = strstr(line, "\r\n");
            if (end)
                *end = 0;
            char *colon = strchr(line, ':');
            if (!colon || line[0] == ' ' || line[0] == '\t')
                return fail(e, "MULTIPART_HEADER_INVALID");
            *colon++ = 0;
            while (*colon == ' ' || *colon == '\t')
                colon++;
            if (!strcasecmp(line, "Content-Disposition")) {
                if (cd || !disposition(colon, name, &file))
                    return fail(e, "MULTIPART_DISPOSITION_INVALID");
                cd = true;
            } else if (!strcasecmp(line, "Content-Type")) {
                if (ct || strlen(colon) >= sizeof(media))
                    return fail(e, "MULTIPART_MEDIA_TYPE");
                strcpy(media, colon);
                ct = true;
            } else
                return fail(e, "MULTIPART_HEADER_UNSUPPORTED");
            if (!end)
                break;
            line = end + 2;
        }
        if (!cd)
            return fail(e, "MULTIPART_PART_REQUIRED");
        remaining.data += hn + 4;
        remaining.len -= hn + 4;
        size_t n = find(remaining, delimiter, dn);
        if (n == SIZE_MAX)
            return fail(e, "MULTIPART_FRAMING");
        BcStringView v = {remaining.data, n};
        char normalized[80] = {0};
        if (!type(media, normalized, file))
            return fail(e, "MULTIPART_MEDIA_TYPE");
        if (!strcmp(name, "files")) {
            if (!file || !ct || !n || out->file_count >= BC_BASE_IMPORT_MAX_FILES || n > maximum - total)
                return fail(e, "MULTIPART_FILE_LIMIT");
            out->files[out->file_count].bytes = v;
            strcpy(out->files[out->file_count].media_type, normalized);
            out->file_count++;
            total += n;
        } else {
            if (file || !utf8(v))
                return fail(e, "MULTIPART_SCALAR_INVALID");
            size_t index;
            if (!strcmp(name, "import_kind"))
                index = 0;
            else if (!strcmp(name, "external_processing"))
                index = 1;
            else if (!strcmp(name, "reason"))
                index = 2;
            else
                return fail(e, "MULTIPART_PART_UNSUPPORTED");
            if (seen[index])
                return fail(e, "MULTIPART_DUPLICATE_SCALAR");
            seen[index] = true;
            if (index < 2) {
                char *dest = index ? out->external_processing : out->import_kind;
                size_t cap = index ? sizeof(out->external_processing) : sizeof(out->import_kind);
                if (!n || n >= cap)
                    return fail(e, "MULTIPART_SCALAR_LIMIT");
                memcpy(dest, v.data, n);
                dest[n] = 0;
            } else {
                if (!n || n > 4096)
                    return fail(e, "MULTIPART_REASON_LIMIT");
                out->reason = v;
            }
        }
        remaining.data += n + 2;
        remaining.len -= n + 2;
        if (remaining.len >= mn + 2 && !memcmp(remaining.data, marker, mn) &&
            !memcmp(remaining.data + mn, "--", 2)) {
            size_t tail = mn + 2;
            if (remaining.len == tail + 2 && !memcmp(remaining.data + tail, "\r\n", 2))
                tail += 2;
            if (remaining.len != tail)
                return fail(e, "MULTIPART_EPILOGUE");
            return seen[0] && seen[1] && seen[2] && out->file_count ? BC_OK
                                                                    : fail(e, "MULTIPART_PART_REQUIRED");
        }
    }
    return fail(e, "MULTIPART_PART_LIMIT");
}
