#ifndef BC_IFC_QUANTITIES_H
#define BC_IFC_QUANTITIES_H
#include "bc/ifc_interpretation.h"

/* Additive ifc_rt contracts. Frozen BASE and legacy ifc_rt Input/Receipt remain
 * unchanged. Decimal values are strings. No client supplies a numeric result.
 *
 * QuantityDerivationProof (immutable BASE record canonicalization):
 *   id/workspace_id/project_id/import_id/created_at/created_by/content_hash;
 *   quantity: full BASE.QuantityObservation (the unreviewed candidate);
 *   material_use_revision, element_revision, model_revision: BASE.RevisionRef;
 *   source_artifact: BASE.RevisionRef (artifact id and exact original SHA);
 *   evidence_revisions: RevisionRef[1..2048]; source_step_ids:uint32[1..2048];
 *   basis: source_qto|geometry|layer|constituent|assembly;
 *   measurement_kind: source_qto_net_volume|source_qto_gross_volume|
 *     source_qto_net_area|source_qto_gross_area|source_qto_net_mass|
 *     source_qto_gross_mass|geometry_net_volume|geometry_gross_volume|
 *     geometry_net_side_area|geometry_gross_side_area|
 *     geometry_net_footprint_area|geometry_gross_footprint_area|
 *     geometry_total_surface_area|layer_net_volume|constituent_net_volume|
 *     assembly_net_volume;
 *   source_inputs: {step_id:uint32,ifc_class:string[1..100],
 *     attribute:string[1..100],lexical_value:string[1..65536]}[1..2048];
 *   derivation:string[1..16000]; geometry_quality: BASE geometry enum;
 *   geometry_settings:null|{algorithm_revision:string[1..200],
 *     source_schema:IFC2X3|IFC4,opening_subtractions:boolean,
 *     coordinate_mode:local|recentered|world,
 *     georeference_state:local|georeferenced|unknown,
 *     absolute_length_tolerance_m:NonnegativeDecimal,
 *     relative_quantity_tolerance:NonnegativeDecimal};
 *   opening_step_ids:uint32[0..256] (each source void is subtracted once);
 *   material_binding:{origin:occurrence|type|unassigned|ambiguous,
 *     selected_relationship_step_id:uint32|null,
 *     selected_material_definition_step_id:uint32|null,
 *     type_assignment_step_id:uint32|null,
 *     type_material_relationship_step_id:uint32|null,
 *     definition_name:string[1..1000]|null};
 *   component:null|{role:layer|constituent|assembly_part,
 *     source_step_id:uint32,material_step_id:uint32|null,
 *     material_name:string[1..1000],
 *     association_origin:occurrence|type|aggregate,
 *     relationship_step_id:uint32,overridden_relationship_step_id:uint32|null,
 *     parent_physical_scope_id:Id,
 *     coverage:complete_layer_partition|disjoint_filled_solid_partition|
 *       declared_aggregate_parts,
 *     source_fraction:Fraction|null,
 *     source_fraction_basis:mass|volume|area|count|unknown};
 *   issues:BASE.ImportIssue[0..128].
 *
 * QuantityInterpretationInput has every legacy Input field. Its
 * quantity_acceptance additionally permits accept_geometry_value and
 * accept_assembly_value; it requires quantity_derivation_revision:Ref|null and
 * accepted_measurement_semantics:the exact measurement_kind above|none.
 * Inclusion requires an exact proof and its displayed measurement semantics;
 * exclusion requires null proof, none semantics and legacy exclusion gates.
 * QuantityInterpretationReceipt has the legacy Receipt fields with the same
 * widened acceptance enum plus quantity_derivation_revision:Ref|null and
 * accepted_measurement_semantics. It is a separate immutable schema kind.
 *
 * Component observations already contain absolute measured/allocated amounts.
 * MU.fraction is not a second multiplier. MU.assembly_path contains ancestor
 * physical_scope_ids; including an ancestor and its parts is forbidden.
 */
BcStatus bc_ifc_quantity_interpretation_build(
    BcAllocator *, BcSchemaRegistry *, const char *workspace_id, const char *actor,
    yyjson_val *input, const BcIfcInterpretationSource *,
    const BcIfcInterpretationMetadata *, BcJson *publication, BcError *);
BcStatus bc_ifc_quantity_interpretation_publish(
    BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
    yyjson_val *input, const BcIfcInterpretationMetadata *, BcJson *receipt, BcError *);
BcStatus bc_ifc_quantity_derivation_get(
    BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *quantity_id,
    BcJson *proof, char project_id[37], BcError *);
BcStatus bc_ifc_quantity_interpretation_get(
    BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *receipt_id,
    BcJson *receipt, char project_id[37], BcError *);
#endif
