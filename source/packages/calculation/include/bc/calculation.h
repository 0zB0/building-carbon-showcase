#ifndef BC_CALCULATION_H
#define BC_CALCULATION_H
#include "bc/schema.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Publication identities are supplied by the caller. The pure engine never
 * generates job identities, reads the current database head, or publishes. */
typedef struct {
    const char *snapshot_id;
    const char *created_at;
    const char *created_by;
    const char *job_id;
    uint64_t worker_fencing_token;
    const char *assessment_revision_id;
    const char *assessment_revision_hash;
} BcCalculationMetadata;
typedef struct {
    size_t max_lines;
    size_t max_operations;
    size_t max_reference_checks;
    bool (*cancelled)(void *context);
    void *cancellation_context;
} BcCalculationLimits;
typedef struct {
    size_t line_count;
    size_t decimal_operations;
    size_t reference_checks;
    uint32_t decimal_status;
} BcCalculationDiagnostics;

BcCalculationLimits bc_calculation_limits(void);
/* Explicit bounded policy for generated/persisted internal documents. Never
 * use this as the public HTTP upload policy. Public bc_json_limits stays 16 MiB. */
#define BC_CALCULATION_PRIVATE_CANONICAL_BYTES (256u * 1024u * 1024u)
#define BC_CALCULATION_PRIVATE_SCHEMA_STEPS 64000000u
BcJsonLimits bc_calculation_private_json_limits(void);
BcStatus bc_calculation_private_parse(BcAllocator *allocator, const char *input, size_t length,
                                      BcJson *document, BcError *error);
/* Input originates from bc_json_parse's strict decoder; the tree and registry
 * are borrowed for the duration of the call. The caller
 * owns the returned immutable JSON document and releases it with bc_json_free.
 * No output is returned on failure. Input schema, pins, seals, selected paths,
 * units, methods, evidence and numeric overlap are validated before arithmetic.
 * Core 0.3 consumes its already-frozen physical flows; it does not synthesize
 * lifecycle events or use unselected resource candidates as extra quantities. */
BcStatus bc_calculate_base(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                           const BcCalculationMetadata *metadata, BcJson *snapshot, BcError *error);
BcStatus bc_calculate_base_ex(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                              const BcCalculationMetadata *metadata, const BcCalculationLimits *limits,
                              BcCalculationDiagnostics *diagnostics, BcJson *snapshot, BcError *error);
/* A NULL selection preserves all report sets. Otherwise borrow a nonempty JSON
 * array of exact, unique profile report_set_id strings. The frozen input/profile
 * and input_hash remain unchanged. Only requested numeric lines and report
 * totals enter the result; coverage retains the full assessment scope. */
BcStatus bc_calculate_base_selected_ex(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                                       yyjson_val *report_set_ids, const BcCalculationMetadata *metadata,
                                       const BcCalculationLimits *limits,
                                       BcCalculationDiagnostics *diagnostics, BcJson *snapshot,
                                       BcError *error);
/* Validate a borrowed report selection against an already schema-validated
 * immutable MethodologyProfileRevision. No arithmetic or source mutation. */
BcStatus bc_calculation_validate_report_sets(BcAllocator *allocator, yyjson_val *methodology_profile,
                                             yyjson_val *report_set_ids, BcError *error);
/* Validate a frozen core input without calculating or accessing external state. */
BcStatus bc_calculation_validate_base(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                                      BcError *error);
/* Explicit finite internal validation policy. The default entry point retains
 * its 10000-line budget. Source/capability authority is gated by the caller. */
BcStatus bc_calculation_validate_base_ex(BcAllocator *allocator, BcSchemaRegistry *registry,
                                         yyjson_val *bundle, const BcCalculationLimits *limits,
                                         BcError *error);
/* Validate the shape, exact registry/profile seals and the existing native
 * methodology rules without manufacturing a project or calculated result.
 * This is suitable for explicit library publication. Source licensing,
 * normative compliance and project completeness remain separate decisions. */
BcStatus bc_calculation_validate_profile(BcAllocator *, BcSchemaRegistry *, yyjson_val *, BcError *);
#endif
