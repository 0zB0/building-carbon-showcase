#ifndef BC_COMPLETENESS_H
#define BC_COMPLETENESS_H
#include "bc/calculation.h"

#define BC_INVENTORY_DECLARATION_FORMAT "building-carbon-inventory-declaration-v1"
#define BC_INVENTORY_DECLARATION_MEDIA_TYPE "application/vnd.building-carbon.inventory+json"

/* A versioned, profile-opted-in completeness result. It is not an independent
 * approval/custody attestation. Runtime freeze and publication must capture and
 * recheck the exact current InputAcceptanceReview(ProjectContext), ordinary
 * Evidence anchor approvals and all declaration source grants/review heads.
 * The pure engine reads only frozen accepted facts and exact source bytes. */
typedef struct {
    bool enabled;
    bool complete;
    bool whole_life;
    BcJson coverage;
    BcJson reports;
} BcCompletenessResult;

/* Validate a declaration before its own Evidence exists, against an authorized
 * exact source descriptor (workspace/project, project_revision, methodology
 * profile, assessment_scope, ordinary BASE record arrays/source_artifacts and
 * review_decisions), exact EXT resources and optional BASE support records.
 * Return owned {member_refs,support_refs,evidence_refs,review_refs,dependency_hashes};
 * support_refs pins the accepted scope bridges (e.g. TechnicalSystem or
 * Shipment) used to establish physical ownership of a declared member. This explicit
 * closure must be linked/captured by the runtime because a generic JSON walker
 * cannot inspect references stored in an Evidence.source_text string. */
BcStatus bc_inventory_declaration_closure(BcAllocator *, BcSchemaRegistry *, yyjson_val *declaration,
                                          yyjson_val *base_context,
                                          yyjson_val *resource_revisions,
                                          yyjson_val *base_support_records,
                                          const BcCalculationLimits *,
                                          BcCalculationDiagnostics *, BcJson *, BcError *);

/* Resolve one newly authored Context against that same exact source boundary.
 * Its typed canonical declaration/anchor approval and category assertions must
 * agree. A candidate Context is permitted here: this returns dependencies for
 * a separate ordinary InputAcceptanceReview, never an approval or complete
 * result. Pure frozen calculation still requires an accepted Context. */
BcStatus bc_inventory_context_closure(BcAllocator *, BcSchemaRegistry *, yyjson_val *context,
                                      yyjson_val *base_context, yyjson_val *resource_revisions,
                                      yyjson_val *base_support_records, const BcCalculationLimits *,
                                      BcCalculationDiagnostics *, BcJson *, BcError *);

/* Borrow a schema-validated frozen EXT input. No I/O, latest lookup, implicit
 * review, new scope/member fact, or mutation is performed. Unknown versions
 * of the recognized inventory strategy fail closed. Absent opt-in preserves
 * the legacy EXT behavior and exact historical replay. */
BcStatus bc_completeness_validate(BcAllocator *, BcSchemaRegistry *, yyjson_val *bundle,
                                    const BcCalculationLimits *, BcCalculationDiagnostics *, BcError *);

/* calculated[i] comes from actual successful numeric construction of frozen
 * plan.required_coverage[i], never an HTTP claim. `reports` is an owned array
 * of {report_set_id,complete_for_profile}. `coverage` obeys ExtendedCoverage.
 * Failure returns no partial result. The allocator outlives both documents. */
BcStatus bc_completeness_evaluate(BcAllocator *, BcSchemaRegistry *, yyjson_val *bundle,
                                    const bool *calculated, size_t cell_count,
                                    const BcCalculationLimits *, BcCalculationDiagnostics *,
                                    BcCompletenessResult *, BcError *);
void bc_completeness_result_free(BcCompletenessResult *);
#endif
