#ifndef BC_REPORTS_H
#define BC_REPORTS_H
#include "bc/calculation.h"

#define BC_REPORT_STATIC_TEMPLATE_V1 "carbon-report-v1"

typedef enum { BC_REPORT_BASE, BC_REPORT_WHOLE_LIFE } BcReportFamily;
typedef struct {
    const char *report_id;
    const char *created_at;
    const char *created_by;
    /* Fixed server template identity, never client template source. */
    const char *template_revision;
    /* Actual preparation worker executable SHA-256. This historical field name
     * does not claim a PDF renderer has run; its result/build is pinned by the
     * caller's final publication manifest after real isolated rendering. */
    const char *renderer_build_hash;
    /* SHA-256 of the exact immutable source artifact verified by the caller. */
    const char *snapshot_artifact_hash;
} BcReportMetadata;
typedef struct {
    /* Optional borrowed arrays. Element revisions must bind the exact active
     * model and included physical scopes. Additional artifact metadata may
     * supply missing rights or restrict, never loosen, frozen source rights. */
    yyjson_val *element_revisions;
    yyjson_val *source_artifacts;
    /* Exact private companion capture, resolved by the authorized caller. A
     * recognized period-average source cannot be rendered without it. NULL
     * retains the legacy report bytes and CSV column set. */
    yyjson_val *average_replacement_capture;
    /* Version2 uses one shared historical custody document and paged rows,
     * rather than repeating factual source trees for every material. Caller
     * has verified exact capture/pages, current ACL and original bytes. Pure
     * preparation rechecks the capture seal, row digest and ledger ownership. */
    yyjson_val *average_replacement_capture_v2;
    yyjson_val *average_replacement_rows_v2;
    /* Exact historical PV companion. Export allocation is outside the ledger. */
    yyjson_val *pv_numeric_capture;
} BcReportContext;
typedef struct {
    size_t max_lines;
    size_t max_records;
    size_t max_output_bytes;
    size_t max_total_output_bytes;
    size_t max_reference_checks;
    size_t max_decimal_operations;
    bool (*cancelled)(void *context);
    void *cancellation_context;
} BcReportLimits;
typedef struct {
    size_t lines, records, source_references;
    size_t reference_checks, decimal_operations;
    size_t neutralized_csv_cells, restricted_factor_lines, unclassified_lines;
    uint32_t decimal_status;
} BcReportDiagnostics;
typedef struct {
    /* Internal renderer input, never a new public ReportRequest format. */
    BcString html;
    BcString csv;
    BcString portable_json;
    BcString manifest_json;
    char html_hash[65], csv_hash[65], portable_json_hash[65], manifest_hash[65];
    bool pdf_requested;
    bool portable_replay_complete;
} BcReportPrepared;

BcReportLimits bc_report_limits(void);
void bc_report_prepared_free(BcReportPrepared *prepared);
/* Pure C17 export preparation from a caller-authorized immutable worker result.
 * The caller resolves the exact stored artifact and verifies its byte SHA, ACL
 * and scope. This function verifies schemas/seals, stable ledger identities,
 * source references and existing totals; it never solves/recomputes an LCA.
 * It creates safe static HTML, requested ledger-csv-v1 / portable JSON, and a
 * noncircular preparation/integrity/rights manifest. Restricted sources remain
 * references with explicit replay limitations. It copies no original files.
 * A successful preparation is not a published/issued report. PDF remains
 * requested until a separately verified isolated renderer creates real bytes;
 * source attachment plans likewise require caller ACL/SHA-checked copying.
 * Borrow all input trees. Own outputs independently. Failure returns none. */
BcStatus bc_report_prepare(BcAllocator *, BcSchemaRegistry *, BcReportFamily, yyjson_val *request,
                           yyjson_val *snapshot, const BcReportContext *, const BcReportMetadata *,
                           const BcReportLimits *, BcReportDiagnostics *, BcReportPrepared *, BcError *);
#endif
