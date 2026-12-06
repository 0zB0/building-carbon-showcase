#ifndef BC_ARTIFACT_H
#define BC_ARTIFACT_H
#include "bc/canonical.h"
#include <stdint.h>
typedef struct {
    int root_fd, staging_fd, objects_fd;
    BcAllocator *allocator;
} BcArtifactStore;
typedef struct {
    char sha256[65];
    uint64_t byte_length;
} BcArtifact;
/* root is a pre-existing private non-symlink directory, not a browser path.
 * Only own staging/sha256 subdirectories are created. No secrets are handled. */
BcStatus bc_artifact_store_open(BcAllocator *, const char *root, BcArtifactStore *, BcError *);
void bc_artifact_store_close(BcArtifactStore *);
BcStatus bc_artifact_put(BcArtifactStore *, const void *bytes, size_t, BcArtifact *, BcError *);
/* Validates exact bytes and length before returning an owned read-only FD.
 * Caller closes it. The private immutable root must not have another writer. */
BcStatus bc_artifact_open_verified(BcArtifactStore *, const BcArtifact *, int *fd, BcError *);
BcStatus bc_artifact_read(BcArtifactStore *, const BcArtifact *, size_t limit, BcString *, BcError *);
#endif
