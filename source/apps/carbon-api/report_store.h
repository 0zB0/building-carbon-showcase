#ifndef BC_REPORT_STORE_H
#define BC_REPORT_STORE_H
#include "bc/calculation_jobs.h"
#include "bc/pdf_renderer.h"
#include "bc/reports.h"
#include "reports.h"
#include "report_custody.h"
#define RW_STATE_BYTES (4u * 1024u * 1024u)
#define RW_MANIFEST_BYTES (16u * 1024u * 1024u)
#define RW_AVERAGE_V2_MANIFEST_BYTES (64u * 1024u * 1024u)
typedef struct {
    const char *format, *media;
    BcStringView bytes;
    char id[37];
    BcArtifact artifact;
} RwReportOutput;
BcStatus rw_bundle_prepare(BcStore *, const BcWorkerConfig *, const BcClaimedJob *, yyjson_val *,
                           const BcReportPrepared *, BcStringView, const RwReportOutput *, size_t,
                           const RwCustody *, const char *, const BcArtifact *,
                           bool (*cancelled)(void *), void *, BcArtifact *, BcError *);
const char *rw_text(yyjson_val *, const char *);
BcStatus rw_bytes(BcAllocator *, yyjson_val *, size_t, BcString *, BcError *);
BcStatus rw_freeze(BcAllocator *, yyjson_mut_doc *, size_t, BcJson *, BcError *);
/* Larger private manifests retain every attribution row. The caller must have
 * verified the exact V2 capture; ordinary requests and bundle indexes retain
 * their existing limits. */
BcJsonLimits rw_manifest_json_limits(bool);
BcStatus rw_manifest_parse(BcAllocator *, const char *, size_t, bool, BcJson *, BcError *);
BcStatus rw_manifest_freeze(BcAllocator *, yyjson_mut_doc *, bool, BcJson *, BcError *);
BcStatus rw_snapshot_manifest_v2(BcStore *, const char *, bool *, BcError *);
BcStatus rw_seal_state(BcAllocator *, yyjson_mut_doc *, BcJson *, BcError *);
BcStatus rw_lock_project(BcStore *, const char *, BcError *);
BcStatus rw_snapshot_pin(BcStore *, const char *, bool, const char *, char[37], char[65], BcError *);
BcStatus rw_job_row(BcStore *, const char *, PGresult **, BcError *);
BcStatus rw_source_files(BcStore *, BcArtifactStore *, const char *, BcError *);
BcStatus rw_current_reviews(BcStore *, const char *, BcError *);
BcStatus rw_history(BcStore *, const char *, const char *, yyjson_val *, const char *, yyjson_val *,
                    BcError *);
BcStatus rw_event(BcStore *, const char *, const char *, const char *, const char *, const char *, BcError *);
#endif
