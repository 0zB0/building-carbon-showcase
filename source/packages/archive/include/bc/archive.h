#ifndef BC_ARCHIVE_H
#define BC_ARCHIVE_H
#include "bc/json.h"
#include <stdint.h>
#define BC_ZIP_MAX_BYTES (256u * 1024u * 1024u)
#define BC_ZIP_MAX_ENTRIES 20008u
#define BC_ZIP_AVERAGE_V2_MAX_INPUT_BYTES (320u * 1024u * 1024u)
typedef struct BcZip BcZip;
/* Fresh owned, private, regular unlinked output FD. No path extraction or
 * archive reader is exposed. Every name is a fixed server-generated ASCII path. */
BcStatus bc_zip_create(BcAllocator *, int output_fd, bool (*cancelled)(void *), void *, BcZip **, BcError *);
/* Native report owner only after exact V2 custody validation. Deflate level6;
 * encoded output and each entry remain<=256MiB, cumulative raw input<=320MiB.
 * The ordinary constructor above retains its stored-byte policy. */
BcStatus bc_zip_create_average_v2(BcAllocator *, int output_fd, bool (*cancelled)(void *), void *,
                                  BcZip **, BcError *);
BcStatus bc_zip_add_bytes(BcZip *, const char *name, BcStringView, BcError *);
BcStatus bc_zip_add_fd(BcZip *, const char *name, int verified_fd, uint64_t length, BcError *);
BcStatus bc_zip_finish(BcZip *, uint64_t *length, BcError *);
void bc_zip_free(BcZip *);
#endif
