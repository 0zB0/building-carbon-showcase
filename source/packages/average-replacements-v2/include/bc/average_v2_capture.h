#ifndef BC_AVERAGE_V2_CAPTURE_H
#define BC_AVERAGE_V2_CAPTURE_H
#include "bc/average_v2_store.h"
#include "bc/average_v2_period.h"

typedef struct {
    const char *capture_id, *custody_id, *created_at, *created_by;
} BcAverageV2CaptureMetadata;

/* Publication borrows one actual authorized/fenced worker transaction. The
 * caller has already verified the supplied frozen snapshot and its real index.
 * This helper rechecks their exact input/result/index seals, actual installation
 * and period-line ownership, and exact compact bindings with shared contexts.
 * Large custody and <=200-row pages are immutable artifacts, never invented
 * carbon.records tuples. It never commits or substitutes current heads. */
BcStatus bc_average_v2_store_capture_publish(
    BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
    const BcRecordRef *snapshot_index, yyjson_val *sealed_snapshot,
    yyjson_val *actual_input_bundle, yyjson_val *exact_binding_refs,
    const BcAverageV2CaptureMetadata *, const BcAverageV2StoreLimits *,
    BcJson *capture_index, BcError *);

/* Historical source guard, with current reader role and original artifact
 * permission/byte checks. It never calls calculation_snapshot_open recursively.
 * found=false is permitted only after proving an actually unmarked legacy
 * snapshot; a stripped required v2 capture is a failure. */
BcStatus bc_average_v2_store_capture_read(
    BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
    const BcRecordRef *snapshot_index, const BcAverageV2StoreLimits *,
    BcJson *capture_index, bool *found, BcError *);

/* Authorized report preparation opens the historical source closure once,
 * then joins the exact immutable attribution pages. Outputs are owned; no
 * public pagination loop or per-material factual-index reopen is performed.
 * found=false returns empty outputs only for proven legacy provenance. */
BcStatus bc_average_v2_store_report_data(
    BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
    const BcRecordRef *snapshot_index, const BcAverageV2StoreLimits *,
    BcJson *capture_index, BcJson *custody_document, BcJson *attribution_rows,
    bool *found, BcError *);

/* SELECT-only restore/replay after verified immutable snapshot/index bytes.
 * No synthetic BcStore actor, current membership/grant/head or writer is made.
 * Exact captured reviews are replayed with shared native source contexts. */
BcStatus bc_average_v2_capture_captured_validate(
    PGconn *, BcAllocator *, BcSchemaRegistry *, BcArtifactStore *,
    const char *workspace_id, const char *project_id, yyjson_val *capture_index,
    yyjson_val *sealed_snapshot, yyjson_val *snapshot_index, BcError *);
BcStatus bc_average_v2_capture_captured_validate_ex(
    PGconn *, BcAllocator *, BcSchemaRegistry *, BcArtifactStore *,
    const char *workspace_id, const char *project_id, yyjson_val *capture_index,
    yyjson_val *sealed_snapshot, yyjson_val *snapshot_index,
    const BcAverageV2StoreLimits *, BcError *);

#endif
