#ifndef BC_STRUCTURED_EPD_H
#define BC_STRUCTURED_EPD_H
#include "bc/base_import_jobs.h"

/* Server-owned, explicitly reviewed normalization context. This is an internal
 * resolver contract, not an extension of frozen ImportRequest. The caller must
 * authorize the exact source and reviewed catalog records before supplying it.
 *
 * profile/product/declaration are complete, sealed BASE immutable records.
 * source_identity/version bind the source's own dataset identity and revision.
 * source_artifact_id and source_sha256 bind all human-resolved metadata, reference conditions and
 * representativeness to these exact source bytes. No value here may be selected
 * from a default profile or inferred from a product name.
 *
 * bindings is a bounded array of objects, each containing:
 * source_method, source_method_version, source_indicator, source_unit,
 * method_revision_id, indicator_id, numerator_unit_id, modules.
 * modules is an array of {source_module,target_module_id}; the target's atomic
 * coverage is copied from the pinned registry, never expanded from a label.
 * For openEPD source_method_version is empty and source_unit is the exact unit
 * string. For ILCD they are the LCIA reference version and exact UnitGroup UUID.
 * ILCD source_indicator is the exact LCIA UUID, never its display description.
 *
 * ILCD reference_flow_id/version identify the actual reference exchange. The
 * caller's reviewed product.reference_basis must include its resolved unit and
 * conditions with Evidence. Resolution never fetches external XML references.
 * openEPD source_reference_unit is matched to declared_unit.unit. source_scenario
 * is the explicitly reviewed label used only when no source scenario is given.
 * Missing context is a blocking issue; this function never invents catalog
 * records, MethodReference values, unit aliases, conditions, or review approval.
 */
typedef struct {
    yyjson_val *profile, *product, *declaration, *bindings;
    const char *source_artifact_id, *source_sha256, *source_identity, *source_version;
    const char *source_reference_unit, *reference_flow_id, *reference_flow_version;
    const char *representativeness, *source_scenario;
} BcStructuredEpdContext;

/* Pure local, bounded typed candidate adapter for openEPD 0.1 JSON and ILCD+EPD 1.2
 * process XML. Outputs the standard four record arrays and ImportIssue[]. Every
 * numeric candidate has exact source locator Evidence and candidate status.
 * Catalog records are copied from the reviewed exact-source context, not
 * synthesized. Missing modules are absent, explicit JSON null is not_declared,
 * and neither is zero. No network, database, provider AI or review mutation.
 * Parser integration/authorization of context is a separate caller concern.
 */
BcStatus bc_structured_epd_normalize(BcAllocator *, BcSchemaRegistry *, const char *import_kind,
                                     const char *workspace_id, const BcBaseImportMetadata *,
                                     const BcBaseImportSource *, BcStringView source_bytes,
                                     const BcStructuredEpdContext *, BcJson *records, BcJson *issues,
                                     BcError *);
#endif
