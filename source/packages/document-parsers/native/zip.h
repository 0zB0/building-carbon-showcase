#ifndef BC_DOCUMENT_ZIP_H
#define BC_DOCUMENT_ZIP_H
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    void *context;
    void *(*allocate)(void *, size_t);
    void (*release)(void *, void *);
} DpZipAllocator;
typedef struct {
    char *bytes;
    size_t length;
    char name[129];
} DpZip;
bool dz_signature(const char *, size_t);
/* Limited IFCZIP: exactly one regular safe-name .ifc member, STORE/DEFLATE,
 * matching local/central metadata and CRC. No filesystem extraction, encryption,
 * ZIP64, multipart, data descriptors, nested members or trailing data. Returns
 * 0 success, 2 invalid/unsupported profile, 3 finite size limit, 5 allocation. */
int dz_decode(const char *, size_t, size_t maximum, const DpZipAllocator *, DpZip *);
void dz_release(const DpZipAllocator *, DpZip *);
#ifdef __cplusplus
}
#endif
#endif
