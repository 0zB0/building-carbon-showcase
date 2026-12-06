#ifndef BC_IFC_INTERPRETATION_H
#define BC_IFC_INTERPRETATION_H
#include "bc/base_import_jobs.h"
#include "bc/scenarios.h"

typedef struct {
    const char *receipt_id, *material_use_id, *quantity_id, *selection_id, *review_id;
    const char *dataset_revision_id, *project_revision_id, *quantity_resource_id, *created_at;
} BcIfcInterpretationMetadata;
/* Borrowed exact immutable source closure. Current review heads and verified
 * source artifacts are supplied by the store publisher, never by HTTP input. */
typedef struct {
    yyjson_val *project, *dataset, *model, *element, *material_use, *quantity;
    yyjson_val *profile, *quantity_resource, *artifacts;
    const BcScenarioRecord *records;
    size_t record_count;
    yyjson_val *quantity_derivation; /* Additive typed quantitative route only. */
} BcIfcInterpretationSource;
/* Output keys: material_use, quantity, selection, review, quantity_resource,
 * dataset, project, receipt. Exclusion has null numeric/review/resource outputs.
 * Source numeric/raw/unit/semantics fields are copied exactly, never edited. */
BcStatus bc_ifc_interpretation_build(BcAllocator *, BcSchemaRegistry *, const char *workspace_id,
                                     const char *actor, yyjson_val *input,
                                     const BcIfcInterpretationSource *,
                                     const BcIfcInterpretationMetadata *, BcJson *publication, BcError *);
/* Caller owns an authorized transaction and HTTP idempotency reservation.
 * Publisher independently requires BOTH editor and reviewer, locks Project,
 * verifies current pins/ACL/source bytes, publishes all records/heads atomically
 * and refreshes SupportContext. No function commits independently. */
BcStatus bc_ifc_interpretation_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                       const char *project_id, yyjson_val *input,
                                       const BcIfcInterpretationMetadata *, BcJson *receipt, BcError *);
/* Read/replay rechecks current membership, project and exact source ACL/bytes.
 * Historical receipts stay readable after subsequent current-head changes. */
BcStatus bc_ifc_interpretation_get(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                   const char *receipt_id, BcJson *receipt, char project_id[37], BcError *);
#endif
