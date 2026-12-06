#define _GNU_SOURCE
#include "bc/artifact.h"
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static BcStatus failure(BcError *e, const char *code) {
    return bc_error(e, BC_STORAGE_FAILURE, code, "", "Artifact storage operation failed");
}
static int directory(int parent, const char *name) {
    if (mkdirat(parent, name, 0700) < 0 && errno != EEXIST)
        return -1;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) < 0 || st.st_uid != geteuid() || (st.st_mode & 0022))) {
        close(fd);
        errno = EACCES;
        return -1;
    }
    return fd;
}
static bool hash_valid(const char *s) {
    if (!s || strlen(s) != 64)
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    return true;
}
BcStatus bc_artifact_store_open(BcAllocator *a, const char *root, BcArtifactStore *out, BcError *e) {
    if (out)
        *out = (BcArtifactStore){-1, -1, -1, a};
    if (!out || !a || !root)
        return bc_error(e, BC_INVALID_INPUT, "ARTIFACT_ARGUMENT", "", "Missing store configuration");
    *out = (BcArtifactStore){-1, -1, -1, a};
    out->root_fd = open(root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (out->root_fd < 0)
        return failure(e, "ARTIFACT_ROOT");
    struct stat st;
    if (fstat(out->root_fd, &st) < 0 || st.st_uid != geteuid() || (st.st_mode & 0022))
        goto fail;
    out->staging_fd = directory(out->root_fd, "staging");
    out->objects_fd = directory(out->root_fd, "sha256");
    if (out->staging_fd < 0 || out->objects_fd < 0 || fsync(out->root_fd) < 0)
        goto fail;
    return BC_OK;
fail:
    bc_artifact_store_close(out);
    return failure(e, "ARTIFACT_DIRECTORY");
}
void bc_artifact_store_close(BcArtifactStore *s) {
    if (!s)
        return;
    if (s->staging_fd >= 0)
        close(s->staging_fd);
    if (s->objects_fd >= 0)
        close(s->objects_fd);
    if (s->root_fd >= 0)
        close(s->root_fd);
    *s = (BcArtifactStore){-1, -1, -1, NULL};
}
static BcStatus verified_fd(BcArtifactStore *s, int dir, const BcArtifact *artifact, int *out, BcError *e) {
    (void)s;
    *out = -1;
    int fd = openat(dir, artifact->sha256, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return failure(e, "ARTIFACT_NOT_FOUND");
    struct stat st;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        (uint64_t)st.st_size != artifact->byte_length) {
        close(fd);
        return failure(e, "ARTIFACT_LENGTH_MISMATCH");
    }
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    char hash[65];
    if (!ctx) {
        close(fd);
        return bc_error(e, BC_OUT_OF_MEMORY, "ARTIFACT_HASH_MEMORY", "", "Hash allocation failed");
    }
    bool ok = EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1;
    char buffer[65536];
    uint64_t total = 0;
    while (ok) {
        ssize_t count = read(fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0) {
            ok = false;
            break;
        }
        if (count == 0)
            break;
        if (total > UINT64_MAX - (uint64_t)count) {
            ok = false;
            break;
        }
        total += (uint64_t)count;
        if (total > artifact->byte_length || EVP_DigestUpdate(ctx, buffer, (size_t)count) != 1)
            ok = false;
    }
    ok = ok && total == artifact->byte_length && EVP_DigestFinal_ex(ctx, digest, &len) == 1 && len == 32;
    EVP_MD_CTX_free(ctx);
    if (ok)
        for (size_t i = 0; i < 32; i++)
            (void)snprintf(hash + i * 2, 3, "%02x", digest[i]);
    if (!ok || strcmp(hash, artifact->sha256) || lseek(fd, 0, SEEK_SET) < 0) {
        close(fd);
        return failure(e, "ARTIFACT_DIGEST_MISMATCH");
    }
    *out = fd;
    return BC_OK;
}
BcStatus bc_artifact_open_verified(BcArtifactStore *s, const BcArtifact *artifact, int *out, BcError *e) {
    if (out)
        *out = -1;
    if (!s || s->objects_fd < 0 || !artifact || !out || !hash_valid(artifact->sha256))
        return bc_error(e, BC_INVALID_INPUT, "ARTIFACT_ARGUMENT", "", "Invalid artifact reference");
    char part[3] = {artifact->sha256[0], artifact->sha256[1], 0};
    int dir = openat(s->objects_fd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0)
        return failure(e, "ARTIFACT_NOT_FOUND");
    BcStatus status = verified_fd(s, dir, artifact, out, e);
    close(dir);
    return status;
}
BcStatus bc_artifact_put(BcArtifactStore *s, const void *bytes, size_t length, BcArtifact *out, BcError *e) {
    if (out)
        memset(out, 0, sizeof(*out));
    if (!s || s->staging_fd < 0 || !out || (!bytes && length))
        return bc_error(e, BC_INVALID_INPUT, "ARTIFACT_ARGUMENT", "", "Invalid artifact input");
    BcArtifact ref = {.byte_length = (uint64_t)length};
    BcStatus status = bc_sha256(bytes, length, ref.sha256, e);
    if (status != BC_OK)
        return status;
    char part[3] = {ref.sha256[0], ref.sha256[1], 0};
    int dir = directory(s->objects_fd, part);
    if (dir < 0)
        return failure(e, "ARTIFACT_DIRECTORY");
    if (fsync(s->objects_fd) < 0) {
        close(dir);
        return failure(e, "ARTIFACT_SYNC");
    }
    /* Random bytes name an unguessable staging file, never authenticate a user.
     * O_EXCL provides collision safety; the name is discarded on publication. */
    unsigned char random_id[16];
    char name[38] = "blob-";
    int fd = -1;
    for (int attempt = 0; attempt < 8; attempt++) {
        if (RAND_bytes(random_id, sizeof(random_id)) != 1)
            break;
        for (size_t i = 0; i < 16; i++)
            (void)snprintf(name + 5 + i * 2, 3, "%02x", random_id[i]);
        fd = openat(s->staging_fd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0 || errno != EEXIST)
            break;
    }
    if (fd < 0) {
        close(dir);
        return failure(e, "ARTIFACT_STAGING");
    }
    const unsigned char *data = bytes;
    size_t offset = 0;
    while (offset < length) {
        size_t remain = length - offset;
        if (remain > 1048576)
            remain = 1048576;
        ssize_t n = write(fd, data + offset, remain);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            status = failure(e, "ARTIFACT_WRITE");
            goto cleanup;
        }
        offset += (size_t)n;
    }
    if (fchmod(fd, 0400) < 0 || fsync(fd) < 0) {
        status = failure(e, "ARTIFACT_SYNC");
        goto cleanup;
    }
    if (close(fd) < 0) {
        fd = -1;
        status = failure(e, "ARTIFACT_CLOSE");
        goto cleanup;
    }
    fd = -1;
    if (renameat2(s->staging_fd, name, dir, ref.sha256, RENAME_NOREPLACE) < 0) {
        if (errno != EEXIST) {
            status = failure(e, "ARTIFACT_PUBLISH");
            goto cleanup;
        }
        int existing = -1;
        status = verified_fd(s, dir, &ref, &existing, e);
        if (existing >= 0)
            close(existing);
        if (status != BC_OK)
            goto cleanup;
    }
    if (fsync(dir) < 0) {
        status = failure(e, "ARTIFACT_SYNC");
        goto cleanup;
    }
    /* A successful rename already removed staging; only ENOENT is benign. */
    if (unlinkat(s->staging_fd, name, 0) < 0 && errno != ENOENT) {
        status = failure(e, "ARTIFACT_SYNC");
        goto cleanup;
    }
    if (fsync(s->staging_fd) < 0) {
        status = failure(e, "ARTIFACT_SYNC");
        goto cleanup;
    }
    *out = ref;
    status = BC_OK;
cleanup:
    if (fd >= 0)
        close(fd);
    (void)unlinkat(s->staging_fd, name, 0);
    close(dir);
    return status;
}
BcStatus bc_artifact_read(BcArtifactStore *s, const BcArtifact *ref, size_t limit, BcString *out,
                          BcError *e) {
    if (out)
        memset(out, 0, sizeof(*out));
    if (!out || !s || !ref)
        return bc_error(e, BC_INVALID_INPUT, "ARTIFACT_ARGUMENT", "", "Invalid artifact output");
    if (ref->byte_length > limit || ref->byte_length >= SIZE_MAX)
        return bc_error(e, BC_RESOURCE_LIMIT, "ARTIFACT_READ_LIMIT", "", "Artifact exceeds reader limit");
    int fd = -1;
    BcStatus status = bc_artifact_open_verified(s, ref, &fd, e);
    if (status != BC_OK)
        return status;
    size_t length = (size_t)ref->byte_length;
    char *data = bc_alloc(s->allocator, length + 1);
    if (!data) {
        close(fd);
        return bc_error(e, BC_OUT_OF_MEMORY, "ARTIFACT_MEMORY", "", "Artifact allocation failed");
    }
    size_t offset = 0;
    while (offset < length) {
        ssize_t n = read(fd, data + offset, length - offset);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            bc_free(s->allocator, data);
            close(fd);
            return failure(e, "ARTIFACT_READ");
        }
        offset += (size_t)n;
    }
    close(fd);
    data[length] = 0;
    *out = (BcString){data, length, s->allocator};
    return BC_OK;
}
