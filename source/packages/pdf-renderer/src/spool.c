#define _POSIX_C_SOURCE 200809L
#include "bc/canonical.h"
#include "bc/pdf_renderer.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "PDF renderer exchange could not be completed");
}
static const char *text(yyjson_val *v, const char *k) {
    yyjson_val *value = yyjson_obj_get(v, k);
    const char *s = yyjson_get_str(value);
    return s && !memchr(s, 0, yyjson_get_len(value)) ? s : "";
}
static bool hex(const char *s, size_t n) {
    if (!s || strlen(s) != n)
        return false;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    return true;
}
static bool pdf_complete(BcStringView b) {
    if (b.len < 12 || memcmp(b.data, "%PDF-", 5))
        return false;
    size_t start = b.len > 1024 ? b.len - 1024 : 0;
    for (size_t i = start; i + 5 <= b.len; i++)
        if (!memcmp(b.data + i, "%%EOF", 5))
            return true;
    return false;
}
static BcStatus read_file(BcAllocator *a, int dir, const char *name, size_t maximum, BcString *out,
                          BcError *e) {
    *out = (BcString){0};
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return fail(e, BC_STORAGE_FAILURE, errno == ENOENT ? "PDF_SPOOL_NOT_FOUND" : "PDF_SPOOL_READ_FAILED");
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != geteuid() ||
        st.st_size <= 0 || (uintmax_t)st.st_size > maximum) {
        close(fd);
        return fail(e, BC_RESOURCE_LIMIT, "PDF_SPOOL_FILE_INVALID");
    }
    size_t n = (size_t)st.st_size;
    char *b = bc_alloc(a, n + 1);
    if (!b) {
        close(fd);
        return fail(e, BC_OUT_OF_MEMORY, "PDF_MEMORY");
    }
    size_t used = 0;
    while (used < n) {
        ssize_t got = read(fd, b + used, n - used);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0) {
            bc_free(a, b);
            close(fd);
            return fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_READ_FAILED");
        }
        used += (size_t)got;
    }
    char extra;
    ssize_t tail;
    do {
        tail = read(fd, &extra, 1);
    } while (tail < 0 && errno == EINTR);
    close(fd);
    if (tail) {
        bc_free(a, b);
        return fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_FILE_CHANGED");
    }
    b[n] = 0;
    *out = (BcString){b, n, a};
    return BC_OK;
}
static BcStatus write_file(int dir, const char *name, const void *bytes, size_t n, BcError *e) {
    int fd = openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0)
        return fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_WRITE_FAILED");
    const char *b = bytes;
    size_t used = 0;
    bool ok = true;
    while (used < n) {
        ssize_t got = write(fd, b + used, n - used);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0) {
            ok = false;
            break;
        }
        used += (size_t)got;
    }
    if (ok)
        ok = fsync(fd) == 0;
    close(fd);
    if (!ok) {
        (void)unlinkat(dir, name, 0);
        return fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_WRITE_FAILED");
    }
    return BC_OK;
}
static int root_directory(const char *path) {
    if (!path || *path != '/' || strlen(path) > 4095)
        return -1;
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd < 0)
        return -1;
    if (fstat(fd, &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0022)) {
        close(fd);
        return -1;
    }
    return fd;
}
static int job_directory(int root, const char *id) {
    int fd = openat(root, id, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd < 0)
        return -1;
    if (fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 0077)) {
        close(fd);
        return -1;
    }
    return fd;
}
static double monotonic(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        return -1;
    return (double)t.tv_sec + (double)t.tv_nsec / 1000000000.0;
}
static void pause_poll(void) {
    struct timespec t = {.tv_nsec = 50000000};
    while (nanosleep(&t, &t) && errno == EINTR) {
    }
}
static const char *const job_files[] = {"input.html",  "request.json",   "request.tmp.json", "result.pdf",
                                        "result.json", "result.tmp.pdf", "result.tmp.json",  "failure.json",
                                        "cancel",      "lock",           "owner.lock"};
static void cleanup(int root, int dir, const char *id) {
    for (size_t i = 0; i < sizeof(job_files) / sizeof(job_files[0]); i++)
        (void)unlinkat(dir, job_files[i], 0);
    close(dir);
    (void)unlinkat(root, id, AT_REMOVEDIR);
    (void)fsync(root);
}
static bool lock_file_valid(int fd) {
    struct stat st;
    return fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_nlink == 1 && st.st_uid == geteuid() &&
           !(st.st_mode & 0077) && st.st_size == 0;
}
static int admission_lock(int root, BcError *e) {
    int fd = openat(root, ".admission.lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (!lock_file_valid(fd)) {
        if (fd >= 0)
            close(fd);
        (void)fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_LOCK_INVALID");
        return -1;
    }
    if (flock(fd, LOCK_EX | LOCK_NB)) {
        close(fd);
        (void)fail(e, BC_RESOURCE_LIMIT, "PDF_SPOOL_BUSY");
        return -1;
    }
    return fd;
}
static bool old_directory(const struct stat *st, time_t now) {
    return st->st_mtime >= 0 && now >= st->st_mtime && now - st->st_mtime > BC_PDF_STALE_SECONDS;
}
static bool known_regular_files(int dir) {
    int copy = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = copy >= 0 ? fdopendir(copy) : NULL;
    if (!d) {
        if (copy >= 0)
            close(copy);
        return false;
    }
    bool valid = true;
    struct dirent *entry;
    while ((entry = readdir(d))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        bool known = false;
        for (size_t i = 0; i < sizeof(job_files) / sizeof(job_files[0]); ++i)
            known |= !strcmp(entry->d_name, job_files[i]);
        struct stat st;
        if (!known || fstatat(dir, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode) ||
            st.st_nlink != 1 || st.st_uid != geteuid() || (st.st_mode & 0077)) {
            valid = false;
            break;
        }
    }
    closedir(d);
    return valid;
}
static BcStatus reap_job(int root, const char *id, time_t now, size_t *removed, BcError *e) {
    int dir = job_directory(root, id);
    if (dir < 0)
        return BC_OK;
    struct stat original;
    if (fstat(dir, &original) || !old_directory(&original, now)) {
        close(dir);
        return BC_OK;
    }
    int owner = openat(dir, "owner.lock", O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    bool no_owner = owner < 0 && errno == ENOENT;
    if ((!no_owner && !lock_file_valid(owner)) || (owner >= 0 && flock(owner, LOCK_EX | LOCK_NB))) {
        if (owner >= 0)
            close(owner);
        close(dir);
        return BC_OK;
    }
    struct stat before;
    bool new_lock = fstatat(dir, "lock", &before, AT_SYMLINK_NOFOLLOW) && errno == ENOENT;
    int lock = openat(dir, "lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (!lock_file_valid(lock) || flock(lock, LOCK_EX | LOCK_NB)) {
        if (lock >= 0)
            close(lock);
        if (owner >= 0)
            close(owner);
        close(dir);
        return BC_OK;
    }
    struct stat current, named;
    bool eligible = !fstat(dir, &current) && (new_lock || old_directory(&current, now)) &&
                    !fstatat(root, id, &named, AT_SYMLINK_NOFOLLOW) && S_ISDIR(named.st_mode) &&
                    named.st_dev == original.st_dev && named.st_ino == original.st_ino &&
                    known_regular_files(dir);
    BcStatus status = BC_OK;
    if (eligible) {
        for (size_t i = 0; i < sizeof(job_files) / sizeof(job_files[0]); ++i)
            if (unlinkat(dir, job_files[i], 0) && errno != ENOENT) {
                status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_REAP_FAILED");
                break;
            }
        if (status == BC_OK) {
            if (unlinkat(root, id, AT_REMOVEDIR))
                status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_REAP_FAILED");
            else
                ++*removed;
        }
    }
    close(lock);
    if (owner >= 0)
        close(owner);
    close(dir);
    return status;
}
static BcStatus reap_locked(int root, size_t *removed, BcError *e) {
    *removed = 0;
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) || now.tv_sec < 0)
        return fail(e, BC_STORAGE_FAILURE, "PDF_CLOCK_UNAVAILABLE");
    int copy = openat(root, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = copy >= 0 ? fdopendir(copy) : NULL;
    if (!d) {
        if (copy >= 0)
            close(copy);
        return fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_READ_FAILED");
    }
    struct dirent *entry;
    size_t scanned = 0;
    BcStatus status = BC_OK;
    while (scanned < 64 && (entry = readdir(d))) {
        if (entry->d_name[0] == '.')
            continue;
        ++scanned;
        if (hex(entry->d_name, 32))
            status = reap_job(root, entry->d_name, now.tv_sec, removed, e);
        if (status != BC_OK)
            break;
    }
    closedir(d);
    if (status == BC_OK && *removed && fsync(root))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_SYNC_FAILED");
    return status;
}
BcStatus bc_pdf_spool_reap(const char *path, size_t *removed, BcError *e) {
    if (removed)
        *removed = 0;
    if (!removed)
        return fail(e, BC_INVALID_INPUT, "PDF_REAP_ARGUMENT");
    int root = root_directory(path);
    if (root < 0)
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_SPOOL_UNAVAILABLE");
    int admission = admission_lock(root, e);
    BcStatus status = admission >= 0 ? reap_locked(root, removed, e) : (e ? e->status : BC_STORAGE_FAILURE);
    if (admission >= 0)
        close(admission);
    close(root);
    return status;
}
static BcStatus root_capacity(int root, BcError *e) {
    int copy = openat(root, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = copy >= 0 ? fdopendir(copy) : NULL;
    if (!d) {
        if (copy >= 0)
            close(copy);
        return fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_UNAVAILABLE");
    }
    size_t jobs = 0;
    struct dirent *entry;
    while ((entry = readdir(d))) {
        if (entry->d_name[0] == '.')
            continue;
        if (!hex(entry->d_name, 32) || ++jobs >= BC_PDF_SPOOL_JOBS) {
            closedir(d);
            return fail(e, BC_RESOURCE_LIMIT, "PDF_SPOOL_CAPACITY");
        }
    }
    closedir(d);
    return BC_OK;
}
void bc_pdf_result_free(BcPdfResult *v) {
    if (v) {
        bc_string_free(&v->pdf);
        memset(v, 0, sizeof(*v));
    }
}
BcStatus bc_pdf_exchange(BcAllocator *a, const char *path, BcStringView html, atomic_bool *stop,
                         BcPdfResult *out, BcError *e) {
    if (out)
        *out = (BcPdfResult){0};
    if (!a || !out || !html.data || !html.len || html.len > BC_PDF_HTML_BYTES ||
        memchr(html.data, 0, html.len))
        return fail(e, BC_INVALID_INPUT, "PDF_HTML_INVALID");
    if (stop && atomic_load(stop))
        return fail(e, BC_CANCELLED, "PDF_RENDER_CANCELLED_OR_TIMEOUT");
    int root = root_directory(path);
    if (root < 0)
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_SPOOL_UNAVAILABLE");
    int admission = admission_lock(root, e);
    BcStatus status = admission >= 0 ? BC_OK : (e ? e->status : BC_STORAGE_FAILURE);
    size_t removed = 0;
    if (status == BC_OK)
        status = reap_locked(root, &removed, e);
    if (status == BC_OK)
        status = root_capacity(root, e);
    char id[33] = {0};
    unsigned char random[16];
    if (status == BC_OK && RAND_bytes(random, sizeof(random)) != 1)
        status = fail(e, BC_INTERNAL_ERROR, "PDF_CORRELATION_FAILED");
    if (status == BC_OK)
        for (size_t i = 0; i < 16; i++)
            (void)snprintf(id + i * 2, 3, "%02x", random[i]);
    if (status == BC_OK && mkdirat(root, id, 0700))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_CREATE_FAILED");
    int dir = status == BC_OK ? job_directory(root, id) : -1;
    if (status == BC_OK && dir < 0)
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_CREATE_FAILED");
    int owner = status == BC_OK
                    ? openat(dir, "owner.lock", O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600)
                    : -1;
    if (status == BC_OK && (!lock_file_valid(owner) || flock(owner, LOCK_EX | LOCK_NB)))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_OWNER_LOCK_FAILED");
    if (admission >= 0)
        close(admission);
    if (status == BC_OK)
        status = bc_sha256(html.data, html.len, out->html_sha256, e);
    if (status == BC_OK)
        status = write_file(dir, "input.html", html.data, html.len, e);
    char request[300];
    int n = snprintf(request, sizeof(request),
                     "{\"schema\":\"pdf-spool-v1\",\"id\":\"%s\",\"html_sha256\":\"%s\",\"html_bytes\":%zu}",
                     id, out->html_sha256, html.len);
    if (status == BC_OK && (n < 0 || (size_t)n >= sizeof(request)))
        status = fail(e, BC_INTERNAL_ERROR, "PDF_REQUEST_LIMIT");
    if (status == BC_OK)
        status = write_file(dir, "request.tmp.json", request, (size_t)n, e);
    if (status == BC_OK && renameat(dir, "request.tmp.json", dir, "request.json"))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_PUBLICATION_FAILED");
    if (status == BC_OK && (fsync(dir) || fsync(root)))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_SYNC_FAILED");
    double now = monotonic(), deadline = now + 125;
    if (status == BC_OK && now < 0)
        status = fail(e, BC_INTERNAL_ERROR, "PDF_CLOCK_UNAVAILABLE");
    while (status == BC_OK) {
        struct stat st;
        if (!fstatat(dir, "failure.json", &st, AT_SYMLINK_NOFOLLOW)) {
            status = fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDER_FAILED");
            break;
        }
        if (!fstatat(dir, "result.json", &st, AT_SYMLINK_NOFOLLOW))
            break;
        now = monotonic();
        if ((stop && atomic_load(stop)) || now < 0 || now > deadline) {
            (void)write_file(dir, "cancel", "cancel", 6, e);
            status = fail(e, stop && atomic_load(stop) ? BC_CANCELLED : BC_CAPABILITY_UNAVAILABLE,
                          "PDF_RENDER_CANCELLED_OR_TIMEOUT");
            break;
        }
        pause_poll();
    }
    BcString meta = {0};
    BcJson parsed = {0};
    if (status == BC_OK)
        status = read_file(a, dir, "result.json", 4096, &meta, e);
    if (status == BC_OK)
        status = bc_json_parse(a, meta.data, meta.len, NULL, &parsed, e);
    yyjson_val *v = yyjson_doc_get_root(parsed.doc);
    if (status == BC_OK &&
        (yyjson_obj_size(v) != 7 || strcmp(text(v, "schema"), "pdf-result-v1") || strcmp(text(v, "id"), id) ||
         strcmp(text(v, "html_sha256"), out->html_sha256) || !hex(text(v, "pdf_sha256"), 64) ||
         !hex(text(v, "renderer_binary_sha256"), 64) || !strlen(text(v, "chromium_version")) ||
         strlen(text(v, "chromium_version")) > 200))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_RESULT_INTEGRITY");
    if (status == BC_OK)
        status = read_file(a, dir, "result.pdf", BC_PDF_RESULT_BYTES, &out->pdf, e);
    char hash[65];
    if (status == BC_OK)
        status = bc_sha256(out->pdf.data, out->pdf.len, hash, e);
    if (status == BC_OK &&
        (strcmp(hash, text(v, "pdf_sha256")) || !pdf_complete((BcStringView){out->pdf.data, out->pdf.len})))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_RESULT_INTEGRITY");
    BcStringView declared = bc_json_number(yyjson_obj_get(v, "pdf_bytes"));
    char expected[32];
    (void)snprintf(expected, sizeof(expected), "%zu", out->pdf.len);
    if (status == BC_OK &&
        (!declared.data || declared.len != strlen(expected) || memcmp(declared.data, expected, declared.len)))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_RESULT_LENGTH");
    if (status == BC_OK) {
        strcpy(out->pdf_sha256, hash);
        strcpy(out->renderer_binary_sha256, text(v, "renderer_binary_sha256"));
        strcpy(out->chromium_version, text(v, "chromium_version"));
    }
    bc_json_free(&parsed);
    bc_string_free(&meta);
    /* An active renderer keeps the directory lock. On cancellation the short
     * bounded wait lets it kill its child before parent cleanup. */
    if (dir >= 0) {
        int lock = openat(dir, "lock", O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        bool idle = lock < 0 && errno == ENOENT;
        if (lock >= 0 && !lock_file_valid(lock))
            status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_LOCK_INVALID");
        else if (lock >= 0) {
            double until = monotonic() + 5;
            do {
                idle = flock(lock, LOCK_EX | LOCK_NB) == 0;
                if (!idle)
                    pause_poll();
            } while (!idle && monotonic() < until);
        }
        if (idle)
            cleanup(root, dir, id);
        else
            close(dir);
        if (lock >= 0)
            close(lock);
    }
    if (owner >= 0)
        close(owner);
    close(root);
    if (status != BC_OK)
        bc_pdf_result_free(out);
    return status;
}

/* The service reuses exactly the same no-follow, finite-file helpers. */
extern BcStatus bc_pdf_child(int, const char *, atomic_bool *, BcError *);
extern BcStatus bc_pdf_chromium_version(char[201], BcError *);
static BcStatus render_job(int root, const char *id, atomic_bool *stop, bool *worked, BcError *e) {
    int dir = job_directory(root, id);
    if (dir < 0)
        return BC_OK;
    struct stat st;
    if (fstatat(dir, "request.json", &st, AT_SYMLINK_NOFOLLOW) ||
        !fstatat(dir, "result.json", &st, AT_SYMLINK_NOFOLLOW) ||
        !fstatat(dir, "failure.json", &st, AT_SYMLINK_NOFOLLOW)) {
        close(dir);
        return BC_OK;
    }
    int lock = openat(dir, "lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (lock < 0 || !lock_file_valid(lock) || flock(lock, LOCK_EX | LOCK_NB)) {
        if (lock >= 0)
            close(lock);
        close(dir);
        return BC_OK;
    }
    *worked = true;
    BcString req = {0}, html = {0};
    BcJson parsed = {0};
    BcStatus status = read_file(&bc_system_allocator, dir, "request.json", 4096, &req, e);
    if ((stop && atomic_load(stop)) || !fstatat(dir, "cancel", &st, AT_SYMLINK_NOFOLLOW))
        status = fail(e, BC_CANCELLED, "PDF_RENDER_CANCELLED_OR_TIMEOUT");
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, req.data, req.len, NULL, &parsed, e);
    yyjson_val *v = yyjson_doc_get_root(parsed.doc);
    if (status == BC_OK && (yyjson_obj_size(v) != 4 || strcmp(text(v, "schema"), "pdf-spool-v1") ||
                            strcmp(text(v, "id"), id) || !hex(text(v, "html_sha256"), 64)))
        status = fail(e, BC_INVALID_INPUT, "PDF_REQUEST_INVALID");
    if (status == BC_OK)
        status = read_file(&bc_system_allocator, dir, "input.html", BC_PDF_HTML_BYTES, &html, e);
    char hash[65];
    if (status == BC_OK)
        status = bc_sha256(html.data, html.len, hash, e);
    if (status == BC_OK && (strcmp(hash, text(v, "html_sha256")) || memchr(html.data, 0, html.len)))
        status = fail(e, BC_INVALID_INPUT, "PDF_HTML_INTEGRITY");
    BcStringView size = bc_json_number(yyjson_obj_get(v, "html_bytes"));
    char number[32];
    (void)snprintf(number, sizeof(number), "%zu", html.len);
    if (status == BC_OK && (size.len != strlen(number) || !size.data || memcmp(size.data, number, size.len)))
        status = fail(e, BC_INVALID_INPUT, "PDF_HTML_LENGTH");
    bc_string_free(&html);
    if (status == BC_OK)
        status = bc_pdf_child(dir, id, stop, e);
    BcString pdf = {0};
    if (status == BC_OK)
        status = read_file(&bc_system_allocator, dir, "result.tmp.pdf", BC_PDF_RESULT_BYTES, &pdf, e);
    if (status == BC_OK && !pdf_complete((BcStringView){pdf.data, pdf.len}))
        status = fail(e, BC_INVALID_INPUT, "PDF_RENDER_OUTPUT_INVALID");
    char pdf_hash[65], binary_hash[65];
    if (status == BC_OK)
        status = bc_sha256(pdf.data, pdf.len, pdf_hash, e);
    BcString self = {0};
    int proc = open("/proc/self", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    /* exe is a kernel-owned magic symlink, not a caller-selected file. */
    int exe = proc >= 0 ? openat(proc, "exe", O_RDONLY | O_CLOEXEC) : -1;
    struct stat binary;
    if (status == BC_OK &&
        (exe < 0 || fstat(exe, &binary) || binary.st_size < 1 || binary.st_size > 128 * 1024 * 1024))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_RENDERER_BUILD_UNAVAILABLE");
    if (status == BC_OK) {
        self.data = bc_alloc(&bc_system_allocator, (size_t)binary.st_size);
        self.len = (size_t)binary.st_size;
        self.allocator = &bc_system_allocator;
        if (!self.data)
            status = fail(e, BC_OUT_OF_MEMORY, "PDF_MEMORY");
    }
    size_t got = 0;
    while (status == BC_OK && got < self.len) {
        ssize_t nread = read(exe, self.data + got, self.len - got);
        if (nread < 0 && errno == EINTR)
            continue;
        if (nread <= 0) {
            status = fail(e, BC_STORAGE_FAILURE, "PDF_RENDERER_BUILD_UNAVAILABLE");
            break;
        }
        got += (size_t)nread;
    }
    if (status == BC_OK)
        status = bc_sha256(self.data, self.len, binary_hash, e);
    bc_string_free(&self);
    if (exe >= 0)
        close(exe);
    if (proc >= 0)
        close(proc);
    char chromium[201] = {0};
    if (status == BC_OK)
        status = bc_pdf_chromium_version(chromium, e);
    yyjson_mut_doc *d = status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *value = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, value);
    bool ok = value && yyjson_mut_obj_add_strcpy(d, value, "schema", "pdf-result-v1") &&
              yyjson_mut_obj_add_strcpy(d, value, "id", id) &&
              yyjson_mut_obj_add_strcpy(d, value, "html_sha256", hash) &&
              yyjson_mut_obj_add_strcpy(d, value, "pdf_sha256", pdf_hash) &&
              yyjson_mut_obj_add_uint(d, value, "pdf_bytes", pdf.len) &&
              yyjson_mut_obj_add_strcpy(d, value, "renderer_binary_sha256", binary_hash) &&
              yyjson_mut_obj_add_strcpy(d, value, "chromium_version", chromium);
    size_t meta_len = 0;
    char *meta = ok ? yyjson_mut_write(d, 0, &meta_len) : NULL;
    if (status == BC_OK && !meta)
        status = fail(e, BC_OUT_OF_MEMORY, "PDF_MEMORY");
    if (status == BC_OK && (renameat(dir, "result.tmp.pdf", dir, "result.pdf") || fsync(dir)))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_PUBLICATION_FAILED");
    if (status == BC_OK)
        status = write_file(dir, "result.tmp.json", meta, meta_len, e);
    if (status == BC_OK && (renameat(dir, "result.tmp.json", dir, "result.json") || fsync(dir)))
        status = fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_PUBLICATION_FAILED");
    if (status != BC_OK) {
        const char *failure = "{\"schema\":\"pdf-failure-v1\",\"code\":\"PDF_RENDER_FAILED\"}";
        (void)write_file(dir, "failure.json", failure, strlen(failure), e);
        (void)fsync(dir);
    }
    free(meta);
    yyjson_mut_doc_free(d);
    bc_string_free(&pdf);
    bc_json_free(&parsed);
    bc_string_free(&req);
    close(lock);
    close(dir);
    return status;
}
BcStatus bc_pdf_renderer_once(const char *path, atomic_bool *stop, bool *worked, BcError *e) {
    if (worked)
        *worked = false;
    if (!worked)
        return fail(e, BC_INVALID_INPUT, "PDF_RENDER_ARGUMENT");
    int root = root_directory(path);
    if (root < 0)
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_SPOOL_UNAVAILABLE");
    int admission = admission_lock(root, e);
    if (admission < 0) {
        close(root);
        return e && !strcmp(e->code, "PDF_SPOOL_BUSY") ? BC_OK : (e ? e->status : BC_STORAGE_FAILURE);
    }
    size_t removed = 0;
    BcStatus reaped = reap_locked(root, &removed, e);
    close(admission);
    if (reaped != BC_OK) {
        close(root);
        return reaped;
    }
    int copy = openat(root, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = copy >= 0 ? fdopendir(copy) : NULL;
    if (!d) {
        if (copy >= 0)
            close(copy);
        close(root);
        return fail(e, BC_STORAGE_FAILURE, "PDF_SPOOL_READ_FAILED");
    }
    struct dirent *entry;
    size_t seen = 0;
    BcStatus status = BC_OK;
    while ((entry = readdir(d)) && !*worked) {
        if (entry->d_name[0] == '.')
            continue;
        if (++seen > BC_PDF_SPOOL_JOBS) {
            status = fail(e, BC_RESOURCE_LIMIT, "PDF_SPOOL_CAPACITY");
            break;
        }
        if (!hex(entry->d_name, 32))
            continue;
        status = render_job(root, entry->d_name, stop, worked, e);
        if (status != BC_OK)
            break;
    }
    closedir(d);
    close(root);
    return status;
}
