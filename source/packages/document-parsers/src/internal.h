#ifndef BC_DOCUMENT_INTERNAL_H
#define BC_DOCUMENT_INTERNAL_H
#include "bc/canonical.h"
#include "bc/document_parser.h"
#include <stdint.h>

#define DP_REQUEST_SIZE 96u
#define DP_RESPONSE_SIZE 16u
BcStatus dp_error(BcError *, BcStatus, const char *);
BcStatus dp_limits(const BcDocumentLimits *, BcDocumentLimits *, BcError *);
bool dp_hash(const char *);
double dp_clock(void);
BcStatus dp_io(int, void *, size_t, bool writing, double deadline, atomic_bool *, BcError *);
void dp_put32(unsigned char *, uint32_t);
uint32_t dp_get32(const unsigned char *);
BcStatus dp_request(const unsigned char[DP_REQUEST_SIZE], BcDocumentKind *, size_t *, BcDocumentLimits *,
                    char[65], BcError *);
BcStatus dp_socket_path(const char *, char[108], int *, BcError *);
BcStatus dp_validate(BcAllocator *, BcDocumentKind, BcStringView, const char *,
                      const BcDocumentLimits *, yyjson_val *, BcError *);
#endif
