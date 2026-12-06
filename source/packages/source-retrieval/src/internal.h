#ifndef BC_SOURCE_RETRIEVAL_INTERNAL_H
#define BC_SOURCE_RETRIEVAL_INTERNAL_H
#include "bc/canonical.h"
#include "bc/source_retrieval.h"
#include <stdint.h>
#include <sys/socket.h>

#define SF_REQUEST_SIZE 20u
#define SF_RESPONSE_SIZE 20u
BcStatus sf_error(BcError *, BcStatus, const char *);
const char *sf_text(yyjson_val *, const char *);
double sf_clock(void);
bool sf_public_address(const struct sockaddr *, socklen_t);
bool sf_public_ip(const char *);
BcStatus sf_limits(const BcSourceRetrievalLimits *, BcSourceRetrievalLimits *, BcError *);
BcStatus sf_url(const char *, char normalized[2049], unsigned *, bool *, BcError *);
BcStatus sf_io(int, void *, size_t, bool, double, atomic_bool *, BcError *);
BcStatus sf_eof(int, double, atomic_bool *, BcError *);
void sf_put32(unsigned char *, uint32_t);
uint32_t sf_get32(const unsigned char *);
yyjson_mut_doc *sf_doc(BcAllocator *);
BcStatus sf_freeze(BcAllocator *, yyjson_mut_doc *, BcJson *, BcError *);
BcStatus sf_metadata(BcAllocator *, BcSchemaRegistry *, const char *, BcStringView, yyjson_val *, BcError *);
BcStatus sf_socket_path(const char *, char[108], int *, BcError *);
/* Service side only; API target does not link this HTTP implementation. */
BcStatus sf_fetch(BcAllocator *, BcSchemaRegistry *, const char *, const BcSourceRetrievalLimits *,
                  BcSourceRetrievalResult *, BcError *);
BcStatus sf_serve(BcAllocator *, BcSchemaRegistry *, const char *, atomic_bool *, BcError *);
#endif
