#define _POSIX_C_SOURCE 200809L
#include "bc/archive.h"
#include <archive.h>
#include <archive_entry.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
struct BcZip {
    BcAllocator *allocator;
    struct archive *writer;
    int fd;
    uint64_t bytes, input_bytes;
    bool average_v2;
    size_t count, capacity;
    char (*names)[160];
    uint32_t *slots;
    bool finished, failed;
    bool (*cancelled)(void *);
    void *context;
    BcStatus callback_status;
};
static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Report ZIP creation failed");
}
static bool stopping(BcZip *z) {
    return z->cancelled && z->cancelled(z->context);
}
static la_ssize_t append(struct archive *a, void *context, const void *data, size_t size) {
    BcZip *z = context;
    if (stopping(z)) {
        z->callback_status = BC_CANCELLED;
        archive_set_error(a, ECANCELED, "Cancelled");
        return -1;
    }
    if (size > BC_ZIP_MAX_BYTES - z->bytes) {
        z->callback_status = BC_RESOURCE_LIMIT;
        archive_set_error(a, EFBIG, "Finite ZIP byte limit");
        return -1;
    }
    size_t used = 0;
    while (used < size) {
        ssize_t n = write(z->fd, (const char *)data + used, size - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            z->callback_status = BC_STORAGE_FAILURE;
            archive_set_error(a, EIO, "Private ZIP write failed");
            return -1;
        }
        used += (size_t)n;
    }
    z->bytes += (uint64_t)size;
    return (la_ssize_t)size;
}
static BcStatus archive_error(BcZip *z, BcError *e) {
    z->failed = true;
    BcStatus s = z->callback_status ? z->callback_status : BC_STORAGE_FAILURE;
    return fail(e, s,
                s == BC_RESOURCE_LIMIT ? "REPORT_BUNDLE_LIMIT"
                : s == BC_CANCELLED    ? "WORKER_STOPPED"
                                       : "REPORT_BUNDLE_WRITE_FAILED");
}
static BcStatus create(BcAllocator *a, int fd, bool (*cancelled)(void *), void *context,
                       bool average_v2, BcZip **out, BcError *e) {
    if (out)
        *out = NULL;
    if (archive_version_number() != ARCHIVE_VERSION_NUMBER)
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "REPORT_BUNDLE_LIBRARY_VERSION_MISMATCH");
    struct stat st;
    if (!a || !out || fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 0 ||
        st.st_uid != geteuid() || st.st_size != 0 || (st.st_mode & 0077))
        return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_FD_INVALID");
    BcZip *z = bc_alloc(a, sizeof(*z));
    if (!z)
        return fail(e, BC_OUT_OF_MEMORY, "REPORT_BUNDLE_MEMORY");
    *z = (BcZip){.allocator = a, .fd = fd, .cancelled = cancelled, .context = context,
                 .average_v2 = average_v2};
    z->slots = bc_alloc(a, 65536u * sizeof(*z->slots));
    if (!z->slots) {
        bc_free(a, z);
        return fail(e, BC_OUT_OF_MEMORY, "REPORT_BUNDLE_MEMORY");
    }
    memset(z->slots, 0, 65536u * sizeof(*z->slots));
    z->writer = archive_write_new();
    if (!z->writer) {
        bc_free(a, z->slots);
        bc_free(a, z);
        return fail(e, BC_OUT_OF_MEMORY, "REPORT_BUNDLE_MEMORY");
    }
    if (archive_write_set_format_zip(z->writer) != ARCHIVE_OK ||
        archive_write_set_format_option(z->writer, "zip", "compression",
                                         average_v2 ? "deflate" : "store") != ARCHIVE_OK ||
        (average_v2 && archive_write_set_format_option(z->writer, "zip", "compression-level", "6") !=
                           ARCHIVE_OK) ||
        archive_write_set_bytes_per_block(z->writer, 0) != ARCHIVE_OK ||
        archive_write_open(z->writer, z, NULL, append, NULL) != ARCHIVE_OK) {
        bc_zip_free(z);
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "REPORT_BUNDLE_PROFILE_UNAVAILABLE");
    }
    *out = z;
    return BC_OK;
}
BcStatus bc_zip_create(BcAllocator *a, int fd, bool (*cancelled)(void *), void *context, BcZip **out,
                       BcError *e) {
    return create(a, fd, cancelled, context, false, out, e);
}
BcStatus bc_zip_create_average_v2(BcAllocator *a, int fd, bool (*cancelled)(void *), void *context,
                                  BcZip **out, BcError *e) {
    return create(a, fd, cancelled, context, true, out, e);
}
static BcStatus entry(BcZip *z, const char *name, uint64_t length, BcError *e) {
    if (!z || z->finished || z->failed || !name)
        return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_STATE");
    if (stopping(z)) {
        z->failed = true;
        return fail(e, BC_CANCELLED, "WORKER_STOPPED");
    }
    size_t n = strlen(name);
    if (!n || n >= 160 || name[0] == '/' || strstr(name, "..") || name[n - 1] == '/')
        return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_NAME_INVALID");
    for (size_t i = 0; i < n; i++)
        if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= 'A' && name[i] <= 'Z') ||
              (name[i] >= '0' && name[i] <= '9') || name[i] == '/' || name[i] == '.' || name[i] == '-' ||
              name[i] == '_'))
            return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_NAME_INVALID");
    uint64_t remaining = z->average_v2 ? BC_ZIP_AVERAGE_V2_MAX_INPUT_BYTES - z->input_bytes
                                       : BC_ZIP_MAX_BYTES - z->bytes;
    if (z->count >= BC_ZIP_MAX_ENTRIES || length > BC_ZIP_MAX_BYTES || length > remaining) {
        z->failed = true;
        return fail(e, BC_RESOURCE_LIMIT, "REPORT_BUNDLE_LIMIT");
    }
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < n; i++)
        hash = (hash ^ (uint32_t)(unsigned char)name[i]) * 16777619u;
    size_t slot = (size_t)(hash & 65535u);
    while (z->slots[slot]) {
        if (!strcmp(z->names[z->slots[slot] - 1u], name)) {
            z->failed = true;
            return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_DUPLICATE_NAME");
        }
        slot = (slot + 1u) & 65535u;
    }
    if (z->count == z->capacity) {
        size_t cap = z->capacity ? z->capacity * 2 : 8;
        if (cap > BC_ZIP_MAX_ENTRIES)
            cap = BC_ZIP_MAX_ENTRIES;
        void *p = bc_resize(z->allocator, z->names, z->capacity * sizeof(*z->names), cap * sizeof(*z->names));
        if (!p) {
            z->failed = true;
            return fail(e, BC_OUT_OF_MEMORY, "REPORT_BUNDLE_MEMORY");
        }
        z->names = p;
        z->capacity = cap;
    }
    snprintf(z->names[z->count], 160, "%s", name);
    z->slots[slot] = (uint32_t)(z->count + 1u);
    z->count++;
    if (z->average_v2)
        z->input_bytes += length;
    struct archive_entry *v = archive_entry_new();
    if (!v) {
        z->failed = true;
        return fail(e, BC_OUT_OF_MEMORY, "REPORT_BUNDLE_MEMORY");
    }
    archive_entry_set_pathname(v, name);
    archive_entry_set_size(v, (la_int64_t)length);
    archive_entry_set_filetype(v, AE_IFREG);
    archive_entry_set_perm(v, 0644);
    archive_entry_set_uid(v, 0);
    archive_entry_set_gid(v, 0);
    archive_entry_set_mtime(v, 0, 0);
    int status = archive_write_header(z->writer, v);
    archive_entry_free(v);
    return status == ARCHIVE_OK ? BC_OK : archive_error(z, e);
}
static BcStatus data(BcZip *z, const void *bytes, size_t length, BcError *e) {
    size_t used = 0;
    while (used < length) {
        if (stopping(z)) {
            z->failed = true;
            return fail(e, BC_CANCELLED, "WORKER_STOPPED");
        }
        size_t count = length - used;
        if (count > 65536)
            count = 65536;
        la_ssize_t n = archive_write_data(z->writer, (const char *)bytes + used, count);
        if (n <= 0)
            return archive_error(z, e);
        used += (size_t)n;
    }
    return BC_OK;
}
BcStatus bc_zip_add_bytes(BcZip *z, const char *name, BcStringView bytes, BcError *e) {
    if (!bytes.data && bytes.len)
        return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_INPUT_INVALID");
    BcStatus s = entry(z, name, bytes.len, e);
    if (s == BC_OK)
        s = data(z, bytes.data, bytes.len, e);
    return s;
}
BcStatus bc_zip_add_fd(BcZip *z, const char *name, int fd, uint64_t length, BcError *e) {
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 || (uint64_t)st.st_size != length)
        return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_INPUT_INVALID");
    BcStatus s = entry(z, name, length, e);
    char buffer[65536];
    uint64_t used = 0;
    while (s == BC_OK && used < length) {
        size_t count = length - used > sizeof(buffer) ? sizeof(buffer) : (size_t)(length - used);
        ssize_t n = pread(fd, buffer, count, (off_t)used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            z->failed = true;
            return fail(e, BC_STORAGE_FAILURE, "REPORT_BUNDLE_SOURCE_READ_FAILED");
        }
        s = data(z, buffer, (size_t)n, e);
        used += (uint64_t)n;
    }
    return s;
}
BcStatus bc_zip_finish(BcZip *z, uint64_t *length, BcError *e) {
    if (length)
        *length = 0;
    if (!z || !length || z->finished || z->failed)
        return fail(e, BC_INVALID_INPUT, "REPORT_BUNDLE_STATE");
    if (archive_write_close(z->writer) != ARCHIVE_OK)
        return archive_error(z, e);
    if (stopping(z)) {
        z->failed = true;
        return fail(e, BC_CANCELLED, "WORKER_STOPPED");
    }
    if (fsync(z->fd) || lseek(z->fd, 0, SEEK_SET) < 0)
        return fail(e, BC_STORAGE_FAILURE, "REPORT_BUNDLE_SYNC_FAILED");
    z->finished = true;
    *length = z->bytes;
    return BC_OK;
}
void bc_zip_free(BcZip *z) {
    if (!z)
        return;
    if (z->writer)
        archive_write_free(z->writer);
    if (!z->finished) {
        /* Unfinished bytes cannot be published. Shrink them best-effort;
         * the caller still owns and closes/removes the failed output fd. */
        int truncated;
        do {
            truncated = ftruncate(z->fd, 0);
        } while (truncated < 0 && errno == EINTR);
    }
    bc_free(z->allocator, z->names);
    bc_free(z->allocator, z->slots);
    bc_free(z->allocator, z);
}
