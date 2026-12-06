#ifndef BC_MULTIPART_H
#define BC_MULTIPART_H
#include "bc/json.h"
typedef struct {
    BcStringView file, options; /* Borrowed exact bytes within the request body. */
} BcQuantityMultipart;
typedef BcQuantityMultipart BcFileOptionsMultipart;
/* Closed singular file + JSON options form. Media type and byte cap are fixed
 * by the caller's adapter, never selected through untrusted MIME metadata. */
BcStatus bc_file_options_multipart(const char *content_type, BcStringView body, const char *file_media_type,
                                   size_t max_file_bytes, BcFileOptionsMultipart *, BcError *);
/* Closed CSV upload form: exactly file + options, bounded MIME headers/parts,
 * CRLF framing, no nested multipart or content-transfer encoding. */
BcStatus bc_quantity_multipart(const char *content_type, BcStringView body, BcQuantityMultipart *, BcError *);
#endif
