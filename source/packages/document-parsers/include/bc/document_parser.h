#ifndef BC_DOCUMENT_PARSER_H
#define BC_DOCUMENT_PARSER_H
#include "bc/json.h"
#include <stdatomic.h>

#define BC_DOCUMENT_INPUT_BYTES (16u * 1024u * 1024u)
#define BC_DOCUMENT_OUTPUT_BYTES (16u * 1024u * 1024u)
#define BC_DOCUMENT_MAX_PAGES 512u
#define BC_DOCUMENT_MAX_RECORDS 4096u
#define BC_DOCUMENT_TEXT_BYTES (2u * 1024u * 1024u)
#define BC_DOCUMENT_PROTOCOL "carbon-document-extract-v1"

typedef enum { BC_DOCUMENT_PDF = 1, BC_DOCUMENT_IFC = 2 } BcDocumentKind;
typedef struct {
    size_t max_input_bytes, max_output_bytes, max_pages, max_records, max_text_bytes;
    unsigned wall_seconds;
    atomic_bool *stop;
} BcDocumentLimits;
BcDocumentLimits bc_document_limits_default(void);

/* The directory contains a Unix socket and one service lock only. Both ends
 * run as the same non-root UID. It is a dedicated IPC volume, never an artifact
 * store or credential directory. No request can select a path or executable. */
typedef struct {
    const char *spool_root;
} BcDocumentParserConfig;

/* Exact borrowed source bytes and expected SHA-256. Owned, independently
 * validated extraction JSON on success, zero output on every failure. Parsing
 * does not approve, normalize or infer environmental/quantity observations. */
BcStatus bc_document_extract(BcAllocator *, const BcDocumentParserConfig *, BcDocumentKind,
                             BcStringView source, const char *source_sha256, const BcDocumentLimits *,
                             BcJson *extraction, BcError *);

/* Pure trust-boundary validation, also useful for saved extraction evidence.
 * Source offsets/bytes and PDF page rectangles are checked again by the caller.
 * Child identity is provenance, not authorization to accept source values. */
BcStatus bc_document_validate(BcDocumentKind, BcStringView source, const char *source_sha256,
                              const BcDocumentLimits *, yyjson_val *, BcError *);

/* Isolated service only: fixed owner-configured helper executables. No DB or
 * HTTP linkage. Requires non-root, read-only rootfs, no capabilities, NNP,
 * seccomp and a loopback-only network namespace before accepting a request. */
typedef struct {
    const char *spool_root, *pdf_executable, *ifc_executable;
    atomic_bool *stop;
} BcDocumentServerConfig;
BcStatus bc_document_parser_isolation(BcError *);
BcStatus bc_document_parser_serve(const BcDocumentServerConfig *, bool once, BcError *);
#endif
