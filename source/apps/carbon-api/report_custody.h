#ifndef BC_REPORT_CUSTODY_H
#define BC_REPORT_CUSTODY_H
#include "bc/calculation_jobs.h"

#define RW_CUSTODY_BYTES (64u * 1024u * 1024u)
#define RW_CUSTODY_RECEIPTS 40000u
#define RW_CUSTODY_AVERAGE_V2_RECEIPTS 65536u
#define RW_CUSTODY_AVERAGE_V2_NODES 4000000u
#define RW_CUSTODY_AVERAGE_V2_PROFILE "average_replacement_v2_65536"
#define RW_CUSTODY_MEDIA "application/vnd.building-carbon.approval-custody+json"

/* Owned deterministic documents. Metadata comes from the immutable snapshot and
 * its captured calculation job, never the current report actor/time or heads.
 * Full private Document remains separate from the rights-aware export view.
 * Caller keeps the allocator alive until rw_custody_free. */
typedef struct {
    BcJson document;
    BcJson export_view;
    BcString export_bytes;
    /* Owned verified v2 report inputs; their row digest is sealed by the
     * capture-index receipt in document. They are not extra DB records. */
    BcJson average_v2_capture;
    BcJson average_v2_rows;
    char document_hash[65];
    char export_hash[65];
    bool complete;
    bool disclose_records;
} RwCustody;

/* Borrow an already byte-verified frozen snapshot and its exact artifact SHA.
 * Caller owns an authorized report transaction. This reads captured immutable
 * review rows and SnapshotIndex -> EpdSourceCapture edges; it rechecks current
 * source ACL/FS integrity, without a current review/programme-head gate or any
 * numeric approval. Legacy missing custody is explicit and never filled from
 * latest. It stages no database mutation. */
BcStatus rw_custody_prepare(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project,
                            yyjson_val *snapshot, const char *snapshot_artifact_sha256,
                            yyjson_val *report_request, RwCustody *, BcError *);

/* Under the report publisher's Project/job fence, rebuild/recheck against the
 * exact captured inputs and current source rights, compare the prepared bytes,
 * insert immutable base/SnapshotApprovalCustody once per snapshot, then link the
 * new report index and publish the separately staged export artifact. Existing
 * snapshot/document bytes and numeric hashes are never changed. Caller commits
 * or rolls back all report publication rows atomically. */
BcStatus rw_custody_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project,
                            yyjson_val *snapshot, const char *snapshot_artifact_sha256,
                            yyjson_val *report_request, const RwCustody *,
                            const BcRecordRef *report_index, const char *export_artifact_id,
                            const BcArtifact *export_artifact, BcError *);
void rw_custody_free(RwCustody *);
/* Narrow reader for the additional artifact descriptor on an immutable report
 * index. It preserves the existing report/source ACL path and frozen format
 * union; custody artifacts are not ordinary report_artifacts format rows. */
BcStatus rw_custody_artifact_access(BcStore *, BcArtifactStore *, const char *artifact_id, BcError *);
#endif
