#include "zip.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>

static uint16_t u16(const unsigned char *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}
static uint32_t u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
bool dz_signature(const char *bytes, size_t length) {
    return length >= 4 && !memcmp(bytes, "PK\003\004", 4);
}
static bool extra_valid(const unsigned char *p, size_t length) {
    size_t i = 0;
    while (i < length) {
        if (length - i < 4)
            return false;
        size_t n = u16(p + i + 2);
        if (u16(p + i) == 1 || n > length - i - 4)
            return false;
        i += 4 + n;
    }
    return true;
}
static bool filename(const unsigned char *p, size_t n) {
    if (n < 5 || n > 128 || p[0] == '.' || p[n - 4] != '.' ||
        (p[n - 3] != 'i' && p[n - 3] != 'I') ||
        (p[n - 2] != 'f' && p[n - 2] != 'F') || (p[n - 1] != 'c' && p[n - 1] != 'C'))
        return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = p[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return false;
        if (c == '.' && i && p[i - 1] == '.')
            return false;
    }
    return true;
}
static voidpf zallocate(voidpf opaque, uInt count, uInt size) {
    const DpZipAllocator *a = opaque;
    if (size && (size_t)count > SIZE_MAX / size)
        return Z_NULL;
    return a->allocate(a->context, (size_t)count * size);
}
static void zrelease(voidpf opaque, voidpf address) {
    const DpZipAllocator *a = opaque;
    a->release(a->context, address);
}
void dz_release(const DpZipAllocator *a, DpZip *out) {
    if (out->bytes)
        a->release(a->context, out->bytes);
    *out = (DpZip){0};
}
int dz_decode(const char *source, size_t length, size_t maximum, const DpZipAllocator *a, DpZip *out) {
    *out = (DpZip){0};
    if (!source || !a || !a->allocate || !a->release || length < 22 + 46 + 30 + 5 ||
        !dz_signature(source, length))
        return 2;
    const unsigned char *p = (const unsigned char *)source, *end = p + length - 22;
    if (u32(end) != UINT32_C(0x06054b50) || u16(end + 4) || u16(end + 6) ||
        u16(end + 8) != 1 || u16(end + 10) != 1 || u16(end + 20))
        return 2;
    size_t central_size = u32(end + 12), offset = u32(end + 16);
    if (offset > length - 22 || central_size != length - 22 - offset || central_size < 46)
        return 2;
    const unsigned char *c = p + offset;
    size_t name = u16(c + 28), extra = u16(c + 30), comment = u16(c + 32);
    size_t compressed = u32(c + 20), expanded = u32(c + 24);
    uint16_t flags = u16(c + 8), method = u16(c + 10);
    uint32_t attributes = u32(c + 38), mode = (attributes >> 16) & 0170000u;
    if (u32(c) != UINT32_C(0x02014b50) || u16(c + 6) > 20 || (flags & ~0x0800u) ||
        (method != 0 && method != 8) || u16(c + 34) || u32(c + 42) ||
        (mode && mode != 0100000u) || (attributes & 0x10u) ||
        name + extra + comment != central_size - 46 || !filename(c + 46, name) ||
        !extra_valid(c + 46 + name, extra) || !compressed || !expanded)
        return 2;
    if (expanded > maximum || expanded > UINT_MAX || compressed > UINT_MAX)
        return 3;
    if (offset < 30 || u16(p + 4) != u16(c + 6) || u16(p + 6) != flags ||
        u16(p + 8) != method || u32(p + 14) != u32(c + 16) ||
        u32(p + 18) != compressed || u32(p + 22) != expanded || u16(p + 26) != name)
        return 2;
    size_t local_extra = u16(p + 28), data = 30 + name + local_extra;
    if (data > offset || compressed != offset - data || memcmp(p + 30, c + 46, name) ||
        !extra_valid(p + 30 + name, local_extra) || (method == 0 && compressed != expanded))
        return 2;
    char *bytes = a->allocate(a->context, expanded);
    if (!bytes)
        return 5;
    int result = 0;
    if (method == 0)
        memcpy(bytes, p + data, expanded);
    else {
        z_stream stream = {0};
        stream.zalloc = zallocate;
        stream.zfree = zrelease;
        stream.opaque = (voidpf)a;
        int code = inflateInit2(&stream, -15);
        if (code != Z_OK)
            result = code == Z_MEM_ERROR ? 5 : 2;
        else {
            stream.next_in = (Bytef *)(p + data);
            stream.avail_in = (uInt)compressed;
            stream.next_out = (Bytef *)bytes;
            stream.avail_out = (uInt)expanded;
            code = inflate(&stream, Z_FINISH);
            if (code != Z_STREAM_END || stream.total_in != compressed || stream.total_out != expanded)
                result = code == Z_MEM_ERROR ? 5 : 2;
            (void)inflateEnd(&stream);
        }
    }
    if (!result && (uint32_t)crc32(0L, (const Bytef *)bytes, (uInt)expanded) != u32(c + 16))
        result = 2;
    if (result)
        a->release(a->context, bytes);
    else {
        out->bytes = bytes;
        out->length = expanded;
        memcpy(out->name, c + 46, name);
        out->name[name] = 0;
    }
    return result;
}
