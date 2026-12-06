#ifndef BC_IFC_REPLACEMENT_H
#define BC_IFC_REPLACEMENT_H
#include "bc/base_import_jobs.h"

/* Additive ifc_rt protocol. All RevisionRef values are exact BASE record pins;
 * hashes use BC_CANONICAL_BASE. Frozen BASE and QI definitions are unchanged.
 * Metadata is server generated. Confirmation creates a new immutable mapping
 * revision; it never mutates a proposed/rejected/confirmed record. */
typedef struct {
    const char *id, *created_at, *expires_at;
} BcIfcReplacementMetadata;

/* ReplacementPreviewInput:
 * {import_id:UUID, expected_project_revision:RevisionRef,
 *  prepared_dataset_revision:RevisionRef, previous_model_revision:RevisionRef}
 *
 * ReplacementPreview:
 * {id,workspace_id,created_at,created_by,project_id,
 *  source_project_revision,previous_model_revision,previous_dataset_revision,
 *  prepared_dataset_revision,new_model_revision,import_id,source_artifacts[],
 *  active_roots_hash,active_roots[],changes[],counts,issues[],expires_at,preview_hash}
 * active_roots: {namespace,slot_kind,slot_id,record_kind,revision:RevisionRef,
 *                disposition:preserve|replace_quantity_selections|replace_mapping|
 *                  replace_mapping_rules|remap_scope|remap_lifecycle|retire_review}
 * change: {id,source_element_revision:RevisionRef|null,
 *          target_element_revision:RevisionRef|null,
 *          change_types[],source_name:string|null,target_name:string|null,
 *          source_geometry_hash:Hash|null,target_geometry_hash:Hash|null,
 *          geometry_state:known|unresolved,reason:string}
 * change_types / counts keys: added,removed,quantity_changed,
 *   geometry_source_changed,name_only,unchanged,ambiguous.
 * A GUID/name proposal never grants identity or review authority. */
BcStatus bc_ifc_replacement_preview_create(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                           const char *project_id, yyjson_val *input,
                                           const BcIfcReplacementMetadata *, BcJson *, BcError *);

/* IdentityMappingInput:
 * {preview_hash:Hash,previous_mapping_revision:RevisionRef|null,groups[],reason}
 * group: {id:UUID,kind:one_to_one|split|merge,
 *   source_material_use_revisions:RevisionRef[1..256],
 *   target_material_use_revisions:RevisionRef[1..256],
 *   source_quantity_revisions:RevisionRef[0..256],
 *   target_quantity_revisions:RevisionRef[0..256],
 *   quantity_mode:target_source_qto|transfer_manual_override|none,
 *   transfer_product_mapping:boolean,target_inclusion:included|excluded,
 *   evidence_refs:RevisionRef[1..512],reason:string,
 *   exclusion_reason?:string,scope_rule_id?:Identifier}
 * All group IDs and source/target material ownership are unique across groups.
 * one_to_one has 1:1; split has 1:N; merge has N:1, with N>=2.
 *
 * IdentityMappingRevision:
 * {id,workspace_id,created_at,created_by,project_id,preview_revision:RevisionRef,
 *  previous_revision:RevisionRef|null,status:proposed|confirmed|rejected,
 *  groups[],partition_proofs[],transfers[],evidence[],
 *  material_uses:MaterialUseRevision[],quantity_selections:QuantitySelection[],
 *  mapping_rules:MappingRule[],resource_replacements:RevisionedResource[],
 *  required_evidence_hashes:Hash[],required_transfer_subject_hashes:Hash[],
 *  accepted_evidence_hashes:Hash[],accepted_transfer_subject_hashes:Hash[],
 *  confirmed_by:string|null,confirmed_at:UtcTimestamp|null,reason,content_hash}
 *
 * partition_proof: {group_id:UUID,
 *   kind:one_to_one|axis_aligned_rectangular_extruded_solids,
 *   state:verified|unresolved,reason,
 *   source_solids[],target_solids[],weights[]}
 * solid: {element_revision:RevisionRef,artifact_revision:RevisionRef,
 *   geometry_hash:Hash,unit_id:const("m"),min:[Decimal,Decimal,Decimal],
 *   max:[Decimal,Decimal,Decimal],volume:PositiveDecimal}
 * weight: {source_material_use_revision:RevisionRef,
 *   target_material_use_revision:RevisionRef,fraction:PositiveDecimal}
 * Only complete filled rectangular IfcExtrudedAreaSolid geometry with resolved
 * axis-aligned placement/units can prove split/merge volume partitions. Source
 * bounding boxes alone, unsupported bodies and rotations stay unresolved.
 * Fractions and conservation use exact decimal arithmetic. Volume weights never
 * silently allocate mass/area/count. Numerical uncertainty is not rounded away.
 *
 * transfer: {id:UUID,group_id:UUID,
 *   subject_type:quantity_observation|mapping_decision,
 *   subject_revision:RevisionRef,subject:QuantityObservation|MappingDecision,
 *   source_revisions:RevisionRef[],dependency_hashes:Hash[],
 *   derivation:string,requires_new_review:const(true)}
 * evidence: exact new Evidence records, including source_text and locator.
 * Server derives all solids, weights, subjects and dependency hashes from the
 * pinned source closure. HTTP input never supplies geometry coordinates or a
 * manufactured domain/review record. New subjects are reviewable intentions;
 * proposed/confirmed mapping records are not active numerical roots. */
BcStatus bc_ifc_identity_mapping_create(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                        const char *preview_id, yyjson_val *input,
                                        const BcIfcReplacementMetadata *, BcJson *, BcError *);

/* MappingConfirmInput:
 * {content_hash:Hash,decision:confirmed|rejected,
 *  accepted_evidence_hashes:Hash[],accepted_transfer_subject_hashes:Hash[],reason}
 * Confirmation requires BOTH editor and reviewer. Accepted hashes must equal
 * the displayed required sets; old current reviews and both source grants are
 * independently rechecked. This is an explicit review intent, not inheritance
 * of any old approval. The final worker publishes ordinary new Evidence,
 * Quantity and Mapping ReviewDecision records atomically with replacement. */
BcStatus bc_ifc_identity_mapping_confirm(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                         const char *mapping_id, yyjson_val *input,
                                         const BcIfcReplacementMetadata *, BcJson *, BcError *);

/* ReplacementCommitInput:
 * {preview_hash:Hash,confirmed_mapping_revision:RevisionRef|null,
 *  discard_unmapped_bindings:boolean,retire_resource_revisions:RevisionRef[],
 *  acknowledged_issue_codes:Identifier[],reason:string}
 * Caller owns the Project If-Match guard and HTTP idempotency reservation.
 * Uses the existing durable import_commit job kind. The separate payload is
 * immutable and is recognized by the BASE worker before the initial-import
 * publisher. Receipt id equals job_id; Job.result points to accepted Dataset.
 * Every final phase independently checks current BOTH roles, old exact review
 * heads, old/new source bytes+ACL, Project/Model/Dataset/resource CAS and lease.
 * No immutable historical record/edge or Scenario is rewritten. */
BcStatus bc_ifc_replacement_commit_enqueue(BcStore *, BcSchemaRegistry *, const BcJobsConfig *,
                                           const char *preview_id, const char *idempotency_key,
                                           const char *expected_project_hash, yyjson_val *input,
                                           const BcBaseImportCommitMetadata *, BcJson *, BcError *);

/* ReplacementReceipt:
 * {id,workspace_id,created_at,created_by,project_id,import_id,job_id,
 *  preview_revision:RevisionRef,confirmed_mapping_revision:RevisionRef|null,
 *  source_project_revision,previous_model_revision,previous_dataset_revision,
 *  project_revision,model_revision,dataset_revision,resource_revisions[],
 *  retired_roots[],material_use_revisions:RevisionRef[],
 *  quantity_revisions:RevisionRef[],mapping_revisions:RevisionRef[],
 *  review_revisions:RevisionRef[],source_artifacts:RevisionRef[],content_hash}
 * Read definition is exactly ReplacementPreview, IdentityMappingRevision, or
 * ReplacementReceipt. It rechecks current membership/project/source ACL/bytes;
 * historical reads never require that their Project pin is still current. */
BcStatus bc_ifc_replacement_get(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                const char *definition, const char *id, BcJson *, char project_id[37],
                                BcError *);
#endif
