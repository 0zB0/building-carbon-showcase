#ifndef BC_COMPARISONS_H
#define BC_COMPARISONS_H
#include "bc/calculation.h"

typedef struct {
    const char *id;
    const char *created_at;
    const char *created_by;
} BcComparisonMetadata;
typedef struct {
    size_t max_lines_per_snapshot;
    size_t max_records;
    size_t max_diff_rows;
    size_t max_reference_checks;
    size_t max_decimal_operations;
    bool (*cancelled)(void *context);
    void *cancellation_context;
} BcComparisonLimits;
typedef struct {
    size_t baseline_lines, alternative_lines;
    size_t matched_components, unmatched_components, unknown_coverage_rows;
    size_t reference_checks, decimal_operations;
    uint32_t decimal_status;
} BcComparisonDiagnostics;
typedef struct {
    /* Frozen base Comparison DTO; no fields are added to that schema. */
    BcJson comparison;
    /* Internal base-snapshot-diff-v1 document with exact source pins,
     * indivisible module components, stable-line changes and unknown coverage. */
    BcJson diff;
    char comparison_hash[65];
    char diff_hash[65];
} BcComparisonResult;

BcComparisonLimits bc_comparison_limits(void);
void bc_comparison_result_free(BcComparisonResult *result);
/* Pure C17 comparison of borrowed strict core snapshots. Each snapshot is
 * schema/seal checked and replayed through the deterministic native engine
 * before alignment. All requested report IDs must exist in the actual results.
 * Arithmetic uses only whole aligned physical/event/module contributions.
 * Incompatible contexts retain separate source totals and an explicitly
 * unranked required numeric delta; no percent saving is returned.
 * Full-scope requests require complete aligned coverage. Other comparisons keep
 * omissions and missing values explicit. Successful documents are independently
 * owned; failures return no partial output. Caller enforces scoped artifact
 * access, exact immutable storage resolution, idempotency and publication. */
BcStatus bc_compare_base_snapshots(BcAllocator *, BcSchemaRegistry *, yyjson_val *request,
                                   yyjson_val *baseline_snapshot, yyjson_val *alternative_snapshot,
                                   const BcComparisonMetadata *, const BcComparisonLimits *,
                                   BcComparisonDiagnostics *, BcComparisonResult *, BcError *);
#endif
