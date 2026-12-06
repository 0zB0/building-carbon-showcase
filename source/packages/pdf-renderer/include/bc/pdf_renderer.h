#ifndef BC_PDF_RENDERER_H
#define BC_PDF_RENDERER_H
#include "bc/json.h"
#include <stdatomic.h>

#define BC_PDF_HTML_BYTES (64u * 1024u * 1024u)
#define BC_PDF_RESULT_BYTES (128u * 1024u * 1024u)
#define BC_PDF_SPOOL_JOBS 8u
#define BC_PDF_STALE_SECONDS 300
typedef struct {
    BcString pdf;
    char pdf_sha256[65], html_sha256[65], renderer_binary_sha256[65];
    char chromium_version[201];
} BcPdfResult;
void bc_pdf_result_free(BcPdfResult *);
/* Dedicated non-secret IPC directory only. No executable, argv, URL, database,
 * credential or arbitrary output path can be selected by a request. */
BcStatus bc_pdf_exchange(BcAllocator *, const char *spool_root, BcStringView generated_html,
                         atomic_bool *stop, BcPdfResult *, BcError *);
/* Reap only older-than-300-second owned correlation directories whose known
 * regular files pass validation and whose parent/render exclusive locks are
 * both idle. Unknown names, symlinks, hardlinks and live attempts are retained.
 * Admission/reaping is serialized under the fixed private spool lock. */
BcStatus bc_pdf_spool_reap(const char *spool_root, size_t *removed, BcError *);
/* Service entry point: caller must establish and prove the isolated, read-only,
 * no-network container before accepting jobs. At most one fixed Chromium child.
 * A random job directory is a correlation identifier, never an access token. */
BcStatus bc_pdf_renderer_once(const char *, atomic_bool *, bool *worked, BcError *);
BcStatus bc_pdf_renderer_isolation(BcError *);
#endif
