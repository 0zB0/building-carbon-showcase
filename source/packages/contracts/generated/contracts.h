/* Generated borrowed views. Keep the BcJson document alive; decode validates first. */
#ifndef BC_GENERATED_CONTRACTS_H
#define BC_GENERATED_CONTRACTS_H
#include "bc/schema.h"
typedef struct { yyjson_val *value; } BcBase_Root;
static inline BcStatus bc_base_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_Id;
static inline BcStatus bc_base_Id_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Id *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Id", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_Hash;
static inline BcStatus bc_base_Hash_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Hash *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Hash", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_Decimal;
static inline BcStatus bc_base_Decimal_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Decimal *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Decimal", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_NonnegativeDecimal;
static inline BcStatus bc_base_NonnegativeDecimal_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_NonnegativeDecimal *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "NonnegativeDecimal", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_PositiveDecimal;
static inline BcStatus bc_base_PositiveDecimal_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_PositiveDecimal *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "PositiveDecimal", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_Fraction;
static inline BcStatus bc_base_Fraction_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Fraction *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Fraction", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_UtcTimestamp;
static inline BcStatus bc_base_UtcTimestamp_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_UtcTimestamp *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "UtcTimestamp", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_Identifier;
static inline BcStatus bc_base_Identifier_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Identifier *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Identifier", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_RevisionRef;
static inline BcStatus bc_base_RevisionRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RevisionRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RevisionRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_RevisionRef_get_id(BcBase_RevisionRef view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_RevisionRef_get_content_hash(BcBase_RevisionRef view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ModuleRef;
static inline BcStatus bc_base_ModuleRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ModuleRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ModuleRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ModuleRef_get_registry_revision_id(BcBase_ModuleRef view) {
  return yyjson_obj_get(view.value, "registry_revision_id");
}
static inline yyjson_val *bc_base_ModuleRef_get_module_id(BcBase_ModuleRef view) {
  return yyjson_obj_get(view.value, "module_id");
}
typedef struct { yyjson_val *value; } BcBase_UnitRef;
static inline BcStatus bc_base_UnitRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_UnitRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "UnitRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_UnitRef_get_registry_revision_id(BcBase_UnitRef view) {
  return yyjson_obj_get(view.value, "registry_revision_id");
}
static inline yyjson_val *bc_base_UnitRef_get_unit_id(BcBase_UnitRef view) {
  return yyjson_obj_get(view.value, "unit_id");
}
static inline yyjson_val *bc_base_UnitRef_get_dimension(BcBase_UnitRef view) {
  return yyjson_obj_get(view.value, "dimension");
}
typedef struct { yyjson_val *value; } BcBase_Measurement;
static inline BcStatus bc_base_Measurement_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Measurement *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Measurement", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_Measurement_get_value(BcBase_Measurement view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_base_Measurement_get_unit(BcBase_Measurement view) {
  return yyjson_obj_get(view.value, "unit");
}
typedef struct { yyjson_val *value; } BcBase_DataStatus;
static inline BcStatus bc_base_DataStatus_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DataStatus *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DataStatus", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_DataStatus_get_acquisition(BcBase_DataStatus view) {
  return yyjson_obj_get(view.value, "acquisition");
}
static inline yyjson_val *bc_base_DataStatus_get_review(BcBase_DataStatus view) {
  return yyjson_obj_get(view.value, "review");
}
static inline yyjson_val *bc_base_DataStatus_get_representativeness(BcBase_DataStatus view) {
  return yyjson_obj_get(view.value, "representativeness");
}
typedef struct { yyjson_val *value; } BcBase_SourceLocator;
static inline BcStatus bc_base_SourceLocator_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_SourceLocator *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "SourceLocator", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_Evidence;
static inline BcStatus bc_base_Evidence_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Evidence *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Evidence", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_Evidence_get_id(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_Evidence_get_workspace_id(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_Evidence_get_created_at(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_Evidence_get_created_by(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_Evidence_get_source_document_id(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "source_document_id");
}
static inline yyjson_val *bc_base_Evidence_get_source_content_hash(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "source_content_hash");
}
static inline yyjson_val *bc_base_Evidence_get_locator(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "locator");
}
static inline yyjson_val *bc_base_Evidence_get_source_text(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "source_text");
}
static inline yyjson_val *bc_base_Evidence_get_supported_claim(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "supported_claim");
}
static inline yyjson_val *bc_base_Evidence_get_content_hash(BcBase_Evidence view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_QuantityObservation;
static inline BcStatus bc_base_QuantityObservation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_QuantityObservation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "QuantityObservation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_QuantityObservation_get_id(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_QuantityObservation_get_workspace_id(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_QuantityObservation_get_created_at(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_QuantityObservation_get_created_by(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_QuantityObservation_get_subject_id(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_QuantityObservation_get_raw_value(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "raw_value");
}
static inline yyjson_val *bc_base_QuantityObservation_get_raw_unit(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "raw_unit");
}
static inline yyjson_val *bc_base_QuantityObservation_get_value_state(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "value_state");
}
static inline yyjson_val *bc_base_QuantityObservation_get_value(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_base_QuantityObservation_get_unit(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "unit");
}
static inline yyjson_val *bc_base_QuantityObservation_get_quantity_semantics(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "quantity_semantics");
}
static inline yyjson_val *bc_base_QuantityObservation_get_net_gross(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "net_gross");
}
static inline yyjson_val *bc_base_QuantityObservation_get_measurement_basis(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "measurement_basis");
}
static inline yyjson_val *bc_base_QuantityObservation_get_method(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "method");
}
static inline yyjson_val *bc_base_QuantityObservation_get_source_path(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "source_path");
}
static inline yyjson_val *bc_base_QuantityObservation_get_evidence_ids(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_QuantityObservation_get_geometry_quality(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "geometry_quality");
}
static inline yyjson_val *bc_base_QuantityObservation_get_algorithm_revision(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "algorithm_revision");
}
static inline yyjson_val *bc_base_QuantityObservation_get_tolerance(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "tolerance");
}
static inline yyjson_val *bc_base_QuantityObservation_get_status(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_QuantityObservation_get_content_hash(BcBase_QuantityObservation view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ReferenceCondition;
static inline BcStatus bc_base_ReferenceCondition_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ReferenceCondition *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ReferenceCondition", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ReferenceCondition_get_property_id(BcBase_ReferenceCondition view) {
  return yyjson_obj_get(view.value, "property_id");
}
static inline yyjson_val *bc_base_ReferenceCondition_get_operator(BcBase_ReferenceCondition view) {
  return yyjson_obj_get(view.value, "operator");
}
static inline yyjson_val *bc_base_ReferenceCondition_get_value(BcBase_ReferenceCondition view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_base_ReferenceCondition_get_evidence_ids(BcBase_ReferenceCondition view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_ReferenceCondition_get_property_namespace(BcBase_ReferenceCondition view) {
  return yyjson_obj_get(view.value, "property_namespace");
}
static inline yyjson_val *bc_base_ReferenceCondition_get_property_revision(BcBase_ReferenceCondition view) {
  return yyjson_obj_get(view.value, "property_revision");
}
typedef struct { yyjson_val *value; } BcBase_ReferenceBasis;
static inline BcStatus bc_base_ReferenceBasis_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ReferenceBasis *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ReferenceBasis", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ReferenceBasis_get_quantity(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_base_ReferenceBasis_get_unit(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "unit");
}
static inline yyjson_val *bc_base_ReferenceBasis_get_basis_kind(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "basis_kind");
}
static inline yyjson_val *bc_base_ReferenceBasis_get_product_variant_id(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "product_variant_id");
}
static inline yyjson_val *bc_base_ReferenceBasis_get_conditions(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "conditions");
}
static inline yyjson_val *bc_base_ReferenceBasis_get_included_component_ids(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "included_component_ids");
}
static inline yyjson_val *bc_base_ReferenceBasis_get_coverage_status(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "coverage_status");
}
static inline yyjson_val *bc_base_ReferenceBasis_get_evidence_ids(BcBase_ReferenceBasis view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_ConversionObservation;
static inline BcStatus bc_base_ConversionObservation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ConversionObservation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ConversionObservation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ConversionObservation_get_id(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ConversionObservation_get_workspace_id(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ConversionObservation_get_created_at(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ConversionObservation_get_created_by(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ConversionObservation_get_kind(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_base_ConversionObservation_get_input_unit(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "input_unit");
}
static inline yyjson_val *bc_base_ConversionObservation_get_output_unit(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "output_unit");
}
static inline yyjson_val *bc_base_ConversionObservation_get_multiplier(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "multiplier");
}
static inline yyjson_val *bc_base_ConversionObservation_get_conditions(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "conditions");
}
static inline yyjson_val *bc_base_ConversionObservation_get_evidence_ids(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_ConversionObservation_get_content_hash(BcBase_ConversionObservation view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_MethodReference;
static inline BcStatus bc_base_MethodReference_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MethodReference *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MethodReference", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MethodReference_get_method_revision_id(BcBase_MethodReference view) {
  return yyjson_obj_get(view.value, "method_revision_id");
}
static inline yyjson_val *bc_base_MethodReference_get_family(BcBase_MethodReference view) {
  return yyjson_obj_get(view.value, "family");
}
static inline yyjson_val *bc_base_MethodReference_get_edition(BcBase_MethodReference view) {
  return yyjson_obj_get(view.value, "edition");
}
static inline yyjson_val *bc_base_MethodReference_get_characterization_package(BcBase_MethodReference view) {
  return yyjson_obj_get(view.value, "characterization_package");
}
static inline yyjson_val *bc_base_MethodReference_get_characterization_revision(BcBase_MethodReference view) {
  return yyjson_obj_get(view.value, "characterization_revision");
}
static inline yyjson_val *bc_base_MethodReference_get_time_horizon_years(BcBase_MethodReference view) {
  return yyjson_obj_get(view.value, "time_horizon_years");
}
static inline yyjson_val *bc_base_MethodReference_get_biogenic_accounting(BcBase_MethodReference view) {
  return yyjson_obj_get(view.value, "biogenic_accounting");
}
typedef struct { yyjson_val *value; } BcBase_ImpactObservation;
static inline BcStatus bc_base_ImpactObservation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ImpactObservation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ImpactObservation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ImpactObservation_get_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_workspace_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_created_at(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ImpactObservation_get_created_by(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ImpactObservation_get_product_variant_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "product_variant_id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_declaration_revision_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "declaration_revision_id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_method(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "method");
}
static inline yyjson_val *bc_base_ImpactObservation_get_indicator_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "indicator_id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_numerator_unit(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "numerator_unit");
}
static inline yyjson_val *bc_base_ImpactObservation_get_module_registry_revision_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "module_registry_revision_id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_covered_module_ids(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "covered_module_ids");
}
static inline yyjson_val *bc_base_ImpactObservation_get_source_scenario_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "source_scenario_id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_reference_basis(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "reference_basis");
}
static inline yyjson_val *bc_base_ImpactObservation_get_declaration_state(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "declaration_state");
}
static inline yyjson_val *bc_base_ImpactObservation_get_raw_value(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "raw_value");
}
static inline yyjson_val *bc_base_ImpactObservation_get_raw_code(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "raw_code");
}
static inline yyjson_val *bc_base_ImpactObservation_get_value(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_base_ImpactObservation_get_evidence_ids(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_ImpactObservation_get_reason(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ImpactObservation_get_rule_id(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "rule_id");
}
static inline yyjson_val *bc_base_ImpactObservation_get_status(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_ImpactObservation_get_content_hash(BcBase_ImpactObservation view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ModuleDefinition;
static inline BcStatus bc_base_ModuleDefinition_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ModuleDefinition *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ModuleDefinition", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ModuleDefinition_get_module_id(BcBase_ModuleDefinition view) {
  return yyjson_obj_get(view.value, "module_id");
}
static inline yyjson_val *bc_base_ModuleDefinition_get_label(BcBase_ModuleDefinition view) {
  return yyjson_obj_get(view.value, "label");
}
static inline yyjson_val *bc_base_ModuleDefinition_get_parent_module_id(BcBase_ModuleDefinition view) {
  return yyjson_obj_get(view.value, "parent_module_id");
}
static inline yyjson_val *bc_base_ModuleDefinition_get_atomic_module_ids(BcBase_ModuleDefinition view) {
  return yyjson_obj_get(view.value, "atomic_module_ids");
}
static inline yyjson_val *bc_base_ModuleDefinition_get_standard_reference(BcBase_ModuleDefinition view) {
  return yyjson_obj_get(view.value, "standard_reference");
}
typedef struct { yyjson_val *value; } BcBase_UnitDefinition;
static inline BcStatus bc_base_UnitDefinition_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_UnitDefinition *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "UnitDefinition", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_UnitDefinition_get_unit_id(BcBase_UnitDefinition view) {
  return yyjson_obj_get(view.value, "unit_id");
}
static inline yyjson_val *bc_base_UnitDefinition_get_dimension(BcBase_UnitDefinition view) {
  return yyjson_obj_get(view.value, "dimension");
}
static inline yyjson_val *bc_base_UnitDefinition_get_scale_to_si(BcBase_UnitDefinition view) {
  return yyjson_obj_get(view.value, "scale_to_si");
}
static inline yyjson_val *bc_base_UnitDefinition_get_si_unit_id(BcBase_UnitDefinition view) {
  return yyjson_obj_get(view.value, "si_unit_id");
}
typedef struct { yyjson_val *value; } BcBase_ModuleRegistryRevision;
static inline BcStatus bc_base_ModuleRegistryRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ModuleRegistryRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ModuleRegistryRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_id(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_workspace_id(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_created_at(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_created_by(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_registry_id(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "registry_id");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_version(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_immutable(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_modules(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "modules");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_units(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "units");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_methods(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "methods");
}
static inline yyjson_val *bc_base_ModuleRegistryRevision_get_content_hash(BcBase_ModuleRegistryRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ProfileRule;
static inline BcStatus bc_base_ProfileRule_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProfileRule *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProfileRule", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProfileRule_get_rule_id(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "rule_id");
}
static inline yyjson_val *bc_base_ProfileRule_get_rule_kind(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "rule_kind");
}
static inline yyjson_val *bc_base_ProfileRule_get_choice_status(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "choice_status");
}
static inline yyjson_val *bc_base_ProfileRule_get_strategy_id(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "strategy_id");
}
static inline yyjson_val *bc_base_ProfileRule_get_strategy_revision(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "strategy_revision");
}
static inline yyjson_val *bc_base_ProfileRule_get_parameters(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "parameters");
}
static inline yyjson_val *bc_base_ProfileRule_get_reference(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "reference");
}
static inline yyjson_val *bc_base_ProfileRule_get_verification_status(BcBase_ProfileRule view) {
  return yyjson_obj_get(view.value, "verification_status");
}
typedef struct { yyjson_val *value; } BcBase_ReportSet;
static inline BcStatus bc_base_ReportSet_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ReportSet *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ReportSet", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ReportSet_get_report_set_id(BcBase_ReportSet view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_base_ReportSet_get_label(BcBase_ReportSet view) {
  return yyjson_obj_get(view.value, "label");
}
static inline yyjson_val *bc_base_ReportSet_get_module_refs(BcBase_ReportSet view) {
  return yyjson_obj_get(view.value, "module_refs");
}
static inline yyjson_val *bc_base_ReportSet_get_role(BcBase_ReportSet view) {
  return yyjson_obj_get(view.value, "role");
}
static inline yyjson_val *bc_base_ReportSet_get_complete_result_name(BcBase_ReportSet view) {
  return yyjson_obj_get(view.value, "complete_result_name");
}
static inline yyjson_val *bc_base_ReportSet_get_partial_result_name(BcBase_ReportSet view) {
  return yyjson_obj_get(view.value, "partial_result_name");
}
static inline yyjson_val *bc_base_ReportSet_get_factor_selection_rule_id(BcBase_ReportSet view) {
  return yyjson_obj_get(view.value, "factor_selection_rule_id");
}
typedef struct { yyjson_val *value; } BcBase_MethodologyProfileRevision;
static inline BcStatus bc_base_MethodologyProfileRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MethodologyProfileRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MethodologyProfileRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_id(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_workspace_id(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_created_at(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_created_by(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_profile_id(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "profile_id");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_version(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_purpose(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_jurisdiction(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "jurisdiction");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_status(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_immutable(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_module_registry(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "module_registry");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_required_modules(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "required_modules");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_optional_modules(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "optional_modules");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_excluded_modules(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "excluded_modules");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_allowed_methods(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "allowed_methods");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_allowed_indicators(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "allowed_indicators");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_element_scope_rule_ids(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "element_scope_rule_ids");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_functional_equivalent_rule_id(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "functional_equivalent_rule_id");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_area_definition_rule_id(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "area_definition_rule_id");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_reference_period(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "reference_period");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_rules(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "rules");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_report_sets(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "report_sets");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_sources(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "sources");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_normative_compliance_claim(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "normative_compliance_claim");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_content_hash(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_decimal_context(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "decimal_context");
}
static inline yyjson_val *bc_base_MethodologyProfileRevision_get_fixture_tolerances(BcBase_MethodologyProfileRevision view) {
  return yyjson_obj_get(view.value, "fixture_tolerances");
}
typedef struct { yyjson_val *value; } BcBase_MappingPredicate;
static inline BcStatus bc_base_MappingPredicate_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MappingPredicate *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MappingPredicate", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MappingPredicate_get_field(BcBase_MappingPredicate view) {
  return yyjson_obj_get(view.value, "field");
}
static inline yyjson_val *bc_base_MappingPredicate_get_property_id(BcBase_MappingPredicate view) {
  return yyjson_obj_get(view.value, "property_id");
}
static inline yyjson_val *bc_base_MappingPredicate_get_operator(BcBase_MappingPredicate view) {
  return yyjson_obj_get(view.value, "operator");
}
static inline yyjson_val *bc_base_MappingPredicate_get_value(BcBase_MappingPredicate view) {
  return yyjson_obj_get(view.value, "value");
}
typedef struct { yyjson_val *value; } BcBase_MappingRule;
static inline BcStatus bc_base_MappingRule_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MappingRule *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MappingRule", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MappingRule_get_id(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_MappingRule_get_workspace_id(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_MappingRule_get_created_at(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_MappingRule_get_created_by(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_MappingRule_get_rule_id(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "rule_id");
}
static inline yyjson_val *bc_base_MappingRule_get_version(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_MappingRule_get_scope(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "scope");
}
static inline yyjson_val *bc_base_MappingRule_get_scope_id(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_base_MappingRule_get_priority(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "priority");
}
static inline yyjson_val *bc_base_MappingRule_get_conditions(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "conditions");
}
static inline yyjson_val *bc_base_MappingRule_get_target_product_revision(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "target_product_revision");
}
static inline yyjson_val *bc_base_MappingRule_get_application_requirements_revision(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "application_requirements_revision");
}
static inline yyjson_val *bc_base_MappingRule_get_review_state(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_base_MappingRule_get_content_hash(BcBase_MappingRule view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ConditionResult;
static inline BcStatus bc_base_ConditionResult_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ConditionResult *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ConditionResult", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ConditionResult_get_requirement_id(BcBase_ConditionResult view) {
  return yyjson_obj_get(view.value, "requirement_id");
}
static inline yyjson_val *bc_base_ConditionResult_get_status(BcBase_ConditionResult view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_ConditionResult_get_reason(BcBase_ConditionResult view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ConditionResult_get_evidence_ids(BcBase_ConditionResult view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_MappingDecision;
static inline BcStatus bc_base_MappingDecision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MappingDecision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MappingDecision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MappingDecision_get_id(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_MappingDecision_get_workspace_id(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_MappingDecision_get_created_at(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_MappingDecision_get_created_by(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_MappingDecision_get_material_use_id(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "material_use_id");
}
static inline yyjson_val *bc_base_MappingDecision_get_product_revision(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_base_MappingDecision_get_mapping_rule_revision(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "mapping_rule_revision");
}
static inline yyjson_val *bc_base_MappingDecision_get_condition_results(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "condition_results");
}
static inline yyjson_val *bc_base_MappingDecision_get_decision(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_base_MappingDecision_get_reason(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_MappingDecision_get_review_decision_id(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "review_decision_id");
}
static inline yyjson_val *bc_base_MappingDecision_get_content_hash(BcBase_MappingDecision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ReviewRequest;
static inline BcStatus bc_base_ReviewRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ReviewRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ReviewRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ReviewRequest_get_decision(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_base_ReviewRequest_get_reason(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ReviewRequest_get_field_paths(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "field_paths");
}
static inline yyjson_val *bc_base_ReviewRequest_get_reviewed_content_hash(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "reviewed_content_hash");
}
static inline yyjson_val *bc_base_ReviewRequest_get_subject_revision(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "subject_revision");
}
static inline yyjson_val *bc_base_ReviewRequest_get_interpreted_value_hash(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "interpreted_value_hash");
}
static inline yyjson_val *bc_base_ReviewRequest_get_dependency_hashes(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "dependency_hashes");
}
static inline yyjson_val *bc_base_ReviewRequest_get_approval_scope(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "approval_scope");
}
static inline yyjson_val *bc_base_ReviewRequest_get_subject_type(BcBase_ReviewRequest view) {
  return yyjson_obj_get(view.value, "subject_type");
}
typedef struct { yyjson_val *value; } BcBase_ReviewDecision;
static inline BcStatus bc_base_ReviewDecision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ReviewDecision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ReviewDecision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ReviewDecision_get_id(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ReviewDecision_get_workspace_id(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ReviewDecision_get_created_at(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ReviewDecision_get_created_by(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ReviewDecision_get_subject_id(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_ReviewDecision_get_subject_content_hash(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "subject_content_hash");
}
static inline yyjson_val *bc_base_ReviewDecision_get_decision(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_base_ReviewDecision_get_field_paths(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "field_paths");
}
static inline yyjson_val *bc_base_ReviewDecision_get_reason(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ReviewDecision_get_evidence_ids(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_ReviewDecision_get_reviewer_id(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "reviewer_id");
}
static inline yyjson_val *bc_base_ReviewDecision_get_reviewed_at(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "reviewed_at");
}
static inline yyjson_val *bc_base_ReviewDecision_get_subject_revision(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "subject_revision");
}
static inline yyjson_val *bc_base_ReviewDecision_get_interpreted_value_hash(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "interpreted_value_hash");
}
static inline yyjson_val *bc_base_ReviewDecision_get_dependency_hashes(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "dependency_hashes");
}
static inline yyjson_val *bc_base_ReviewDecision_get_approval_scope(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "approval_scope");
}
static inline yyjson_val *bc_base_ReviewDecision_get_subject_type(BcBase_ReviewDecision view) {
  return yyjson_obj_get(view.value, "subject_type");
}
typedef struct { yyjson_val *value; } BcBase_ScenarioChange;
static inline BcStatus bc_base_ScenarioChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ScenarioChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ScenarioChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_DependencyNode;
static inline BcStatus bc_base_DependencyNode_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DependencyNode *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DependencyNode", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_DependencyNode_get_node_id(BcBase_DependencyNode view) {
  return yyjson_obj_get(view.value, "node_id");
}
static inline yyjson_val *bc_base_DependencyNode_get_kind(BcBase_DependencyNode view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_base_DependencyNode_get_revision(BcBase_DependencyNode view) {
  return yyjson_obj_get(view.value, "revision");
}
static inline yyjson_val *bc_base_DependencyNode_get_state(BcBase_DependencyNode view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_DependencyNode_get_reason(BcBase_DependencyNode view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_DependencyEdge;
static inline BcStatus bc_base_DependencyEdge_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DependencyEdge *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DependencyEdge", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_DependencyEdge_get_from_node_id(BcBase_DependencyEdge view) {
  return yyjson_obj_get(view.value, "from_node_id");
}
static inline yyjson_val *bc_base_DependencyEdge_get_to_node_id(BcBase_DependencyEdge view) {
  return yyjson_obj_get(view.value, "to_node_id");
}
static inline yyjson_val *bc_base_DependencyEdge_get_rule_id(BcBase_DependencyEdge view) {
  return yyjson_obj_get(view.value, "rule_id");
}
typedef struct { yyjson_val *value; } BcBase_ChangePreview;
static inline BcStatus bc_base_ChangePreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ChangePreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ChangePreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ChangePreview_get_id(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ChangePreview_get_workspace_id(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ChangePreview_get_created_at(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ChangePreview_get_created_by(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ChangePreview_get_project_id(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_ChangePreview_get_base_scenario_revision(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "base_scenario_revision");
}
static inline yyjson_val *bc_base_ChangePreview_get_project_revision(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_base_ChangePreview_get_changes(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "changes");
}
static inline yyjson_val *bc_base_ChangePreview_get_directly_affected_ids(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "directly_affected_ids");
}
static inline yyjson_val *bc_base_ChangePreview_get_indirectly_affected_ids(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "indirectly_affected_ids");
}
static inline yyjson_val *bc_base_ChangePreview_get_required_reviews(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "required_reviews");
}
static inline yyjson_val *bc_base_ChangePreview_get_unresolved_conditions(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "unresolved_conditions");
}
static inline yyjson_val *bc_base_ChangePreview_get_dependency_nodes(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "dependency_nodes");
}
static inline yyjson_val *bc_base_ChangePreview_get_dependency_edges(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "dependency_edges");
}
static inline yyjson_val *bc_base_ChangePreview_get_preview_hash(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_base_ChangePreview_get_expires_at(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_base_ChangePreview_get_committable(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "committable");
}
static inline yyjson_val *bc_base_ChangePreview_get_proposed_input_state(BcBase_ChangePreview view) {
  return yyjson_obj_get(view.value, "proposed_input_state");
}
typedef struct { yyjson_val *value; } BcBase_ScenarioRevision;
static inline BcStatus bc_base_ScenarioRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ScenarioRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ScenarioRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ScenarioRevision_get_id(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_workspace_id(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_created_at(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_created_by(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_scenario_id(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_project_id(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_version(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_parent_revision(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "parent_revision");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_baseline_revision(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "baseline_revision");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_changes(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "changes");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_dependency_nodes(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "dependency_nodes");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_dependency_edges(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "dependency_edges");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_state(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_immutable(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_content_hash(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_base_project_revision(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "base_project_revision");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_resource_revision_refs(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "resource_revision_refs");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_dataset_revision_refs(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "dataset_revision_refs");
}
static inline yyjson_val *bc_base_ScenarioRevision_get_committed_preview_hash(BcBase_ScenarioRevision view) {
  return yyjson_obj_get(view.value, "committed_preview_hash");
}
typedef struct { yyjson_val *value; } BcBase_CoverageCell;
static inline BcStatus bc_base_CoverageCell_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CoverageCell *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CoverageCell", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CoverageCell_get_scope_id(BcBase_CoverageCell view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_base_CoverageCell_get_module(BcBase_CoverageCell view) {
  return yyjson_obj_get(view.value, "module");
}
static inline yyjson_val *bc_base_CoverageCell_get_state(BcBase_CoverageCell view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_CoverageCell_get_reason(BcBase_CoverageCell view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_CoverageCell_get_rule_id(BcBase_CoverageCell view) {
  return yyjson_obj_get(view.value, "rule_id");
}
static inline yyjson_val *bc_base_CoverageCell_get_evidence_ids(BcBase_CoverageCell view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_CoverageReport;
static inline BcStatus bc_base_CoverageReport_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CoverageReport *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CoverageReport", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CoverageReport_get_completeness(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "completeness");
}
static inline yyjson_val *bc_base_CoverageReport_get_cells(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "cells");
}
static inline yyjson_val *bc_base_CoverageReport_get_element_count(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "element_count");
}
static inline yyjson_val *bc_base_CoverageReport_get_material_use_count(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "material_use_count");
}
static inline yyjson_val *bc_base_CoverageReport_get_known_mass(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "known_mass");
}
static inline yyjson_val *bc_base_CoverageReport_get_total_mass(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "total_mass");
}
static inline yyjson_val *bc_base_CoverageReport_get_unknown_mass_count(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "unknown_mass_count");
}
static inline yyjson_val *bc_base_CoverageReport_get_excluded_scope_ids(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "excluded_scope_ids");
}
static inline yyjson_val *bc_base_CoverageReport_get_limitations(BcBase_CoverageReport view) {
  return yyjson_obj_get(view.value, "limitations");
}
typedef struct { yyjson_val *value; } BcBase_ConversionStep;
static inline BcStatus bc_base_ConversionStep_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ConversionStep *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ConversionStep", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ConversionStep_get_conversion_observation_id(BcBase_ConversionStep view) {
  return yyjson_obj_get(view.value, "conversion_observation_id");
}
static inline yyjson_val *bc_base_ConversionStep_get_input(BcBase_ConversionStep view) {
  return yyjson_obj_get(view.value, "input");
}
static inline yyjson_val *bc_base_ConversionStep_get_multiplier(BcBase_ConversionStep view) {
  return yyjson_obj_get(view.value, "multiplier");
}
static inline yyjson_val *bc_base_ConversionStep_get_output(BcBase_ConversionStep view) {
  return yyjson_obj_get(view.value, "output");
}
static inline yyjson_val *bc_base_ConversionStep_get_evidence_ids(BcBase_ConversionStep view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_CalculationLine;
static inline BcStatus bc_base_CalculationLine_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CalculationLine *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CalculationLine", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CalculationLine_get_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_CalculationLine_get_workspace_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_created_at(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_CalculationLine_get_created_by(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_CalculationLine_get_physical_flow_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "physical_flow_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_event_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "event_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_scope_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_material_use_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "material_use_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_event_time_years(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "event_time_years");
}
static inline yyjson_val *bc_base_CalculationLine_get_activity(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "activity");
}
static inline yyjson_val *bc_base_CalculationLine_get_conversion_steps(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "conversion_steps");
}
static inline yyjson_val *bc_base_CalculationLine_get_factor_observation_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "factor_observation_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_method_revision_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "method_revision_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_indicator_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "indicator_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_module_registry_revision_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "module_registry_revision_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_reporting_module_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "reporting_module_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_covered_module_ids(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "covered_module_ids");
}
static inline yyjson_val *bc_base_CalculationLine_get_coverage_key(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "coverage_key");
}
static inline yyjson_val *bc_base_CalculationLine_get_report_set_id(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_base_CalculationLine_get_result_kgco2e(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "result_kgco2e");
}
static inline yyjson_val *bc_base_CalculationLine_get_evidence_ids(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_CalculationLine_get_stable_line_key(BcBase_CalculationLine view) {
  return yyjson_obj_get(view.value, "stable_line_key");
}
typedef struct { yyjson_val *value; } BcBase_CalculationSnapshot;
static inline BcStatus bc_base_CalculationSnapshot_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CalculationSnapshot *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CalculationSnapshot", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_id(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_workspace_id(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_created_at(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_created_by(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_input_bundle(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "input_bundle");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_lines(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "lines");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_coverage(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "coverage");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_report_totals(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "report_totals");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_state(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_newer_changes_available(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "newer_changes_available");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_immutable(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_result_hash(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_published_at(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "published_at");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_publication_guard(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "publication_guard");
}
static inline yyjson_val *bc_base_CalculationSnapshot_get_assessment_revision_ref(BcBase_CalculationSnapshot view) {
  return yyjson_obj_get(view.value, "assessment_revision_ref");
}
typedef struct { yyjson_val *value; } BcBase_ProviderUsage;
static inline BcStatus bc_base_ProviderUsage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProviderUsage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProviderUsage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProviderUsage_get_provider(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "provider");
}
static inline yyjson_val *bc_base_ProviderUsage_get_model_revision(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_base_ProviderUsage_get_request_id(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "request_id");
}
static inline yyjson_val *bc_base_ProviderUsage_get_state(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_ProviderUsage_get_input_tokens(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "input_tokens");
}
static inline yyjson_val *bc_base_ProviderUsage_get_output_tokens(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "output_tokens");
}
static inline yyjson_val *bc_base_ProviderUsage_get_cost_state(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "cost_state");
}
static inline yyjson_val *bc_base_ProviderUsage_get_cost_amount(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "cost_amount");
}
static inline yyjson_val *bc_base_ProviderUsage_get_currency(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "currency");
}
static inline yyjson_val *bc_base_ProviderUsage_get_pricing_revision(BcBase_ProviderUsage view) {
  return yyjson_obj_get(view.value, "pricing_revision");
}
typedef struct { yyjson_val *value; } BcBase_JobAttempt;
static inline BcStatus bc_base_JobAttempt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_JobAttempt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "JobAttempt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_JobAttempt_get_attempt(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "attempt");
}
static inline yyjson_val *bc_base_JobAttempt_get_worker_id(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "worker_id");
}
static inline yyjson_val *bc_base_JobAttempt_get_fencing_token(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "fencing_token");
}
static inline yyjson_val *bc_base_JobAttempt_get_lease_expires_at(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "lease_expires_at");
}
static inline yyjson_val *bc_base_JobAttempt_get_heartbeat_at(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "heartbeat_at");
}
static inline yyjson_val *bc_base_JobAttempt_get_started_at(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "started_at");
}
static inline yyjson_val *bc_base_JobAttempt_get_ended_at(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "ended_at");
}
static inline yyjson_val *bc_base_JobAttempt_get_error_class(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "error_class");
}
static inline yyjson_val *bc_base_JobAttempt_get_provider_usage(BcBase_JobAttempt view) {
  return yyjson_obj_get(view.value, "provider_usage");
}
typedef struct { yyjson_val *value; } BcBase_Job;
static inline BcStatus bc_base_Job_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Job *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Job", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_Job_get_id(BcBase_Job view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_Job_get_workspace_id(BcBase_Job view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_Job_get_created_at(BcBase_Job view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_Job_get_created_by(BcBase_Job view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_Job_get_project_id(BcBase_Job view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_Job_get_operation(BcBase_Job view) {
  return yyjson_obj_get(view.value, "operation");
}
static inline yyjson_val *bc_base_Job_get_state(BcBase_Job view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_Job_get_input_hash(BcBase_Job view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_base_Job_get_idempotency_key(BcBase_Job view) {
  return yyjson_obj_get(view.value, "idempotency_key");
}
static inline yyjson_val *bc_base_Job_get_attempts(BcBase_Job view) {
  return yyjson_obj_get(view.value, "attempts");
}
static inline yyjson_val *bc_base_Job_get_progress(BcBase_Job view) {
  return yyjson_obj_get(view.value, "progress");
}
static inline yyjson_val *bc_base_Job_get_result(BcBase_Job view) {
  return yyjson_obj_get(view.value, "result");
}
static inline yyjson_val *bc_base_Job_get_failure(BcBase_Job view) {
  return yyjson_obj_get(view.value, "failure");
}
static inline yyjson_val *bc_base_Job_get_cancel_requested_at(BcBase_Job view) {
  return yyjson_obj_get(view.value, "cancel_requested_at");
}
static inline yyjson_val *bc_base_Job_get_updated_at(BcBase_Job view) {
  return yyjson_obj_get(view.value, "updated_at");
}
typedef struct { yyjson_val *value; } BcBase_Problem;
static inline BcStatus bc_base_Problem_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Problem *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Problem", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_Problem_get_type(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_Problem_get_title(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "title");
}
static inline yyjson_val *bc_base_Problem_get_status(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_Problem_get_code(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "code");
}
static inline yyjson_val *bc_base_Problem_get_detail(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "detail");
}
static inline yyjson_val *bc_base_Problem_get_request_id(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "request_id");
}
static inline yyjson_val *bc_base_Problem_get_instance(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "instance");
}
static inline yyjson_val *bc_base_Problem_get_data_path(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "data_path");
}
static inline yyjson_val *bc_base_Problem_get_allowed_next_action(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "allowed_next_action");
}
static inline yyjson_val *bc_base_Problem_get_issues(BcBase_Problem view) {
  return yyjson_obj_get(view.value, "issues");
}
typedef struct { yyjson_val *value; } BcBase_ProjectCreate;
static inline BcStatus bc_base_ProjectCreate_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProjectCreate *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProjectCreate", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProjectCreate_get_name(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "name");
}
static inline yyjson_val *bc_base_ProjectCreate_get_assessment_purpose(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "assessment_purpose");
}
static inline yyjson_val *bc_base_ProjectCreate_get_location(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "location");
}
static inline yyjson_val *bc_base_ProjectCreate_get_functional_equivalent(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "functional_equivalent");
}
static inline yyjson_val *bc_base_ProjectCreate_get_reference_period(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "reference_period");
}
static inline yyjson_val *bc_base_ProjectCreate_get_methodology_profile_revision_id(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision_id");
}
static inline yyjson_val *bc_base_ProjectCreate_get_assessment_start_year(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "assessment_start_year");
}
static inline yyjson_val *bc_base_ProjectCreate_get_assessment_stage(BcBase_ProjectCreate view) {
  return yyjson_obj_get(view.value, "assessment_stage");
}
typedef struct { yyjson_val *value; } BcBase_Project;
static inline BcStatus bc_base_Project_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Project *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Project", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_Project_get_id(BcBase_Project view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_Project_get_workspace_id(BcBase_Project view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_Project_get_created_at(BcBase_Project view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_Project_get_created_by(BcBase_Project view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_Project_get_name(BcBase_Project view) {
  return yyjson_obj_get(view.value, "name");
}
static inline yyjson_val *bc_base_Project_get_assessment_purpose(BcBase_Project view) {
  return yyjson_obj_get(view.value, "assessment_purpose");
}
static inline yyjson_val *bc_base_Project_get_location(BcBase_Project view) {
  return yyjson_obj_get(view.value, "location");
}
static inline yyjson_val *bc_base_Project_get_functional_equivalent(BcBase_Project view) {
  return yyjson_obj_get(view.value, "functional_equivalent");
}
static inline yyjson_val *bc_base_Project_get_reference_period(BcBase_Project view) {
  return yyjson_obj_get(view.value, "reference_period");
}
static inline yyjson_val *bc_base_Project_get_methodology_profile_revision_id(BcBase_Project view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision_id");
}
static inline yyjson_val *bc_base_Project_get_version(BcBase_Project view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_Project_get_content_hash(BcBase_Project view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_base_Project_get_status(BcBase_Project view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_Project_get_updated_at(BcBase_Project view) {
  return yyjson_obj_get(view.value, "updated_at");
}
static inline yyjson_val *bc_base_Project_get_assessment_start_year(BcBase_Project view) {
  return yyjson_obj_get(view.value, "assessment_start_year");
}
static inline yyjson_val *bc_base_Project_get_assessment_stage(BcBase_Project view) {
  return yyjson_obj_get(view.value, "assessment_stage");
}
static inline yyjson_val *bc_base_Project_get_project_id(BcBase_Project view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_Project_get_active_dataset_revision_refs(BcBase_Project view) {
  return yyjson_obj_get(view.value, "active_dataset_revision_refs");
}
typedef struct { yyjson_val *value; } BcBase_ProjectPatch;
static inline BcStatus bc_base_ProjectPatch_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProjectPatch *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProjectPatch", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProjectPatch_get_name(BcBase_ProjectPatch view) {
  return yyjson_obj_get(view.value, "name");
}
static inline yyjson_val *bc_base_ProjectPatch_get_assessment_purpose(BcBase_ProjectPatch view) {
  return yyjson_obj_get(view.value, "assessment_purpose");
}
static inline yyjson_val *bc_base_ProjectPatch_get_functional_equivalent(BcBase_ProjectPatch view) {
  return yyjson_obj_get(view.value, "functional_equivalent");
}
static inline yyjson_val *bc_base_ProjectPatch_get_status(BcBase_ProjectPatch view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_ProjectPatch_get_assessment_start_year(BcBase_ProjectPatch view) {
  return yyjson_obj_get(view.value, "assessment_start_year");
}
static inline yyjson_val *bc_base_ProjectPatch_get_assessment_stage(BcBase_ProjectPatch view) {
  return yyjson_obj_get(view.value, "assessment_stage");
}
typedef struct { yyjson_val *value; } BcBase_SourceInput;
static inline BcStatus bc_base_SourceInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_SourceInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "SourceInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_ImportRequest;
static inline BcStatus bc_base_ImportRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ImportRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ImportRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ImportRequest_get_import_kind(BcBase_ImportRequest view) {
  return yyjson_obj_get(view.value, "import_kind");
}
static inline yyjson_val *bc_base_ImportRequest_get_sources(BcBase_ImportRequest view) {
  return yyjson_obj_get(view.value, "sources");
}
static inline yyjson_val *bc_base_ImportRequest_get_previous_model_revision_id(BcBase_ImportRequest view) {
  return yyjson_obj_get(view.value, "previous_model_revision_id");
}
static inline yyjson_val *bc_base_ImportRequest_get_external_processing(BcBase_ImportRequest view) {
  return yyjson_obj_get(view.value, "external_processing");
}
static inline yyjson_val *bc_base_ImportRequest_get_reason(BcBase_ImportRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_ImportMultipartRequest;
static inline BcStatus bc_base_ImportMultipartRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ImportMultipartRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ImportMultipartRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ImportMultipartRequest_get_import_kind(BcBase_ImportMultipartRequest view) {
  return yyjson_obj_get(view.value, "import_kind");
}
static inline yyjson_val *bc_base_ImportMultipartRequest_get_files(BcBase_ImportMultipartRequest view) {
  return yyjson_obj_get(view.value, "files");
}
static inline yyjson_val *bc_base_ImportMultipartRequest_get_external_processing(BcBase_ImportMultipartRequest view) {
  return yyjson_obj_get(view.value, "external_processing");
}
static inline yyjson_val *bc_base_ImportMultipartRequest_get_reason(BcBase_ImportMultipartRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_ImportIssue;
static inline BcStatus bc_base_ImportIssue_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ImportIssue *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ImportIssue", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ImportIssue_get_code(BcBase_ImportIssue view) {
  return yyjson_obj_get(view.value, "code");
}
static inline yyjson_val *bc_base_ImportIssue_get_severity(BcBase_ImportIssue view) {
  return yyjson_obj_get(view.value, "severity");
}
static inline yyjson_val *bc_base_ImportIssue_get_subject_id(BcBase_ImportIssue view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_ImportIssue_get_path(BcBase_ImportIssue view) {
  return yyjson_obj_get(view.value, "path");
}
static inline yyjson_val *bc_base_ImportIssue_get_detail(BcBase_ImportIssue view) {
  return yyjson_obj_get(view.value, "detail");
}
static inline yyjson_val *bc_base_ImportIssue_get_allowed_next_action(BcBase_ImportIssue view) {
  return yyjson_obj_get(view.value, "allowed_next_action");
}
typedef struct { yyjson_val *value; } BcBase_ImportPreview;
static inline BcStatus bc_base_ImportPreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ImportPreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ImportPreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ImportPreview_get_id(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ImportPreview_get_workspace_id(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ImportPreview_get_created_at(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ImportPreview_get_created_by(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ImportPreview_get_project_id(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_ImportPreview_get_project_revision(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_base_ImportPreview_get_source_hashes(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "source_hashes");
}
static inline yyjson_val *bc_base_ImportPreview_get_state(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_ImportPreview_get_added_count(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "added_count");
}
static inline yyjson_val *bc_base_ImportPreview_get_removed_count(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "removed_count");
}
static inline yyjson_val *bc_base_ImportPreview_get_changed_count(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "changed_count");
}
static inline yyjson_val *bc_base_ImportPreview_get_issues(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_base_ImportPreview_get_preview_hash(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_base_ImportPreview_get_committable(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "committable");
}
static inline yyjson_val *bc_base_ImportPreview_get_expires_at(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_base_ImportPreview_get_dataset_revision_ref(BcBase_ImportPreview view) {
  return yyjson_obj_get(view.value, "dataset_revision_ref");
}
typedef struct { yyjson_val *value; } BcBase_CommitRequest;
static inline BcStatus bc_base_CommitRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CommitRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CommitRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CommitRequest_get_preview_hash(BcBase_CommitRequest view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_base_CommitRequest_get_source_hashes(BcBase_CommitRequest view) {
  return yyjson_obj_get(view.value, "source_hashes");
}
static inline yyjson_val *bc_base_CommitRequest_get_acknowledged_issue_codes(BcBase_CommitRequest view) {
  return yyjson_obj_get(view.value, "acknowledged_issue_codes");
}
typedef struct { yyjson_val *value; } BcBase_MappingPreviewRequest;
static inline BcStatus bc_base_MappingPreviewRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MappingPreviewRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MappingPreviewRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_MappingPreview;
static inline BcStatus bc_base_MappingPreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MappingPreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MappingPreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MappingPreview_get_id(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_MappingPreview_get_workspace_id(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_MappingPreview_get_created_at(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_MappingPreview_get_created_by(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_MappingPreview_get_project_id(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_MappingPreview_get_project_revision(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_base_MappingPreview_get_decisions(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "decisions");
}
static inline yyjson_val *bc_base_MappingPreview_get_issues(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_base_MappingPreview_get_preview_hash(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_base_MappingPreview_get_committable(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "committable");
}
static inline yyjson_val *bc_base_MappingPreview_get_expires_at(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_base_MappingPreview_get_library_identity(BcBase_MappingPreview view) {
  return yyjson_obj_get(view.value, "library_identity");
}
typedef struct { yyjson_val *value; } BcBase_MappingCommitRequest;
static inline BcStatus bc_base_MappingCommitRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MappingCommitRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MappingCommitRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MappingCommitRequest_get_preview_hash(BcBase_MappingCommitRequest view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_base_MappingCommitRequest_get_accepted_decision_ids(BcBase_MappingCommitRequest view) {
  return yyjson_obj_get(view.value, "accepted_decision_ids");
}
static inline yyjson_val *bc_base_MappingCommitRequest_get_reason(BcBase_MappingCommitRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_ScenarioCreateRequest;
static inline BcStatus bc_base_ScenarioCreateRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ScenarioCreateRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ScenarioCreateRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_scenario_id(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_parent_revision_id(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "parent_revision_id");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_baseline_revision_id(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "baseline_revision_id");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_changes(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "changes");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_expected_preview_hash(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "expected_preview_hash");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_reason(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_source_recommendation_revision(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "source_recommendation_revision");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_base_project_revision(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "base_project_revision");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_resource_revision_refs(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "resource_revision_refs");
}
static inline yyjson_val *bc_base_ScenarioCreateRequest_get_dataset_revision_refs(BcBase_ScenarioCreateRequest view) {
  return yyjson_obj_get(view.value, "dataset_revision_refs");
}
typedef struct { yyjson_val *value; } BcBase_ScenarioCreationResult;
static inline BcStatus bc_base_ScenarioCreationResult_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ScenarioCreationResult *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ScenarioCreationResult", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ScenarioCreationResult_get_scenario_revision(BcBase_ScenarioCreationResult view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_base_ScenarioCreationResult_get_change_preview(BcBase_ScenarioCreationResult view) {
  return yyjson_obj_get(view.value, "change_preview");
}
static inline yyjson_val *bc_base_ScenarioCreationResult_get_accepted_recommendation_revision(BcBase_ScenarioCreationResult view) {
  return yyjson_obj_get(view.value, "accepted_recommendation_revision");
}
typedef struct { yyjson_val *value; } BcBase_CalculationRequest;
static inline BcStatus bc_base_CalculationRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CalculationRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CalculationRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CalculationRequest_get_scenario_revision_id(BcBase_CalculationRequest view) {
  return yyjson_obj_get(view.value, "scenario_revision_id");
}
static inline yyjson_val *bc_base_CalculationRequest_get_methodology_profile_revision_id(BcBase_CalculationRequest view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision_id");
}
static inline yyjson_val *bc_base_CalculationRequest_get_report_set_ids(BcBase_CalculationRequest view) {
  return yyjson_obj_get(view.value, "report_set_ids");
}
static inline yyjson_val *bc_base_CalculationRequest_get_allow_partial(BcBase_CalculationRequest view) {
  return yyjson_obj_get(view.value, "allow_partial");
}
static inline yyjson_val *bc_base_CalculationRequest_get_allow_conditional(BcBase_CalculationRequest view) {
  return yyjson_obj_get(view.value, "allow_conditional");
}
static inline yyjson_val *bc_base_CalculationRequest_get_expected_input_hash(BcBase_CalculationRequest view) {
  return yyjson_obj_get(view.value, "expected_input_hash");
}
typedef struct { yyjson_val *value; } BcBase_CalculationLinePage;
static inline BcStatus bc_base_CalculationLinePage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CalculationLinePage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CalculationLinePage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CalculationLinePage_get_items(BcBase_CalculationLinePage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_base_CalculationLinePage_get_next_cursor(BcBase_CalculationLinePage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_base_CalculationLinePage_get_snapshot_id(BcBase_CalculationLinePage view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_base_CalculationLinePage_get_result_hash(BcBase_CalculationLinePage view) {
  return yyjson_obj_get(view.value, "result_hash");
}
typedef struct { yyjson_val *value; } BcBase_ComparisonRequest;
static inline BcStatus bc_base_ComparisonRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ComparisonRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ComparisonRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ComparisonRequest_get_baseline_snapshot_id(BcBase_ComparisonRequest view) {
  return yyjson_obj_get(view.value, "baseline_snapshot_id");
}
static inline yyjson_val *bc_base_ComparisonRequest_get_alternative_snapshot_id(BcBase_ComparisonRequest view) {
  return yyjson_obj_get(view.value, "alternative_snapshot_id");
}
static inline yyjson_val *bc_base_ComparisonRequest_get_report_set_id(BcBase_ComparisonRequest view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_base_ComparisonRequest_get_delta_mode(BcBase_ComparisonRequest view) {
  return yyjson_obj_get(view.value, "delta_mode");
}
typedef struct { yyjson_val *value; } BcBase_Comparison;
static inline BcStatus bc_base_Comparison_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Comparison *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Comparison", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_Comparison_get_id(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_Comparison_get_workspace_id(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_Comparison_get_created_at(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_Comparison_get_created_by(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_Comparison_get_baseline_snapshot_id(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "baseline_snapshot_id");
}
static inline yyjson_val *bc_base_Comparison_get_alternative_snapshot_id(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "alternative_snapshot_id");
}
static inline yyjson_val *bc_base_Comparison_get_status(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_Comparison_get_condition_results(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "condition_results");
}
static inline yyjson_val *bc_base_Comparison_get_baseline_known_kgco2e(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "baseline_known_kgco2e");
}
static inline yyjson_val *bc_base_Comparison_get_alternative_known_kgco2e(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "alternative_known_kgco2e");
}
static inline yyjson_val *bc_base_Comparison_get_delta_kgco2e(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "delta_kgco2e");
}
static inline yyjson_val *bc_base_Comparison_get_percent_saving(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "percent_saving");
}
static inline yyjson_val *bc_base_Comparison_get_percent_saving_unavailable_reason(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "percent_saving_unavailable_reason");
}
static inline yyjson_val *bc_base_Comparison_get_delta_mode(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "delta_mode");
}
static inline yyjson_val *bc_base_Comparison_get_coverage_alignment(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "coverage_alignment");
}
static inline yyjson_val *bc_base_Comparison_get_omitted_baseline_scope_ids(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "omitted_baseline_scope_ids");
}
static inline yyjson_val *bc_base_Comparison_get_omitted_alternative_scope_ids(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "omitted_alternative_scope_ids");
}
static inline yyjson_val *bc_base_Comparison_get_change_attribution(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "change_attribution");
}
static inline yyjson_val *bc_base_Comparison_get_attribution_reason(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "attribution_reason");
}
static inline yyjson_val *bc_base_Comparison_get_report_set_id(BcBase_Comparison view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
typedef struct { yyjson_val *value; } BcBase_ReportRequest;
static inline BcStatus bc_base_ReportRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ReportRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ReportRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ReportRequest_get_snapshot_result_hash(BcBase_ReportRequest view) {
  return yyjson_obj_get(view.value, "snapshot_result_hash");
}
static inline yyjson_val *bc_base_ReportRequest_get_purpose(BcBase_ReportRequest view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_base_ReportRequest_get_template_revision(BcBase_ReportRequest view) {
  return yyjson_obj_get(view.value, "template_revision");
}
static inline yyjson_val *bc_base_ReportRequest_get_formats(BcBase_ReportRequest view) {
  return yyjson_obj_get(view.value, "formats");
}
static inline yyjson_val *bc_base_ReportRequest_get_source_distribution(BcBase_ReportRequest view) {
  return yyjson_obj_get(view.value, "source_distribution");
}
static inline yyjson_val *bc_base_ReportRequest_get_requested_initial_status(BcBase_ReportRequest view) {
  return yyjson_obj_get(view.value, "requested_initial_status");
}
typedef struct { yyjson_val *value; } BcBase_PublishedReport;
static inline BcStatus bc_base_PublishedReport_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_PublishedReport *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "PublishedReport", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_PublishedReport_get_id(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_PublishedReport_get_workspace_id(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_PublishedReport_get_created_at(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_PublishedReport_get_created_by(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_PublishedReport_get_snapshot_id(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_base_PublishedReport_get_snapshot_result_hash(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "snapshot_result_hash");
}
static inline yyjson_val *bc_base_PublishedReport_get_purpose(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_base_PublishedReport_get_template_revision(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "template_revision");
}
static inline yyjson_val *bc_base_PublishedReport_get_status(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_PublishedReport_get_artifacts(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "artifacts");
}
static inline yyjson_val *bc_base_PublishedReport_get_state_version(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "state_version");
}
static inline yyjson_val *bc_base_PublishedReport_get_state_hash(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "state_hash");
}
static inline yyjson_val *bc_base_PublishedReport_get_approved_assessment_revision(BcBase_PublishedReport view) {
  return yyjson_obj_get(view.value, "approved_assessment_revision");
}
typedef struct { yyjson_val *value; } BcBase_CancelRequest;
static inline BcStatus bc_base_CancelRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CancelRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CancelRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CancelRequest_get_reason(BcBase_CancelRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_AsyncOperation;
static inline BcStatus bc_base_AsyncOperation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_AsyncOperation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "AsyncOperation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_AsyncOperation_get_job_id(BcBase_AsyncOperation view) {
  return yyjson_obj_get(view.value, "job_id");
}
static inline yyjson_val *bc_base_AsyncOperation_get_operation(BcBase_AsyncOperation view) {
  return yyjson_obj_get(view.value, "operation");
}
static inline yyjson_val *bc_base_AsyncOperation_get_state(BcBase_AsyncOperation view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_AsyncOperation_get_job_url(BcBase_AsyncOperation view) {
  return yyjson_obj_get(view.value, "job_url");
}
static inline yyjson_val *bc_base_AsyncOperation_get_events_url(BcBase_AsyncOperation view) {
  return yyjson_obj_get(view.value, "events_url");
}
static inline yyjson_val *bc_base_AsyncOperation_get_replayed(BcBase_AsyncOperation view) {
  return yyjson_obj_get(view.value, "replayed");
}
typedef struct { yyjson_val *value; } BcBase_JobEvent;
static inline BcStatus bc_base_JobEvent_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_JobEvent *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "JobEvent", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_JobEvent_get_event_id(BcBase_JobEvent view) {
  return yyjson_obj_get(view.value, "event_id");
}
static inline yyjson_val *bc_base_JobEvent_get_job_id(BcBase_JobEvent view) {
  return yyjson_obj_get(view.value, "job_id");
}
static inline yyjson_val *bc_base_JobEvent_get_sequence(BcBase_JobEvent view) {
  return yyjson_obj_get(view.value, "sequence");
}
static inline yyjson_val *bc_base_JobEvent_get_occurred_at(BcBase_JobEvent view) {
  return yyjson_obj_get(view.value, "occurred_at");
}
static inline yyjson_val *bc_base_JobEvent_get_type(BcBase_JobEvent view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_JobEvent_get_state(BcBase_JobEvent view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_JobEvent_get_progress(BcBase_JobEvent view) {
  return yyjson_obj_get(view.value, "progress");
}
typedef struct { yyjson_val *value; } BcBase_Capabilities;
static inline BcStatus bc_base_Capabilities_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_Capabilities *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "Capabilities", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_Capabilities_get_deployment_mode(BcBase_Capabilities view) {
  return yyjson_obj_get(view.value, "deployment_mode");
}
static inline yyjson_val *bc_base_Capabilities_get_api_version(BcBase_Capabilities view) {
  return yyjson_obj_get(view.value, "api_version");
}
static inline yyjson_val *bc_base_Capabilities_get_contract_revision(BcBase_Capabilities view) {
  return yyjson_obj_get(view.value, "contract_revision");
}
static inline yyjson_val *bc_base_Capabilities_get_features(BcBase_Capabilities view) {
  return yyjson_obj_get(view.value, "features");
}
static inline yyjson_val *bc_base_Capabilities_get_limits(BcBase_Capabilities view) {
  return yyjson_obj_get(view.value, "limits");
}
static inline yyjson_val *bc_base_Capabilities_get_external_processing_policy(BcBase_Capabilities view) {
  return yyjson_obj_get(view.value, "external_processing_policy");
}
static inline yyjson_val *bc_base_Capabilities_get_model_mode(BcBase_Capabilities view) {
  return yyjson_obj_get(view.value, "model_mode");
}
typedef struct { yyjson_val *value; } BcBase_ProjectPage;
static inline BcStatus bc_base_ProjectPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProjectPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProjectPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProjectPage_get_items(BcBase_ProjectPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_base_ProjectPage_get_next_cursor(BcBase_ProjectPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcBase_ScenarioPage;
static inline BcStatus bc_base_ScenarioPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ScenarioPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ScenarioPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ScenarioPage_get_items(BcBase_ScenarioPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_base_ScenarioPage_get_next_cursor(BcBase_ScenarioPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcBase_ProfilePage;
static inline BcStatus bc_base_ProfilePage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProfilePage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProfilePage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProfilePage_get_items(BcBase_ProfilePage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_base_ProfilePage_get_next_cursor(BcBase_ProfilePage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcBase_ProductProperty;
static inline BcStatus bc_base_ProductProperty_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProductProperty *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProductProperty", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProductProperty_get_property_id(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "property_id");
}
static inline yyjson_val *bc_base_ProductProperty_get_value(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_base_ProductProperty_get_reference_conditions(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "reference_conditions");
}
static inline yyjson_val *bc_base_ProductProperty_get_evidence_ids(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_ProductProperty_get_scaling(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "scaling");
}
static inline yyjson_val *bc_base_ProductProperty_get_property_namespace(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "property_namespace");
}
static inline yyjson_val *bc_base_ProductProperty_get_property_revision(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "property_revision");
}
static inline yyjson_val *bc_base_ProductProperty_get_test_method(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "test_method");
}
static inline yyjson_val *bc_base_ProductProperty_get_applicability(BcBase_ProductProperty view) {
  return yyjson_obj_get(view.value, "applicability");
}
typedef struct { yyjson_val *value; } BcBase_ApplicationRequirement;
static inline BcStatus bc_base_ApplicationRequirement_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ApplicationRequirement *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ApplicationRequirement", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_requirement_id(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "requirement_id");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_property_id(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "property_id");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_severity(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "severity");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_comparator(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "comparator");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_expected(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "expected");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_upper_bound(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "upper_bound");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_reference_conditions(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "reference_conditions");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_evidence_ids(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_allowed_scaling(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "allowed_scaling");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_property_namespace(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "property_namespace");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_property_revision(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "property_revision");
}
static inline yyjson_val *bc_base_ApplicationRequirement_get_required_test_method(BcBase_ApplicationRequirement view) {
  return yyjson_obj_get(view.value, "required_test_method");
}
typedef struct { yyjson_val *value; } BcBase_ApplicationRequirementSet;
static inline BcStatus bc_base_ApplicationRequirementSet_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ApplicationRequirementSet *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ApplicationRequirementSet", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ApplicationRequirementSet_get_id(BcBase_ApplicationRequirementSet view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ApplicationRequirementSet_get_workspace_id(BcBase_ApplicationRequirementSet view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ApplicationRequirementSet_get_created_at(BcBase_ApplicationRequirementSet view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ApplicationRequirementSet_get_created_by(BcBase_ApplicationRequirementSet view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ApplicationRequirementSet_get_version(BcBase_ApplicationRequirementSet view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_ApplicationRequirementSet_get_requirements(BcBase_ApplicationRequirementSet view) {
  return yyjson_obj_get(view.value, "requirements");
}
static inline yyjson_val *bc_base_ApplicationRequirementSet_get_content_hash(BcBase_ApplicationRequirementSet view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ProductRevision;
static inline BcStatus bc_base_ProductRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProductRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProductRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProductRevision_get_id(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ProductRevision_get_workspace_id(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ProductRevision_get_created_at(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ProductRevision_get_created_by(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ProductRevision_get_product_id(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "product_id");
}
static inline yyjson_val *bc_base_ProductRevision_get_product_variant_id(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "product_variant_id");
}
static inline yyjson_val *bc_base_ProductRevision_get_version(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_ProductRevision_get_name(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "name");
}
static inline yyjson_val *bc_base_ProductRevision_get_plant_id(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "plant_id");
}
static inline yyjson_val *bc_base_ProductRevision_get_declaration_revision_ids(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "declaration_revision_ids");
}
static inline yyjson_val *bc_base_ProductRevision_get_reference_basis(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "reference_basis");
}
static inline yyjson_val *bc_base_ProductRevision_get_properties(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "properties");
}
static inline yyjson_val *bc_base_ProductRevision_get_service_life(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "service_life");
}
static inline yyjson_val *bc_base_ProductRevision_get_content_hash(BcBase_ProductRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_MaterialUseRevision;
static inline BcStatus bc_base_MaterialUseRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MaterialUseRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MaterialUseRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_id(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_workspace_id(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_created_at(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_created_by(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_element_revision_id(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "element_revision_id");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_physical_scope_id(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_assembly_path(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "assembly_path");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_quantity_observation_id(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "quantity_observation_id");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_application_requirements_revision_id(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "application_requirements_revision_id");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_inclusion(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "inclusion");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_exclusion_reason(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "exclusion_reason");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_scope_rule_id(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "scope_rule_id");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_fraction(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "fraction");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_fraction_basis(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "fraction_basis");
}
static inline yyjson_val *bc_base_MaterialUseRevision_get_content_hash(BcBase_MaterialUseRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_LifecycleEvent;
static inline BcStatus bc_base_LifecycleEvent_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_LifecycleEvent *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "LifecycleEvent", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_LifecycleEvent_get_id(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_workspace_id(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_created_at(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_created_by(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_event_type(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "event_type");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_time_years(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "time_years");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_physical_scope_id(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_affected_fraction(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "affected_fraction");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_previous_instance_id(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "previous_instance_id");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_new_instance_id(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "new_instance_id");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_rule_id(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "rule_id");
}
static inline yyjson_val *bc_base_LifecycleEvent_get_content_hash(BcBase_LifecycleEvent view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_PhysicalFlow;
static inline BcStatus bc_base_PhysicalFlow_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_PhysicalFlow *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "PhysicalFlow", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_PhysicalFlow_get_id(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_workspace_id(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_created_at(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_created_by(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_event_id(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "event_id");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_scope_id(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_purpose(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_activity(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "activity");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_quantity_observation_id(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "quantity_observation_id");
}
static inline yyjson_val *bc_base_PhysicalFlow_get_content_hash(BcBase_PhysicalFlow view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ProcessOverride;
static inline BcStatus bc_base_ProcessOverride_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProcessOverride *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProcessOverride", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProcessOverride_get_source_contribution_id(BcBase_ProcessOverride view) {
  return yyjson_obj_get(view.value, "source_contribution_id");
}
static inline yyjson_val *bc_base_ProcessOverride_get_mode(BcBase_ProcessOverride view) {
  return yyjson_obj_get(view.value, "mode");
}
static inline yyjson_val *bc_base_ProcessOverride_get_explicit_component_ids(BcBase_ProcessOverride view) {
  return yyjson_obj_get(view.value, "explicit_component_ids");
}
static inline yyjson_val *bc_base_ProcessOverride_get_replacement_flow_ids(BcBase_ProcessOverride view) {
  return yyjson_obj_get(view.value, "replacement_flow_ids");
}
static inline yyjson_val *bc_base_ProcessOverride_get_evidence_ids(BcBase_ProcessOverride view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_ProcessOverride_get_reason(BcBase_ProcessOverride view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_CalculationInputBundle;
static inline BcStatus bc_base_CalculationInputBundle_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CalculationInputBundle *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CalculationInputBundle", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_id(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_workspace_id(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_created_at(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_created_by(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_project_id(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_scenario_revision(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_methodology_profile(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "methodology_profile");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_quantity_observations(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "quantity_observations");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_factor_observations(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "factor_observations");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_conversions(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "conversions");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_mapping_decisions(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "mapping_decisions");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_evidence(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_source_artifacts(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_other_revision_refs(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "other_revision_refs");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_engine_version(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "engine_version");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_canonicalization_version(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "canonicalization_version");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_immutable(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_input_hash(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_product_revisions(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "product_revisions");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_material_uses(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "material_uses");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_application_requirements(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "application_requirements");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_lifecycle_events(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "lifecycle_events");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_physical_flows(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "physical_flows");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_review_decisions(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "review_decisions");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_process_overrides(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "process_overrides");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_factor_selections(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "factor_selections");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_model_mode(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "model_mode");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_active_model_revision(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "active_model_revision");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_declaration_revisions(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "declaration_revisions");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_assessment_scope(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "assessment_scope");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_transport_plans(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "transport_plans");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_lifecycle_plan(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "lifecycle_plan");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_energy_inputs(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "energy_inputs");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_water_inputs(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "water_inputs");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_mapping_rules(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "mapping_rules");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_quantity_selections(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "quantity_selections");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_project_revision(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_biogenic_stock_records(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "biogenic_stock_records");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_dataset_manifests(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "dataset_manifests");
}
static inline yyjson_val *bc_base_CalculationInputBundle_get_resource_revisions(BcBase_CalculationInputBundle view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
typedef struct { yyjson_val *value; } BcBase_InputBundle;
static inline BcStatus bc_base_InputBundle_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_InputBundle *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "InputBundle", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_PublicationGuard;
static inline BcStatus bc_base_PublicationGuard_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_PublicationGuard *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "PublicationGuard", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_PublicationGuard_get_expected_scenario_revision(BcBase_PublicationGuard view) {
  return yyjson_obj_get(view.value, "expected_scenario_revision");
}
static inline yyjson_val *bc_base_PublicationGuard_get_job_id(BcBase_PublicationGuard view) {
  return yyjson_obj_get(view.value, "job_id");
}
static inline yyjson_val *bc_base_PublicationGuard_get_worker_fencing_token(BcBase_PublicationGuard view) {
  return yyjson_obj_get(view.value, "worker_fencing_token");
}
static inline yyjson_val *bc_base_PublicationGuard_get_publication_policy(BcBase_PublicationGuard view) {
  return yyjson_obj_get(view.value, "publication_policy");
}
typedef struct { yyjson_val *value; } BcBase_CoverageAlignment;
static inline BcStatus bc_base_CoverageAlignment_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CoverageAlignment *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CoverageAlignment", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CoverageAlignment_get_baseline_scope_id(BcBase_CoverageAlignment view) {
  return yyjson_obj_get(view.value, "baseline_scope_id");
}
static inline yyjson_val *bc_base_CoverageAlignment_get_alternative_scope_id(BcBase_CoverageAlignment view) {
  return yyjson_obj_get(view.value, "alternative_scope_id");
}
static inline yyjson_val *bc_base_CoverageAlignment_get_module_refs(BcBase_CoverageAlignment view) {
  return yyjson_obj_get(view.value, "module_refs");
}
static inline yyjson_val *bc_base_CoverageAlignment_get_status(BcBase_CoverageAlignment view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_CoverageAlignment_get_reason(BcBase_CoverageAlignment view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_CancellationAccepted;
static inline BcStatus bc_base_CancellationAccepted_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_CancellationAccepted *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "CancellationAccepted", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_CancellationAccepted_get_job_id(BcBase_CancellationAccepted view) {
  return yyjson_obj_get(view.value, "job_id");
}
static inline yyjson_val *bc_base_CancellationAccepted_get_state(BcBase_CancellationAccepted view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_CancellationAccepted_get_job_url(BcBase_CancellationAccepted view) {
  return yyjson_obj_get(view.value, "job_url");
}
static inline yyjson_val *bc_base_CancellationAccepted_get_events_url(BcBase_CancellationAccepted view) {
  return yyjson_obj_get(view.value, "events_url");
}
static inline yyjson_val *bc_base_CancellationAccepted_get_replayed(BcBase_CancellationAccepted view) {
  return yyjson_obj_get(view.value, "replayed");
}
typedef struct { yyjson_val *value; } BcBase_FactorSelection;
static inline BcStatus bc_base_FactorSelection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_FactorSelection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "FactorSelection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_FactorSelection_get_physical_flow_id(BcBase_FactorSelection view) {
  return yyjson_obj_get(view.value, "physical_flow_id");
}
static inline yyjson_val *bc_base_FactorSelection_get_event_id(BcBase_FactorSelection view) {
  return yyjson_obj_get(view.value, "event_id");
}
static inline yyjson_val *bc_base_FactorSelection_get_scope_id(BcBase_FactorSelection view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_base_FactorSelection_get_report_set_id(BcBase_FactorSelection view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_base_FactorSelection_get_factor_observation_ids(BcBase_FactorSelection view) {
  return yyjson_obj_get(view.value, "factor_observation_ids");
}
typedef struct { yyjson_val *value; } BcBase_DeclarationRevision;
static inline BcStatus bc_base_DeclarationRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DeclarationRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DeclarationRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_DeclarationRevision_get_id(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_workspace_id(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_created_at(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_created_by(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_declaration_id(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "declaration_id");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_version(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_program_operator_namespace(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "program_operator_namespace");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_program_document_id(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "program_document_id");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_standard_references(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "standard_references");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_pcr_references(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "pcr_references");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_valid_from(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "valid_from");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_valid_until(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "valid_until");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_declaration_status(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "declaration_status");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_third_party_verification(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "third_party_verification");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_evidence_ids(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_DeclarationRevision_get_content_hash(BcBase_DeclarationRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_AssessmentScope;
static inline BcStatus bc_base_AssessmentScope_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_AssessmentScope *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "AssessmentScope", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_AssessmentScope_get_id(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_AssessmentScope_get_workspace_id(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_AssessmentScope_get_created_at(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_AssessmentScope_get_created_by(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_AssessmentScope_get_project_id(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_AssessmentScope_get_included_scope_ids(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "included_scope_ids");
}
static inline yyjson_val *bc_base_AssessmentScope_get_excluded_scopes(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "excluded_scopes");
}
static inline yyjson_val *bc_base_AssessmentScope_get_module_refs(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "module_refs");
}
static inline yyjson_val *bc_base_AssessmentScope_get_functional_equivalent(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "functional_equivalent");
}
static inline yyjson_val *bc_base_AssessmentScope_get_area_definition(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "area_definition");
}
static inline yyjson_val *bc_base_AssessmentScope_get_area_quantity_observation_id(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "area_quantity_observation_id");
}
static inline yyjson_val *bc_base_AssessmentScope_get_content_hash(BcBase_AssessmentScope view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_QuantitySelection;
static inline BcStatus bc_base_QuantitySelection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_QuantitySelection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "QuantitySelection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_QuantitySelection_get_id(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_QuantitySelection_get_workspace_id(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_QuantitySelection_get_created_at(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_QuantitySelection_get_created_by(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_QuantitySelection_get_material_use_id(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "material_use_id");
}
static inline yyjson_val *bc_base_QuantitySelection_get_quantity_observation_id(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "quantity_observation_id");
}
static inline yyjson_val *bc_base_QuantitySelection_get_manual_override(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "manual_override");
}
static inline yyjson_val *bc_base_QuantitySelection_get_reason(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_QuantitySelection_get_content_hash(BcBase_QuantitySelection view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_TransportLeg;
static inline BcStatus bc_base_TransportLeg_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_TransportLeg *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "TransportLeg", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_TransportLeg_get_leg_id(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "leg_id");
}
static inline yyjson_val *bc_base_TransportLeg_get_sequence(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "sequence");
}
static inline yyjson_val *bc_base_TransportLeg_get_origin(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "origin");
}
static inline yyjson_val *bc_base_TransportLeg_get_destination(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "destination");
}
static inline yyjson_val *bc_base_TransportLeg_get_mode(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "mode");
}
static inline yyjson_val *bc_base_TransportLeg_get_distance(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "distance");
}
static inline yyjson_val *bc_base_TransportLeg_get_distance_basis(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "distance_basis");
}
static inline yyjson_val *bc_base_TransportLeg_get_activity_basis(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "activity_basis");
}
static inline yyjson_val *bc_base_TransportLeg_get_mass(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "mass");
}
static inline yyjson_val *bc_base_TransportLeg_get_transport_volume(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "transport_volume");
}
static inline yyjson_val *bc_base_TransportLeg_get_factor_observation_id(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "factor_observation_id");
}
static inline yyjson_val *bc_base_TransportLeg_get_vehicle_class(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "vehicle_class");
}
static inline yyjson_val *bc_base_TransportLeg_get_fuel(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "fuel");
}
static inline yyjson_val *bc_base_TransportLeg_get_load_assumption(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "load_assumption");
}
static inline yyjson_val *bc_base_TransportLeg_get_empty_return_included(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "empty_return_included");
}
static inline yyjson_val *bc_base_TransportLeg_get_fuel_boundary(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "fuel_boundary");
}
static inline yyjson_val *bc_base_TransportLeg_get_evidence_ids(BcBase_TransportLeg view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_TransportPlan;
static inline BcStatus bc_base_TransportPlan_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_TransportPlan *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "TransportPlan", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_TransportPlan_get_id(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_TransportPlan_get_workspace_id(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_TransportPlan_get_created_at(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_TransportPlan_get_created_by(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_TransportPlan_get_project_id(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_TransportPlan_get_physical_flow_id(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "physical_flow_id");
}
static inline yyjson_val *bc_base_TransportPlan_get_legs(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "legs");
}
static inline yyjson_val *bc_base_TransportPlan_get_trip_mode(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "trip_mode");
}
static inline yyjson_val *bc_base_TransportPlan_get_content_hash(BcBase_TransportPlan view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_LifecyclePlan;
static inline BcStatus bc_base_LifecyclePlan_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_LifecyclePlan *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "LifecyclePlan", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_LifecyclePlan_get_id(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_workspace_id(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_created_at(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_created_by(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_project_id(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_events(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "events");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_service_lives(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "service_lives");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_end_of_life_routes(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "end_of_life_routes");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_process_overrides(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "process_overrides");
}
static inline yyjson_val *bc_base_LifecyclePlan_get_content_hash(BcBase_LifecyclePlan view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_EnergyInput;
static inline BcStatus bc_base_EnergyInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_EnergyInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "EnergyInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_EnergyInput_get_id(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_EnergyInput_get_workspace_id(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_EnergyInput_get_created_at(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_EnergyInput_get_created_by(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_EnergyInput_get_project_id(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_EnergyInput_get_input_kind(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "input_kind");
}
static inline yyjson_val *bc_base_EnergyInput_get_service_id(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "service_id");
}
static inline yyjson_val *bc_base_EnergyInput_get_carrier_id(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "carrier_id");
}
static inline yyjson_val *bc_base_EnergyInput_get_year_values(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "year_values");
}
static inline yyjson_val *bc_base_EnergyInput_get_conversion(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "conversion");
}
static inline yyjson_val *bc_base_EnergyInput_get_model_input_hash(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "model_input_hash");
}
static inline yyjson_val *bc_base_EnergyInput_get_dependency_revision_ids(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "dependency_revision_ids");
}
static inline yyjson_val *bc_base_EnergyInput_get_evidence_ids(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_EnergyInput_get_content_hash(BcBase_EnergyInput view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_WaterInput;
static inline BcStatus bc_base_WaterInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_WaterInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "WaterInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_WaterInput_get_id(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_WaterInput_get_workspace_id(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_WaterInput_get_created_at(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_WaterInput_get_created_by(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_WaterInput_get_project_id(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_WaterInput_get_service_boundary(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "service_boundary");
}
static inline yyjson_val *bc_base_WaterInput_get_year_values(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "year_values");
}
static inline yyjson_val *bc_base_WaterInput_get_heating_energy_included(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "heating_energy_included");
}
static inline yyjson_val *bc_base_WaterInput_get_evidence_ids(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_WaterInput_get_content_hash(BcBase_WaterInput view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ManualCatalog;
static inline BcStatus bc_base_ManualCatalog_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ManualCatalog *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ManualCatalog", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ManualCatalog_get_products(BcBase_ManualCatalog view) {
  return yyjson_obj_get(view.value, "products");
}
static inline yyjson_val *bc_base_ManualCatalog_get_declarations(BcBase_ManualCatalog view) {
  return yyjson_obj_get(view.value, "declarations");
}
static inline yyjson_val *bc_base_ManualCatalog_get_impacts(BcBase_ManualCatalog view) {
  return yyjson_obj_get(view.value, "impacts");
}
static inline yyjson_val *bc_base_ManualCatalog_get_evidence(BcBase_ManualCatalog view) {
  return yyjson_obj_get(view.value, "evidence");
}
typedef struct { yyjson_val *value; } BcBase_ResourceType;
static inline BcStatus bc_base_ResourceType_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ResourceType *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ResourceType", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_RevisionedResource;
static inline BcStatus bc_base_RevisionedResource_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RevisionedResource *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RevisionedResource", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_ResourceWriteRequest;
static inline BcStatus bc_base_ResourceWriteRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ResourceWriteRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ResourceWriteRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_ChangePreviewRequest;
static inline BcStatus bc_base_ChangePreviewRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ChangePreviewRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ChangePreviewRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ChangePreviewRequest_get_base_scenario_revision(BcBase_ChangePreviewRequest view) {
  return yyjson_obj_get(view.value, "base_scenario_revision");
}
static inline yyjson_val *bc_base_ChangePreviewRequest_get_changes(BcBase_ChangePreviewRequest view) {
  return yyjson_obj_get(view.value, "changes");
}
static inline yyjson_val *bc_base_ChangePreviewRequest_get_reason(BcBase_ChangePreviewRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ChangePreviewRequest_get_proposed_input_state(BcBase_ChangePreviewRequest view) {
  return yyjson_obj_get(view.value, "proposed_input_state");
}
typedef struct { yyjson_val *value; } BcBase_LibraryIdentity;
static inline BcStatus bc_base_LibraryIdentity_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_LibraryIdentity *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "LibraryIdentity", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_LibraryIdentity_get_namespace(BcBase_LibraryIdentity view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_base_LibraryIdentity_get_identity_kind(BcBase_LibraryIdentity view) {
  return yyjson_obj_get(view.value, "identity_kind");
}
static inline yyjson_val *bc_base_LibraryIdentity_get_external_id(BcBase_LibraryIdentity view) {
  return yyjson_obj_get(view.value, "external_id");
}
typedef struct { yyjson_val *value; } BcBase_LibraryUpdatePreviewRequest;
static inline BcStatus bc_base_LibraryUpdatePreviewRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_LibraryUpdatePreviewRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "LibraryUpdatePreviewRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_LibraryUpdatePreviewRequest_get_scenario_revision_id(BcBase_LibraryUpdatePreviewRequest view) {
  return yyjson_obj_get(view.value, "scenario_revision_id");
}
static inline yyjson_val *bc_base_LibraryUpdatePreviewRequest_get_source_revision_id(BcBase_LibraryUpdatePreviewRequest view) {
  return yyjson_obj_get(view.value, "source_revision_id");
}
static inline yyjson_val *bc_base_LibraryUpdatePreviewRequest_get_identity(BcBase_LibraryUpdatePreviewRequest view) {
  return yyjson_obj_get(view.value, "identity");
}
static inline yyjson_val *bc_base_LibraryUpdatePreviewRequest_get_proposed_target_revision(BcBase_LibraryUpdatePreviewRequest view) {
  return yyjson_obj_get(view.value, "proposed_target_revision");
}
static inline yyjson_val *bc_base_LibraryUpdatePreviewRequest_get_material_use_ids(BcBase_LibraryUpdatePreviewRequest view) {
  return yyjson_obj_get(view.value, "material_use_ids");
}
static inline yyjson_val *bc_base_LibraryUpdatePreviewRequest_get_reason(BcBase_LibraryUpdatePreviewRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_AssessmentState;
static inline BcStatus bc_base_AssessmentState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_AssessmentState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "AssessmentState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_AssessmentState_get_assessment_revision(BcBase_AssessmentState view) {
  return yyjson_obj_get(view.value, "assessment_revision");
}
static inline yyjson_val *bc_base_AssessmentState_get_workspace_id(BcBase_AssessmentState view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_AssessmentState_get_state(BcBase_AssessmentState view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_AssessmentState_get_state_version(BcBase_AssessmentState view) {
  return yyjson_obj_get(view.value, "state_version");
}
static inline yyjson_val *bc_base_AssessmentState_get_state_hash(BcBase_AssessmentState view) {
  return yyjson_obj_get(view.value, "state_hash");
}
static inline yyjson_val *bc_base_AssessmentState_get_latest_review_decision_ids(BcBase_AssessmentState view) {
  return yyjson_obj_get(view.value, "latest_review_decision_ids");
}
static inline yyjson_val *bc_base_AssessmentState_get_updated_at(BcBase_AssessmentState view) {
  return yyjson_obj_get(view.value, "updated_at");
}
typedef struct { yyjson_val *value; } BcBase_AssessmentTransitionRequest;
static inline BcStatus bc_base_AssessmentTransitionRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_AssessmentTransitionRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "AssessmentTransitionRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_AssessmentTransitionRequest_get_from_state(BcBase_AssessmentTransitionRequest view) {
  return yyjson_obj_get(view.value, "from_state");
}
static inline yyjson_val *bc_base_AssessmentTransitionRequest_get_to_state(BcBase_AssessmentTransitionRequest view) {
  return yyjson_obj_get(view.value, "to_state");
}
static inline yyjson_val *bc_base_AssessmentTransitionRequest_get_assessment_revision(BcBase_AssessmentTransitionRequest view) {
  return yyjson_obj_get(view.value, "assessment_revision");
}
static inline yyjson_val *bc_base_AssessmentTransitionRequest_get_review_decision_ids(BcBase_AssessmentTransitionRequest view) {
  return yyjson_obj_get(view.value, "review_decision_ids");
}
static inline yyjson_val *bc_base_AssessmentTransitionRequest_get_reason(BcBase_AssessmentTransitionRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_ReportTransitionRequest;
static inline BcStatus bc_base_ReportTransitionRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ReportTransitionRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ReportTransitionRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ReportTransitionRequest_get_from_state(BcBase_ReportTransitionRequest view) {
  return yyjson_obj_get(view.value, "from_state");
}
static inline yyjson_val *bc_base_ReportTransitionRequest_get_to_state(BcBase_ReportTransitionRequest view) {
  return yyjson_obj_get(view.value, "to_state");
}
static inline yyjson_val *bc_base_ReportTransitionRequest_get_snapshot_result_hash(BcBase_ReportTransitionRequest view) {
  return yyjson_obj_get(view.value, "snapshot_result_hash");
}
static inline yyjson_val *bc_base_ReportTransitionRequest_get_approved_assessment_revision(BcBase_ReportTransitionRequest view) {
  return yyjson_obj_get(view.value, "approved_assessment_revision");
}
static inline yyjson_val *bc_base_ReportTransitionRequest_get_reason(BcBase_ReportTransitionRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcBase_PropertyTestMethod;
static inline BcStatus bc_base_PropertyTestMethod_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_PropertyTestMethod *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "PropertyTestMethod", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_ProductSubstitutionState;
static inline BcStatus bc_base_ProductSubstitutionState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProductSubstitutionState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProductSubstitutionState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProductSubstitutionState_get_product_revision(BcBase_ProductSubstitutionState view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_base_ProductSubstitutionState_get_mapping_decision_revision(BcBase_ProductSubstitutionState view) {
  return yyjson_obj_get(view.value, "mapping_decision_revision");
}
static inline yyjson_val *bc_base_ProductSubstitutionState_get_application_requirements_revision(BcBase_ProductSubstitutionState view) {
  return yyjson_obj_get(view.value, "application_requirements_revision");
}
typedef struct { yyjson_val *value; } BcBase_ProductSubstitutionChange;
static inline BcStatus bc_base_ProductSubstitutionChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ProductSubstitutionChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ProductSubstitutionChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_change_id(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "change_id");
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_type(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_subject_id(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_field_path(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "field_path");
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_previous_value(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "previous_value");
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_new_value(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "new_value");
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_reason(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ProductSubstitutionChange_get_affected_scope_ids(BcBase_ProductSubstitutionChange view) {
  return yyjson_obj_get(view.value, "affected_scope_ids");
}
typedef struct { yyjson_val *value; } BcBase_QuantityOverrideState;
static inline BcStatus bc_base_QuantityOverrideState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_QuantityOverrideState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "QuantityOverrideState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_QuantityOverrideState_get_quantity_observation_revision(BcBase_QuantityOverrideState view) {
  return yyjson_obj_get(view.value, "quantity_observation_revision");
}
static inline yyjson_val *bc_base_QuantityOverrideState_get_quantity_selection_revision(BcBase_QuantityOverrideState view) {
  return yyjson_obj_get(view.value, "quantity_selection_revision");
}
typedef struct { yyjson_val *value; } BcBase_QuantityOverrideChange;
static inline BcStatus bc_base_QuantityOverrideChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_QuantityOverrideChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "QuantityOverrideChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_change_id(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "change_id");
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_type(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_subject_id(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_field_path(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "field_path");
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_previous_value(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "previous_value");
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_new_value(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "new_value");
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_reason(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_QuantityOverrideChange_get_affected_scope_ids(BcBase_QuantityOverrideChange view) {
  return yyjson_obj_get(view.value, "affected_scope_ids");
}
typedef struct { yyjson_val *value; } BcBase_TransportChangeState;
static inline BcStatus bc_base_TransportChangeState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_TransportChangeState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "TransportChangeState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_TransportChangeState_get_transport_plan_revisions(BcBase_TransportChangeState view) {
  return yyjson_obj_get(view.value, "transport_plan_revisions");
}
typedef struct { yyjson_val *value; } BcBase_TransportChangeChange;
static inline BcStatus bc_base_TransportChangeChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_TransportChangeChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "TransportChangeChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_TransportChangeChange_get_change_id(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "change_id");
}
static inline yyjson_val *bc_base_TransportChangeChange_get_type(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_TransportChangeChange_get_subject_id(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_TransportChangeChange_get_field_path(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "field_path");
}
static inline yyjson_val *bc_base_TransportChangeChange_get_previous_value(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "previous_value");
}
static inline yyjson_val *bc_base_TransportChangeChange_get_new_value(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "new_value");
}
static inline yyjson_val *bc_base_TransportChangeChange_get_reason(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_TransportChangeChange_get_affected_scope_ids(BcBase_TransportChangeChange view) {
  return yyjson_obj_get(view.value, "affected_scope_ids");
}
typedef struct { yyjson_val *value; } BcBase_LifecycleChangeState;
static inline BcStatus bc_base_LifecycleChangeState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_LifecycleChangeState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "LifecycleChangeState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_LifecycleChangeState_get_lifecycle_plan_revision(BcBase_LifecycleChangeState view) {
  return yyjson_obj_get(view.value, "lifecycle_plan_revision");
}
static inline yyjson_val *bc_base_LifecycleChangeState_get_water_input_revisions(BcBase_LifecycleChangeState view) {
  return yyjson_obj_get(view.value, "water_input_revisions");
}
typedef struct { yyjson_val *value; } BcBase_LifecycleChangeChange;
static inline BcStatus bc_base_LifecycleChangeChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_LifecycleChangeChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "LifecycleChangeChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_change_id(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "change_id");
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_type(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_subject_id(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_field_path(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "field_path");
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_previous_value(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "previous_value");
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_new_value(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "new_value");
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_reason(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_LifecycleChangeChange_get_affected_scope_ids(BcBase_LifecycleChangeChange view) {
  return yyjson_obj_get(view.value, "affected_scope_ids");
}
typedef struct { yyjson_val *value; } BcBase_EnergyChangeState;
static inline BcStatus bc_base_EnergyChangeState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_EnergyChangeState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "EnergyChangeState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_EnergyChangeState_get_energy_input_revisions(BcBase_EnergyChangeState view) {
  return yyjson_obj_get(view.value, "energy_input_revisions");
}
typedef struct { yyjson_val *value; } BcBase_EnergyChangeChange;
static inline BcStatus bc_base_EnergyChangeChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_EnergyChangeChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "EnergyChangeChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_change_id(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "change_id");
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_type(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_subject_id(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_field_path(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "field_path");
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_previous_value(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "previous_value");
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_new_value(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "new_value");
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_reason(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_EnergyChangeChange_get_affected_scope_ids(BcBase_EnergyChangeChange view) {
  return yyjson_obj_get(view.value, "affected_scope_ids");
}
typedef struct { yyjson_val *value; } BcBase_ScopeChangeState;
static inline BcStatus bc_base_ScopeChangeState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ScopeChangeState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ScopeChangeState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ScopeChangeState_get_assessment_scope_revision(BcBase_ScopeChangeState view) {
  return yyjson_obj_get(view.value, "assessment_scope_revision");
}
static inline yyjson_val *bc_base_ScopeChangeState_get_application_requirement_set_revisions(BcBase_ScopeChangeState view) {
  return yyjson_obj_get(view.value, "application_requirement_set_revisions");
}
typedef struct { yyjson_val *value; } BcBase_ScopeChangeChange;
static inline BcStatus bc_base_ScopeChangeChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ScopeChangeChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ScopeChangeChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_change_id(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "change_id");
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_type(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "type");
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_subject_id(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "subject_id");
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_field_path(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "field_path");
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_previous_value(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "previous_value");
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_new_value(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "new_value");
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_reason(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_ScopeChangeChange_get_affected_scope_ids(BcBase_ScopeChangeChange view) {
  return yyjson_obj_get(view.value, "affected_scope_ids");
}
typedef struct { yyjson_val *value; } BcBase_BiogenicInitialSource;
static inline BcStatus bc_base_BiogenicInitialSource_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_BiogenicInitialSource *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "BiogenicInitialSource", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_BiogenicInitialSource_get_source_id(BcBase_BiogenicInitialSource view) {
  return yyjson_obj_get(view.value, "source_id");
}
static inline yyjson_val *bc_base_BiogenicInitialSource_get_kind(BcBase_BiogenicInitialSource view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_base_BiogenicInitialSource_get_amount_kgc(BcBase_BiogenicInitialSource view) {
  return yyjson_obj_get(view.value, "amount_kgc");
}
static inline yyjson_val *bc_base_BiogenicInitialSource_get_source_stock_record_id(BcBase_BiogenicInitialSource view) {
  return yyjson_obj_get(view.value, "source_stock_record_id");
}
static inline yyjson_val *bc_base_BiogenicInitialSource_get_evidence_ids(BcBase_BiogenicInitialSource view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_BiogenicStockMovement;
static inline BcStatus bc_base_BiogenicStockMovement_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_BiogenicStockMovement *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "BiogenicStockMovement", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_BiogenicStockMovement_get_movement_id(BcBase_BiogenicStockMovement view) {
  return yyjson_obj_get(view.value, "movement_id");
}
static inline yyjson_val *bc_base_BiogenicStockMovement_get_time_years(BcBase_BiogenicStockMovement view) {
  return yyjson_obj_get(view.value, "time_years");
}
static inline yyjson_val *bc_base_BiogenicStockMovement_get_kind(BcBase_BiogenicStockMovement view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_base_BiogenicStockMovement_get_amount_kgc(BcBase_BiogenicStockMovement view) {
  return yyjson_obj_get(view.value, "amount_kgc");
}
static inline yyjson_val *bc_base_BiogenicStockMovement_get_counterparty_stock_record_id(BcBase_BiogenicStockMovement view) {
  return yyjson_obj_get(view.value, "counterparty_stock_record_id");
}
static inline yyjson_val *bc_base_BiogenicStockMovement_get_evidence_ids(BcBase_BiogenicStockMovement view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_BiogenicEndScenario;
static inline BcStatus bc_base_BiogenicEndScenario_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_BiogenicEndScenario *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "BiogenicEndScenario", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_BiogenicEndScenario_get_scenario_revision(BcBase_BiogenicEndScenario view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_base_BiogenicEndScenario_get_expected_fate(BcBase_BiogenicEndScenario view) {
  return yyjson_obj_get(view.value, "expected_fate");
}
static inline yyjson_val *bc_base_BiogenicEndScenario_get_description(BcBase_BiogenicEndScenario view) {
  return yyjson_obj_get(view.value, "description");
}
static inline yyjson_val *bc_base_BiogenicEndScenario_get_evidence_ids(BcBase_BiogenicEndScenario view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_BiogenicStockRecord;
static inline BcStatus bc_base_BiogenicStockRecord_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_BiogenicStockRecord *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "BiogenicStockRecord", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_id(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_workspace_id(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_created_at(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_created_by(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_stock_id(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "stock_id");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_version(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_physical_scope_id(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_material_use_id(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "material_use_id");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_product_revision(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_stock_kind(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "stock_kind");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_stock_basis(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "stock_basis");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_stock_unit(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "stock_unit");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_initial_stock_kgc(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "initial_stock_kgc");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_initial_sources(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "initial_sources");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_movements(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "movements");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_remaining_stock_kgc(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "remaining_stock_kgc");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_atmospheric_uptake_kgc(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "atmospheric_uptake_kgc");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_reference_period_years(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "reference_period_years");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_balance_tolerance_kgc(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "balance_tolerance_kgc");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_end_scenario(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "end_scenario");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_interpretation_status(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "interpretation_status");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_unresolved_reasons(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "unresolved_reasons");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_accounting_convention(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "accounting_convention");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_accounting_rule_id(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "accounting_rule_id");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_biogenic_impact_observation_ids(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "biogenic_impact_observation_ids");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_evidence_ids(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_immutable(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_BiogenicStockRecord_get_content_hash(BcBase_BiogenicStockRecord view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_SnapshotRef;
static inline BcStatus bc_base_SnapshotRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_SnapshotRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "SnapshotRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_SnapshotRef_get_snapshot_id(BcBase_SnapshotRef view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_base_SnapshotRef_get_result_hash(BcBase_SnapshotRef view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_base_SnapshotRef_get_input_hash(BcBase_SnapshotRef view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_base_SnapshotRef_get_scenario_revision(BcBase_SnapshotRef view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
typedef struct { yyjson_val *value; } BcBase_RecommendationProductPair;
static inline BcStatus bc_base_RecommendationProductPair_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RecommendationProductPair *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RecommendationProductPair", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_baseline_material_use_id(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "baseline_material_use_id");
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_alternative_material_use_id(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "alternative_material_use_id");
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_baseline_product_revision(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "baseline_product_revision");
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_alternative_product_revision(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "alternative_product_revision");
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_plant_identity_state(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "plant_identity_state");
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_baseline_plant_id(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "baseline_plant_id");
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_alternative_plant_id(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "alternative_plant_id");
}
static inline yyjson_val *bc_base_RecommendationProductPair_get_plant_identity_reason(BcBase_RecommendationProductPair view) {
  return yyjson_obj_get(view.value, "plant_identity_reason");
}
typedef struct { yyjson_val *value; } BcBase_RecommendationQuantityChange;
static inline BcStatus bc_base_RecommendationQuantityChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RecommendationQuantityChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RecommendationQuantityChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_RecommendationQuantityChange_get_baseline_material_use_id(BcBase_RecommendationQuantityChange view) {
  return yyjson_obj_get(view.value, "baseline_material_use_id");
}
static inline yyjson_val *bc_base_RecommendationQuantityChange_get_alternative_material_use_id(BcBase_RecommendationQuantityChange view) {
  return yyjson_obj_get(view.value, "alternative_material_use_id");
}
static inline yyjson_val *bc_base_RecommendationQuantityChange_get_baseline_quantity(BcBase_RecommendationQuantityChange view) {
  return yyjson_obj_get(view.value, "baseline_quantity");
}
static inline yyjson_val *bc_base_RecommendationQuantityChange_get_alternative_quantity(BcBase_RecommendationQuantityChange view) {
  return yyjson_obj_get(view.value, "alternative_quantity");
}
static inline yyjson_val *bc_base_RecommendationQuantityChange_get_reason(BcBase_RecommendationQuantityChange view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_RecommendationQuantityChange_get_evidence_ids(BcBase_RecommendationQuantityChange view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_SensitivityCase;
static inline BcStatus bc_base_SensitivityCase_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_SensitivityCase *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "SensitivityCase", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_SensitivityCase_get_case_id(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "case_id");
}
static inline yyjson_val *bc_base_SensitivityCase_get_parameter_id(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "parameter_id");
}
static inline yyjson_val *bc_base_SensitivityCase_get_scenario_revision(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_base_SensitivityCase_get_comparison_status(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "comparison_status");
}
static inline yyjson_val *bc_base_SensitivityCase_get_baseline_kgco2e(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "baseline_kgco2e");
}
static inline yyjson_val *bc_base_SensitivityCase_get_alternative_kgco2e(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "alternative_kgco2e");
}
static inline yyjson_val *bc_base_SensitivityCase_get_delta_kgco2e(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "delta_kgco2e");
}
static inline yyjson_val *bc_base_SensitivityCase_get_preferred(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "preferred");
}
static inline yyjson_val *bc_base_SensitivityCase_get_evidence_ids(BcBase_SensitivityCase view) {
  return yyjson_obj_get(view.value, "evidence_ids");
}
typedef struct { yyjson_val *value; } BcBase_RecommendationSensitivity;
static inline BcStatus bc_base_RecommendationSensitivity_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RecommendationSensitivity *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RecommendationSensitivity", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_RecommendationSensitivity_get_status(BcBase_RecommendationSensitivity view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_base_RecommendationSensitivity_get_conclusion(BcBase_RecommendationSensitivity view) {
  return yyjson_obj_get(view.value, "conclusion");
}
static inline yyjson_val *bc_base_RecommendationSensitivity_get_cases(BcBase_RecommendationSensitivity view) {
  return yyjson_obj_get(view.value, "cases");
}
static inline yyjson_val *bc_base_RecommendationSensitivity_get_reason(BcBase_RecommendationSensitivity view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_RecommendationSensitivity_get_rule_id(BcBase_RecommendationSensitivity view) {
  return yyjson_obj_get(view.value, "rule_id");
}
typedef struct { yyjson_val *value; } BcBase_RecommendationHumanDecision;
static inline BcStatus bc_base_RecommendationHumanDecision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RecommendationHumanDecision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RecommendationHumanDecision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_RecommendationHumanDecision_get_decision(BcBase_RecommendationHumanDecision view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_base_RecommendationHumanDecision_get_actor_id(BcBase_RecommendationHumanDecision view) {
  return yyjson_obj_get(view.value, "actor_id");
}
static inline yyjson_val *bc_base_RecommendationHumanDecision_get_decided_at(BcBase_RecommendationHumanDecision view) {
  return yyjson_obj_get(view.value, "decided_at");
}
static inline yyjson_val *bc_base_RecommendationHumanDecision_get_reason(BcBase_RecommendationHumanDecision view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_base_RecommendationHumanDecision_get_review_decision_ids(BcBase_RecommendationHumanDecision view) {
  return yyjson_obj_get(view.value, "review_decision_ids");
}
static inline yyjson_val *bc_base_RecommendationHumanDecision_get_created_scenario_revision(BcBase_RecommendationHumanDecision view) {
  return yyjson_obj_get(view.value, "created_scenario_revision");
}
typedef struct { yyjson_val *value; } BcBase_RecommendationRevision;
static inline BcStatus bc_base_RecommendationRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RecommendationRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RecommendationRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_RecommendationRevision_get_id(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_workspace_id(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_created_at(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_created_by(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_recommendation_id(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "recommendation_id");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_version(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_project_id(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_baseline_snapshot(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "baseline_snapshot");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_alternative_snapshot(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "alternative_snapshot");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_affected_material_use_ids(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "affected_material_use_ids");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_changes(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "changes");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_product_pairs(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "product_pairs");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_quantity_changes(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "quantity_changes");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_functional_checks(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "functional_checks");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_comparison(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "comparison");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_baseline_coverage(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "baseline_coverage");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_alternative_coverage(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "alternative_coverage");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_sensitivity(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "sensitivity");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_unresolved_conditions(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "unresolved_conditions");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_state(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_interpretation(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "interpretation");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_decision(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_search_scope(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "search_scope");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_baseline_preserved(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "baseline_preserved");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_immutable(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_RecommendationRevision_get_content_hash(BcBase_RecommendationRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_RecommendationRevisionDraft;
static inline BcStatus bc_base_RecommendationRevisionDraft_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RecommendationRevisionDraft *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RecommendationRevisionDraft", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_RecommendationValidationContext;
static inline BcStatus bc_base_RecommendationValidationContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_RecommendationValidationContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "RecommendationValidationContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_RecommendationValidationContext_get_snapshots(BcBase_RecommendationValidationContext view) {
  return yyjson_obj_get(view.value, "snapshots");
}
typedef struct { yyjson_val *value; } BcBase_ResourceRevisionRef;
static inline BcStatus bc_base_ResourceRevisionRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ResourceRevisionRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ResourceRevisionRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ResourceRevisionRef_get_resource_type(BcBase_ResourceRevisionRef view) {
  return yyjson_obj_get(view.value, "resource_type");
}
static inline yyjson_val *bc_base_ResourceRevisionRef_get_revision(BcBase_ResourceRevisionRef view) {
  return yyjson_obj_get(view.value, "revision");
}
typedef struct { yyjson_val *value; } BcBase_ModelRevision;
static inline BcStatus bc_base_ModelRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ModelRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ModelRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ModelRevision_get_id(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ModelRevision_get_workspace_id(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ModelRevision_get_created_at(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ModelRevision_get_created_by(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ModelRevision_get_model_id(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "model_id");
}
static inline yyjson_val *bc_base_ModelRevision_get_source_artifact_id(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "source_artifact_id");
}
static inline yyjson_val *bc_base_ModelRevision_get_source_hash(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "source_hash");
}
static inline yyjson_val *bc_base_ModelRevision_get_schema_id(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "schema_id");
}
static inline yyjson_val *bc_base_ModelRevision_get_source_units(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "source_units");
}
static inline yyjson_val *bc_base_ModelRevision_get_georeference_state(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "georeference_state");
}
static inline yyjson_val *bc_base_ModelRevision_get_processing_settings(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "processing_settings");
}
static inline yyjson_val *bc_base_ModelRevision_get_content_hash(BcBase_ModelRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_ElementRevision;
static inline BcStatus bc_base_ElementRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_ElementRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "ElementRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_ElementRevision_get_id(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_ElementRevision_get_workspace_id(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_ElementRevision_get_created_at(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_ElementRevision_get_created_by(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_ElementRevision_get_model_revision(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_base_ElementRevision_get_global_id(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "global_id");
}
static inline yyjson_val *bc_base_ElementRevision_get_ifc_class(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "ifc_class");
}
static inline yyjson_val *bc_base_ElementRevision_get_ifc_step_id(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "ifc_step_id");
}
static inline yyjson_val *bc_base_ElementRevision_get_spatial_path(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "spatial_path");
}
static inline yyjson_val *bc_base_ElementRevision_get_viewer_ids(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "viewer_ids");
}
static inline yyjson_val *bc_base_ElementRevision_get_geometry_quality(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "geometry_quality");
}
static inline yyjson_val *bc_base_ElementRevision_get_issues(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_base_ElementRevision_get_content_hash(BcBase_ElementRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_MaterialUse;
static inline BcStatus bc_base_MaterialUse_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_MaterialUse *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "MaterialUse", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_DatasetRecordKind;
static inline BcStatus bc_base_DatasetRecordKind_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DatasetRecordKind *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DatasetRecordKind", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_DatasetSection;
static inline BcStatus bc_base_DatasetSection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DatasetSection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DatasetSection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_DatasetSection_get_kind(BcBase_DatasetSection view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_base_DatasetSection_get_record_count(BcBase_DatasetSection view) {
  return yyjson_obj_get(view.value, "record_count");
}
static inline yyjson_val *bc_base_DatasetSection_get_record_refs(BcBase_DatasetSection view) {
  return yyjson_obj_get(view.value, "record_refs");
}
static inline yyjson_val *bc_base_DatasetSection_get_section_hash(BcBase_DatasetSection view) {
  return yyjson_obj_get(view.value, "section_hash");
}
typedef struct { yyjson_val *value; } BcBase_DatasetArtifactRef;
static inline BcStatus bc_base_DatasetArtifactRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DatasetArtifactRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DatasetArtifactRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_DatasetArtifactRef_get_artifact_id(BcBase_DatasetArtifactRef view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_base_DatasetArtifactRef_get_content_hash(BcBase_DatasetArtifactRef view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_base_DatasetArtifactRef_get_media_type(BcBase_DatasetArtifactRef view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_base_DatasetArtifactRef_get_role(BcBase_DatasetArtifactRef view) {
  return yyjson_obj_get(view.value, "role");
}
static inline yyjson_val *bc_base_DatasetArtifactRef_get_content_url(BcBase_DatasetArtifactRef view) {
  return yyjson_obj_get(view.value, "content_url");
}
static inline yyjson_val *bc_base_DatasetArtifactRef_get_redistribution(BcBase_DatasetArtifactRef view) {
  return yyjson_obj_get(view.value, "redistribution");
}
typedef struct { yyjson_val *value; } BcBase_DatasetManifest;
static inline BcStatus bc_base_DatasetManifest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DatasetManifest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DatasetManifest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_DatasetManifest_get_id(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_DatasetManifest_get_workspace_id(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_DatasetManifest_get_created_at(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_DatasetManifest_get_created_by(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_DatasetManifest_get_dataset_id(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "dataset_id");
}
static inline yyjson_val *bc_base_DatasetManifest_get_version(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_DatasetManifest_get_immutable(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_DatasetManifest_get_state(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_base_DatasetManifest_get_import_provenance(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "import_provenance");
}
static inline yyjson_val *bc_base_DatasetManifest_get_sections(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "sections");
}
static inline yyjson_val *bc_base_DatasetManifest_get_artifacts(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "artifacts");
}
static inline yyjson_val *bc_base_DatasetManifest_get_issues(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_base_DatasetManifest_get_content_hash(BcBase_DatasetManifest view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_DatasetRecordsPage;
static inline BcStatus bc_base_DatasetRecordsPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_DatasetRecordsPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "DatasetRecordsPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcBase_AssessmentRevision;
static inline BcStatus bc_base_AssessmentRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_AssessmentRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "AssessmentRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_AssessmentRevision_get_id(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_workspace_id(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_created_at(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_created_by(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_assessment_id(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "assessment_id");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_version(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_snapshot(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_immutable(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_base_AssessmentRevision_get_content_hash(BcBase_AssessmentRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcBase_AssessmentRevisionView;
static inline BcStatus bc_base_AssessmentRevisionView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_AssessmentRevisionView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "AssessmentRevisionView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_AssessmentRevisionView_get_assessment_revision(BcBase_AssessmentRevisionView view) {
  return yyjson_obj_get(view.value, "assessment_revision");
}
static inline yyjson_val *bc_base_AssessmentRevisionView_get_workflow(BcBase_AssessmentRevisionView view) {
  return yyjson_obj_get(view.value, "workflow");
}
typedef struct { yyjson_val *value; } BcBase_SubstitutionContractContext;
static inline BcStatus bc_base_SubstitutionContractContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcBase_SubstitutionContractContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "base", "SubstitutionContractContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_base_SubstitutionContractContext_get_baseline_snapshot(BcBase_SubstitutionContractContext view) {
  return yyjson_obj_get(view.value, "baseline_snapshot");
}
static inline yyjson_val *bc_base_SubstitutionContractContext_get_alternative_snapshot(BcBase_SubstitutionContractContext view) {
  return yyjson_obj_get(view.value, "alternative_snapshot");
}
static inline yyjson_val *bc_base_SubstitutionContractContext_get_preview(BcBase_SubstitutionContractContext view) {
  return yyjson_obj_get(view.value, "preview");
}
static inline yyjson_val *bc_base_SubstitutionContractContext_get_commit_request(BcBase_SubstitutionContractContext view) {
  return yyjson_obj_get(view.value, "commit_request");
}
static inline yyjson_val *bc_base_SubstitutionContractContext_get_comparison(BcBase_SubstitutionContractContext view) {
  return yyjson_obj_get(view.value, "comparison");
}
typedef struct { yyjson_val *value; } BcWholeLife_Root;
static inline BcStatus bc_whole_life_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_Id;
static inline BcStatus bc_whole_life_Id_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Id *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Id", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_Hash;
static inline BcStatus bc_whole_life_Hash_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Hash *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Hash", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_Decimal;
static inline BcStatus bc_whole_life_Decimal_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Decimal *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Decimal", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_PositiveDecimal;
static inline BcStatus bc_whole_life_PositiveDecimal_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_PositiveDecimal *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "PositiveDecimal", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_NonnegativeDecimal;
static inline BcStatus bc_whole_life_NonnegativeDecimal_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_NonnegativeDecimal *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "NonnegativeDecimal", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_Fraction;
static inline BcStatus bc_whole_life_Fraction_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Fraction *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Fraction", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_UtcTimestamp;
static inline BcStatus bc_whole_life_UtcTimestamp_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_UtcTimestamp *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "UtcTimestamp", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_RevisionRef;
static inline BcStatus bc_whole_life_RevisionRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_RevisionRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "RevisionRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_MethodReference;
static inline BcStatus bc_whole_life_MethodReference_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_MethodReference *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "MethodReference", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_Problem;
static inline BcStatus bc_whole_life_Problem_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Problem *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Problem", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_Interval;
static inline BcStatus bc_whole_life_Interval_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Interval *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Interval", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_Interval_get_start(BcWholeLife_Interval view) {
  return yyjson_obj_get(view.value, "start");
}
static inline yyjson_val *bc_whole_life_Interval_get_end(BcWholeLife_Interval view) {
  return yyjson_obj_get(view.value, "end");
}
static inline yyjson_val *bc_whole_life_Interval_get_timezone(BcWholeLife_Interval view) {
  return yyjson_obj_get(view.value, "timezone");
}
static inline yyjson_val *bc_whole_life_Interval_get_aggregation(BcWholeLife_Interval view) {
  return yyjson_obj_get(view.value, "aggregation");
}
static inline yyjson_val *bc_whole_life_Interval_get_time_basis(BcWholeLife_Interval view) {
  return yyjson_obj_get(view.value, "time_basis");
}
static inline yyjson_val *bc_whole_life_Interval_get_calendar_year(BcWholeLife_Interval view) {
  return yyjson_obj_get(view.value, "calendar_year");
}
typedef struct { yyjson_val *value; } BcWholeLife_GeoLocation;
static inline BcStatus bc_whole_life_GeoLocation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_GeoLocation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "GeoLocation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_GeoLocation_get_country(BcWholeLife_GeoLocation view) {
  return yyjson_obj_get(view.value, "country");
}
static inline yyjson_val *bc_whole_life_GeoLocation_get_precision(BcWholeLife_GeoLocation view) {
  return yyjson_obj_get(view.value, "precision");
}
static inline yyjson_val *bc_whole_life_GeoLocation_get_label(BcWholeLife_GeoLocation view) {
  return yyjson_obj_get(view.value, "label");
}
static inline yyjson_val *bc_whole_life_GeoLocation_get_latitude(BcWholeLife_GeoLocation view) {
  return yyjson_obj_get(view.value, "latitude");
}
static inline yyjson_val *bc_whole_life_GeoLocation_get_longitude(BcWholeLife_GeoLocation view) {
  return yyjson_obj_get(view.value, "longitude");
}
typedef struct { yyjson_val *value; } BcWholeLife_ReferenceConditions;
static inline BcStatus bc_whole_life_ReferenceConditions_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ReferenceConditions *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ReferenceConditions", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ReferenceConditions_get_test_method(BcWholeLife_ReferenceConditions view) {
  return yyjson_obj_get(view.value, "test_method");
}
static inline yyjson_val *bc_whole_life_ReferenceConditions_get_temperature_c(BcWholeLife_ReferenceConditions view) {
  return yyjson_obj_get(view.value, "temperature_c");
}
static inline yyjson_val *bc_whole_life_ReferenceConditions_get_humidity_fraction(BcWholeLife_ReferenceConditions view) {
  return yyjson_obj_get(view.value, "humidity_fraction");
}
static inline yyjson_val *bc_whole_life_ReferenceConditions_get_moisture_basis(BcWholeLife_ReferenceConditions view) {
  return yyjson_obj_get(view.value, "moisture_basis");
}
static inline yyjson_val *bc_whole_life_ReferenceConditions_get_description(BcWholeLife_ReferenceConditions view) {
  return yyjson_obj_get(view.value, "description");
}
typedef struct { yyjson_val *value; } BcWholeLife_Unit;
static inline BcStatus bc_whole_life_Unit_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Unit *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Unit", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_Unit_get_unit_id(BcWholeLife_Unit view) {
  return yyjson_obj_get(view.value, "unit_id");
}
static inline yyjson_val *bc_whole_life_Unit_get_quantity_kind(BcWholeLife_Unit view) {
  return yyjson_obj_get(view.value, "quantity_kind");
}
static inline yyjson_val *bc_whole_life_Unit_get_scale_to_canonical(BcWholeLife_Unit view) {
  return yyjson_obj_get(view.value, "scale_to_canonical");
}
static inline yyjson_val *bc_whole_life_Unit_get_canonical_unit_id(BcWholeLife_Unit view) {
  return yyjson_obj_get(view.value, "canonical_unit_id");
}
static inline yyjson_val *bc_whole_life_Unit_get_offset_to_canonical(BcWholeLife_Unit view) {
  return yyjson_obj_get(view.value, "offset_to_canonical");
}
typedef struct { yyjson_val *value; } BcWholeLife_Coverage;
static inline BcStatus bc_whole_life_Coverage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Coverage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Coverage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_Coverage_get_coverage_id(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "coverage_id");
}
static inline yyjson_val *bc_whole_life_Coverage_get_service_id(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "service_id");
}
static inline yyjson_val *bc_whole_life_Coverage_get_zone_ids(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "zone_ids");
}
static inline yyjson_val *bc_whole_life_Coverage_get_system_ids(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "system_ids");
}
static inline yyjson_val *bc_whole_life_Coverage_get_interval(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_whole_life_Coverage_get_energy_boundary(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "energy_boundary");
}
static inline yyjson_val *bc_whole_life_Coverage_get_included_process_ids(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "included_process_ids");
}
static inline yyjson_val *bc_whole_life_Coverage_get_role(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "role");
}
static inline yyjson_val *bc_whole_life_Coverage_get_parent_coverage_id(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "parent_coverage_id");
}
static inline yyjson_val *bc_whole_life_Coverage_get_selected_for_calculation(BcWholeLife_Coverage view) {
  return yyjson_obj_get(view.value, "selected_for_calculation");
}
typedef struct { yyjson_val *value; } BcWholeLife_TypedDependency;
static inline BcStatus bc_whole_life_TypedDependency_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_TypedDependency *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "TypedDependency", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_AreaRevision;
static inline BcStatus bc_whole_life_AreaRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_AreaRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "AreaRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_id(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_evidence_refs(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_review_state(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_data_nature(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_definition_id(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "definition_id");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_area_type(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "area_type");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_value(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_included_space_ids(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "included_space_ids");
}
static inline yyjson_val *bc_whole_life_AreaRevision_get_measurement_rule(BcWholeLife_AreaRevision view) {
  return yyjson_obj_get(view.value, "measurement_rule");
}
typedef struct { yyjson_val *value; } BcWholeLife_ProjectContext;
static inline BcStatus bc_whole_life_ProjectContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ProjectContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ProjectContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_id(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_evidence_refs(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_review_state(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_data_nature(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_intervention_type(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "intervention_type");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_site_location(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "site_location");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_construction_period(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "construction_period");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_commissioning_year(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "commissioning_year");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_areas(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "areas");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_functional_equivalent(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "functional_equivalent");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_retained_items(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "retained_items");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_existing_asset_policy_id(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "existing_asset_policy_id");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_physical_boundary(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "physical_boundary");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_category_statuses(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "category_statuses");
}
static inline yyjson_val *bc_whole_life_ProjectContext_get_cutoff_rule_id(BcWholeLife_ProjectContext view) {
  return yyjson_obj_get(view.value, "cutoff_rule_id");
}
typedef struct { yyjson_val *value; } BcWholeLife_FactorRevision;
static inline BcStatus bc_whole_life_FactorRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_FactorRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "FactorRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_id(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_evidence_refs(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_review_state(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_data_nature(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_factor_kind(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "factor_kind");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_value(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_reference_quantity(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "reference_quantity");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_method(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "method");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_indicator_id(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "indicator_id");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_geography(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "geography");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_technology(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "technology");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_data_period(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "data_period");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_process_boundary(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "process_boundary");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_energy_basis(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "energy_basis");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_temporal_policy(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "temporal_policy");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_source_license(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "source_license");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_quality(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "quality");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_covered_modules(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "covered_modules");
}
static inline yyjson_val *bc_whole_life_FactorRevision_get_applicable_carrier_ids(BcWholeLife_FactorRevision view) {
  return yyjson_obj_get(view.value, "applicable_carrier_ids");
}
typedef struct { yyjson_val *value; } BcWholeLife_UseSchedule;
static inline BcStatus bc_whole_life_UseSchedule_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_UseSchedule *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "UseSchedule", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_id(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_evidence_refs(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_review_state(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_data_nature(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_zone_ids(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "zone_ids");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_design_occupants(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "design_occupants");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_timezone(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "timezone");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_interval(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_entries(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "entries");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_people_heat_gains(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "people_heat_gains");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_ventilation_requirement(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "ventilation_requirement");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_dhw_use(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "dhw_use");
}
static inline yyjson_val *bc_whole_life_UseSchedule_get_comfort_criteria(BcWholeLife_UseSchedule view) {
  return yyjson_obj_get(view.value, "comfort_criteria");
}
typedef struct { yyjson_val *value; } BcWholeLife_Zone;
static inline BcStatus bc_whole_life_Zone_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Zone *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Zone", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_Zone_get_id(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_Zone_get_evidence_refs(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_Zone_get_review_state(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_Zone_get_data_nature(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_Zone_get_use_type(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "use_type");
}
static inline yyjson_val *bc_whole_life_Zone_get_physical_space_ids(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "physical_space_ids");
}
static inline yyjson_val *bc_whole_life_Zone_get_area_ref(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "area_ref");
}
static inline yyjson_val *bc_whole_life_Zone_get_volume(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "volume");
}
static inline yyjson_val *bc_whole_life_Zone_get_orientation_deg(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "orientation_deg");
}
static inline yyjson_val *bc_whole_life_Zone_get_adjacencies(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "adjacencies");
}
static inline yyjson_val *bc_whole_life_Zone_get_system_refs(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "system_refs");
}
static inline yyjson_val *bc_whole_life_Zone_get_use_schedule_ref(BcWholeLife_Zone view) {
  return yyjson_obj_get(view.value, "use_schedule_ref");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnvelopeElement;
static inline BcStatus bc_whole_life_EnvelopeElement_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnvelopeElement *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnvelopeElement", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_id(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_evidence_refs(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_review_state(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_data_nature(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_zone_ref(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "zone_ref");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_material_use_refs(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "material_use_refs");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_surface_kind(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "surface_kind");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_area(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "area");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_quantity_basis(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "quantity_basis");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_opening_area(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "opening_area");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_thermal_path(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "thermal_path");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_thermal_bridges(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "thermal_bridges");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_thermal_capacity(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "thermal_capacity");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_glazing(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "glazing");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_airtightness(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "airtightness");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_shading(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "shading");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_solar_absorptivity(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "solar_absorptivity");
}
static inline yyjson_val *bc_whole_life_EnvelopeElement_get_emissivity(BcWholeLife_EnvelopeElement view) {
  return yyjson_obj_get(view.value, "emissivity");
}
typedef struct { yyjson_val *value; } BcWholeLife_ClimateInput;
static inline BcStatus bc_whole_life_ClimateInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ClimateInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ClimateInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_id(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_evidence_refs(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_review_state(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_data_nature(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_source_artifact_ref(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "source_artifact_ref");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_station(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "station");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_altitude(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "altitude");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_weather_period_kind(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "weather_period_kind");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_source_interval(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "source_interval");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_scenario_id(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_time_step_seconds(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "time_step_seconds");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_timezone(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "timezone");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_dst_policy(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "dst_policy");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_missing_interval_policy(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "missing_interval_policy");
}
static inline yyjson_val *bc_whole_life_ClimateInput_get_design_conditions(BcWholeLife_ClimateInput view) {
  return yyjson_obj_get(view.value, "design_conditions");
}
typedef struct { yyjson_val *value; } BcWholeLife_BuildingDescription;
static inline BcStatus bc_whole_life_BuildingDescription_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_BuildingDescription *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "BuildingDescription", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_id(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_evidence_refs(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_review_state(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_data_nature(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_project_context_ref(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "project_context_ref");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_zone_refs(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "zone_refs");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_envelope_refs(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "envelope_refs");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_use_schedule_refs(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "use_schedule_refs");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_climate_ref(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "climate_ref");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_source_model_ref(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "source_model_ref");
}
static inline yyjson_val *bc_whole_life_BuildingDescription_get_geometry_artifact_ref(BcWholeLife_BuildingDescription view) {
  return yyjson_obj_get(view.value, "geometry_artifact_ref");
}
typedef struct { yyjson_val *value; } BcWholeLife_OperationalModelRevision;
static inline BcStatus bc_whole_life_OperationalModelRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_OperationalModelRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "OperationalModelRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_id(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_evidence_refs(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_review_state(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_data_nature(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_model_name(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "model_name");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_model_kind(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "model_kind");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_purpose(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_source_artifact_ref(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "source_artifact_ref");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_method_edition(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "method_edition");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_tool(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "tool");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_building_description_ref(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "building_description_ref");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_external_input_manifest(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "external_input_manifest");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_use_assumption_refs(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "use_assumption_refs");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_dependency_refs(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "dependency_refs");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_model_input_hash(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "model_input_hash");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_coverage_manifest(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "coverage_manifest");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_time_aggregation(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "time_aggregation");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_diagnostics(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "diagnostics");
}
static inline yyjson_val *bc_whole_life_OperationalModelRevision_get_review_ref(BcWholeLife_OperationalModelRevision view) {
  return yyjson_obj_get(view.value, "review_ref");
}
typedef struct { yyjson_val *value; } BcWholeLife_TechnicalSystem;
static inline BcStatus bc_whole_life_TechnicalSystem_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_TechnicalSystem *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "TechnicalSystem", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_id(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_evidence_refs(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_review_state(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_data_nature(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_service_types(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "service_types");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_served_zone_refs(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "served_zone_refs");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_served_scope_ids(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "served_scope_ids");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_component_refs(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "component_refs");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_carrier_ids(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "carrier_ids");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_service_allocation(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "service_allocation");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_connections(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "connections");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_design_conditions(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "design_conditions");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_control_strategy(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "control_strategy");
}
static inline yyjson_val *bc_whole_life_TechnicalSystem_get_backup_system_refs(BcWholeLife_TechnicalSystem view) {
  return yyjson_obj_get(view.value, "backup_system_refs");
}
typedef struct { yyjson_val *value; } BcWholeLife_EquipmentInstance;
static inline BcStatus bc_whole_life_EquipmentInstance_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EquipmentInstance *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EquipmentInstance", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_id(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_evidence_refs(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_review_state(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_data_nature(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_system_ref(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "system_ref");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_physical_scope_id(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_product_ref(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "product_ref");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_representation(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "representation");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_model_name(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "model_name");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_count(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "count");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_reference_size(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "reference_size");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_impact_refs(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "impact_refs");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_capacity(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "capacity");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_capacity_conditions(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "capacity_conditions");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_service_life(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "service_life");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_installation_state(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "installation_state");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_maintenance_event_refs(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "maintenance_event_refs");
}
static inline yyjson_val *bc_whole_life_EquipmentInstance_get_end_of_life_flow_refs(BcWholeLife_EquipmentInstance view) {
  return yyjson_obj_get(view.value, "end_of_life_flow_refs");
}
typedef struct { yyjson_val *value; } BcWholeLife_RefrigerantMovement;
static inline BcStatus bc_whole_life_RefrigerantMovement_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_RefrigerantMovement *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "RefrigerantMovement", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_id(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_evidence_refs(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_review_state(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_data_nature(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_time_years(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "time_years");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_movement_kind(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "movement_kind");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_mass(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "mass");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_event_scope_id(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "event_scope_id");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_reporting_module(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "reporting_module");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_included_in_epd(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "included_in_epd");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_epd_factor_ref(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "epd_factor_ref");
}
static inline yyjson_val *bc_whole_life_RefrigerantMovement_get_production_factor_ref(BcWholeLife_RefrigerantMovement view) {
  return yyjson_obj_get(view.value, "production_factor_ref");
}
typedef struct { yyjson_val *value; } BcWholeLife_RefrigerantInventory;
static inline BcStatus bc_whole_life_RefrigerantInventory_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_RefrigerantInventory *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "RefrigerantInventory", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_id(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_evidence_refs(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_review_state(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_data_nature(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_equipment_ref(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "equipment_ref");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_substance_id(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "substance_id");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_initial_charge(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "initial_charge");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_charge_boundary(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "charge_boundary");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_characterization_factor_ref(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "characterization_factor_ref");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_leakage_model(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "leakage_model");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_movements(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "movements");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_recovery_fraction(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "recovery_fraction");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_recovered_treatment_refs(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "recovered_treatment_refs");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_covered_epd_processes(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "covered_epd_processes");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_period_start_years(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "period_start_years");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_period_end_years(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "period_end_years");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_closing_stock(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "closing_stock");
}
static inline yyjson_val *bc_whole_life_RefrigerantInventory_get_balance_tolerance_kg(BcWholeLife_RefrigerantInventory view) {
  return yyjson_obj_get(view.value, "balance_tolerance_kg");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyDemand;
static inline BcStatus bc_whole_life_EnergyDemand_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyDemand *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyDemand", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_id(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_evidence_refs(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_review_state(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_data_nature(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_coverage(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "coverage");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_model_ref(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "model_ref");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_model_input_hash(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "model_input_hash");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_quantity(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_quantity_scope(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "quantity_scope");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_conversion_allocation_ref(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "conversion_allocation_ref");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_dependency_refs(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "dependency_refs");
}
static inline yyjson_val *bc_whole_life_EnergyDemand_get_uncounted_auxiliaries(BcWholeLife_EnergyDemand view) {
  return yyjson_obj_get(view.value, "uncounted_auxiliaries");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyIntensity;
static inline BcStatus bc_whole_life_EnergyIntensity_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyIntensity *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyIntensity", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_id(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_evidence_refs(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_review_state(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_data_nature(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_value(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_area_ref(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "area_ref");
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_time_basis_years(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "time_basis_years");
}
static inline yyjson_val *bc_whole_life_EnergyIntensity_get_conversion_rule_id(BcWholeLife_EnergyIntensity view) {
  return yyjson_obj_get(view.value, "conversion_rule_id");
}
typedef struct { yyjson_val *value; } BcWholeLife_DeliveredEnergy;
static inline BcStatus bc_whole_life_DeliveredEnergy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_DeliveredEnergy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "DeliveredEnergy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_id(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_evidence_refs(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_review_state(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_data_nature(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_coverage(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "coverage");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_model_ref(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "model_ref");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_model_input_hash(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "model_input_hash");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_carrier_id(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "carrier_id");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_quantity(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_quantity_scope(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "quantity_scope");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_factor_ref(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "factor_ref");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_source_kind(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "source_kind");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_conversion_ref(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "conversion_ref");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_source_intensity_ref(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "source_intensity_ref");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_dependency_refs(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "dependency_refs");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_uncounted_auxiliaries(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "uncounted_auxiliaries");
}
static inline yyjson_val *bc_whole_life_DeliveredEnergy_get_energy_basis(BcWholeLife_DeliveredEnergy view) {
  return yyjson_obj_get(view.value, "energy_basis");
}
typedef struct { yyjson_val *value; } BcWholeLife_DemandConversion;
static inline BcStatus bc_whole_life_DemandConversion_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_DemandConversion *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "DemandConversion", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_DemandConversion_get_id(BcWholeLife_DemandConversion view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_DemandConversion_get_evidence_refs(BcWholeLife_DemandConversion view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_DemandConversion_get_review_state(BcWholeLife_DemandConversion view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_DemandConversion_get_data_nature(BcWholeLife_DemandConversion view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_DemandConversion_get_demand_ref(BcWholeLife_DemandConversion view) {
  return yyjson_obj_get(view.value, "demand_ref");
}
static inline yyjson_val *bc_whole_life_DemandConversion_get_rule_id(BcWholeLife_DemandConversion view) {
  return yyjson_obj_get(view.value, "rule_id");
}
static inline yyjson_val *bc_whole_life_DemandConversion_get_allocations(BcWholeLife_DemandConversion view) {
  return yyjson_obj_get(view.value, "allocations");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyBalance;
static inline BcStatus bc_whole_life_EnergyBalance_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyBalance *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyBalance", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_id(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_evidence_refs(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_review_state(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_data_nature(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_system_ref(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "system_ref");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_interval(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_carrier_id(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "carrier_id");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_boundary(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "boundary");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_generation(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "generation");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_grid_import(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "grid_import");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_building_consumption(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "building_consumption");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_export(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "export");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_curtailment(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "curtailment");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_losses(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "losses");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_storage_charge(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "storage_charge");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_storage_discharge(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "storage_discharge");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_storage_opening(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "storage_opening");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_storage_closing(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "storage_closing");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_storage_capacity(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "storage_capacity");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_allocation_rule_id(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "allocation_rule_id");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_export_credit_rule_id(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "export_credit_rule_id");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_performance_degradation_rule_id(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "performance_degradation_rule_id");
}
static inline yyjson_val *bc_whole_life_EnergyBalance_get_tolerance_kwh(BcWholeLife_EnergyBalance view) {
  return yyjson_obj_get(view.value, "tolerance_kwh");
}
typedef struct { yyjson_val *value; } BcWholeLife_WaterInputExtension;
static inline BcStatus bc_whole_life_WaterInputExtension_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_WaterInputExtension *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "WaterInputExtension", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_id(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_evidence_refs(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_review_state(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_data_nature(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_scope_id(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_interval(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_source_type(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "source_type");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_service_boundary(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "service_boundary");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_quantity(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_factor_ref(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "factor_ref");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_wastewater(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "wastewater");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_energy_boundary(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "energy_boundary");
}
static inline yyjson_val *bc_whole_life_WaterInputExtension_get_reuse_balance(BcWholeLife_WaterInputExtension view) {
  return yyjson_obj_get(view.value, "reuse_balance");
}
typedef struct { yyjson_val *value; } BcWholeLife_PhysicalConversion;
static inline BcStatus bc_whole_life_PhysicalConversion_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_PhysicalConversion *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "PhysicalConversion", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_id(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_evidence_refs(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_review_state(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_data_nature(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_input_quantity_ref(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "input_quantity_ref");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_output_quantity(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "output_quantity");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_path(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "path");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_scaling_rule_id(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "scaling_rule_id");
}
static inline yyjson_val *bc_whole_life_PhysicalConversion_get_scaling_domain(BcWholeLife_PhysicalConversion view) {
  return yyjson_obj_get(view.value, "scaling_domain");
}
typedef struct { yyjson_val *value; } BcWholeLife_Shipment;
static inline BcStatus bc_whole_life_Shipment_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Shipment *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Shipment", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_Shipment_get_id(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_Shipment_get_evidence_refs(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_Shipment_get_review_state(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_Shipment_get_data_nature(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_Shipment_get_physical_scope_ids(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "physical_scope_ids");
}
static inline yyjson_val *bc_whole_life_Shipment_get_product_refs(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "product_refs");
}
static inline yyjson_val *bc_whole_life_Shipment_get_allocation(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "allocation");
}
static inline yyjson_val *bc_whole_life_Shipment_get_leg_refs(BcWholeLife_Shipment view) {
  return yyjson_obj_get(view.value, "leg_refs");
}
typedef struct { yyjson_val *value; } BcWholeLife_TransportLegExtension;
static inline BcStatus bc_whole_life_TransportLegExtension_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_TransportLegExtension *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "TransportLegExtension", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_id(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_evidence_refs(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_review_state(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_data_nature(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_shipment_ref(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "shipment_ref");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_sequence(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "sequence");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_origin(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "origin");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_destination(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "destination");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_mode(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "mode");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_activity(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "activity");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_factor_ref(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "factor_ref");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_included_return_load_processes(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "included_return_load_processes");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_additional_corrections(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "additional_corrections");
}
static inline yyjson_val *bc_whole_life_TransportLegExtension_get_reporting_module(BcWholeLife_TransportLegExtension view) {
  return yyjson_obj_get(view.value, "reporting_module");
}
typedef struct { yyjson_val *value; } BcWholeLife_DeclaredEventAggregation;
static inline BcStatus bc_whole_life_DeclaredEventAggregation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_DeclaredEventAggregation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "DeclaredEventAggregation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_id(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_evidence_refs(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_review_state(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_data_nature(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_factor_ref(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "factor_ref");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_declared_service_period_years(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "declared_service_period_years");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_event_count_included(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "event_count_included");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_physical_scope_id(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_covered_event_refs(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "covered_event_refs");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_application_basis(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "application_basis");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_scaling_rule_id(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "scaling_rule_id");
}
static inline yyjson_val *bc_whole_life_DeclaredEventAggregation_get_normalization_count(BcWholeLife_DeclaredEventAggregation view) {
  return yyjson_obj_get(view.value, "normalization_count");
}
typedef struct { yyjson_val *value; } BcWholeLife_LifecycleEventExtension;
static inline BcStatus bc_whole_life_LifecycleEventExtension_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_LifecycleEventExtension *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "LifecycleEventExtension", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_id(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_evidence_refs(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_review_state(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_data_nature(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_event_type(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "event_type");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_physical_item_ref(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "physical_item_ref");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_time_years(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "time_years");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_affected_fraction(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "affected_fraction");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_schedule(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "schedule");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_incoming_products(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "incoming_products");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_outgoing_flow_refs(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "outgoing_flow_refs");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_consumable_product_refs(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "consumable_product_refs");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_activity_factor_refs(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "activity_factor_refs");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_aggregation_ref(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "aggregation_ref");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_post_event_dependencies(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "post_event_dependencies");
}
static inline yyjson_val *bc_whole_life_LifecycleEventExtension_get_reporting_module(BcWholeLife_LifecycleEventExtension view) {
  return yyjson_obj_get(view.value, "reporting_module");
}
typedef struct { yyjson_val *value; } BcWholeLife_TreatmentFlow;
static inline BcStatus bc_whole_life_TreatmentFlow_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_TreatmentFlow *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "TreatmentFlow", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_id(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_evidence_refs(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_review_state(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_data_nature(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_physical_scope_id(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_parent_flow_ref(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "parent_flow_ref");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_stage_kind(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "stage_kind");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_input_mass(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "input_mass");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_output_mass(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "output_mass");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_stage_fraction(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "stage_fraction");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_fraction_denominator(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "fraction_denominator");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_processing_yield(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "processing_yield");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_output_refs(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "output_refs");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_transport_shipment_ref(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "transport_shipment_ref");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_treatment_factor_ref(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "treatment_factor_ref");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_secondary_quality(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "secondary_quality");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_substituted_product_ref(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "substituted_product_ref");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_module_assignment_rule_id(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "module_assignment_rule_id");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_reporting_module(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "reporting_module");
}
static inline yyjson_val *bc_whole_life_TreatmentFlow_get_tolerance_kg(BcWholeLife_TreatmentFlow view) {
  return yyjson_obj_get(view.value, "tolerance_kg");
}
typedef struct { yyjson_val *value; } BcWholeLife_ConstructionActivity;
static inline BcStatus bc_whole_life_ConstructionActivity_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ConstructionActivity *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ConstructionActivity", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_id(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_evidence_refs(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_review_state(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_data_nature(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "data_nature");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_physical_scope_id(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_activity_kind(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "activity_kind");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_resource_path(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "resource_path");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_flow_refs(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "flow_refs");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_reporting_module(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "reporting_module");
}
static inline yyjson_val *bc_whole_life_ConstructionActivity_get_estimation_method(BcWholeLife_ConstructionActivity view) {
  return yyjson_obj_get(view.value, "estimation_method");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionPolicy;
static inline BcStatus bc_whole_life_ExtensionPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_id(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_version(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_base_methodology_profile_ref(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "base_methodology_profile_ref");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_method(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "method");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_unit_registry_revision_id(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "unit_registry_revision_id");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_units(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "units");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_rules(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "rules");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_decimal_context(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "decimal_context");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_normative_compliance_claim(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "normative_compliance_claim");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_content_hash(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_energy_carrier_registry(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "energy_carrier_registry");
}
static inline yyjson_val *bc_whole_life_ExtensionPolicy_get_module_mappings(BcWholeLife_ExtensionPolicy view) {
  return yyjson_obj_get(view.value, "module_mappings");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionResourceType;
static inline BcStatus bc_whole_life_ExtensionResourceType_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionResourceType *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionResourceType", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_ProjectContextPayload;
static inline BcStatus bc_whole_life_ProjectContextPayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ProjectContextPayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ProjectContextPayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ProjectContextPayload_get_contexts(BcWholeLife_ProjectContextPayload view) {
  return yyjson_obj_get(view.value, "contexts");
}
static inline yyjson_val *bc_whole_life_ProjectContextPayload_get_areas(BcWholeLife_ProjectContextPayload view) {
  return yyjson_obj_get(view.value, "areas");
}
static inline yyjson_val *bc_whole_life_ProjectContextPayload_get_factors(BcWholeLife_ProjectContextPayload view) {
  return yyjson_obj_get(view.value, "factors");
}
static inline yyjson_val *bc_whole_life_ProjectContextPayload_get_conversions(BcWholeLife_ProjectContextPayload view) {
  return yyjson_obj_get(view.value, "conversions");
}
static inline yyjson_val *bc_whole_life_ProjectContextPayload_get_construction_activities(BcWholeLife_ProjectContextPayload view) {
  return yyjson_obj_get(view.value, "construction_activities");
}
typedef struct { yyjson_val *value; } BcWholeLife_OperationalModelsPayload;
static inline BcStatus bc_whole_life_OperationalModelsPayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_OperationalModelsPayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "OperationalModelsPayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_OperationalModelsPayload_get_models(BcWholeLife_OperationalModelsPayload view) {
  return yyjson_obj_get(view.value, "models");
}
static inline yyjson_val *bc_whole_life_OperationalModelsPayload_get_buildings(BcWholeLife_OperationalModelsPayload view) {
  return yyjson_obj_get(view.value, "buildings");
}
static inline yyjson_val *bc_whole_life_OperationalModelsPayload_get_zones(BcWholeLife_OperationalModelsPayload view) {
  return yyjson_obj_get(view.value, "zones");
}
static inline yyjson_val *bc_whole_life_OperationalModelsPayload_get_envelope(BcWholeLife_OperationalModelsPayload view) {
  return yyjson_obj_get(view.value, "envelope");
}
static inline yyjson_val *bc_whole_life_OperationalModelsPayload_get_use_schedules(BcWholeLife_OperationalModelsPayload view) {
  return yyjson_obj_get(view.value, "use_schedules");
}
static inline yyjson_val *bc_whole_life_OperationalModelsPayload_get_climate(BcWholeLife_OperationalModelsPayload view) {
  return yyjson_obj_get(view.value, "climate");
}
static inline yyjson_val *bc_whole_life_OperationalModelsPayload_get_reviews(BcWholeLife_OperationalModelsPayload view) {
  return yyjson_obj_get(view.value, "reviews");
}
typedef struct { yyjson_val *value; } BcWholeLife_SystemsEquipmentPayload;
static inline BcStatus bc_whole_life_SystemsEquipmentPayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_SystemsEquipmentPayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "SystemsEquipmentPayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_SystemsEquipmentPayload_get_systems(BcWholeLife_SystemsEquipmentPayload view) {
  return yyjson_obj_get(view.value, "systems");
}
static inline yyjson_val *bc_whole_life_SystemsEquipmentPayload_get_equipment(BcWholeLife_SystemsEquipmentPayload view) {
  return yyjson_obj_get(view.value, "equipment");
}
static inline yyjson_val *bc_whole_life_SystemsEquipmentPayload_get_refrigerant_inventories(BcWholeLife_SystemsEquipmentPayload view) {
  return yyjson_obj_get(view.value, "refrigerant_inventories");
}
static inline yyjson_val *bc_whole_life_SystemsEquipmentPayload_get_refrigerant_movements(BcWholeLife_SystemsEquipmentPayload view) {
  return yyjson_obj_get(view.value, "refrigerant_movements");
}
typedef struct { yyjson_val *value; } BcWholeLife_OperationalInputsPayload;
static inline BcStatus bc_whole_life_OperationalInputsPayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_OperationalInputsPayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "OperationalInputsPayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_OperationalInputsPayload_get_demands(BcWholeLife_OperationalInputsPayload view) {
  return yyjson_obj_get(view.value, "demands");
}
static inline yyjson_val *bc_whole_life_OperationalInputsPayload_get_delivered(BcWholeLife_OperationalInputsPayload view) {
  return yyjson_obj_get(view.value, "delivered");
}
static inline yyjson_val *bc_whole_life_OperationalInputsPayload_get_intensities(BcWholeLife_OperationalInputsPayload view) {
  return yyjson_obj_get(view.value, "intensities");
}
static inline yyjson_val *bc_whole_life_OperationalInputsPayload_get_demand_conversions(BcWholeLife_OperationalInputsPayload view) {
  return yyjson_obj_get(view.value, "demand_conversions");
}
static inline yyjson_val *bc_whole_life_OperationalInputsPayload_get_energy_balances(BcWholeLife_OperationalInputsPayload view) {
  return yyjson_obj_get(view.value, "energy_balances");
}
static inline yyjson_val *bc_whole_life_OperationalInputsPayload_get_water_inputs(BcWholeLife_OperationalInputsPayload view) {
  return yyjson_obj_get(view.value, "water_inputs");
}
typedef struct { yyjson_val *value; } BcWholeLife_LifecycleInputsPayload;
static inline BcStatus bc_whole_life_LifecycleInputsPayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_LifecycleInputsPayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "LifecycleInputsPayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_LifecycleInputsPayload_get_events(BcWholeLife_LifecycleInputsPayload view) {
  return yyjson_obj_get(view.value, "events");
}
static inline yyjson_val *bc_whole_life_LifecycleInputsPayload_get_declared_aggregations(BcWholeLife_LifecycleInputsPayload view) {
  return yyjson_obj_get(view.value, "declared_aggregations");
}
static inline yyjson_val *bc_whole_life_LifecycleInputsPayload_get_treatment_flows(BcWholeLife_LifecycleInputsPayload view) {
  return yyjson_obj_get(view.value, "treatment_flows");
}
typedef struct { yyjson_val *value; } BcWholeLife_TransportInputsPayload;
static inline BcStatus bc_whole_life_TransportInputsPayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_TransportInputsPayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "TransportInputsPayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_TransportInputsPayload_get_shipments(BcWholeLife_TransportInputsPayload view) {
  return yyjson_obj_get(view.value, "shipments");
}
static inline yyjson_val *bc_whole_life_TransportInputsPayload_get_legs(BcWholeLife_TransportInputsPayload view) {
  return yyjson_obj_get(view.value, "legs");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionResourcePayload;
static inline BcStatus bc_whole_life_ExtensionResourcePayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionResourcePayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionResourcePayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionResourceRevision;
static inline BcStatus bc_whole_life_ExtensionResourceRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionResourceRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionResourceRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionResourceRef;
static inline BcStatus bc_whole_life_ExtensionResourceRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionResourceRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionResourceRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionResourceRef_get_resource_type(BcWholeLife_ExtensionResourceRef view) {
  return yyjson_obj_get(view.value, "resource_type");
}
static inline yyjson_val *bc_whole_life_ExtensionResourceRef_get_revision(BcWholeLife_ExtensionResourceRef view) {
  return yyjson_obj_get(view.value, "revision");
}
typedef struct { yyjson_val *value; } BcWholeLife_BasePin;
static inline BcStatus bc_whole_life_BasePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_BasePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "BasePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_BasePin_get_scenario_revision_ref(BcWholeLife_BasePin view) {
  return yyjson_obj_get(view.value, "scenario_revision_ref");
}
static inline yyjson_val *bc_whole_life_BasePin_get_base_input_hash(BcWholeLife_BasePin view) {
  return yyjson_obj_get(view.value, "base_input_hash");
}
static inline yyjson_val *bc_whole_life_BasePin_get_base_contract_version(BcWholeLife_BasePin view) {
  return yyjson_obj_get(view.value, "base_contract_version");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionState;
static inline BcStatus bc_whole_life_ExtensionState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionState_get_base_pin(BcWholeLife_ExtensionState view) {
  return yyjson_obj_get(view.value, "base_pin");
}
static inline yyjson_val *bc_whole_life_ExtensionState_get_policy_ref(BcWholeLife_ExtensionState view) {
  return yyjson_obj_get(view.value, "policy_ref");
}
static inline yyjson_val *bc_whole_life_ExtensionState_get_resource_revision_refs(BcWholeLife_ExtensionState view) {
  return yyjson_obj_get(view.value, "resource_revision_refs");
}
static inline yyjson_val *bc_whole_life_ExtensionState_get_state_hash(BcWholeLife_ExtensionState view) {
  return yyjson_obj_get(view.value, "state_hash");
}
typedef struct { yyjson_val *value; } BcWholeLife_ResourceSlot;
static inline BcStatus bc_whole_life_ResourceSlot_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ResourceSlot *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ResourceSlot", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ResourceSlot_get_project_id(BcWholeLife_ResourceSlot view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ResourceSlot_get_resource_type(BcWholeLife_ResourceSlot view) {
  return yyjson_obj_get(view.value, "resource_type");
}
static inline yyjson_val *bc_whole_life_ResourceSlot_get_current_revision(BcWholeLife_ResourceSlot view) {
  return yyjson_obj_get(view.value, "current_revision");
}
static inline yyjson_val *bc_whole_life_ResourceSlot_get_slot_etag(BcWholeLife_ResourceSlot view) {
  return yyjson_obj_get(view.value, "slot_etag");
}
typedef struct { yyjson_val *value; } BcWholeLife_ResourceWriteRequest;
static inline BcStatus bc_whole_life_ResourceWriteRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ResourceWriteRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ResourceWriteRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ResourceWriteRequest_get_expected_slot_etag(BcWholeLife_ResourceWriteRequest view) {
  return yyjson_obj_get(view.value, "expected_slot_etag");
}
static inline yyjson_val *bc_whole_life_ResourceWriteRequest_get_expected_current_revision(BcWholeLife_ResourceWriteRequest view) {
  return yyjson_obj_get(view.value, "expected_current_revision");
}
static inline yyjson_val *bc_whole_life_ResourceWriteRequest_get_replacement(BcWholeLife_ResourceWriteRequest view) {
  return yyjson_obj_get(view.value, "replacement");
}
static inline yyjson_val *bc_whole_life_ResourceWriteRequest_get_reason(BcWholeLife_ResourceWriteRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionScenarioRevision;
static inline BcStatus bc_whole_life_ExtensionScenarioRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionScenarioRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionScenarioRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_id(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_workspace_id(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_project_id(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_scenario_id(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_version(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_parent_revision(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "parent_revision");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_immutable(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_state(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_accepted_preview_hash(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "accepted_preview_hash");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_created_at(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_created_by(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_whole_life_ExtensionScenarioRevision_get_content_hash(BcWholeLife_ExtensionScenarioRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionChangePreviewRequest;
static inline BcStatus bc_whole_life_ExtensionChangePreviewRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionChangePreviewRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionChangePreviewRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreviewRequest_get_parent_revision_ref(BcWholeLife_ExtensionChangePreviewRequest view) {
  return yyjson_obj_get(view.value, "parent_revision_ref");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreviewRequest_get_proposed_state(BcWholeLife_ExtensionChangePreviewRequest view) {
  return yyjson_obj_get(view.value, "proposed_state");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreviewRequest_get_reason(BcWholeLife_ExtensionChangePreviewRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionChangePreview;
static inline BcStatus bc_whole_life_ExtensionChangePreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionChangePreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionChangePreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_id(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_project_id(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_parent_revision_ref(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "parent_revision_ref");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_proposed_state(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "proposed_state");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_issues(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_committable(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "committable");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_expires_at(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_whole_life_ExtensionChangePreview_get_preview_hash(BcWholeLife_ExtensionChangePreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionCommitRequest;
static inline BcStatus bc_whole_life_ExtensionCommitRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionCommitRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionCommitRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionCommitRequest_get_expected_preview_hash(BcWholeLife_ExtensionCommitRequest view) {
  return yyjson_obj_get(view.value, "expected_preview_hash");
}
static inline yyjson_val *bc_whole_life_ExtensionCommitRequest_get_expected_parent_revision_ref(BcWholeLife_ExtensionCommitRequest view) {
  return yyjson_obj_get(view.value, "expected_parent_revision_ref");
}
static inline yyjson_val *bc_whole_life_ExtensionCommitRequest_get_expected_state_hash(BcWholeLife_ExtensionCommitRequest view) {
  return yyjson_obj_get(view.value, "expected_state_hash");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionInputBundle;
static inline BcStatus bc_whole_life_ExtensionInputBundle_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionInputBundle *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionInputBundle", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_id(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_workspace_id(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_project_id(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_created_at(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_contract_version(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_base_contract_version(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "base_contract_version");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_base_bundle(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "base_bundle");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_scenario_revision(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_policy(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "policy");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_resource_revisions(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_purpose(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_required_resource_types(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "required_resource_types");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_canonicalization_version(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "canonicalization_version");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_immutable(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_input_hash(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_calculation_plan(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "calculation_plan");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_base_support_records(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "base_support_records");
}
static inline yyjson_val *bc_whole_life_ExtensionInputBundle_get_base_calculation_snapshot(BcWholeLife_ExtensionInputBundle view) {
  return yyjson_obj_get(view.value, "base_calculation_snapshot");
}
typedef struct { yyjson_val *value; } BcWholeLife_FreezeRequest;
static inline BcStatus bc_whole_life_FreezeRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_FreezeRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "FreezeRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_FreezeRequest_get_expected_scenario_content_hash(BcWholeLife_FreezeRequest view) {
  return yyjson_obj_get(view.value, "expected_scenario_content_hash");
}
static inline yyjson_val *bc_whole_life_FreezeRequest_get_base_calculation_ref(BcWholeLife_FreezeRequest view) {
  return yyjson_obj_get(view.value, "base_calculation_ref");
}
static inline yyjson_val *bc_whole_life_FreezeRequest_get_purpose(BcWholeLife_FreezeRequest view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_whole_life_FreezeRequest_get_calculation_plan(BcWholeLife_FreezeRequest view) {
  return yyjson_obj_get(view.value, "calculation_plan");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionImportOptions;
static inline BcStatus bc_whole_life_ExtensionImportOptions_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionImportOptions *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionImportOptions", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionImportOptions_get_resource_type(BcWholeLife_ExtensionImportOptions view) {
  return yyjson_obj_get(view.value, "resource_type");
}
static inline yyjson_val *bc_whole_life_ExtensionImportOptions_get_format_id(BcWholeLife_ExtensionImportOptions view) {
  return yyjson_obj_get(view.value, "format_id");
}
static inline yyjson_val *bc_whole_life_ExtensionImportOptions_get_format_revision(BcWholeLife_ExtensionImportOptions view) {
  return yyjson_obj_get(view.value, "format_revision");
}
static inline yyjson_val *bc_whole_life_ExtensionImportOptions_get_expected_slot_etag(BcWholeLife_ExtensionImportOptions view) {
  return yyjson_obj_get(view.value, "expected_slot_etag");
}
static inline yyjson_val *bc_whole_life_ExtensionImportOptions_get_base_pin(BcWholeLife_ExtensionImportOptions view) {
  return yyjson_obj_get(view.value, "base_pin");
}
static inline yyjson_val *bc_whole_life_ExtensionImportOptions_get_external_processing(BcWholeLife_ExtensionImportOptions view) {
  return yyjson_obj_get(view.value, "external_processing");
}
static inline yyjson_val *bc_whole_life_ExtensionImportOptions_get_csv_dialect(BcWholeLife_ExtensionImportOptions view) {
  return yyjson_obj_get(view.value, "csv_dialect");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionImportMultipart;
static inline BcStatus bc_whole_life_ExtensionImportMultipart_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionImportMultipart *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionImportMultipart", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionImportMultipart_get_options(BcWholeLife_ExtensionImportMultipart view) {
  return yyjson_obj_get(view.value, "options");
}
static inline yyjson_val *bc_whole_life_ExtensionImportMultipart_get_file(BcWholeLife_ExtensionImportMultipart view) {
  return yyjson_obj_get(view.value, "file");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionImportPreview;
static inline BcStatus bc_whole_life_ExtensionImportPreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionImportPreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionImportPreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_id(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_project_id(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_state(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_source_artifact_ref(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "source_artifact_ref");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_options(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "options");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_candidate(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "candidate");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_issues(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_preview_hash(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_whole_life_ExtensionImportPreview_get_expires_at(BcWholeLife_ExtensionImportPreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
typedef struct { yyjson_val *value; } BcWholeLife_ImportCommitRequest;
static inline BcStatus bc_whole_life_ImportCommitRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ImportCommitRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ImportCommitRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ImportCommitRequest_get_expected_preview_hash(BcWholeLife_ImportCommitRequest view) {
  return yyjson_obj_get(view.value, "expected_preview_hash");
}
static inline yyjson_val *bc_whole_life_ImportCommitRequest_get_expected_slot_etag(BcWholeLife_ImportCommitRequest view) {
  return yyjson_obj_get(view.value, "expected_slot_etag");
}
static inline yyjson_val *bc_whole_life_ImportCommitRequest_get_accepted_candidate_hash(BcWholeLife_ImportCommitRequest view) {
  return yyjson_obj_get(view.value, "accepted_candidate_hash");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtensionJob;
static inline BcStatus bc_whole_life_ExtensionJob_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtensionJob *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtensionJob", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_Capabilities;
static inline BcStatus bc_whole_life_Capabilities_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_Capabilities *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "Capabilities", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_Capabilities_get_extension_version(BcWholeLife_Capabilities view) {
  return yyjson_obj_get(view.value, "extension_version");
}
static inline yyjson_val *bc_whole_life_Capabilities_get_base_contract_version(BcWholeLife_Capabilities view) {
  return yyjson_obj_get(view.value, "base_contract_version");
}
static inline yyjson_val *bc_whole_life_Capabilities_get_input_schema_revision(BcWholeLife_Capabilities view) {
  return yyjson_obj_get(view.value, "input_schema_revision");
}
static inline yyjson_val *bc_whole_life_Capabilities_get_resource_types(BcWholeLife_Capabilities view) {
  return yyjson_obj_get(view.value, "resource_types");
}
static inline yyjson_val *bc_whole_life_Capabilities_get_formats(BcWholeLife_Capabilities view) {
  return yyjson_obj_get(view.value, "formats");
}
static inline yyjson_val *bc_whole_life_Capabilities_get_calculation_engine_capability(BcWholeLife_Capabilities view) {
  return yyjson_obj_get(view.value, "calculation_engine_capability");
}
static inline yyjson_val *bc_whole_life_Capabilities_get_normative_compliance_claim(BcWholeLife_Capabilities view) {
  return yyjson_obj_get(view.value, "normative_compliance_claim");
}
typedef struct { yyjson_val *value; } BcWholeLife_ConnectedContext;
static inline BcStatus bc_whole_life_ConnectedContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ConnectedContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ConnectedContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ConnectedContext_get_base_snapshot_ref(BcWholeLife_ConnectedContext view) {
  return yyjson_obj_get(view.value, "base_snapshot_ref");
}
static inline yyjson_val *bc_whole_life_ConnectedContext_get_resource_slot_before(BcWholeLife_ConnectedContext view) {
  return yyjson_obj_get(view.value, "resource_slot_before");
}
static inline yyjson_val *bc_whole_life_ConnectedContext_get_write_request(BcWholeLife_ConnectedContext view) {
  return yyjson_obj_get(view.value, "write_request");
}
static inline yyjson_val *bc_whole_life_ConnectedContext_get_written_resource(BcWholeLife_ConnectedContext view) {
  return yyjson_obj_get(view.value, "written_resource");
}
static inline yyjson_val *bc_whole_life_ConnectedContext_get_preview(BcWholeLife_ConnectedContext view) {
  return yyjson_obj_get(view.value, "preview");
}
static inline yyjson_val *bc_whole_life_ConnectedContext_get_commit_request(BcWholeLife_ConnectedContext view) {
  return yyjson_obj_get(view.value, "commit_request");
}
static inline yyjson_val *bc_whole_life_ConnectedContext_get_input_bundle(BcWholeLife_ConnectedContext view) {
  return yyjson_obj_get(view.value, "input_bundle");
}
typedef struct { yyjson_val *value; } BcWholeLife_MappingRulesPayload;
static inline BcStatus bc_whole_life_MappingRulesPayload_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_MappingRulesPayload *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "MappingRulesPayload", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_MappingRulesPayload_get_rules(BcWholeLife_MappingRulesPayload view) {
  return yyjson_obj_get(view.value, "rules");
}
typedef struct { yyjson_val *value; } BcWholeLife_CalculationPlan;
static inline BcStatus bc_whole_life_CalculationPlan_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_CalculationPlan *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "CalculationPlan", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_active_routes(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "active_routes");
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_base_line_keys(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "base_line_keys");
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_process_owners(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "process_owners");
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_required_coverage(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "required_coverage");
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_report_sets(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "report_sets");
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_allow_partial(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "allow_partial");
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_allow_conditional(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "allow_conditional");
}
static inline yyjson_val *bc_whole_life_CalculationPlan_get_energy_source_allocations(BcWholeLife_CalculationPlan view) {
  return yyjson_obj_get(view.value, "energy_source_allocations");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedCalculationRequest;
static inline BcStatus bc_whole_life_ExtendedCalculationRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedCalculationRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedCalculationRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationRequest_get_input_bundle_ref(BcWholeLife_ExtendedCalculationRequest view) {
  return yyjson_obj_get(view.value, "input_bundle_ref");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationRequest_get_expected_scenario_revision(BcWholeLife_ExtendedCalculationRequest view) {
  return yyjson_obj_get(view.value, "expected_scenario_revision");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationRequest_get_engine_capability(BcWholeLife_ExtendedCalculationRequest view) {
  return yyjson_obj_get(view.value, "engine_capability");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationRequest_get_report_set_ids(BcWholeLife_ExtendedCalculationRequest view) {
  return yyjson_obj_get(view.value, "report_set_ids");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedLedgerLine;
static inline BcStatus bc_whole_life_ExtendedLedgerLine_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedLedgerLine *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedLedgerLine", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_id(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_stable_line_key(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "stable_line_key");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_origin(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "origin");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_physical_flow_key(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "physical_flow_key");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_event_key(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "event_key");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_event_time_years(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "event_time_years");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_coverage_key(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "coverage_key");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_report_set_id(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_reporting_module(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "reporting_module");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_factor(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "factor");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_activity_value(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "activity_value");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_activity_unit_id(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "activity_unit_id");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_multiplier(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "multiplier");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_method_revision_id(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "method_revision_id");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_indicator_id(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "indicator_id");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_result_kgco2e(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "result_kgco2e");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_derivation_rule_id(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "derivation_rule_id");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_dependency_refs(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "dependency_refs");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_evidence_refs(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_source_base_line_key(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "source_base_line_key");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_source_allocation_ref(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "source_allocation_ref");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_activity_interval(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "activity_interval");
}
static inline yyjson_val *bc_whole_life_ExtendedLedgerLine_get_module_mapping_ref(BcWholeLife_ExtendedLedgerLine view) {
  return yyjson_obj_get(view.value, "module_mapping_ref");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedCoverage;
static inline BcStatus bc_whole_life_ExtendedCoverage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedCoverage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedCoverage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedCoverage_get_profile_completeness(BcWholeLife_ExtendedCoverage view) {
  return yyjson_obj_get(view.value, "profile_completeness");
}
static inline yyjson_val *bc_whole_life_ExtendedCoverage_get_result_scope_label(BcWholeLife_ExtendedCoverage view) {
  return yyjson_obj_get(view.value, "result_scope_label");
}
static inline yyjson_val *bc_whole_life_ExtendedCoverage_get_cells(BcWholeLife_ExtendedCoverage view) {
  return yyjson_obj_get(view.value, "cells");
}
static inline yyjson_val *bc_whole_life_ExtendedCoverage_get_limitations(BcWholeLife_ExtendedCoverage view) {
  return yyjson_obj_get(view.value, "limitations");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedTotals;
static inline BcStatus bc_whole_life_ExtendedTotals_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedTotals *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedTotals", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedTotals_get_report_set_id(BcWholeLife_ExtendedTotals view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_whole_life_ExtendedTotals_get_known_total_kgco2e(BcWholeLife_ExtendedTotals view) {
  return yyjson_obj_get(view.value, "known_total_kgco2e");
}
static inline yyjson_val *bc_whole_life_ExtendedTotals_get_complete_for_profile(BcWholeLife_ExtendedTotals view) {
  return yyjson_obj_get(view.value, "complete_for_profile");
}
static inline yyjson_val *bc_whole_life_ExtendedTotals_get_normalization(BcWholeLife_ExtendedTotals view) {
  return yyjson_obj_get(view.value, "normalization");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedCalculationSnapshot;
static inline BcStatus bc_whole_life_ExtendedCalculationSnapshot_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedCalculationSnapshot *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedCalculationSnapshot", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_id(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_workspace_id(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_project_id(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_created_at(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_created_by(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_engine_version(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "engine_version");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_engine_capability(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "engine_capability");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_input_bundle(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "input_bundle");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_base_result_ref(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "base_result_ref");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_lines(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "lines");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_coverage(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "coverage");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_report_totals(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "report_totals");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_state(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_immutable(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_result_hash(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_publication_guard(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "publication_guard");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_assessment_revision_ref(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "assessment_revision_ref");
}
static inline yyjson_val *bc_whole_life_ExtendedCalculationSnapshot_get_published_at(BcWholeLife_ExtendedCalculationSnapshot view) {
  return yyjson_obj_get(view.value, "published_at");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedLinePage;
static inline BcStatus bc_whole_life_ExtendedLinePage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedLinePage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedLinePage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedLinePage_get_items(BcWholeLife_ExtendedLinePage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_whole_life_ExtendedLinePage_get_next_cursor(BcWholeLife_ExtendedLinePage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_whole_life_ExtendedLinePage_get_snapshot_id(BcWholeLife_ExtendedLinePage view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_whole_life_ExtendedLinePage_get_result_hash(BcWholeLife_ExtendedLinePage view) {
  return yyjson_obj_get(view.value, "result_hash");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedComparisonRequest;
static inline BcStatus bc_whole_life_ExtendedComparisonRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedComparisonRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedComparisonRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedComparisonRequest_get_baseline(BcWholeLife_ExtendedComparisonRequest view) {
  return yyjson_obj_get(view.value, "baseline");
}
static inline yyjson_val *bc_whole_life_ExtendedComparisonRequest_get_alternative(BcWholeLife_ExtendedComparisonRequest view) {
  return yyjson_obj_get(view.value, "alternative");
}
static inline yyjson_val *bc_whole_life_ExtendedComparisonRequest_get_delta_mode(BcWholeLife_ExtendedComparisonRequest view) {
  return yyjson_obj_get(view.value, "delta_mode");
}
static inline yyjson_val *bc_whole_life_ExtendedComparisonRequest_get_report_set_id(BcWholeLife_ExtendedComparisonRequest view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_whole_life_ExtendedComparisonRequest_get_change_attribution(BcWholeLife_ExtendedComparisonRequest view) {
  return yyjson_obj_get(view.value, "change_attribution");
}
static inline yyjson_val *bc_whole_life_ExtendedComparisonRequest_get_reason(BcWholeLife_ExtendedComparisonRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedComparison;
static inline BcStatus bc_whole_life_ExtendedComparison_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedComparison *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedComparison", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_id(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_request(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "request");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_status(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_aligned_coverage_keys(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "aligned_coverage_keys");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_omitted_baseline_keys(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "omitted_baseline_keys");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_omitted_alternative_keys(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "omitted_alternative_keys");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_baseline_known_kgco2e(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "baseline_known_kgco2e");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_alternative_known_kgco2e(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "alternative_known_kgco2e");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_delta_kgco2e(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "delta_kgco2e");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_percent_saving(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "percent_saving");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_limitations(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "limitations");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_content_hash(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_percent_policy(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "percent_policy");
}
static inline yyjson_val *bc_whole_life_ExtendedComparison_get_percent_unavailable_reason(BcWholeLife_ExtendedComparison view) {
  return yyjson_obj_get(view.value, "percent_unavailable_reason");
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedAssessmentView;
static inline BcStatus bc_whole_life_ExtendedAssessmentView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedAssessmentView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedAssessmentView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedAssessmentTransitionRequest;
static inline BcStatus bc_whole_life_ExtendedAssessmentTransitionRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedAssessmentTransitionRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedAssessmentTransitionRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedReportRequest;
static inline BcStatus bc_whole_life_ExtendedReportRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedReportRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedReportRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedPublishedReport;
static inline BcStatus bc_whole_life_ExtendedPublishedReport_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedPublishedReport *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedPublishedReport", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_ExtendedReportTransitionRequest;
static inline BcStatus bc_whole_life_ExtendedReportTransitionRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ExtendedReportTransitionRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ExtendedReportTransitionRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_HistoryItem;
static inline BcStatus bc_whole_life_HistoryItem_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_HistoryItem *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "HistoryItem", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_namespace(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_kind(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_id(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_project_id(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_created_at(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_state(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_content_hash(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_related_scenario_revision_ref(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "related_scenario_revision_ref");
}
static inline yyjson_val *bc_whole_life_HistoryItem_get_result_ref(BcWholeLife_HistoryItem view) {
  return yyjson_obj_get(view.value, "result_ref");
}
typedef struct { yyjson_val *value; } BcWholeLife_HistoryPage;
static inline BcStatus bc_whole_life_HistoryPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_HistoryPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "HistoryPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_HistoryPage_get_items(BcWholeLife_HistoryPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_whole_life_HistoryPage_get_next_cursor(BcWholeLife_HistoryPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_whole_life_HistoryPage_get_history_snapshot_token(BcWholeLife_HistoryPage view) {
  return yyjson_obj_get(view.value, "history_snapshot_token");
}
typedef struct { yyjson_val *value; } BcWholeLife_CalculationPublicationContext;
static inline BcStatus bc_whole_life_CalculationPublicationContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_CalculationPublicationContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "CalculationPublicationContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_CalculationPublicationContext_get_snapshot(BcWholeLife_CalculationPublicationContext view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_whole_life_CalculationPublicationContext_get_job(BcWholeLife_CalculationPublicationContext view) {
  return yyjson_obj_get(view.value, "job");
}
static inline yyjson_val *bc_whole_life_CalculationPublicationContext_get_current_scenario_revision_ref(BcWholeLife_CalculationPublicationContext view) {
  return yyjson_obj_get(view.value, "current_scenario_revision_ref");
}
static inline yyjson_val *bc_whole_life_CalculationPublicationContext_get_active_worker_fencing_token(BcWholeLife_CalculationPublicationContext view) {
  return yyjson_obj_get(view.value, "active_worker_fencing_token");
}
static inline yyjson_val *bc_whole_life_CalculationPublicationContext_get_assessment_view(BcWholeLife_CalculationPublicationContext view) {
  return yyjson_obj_get(view.value, "assessment_view");
}
typedef struct { yyjson_val *value; } BcWholeLife_ComparisonContext;
static inline BcStatus bc_whole_life_ComparisonContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ComparisonContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ComparisonContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ComparisonContext_get_baseline(BcWholeLife_ComparisonContext view) {
  return yyjson_obj_get(view.value, "baseline");
}
static inline yyjson_val *bc_whole_life_ComparisonContext_get_alternative(BcWholeLife_ComparisonContext view) {
  return yyjson_obj_get(view.value, "alternative");
}
static inline yyjson_val *bc_whole_life_ComparisonContext_get_comparison(BcWholeLife_ComparisonContext view) {
  return yyjson_obj_get(view.value, "comparison");
}
typedef struct { yyjson_val *value; } BcWholeLife_ReportWorkflowContext;
static inline BcStatus bc_whole_life_ReportWorkflowContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ReportWorkflowContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ReportWorkflowContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ReportWorkflowContext_get_snapshot(BcWholeLife_ReportWorkflowContext view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_whole_life_ReportWorkflowContext_get_assessment_before(BcWholeLife_ReportWorkflowContext view) {
  return yyjson_obj_get(view.value, "assessment_before");
}
static inline yyjson_val *bc_whole_life_ReportWorkflowContext_get_assessment_after(BcWholeLife_ReportWorkflowContext view) {
  return yyjson_obj_get(view.value, "assessment_after");
}
static inline yyjson_val *bc_whole_life_ReportWorkflowContext_get_transition_request(BcWholeLife_ReportWorkflowContext view) {
  return yyjson_obj_get(view.value, "transition_request");
}
static inline yyjson_val *bc_whole_life_ReportWorkflowContext_get_report(BcWholeLife_ReportWorkflowContext view) {
  return yyjson_obj_get(view.value, "report");
}
typedef struct { yyjson_val *value; } BcWholeLife_InputReviewDecision;
static inline BcStatus bc_whole_life_InputReviewDecision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_InputReviewDecision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "InputReviewDecision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_id(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_reviewed_subject(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "reviewed_subject");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_interpreted_value_hash(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "interpreted_value_hash");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_dependency_hashes(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "dependency_hashes");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_decision(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_actor(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "actor");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_reason(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_evidence_refs(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_review_state(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_InputReviewDecision_get_data_nature(BcWholeLife_InputReviewDecision view) {
  return yyjson_obj_get(view.value, "data_nature");
}
typedef struct { yyjson_val *value; } BcWholeLife_PolicyWriteRequest;
static inline BcStatus bc_whole_life_PolicyWriteRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_PolicyWriteRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "PolicyWriteRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_version(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_base_methodology_profile_ref(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "base_methodology_profile_ref");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_method(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "method");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_unit_registry_revision_id(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "unit_registry_revision_id");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_units(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "units");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_rules(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "rules");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_decimal_context(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "decimal_context");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_normative_compliance_claim(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "normative_compliance_claim");
}
static inline yyjson_val *bc_whole_life_PolicyWriteRequest_get_energy_carrier_registry(BcWholeLife_PolicyWriteRequest view) {
  return yyjson_obj_get(view.value, "energy_carrier_registry");
}
typedef struct { yyjson_val *value; } BcWholeLife_PolicyPage;
static inline BcStatus bc_whole_life_PolicyPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_PolicyPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "PolicyPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_PolicyPage_get_items(BcWholeLife_PolicyPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_whole_life_PolicyPage_get_next_cursor(BcWholeLife_PolicyPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcWholeLife_BaseSupportRecord;
static inline BcStatus bc_whole_life_BaseSupportRecord_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_BaseSupportRecord *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "BaseSupportRecord", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_MappingPreviewView;
static inline BcStatus bc_whole_life_MappingPreviewView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_MappingPreviewView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "MappingPreviewView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyBasis;
static inline BcStatus bc_whole_life_EnergyBasis_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyBasis *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyBasis", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyCarrier;
static inline BcStatus bc_whole_life_EnergyCarrier_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyCarrier *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyCarrier", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergyCarrier_get_carrier_id(BcWholeLife_EnergyCarrier view) {
  return yyjson_obj_get(view.value, "carrier_id");
}
static inline yyjson_val *bc_whole_life_EnergyCarrier_get_label(BcWholeLife_EnergyCarrier view) {
  return yyjson_obj_get(view.value, "label");
}
static inline yyjson_val *bc_whole_life_EnergyCarrier_get_kind(BcWholeLife_EnergyCarrier view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_whole_life_EnergyCarrier_get_permitted_energy_bases(BcWholeLife_EnergyCarrier view) {
  return yyjson_obj_get(view.value, "permitted_energy_bases");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyCarrierRegistry;
static inline BcStatus bc_whole_life_EnergyCarrierRegistry_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyCarrierRegistry *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyCarrierRegistry", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergyCarrierRegistry_get_id(BcWholeLife_EnergyCarrierRegistry view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EnergyCarrierRegistry_get_version(BcWholeLife_EnergyCarrierRegistry view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_whole_life_EnergyCarrierRegistry_get_carriers(BcWholeLife_EnergyCarrierRegistry view) {
  return yyjson_obj_get(view.value, "carriers");
}
typedef struct { yyjson_val *value; } BcWholeLife_ScenarioHead;
static inline BcStatus bc_whole_life_ScenarioHead_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ScenarioHead *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ScenarioHead", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_namespace(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_workspace_id(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_project_id(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_scenario_id(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_current_revision(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "current_revision");
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_current_version(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "current_version");
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_updated_at(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "updated_at");
}
static inline yyjson_val *bc_whole_life_ScenarioHead_get_archived(BcWholeLife_ScenarioHead view) {
  return yyjson_obj_get(view.value, "archived");
}
typedef struct { yyjson_val *value; } BcWholeLife_ScenarioPage;
static inline BcStatus bc_whole_life_ScenarioPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ScenarioPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ScenarioPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ScenarioPage_get_project_id(BcWholeLife_ScenarioPage view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_ScenarioPage_get_items(BcWholeLife_ScenarioPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_whole_life_ScenarioPage_get_next_cursor(BcWholeLife_ScenarioPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_whole_life_ScenarioPage_get_scenario_snapshot_token(BcWholeLife_ScenarioPage view) {
  return yyjson_obj_get(view.value, "scenario_snapshot_token");
}
typedef struct { yyjson_val *value; } BcWholeLife_ScenarioDiscoveryContext;
static inline BcStatus bc_whole_life_ScenarioDiscoveryContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ScenarioDiscoveryContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ScenarioDiscoveryContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ScenarioDiscoveryContext_get_committed_revision(BcWholeLife_ScenarioDiscoveryContext view) {
  return yyjson_obj_get(view.value, "committed_revision");
}
static inline yyjson_val *bc_whole_life_ScenarioDiscoveryContext_get_reopened_project_id(BcWholeLife_ScenarioDiscoveryContext view) {
  return yyjson_obj_get(view.value, "reopened_project_id");
}
static inline yyjson_val *bc_whole_life_ScenarioDiscoveryContext_get_page(BcWholeLife_ScenarioDiscoveryContext view) {
  return yyjson_obj_get(view.value, "page");
}
static inline yyjson_val *bc_whole_life_ScenarioDiscoveryContext_get_fetched_head(BcWholeLife_ScenarioDiscoveryContext view) {
  return yyjson_obj_get(view.value, "fetched_head");
}
static inline yyjson_val *bc_whole_life_ScenarioDiscoveryContext_get_fetched_revision(BcWholeLife_ScenarioDiscoveryContext view) {
  return yyjson_obj_get(view.value, "fetched_revision");
}
static inline yyjson_val *bc_whole_life_ScenarioDiscoveryContext_get_frozen_bundle(BcWholeLife_ScenarioDiscoveryContext view) {
  return yyjson_obj_get(view.value, "frozen_bundle");
}
static inline yyjson_val *bc_whole_life_ScenarioDiscoveryContext_get_resumed_calculation_request(BcWholeLife_ScenarioDiscoveryContext view) {
  return yyjson_obj_get(view.value, "resumed_calculation_request");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyAllocationBranch;
static inline BcStatus bc_whole_life_EnergyAllocationBranch_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyAllocationBranch *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyAllocationBranch", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergyAllocationBranch_get_id(BcWholeLife_EnergyAllocationBranch view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EnergyAllocationBranch_get_coverage_key(BcWholeLife_EnergyAllocationBranch view) {
  return yyjson_obj_get(view.value, "coverage_key");
}
static inline yyjson_val *bc_whole_life_EnergyAllocationBranch_get_interval(BcWholeLife_EnergyAllocationBranch view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_whole_life_EnergyAllocationBranch_get_reporting_module(BcWholeLife_EnergyAllocationBranch view) {
  return yyjson_obj_get(view.value, "reporting_module");
}
static inline yyjson_val *bc_whole_life_EnergyAllocationBranch_get_quantity(BcWholeLife_EnergyAllocationBranch view) {
  return yyjson_obj_get(view.value, "quantity");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergySourceAllocation;
static inline BcStatus bc_whole_life_EnergySourceAllocation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergySourceAllocation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergySourceAllocation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_id(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_immutable(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_source_ref(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "source_ref");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_report_set_id(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_allocation_method(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "allocation_method");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_review_state(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_evidence_refs(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_reason(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_branches(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "branches");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_content_hash(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_whole_life_EnergySourceAllocation_get_review_ref(BcWholeLife_EnergySourceAllocation view) {
  return yyjson_obj_get(view.value, "review_ref");
}
typedef struct { yyjson_val *value; } BcWholeLife_EnergyAllocationRef;
static inline BcStatus bc_whole_life_EnergyAllocationRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_EnergyAllocationRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "EnergyAllocationRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_EnergyAllocationRef_get_allocation_revision(BcWholeLife_EnergyAllocationRef view) {
  return yyjson_obj_get(view.value, "allocation_revision");
}
static inline yyjson_val *bc_whole_life_EnergyAllocationRef_get_branch_id(BcWholeLife_EnergyAllocationRef view) {
  return yyjson_obj_get(view.value, "branch_id");
}
typedef struct { yyjson_val *value; } BcWholeLife_ModuleMapping;
static inline BcStatus bc_whole_life_ModuleMapping_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLife_ModuleMapping *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life", "ModuleMapping", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_id(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_immutable(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_rule_id(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "rule_id");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_origin(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "origin");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_factor(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "factor");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_event_ref(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "event_ref");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_source_module(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "source_module");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_target_module(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "target_module");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_review_state(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "review_state");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_evidence_refs(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_reason(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_content_hash(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_whole_life_ModuleMapping_get_review_ref(BcWholeLife_ModuleMapping view) {
  return yyjson_obj_get(view.value, "review_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_Root;
static inline BcStatus bc_quantity_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcQuantity_Capabilities;
static inline BcStatus bc_quantity_Capabilities_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_Capabilities *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "Capabilities", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_Capabilities_get_feature(BcQuantity_Capabilities view) {
  return yyjson_obj_get(view.value, "feature");
}
static inline yyjson_val *bc_quantity_Capabilities_get_contract_version(BcQuantity_Capabilities view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_quantity_Capabilities_get_state(BcQuantity_Capabilities view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_quantity_Capabilities_get_format_id(BcQuantity_Capabilities view) {
  return yyjson_obj_get(view.value, "format_id");
}
static inline yyjson_val *bc_quantity_Capabilities_get_format_revision(BcQuantity_Capabilities view) {
  return yyjson_obj_get(view.value, "format_revision");
}
static inline yyjson_val *bc_quantity_Capabilities_get_max_upload_bytes(BcQuantity_Capabilities view) {
  return yyjson_obj_get(view.value, "max_upload_bytes");
}
static inline yyjson_val *bc_quantity_Capabilities_get_max_rows(BcQuantity_Capabilities view) {
  return yyjson_obj_get(view.value, "max_rows");
}
typedef struct { yyjson_val *value; } BcQuantity_InventoryCreate;
static inline BcStatus bc_quantity_InventoryCreate_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_InventoryCreate *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "InventoryCreate", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_InventoryCreate_get_display_name(BcQuantity_InventoryCreate view) {
  return yyjson_obj_get(view.value, "display_name");
}
static inline yyjson_val *bc_quantity_InventoryCreate_get_physical_scope_description(BcQuantity_InventoryCreate view) {
  return yyjson_obj_get(view.value, "physical_scope_description");
}
static inline yyjson_val *bc_quantity_InventoryCreate_get_acknowledged_scope_disjoint(BcQuantity_InventoryCreate view) {
  return yyjson_obj_get(view.value, "acknowledged_scope_disjoint");
}
static inline yyjson_val *bc_quantity_InventoryCreate_get_reason(BcQuantity_InventoryCreate view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcQuantity_InventorySlot;
static inline BcStatus bc_quantity_InventorySlot_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_InventorySlot *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "InventorySlot", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_InventorySlot_get_source_inventory_id(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "source_inventory_id");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_dataset_id(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "dataset_id");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_workspace_id(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_project_id(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_display_name(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "display_name");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_physical_scope_description(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "physical_scope_description");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_current_inventory_revision_ref(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "current_inventory_revision_ref");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_current_dataset_revision_ref(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "current_dataset_revision_ref");
}
static inline yyjson_val *bc_quantity_InventorySlot_get_slot_etag(BcQuantity_InventorySlot view) {
  return yyjson_obj_get(view.value, "slot_etag");
}
typedef struct { yyjson_val *value; } BcQuantity_InventoryPage;
static inline BcStatus bc_quantity_InventoryPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_InventoryPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "InventoryPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_InventoryPage_get_items(BcQuantity_InventoryPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_quantity_InventoryPage_get_next_cursor(BcQuantity_InventoryPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_quantity_InventoryPage_get_list_snapshot_token(BcQuantity_InventoryPage view) {
  return yyjson_obj_get(view.value, "list_snapshot_token");
}
typedef struct { yyjson_val *value; } BcQuantity_ProjectIndex;
static inline BcStatus bc_quantity_ProjectIndex_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ProjectIndex *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ProjectIndex", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_ProjectIndex_get_workspace_id(BcQuantity_ProjectIndex view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_ProjectIndex_get_project_id(BcQuantity_ProjectIndex view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_ProjectIndex_get_project_revision_ref(BcQuantity_ProjectIndex view) {
  return yyjson_obj_get(view.value, "project_revision_ref");
}
static inline yyjson_val *bc_quantity_ProjectIndex_get_active_dataset_revision_refs(BcQuantity_ProjectIndex view) {
  return yyjson_obj_get(view.value, "active_dataset_revision_refs");
}
typedef struct { yyjson_val *value; } BcQuantity_PrepareOptions;
static inline BcStatus bc_quantity_PrepareOptions_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_PrepareOptions *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "PrepareOptions", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_source_inventory_id(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "source_inventory_id");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_import_mode(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "import_mode");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_previous_inventory_revision_ref(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "previous_inventory_revision_ref");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_previous_dataset_revision_ref(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "previous_dataset_revision_ref");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_expected_inventory_slot_etag(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "expected_inventory_slot_etag");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_expected_project_revision_ref(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "expected_project_revision_ref");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_source_hash(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "source_hash");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_application_requirements_revision_ref(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "application_requirements_revision_ref");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_format_id(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "format_id");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_format_revision(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "format_revision");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_external_processing(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "external_processing");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_acknowledged_scope_disjoint(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "acknowledged_scope_disjoint");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_reason(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_quantity_PrepareOptions_get_support_context_ref(BcQuantity_PrepareOptions view) {
  return yyjson_obj_get(view.value, "support_context_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_PrepareMultipart;
static inline BcStatus bc_quantity_PrepareMultipart_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_PrepareMultipart *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "PrepareMultipart", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_PrepareMultipart_get_file(BcQuantity_PrepareMultipart view) {
  return yyjson_obj_get(view.value, "file");
}
static inline yyjson_val *bc_quantity_PrepareMultipart_get_options(BcQuantity_PrepareMultipart view) {
  return yyjson_obj_get(view.value, "options");
}
typedef struct { yyjson_val *value; } BcQuantity_NormalizedRow;
static inline BcStatus bc_quantity_NormalizedRow_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_NormalizedRow *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "NormalizedRow", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcQuantity_IdentityBinding;
static inline BcStatus bc_quantity_IdentityBinding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_IdentityBinding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "IdentityBinding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_IdentityBinding_get_source_item_id(BcQuantity_IdentityBinding view) {
  return yyjson_obj_get(view.value, "source_item_id");
}
static inline yyjson_val *bc_quantity_IdentityBinding_get_physical_item_id(BcQuantity_IdentityBinding view) {
  return yyjson_obj_get(view.value, "physical_item_id");
}
typedef struct { yyjson_val *value; } BcQuantity_InventoryEntry;
static inline BcStatus bc_quantity_InventoryEntry_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_InventoryEntry *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "InventoryEntry", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_InventoryEntry_get_source_item_id(BcQuantity_InventoryEntry view) {
  return yyjson_obj_get(view.value, "source_item_id");
}
static inline yyjson_val *bc_quantity_InventoryEntry_get_physical_item_id(BcQuantity_InventoryEntry view) {
  return yyjson_obj_get(view.value, "physical_item_id");
}
static inline yyjson_val *bc_quantity_InventoryEntry_get_row_hash(BcQuantity_InventoryEntry view) {
  return yyjson_obj_get(view.value, "row_hash");
}
static inline yyjson_val *bc_quantity_InventoryEntry_get_source_row(BcQuantity_InventoryEntry view) {
  return yyjson_obj_get(view.value, "source_row");
}
static inline yyjson_val *bc_quantity_InventoryEntry_get_material_use_revision_ref(BcQuantity_InventoryEntry view) {
  return yyjson_obj_get(view.value, "material_use_revision_ref");
}
static inline yyjson_val *bc_quantity_InventoryEntry_get_quantity_observation_ref(BcQuantity_InventoryEntry view) {
  return yyjson_obj_get(view.value, "quantity_observation_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_InventoryRevision;
static inline BcStatus bc_quantity_InventoryRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_InventoryRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "InventoryRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_id(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_workspace_id(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_project_id(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_source_inventory_id(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "source_inventory_id");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_dataset_id(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "dataset_id");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_version(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_immutable(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_previous_inventory_revision_ref(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "previous_inventory_revision_ref");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_previous_dataset_revision_ref(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "previous_dataset_revision_ref");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_import_mode(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "import_mode");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_dataset_revision_ref(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "dataset_revision_ref");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_identity_registry(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "identity_registry");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_entries(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "entries");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_created_at(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_created_by(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_content_hash(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_quantity_InventoryRevision_get_support_context_ref(BcQuantity_InventoryRevision view) {
  return yyjson_obj_get(view.value, "support_context_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_InventoryRevisionPage;
static inline BcStatus bc_quantity_InventoryRevisionPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_InventoryRevisionPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "InventoryRevisionPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_InventoryRevisionPage_get_items(BcQuantity_InventoryRevisionPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_quantity_InventoryRevisionPage_get_next_cursor(BcQuantity_InventoryRevisionPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_quantity_InventoryRevisionPage_get_list_snapshot_token(BcQuantity_InventoryRevisionPage view) {
  return yyjson_obj_get(view.value, "list_snapshot_token");
}
typedef struct { yyjson_val *value; } BcQuantity_DependencyDiagnostic;
static inline BcStatus bc_quantity_DependencyDiagnostic_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_DependencyDiagnostic *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "DependencyDiagnostic", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_DependencyDiagnostic_get_source_item_id(BcQuantity_DependencyDiagnostic view) {
  return yyjson_obj_get(view.value, "source_item_id");
}
static inline yyjson_val *bc_quantity_DependencyDiagnostic_get_dependent_namespace(BcQuantity_DependencyDiagnostic view) {
  return yyjson_obj_get(view.value, "dependent_namespace");
}
static inline yyjson_val *bc_quantity_DependencyDiagnostic_get_dependent_revision_ref(BcQuantity_DependencyDiagnostic view) {
  return yyjson_obj_get(view.value, "dependent_revision_ref");
}
static inline yyjson_val *bc_quantity_DependencyDiagnostic_get_kind(BcQuantity_DependencyDiagnostic view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_quantity_DependencyDiagnostic_get_resolution(BcQuantity_DependencyDiagnostic view) {
  return yyjson_obj_get(view.value, "resolution");
}
static inline yyjson_val *bc_quantity_DependencyDiagnostic_get_detail(BcQuantity_DependencyDiagnostic view) {
  return yyjson_obj_get(view.value, "detail");
}
typedef struct { yyjson_val *value; } BcQuantity_CorePublication;
static inline BcStatus bc_quantity_CorePublication_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_CorePublication *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "CorePublication", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_CorePublication_get_dataset_manifest(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "dataset_manifest");
}
static inline yyjson_val *bc_quantity_CorePublication_get_material_uses(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "material_uses");
}
static inline yyjson_val *bc_quantity_CorePublication_get_quantities(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "quantities");
}
static inline yyjson_val *bc_quantity_CorePublication_get_evidence(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_quantity_CorePublication_get_model_revisions(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "model_revisions");
}
static inline yyjson_val *bc_quantity_CorePublication_get_support_context_ref(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "support_context_ref");
}
static inline yyjson_val *bc_quantity_CorePublication_get_source_artifacts(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_quantity_CorePublication_get_uploaded_source_artifact_ref(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "uploaded_source_artifact_ref");
}
static inline yyjson_val *bc_quantity_CorePublication_get_row_bindings(BcQuantity_CorePublication view) {
  return yyjson_obj_get(view.value, "row_bindings");
}
typedef struct { yyjson_val *value; } BcQuantity_ImportPreview;
static inline BcStatus bc_quantity_ImportPreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ImportPreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ImportPreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_ImportPreview_get_id(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_workspace_id(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_project_id(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_import_id(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "import_id");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_immutable(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_options(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "options");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_options_hash(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "options_hash");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_candidate_inventory(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "candidate_inventory");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_candidate_publication_hash(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "candidate_publication_hash");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_removed_source_item_ids(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "removed_source_item_ids");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_dependency_diagnostics(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "dependency_diagnostics");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_issues(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_committable(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "committable");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_expires_at(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_quantity_ImportPreview_get_preview_hash(BcQuantity_ImportPreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
typedef struct { yyjson_val *value; } BcQuantity_CommitCommand;
static inline BcStatus bc_quantity_CommitCommand_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_CommitCommand *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "CommitCommand", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_CommitCommand_get_expected_preview_hash(BcQuantity_CommitCommand view) {
  return yyjson_obj_get(view.value, "expected_preview_hash");
}
static inline yyjson_val *bc_quantity_CommitCommand_get_accepted_options_hash(BcQuantity_CommitCommand view) {
  return yyjson_obj_get(view.value, "accepted_options_hash");
}
static inline yyjson_val *bc_quantity_CommitCommand_get_accepted_source_hash(BcQuantity_CommitCommand view) {
  return yyjson_obj_get(view.value, "accepted_source_hash");
}
static inline yyjson_val *bc_quantity_CommitCommand_get_expected_inventory_slot_etag(BcQuantity_CommitCommand view) {
  return yyjson_obj_get(view.value, "expected_inventory_slot_etag");
}
static inline yyjson_val *bc_quantity_CommitCommand_get_expected_project_revision_ref(BcQuantity_CommitCommand view) {
  return yyjson_obj_get(view.value, "expected_project_revision_ref");
}
static inline yyjson_val *bc_quantity_CommitCommand_get_acknowledged_removed_source_item_ids(BcQuantity_CommitCommand view) {
  return yyjson_obj_get(view.value, "acknowledged_removed_source_item_ids");
}
static inline yyjson_val *bc_quantity_CommitCommand_get_reason(BcQuantity_CommitCommand view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcQuantity_ImportReceipt;
static inline BcStatus bc_quantity_ImportReceipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ImportReceipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ImportReceipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_id(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_workspace_id(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_project_id(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_import_id(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "import_id");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_source_inventory_id(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "source_inventory_id");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_immutable(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_inventory_revision_ref(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "inventory_revision_ref");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_dataset_revision_ref(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "dataset_revision_ref");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_project_revision_ref(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "project_revision_ref");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_active_dataset_revision_refs(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "active_dataset_revision_refs");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_accepted_preview_hash(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "accepted_preview_hash");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_committed_at(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "committed_at");
}
static inline yyjson_val *bc_quantity_ImportReceipt_get_content_hash(BcQuantity_ImportReceipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcQuantity_ImportResource;
static inline BcStatus bc_quantity_ImportResource_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ImportResource *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ImportResource", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_ImportResource_get_id(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_ImportResource_get_workspace_id(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_ImportResource_get_project_id(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_ImportResource_get_source_inventory_id(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "source_inventory_id");
}
static inline yyjson_val *bc_quantity_ImportResource_get_job_id(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "job_id");
}
static inline yyjson_val *bc_quantity_ImportResource_get_request_hash(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "request_hash");
}
static inline yyjson_val *bc_quantity_ImportResource_get_state(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_quantity_ImportResource_get_preview_ref(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "preview_ref");
}
static inline yyjson_val *bc_quantity_ImportResource_get_receipt_ref(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "receipt_ref");
}
static inline yyjson_val *bc_quantity_ImportResource_get_created_at(BcQuantity_ImportResource view) {
  return yyjson_obj_get(view.value, "created_at");
}
typedef struct { yyjson_val *value; } BcQuantity_ImportPage;
static inline BcStatus bc_quantity_ImportPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ImportPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ImportPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_ImportPage_get_items(BcQuantity_ImportPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_quantity_ImportPage_get_next_cursor(BcQuantity_ImportPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_quantity_ImportPage_get_list_snapshot_token(BcQuantity_ImportPage view) {
  return yyjson_obj_get(view.value, "list_snapshot_token");
}
typedef struct { yyjson_val *value; } BcQuantity_ReplayProbe;
static inline BcStatus bc_quantity_ReplayProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ReplayProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ReplayProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_ReplayProbe_get_same_actor_workspace_operation_target(BcQuantity_ReplayProbe view) {
  return yyjson_obj_get(view.value, "same_actor_workspace_operation_target");
}
static inline yyjson_val *bc_quantity_ReplayProbe_get_same_key(BcQuantity_ReplayProbe view) {
  return yyjson_obj_get(view.value, "same_key");
}
static inline yyjson_val *bc_quantity_ReplayProbe_get_original_payload_hash(BcQuantity_ReplayProbe view) {
  return yyjson_obj_get(view.value, "original_payload_hash");
}
static inline yyjson_val *bc_quantity_ReplayProbe_get_retry_payload_hash(BcQuantity_ReplayProbe view) {
  return yyjson_obj_get(view.value, "retry_payload_hash");
}
static inline yyjson_val *bc_quantity_ReplayProbe_get_retry_commit(BcQuantity_ReplayProbe view) {
  return yyjson_obj_get(view.value, "retry_commit");
}
static inline yyjson_val *bc_quantity_ReplayProbe_get_expected_outcome(BcQuantity_ReplayProbe view) {
  return yyjson_obj_get(view.value, "expected_outcome");
}
static inline yyjson_val *bc_quantity_ReplayProbe_get_returned_receipt_ref(BcQuantity_ReplayProbe view) {
  return yyjson_obj_get(view.value, "returned_receipt_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_WorkflowContext;
static inline BcStatus bc_quantity_WorkflowContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_WorkflowContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "WorkflowContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_starting_project(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "starting_project");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_inventory_before(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "inventory_before");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_previous_inventory(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "previous_inventory");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_options(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "options");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_uploaded_rows(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "uploaded_rows");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_uploaded_source_text(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "uploaded_source_text");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_preview(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "preview");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_commit(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "commit");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_commit_time(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "commit_time");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_current_project(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "current_project");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_inventory_at_commit(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "inventory_at_commit");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_publication(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "publication");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_receipt(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "receipt");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_scenario_pins_before(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "scenario_pins_before");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_scenario_pins_after(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "scenario_pins_after");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_dependency_query_result(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "dependency_query_result");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_replay_probe(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "replay_probe");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_support_context(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "support_context");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_previous_publication(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "previous_publication");
}
static inline yyjson_val *bc_quantity_WorkflowContext_get_published_project(BcQuantity_WorkflowContext view) {
  return yyjson_obj_get(view.value, "published_project");
}
typedef struct { yyjson_val *value; } BcQuantity_DiscoveryContext;
static inline BcStatus bc_quantity_DiscoveryContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_DiscoveryContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "DiscoveryContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_workspace_id(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_project_id(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_local_ids(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "local_ids");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_inventory_page(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "inventory_page");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_inventory_revision(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "inventory_revision");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_import_page(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "import_page");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_import_resource(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "import_resource");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_preview(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "preview");
}
static inline yyjson_val *bc_quantity_DiscoveryContext_get_receipt(BcQuantity_DiscoveryContext view) {
  return yyjson_obj_get(view.value, "receipt");
}
typedef struct { yyjson_val *value; } BcQuantity_ApplicationRequirementsResource;
static inline BcStatus bc_quantity_ApplicationRequirementsResource_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ApplicationRequirementsResource *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ApplicationRequirementsResource", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcQuantity_SupportContext;
static inline BcStatus bc_quantity_SupportContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_SupportContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "SupportContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_SupportContext_get_id(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_SupportContext_get_workspace_id(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_SupportContext_get_project_id(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_SupportContext_get_immutable(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_quantity_SupportContext_get_project_revision(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_quantity_SupportContext_get_methodology_profile(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "methodology_profile");
}
static inline yyjson_val *bc_quantity_SupportContext_get_unit_registry(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "unit_registry");
}
static inline yyjson_val *bc_quantity_SupportContext_get_application_requirements_resource(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "application_requirements_resource");
}
static inline yyjson_val *bc_quantity_SupportContext_get_content_hash(BcQuantity_SupportContext view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcQuantity_SourceArtifactRecord;
static inline BcStatus bc_quantity_SourceArtifactRecord_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_SourceArtifactRecord *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "SourceArtifactRecord", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_SourceArtifactRecord_get_id(BcQuantity_SourceArtifactRecord view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_SourceArtifactRecord_get_workspace_id(BcQuantity_SourceArtifactRecord view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_SourceArtifactRecord_get_project_id(BcQuantity_SourceArtifactRecord view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_SourceArtifactRecord_get_content_hash(BcQuantity_SourceArtifactRecord view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_quantity_SourceArtifactRecord_get_media_type(BcQuantity_SourceArtifactRecord view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_quantity_SourceArtifactRecord_get_source_text(BcQuantity_SourceArtifactRecord view) {
  return yyjson_obj_get(view.value, "source_text");
}
typedef struct { yyjson_val *value; } BcQuantity_RawCsvCells;
static inline BcStatus bc_quantity_RawCsvCells_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RawCsvCells *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RawCsvCells", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_source_item_id(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "source_item_id");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_scope_category(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "scope_category");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_description(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "description");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_value_state(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "value_state");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_quantity(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_unit(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "unit");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_quantity_basis(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "quantity_basis");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_product_ref(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "product_ref");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_evidence_ref(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_density_kg_m3(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "density_kg_m3");
}
static inline yyjson_val *bc_quantity_RawCsvCells_get_thickness_m(BcQuantity_RawCsvCells view) {
  return yyjson_obj_get(view.value, "thickness_m");
}
typedef struct { yyjson_val *value; } BcQuantity_SourceRowBinding;
static inline BcStatus bc_quantity_SourceRowBinding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_SourceRowBinding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "SourceRowBinding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_source_item_id(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "source_item_id");
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_source_artifact_ref(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "source_artifact_ref");
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_logical_record_index(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "logical_record_index");
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_raw_cells(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "raw_cells");
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_normalization_rule(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "normalization_rule");
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_normalized_row_hash(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "normalized_row_hash");
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_quantity_observation_ref(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "quantity_observation_ref");
}
static inline yyjson_val *bc_quantity_SourceRowBinding_get_evidence_ref(BcQuantity_SourceRowBinding view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_InputState;
static inline BcStatus bc_quantity_InputState_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_InputState *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "InputState", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_InputState_get_base_project_revision(BcQuantity_InputState view) {
  return yyjson_obj_get(view.value, "base_project_revision");
}
static inline yyjson_val *bc_quantity_InputState_get_resource_revision_refs(BcQuantity_InputState view) {
  return yyjson_obj_get(view.value, "resource_revision_refs");
}
static inline yyjson_val *bc_quantity_InputState_get_dataset_revision_refs(BcQuantity_InputState view) {
  return yyjson_obj_get(view.value, "dataset_revision_refs");
}
typedef struct { yyjson_val *value; } BcQuantity_CoreScenarioHead;
static inline BcStatus bc_quantity_CoreScenarioHead_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_CoreScenarioHead *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "CoreScenarioHead", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_CoreScenarioHead_get_workspace_id(BcQuantity_CoreScenarioHead view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_CoreScenarioHead_get_project_id(BcQuantity_CoreScenarioHead view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_CoreScenarioHead_get_scenario_id(BcQuantity_CoreScenarioHead view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_quantity_CoreScenarioHead_get_current_revision_ref(BcQuantity_CoreScenarioHead view) {
  return yyjson_obj_get(view.value, "current_revision_ref");
}
static inline yyjson_val *bc_quantity_CoreScenarioHead_get_current_version(BcQuantity_CoreScenarioHead view) {
  return yyjson_obj_get(view.value, "current_version");
}
typedef struct { yyjson_val *value; } BcQuantity_RebasePreviewRequest;
static inline BcStatus bc_quantity_RebasePreviewRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebasePreviewRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebasePreviewRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebasePreviewRequest_get_expected_project_revision_ref(BcQuantity_RebasePreviewRequest view) {
  return yyjson_obj_get(view.value, "expected_project_revision_ref");
}
static inline yyjson_val *bc_quantity_RebasePreviewRequest_get_expected_scenario_revision_ref(BcQuantity_RebasePreviewRequest view) {
  return yyjson_obj_get(view.value, "expected_scenario_revision_ref");
}
static inline yyjson_val *bc_quantity_RebasePreviewRequest_get_target_state(BcQuantity_RebasePreviewRequest view) {
  return yyjson_obj_get(view.value, "target_state");
}
static inline yyjson_val *bc_quantity_RebasePreviewRequest_get_reason(BcQuantity_RebasePreviewRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcQuantity_DatasetPinChange;
static inline BcStatus bc_quantity_DatasetPinChange_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_DatasetPinChange *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "DatasetPinChange", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_DatasetPinChange_get_source_inventory_id(BcQuantity_DatasetPinChange view) {
  return yyjson_obj_get(view.value, "source_inventory_id");
}
static inline yyjson_val *bc_quantity_DatasetPinChange_get_dataset_id(BcQuantity_DatasetPinChange view) {
  return yyjson_obj_get(view.value, "dataset_id");
}
static inline yyjson_val *bc_quantity_DatasetPinChange_get_previous_dataset_revision_ref(BcQuantity_DatasetPinChange view) {
  return yyjson_obj_get(view.value, "previous_dataset_revision_ref");
}
static inline yyjson_val *bc_quantity_DatasetPinChange_get_target_dataset_revision_ref(BcQuantity_DatasetPinChange view) {
  return yyjson_obj_get(view.value, "target_dataset_revision_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_RebasePreview;
static inline BcStatus bc_quantity_RebasePreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebasePreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebasePreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebasePreview_get_id(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_workspace_id(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_project_id(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_immutable(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_scenario_id(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_parent_revision_ref(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "parent_revision_ref");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_expected_project_revision_ref(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "expected_project_revision_ref");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_target_state(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "target_state");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_target_state_hash(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "target_state_hash");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_dataset_changes(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "dataset_changes");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_unchanged_causal_hash(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "unchanged_causal_hash");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_issues(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_committable(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "committable");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_reason(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_created_at(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_created_by(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_expires_at(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_quantity_RebasePreview_get_preview_hash(BcQuantity_RebasePreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
typedef struct { yyjson_val *value; } BcQuantity_RebaseCommitCommand;
static inline BcStatus bc_quantity_RebaseCommitCommand_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebaseCommitCommand *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebaseCommitCommand", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebaseCommitCommand_get_expected_preview_hash(BcQuantity_RebaseCommitCommand view) {
  return yyjson_obj_get(view.value, "expected_preview_hash");
}
static inline yyjson_val *bc_quantity_RebaseCommitCommand_get_expected_project_revision_ref(BcQuantity_RebaseCommitCommand view) {
  return yyjson_obj_get(view.value, "expected_project_revision_ref");
}
static inline yyjson_val *bc_quantity_RebaseCommitCommand_get_expected_scenario_revision_ref(BcQuantity_RebaseCommitCommand view) {
  return yyjson_obj_get(view.value, "expected_scenario_revision_ref");
}
static inline yyjson_val *bc_quantity_RebaseCommitCommand_get_expected_target_state_hash(BcQuantity_RebaseCommitCommand view) {
  return yyjson_obj_get(view.value, "expected_target_state_hash");
}
static inline yyjson_val *bc_quantity_RebaseCommitCommand_get_reason(BcQuantity_RebaseCommitCommand view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcQuantity_RebaseReceipt;
static inline BcStatus bc_quantity_RebaseReceipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebaseReceipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebaseReceipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_id(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_workspace_id(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_project_id(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_immutable(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_scenario_id(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_preview_ref(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "preview_ref");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_project_revision_ref(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "project_revision_ref");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_scenario_revision(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_reason(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_committed_by(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "committed_by");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_committed_at(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "committed_at");
}
static inline yyjson_val *bc_quantity_RebaseReceipt_get_content_hash(BcQuantity_RebaseReceipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcQuantity_RebaseResource;
static inline BcStatus bc_quantity_RebaseResource_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebaseResource *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebaseResource", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebaseResource_get_id(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_workspace_id(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_project_id(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_scenario_id(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_preview_ref(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "preview_ref");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_receipt_ref(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "receipt_ref");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_request_hash(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "request_hash");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_state(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_quantity_RebaseResource_get_created_at(BcQuantity_RebaseResource view) {
  return yyjson_obj_get(view.value, "created_at");
}
typedef struct { yyjson_val *value; } BcQuantity_RebasePage;
static inline BcStatus bc_quantity_RebasePage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebasePage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebasePage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebasePage_get_items(BcQuantity_RebasePage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_quantity_RebasePage_get_next_cursor(BcQuantity_RebasePage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_quantity_RebasePage_get_list_snapshot_token(BcQuantity_RebasePage view) {
  return yyjson_obj_get(view.value, "list_snapshot_token");
}
typedef struct { yyjson_val *value; } BcQuantity_ProvenanceBridge;
static inline BcStatus bc_quantity_ProvenanceBridge_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_ProvenanceBridge *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "ProvenanceBridge", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_ProvenanceBridge_get_previous_inventory(BcQuantity_ProvenanceBridge view) {
  return yyjson_obj_get(view.value, "previous_inventory");
}
static inline yyjson_val *bc_quantity_ProvenanceBridge_get_inventory_revision(BcQuantity_ProvenanceBridge view) {
  return yyjson_obj_get(view.value, "inventory_revision");
}
static inline yyjson_val *bc_quantity_ProvenanceBridge_get_current_inventory_slot(BcQuantity_ProvenanceBridge view) {
  return yyjson_obj_get(view.value, "current_inventory_slot");
}
static inline yyjson_val *bc_quantity_ProvenanceBridge_get_previous_support_context(BcQuantity_ProvenanceBridge view) {
  return yyjson_obj_get(view.value, "previous_support_context");
}
static inline yyjson_val *bc_quantity_ProvenanceBridge_get_publication_support_context(BcQuantity_ProvenanceBridge view) {
  return yyjson_obj_get(view.value, "publication_support_context");
}
static inline yyjson_val *bc_quantity_ProvenanceBridge_get_previous_publication(BcQuantity_ProvenanceBridge view) {
  return yyjson_obj_get(view.value, "previous_publication");
}
static inline yyjson_val *bc_quantity_ProvenanceBridge_get_publication(BcQuantity_ProvenanceBridge view) {
  return yyjson_obj_get(view.value, "publication");
}
typedef struct { yyjson_val *value; } BcQuantity_RebaseReplayProbe;
static inline BcStatus bc_quantity_RebaseReplayProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebaseReplayProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebaseReplayProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebaseReplayProbe_get_original_payload_hash(BcQuantity_RebaseReplayProbe view) {
  return yyjson_obj_get(view.value, "original_payload_hash");
}
static inline yyjson_val *bc_quantity_RebaseReplayProbe_get_retry_payload_hash(BcQuantity_RebaseReplayProbe view) {
  return yyjson_obj_get(view.value, "retry_payload_hash");
}
static inline yyjson_val *bc_quantity_RebaseReplayProbe_get_retry_commit(BcQuantity_RebaseReplayProbe view) {
  return yyjson_obj_get(view.value, "retry_commit");
}
static inline yyjson_val *bc_quantity_RebaseReplayProbe_get_expected_outcome(BcQuantity_RebaseReplayProbe view) {
  return yyjson_obj_get(view.value, "expected_outcome");
}
static inline yyjson_val *bc_quantity_RebaseReplayProbe_get_returned_receipt_ref(BcQuantity_RebaseReplayProbe view) {
  return yyjson_obj_get(view.value, "returned_receipt_ref");
}
static inline yyjson_val *bc_quantity_RebaseReplayProbe_get_observed_project_revision_ref(BcQuantity_RebaseReplayProbe view) {
  return yyjson_obj_get(view.value, "observed_project_revision_ref");
}
static inline yyjson_val *bc_quantity_RebaseReplayProbe_get_observed_scenario_revision_ref(BcQuantity_RebaseReplayProbe view) {
  return yyjson_obj_get(view.value, "observed_scenario_revision_ref");
}
typedef struct { yyjson_val *value; } BcQuantity_RebaseWorkflowContext;
static inline BcStatus bc_quantity_RebaseWorkflowContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebaseWorkflowContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebaseWorkflowContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_support_context(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "support_context");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_parent_support_context(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "parent_support_context");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_parent_scenario(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "parent_scenario");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_pinned_resources(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "pinned_resources");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_scenario_head_before(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "scenario_head_before");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_current_project(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "current_project");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_scenario_head_at_commit(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "scenario_head_at_commit");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_request(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "request");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_bridges(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "bridges");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_preview(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "preview");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_commit(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "commit");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_commit_time(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "commit_time");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_receipt(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "receipt");
}
static inline yyjson_val *bc_quantity_RebaseWorkflowContext_get_replay_probe(BcQuantity_RebaseWorkflowContext view) {
  return yyjson_obj_get(view.value, "replay_probe");
}
typedef struct { yyjson_val *value; } BcQuantity_RebaseDiscoveryContext;
static inline BcStatus bc_quantity_RebaseDiscoveryContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcQuantity_RebaseDiscoveryContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "quantity", "RebaseDiscoveryContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_workspace_id(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_project_id(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_local_ids(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "local_ids");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_page(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "page");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_operation(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "operation");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_preview(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "preview");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_receipt(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "receipt");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_head(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "head");
}
static inline yyjson_val *bc_quantity_RebaseDiscoveryContext_get_fetched_scenario_revision(BcQuantity_RebaseDiscoveryContext view) {
  return yyjson_obj_get(view.value, "fetched_scenario_revision");
}
typedef struct { yyjson_val *value; } BcServer_Root;
static inline BcStatus bc_server_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_Hash;
static inline BcStatus bc_server_Hash_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Hash *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Hash", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_Id;
static inline BcStatus bc_server_Id_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Id *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Id", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_HttpsUrl;
static inline BcStatus bc_server_HttpsUrl_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_HttpsUrl *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "HttpsUrl", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_AbsolutePath;
static inline BcStatus bc_server_AbsolutePath_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_AbsolutePath *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "AbsolutePath", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_ExistingSecretRef;
static inline BcStatus bc_server_ExistingSecretRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ExistingSecretRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ExistingSecretRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_Decimal;
static inline BcStatus bc_server_Decimal_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Decimal *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Decimal", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_Actor;
static inline BcStatus bc_server_Actor_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Actor *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Actor", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_Actor_get_iss(BcServer_Actor view) {
  return yyjson_obj_get(view.value, "iss");
}
static inline yyjson_val *bc_server_Actor_get_sub(BcServer_Actor view) {
  return yyjson_obj_get(view.value, "sub");
}
typedef struct { yyjson_val *value; } BcServer_Pin;
static inline BcStatus bc_server_Pin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Pin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Pin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_Pin_get_id(BcServer_Pin view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_server_Pin_get_content_hash(BcServer_Pin view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcServer_Role;
static inline BcStatus bc_server_Role_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Role *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Role", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_Action;
static inline BcStatus bc_server_Action_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Action *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Action", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_DatabaseStore;
static inline BcStatus bc_server_DatabaseStore_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_DatabaseStore *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "DatabaseStore", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_DatabaseStore_get_database(BcServer_DatabaseStore view) {
  return yyjson_obj_get(view.value, "database");
}
static inline yyjson_val *bc_server_DatabaseStore_get_runtime_user(BcServer_DatabaseStore view) {
  return yyjson_obj_get(view.value, "runtime_user");
}
static inline yyjson_val *bc_server_DatabaseStore_get_owner_principal_id(BcServer_DatabaseStore view) {
  return yyjson_obj_get(view.value, "owner_principal_id");
}
static inline yyjson_val *bc_server_DatabaseStore_get_existing_secret_ref(BcServer_DatabaseStore view) {
  return yyjson_obj_get(view.value, "existing_secret_ref");
}
static inline yyjson_val *bc_server_DatabaseStore_get_owner_provisioning(BcServer_DatabaseStore view) {
  return yyjson_obj_get(view.value, "owner_provisioning");
}
static inline yyjson_val *bc_server_DatabaseStore_get_superuser(BcServer_DatabaseStore view) {
  return yyjson_obj_get(view.value, "superuser");
}
static inline yyjson_val *bc_server_DatabaseStore_get_cross_database_access(BcServer_DatabaseStore view) {
  return yyjson_obj_get(view.value, "cross_database_access");
}
typedef struct { yyjson_val *value; } BcServer_ImagePin;
static inline BcStatus bc_server_ImagePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ImagePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ImagePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_ImagePin_get_service(BcServer_ImagePin view) {
  return yyjson_obj_get(view.value, "service");
}
static inline yyjson_val *bc_server_ImagePin_get_image(BcServer_ImagePin view) {
  return yyjson_obj_get(view.value, "image");
}
typedef struct { yyjson_val *value; } BcServer_PublishedPort;
static inline BcStatus bc_server_PublishedPort_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_PublishedPort *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "PublishedPort", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_PublishedPort_get_service(BcServer_PublishedPort view) {
  return yyjson_obj_get(view.value, "service");
}
static inline yyjson_val *bc_server_PublishedPort_get_host_address(BcServer_PublishedPort view) {
  return yyjson_obj_get(view.value, "host_address");
}
static inline yyjson_val *bc_server_PublishedPort_get_host_port(BcServer_PublishedPort view) {
  return yyjson_obj_get(view.value, "host_port");
}
static inline yyjson_val *bc_server_PublishedPort_get_container_port(BcServer_PublishedPort view) {
  return yyjson_obj_get(view.value, "container_port");
}
typedef struct { yyjson_val *value; } BcServer_PrivateService;
static inline BcStatus bc_server_PrivateService_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_PrivateService *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "PrivateService", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_PrivateService_get_service(BcServer_PrivateService view) {
  return yyjson_obj_get(view.value, "service");
}
static inline yyjson_val *bc_server_PrivateService_get_host(BcServer_PrivateService view) {
  return yyjson_obj_get(view.value, "host");
}
static inline yyjson_val *bc_server_PrivateService_get_port(BcServer_PrivateService view) {
  return yyjson_obj_get(view.value, "port");
}
static inline yyjson_val *bc_server_PrivateService_get_published(BcServer_PrivateService view) {
  return yyjson_obj_get(view.value, "published");
}
typedef struct { yyjson_val *value; } BcServer_Topology;
static inline BcStatus bc_server_Topology_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Topology *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Topology", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_Topology_get_mode(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "mode");
}
static inline yyjson_val *bc_server_Topology_get_orchestration(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "orchestration");
}
static inline yyjson_val *bc_server_Topology_get_app_origin(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "app_origin");
}
static inline yyjson_val *bc_server_Topology_get_auth_origin(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "auth_origin");
}
static inline yyjson_val *bc_server_Topology_get_api_prefix(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "api_prefix");
}
static inline yyjson_val *bc_server_Topology_get_public_ports(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "public_ports");
}
static inline yyjson_val *bc_server_Topology_get_private_services(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "private_services");
}
static inline yyjson_val *bc_server_Topology_get_images(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "images");
}
static inline yyjson_val *bc_server_Topology_get_api_ingress(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "api_ingress");
}
static inline yyjson_val *bc_server_Topology_get_cors(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "cors");
}
static inline yyjson_val *bc_server_Topology_get_proxy_headers(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "proxy_headers");
}
static inline yyjson_val *bc_server_Topology_get_keycloak_management_ingress(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "keycloak_management_ingress");
}
static inline yyjson_val *bc_server_Topology_get_tls_mode(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "tls_mode");
}
static inline yyjson_val *bc_server_Topology_get_tls_certificate_ref(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "tls_certificate_ref");
}
static inline yyjson_val *bc_server_Topology_get_tls_private_key_ref(BcServer_Topology view) {
  return yyjson_obj_get(view.value, "tls_private_key_ref");
}
typedef struct { yyjson_val *value; } BcServer_Stack;
static inline BcStatus bc_server_Stack_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Stack *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Stack", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_JwksPolicy;
static inline BcStatus bc_server_JwksPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_JwksPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "JwksPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_JwksPolicy_get_uri(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "uri");
}
static inline yyjson_val *bc_server_JwksPolicy_get_discovery_uri(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "discovery_uri");
}
static inline yyjson_val *bc_server_JwksPolicy_get_refresh_seconds(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "refresh_seconds");
}
static inline yyjson_val *bc_server_JwksPolicy_get_max_stale_seconds(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "max_stale_seconds");
}
static inline yyjson_val *bc_server_JwksPolicy_get_unknown_kid_refresh_min_interval_seconds(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "unknown_kid_refresh_min_interval_seconds");
}
static inline yyjson_val *bc_server_JwksPolicy_get_request_timeout_ms(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "request_timeout_ms");
}
static inline yyjson_val *bc_server_JwksPolicy_get_max_keys(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "max_keys");
}
static inline yyjson_val *bc_server_JwksPolicy_get_maximum_response_bytes(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "maximum_response_bytes");
}
static inline yyjson_val *bc_server_JwksPolicy_get_minimum_rsa_bits(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "minimum_rsa_bits");
}
static inline yyjson_val *bc_server_JwksPolicy_get_permitted_ec_curve(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "permitted_ec_curve");
}
static inline yyjson_val *bc_server_JwksPolicy_get_allow_redirects(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "allow_redirects");
}
static inline yyjson_val *bc_server_JwksPolicy_get_honor_token_key_urls(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "honor_token_key_urls");
}
static inline yyjson_val *bc_server_JwksPolicy_get_key_material_source(BcServer_JwksPolicy view) {
  return yyjson_obj_get(view.value, "key_material_source");
}
typedef struct { yyjson_val *value; } BcServer_OidcPolicy;
static inline BcStatus bc_server_OidcPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_OidcPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "OidcPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_OidcPolicy_get_mode(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "mode");
}
static inline yyjson_val *bc_server_OidcPolicy_get_issuer(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "issuer");
}
static inline yyjson_val *bc_server_OidcPolicy_get_audience(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "audience");
}
static inline yyjson_val *bc_server_OidcPolicy_get_spa_client_id(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "spa_client_id");
}
static inline yyjson_val *bc_server_OidcPolicy_get_authorization_endpoint(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "authorization_endpoint");
}
static inline yyjson_val *bc_server_OidcPolicy_get_token_endpoint(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "token_endpoint");
}
static inline yyjson_val *bc_server_OidcPolicy_get_redirect_uris(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "redirect_uris");
}
static inline yyjson_val *bc_server_OidcPolicy_get_client_type(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "client_type");
}
static inline yyjson_val *bc_server_OidcPolicy_get_flow(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "flow");
}
static inline yyjson_val *bc_server_OidcPolicy_get_response_mode(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "response_mode");
}
static inline yyjson_val *bc_server_OidcPolicy_get_pkce(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "pkce");
}
static inline yyjson_val *bc_server_OidcPolicy_get_state_nonce(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "state_nonce");
}
static inline yyjson_val *bc_server_OidcPolicy_get_token_transport(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "token_transport");
}
static inline yyjson_val *bc_server_OidcPolicy_get_token_storage(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "token_storage");
}
static inline yyjson_val *bc_server_OidcPolicy_get_refresh_token_storage(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "refresh_token_storage");
}
static inline yyjson_val *bc_server_OidcPolicy_get_api_cookie_auth(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "api_cookie_auth");
}
static inline yyjson_val *bc_server_OidcPolicy_get_allowed_algorithms(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "allowed_algorithms");
}
static inline yyjson_val *bc_server_OidcPolicy_get_header_type(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "header_type");
}
static inline yyjson_val *bc_server_OidcPolicy_get_access_claim_type(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "access_claim_type");
}
static inline yyjson_val *bc_server_OidcPolicy_get_clock_skew_seconds(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "clock_skew_seconds");
}
static inline yyjson_val *bc_server_OidcPolicy_get_max_token_lifetime_seconds(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "max_token_lifetime_seconds");
}
static inline yyjson_val *bc_server_OidcPolicy_get_required_claims(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "required_claims");
}
static inline yyjson_val *bc_server_OidcPolicy_get_not_before_policy(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "not_before_policy");
}
static inline yyjson_val *bc_server_OidcPolicy_get_jwks(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "jwks");
}
static inline yyjson_val *bc_server_OidcPolicy_get_sse(BcServer_OidcPolicy view) {
  return yyjson_obj_get(view.value, "sse");
}
typedef struct { yyjson_val *value; } BcServer_AuthorizationPolicy;
static inline BcStatus bc_server_AuthorizationPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_AuthorizationPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "AuthorizationPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_actor_key(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "actor_key");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_membership_source(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "membership_source");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_token_roles_authoritative(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "token_roles_authoritative");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_default(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "default");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_nested_reference_checks(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "nested_reference_checks");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_workflow_roles(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "workflow_roles");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_self_approval(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "self_approval");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_membership_cache(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "membership_cache");
}
static inline yyjson_val *bc_server_AuthorizationPolicy_get_idempotent_replay_authorization(BcServer_AuthorizationPolicy view) {
  return yyjson_obj_get(view.value, "idempotent_replay_authorization");
}
typedef struct { yyjson_val *value; } BcServer_DatabasePolicy;
static inline BcStatus bc_server_DatabasePolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_DatabasePolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "DatabasePolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_DatabasePolicy_get_engine(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "engine");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_major(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "major");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_host(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "host");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_port(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "port");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_public_port(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "public_port");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_application(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "application");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_identity(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "identity");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_application_runtime_ddl(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "application_runtime_ddl");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_credential_bootstrap(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "credential_bootstrap");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_connection_material(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "connection_material");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_migration_actor(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "migration_actor");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_statement_timeout_ms(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "statement_timeout_ms");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_lock_timeout_ms(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "lock_timeout_ms");
}
static inline yyjson_val *bc_server_DatabasePolicy_get_transaction_retry_limit(BcServer_DatabasePolicy view) {
  return yyjson_obj_get(view.value, "transaction_retry_limit");
}
typedef struct { yyjson_val *value; } BcServer_StoragePolicy;
static inline BcStatus bc_server_StoragePolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_StoragePolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "StoragePolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_StoragePolicy_get_backend(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "backend");
}
static inline yyjson_val *bc_server_StoragePolicy_get_root(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "root");
}
static inline yyjson_val *bc_server_StoragePolicy_get_addressing(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "addressing");
}
static inline yyjson_val *bc_server_StoragePolicy_get_path_source(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "path_source");
}
static inline yyjson_val *bc_server_StoragePolicy_get_publish_order(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "publish_order");
}
static inline yyjson_val *bc_server_StoragePolicy_get_overwrite(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "overwrite");
}
static inline yyjson_val *bc_server_StoragePolicy_get_decimal_columns(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "decimal_columns");
}
static inline yyjson_val *bc_server_StoragePolicy_get_jsonb_hash_source(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "jsonb_hash_source");
}
static inline yyjson_val *bc_server_StoragePolicy_get_hash_versions(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "hash_versions");
}
static inline yyjson_val *bc_server_StoragePolicy_get_binary_float_in_accounting(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "binary_float_in_accounting");
}
static inline yyjson_val *bc_server_StoragePolicy_get_orphan_gc(BcServer_StoragePolicy view) {
  return yyjson_obj_get(view.value, "orphan_gc");
}
typedef struct { yyjson_val *value; } BcServer_JobsPolicy;
static inline BcStatus bc_server_JobsPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_JobsPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "JobsPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_JobsPolicy_get_durable_source(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "durable_source");
}
static inline yyjson_val *bc_server_JobsPolicy_get_notify(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "notify");
}
static inline yyjson_val *bc_server_JobsPolicy_get_claim(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "claim");
}
static inline yyjson_val *bc_server_JobsPolicy_get_claim_isolation(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "claim_isolation");
}
static inline yyjson_val *bc_server_JobsPolicy_get_lease_seconds(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "lease_seconds");
}
static inline yyjson_val *bc_server_JobsPolicy_get_heartbeat_seconds(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "heartbeat_seconds");
}
static inline yyjson_val *bc_server_JobsPolicy_get_max_attempts(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "max_attempts");
}
static inline yyjson_val *bc_server_JobsPolicy_get_retry_base_ms(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "retry_base_ms");
}
static inline yyjson_val *bc_server_JobsPolicy_get_retry_max_ms(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "retry_max_ms");
}
static inline yyjson_val *bc_server_JobsPolicy_get_jitter(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "jitter");
}
static inline yyjson_val *bc_server_JobsPolicy_get_fence(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "fence");
}
static inline yyjson_val *bc_server_JobsPolicy_get_publish_transaction(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "publish_transaction");
}
static inline yyjson_val *bc_server_JobsPolicy_get_idempotency_scope(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "idempotency_scope");
}
static inline yyjson_val *bc_server_JobsPolicy_get_successful_replay_before_stale_cas(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "successful_replay_before_stale_cas");
}
static inline yyjson_val *bc_server_JobsPolicy_get_retained_pins(BcServer_JobsPolicy view) {
  return yyjson_obj_get(view.value, "retained_pins");
}
typedef struct { yyjson_val *value; } BcServer_BackupPolicy;
static inline BcStatus bc_server_BackupPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_BackupPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "BackupPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_BackupPolicy_get_method(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "method");
}
static inline yyjson_val *bc_server_BackupPolicy_get_consistency(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "consistency");
}
static inline yyjson_val *bc_server_BackupPolicy_get_dump(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "dump");
}
static inline yyjson_val *bc_server_BackupPolicy_get_artifact_manifest(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "artifact_manifest");
}
static inline yyjson_val *bc_server_BackupPolicy_get_gc_fence(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "gc_fence");
}
static inline yyjson_val *bc_server_BackupPolicy_get_destination_ref(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "destination_ref");
}
static inline yyjson_val *bc_server_BackupPolicy_get_restore_target(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "restore_target");
}
static inline yyjson_val *bc_server_BackupPolicy_get_verify(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "verify");
}
static inline yyjson_val *bc_server_BackupPolicy_get_keycloak_backup(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "keycloak_backup");
}
static inline yyjson_val *bc_server_BackupPolicy_get_secret_custody(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "secret_custody");
}
static inline yyjson_val *bc_server_BackupPolicy_get_readiness(BcServer_BackupPolicy view) {
  return yyjson_obj_get(view.value, "readiness");
}
typedef struct { yyjson_val *value; } BcServer_AiPolicy;
static inline BcStatus bc_server_AiPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_AiPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "AiPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_AiPolicy_get_provider(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "provider");
}
static inline yyjson_val *bc_server_AiPolicy_get_endpoint(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "endpoint");
}
static inline yyjson_val *bc_server_AiPolicy_get_requested_model(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "requested_model");
}
static inline yyjson_val *bc_server_AiPolicy_get_allowed_response_models(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "allowed_response_models");
}
static inline yyjson_val *bc_server_AiPolicy_get_reasoning_effort(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "reasoning_effort");
}
static inline yyjson_val *bc_server_AiPolicy_get_api_key_ref(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "api_key_ref");
}
static inline yyjson_val *bc_server_AiPolicy_get_purpose(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_server_AiPolicy_get_permission(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "permission");
}
static inline yyjson_val *bc_server_AiPolicy_get_store(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "store");
}
static inline yyjson_val *bc_server_AiPolicy_get_tools(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "tools");
}
static inline yyjson_val *bc_server_AiPolicy_get_structured_output(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "structured_output");
}
static inline yyjson_val *bc_server_AiPolicy_get_prompt_ref(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "prompt_ref");
}
static inline yyjson_val *bc_server_AiPolicy_get_output_schema_ref(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "output_schema_ref");
}
static inline yyjson_val *bc_server_AiPolicy_get_max_input_tokens(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "max_input_tokens");
}
static inline yyjson_val *bc_server_AiPolicy_get_max_output_tokens(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "max_output_tokens");
}
static inline yyjson_val *bc_server_AiPolicy_get_request_timeout_seconds(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "request_timeout_seconds");
}
static inline yyjson_val *bc_server_AiPolicy_get_retry_limit(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "retry_limit");
}
static inline yyjson_val *bc_server_AiPolicy_get_unknown_external_outcome(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "unknown_external_outcome");
}
static inline yyjson_val *bc_server_AiPolicy_get_output_review(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "output_review");
}
static inline yyjson_val *bc_server_AiPolicy_get_audit(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "audit");
}
static inline yyjson_val *bc_server_AiPolicy_get_data_retention_claim(BcServer_AiPolicy view) {
  return yyjson_obj_get(view.value, "data_retention_claim");
}
typedef struct { yyjson_val *value; } BcServer_ObservabilityPolicy;
static inline BcStatus bc_server_ObservabilityPolicy_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ObservabilityPolicy *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ObservabilityPolicy", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_ObservabilityPolicy_get_correlation(BcServer_ObservabilityPolicy view) {
  return yyjson_obj_get(view.value, "correlation");
}
static inline yyjson_val *bc_server_ObservabilityPolicy_get_redaction(BcServer_ObservabilityPolicy view) {
  return yyjson_obj_get(view.value, "redaction");
}
static inline yyjson_val *bc_server_ObservabilityPolicy_get_audit_events(BcServer_ObservabilityPolicy view) {
  return yyjson_obj_get(view.value, "audit_events");
}
static inline yyjson_val *bc_server_ObservabilityPolicy_get_liveness(BcServer_ObservabilityPolicy view) {
  return yyjson_obj_get(view.value, "liveness");
}
static inline yyjson_val *bc_server_ObservabilityPolicy_get_readiness(BcServer_ObservabilityPolicy view) {
  return yyjson_obj_get(view.value, "readiness");
}
static inline yyjson_val *bc_server_ObservabilityPolicy_get_ai_unavailable(BcServer_ObservabilityPolicy view) {
  return yyjson_obj_get(view.value, "ai_unavailable");
}
typedef struct { yyjson_val *value; } BcServer_ServerProfile;
static inline BcStatus bc_server_ServerProfile_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ServerProfile *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ServerProfile", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_ServerProfile_get_kind(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_ServerProfile_get_contract_version(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_server_ServerProfile_get_capability(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "capability");
}
static inline yyjson_val *bc_server_ServerProfile_get_profile_id(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "profile_id");
}
static inline yyjson_val *bc_server_ServerProfile_get_synthetic(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "synthetic");
}
static inline yyjson_val *bc_server_ServerProfile_get_topology(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "topology");
}
static inline yyjson_val *bc_server_ServerProfile_get_stack(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "stack");
}
static inline yyjson_val *bc_server_ServerProfile_get_oidc(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "oidc");
}
static inline yyjson_val *bc_server_ServerProfile_get_authorization(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "authorization");
}
static inline yyjson_val *bc_server_ServerProfile_get_database(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "database");
}
static inline yyjson_val *bc_server_ServerProfile_get_storage(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "storage");
}
static inline yyjson_val *bc_server_ServerProfile_get_jobs(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "jobs");
}
static inline yyjson_val *bc_server_ServerProfile_get_backup(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "backup");
}
static inline yyjson_val *bc_server_ServerProfile_get_ai(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "ai");
}
static inline yyjson_val *bc_server_ServerProfile_get_observability(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "observability");
}
static inline yyjson_val *bc_server_ServerProfile_get_contract_pins(BcServer_ServerProfile view) {
  return yyjson_obj_get(view.value, "contract_pins");
}
typedef struct { yyjson_val *value; } BcServer_JwksKeyMetadata;
static inline BcStatus bc_server_JwksKeyMetadata_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_JwksKeyMetadata *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "JwksKeyMetadata", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_JwksKeyMetadata_get_kid(BcServer_JwksKeyMetadata view) {
  return yyjson_obj_get(view.value, "kid");
}
static inline yyjson_val *bc_server_JwksKeyMetadata_get_alg(BcServer_JwksKeyMetadata view) {
  return yyjson_obj_get(view.value, "alg");
}
static inline yyjson_val *bc_server_JwksKeyMetadata_get_kty(BcServer_JwksKeyMetadata view) {
  return yyjson_obj_get(view.value, "kty");
}
static inline yyjson_val *bc_server_JwksKeyMetadata_get_crv(BcServer_JwksKeyMetadata view) {
  return yyjson_obj_get(view.value, "crv");
}
static inline yyjson_val *bc_server_JwksKeyMetadata_get_rsa_bits(BcServer_JwksKeyMetadata view) {
  return yyjson_obj_get(view.value, "rsa_bits");
}
static inline yyjson_val *bc_server_JwksKeyMetadata_get_use(BcServer_JwksKeyMetadata view) {
  return yyjson_obj_get(view.value, "use");
}
static inline yyjson_val *bc_server_JwksKeyMetadata_get_key_ops(BcServer_JwksKeyMetadata view) {
  return yyjson_obj_get(view.value, "key_ops");
}
typedef struct { yyjson_val *value; } BcServer_JwksMetadata;
static inline BcStatus bc_server_JwksMetadata_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_JwksMetadata *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "JwksMetadata", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_JwksMetadata_get_issuer(BcServer_JwksMetadata view) {
  return yyjson_obj_get(view.value, "issuer");
}
static inline yyjson_val *bc_server_JwksMetadata_get_uri(BcServer_JwksMetadata view) {
  return yyjson_obj_get(view.value, "uri");
}
static inline yyjson_val *bc_server_JwksMetadata_get_fetched_at(BcServer_JwksMetadata view) {
  return yyjson_obj_get(view.value, "fetched_at");
}
static inline yyjson_val *bc_server_JwksMetadata_get_keys(BcServer_JwksMetadata view) {
  return yyjson_obj_get(view.value, "keys");
}
typedef struct { yyjson_val *value; } BcServer_TokenProbe;
static inline BcStatus bc_server_TokenProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_TokenProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "TokenProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_TokenProbe_get_kind(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_TokenProbe_get_auth_mode(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "auth_mode");
}
static inline yyjson_val *bc_server_TokenProbe_get_now(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "now");
}
static inline yyjson_val *bc_server_TokenProbe_get_header(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "header");
}
static inline yyjson_val *bc_server_TokenProbe_get_claims(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "claims");
}
static inline yyjson_val *bc_server_TokenProbe_get_cache(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "cache");
}
static inline yyjson_val *bc_server_TokenProbe_get_refresh_result(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "refresh_result");
}
static inline yyjson_val *bc_server_TokenProbe_get_refreshed_cache(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "refreshed_cache");
}
static inline yyjson_val *bc_server_TokenProbe_get_signature_status(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "signature_status");
}
static inline yyjson_val *bc_server_TokenProbe_get_evidence_class(BcServer_TokenProbe view) {
  return yyjson_obj_get(view.value, "evidence_class");
}
typedef struct { yyjson_val *value; } BcServer_Membership;
static inline BcStatus bc_server_Membership_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_Membership *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "Membership", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_Membership_get_actor(BcServer_Membership view) {
  return yyjson_obj_get(view.value, "actor");
}
static inline yyjson_val *bc_server_Membership_get_workspace_id(BcServer_Membership view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_server_Membership_get_state(BcServer_Membership view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_server_Membership_get_roles(BcServer_Membership view) {
  return yyjson_obj_get(view.value, "roles");
}
typedef struct { yyjson_val *value; } BcServer_ResourceDefinition;
static inline BcStatus bc_server_ResourceDefinition_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ResourceDefinition *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ResourceDefinition", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_ResourceNamespace;
static inline BcStatus bc_server_ResourceNamespace_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ResourceNamespace *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ResourceNamespace", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_ScopedObject;
static inline BcStatus bc_server_ScopedObject_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ScopedObject *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ScopedObject", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_ScopedObject_get_definition(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "definition");
}
static inline yyjson_val *bc_server_ScopedObject_get_namespace(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_server_ScopedObject_get_id(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_server_ScopedObject_get_workspace_id(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_server_ScopedObject_get_project_id(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_server_ScopedObject_get_parent_id(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "parent_id");
}
static inline yyjson_val *bc_server_ScopedObject_get_visibility(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "visibility");
}
static inline yyjson_val *bc_server_ScopedObject_get_grant_actors(BcServer_ScopedObject view) {
  return yyjson_obj_get(view.value, "grant_actors");
}
typedef struct { yyjson_val *value; } BcServer_AuthorizationProbe;
static inline BcStatus bc_server_AuthorizationProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_AuthorizationProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "AuthorizationProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_kind(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_actor(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "actor");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_workspace_id(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_project_id(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_action(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "action");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_target_id(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "target_id");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_target_definition(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "target_definition");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_target_namespace(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "target_namespace");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_memberships(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "memberships");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_objects(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "objects");
}
static inline yyjson_val *bc_server_AuthorizationProbe_get_workflow(BcServer_AuthorizationProbe view) {
  return yyjson_obj_get(view.value, "workflow");
}
typedef struct { yyjson_val *value; } BcServer_PublicationCommand;
static inline BcStatus bc_server_PublicationCommand_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_PublicationCommand *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "PublicationCommand", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcServer_OperationScope;
static inline BcStatus bc_server_OperationScope_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_OperationScope *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "OperationScope", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_OperationScope_get_actor(BcServer_OperationScope view) {
  return yyjson_obj_get(view.value, "actor");
}
static inline yyjson_val *bc_server_OperationScope_get_workspace_id(BcServer_OperationScope view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_server_OperationScope_get_operation(BcServer_OperationScope view) {
  return yyjson_obj_get(view.value, "operation");
}
static inline yyjson_val *bc_server_OperationScope_get_target_id(BcServer_OperationScope view) {
  return yyjson_obj_get(view.value, "target_id");
}
static inline yyjson_val *bc_server_OperationScope_get_key(BcServer_OperationScope view) {
  return yyjson_obj_get(view.value, "key");
}
typedef struct { yyjson_val *value; } BcServer_CasCondition;
static inline BcStatus bc_server_CasCondition_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_CasCondition *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "CasCondition", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_CasCondition_get_name(BcServer_CasCondition view) {
  return yyjson_obj_get(view.value, "name");
}
static inline yyjson_val *bc_server_CasCondition_get_expected(BcServer_CasCondition view) {
  return yyjson_obj_get(view.value, "expected");
}
static inline yyjson_val *bc_server_CasCondition_get_current(BcServer_CasCondition view) {
  return yyjson_obj_get(view.value, "current");
}
typedef struct { yyjson_val *value; } BcServer_RetainedPin;
static inline BcStatus bc_server_RetainedPin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_RetainedPin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "RetainedPin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_RetainedPin_get_family(BcServer_RetainedPin view) {
  return yyjson_obj_get(view.value, "family");
}
static inline yyjson_val *bc_server_RetainedPin_get_definition(BcServer_RetainedPin view) {
  return yyjson_obj_get(view.value, "definition");
}
static inline yyjson_val *bc_server_RetainedPin_get_revision(BcServer_RetainedPin view) {
  return yyjson_obj_get(view.value, "revision");
}
typedef struct { yyjson_val *value; } BcServer_PublicationProbe;
static inline BcStatus bc_server_PublicationProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_PublicationProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "PublicationProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_PublicationProbe_get_kind(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_PublicationProbe_get_authorization(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "authorization");
}
static inline yyjson_val *bc_server_PublicationProbe_get_scope(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "scope");
}
static inline yyjson_val *bc_server_PublicationProbe_get_request_canonical(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "request_canonical");
}
static inline yyjson_val *bc_server_PublicationProbe_get_request_hash(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "request_hash");
}
static inline yyjson_val *bc_server_PublicationProbe_get_conditions(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "conditions");
}
static inline yyjson_val *bc_server_PublicationProbe_get_retained_before(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "retained_before");
}
static inline yyjson_val *bc_server_PublicationProbe_get_retained_after(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "retained_after");
}
static inline yyjson_val *bc_server_PublicationProbe_get_stored_success(BcServer_PublicationProbe view) {
  return yyjson_obj_get(view.value, "stored_success");
}
typedef struct { yyjson_val *value; } BcServer_JobProbe;
static inline BcStatus bc_server_JobProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_JobProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "JobProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_JobProbe_get_kind(BcServer_JobProbe view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_JobProbe_get_notification_delivered(BcServer_JobProbe view) {
  return yyjson_obj_get(view.value, "notification_delivered");
}
static inline yyjson_val *bc_server_JobProbe_get_queue_row_exists(BcServer_JobProbe view) {
  return yyjson_obj_get(view.value, "queue_row_exists");
}
static inline yyjson_val *bc_server_JobProbe_get_queue_polled(BcServer_JobProbe view) {
  return yyjson_obj_get(view.value, "queue_polled");
}
static inline yyjson_val *bc_server_JobProbe_get_now(BcServer_JobProbe view) {
  return yyjson_obj_get(view.value, "now");
}
static inline yyjson_val *bc_server_JobProbe_get_job(BcServer_JobProbe view) {
  return yyjson_obj_get(view.value, "job");
}
static inline yyjson_val *bc_server_JobProbe_get_publish(BcServer_JobProbe view) {
  return yyjson_obj_get(view.value, "publish");
}
typedef struct { yyjson_val *value; } BcServer_DecimalRow;
static inline BcStatus bc_server_DecimalRow_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_DecimalRow *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "DecimalRow", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_DecimalRow_get_raw_value(BcServer_DecimalRow view) {
  return yyjson_obj_get(view.value, "raw_value");
}
static inline yyjson_val *bc_server_DecimalRow_get_canonical_value(BcServer_DecimalRow view) {
  return yyjson_obj_get(view.value, "canonical_value");
}
static inline yyjson_val *bc_server_DecimalRow_get_storage_type(BcServer_DecimalRow view) {
  return yyjson_obj_get(view.value, "storage_type");
}
typedef struct { yyjson_val *value; } BcServer_StorageProbe;
static inline BcStatus bc_server_StorageProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_StorageProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "StorageProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_StorageProbe_get_kind(BcServer_StorageProbe view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_StorageProbe_get_decimal_rows(BcServer_StorageProbe view) {
  return yyjson_obj_get(view.value, "decimal_rows");
}
static inline yyjson_val *bc_server_StorageProbe_get_source_json(BcServer_StorageProbe view) {
  return yyjson_obj_get(view.value, "source_json");
}
static inline yyjson_val *bc_server_StorageProbe_get_stored_json(BcServer_StorageProbe view) {
  return yyjson_obj_get(view.value, "stored_json");
}
static inline yyjson_val *bc_server_StorageProbe_get_canonical_hash(BcServer_StorageProbe view) {
  return yyjson_obj_get(view.value, "canonical_hash");
}
static inline yyjson_val *bc_server_StorageProbe_get_hash_family(BcServer_StorageProbe view) {
  return yyjson_obj_get(view.value, "hash_family");
}
typedef struct { yyjson_val *value; } BcServer_BackupArtifact;
static inline BcStatus bc_server_BackupArtifact_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_BackupArtifact *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "BackupArtifact", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_BackupArtifact_get_id(BcServer_BackupArtifact view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_server_BackupArtifact_get_content_hash(BcServer_BackupArtifact view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_server_BackupArtifact_get_byte_length(BcServer_BackupArtifact view) {
  return yyjson_obj_get(view.value, "byte_length");
}
typedef struct { yyjson_val *value; } BcServer_BackupFile;
static inline BcStatus bc_server_BackupFile_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_BackupFile *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "BackupFile", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_BackupFile_get_relative_path(BcServer_BackupFile view) {
  return yyjson_obj_get(view.value, "relative_path");
}
static inline yyjson_val *bc_server_BackupFile_get_utf8_content(BcServer_BackupFile view) {
  return yyjson_obj_get(view.value, "utf8_content");
}
static inline yyjson_val *bc_server_BackupFile_get_content_hash(BcServer_BackupFile view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcServer_BackupProbe;
static inline BcStatus bc_server_BackupProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_BackupProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "BackupProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_BackupProbe_get_kind(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_BackupProbe_get_snapshot_id(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_server_BackupProbe_get_pg_snapshot_id(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "pg_snapshot_id");
}
static inline yyjson_val *bc_server_BackupProbe_get_artifact_manifest_snapshot_id(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "artifact_manifest_snapshot_id");
}
static inline yyjson_val *bc_server_BackupProbe_get_snapshot_started_at(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "snapshot_started_at");
}
static inline yyjson_val *bc_server_BackupProbe_get_dump_finished_at(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "dump_finished_at");
}
static inline yyjson_val *bc_server_BackupProbe_get_backup_finished_at(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "backup_finished_at");
}
static inline yyjson_val *bc_server_BackupProbe_get_exporter_alive_until(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "exporter_alive_until");
}
static inline yyjson_val *bc_server_BackupProbe_get_gc_fence(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "gc_fence");
}
static inline yyjson_val *bc_server_BackupProbe_get_database_artifacts(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "database_artifacts");
}
static inline yyjson_val *bc_server_BackupProbe_get_copied_files(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "copied_files");
}
static inline yyjson_val *bc_server_BackupProbe_get_restore(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "restore");
}
static inline yyjson_val *bc_server_BackupProbe_get_identity_backup(BcServer_BackupProbe view) {
  return yyjson_obj_get(view.value, "identity_backup");
}
typedef struct { yyjson_val *value; } BcServer_SourcePermission;
static inline BcStatus bc_server_SourcePermission_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_SourcePermission *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "SourcePermission", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_SourcePermission_get_id(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_server_SourcePermission_get_content_hash(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_server_SourcePermission_get_workspace_id(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_server_SourcePermission_get_project_id(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_server_SourcePermission_get_source_id(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "source_id");
}
static inline yyjson_val *bc_server_SourcePermission_get_source_hash(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "source_hash");
}
static inline yyjson_val *bc_server_SourcePermission_get_external_processing(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "external_processing");
}
static inline yyjson_val *bc_server_SourcePermission_get_allowed_provider(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "allowed_provider");
}
static inline yyjson_val *bc_server_SourcePermission_get_allowed_purpose(BcServer_SourcePermission view) {
  return yyjson_obj_get(view.value, "allowed_purpose");
}
typedef struct { yyjson_val *value; } BcServer_AiProbe;
static inline BcStatus bc_server_AiProbe_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_AiProbe *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "AiProbe", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_AiProbe_get_kind(BcServer_AiProbe view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_AiProbe_get_permission_at_enqueue(BcServer_AiProbe view) {
  return yyjson_obj_get(view.value, "permission_at_enqueue");
}
static inline yyjson_val *bc_server_AiProbe_get_permission_at_send(BcServer_AiProbe view) {
  return yyjson_obj_get(view.value, "permission_at_send");
}
static inline yyjson_val *bc_server_AiProbe_get_retry_disposition(BcServer_AiProbe view) {
  return yyjson_obj_get(view.value, "retry_disposition");
}
static inline yyjson_val *bc_server_AiProbe_get_request(BcServer_AiProbe view) {
  return yyjson_obj_get(view.value, "request");
}
static inline yyjson_val *bc_server_AiProbe_get_result(BcServer_AiProbe view) {
  return yyjson_obj_get(view.value, "result");
}
typedef struct { yyjson_val *value; } BcServer_ServerVector;
static inline BcStatus bc_server_ServerVector_decode(BcSchemaRegistry *registry, yyjson_val *value, BcServer_ServerVector *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "server", "ServerVector", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_server_ServerVector_get_kind(BcServer_ServerVector view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_server_ServerVector_get_profile(BcServer_ServerVector view) {
  return yyjson_obj_get(view.value, "profile");
}
static inline yyjson_val *bc_server_ServerVector_get_probe(BcServer_ServerVector view) {
  return yyjson_obj_get(view.value, "probe");
}
typedef struct { yyjson_val *value; } BcUi_Root;
static inline BcStatus bc_ui_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcUi_ScenarioSummary;
static inline BcStatus bc_ui_ScenarioSummary_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_ScenarioSummary *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "ScenarioSummary", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_id(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_workspace_id(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_created_at(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_created_by(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_scenario_id(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "scenario_id");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_project_id(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_version(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "version");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_parent_revision(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "parent_revision");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_baseline_revision(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "baseline_revision");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_state(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_immutable(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_content_hash(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_base_project_revision(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "base_project_revision");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_resource_revision_refs(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "resource_revision_refs");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_dataset_revision_refs(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "dataset_revision_refs");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_committed_preview_hash(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "committed_preview_hash");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_change_count(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "change_count");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_dependency_node_count(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "dependency_node_count");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_dependency_edge_count(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "dependency_edge_count");
}
static inline yyjson_val *bc_ui_ScenarioSummary_get_current_head(BcUi_ScenarioSummary view) {
  return yyjson_obj_get(view.value, "current_head");
}
typedef struct { yyjson_val *value; } BcUi_ScenarioSummaryPage;
static inline BcStatus bc_ui_ScenarioSummaryPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_ScenarioSummaryPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "ScenarioSummaryPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ui_ScenarioSummaryPage_get_items(BcUi_ScenarioSummaryPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_ui_ScenarioSummaryPage_get_next_cursor(BcUi_ScenarioSummaryPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_ui_ScenarioSummaryPage_get_list_snapshot_token(BcUi_ScenarioSummaryPage view) {
  return yyjson_obj_get(view.value, "list_snapshot_token");
}
typedef struct { yyjson_val *value; } BcUi_CalculationSummary;
static inline BcStatus bc_ui_CalculationSummary_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_CalculationSummary *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "CalculationSummary", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ui_CalculationSummary_get_id(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_workspace_id(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_created_at(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_created_by(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_state(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_newer_changes_available(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "newer_changes_available");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_immutable(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_result_hash(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_published_at(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "published_at");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_assessment_revision_ref(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "assessment_revision_ref");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_report_totals(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "report_totals");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_project_id(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_input_hash(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_scenario_revision(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_line_count(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "line_count");
}
static inline yyjson_val *bc_ui_CalculationSummary_get_coverage(BcUi_CalculationSummary view) {
  return yyjson_obj_get(view.value, "coverage");
}
typedef struct { yyjson_val *value; } BcUi_CalculationCoveragePage;
static inline BcStatus bc_ui_CalculationCoveragePage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_CalculationCoveragePage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "CalculationCoveragePage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcUi_AssessmentInputReviewPage;
static inline BcStatus bc_ui_AssessmentInputReviewPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_AssessmentInputReviewPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "AssessmentInputReviewPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ui_AssessmentInputReviewPage_get_assessment_revision(BcUi_AssessmentInputReviewPage view) {
  return yyjson_obj_get(view.value, "assessment_revision");
}
static inline yyjson_val *bc_ui_AssessmentInputReviewPage_get_snapshot_id(BcUi_AssessmentInputReviewPage view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_ui_AssessmentInputReviewPage_get_result_hash(BcUi_AssessmentInputReviewPage view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_ui_AssessmentInputReviewPage_get_items(BcUi_AssessmentInputReviewPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_ui_AssessmentInputReviewPage_get_next_cursor(BcUi_AssessmentInputReviewPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_ui_AssessmentInputReviewPage_get_total_items(BcUi_AssessmentInputReviewPage view) {
  return yyjson_obj_get(view.value, "total_items");
}
typedef struct { yyjson_val *value; } BcUi_ComparisonSummary;
static inline BcStatus bc_ui_ComparisonSummary_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_ComparisonSummary *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "ComparisonSummary", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_id(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_workspace_id(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_created_at(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_created_by(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_baseline_snapshot_id(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "baseline_snapshot_id");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_alternative_snapshot_id(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "alternative_snapshot_id");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_status(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_condition_results(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "condition_results");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_baseline_known_kgco2e(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "baseline_known_kgco2e");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_alternative_known_kgco2e(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "alternative_known_kgco2e");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_delta_kgco2e(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "delta_kgco2e");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_percent_saving(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "percent_saving");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_percent_saving_unavailable_reason(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "percent_saving_unavailable_reason");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_delta_mode(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "delta_mode");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_change_attribution(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "change_attribution");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_attribution_reason(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "attribution_reason");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_report_set_id(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_comparison_hash(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "comparison_hash");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_diff_hash(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "diff_hash");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_coverage_alignment_count(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "coverage_alignment_count");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_omitted_baseline_scope_count(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "omitted_baseline_scope_count");
}
static inline yyjson_val *bc_ui_ComparisonSummary_get_omitted_alternative_scope_count(BcUi_ComparisonSummary view) {
  return yyjson_obj_get(view.value, "omitted_alternative_scope_count");
}
typedef struct { yyjson_val *value; } BcUi_ComparisonItemPage;
static inline BcStatus bc_ui_ComparisonItemPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_ComparisonItemPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "ComparisonItemPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcUi_ScenarioSubjectReview;
static inline BcStatus bc_ui_ScenarioSubjectReview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_ScenarioSubjectReview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "ScenarioSubjectReview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ui_ScenarioSubjectReview_get_review_revision(BcUi_ScenarioSubjectReview view) {
  return yyjson_obj_get(view.value, "review_revision");
}
static inline yyjson_val *bc_ui_ScenarioSubjectReview_get_review_decision(BcUi_ScenarioSubjectReview view) {
  return yyjson_obj_get(view.value, "review_decision");
}
static inline yyjson_val *bc_ui_ScenarioSubjectReview_get_current_head(BcUi_ScenarioSubjectReview view) {
  return yyjson_obj_get(view.value, "current_head");
}
typedef struct { yyjson_val *value; } BcUi_ScenarioSubjectPage;
static inline BcStatus bc_ui_ScenarioSubjectPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcUi_ScenarioSubjectPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ui", "ScenarioSubjectPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLifeRt_Root;
static inline BcStatus bc_whole_life_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLifeRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWholeLifeRt_PolicyConfigureRequest;
static inline BcStatus bc_whole_life_rt_PolicyConfigureRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLifeRt_PolicyConfigureRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life_rt", "PolicyConfigureRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_rt_PolicyConfigureRequest_get_policy(BcWholeLifeRt_PolicyConfigureRequest view) {
  return yyjson_obj_get(view.value, "policy");
}
static inline yyjson_val *bc_whole_life_rt_PolicyConfigureRequest_get_module_mappings(BcWholeLifeRt_PolicyConfigureRequest view) {
  return yyjson_obj_get(view.value, "module_mappings");
}
static inline yyjson_val *bc_whole_life_rt_PolicyConfigureRequest_get_review_resource(BcWholeLifeRt_PolicyConfigureRequest view) {
  return yyjson_obj_get(view.value, "review_resource");
}
static inline yyjson_val *bc_whole_life_rt_PolicyConfigureRequest_get_reason(BcWholeLifeRt_PolicyConfigureRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_whole_life_rt_PolicyConfigureRequest_get_energy_source_allocations(BcWholeLifeRt_PolicyConfigureRequest view) {
  return yyjson_obj_get(view.value, "energy_source_allocations");
}
typedef struct { yyjson_val *value; } BcWholeLifeRt_InputAcceptanceReview;
static inline BcStatus bc_whole_life_rt_InputAcceptanceReview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWholeLifeRt_InputAcceptanceReview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "whole_life_rt", "InputAcceptanceReview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_id(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_workspace_id(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_project_id(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_created_at(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_created_by(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_subject(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "subject");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_interpreted_value_hash(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "interpreted_value_hash");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_dependency_hashes(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "dependency_hashes");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_decision(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_actor(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "actor");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_operation(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "operation");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_reason(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_resource_revision(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "resource_revision");
}
static inline yyjson_val *bc_whole_life_rt_InputAcceptanceReview_get_content_hash(BcWholeLifeRt_InputAcceptanceReview view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcPolicyRt_Root;
static inline BcStatus bc_policy_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPolicyRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "policy_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcPolicyRt_PolicyBindingPage;
static inline BcStatus bc_policy_rt_PolicyBindingPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPolicyRt_PolicyBindingPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "policy_rt", "PolicyBindingPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcEpdRt_Root;
static inline BcStatus bc_epd_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcEpdRt_Source;
static inline BcStatus bc_epd_rt_Source_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_Source *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "Source", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_Source_get_artifact_id(BcEpdRt_Source view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_epd_rt_Source_get_content_hash(BcEpdRt_Source view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_epd_rt_Source_get_byte_length(BcEpdRt_Source view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_epd_rt_Source_get_media_type(BcEpdRt_Source view) {
  return yyjson_obj_get(view.value, "media_type");
}
typedef struct { yyjson_val *value; } BcEpdRt_ModuleBinding;
static inline BcStatus bc_epd_rt_ModuleBinding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_ModuleBinding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "ModuleBinding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_ModuleBinding_get_source_module(BcEpdRt_ModuleBinding view) {
  return yyjson_obj_get(view.value, "source_module");
}
static inline yyjson_val *bc_epd_rt_ModuleBinding_get_target_module_id(BcEpdRt_ModuleBinding view) {
  return yyjson_obj_get(view.value, "target_module_id");
}
typedef struct { yyjson_val *value; } BcEpdRt_ImpactBinding;
static inline BcStatus bc_epd_rt_ImpactBinding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_ImpactBinding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "ImpactBinding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_source_method(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "source_method");
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_source_method_version(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "source_method_version");
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_source_indicator(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "source_indicator");
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_source_unit(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "source_unit");
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_method_revision_id(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "method_revision_id");
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_indicator_id(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "indicator_id");
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_numerator_unit_id(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "numerator_unit_id");
}
static inline yyjson_val *bc_epd_rt_ImpactBinding_get_modules(BcEpdRt_ImpactBinding view) {
  return yyjson_obj_get(view.value, "modules");
}
typedef struct { yyjson_val *value; } BcEpdRt_ContextInput;
static inline BcStatus bc_epd_rt_ContextInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_ContextInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "ContextInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_import_kind(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "import_kind");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_source(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_profile_ref(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "profile_ref");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_product(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "product");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_declaration(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "declaration");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_evidence_refs(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_bindings(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "bindings");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_source_identity(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "source_identity");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_source_version(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "source_version");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_source_reference_unit(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "source_reference_unit");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_reference_flow_id(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "reference_flow_id");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_reference_flow_version(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "reference_flow_version");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_representativeness(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "representativeness");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_source_scenario(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "source_scenario");
}
static inline yyjson_val *bc_epd_rt_ContextInput_get_reason(BcEpdRt_ContextInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcEpdRt_Context;
static inline BcStatus bc_epd_rt_Context_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_Context *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "Context", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_Context_get_id(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_epd_rt_Context_get_workspace_id(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_epd_rt_Context_get_project_id(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_epd_rt_Context_get_created_at(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_epd_rt_Context_get_created_by(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_epd_rt_Context_get_import_kind(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "import_kind");
}
static inline yyjson_val *bc_epd_rt_Context_get_source(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_epd_rt_Context_get_profile_ref(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "profile_ref");
}
static inline yyjson_val *bc_epd_rt_Context_get_product(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "product");
}
static inline yyjson_val *bc_epd_rt_Context_get_declaration(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "declaration");
}
static inline yyjson_val *bc_epd_rt_Context_get_evidence_refs(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_epd_rt_Context_get_bindings(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "bindings");
}
static inline yyjson_val *bc_epd_rt_Context_get_source_identity(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "source_identity");
}
static inline yyjson_val *bc_epd_rt_Context_get_source_version(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "source_version");
}
static inline yyjson_val *bc_epd_rt_Context_get_source_reference_unit(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "source_reference_unit");
}
static inline yyjson_val *bc_epd_rt_Context_get_reference_flow_id(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "reference_flow_id");
}
static inline yyjson_val *bc_epd_rt_Context_get_reference_flow_version(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "reference_flow_version");
}
static inline yyjson_val *bc_epd_rt_Context_get_representativeness(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "representativeness");
}
static inline yyjson_val *bc_epd_rt_Context_get_source_scenario(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "source_scenario");
}
static inline yyjson_val *bc_epd_rt_Context_get_reason(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_rt_Context_get_evidence_review_refs(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "evidence_review_refs");
}
static inline yyjson_val *bc_epd_rt_Context_get_content_hash(BcEpdRt_Context view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcEpdRt_ReviewInput;
static inline BcStatus bc_epd_rt_ReviewInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_ReviewInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "ReviewInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_ReviewInput_get_decision(BcEpdRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_epd_rt_ReviewInput_get_expected_active_context_ref(BcEpdRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "expected_active_context_ref");
}
static inline yyjson_val *bc_epd_rt_ReviewInput_get_reason(BcEpdRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcEpdRt_Review;
static inline BcStatus bc_epd_rt_Review_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_Review *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "Review", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_Review_get_id(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_epd_rt_Review_get_workspace_id(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_epd_rt_Review_get_project_id(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_epd_rt_Review_get_created_at(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_epd_rt_Review_get_created_by(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_epd_rt_Review_get_context_ref(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "context_ref");
}
static inline yyjson_val *bc_epd_rt_Review_get_decision(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_epd_rt_Review_get_previous_review_ref(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "previous_review_ref");
}
static inline yyjson_val *bc_epd_rt_Review_get_expected_active_context_ref(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "expected_active_context_ref");
}
static inline yyjson_val *bc_epd_rt_Review_get_reason(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_rt_Review_get_content_hash(BcEpdRt_Review view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcEpdRt_ContextDetails;
static inline BcStatus bc_epd_rt_ContextDetails_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_ContextDetails *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "ContextDetails", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_ContextDetails_get_contract_version(BcEpdRt_ContextDetails view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_epd_rt_ContextDetails_get_context(BcEpdRt_ContextDetails view) {
  return yyjson_obj_get(view.value, "context");
}
static inline yyjson_val *bc_epd_rt_ContextDetails_get_review(BcEpdRt_ContextDetails view) {
  return yyjson_obj_get(view.value, "review");
}
static inline yyjson_val *bc_epd_rt_ContextDetails_get_active_context_ref(BcEpdRt_ContextDetails view) {
  return yyjson_obj_get(view.value, "active_context_ref");
}
static inline yyjson_val *bc_epd_rt_ContextDetails_get_review_etag(BcEpdRt_ContextDetails view) {
  return yyjson_obj_get(view.value, "review_etag");
}
static inline yyjson_val *bc_epd_rt_ContextDetails_get_normalization_available(BcEpdRt_ContextDetails view) {
  return yyjson_obj_get(view.value, "normalization_available");
}
typedef struct { yyjson_val *value; } BcEpdRt_ContextPage;
static inline BcStatus bc_epd_rt_ContextPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdRt_ContextPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_rt", "ContextPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_rt_ContextPage_get_items(BcEpdRt_ContextPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_epd_rt_ContextPage_get_next_cursor(BcEpdRt_ContextPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_Root;
static inline BcStatus bc_epd_set_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcEpdSetRt_DeclarationIdentity;
static inline BcStatus bc_epd_set_rt_DeclarationIdentity_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_DeclarationIdentity *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "DeclarationIdentity", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_DeclarationIdentity_get_program_operator_namespace(BcEpdSetRt_DeclarationIdentity view) {
  return yyjson_obj_get(view.value, "program_operator_namespace");
}
static inline yyjson_val *bc_epd_set_rt_DeclarationIdentity_get_program_document_id(BcEpdSetRt_DeclarationIdentity view) {
  return yyjson_obj_get(view.value, "program_document_id");
}
static inline yyjson_val *bc_epd_set_rt_DeclarationIdentity_get_version(BcEpdSetRt_DeclarationIdentity view) {
  return yyjson_obj_get(view.value, "version");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_Source;
static inline BcStatus bc_epd_set_rt_Source_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_Source *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "Source", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_Source_get_artifact_id(BcEpdSetRt_Source view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_epd_set_rt_Source_get_content_hash(BcEpdSetRt_Source view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_epd_set_rt_Source_get_byte_length(BcEpdSetRt_Source view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_epd_set_rt_Source_get_media_type(BcEpdSetRt_Source view) {
  return yyjson_obj_get(view.value, "media_type");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_Claim;
static inline BcStatus bc_epd_set_rt_Claim_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_Claim *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "Claim", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_Claim_get_product_ref(BcEpdSetRt_Claim view) {
  return yyjson_obj_get(view.value, "product_ref");
}
static inline yyjson_val *bc_epd_set_rt_Claim_get_impact_ref(BcEpdSetRt_Claim view) {
  return yyjson_obj_get(view.value, "impact_ref");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_Representation;
static inline BcStatus bc_epd_set_rt_Representation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_Representation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "Representation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_Representation_get_source(BcEpdSetRt_Representation view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_epd_set_rt_Representation_get_format(BcEpdSetRt_Representation view) {
  return yyjson_obj_get(view.value, "format");
}
static inline yyjson_val *bc_epd_set_rt_Representation_get_declaration_ref(BcEpdSetRt_Representation view) {
  return yyjson_obj_get(view.value, "declaration_ref");
}
static inline yyjson_val *bc_epd_set_rt_Representation_get_identity_evidence_refs(BcEpdSetRt_Representation view) {
  return yyjson_obj_get(view.value, "identity_evidence_refs");
}
static inline yyjson_val *bc_epd_set_rt_Representation_get_claims(BcEpdSetRt_Representation view) {
  return yyjson_obj_get(view.value, "claims");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_SourceSetInput;
static inline BcStatus bc_epd_set_rt_SourceSetInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_SourceSetInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "SourceSetInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_SourceSetInput_get_identity(BcEpdSetRt_SourceSetInput view) {
  return yyjson_obj_get(view.value, "identity");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetInput_get_representations(BcEpdSetRt_SourceSetInput view) {
  return yyjson_obj_get(view.value, "representations");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetInput_get_reason(BcEpdSetRt_SourceSetInput view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetInput_get_expected_previous_ref(BcEpdSetRt_SourceSetInput view) {
  return yyjson_obj_get(view.value, "expected_previous_ref");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_CellScope;
static inline BcStatus bc_epd_set_rt_CellScope_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_CellScope *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "CellScope", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_product_id(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "product_id");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_product_variant_id(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "product_variant_id");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_plant_id(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "plant_id");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_method(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "method");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_indicator_id(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "indicator_id");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_numerator_unit(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "numerator_unit");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_module_registry_revision_id(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "module_registry_revision_id");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_covered_module_ids(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "covered_module_ids");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_source_scenario_id(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "source_scenario_id");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_representativeness(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "representativeness");
}
static inline yyjson_val *bc_epd_set_rt_CellScope_get_reference_basis_hash(BcEpdSetRt_CellScope view) {
  return yyjson_obj_get(view.value, "reference_basis_hash");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_CellObservation;
static inline BcStatus bc_epd_set_rt_CellObservation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_CellObservation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "CellObservation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_CellObservation_get_representation_index(BcEpdSetRt_CellObservation view) {
  return yyjson_obj_get(view.value, "representation_index");
}
static inline yyjson_val *bc_epd_set_rt_CellObservation_get_product_ref(BcEpdSetRt_CellObservation view) {
  return yyjson_obj_get(view.value, "product_ref");
}
static inline yyjson_val *bc_epd_set_rt_CellObservation_get_impact_ref(BcEpdSetRt_CellObservation view) {
  return yyjson_obj_get(view.value, "impact_ref");
}
static inline yyjson_val *bc_epd_set_rt_CellObservation_get_declaration_state(BcEpdSetRt_CellObservation view) {
  return yyjson_obj_get(view.value, "declaration_state");
}
static inline yyjson_val *bc_epd_set_rt_CellObservation_get_value(BcEpdSetRt_CellObservation view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_epd_set_rt_CellObservation_get_evidence_refs(BcEpdSetRt_CellObservation view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_Cell;
static inline BcStatus bc_epd_set_rt_Cell_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_Cell *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "Cell", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_Cell_get_cell_key(BcEpdSetRt_Cell view) {
  return yyjson_obj_get(view.value, "cell_key");
}
static inline yyjson_val *bc_epd_set_rt_Cell_get_scope(BcEpdSetRt_Cell view) {
  return yyjson_obj_get(view.value, "scope");
}
static inline yyjson_val *bc_epd_set_rt_Cell_get_state(BcEpdSetRt_Cell view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_epd_set_rt_Cell_get_observations(BcEpdSetRt_Cell view) {
  return yyjson_obj_get(view.value, "observations");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_SourceSet;
static inline BcStatus bc_epd_set_rt_SourceSet_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_SourceSet *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "SourceSet", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_id(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_workspace_id(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_project_id(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_created_at(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_created_by(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_identity(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "identity");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_representations(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "representations");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_reason(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_previous_ref(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "previous_ref");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_identity_key(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "identity_key");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_cells(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "cells");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_evidence_review_refs(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "evidence_review_refs");
}
static inline yyjson_val *bc_epd_set_rt_SourceSet_get_content_hash(BcEpdSetRt_SourceSet view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_CellDecision;
static inline BcStatus bc_epd_set_rt_CellDecision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_CellDecision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "CellDecision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_CellDecision_get_cell_key(BcEpdSetRt_CellDecision view) {
  return yyjson_obj_get(view.value, "cell_key");
}
static inline yyjson_val *bc_epd_set_rt_CellDecision_get_decision(BcEpdSetRt_CellDecision view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_epd_set_rt_CellDecision_get_selected_observation_ref(BcEpdSetRt_CellDecision view) {
  return yyjson_obj_get(view.value, "selected_observation_ref");
}
static inline yyjson_val *bc_epd_set_rt_CellDecision_get_evidence_refs(BcEpdSetRt_CellDecision view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_epd_set_rt_CellDecision_get_reason(BcEpdSetRt_CellDecision view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_SourceSetReviewInput;
static inline BcStatus bc_epd_set_rt_SourceSetReviewInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_SourceSetReviewInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "SourceSetReviewInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReviewInput_get_decision(BcEpdSetRt_SourceSetReviewInput view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReviewInput_get_cell_decisions(BcEpdSetRt_SourceSetReviewInput view) {
  return yyjson_obj_get(view.value, "cell_decisions");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReviewInput_get_reason(BcEpdSetRt_SourceSetReviewInput view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReviewInput_get_expected_source_set_ref(BcEpdSetRt_SourceSetReviewInput view) {
  return yyjson_obj_get(view.value, "expected_source_set_ref");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_SourceSetReview;
static inline BcStatus bc_epd_set_rt_SourceSetReview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_SourceSetReview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "SourceSetReview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_id(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_workspace_id(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_project_id(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_created_at(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_created_by(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_decision(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_cell_decisions(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "cell_decisions");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_reason(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_source_set_ref(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "source_set_ref");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_identity_key(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "identity_key");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_previous_review_ref(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "previous_review_ref");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_evidence_review_refs(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "evidence_review_refs");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetReview_get_content_hash(BcEpdSetRt_SourceSetReview view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_ProgrammeStatusInput;
static inline BcStatus bc_epd_set_rt_ProgrammeStatusInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_ProgrammeStatusInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "ProgrammeStatusInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_status(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_checked_at(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "checked_at");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_authority_basis(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "authority_basis");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_programme_uri(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "programme_uri");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_evidence_refs(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_reason(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_expected_previous_ref(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "expected_previous_ref");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatusInput_get_expected_source_set_ref(BcEpdSetRt_ProgrammeStatusInput view) {
  return yyjson_obj_get(view.value, "expected_source_set_ref");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_ProgrammeStatus;
static inline BcStatus bc_epd_set_rt_ProgrammeStatus_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_ProgrammeStatus *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "ProgrammeStatus", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_id(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_workspace_id(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_project_id(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_created_at(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_created_by(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_status(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_checked_at(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "checked_at");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_authority_basis(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "authority_basis");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_programme_uri(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "programme_uri");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_evidence_refs(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "evidence_refs");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_reason(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_identity(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "identity");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_identity_key(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "identity_key");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_source_set_ref(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "source_set_ref");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_previous_ref(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "previous_ref");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_evidence_review_refs(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "evidence_review_refs");
}
static inline yyjson_val *bc_epd_set_rt_ProgrammeStatus_get_content_hash(BcEpdSetRt_ProgrammeStatus view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_SourceSetDetails;
static inline BcStatus bc_epd_set_rt_SourceSetDetails_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_SourceSetDetails *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "SourceSetDetails", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_contract_version(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_source_set(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "source_set");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_review(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "review");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_programme_status(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "programme_status");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_current_source_set_ref(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "current_source_set_ref");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_review_etag(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "review_etag");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_programme_etag(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "programme_etag");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetDetails_get_available_for_new_numeric_use(BcEpdSetRt_SourceSetDetails view) {
  return yyjson_obj_get(view.value, "available_for_new_numeric_use");
}
typedef struct { yyjson_val *value; } BcEpdSetRt_SourceSetPage;
static inline BcStatus bc_epd_set_rt_SourceSetPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEpdSetRt_SourceSetPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "epd_set_rt", "SourceSetPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_epd_set_rt_SourceSetPage_get_items(BcEpdSetRt_SourceSetPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_epd_set_rt_SourceSetPage_get_next_cursor(BcEpdSetRt_SourceSetPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcIfcRt_Root;
static inline BcStatus bc_ifc_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcIfcRt_Input;
static inline BcStatus bc_ifc_rt_Input_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_Input *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "Input", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_Input_get_expected_project_revision(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "expected_project_revision");
}
static inline yyjson_val *bc_ifc_rt_Input_get_source_dataset_revision(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "source_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_Input_get_model_revision(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_ifc_rt_Input_get_source_material_use_revision(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "source_material_use_revision");
}
static inline yyjson_val *bc_ifc_rt_Input_get_selected_quantity_revision(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "selected_quantity_revision");
}
static inline yyjson_val *bc_ifc_rt_Input_get_expected_quantity_resource_revision(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "expected_quantity_resource_revision");
}
static inline yyjson_val *bc_ifc_rt_Input_get_inclusion(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "inclusion");
}
static inline yyjson_val *bc_ifc_rt_Input_get_quantity_acceptance(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "quantity_acceptance");
}
static inline yyjson_val *bc_ifc_rt_Input_get_reason(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_ifc_rt_Input_get_exclusion_reason(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "exclusion_reason");
}
static inline yyjson_val *bc_ifc_rt_Input_get_scope_rule_id(BcIfcRt_Input view) {
  return yyjson_obj_get(view.value, "scope_rule_id");
}
typedef struct { yyjson_val *value; } BcIfcRt_Receipt;
static inline BcStatus bc_ifc_rt_Receipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_Receipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "Receipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_id(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_workspace_id(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_project_id(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_created_at(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_created_by(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_source_project_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_project_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_source_dataset_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_model_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_source_material_use_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_material_use_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_source_quantity_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_quantity_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_inclusion(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "inclusion");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_quantity_acceptance(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "quantity_acceptance");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_reason(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_exclusion_reason(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "exclusion_reason");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_scope_rule_id(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "scope_rule_id");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_material_use_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_quantity_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_quantity_selection_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "quantity_selection_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_quantity_review_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "quantity_review_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_previous_quantity_resource_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "previous_quantity_resource_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_quantity_resource_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "quantity_resource_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_dataset_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_project_revision(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_source_artifacts(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_ifc_rt_Receipt_get_content_hash(BcIfcRt_Receipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcIfcRt_ReplacementImportOptions;
static inline BcStatus bc_ifc_rt_ReplacementImportOptions_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_ReplacementImportOptions *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "ReplacementImportOptions", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_ReplacementImportOptions_get_expected_project_revision(BcIfcRt_ReplacementImportOptions view) {
  return yyjson_obj_get(view.value, "expected_project_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementImportOptions_get_previous_model_revision(BcIfcRt_ReplacementImportOptions view) {
  return yyjson_obj_get(view.value, "previous_model_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementImportOptions_get_external_processing(BcIfcRt_ReplacementImportOptions view) {
  return yyjson_obj_get(view.value, "external_processing");
}
static inline yyjson_val *bc_ifc_rt_ReplacementImportOptions_get_reason(BcIfcRt_ReplacementImportOptions view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcIfcRt_ReplacementPreviewInput;
static inline BcStatus bc_ifc_rt_ReplacementPreviewInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_ReplacementPreviewInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "ReplacementPreviewInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreviewInput_get_import_id(BcIfcRt_ReplacementPreviewInput view) {
  return yyjson_obj_get(view.value, "import_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreviewInput_get_expected_project_revision(BcIfcRt_ReplacementPreviewInput view) {
  return yyjson_obj_get(view.value, "expected_project_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreviewInput_get_prepared_dataset_revision(BcIfcRt_ReplacementPreviewInput view) {
  return yyjson_obj_get(view.value, "prepared_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreviewInput_get_previous_model_revision(BcIfcRt_ReplacementPreviewInput view) {
  return yyjson_obj_get(view.value, "previous_model_revision");
}
typedef struct { yyjson_val *value; } BcIfcRt_ReplacementPreview;
static inline BcStatus bc_ifc_rt_ReplacementPreview_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_ReplacementPreview *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "ReplacementPreview", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_id(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_workspace_id(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_created_at(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_created_by(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_project_id(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_source_project_revision(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "source_project_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_previous_model_revision(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "previous_model_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_previous_dataset_revision(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "previous_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_prepared_dataset_revision(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "prepared_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_new_model_revision(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "new_model_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_import_id(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "import_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_source_artifacts(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_active_roots_hash(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "active_roots_hash");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_active_roots(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "active_roots");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_changes(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "changes");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_counts(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "counts");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_issues(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "issues");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_expires_at(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_ifc_rt_ReplacementPreview_get_preview_hash(BcIfcRt_ReplacementPreview view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
typedef struct { yyjson_val *value; } BcIfcRt_IdentityMappingInput;
static inline BcStatus bc_ifc_rt_IdentityMappingInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_IdentityMappingInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "IdentityMappingInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingInput_get_preview_hash(BcIfcRt_IdentityMappingInput view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingInput_get_previous_mapping_revision(BcIfcRt_IdentityMappingInput view) {
  return yyjson_obj_get(view.value, "previous_mapping_revision");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingInput_get_groups(BcIfcRt_IdentityMappingInput view) {
  return yyjson_obj_get(view.value, "groups");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingInput_get_reason(BcIfcRt_IdentityMappingInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcIfcRt_IdentityMappingRevision;
static inline BcStatus bc_ifc_rt_IdentityMappingRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_IdentityMappingRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "IdentityMappingRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_id(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_workspace_id(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_created_at(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_created_by(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_project_id(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_preview_revision(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "preview_revision");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_previous_revision(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "previous_revision");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_status(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "status");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_groups(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "groups");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_material_uses(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "material_uses");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_quantity_selections(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "quantity_selections");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_mapping_rules(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "mapping_rules");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_resource_replacements(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "resource_replacements");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_partition_proofs(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "partition_proofs");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_transfers(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "transfers");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_evidence(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_required_evidence_hashes(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "required_evidence_hashes");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_required_transfer_subject_hashes(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "required_transfer_subject_hashes");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_accepted_evidence_hashes(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "accepted_evidence_hashes");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_accepted_transfer_subject_hashes(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "accepted_transfer_subject_hashes");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_confirmed_by(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "confirmed_by");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_confirmed_at(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "confirmed_at");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_reason(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_ifc_rt_IdentityMappingRevision_get_content_hash(BcIfcRt_IdentityMappingRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcIfcRt_MappingConfirmInput;
static inline BcStatus bc_ifc_rt_MappingConfirmInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_MappingConfirmInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "MappingConfirmInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_MappingConfirmInput_get_content_hash(BcIfcRt_MappingConfirmInput view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_ifc_rt_MappingConfirmInput_get_decision(BcIfcRt_MappingConfirmInput view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_ifc_rt_MappingConfirmInput_get_accepted_evidence_hashes(BcIfcRt_MappingConfirmInput view) {
  return yyjson_obj_get(view.value, "accepted_evidence_hashes");
}
static inline yyjson_val *bc_ifc_rt_MappingConfirmInput_get_accepted_transfer_subject_hashes(BcIfcRt_MappingConfirmInput view) {
  return yyjson_obj_get(view.value, "accepted_transfer_subject_hashes");
}
static inline yyjson_val *bc_ifc_rt_MappingConfirmInput_get_reason(BcIfcRt_MappingConfirmInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcIfcRt_ReplacementCommitInput;
static inline BcStatus bc_ifc_rt_ReplacementCommitInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_ReplacementCommitInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "ReplacementCommitInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_ReplacementCommitInput_get_preview_hash(BcIfcRt_ReplacementCommitInput view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_ifc_rt_ReplacementCommitInput_get_confirmed_mapping_revision(BcIfcRt_ReplacementCommitInput view) {
  return yyjson_obj_get(view.value, "confirmed_mapping_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementCommitInput_get_discard_unmapped_bindings(BcIfcRt_ReplacementCommitInput view) {
  return yyjson_obj_get(view.value, "discard_unmapped_bindings");
}
static inline yyjson_val *bc_ifc_rt_ReplacementCommitInput_get_retire_resource_revisions(BcIfcRt_ReplacementCommitInput view) {
  return yyjson_obj_get(view.value, "retire_resource_revisions");
}
static inline yyjson_val *bc_ifc_rt_ReplacementCommitInput_get_acknowledged_issue_codes(BcIfcRt_ReplacementCommitInput view) {
  return yyjson_obj_get(view.value, "acknowledged_issue_codes");
}
static inline yyjson_val *bc_ifc_rt_ReplacementCommitInput_get_reason(BcIfcRt_ReplacementCommitInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcIfcRt_ReplacementReceipt;
static inline BcStatus bc_ifc_rt_ReplacementReceipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_ReplacementReceipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "ReplacementReceipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_id(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_workspace_id(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_created_at(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_created_by(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_project_id(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_import_id(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "import_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_job_id(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "job_id");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_preview_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "preview_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_confirmed_mapping_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "confirmed_mapping_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_source_project_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "source_project_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_previous_model_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "previous_model_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_previous_dataset_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "previous_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_project_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_model_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_dataset_revision(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_resource_revisions(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_retired_roots(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "retired_roots");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_material_use_revisions(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "material_use_revisions");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_quantity_revisions(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "quantity_revisions");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_mapping_revisions(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "mapping_revisions");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_review_revisions(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "review_revisions");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_source_artifacts(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_ifc_rt_ReplacementReceipt_get_content_hash(BcIfcRt_ReplacementReceipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcIfcRt_QuantityDerivationProof;
static inline BcStatus bc_ifc_rt_QuantityDerivationProof_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_QuantityDerivationProof *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "QuantityDerivationProof", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_id(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_workspace_id(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_project_id(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_import_id(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "import_id");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_created_at(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_created_by(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_content_hash(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_quantity(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_material_use_revision(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_element_revision(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "element_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_model_revision(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_source_artifact(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "source_artifact");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_evidence_revisions(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "evidence_revisions");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_source_step_ids(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "source_step_ids");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_basis(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "basis");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_measurement_kind(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "measurement_kind");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_source_inputs(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "source_inputs");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_derivation(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "derivation");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_geometry_quality(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "geometry_quality");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_geometry_settings(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "geometry_settings");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_opening_step_ids(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "opening_step_ids");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_component(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "component");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_material_binding(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "material_binding");
}
static inline yyjson_val *bc_ifc_rt_QuantityDerivationProof_get_issues(BcIfcRt_QuantityDerivationProof view) {
  return yyjson_obj_get(view.value, "issues");
}
typedef struct { yyjson_val *value; } BcIfcRt_QuantityInterpretationInput;
static inline BcStatus bc_ifc_rt_QuantityInterpretationInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_QuantityInterpretationInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "QuantityInterpretationInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_expected_project_revision(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "expected_project_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_source_dataset_revision(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "source_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_model_revision(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_source_material_use_revision(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "source_material_use_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_selected_quantity_revision(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "selected_quantity_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_expected_quantity_resource_revision(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "expected_quantity_resource_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_inclusion(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "inclusion");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_quantity_acceptance(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "quantity_acceptance");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_reason(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_exclusion_reason(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "exclusion_reason");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_scope_rule_id(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "scope_rule_id");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_quantity_derivation_revision(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "quantity_derivation_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationInput_get_accepted_measurement_semantics(BcIfcRt_QuantityInterpretationInput view) {
  return yyjson_obj_get(view.value, "accepted_measurement_semantics");
}
typedef struct { yyjson_val *value; } BcIfcRt_QuantityInterpretationReceipt;
static inline BcStatus bc_ifc_rt_QuantityInterpretationReceipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcIfcRt_QuantityInterpretationReceipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "ifc_rt", "QuantityInterpretationReceipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_id(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_workspace_id(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_project_id(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_created_at(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_created_by(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_source_project_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "source_project_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_source_dataset_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "source_dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_model_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_source_material_use_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "source_material_use_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_source_quantity_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "source_quantity_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_inclusion(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "inclusion");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_quantity_acceptance(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "quantity_acceptance");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_reason(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_exclusion_reason(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "exclusion_reason");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_scope_rule_id(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "scope_rule_id");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_material_use_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_quantity_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_quantity_selection_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "quantity_selection_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_quantity_review_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "quantity_review_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_previous_quantity_resource_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "previous_quantity_resource_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_quantity_resource_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "quantity_resource_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_dataset_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "dataset_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_project_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_source_artifacts(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_content_hash(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_quantity_derivation_revision(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "quantity_derivation_revision");
}
static inline yyjson_val *bc_ifc_rt_QuantityInterpretationReceipt_get_accepted_measurement_semantics(BcIfcRt_QuantityInterpretationReceipt view) {
  return yyjson_obj_get(view.value, "accepted_measurement_semantics");
}
typedef struct { yyjson_val *value; } BcInventoryRt_Root;
static inline BcStatus bc_inventory_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcInventoryRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "inventory_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcInventoryRt_SourcePin;
static inline BcStatus bc_inventory_rt_SourcePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcInventoryRt_SourcePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "inventory_rt", "SourcePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_inventory_rt_SourcePin_get_namespace(BcInventoryRt_SourcePin view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_inventory_rt_SourcePin_get_definition(BcInventoryRt_SourcePin view) {
  return yyjson_obj_get(view.value, "definition");
}
static inline yyjson_val *bc_inventory_rt_SourcePin_get_revision(BcInventoryRt_SourcePin view) {
  return yyjson_obj_get(view.value, "revision");
}
typedef struct { yyjson_val *value; } BcInventoryRt_Declaration;
static inline BcStatus bc_inventory_rt_Declaration_decode(BcSchemaRegistry *registry, yyjson_val *value, BcInventoryRt_Declaration *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "inventory_rt", "Declaration", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_inventory_rt_Declaration_get_format(BcInventoryRt_Declaration view) {
  return yyjson_obj_get(view.value, "format");
}
static inline yyjson_val *bc_inventory_rt_Declaration_get_workspace_id(BcInventoryRt_Declaration view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_inventory_rt_Declaration_get_project_id(BcInventoryRt_Declaration view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_inventory_rt_Declaration_get_profile_revision(BcInventoryRt_Declaration view) {
  return yyjson_obj_get(view.value, "profile_revision");
}
static inline yyjson_val *bc_inventory_rt_Declaration_get_assessment_scope_revision(BcInventoryRt_Declaration view) {
  return yyjson_obj_get(view.value, "assessment_scope_revision");
}
static inline yyjson_val *bc_inventory_rt_Declaration_get_categories(BcInventoryRt_Declaration view) {
  return yyjson_obj_get(view.value, "categories");
}
typedef struct { yyjson_val *value; } BcInventoryRt_Input;
static inline BcStatus bc_inventory_rt_Input_decode(BcSchemaRegistry *registry, yyjson_val *value, BcInventoryRt_Input *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "inventory_rt", "Input", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_inventory_rt_Input_get_expected_project_revision(BcInventoryRt_Input view) {
  return yyjson_obj_get(view.value, "expected_project_revision");
}
static inline yyjson_val *bc_inventory_rt_Input_get_declaration(BcInventoryRt_Input view) {
  return yyjson_obj_get(view.value, "declaration");
}
static inline yyjson_val *bc_inventory_rt_Input_get_reason(BcInventoryRt_Input view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcInventoryRt_Receipt;
static inline BcStatus bc_inventory_rt_Receipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcInventoryRt_Receipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "inventory_rt", "Receipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_id(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_workspace_id(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_project_id(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_created_at(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_created_by(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_source_project_revision(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_project_revision");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_source(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_evidence_revision(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "evidence_revision");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_catalog_resource_revision(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "catalog_resource_revision");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_project_revision(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_reason(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_inventory_rt_Receipt_get_content_hash(BcInventoryRt_Receipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcSourceRt_Root;
static inline BcStatus bc_source_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcSourceRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "source_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcSourceRt_Metadata;
static inline BcStatus bc_source_rt_Metadata_decode(BcSchemaRegistry *registry, yyjson_val *value, BcSourceRt_Metadata *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "source_rt", "Metadata", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_source_rt_Metadata_get_format(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "format");
}
static inline yyjson_val *bc_source_rt_Metadata_get_engine_revision(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "engine_revision");
}
static inline yyjson_val *bc_source_rt_Metadata_get_network_policy_revision(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "network_policy_revision");
}
static inline yyjson_val *bc_source_rt_Metadata_get_libcurl_version(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "libcurl_version");
}
static inline yyjson_val *bc_source_rt_Metadata_get_requested_url(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "requested_url");
}
static inline yyjson_val *bc_source_rt_Metadata_get_final_url(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "final_url");
}
static inline yyjson_val *bc_source_rt_Metadata_get_retrieved_at(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "retrieved_at");
}
static inline yyjson_val *bc_source_rt_Metadata_get_media_type(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_source_rt_Metadata_get_content_type(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "content_type");
}
static inline yyjson_val *bc_source_rt_Metadata_get_sha256(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "sha256");
}
static inline yyjson_val *bc_source_rt_Metadata_get_byte_length(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_source_rt_Metadata_get_hops(BcSourceRt_Metadata view) {
  return yyjson_obj_get(view.value, "hops");
}
typedef struct { yyjson_val *value; } BcSourceRt_Receipt;
static inline BcStatus bc_source_rt_Receipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcSourceRt_Receipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "source_rt", "Receipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_source_rt_Receipt_get_id(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_source_rt_Receipt_get_workspace_id(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_source_rt_Receipt_get_project_id(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_source_rt_Receipt_get_created_at(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_source_rt_Receipt_get_created_by(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_source_rt_Receipt_get_source_document_id(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_document_id");
}
static inline yyjson_val *bc_source_rt_Receipt_get_source_content_hash(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "source_content_hash");
}
static inline yyjson_val *bc_source_rt_Receipt_get_retrieval(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "retrieval");
}
static inline yyjson_val *bc_source_rt_Receipt_get_content_hash(BcSourceRt_Receipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcSourceRt_Capabilities;
static inline BcStatus bc_source_rt_Capabilities_decode(BcSchemaRegistry *registry, yyjson_val *value, BcSourceRt_Capabilities *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "source_rt", "Capabilities", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_source_rt_Capabilities_get_available(BcSourceRt_Capabilities view) {
  return yyjson_obj_get(view.value, "available");
}
static inline yyjson_val *bc_source_rt_Capabilities_get_max_source_bytes(BcSourceRt_Capabilities view) {
  return yyjson_obj_get(view.value, "max_source_bytes");
}
static inline yyjson_val *bc_source_rt_Capabilities_get_max_redirects(BcSourceRt_Capabilities view) {
  return yyjson_obj_get(view.value, "max_redirects");
}
static inline yyjson_val *bc_source_rt_Capabilities_get_protocols(BcSourceRt_Capabilities view) {
  return yyjson_obj_get(view.value, "protocols");
}
typedef struct { yyjson_val *value; } BcExportRt_Root;
static inline BcStatus bc_export_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcExportRt_SnapshotPin;
static inline BcStatus bc_export_rt_SnapshotPin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_SnapshotPin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "SnapshotPin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_namespace(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_id(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_input_hash(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_result_hash(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_artifact_sha256(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "artifact_sha256");
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_calculation_job_id(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "calculation_job_id");
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_job_payload_sha256(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "job_payload_sha256");
}
static inline yyjson_val *bc_export_rt_SnapshotPin_get_index(BcExportRt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "index");
}
typedef struct { yyjson_val *value; } BcExportRt_SourcePin;
static inline BcStatus bc_export_rt_SourcePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_SourcePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "SourcePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_export_rt_SourcePin_get_artifact_id(BcExportRt_SourcePin view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_export_rt_SourcePin_get_content_hash(BcExportRt_SourcePin view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcExportRt_Receipt;
static inline BcStatus bc_export_rt_Receipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_Receipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "Receipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcExportRt_EpdCapture;
static inline BcStatus bc_export_rt_EpdCapture_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_EpdCapture *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "EpdCapture", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_id(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_workspace_id(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_project_id(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_created_at(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_created_by(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_capture_version(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "capture_version");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_declaration_refs(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "declaration_refs");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_facts(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "facts");
}
static inline yyjson_val *bc_export_rt_EpdCapture_get_content_hash(BcExportRt_EpdCapture view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcExportRt_Document;
static inline BcStatus bc_export_rt_Document_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_Document *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "Document", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_export_rt_Document_get_format(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "format");
}
static inline yyjson_val *bc_export_rt_Document_get_id(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_export_rt_Document_get_workspace_id(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_export_rt_Document_get_project_id(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_export_rt_Document_get_created_at(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_export_rt_Document_get_created_by(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_export_rt_Document_get_snapshot(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_export_rt_Document_get_authority_scope(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "authority_scope");
}
static inline yyjson_val *bc_export_rt_Document_get_capture_state(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "capture_state");
}
static inline yyjson_val *bc_export_rt_Document_get_receipts(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "receipts");
}
static inline yyjson_val *bc_export_rt_Document_get_source_pins(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "source_pins");
}
static inline yyjson_val *bc_export_rt_Document_get_receipt_capacity_profile(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "receipt_capacity_profile");
}
static inline yyjson_val *bc_export_rt_Document_get_content_hash(BcExportRt_Document view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcExportRt_Export;
static inline BcStatus bc_export_rt_Export_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_Export *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "Export", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_export_rt_Export_get_format(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "format");
}
static inline yyjson_val *bc_export_rt_Export_get_id(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_export_rt_Export_get_workspace_id(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_export_rt_Export_get_project_id(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_export_rt_Export_get_created_at(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_export_rt_Export_get_created_by(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_export_rt_Export_get_snapshot(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_export_rt_Export_get_authority_scope(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "authority_scope");
}
static inline yyjson_val *bc_export_rt_Export_get_capture_state(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "capture_state");
}
static inline yyjson_val *bc_export_rt_Export_get_receipts(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "receipts");
}
static inline yyjson_val *bc_export_rt_Export_get_source_pins(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "source_pins");
}
static inline yyjson_val *bc_export_rt_Export_get_receipt_capacity_profile(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "receipt_capacity_profile");
}
static inline yyjson_val *bc_export_rt_Export_get_document_revision(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "document_revision");
}
static inline yyjson_val *bc_export_rt_Export_get_source_distribution(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "source_distribution");
}
static inline yyjson_val *bc_export_rt_Export_get_complete_captured_records(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "complete_captured_records");
}
static inline yyjson_val *bc_export_rt_Export_get_limitations(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "limitations");
}
static inline yyjson_val *bc_export_rt_Export_get_content_hash(BcExportRt_Export view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcExportRt_ArtifactRef;
static inline BcStatus bc_export_rt_ArtifactRef_decode(BcSchemaRegistry *registry, yyjson_val *value, BcExportRt_ArtifactRef *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "export_rt", "ArtifactRef", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_artifact_id(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_sha256(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "sha256");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_byte_length(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_media_type(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_document_revision(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "document_revision");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_export_hash(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "export_hash");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_complete_captured_records(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "complete_captured_records");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_receipt_disclosure(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "receipt_disclosure");
}
static inline yyjson_val *bc_export_rt_ArtifactRef_get_download_url(BcExportRt_ArtifactRef view) {
  return yyjson_obj_get(view.value, "download_url");
}
typedef struct { yyjson_val *value; } BcPhysicalRt_Root;
static inline BcStatus bc_physical_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcPhysicalRt_PhysicalPreviewIndex;
static inline BcStatus bc_physical_rt_PhysicalPreviewIndex_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_PhysicalPreviewIndex *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "PhysicalPreviewIndex", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_id(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_workspace_id(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_project_id(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_created_at(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_created_by(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_preview_revision(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "preview_revision");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_preview_hash(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "preview_hash");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_project_revision(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_methodology_profile_revision(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_base_scenario_revision(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "base_scenario_revision");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_source_snapshot_refs(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "source_snapshot_refs");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_expires_at(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "expires_at");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_flow_count(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "flow_count");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_source_line_count(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "source_line_count");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_flow_choices_hash(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "flow_choices_hash");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_source_line_choices_hash(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "source_line_choices_hash");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewIndex_get_content_hash(BcPhysicalRt_PhysicalPreviewIndex view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcPhysicalRt_PhysicalFlowChoice;
static inline BcStatus bc_physical_rt_PhysicalFlowChoice_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_PhysicalFlowChoice *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "PhysicalFlowChoice", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_physical_rt_PhysicalFlowChoice_get_flow_revision(BcPhysicalRt_PhysicalFlowChoice view) {
  return yyjson_obj_get(view.value, "flow_revision");
}
static inline yyjson_val *bc_physical_rt_PhysicalFlowChoice_get_flow(BcPhysicalRt_PhysicalFlowChoice view) {
  return yyjson_obj_get(view.value, "flow");
}
static inline yyjson_val *bc_physical_rt_PhysicalFlowChoice_get_event(BcPhysicalRt_PhysicalFlowChoice view) {
  return yyjson_obj_get(view.value, "event");
}
static inline yyjson_val *bc_physical_rt_PhysicalFlowChoice_get_report_set_ids(BcPhysicalRt_PhysicalFlowChoice view) {
  return yyjson_obj_get(view.value, "report_set_ids");
}
static inline yyjson_val *bc_physical_rt_PhysicalFlowChoice_get_factor_observation_refs(BcPhysicalRt_PhysicalFlowChoice view) {
  return yyjson_obj_get(view.value, "factor_observation_refs");
}
typedef struct { yyjson_val *value; } BcPhysicalRt_PhysicalSourceLineChoice;
static inline BcStatus bc_physical_rt_PhysicalSourceLineChoice_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_PhysicalSourceLineChoice *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "PhysicalSourceLineChoice", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_physical_rt_PhysicalSourceLineChoice_get_line_revision(BcPhysicalRt_PhysicalSourceLineChoice view) {
  return yyjson_obj_get(view.value, "line_revision");
}
static inline yyjson_val *bc_physical_rt_PhysicalSourceLineChoice_get_line(BcPhysicalRt_PhysicalSourceLineChoice view) {
  return yyjson_obj_get(view.value, "line");
}
static inline yyjson_val *bc_physical_rt_PhysicalSourceLineChoice_get_flow(BcPhysicalRt_PhysicalSourceLineChoice view) {
  return yyjson_obj_get(view.value, "flow");
}
static inline yyjson_val *bc_physical_rt_PhysicalSourceLineChoice_get_event(BcPhysicalRt_PhysicalSourceLineChoice view) {
  return yyjson_obj_get(view.value, "event");
}
static inline yyjson_val *bc_physical_rt_PhysicalSourceLineChoice_get_snapshot_index_revision(BcPhysicalRt_PhysicalSourceLineChoice view) {
  return yyjson_obj_get(view.value, "snapshot_index_revision");
}
typedef struct { yyjson_val *value; } BcPhysicalRt_PhysicalRecordPage;
static inline BcStatus bc_physical_rt_PhysicalRecordPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_PhysicalRecordPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "PhysicalRecordPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcPhysicalRt_PhysicalPreviewDocument;
static inline BcStatus bc_physical_rt_PhysicalPreviewDocument_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_PhysicalPreviewDocument *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "PhysicalPreviewDocument", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_id(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_workspace_id(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_project_id(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_created_at(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_created_by(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_index(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "index");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_flows(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "flows");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_source_lines(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "source_lines");
}
static inline yyjson_val *bc_physical_rt_PhysicalPreviewDocument_get_content_hash(BcPhysicalRt_PhysicalPreviewDocument view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcPhysicalRt_PhysicalLifecycleResourceWrite;
static inline BcStatus bc_physical_rt_PhysicalLifecycleResourceWrite_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_PhysicalLifecycleResourceWrite *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "PhysicalLifecycleResourceWrite", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_physical_rt_PhysicalLifecycleResourceWrite_get_resource_write(BcPhysicalRt_PhysicalLifecycleResourceWrite view) {
  return yyjson_obj_get(view.value, "resource_write");
}
static inline yyjson_val *bc_physical_rt_PhysicalLifecycleResourceWrite_get_preview_revision(BcPhysicalRt_PhysicalLifecycleResourceWrite view) {
  return yyjson_obj_get(view.value, "preview_revision");
}
static inline yyjson_val *bc_physical_rt_PhysicalLifecycleResourceWrite_get_source_line_choices(BcPhysicalRt_PhysicalLifecycleResourceWrite view) {
  return yyjson_obj_get(view.value, "source_line_choices");
}
typedef struct { yyjson_val *value; } BcPhysicalRt_TransportAllocationViewIndex;
static inline BcStatus bc_physical_rt_TransportAllocationViewIndex_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_TransportAllocationViewIndex *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "TransportAllocationViewIndex", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcPhysicalRt_TransportAllocationViewDocument;
static inline BcStatus bc_physical_rt_TransportAllocationViewDocument_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_TransportAllocationViewDocument *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "TransportAllocationViewDocument", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_physical_rt_TransportAllocationViewDocument_get_id(BcPhysicalRt_TransportAllocationViewDocument view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_physical_rt_TransportAllocationViewDocument_get_workspace_id(BcPhysicalRt_TransportAllocationViewDocument view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_physical_rt_TransportAllocationViewDocument_get_project_id(BcPhysicalRt_TransportAllocationViewDocument view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_physical_rt_TransportAllocationViewDocument_get_index(BcPhysicalRt_TransportAllocationViewDocument view) {
  return yyjson_obj_get(view.value, "index");
}
static inline yyjson_val *bc_physical_rt_TransportAllocationViewDocument_get_rows(BcPhysicalRt_TransportAllocationViewDocument view) {
  return yyjson_obj_get(view.value, "rows");
}
static inline yyjson_val *bc_physical_rt_TransportAllocationViewDocument_get_content_hash(BcPhysicalRt_TransportAllocationViewDocument view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcPhysicalRt_TransportAllocationPage;
static inline BcStatus bc_physical_rt_TransportAllocationPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPhysicalRt_TransportAllocationPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "physical_rt", "TransportAllocationPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_physical_rt_TransportAllocationPage_get_index(BcPhysicalRt_TransportAllocationPage view) {
  return yyjson_obj_get(view.value, "index");
}
static inline yyjson_val *bc_physical_rt_TransportAllocationPage_get_rows(BcPhysicalRt_TransportAllocationPage view) {
  return yyjson_obj_get(view.value, "rows");
}
static inline yyjson_val *bc_physical_rt_TransportAllocationPage_get_next_cursor(BcPhysicalRt_TransportAllocationPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcEnergyRt_Root;
static inline BcStatus bc_energy_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcEnergyRt_SourcePin;
static inline BcStatus bc_energy_rt_SourcePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_SourcePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "SourcePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_energy_rt_SourcePin_get_artifact_id(BcEnergyRt_SourcePin view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_energy_rt_SourcePin_get_content_hash(BcEnergyRt_SourcePin view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_energy_rt_SourcePin_get_byte_length(BcEnergyRt_SourcePin view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_energy_rt_SourcePin_get_media_type(BcEnergyRt_SourcePin view) {
  return yyjson_obj_get(view.value, "media_type");
}
typedef struct { yyjson_val *value; } BcEnergyRt_RecordPin;
static inline BcStatus bc_energy_rt_RecordPin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_RecordPin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "RecordPin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_energy_rt_RecordPin_get_namespace(BcEnergyRt_RecordPin view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_energy_rt_RecordPin_get_definition(BcEnergyRt_RecordPin view) {
  return yyjson_obj_get(view.value, "definition");
}
static inline yyjson_val *bc_energy_rt_RecordPin_get_revision(BcEnergyRt_RecordPin view) {
  return yyjson_obj_get(view.value, "revision");
}
typedef struct { yyjson_val *value; } BcEnergyRt_PvSourceDocument;
static inline BcStatus bc_energy_rt_PvSourceDocument_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_PvSourceDocument *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "PvSourceDocument", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_contract_version(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_kind(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_workspace_id(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_project_id(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_physical_scope_id(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_interval(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_carrier_id(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "carrier_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_unit_id(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "unit_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_generation_kwh(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "generation_kwh");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_self_consumption_kwh(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "self_consumption_kwh");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_export_kwh(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "export_kwh");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_non_storage_losses_kwh(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "non_storage_losses_kwh");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_measurement_boundary(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "measurement_boundary");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_storage_scope(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "storage_scope");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_export_credit_policy(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "export_credit_policy");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_numeric_output_policy(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "numeric_output_policy");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_authority(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "authority");
}
static inline yyjson_val *bc_energy_rt_PvSourceDocument_get_normative(BcEnergyRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcEnergyRt_PvSourceCheck;
static inline BcStatus bc_energy_rt_PvSourceCheck_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_PvSourceCheck *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "PvSourceCheck", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_guard_id(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "guard_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_guard_revision(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "guard_revision");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_source_schema_sha256(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "source_schema_sha256");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_workspace_id(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_project_id(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_source(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_document(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "document");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_residual_kwh(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "residual_kwh");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_balance_state(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "balance_state");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_calculation_allowed(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "calculation_allowed");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_model_revision(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_model_input_hash(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "model_input_hash");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_resource_revision(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "resource_revision");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_policy_revision(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "policy_revision");
}
static inline yyjson_val *bc_energy_rt_PvSourceCheck_get_normative(BcEnergyRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcEnergyRt_SourceUploadResult;
static inline BcStatus bc_energy_rt_SourceUploadResult_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_SourceUploadResult *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "SourceUploadResult", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_energy_rt_SourceUploadResult_get_source(BcEnergyRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_energy_rt_SourceUploadResult_get_source_content_url(BcEnergyRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "source_content_url");
}
static inline yyjson_val *bc_energy_rt_SourceUploadResult_get_evidence(BcEnergyRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_energy_rt_SourceUploadResult_get_check(BcEnergyRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "check");
}
static inline yyjson_val *bc_energy_rt_SourceUploadResult_get_review_required(BcEnergyRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "review_required");
}
typedef struct { yyjson_val *value; } BcEnergyRt_SnapshotCapture;
static inline BcStatus bc_energy_rt_SnapshotCapture_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_SnapshotCapture *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "SnapshotCapture", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_id(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_workspace_id(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_project_id(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_created_at(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_created_by(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_contract_version(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_snapshot_id(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_result_hash(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_input_bundle(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "input_bundle");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_scenario_revision(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_guard_id(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "guard_id");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_guard_revision(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "guard_revision");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_guard_binary_sha256(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "guard_binary_sha256");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_source_schema_sha256(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "source_schema_sha256");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_checks(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "checks");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_source_pins(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "source_pins");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_record_pins(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "record_pins");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_immutable(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_normative(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_energy_rt_SnapshotCapture_get_content_hash(BcEnergyRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcEnergyRt_SourceChecksView;
static inline BcStatus bc_energy_rt_SourceChecksView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcEnergyRt_SourceChecksView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "energy_rt", "SourceChecksView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_energy_rt_SourceChecksView_get_snapshot_id(BcEnergyRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_energy_rt_SourceChecksView_get_result_hash(BcEnergyRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_energy_rt_SourceChecksView_get_capture(BcEnergyRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "capture");
}
typedef struct { yyjson_val *value; } BcPvNumericRt_Root;
static inline BcStatus bc_pv_numeric_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcPvNumericRt_SourcePin;
static inline BcStatus bc_pv_numeric_rt_SourcePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_SourcePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "SourcePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_pv_numeric_rt_SourcePin_get_artifact_id(BcPvNumericRt_SourcePin view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_pv_numeric_rt_SourcePin_get_content_hash(BcPvNumericRt_SourcePin view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_pv_numeric_rt_SourcePin_get_byte_length(BcPvNumericRt_SourcePin view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_pv_numeric_rt_SourcePin_get_media_type(BcPvNumericRt_SourcePin view) {
  return yyjson_obj_get(view.value, "media_type");
}
typedef struct { yyjson_val *value; } BcPvNumericRt_PvSourceDocument;
static inline BcStatus bc_pv_numeric_rt_PvSourceDocument_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_PvSourceDocument *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "PvSourceDocument", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_contract_version(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_kind(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_workspace_id(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_project_id(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_physical_origin_id(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "physical_origin_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_physical_scope_id(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "physical_scope_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_technical_system_revision(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "technical_system_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_factor_revision(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "factor_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_profile_revision(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "profile_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_policy_revision(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "policy_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_interval(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_carrier_id(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "carrier_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_unit_id(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "unit_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_generation_kwh(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "generation_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_self_consumption_kwh(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "self_consumption_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_export_kwh(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "export_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_non_storage_losses_kwh(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "non_storage_losses_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_measurement_boundary(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "measurement_boundary");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_factor_basis(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "factor_basis");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_process_scope(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "process_scope");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_storage_scope(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "storage_scope");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_grid_import_scope(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "grid_import_scope");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_export_credit_policy(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "export_credit_policy");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_numeric_output_policy(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "numeric_output_policy");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_authority(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "authority");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceDocument_get_normative(BcPvNumericRt_PvSourceDocument view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcPvNumericRt_AllocationView;
static inline BcStatus bc_pv_numeric_rt_AllocationView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_AllocationView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "AllocationView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_physical_origin_id(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "physical_origin_id");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_technical_system_revision(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "technical_system_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_interval(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_net_output_kwh(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "net_output_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_self_consumption_kwh(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "self_consumption_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_export_kwh(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "export_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_non_storage_losses_kwh(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "non_storage_losses_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_factor_revision(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "factor_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_factor_kgco2e_per_net_kwh(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "factor_kgco2e_per_net_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_self_consumption_kgco2e(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "self_consumption_kgco2e");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_outside_export_kgco2e(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "outside_export_kgco2e");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_total_net_output_kgco2e(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "total_net_output_kgco2e");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_process_scope(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "process_scope");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_ledger_scope(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "ledger_scope");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_export_reporting(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "export_reporting");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_grid_import_scope(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "grid_import_scope");
}
static inline yyjson_val *bc_pv_numeric_rt_AllocationView_get_contributes_to_ledger(BcPvNumericRt_AllocationView view) {
  return yyjson_obj_get(view.value, "contributes_to_ledger");
}
typedef struct { yyjson_val *value; } BcPvNumericRt_PvSourceCheck;
static inline BcStatus bc_pv_numeric_rt_PvSourceCheck_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_PvSourceCheck *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "PvSourceCheck", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_guard_id(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "guard_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_guard_revision(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "guard_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_source_schema_sha256(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "source_schema_sha256");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_workspace_id(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_project_id(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_source(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_document(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "document");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_residual_kwh(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "residual_kwh");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_balance_state(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "balance_state");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_calculation_allowed(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "calculation_allowed");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_model_revision(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_model_input_hash(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "model_input_hash");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_resource_revision(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "resource_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_policy_revision(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "policy_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_allocation(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "allocation");
}
static inline yyjson_val *bc_pv_numeric_rt_PvSourceCheck_get_normative(BcPvNumericRt_PvSourceCheck view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcPvNumericRt_SourceUploadResult;
static inline BcStatus bc_pv_numeric_rt_SourceUploadResult_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_SourceUploadResult *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "SourceUploadResult", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_pv_numeric_rt_SourceUploadResult_get_source(BcPvNumericRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "source");
}
static inline yyjson_val *bc_pv_numeric_rt_SourceUploadResult_get_source_content_url(BcPvNumericRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "source_content_url");
}
static inline yyjson_val *bc_pv_numeric_rt_SourceUploadResult_get_evidence(BcPvNumericRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_pv_numeric_rt_SourceUploadResult_get_check(BcPvNumericRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "check");
}
static inline yyjson_val *bc_pv_numeric_rt_SourceUploadResult_get_review_required(BcPvNumericRt_SourceUploadResult view) {
  return yyjson_obj_get(view.value, "review_required");
}
typedef struct { yyjson_val *value; } BcPvNumericRt_SnapshotCapture;
static inline BcStatus bc_pv_numeric_rt_SnapshotCapture_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_SnapshotCapture *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "SnapshotCapture", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_id(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_workspace_id(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_project_id(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_created_at(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_created_by(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_contract_version(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_snapshot_id(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_result_hash(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_input_bundle(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "input_bundle");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_scenario_revision(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_guard_id(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "guard_id");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_guard_revision(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "guard_revision");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_guard_binary_sha256(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "guard_binary_sha256");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_source_schema_sha256(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "source_schema_sha256");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_checks(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "checks");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_source_pins(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "source_pins");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_record_pins(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "record_pins");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_immutable(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "immutable");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_normative(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_pv_numeric_rt_SnapshotCapture_get_content_hash(BcPvNumericRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcPvNumericRt_SourceChecksView;
static inline BcStatus bc_pv_numeric_rt_SourceChecksView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcPvNumericRt_SourceChecksView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "pv_numeric_rt", "SourceChecksView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_pv_numeric_rt_SourceChecksView_get_snapshot_id(BcPvNumericRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_pv_numeric_rt_SourceChecksView_get_result_hash(BcPvNumericRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_pv_numeric_rt_SourceChecksView_get_capture(BcPvNumericRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "capture");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_Root;
static inline BcStatus bc_maintenance_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_Selection;
static inline BcStatus bc_maintenance_rt_Selection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_Selection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "Selection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_base_scenario_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "base_scenario_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_methodology_profile_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_profile_rule_id(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "profile_rule_id");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_material_use_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_quantity_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_product_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_mapping_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "mapping_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_impact_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "impact_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_declaration_revision(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "declaration_revision");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_report_set_id(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_aggregate(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "aggregate");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_equipment(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "equipment");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_events(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "events");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_source_factor(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "source_factor");
}
static inline yyjson_val *bc_maintenance_rt_Selection_get_evidence_revisions(BcMaintenanceRt_Selection view) {
  return yyjson_obj_get(view.value, "evidence_revisions");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_BaseContext;
static inline BcStatus bc_maintenance_rt_BaseContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_BaseContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "BaseContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_project_revision(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_methodology_profile(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "methodology_profile");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_assessment_scope(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "assessment_scope");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_lifecycle_plan(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "lifecycle_plan");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_resource_revisions(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_material_uses(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "material_uses");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_quantity_observations(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "quantity_observations");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_product_revisions(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "product_revisions");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_mapping_decisions(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "mapping_decisions");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_factor_observations(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "factor_observations");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_declaration_revisions(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "declaration_revisions");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_quantity_selections(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "quantity_selections");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_review_decisions(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "review_decisions");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_evidence(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_maintenance_rt_BaseContext_get_source_artifacts(BcMaintenanceRt_BaseContext view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_BindingWrite;
static inline BcStatus bc_maintenance_rt_BindingWrite_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_BindingWrite *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "BindingWrite", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_BindingWrite_get_resource_write(BcMaintenanceRt_BindingWrite view) {
  return yyjson_obj_get(view.value, "resource_write");
}
static inline yyjson_val *bc_maintenance_rt_BindingWrite_get_selection(BcMaintenanceRt_BindingWrite view) {
  return yyjson_obj_get(view.value, "selection");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_Binding;
static inline BcStatus bc_maintenance_rt_Binding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_Binding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "Binding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_id(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_workspace_id(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_project_id(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_created_at(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_created_by(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_selection(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "selection");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_lifecycle_resource_revision(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_plan_revision(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "plan_revision");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_base_context(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "base_context");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_source_records(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "source_records");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_current_heads(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "current_heads");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_source_artifacts(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_temporal_policy(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "temporal_policy");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_normative(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_maintenance_rt_Binding_get_content_hash(BcMaintenanceRt_Binding view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_Projection;
static inline BcStatus bc_maintenance_rt_Projection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_Projection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "Projection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_binding_revision(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "binding_revision");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_events(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "events");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_flow(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "flow");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_selection(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "selection");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_source_event_revisions(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "source_event_revisions");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_anchor_event_revision(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "anchor_event_revision");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_declared_service_period_years(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "declared_service_period_years");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_event_count_included(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "event_count_included");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_temporal_policy(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "temporal_policy");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_normative(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_maintenance_rt_Projection_get_content_hash(BcMaintenanceRt_Projection view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_Capture;
static inline BcStatus bc_maintenance_rt_Capture_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_Capture *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "Capture", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_id(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_workspace_id(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_project_id(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_created_at(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_created_by(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_binding_revisions(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "binding_revisions");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_current_heads(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "current_heads");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_source_artifacts(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_input_hash(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_maintenance_rt_Capture_get_content_hash(BcMaintenanceRt_Capture view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_SourceSelectionPage;
static inline BcStatus bc_maintenance_rt_SourceSelectionPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_SourceSelectionPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "SourceSelectionPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_SourceSelectionPage_get_workspace_id(BcMaintenanceRt_SourceSelectionPage view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_maintenance_rt_SourceSelectionPage_get_project_id(BcMaintenanceRt_SourceSelectionPage view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_maintenance_rt_SourceSelectionPage_get_kind(BcMaintenanceRt_SourceSelectionPage view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_maintenance_rt_SourceSelectionPage_get_resource_type(BcMaintenanceRt_SourceSelectionPage view) {
  return yyjson_obj_get(view.value, "resource_type");
}
static inline yyjson_val *bc_maintenance_rt_SourceSelectionPage_get_resource_revision(BcMaintenanceRt_SourceSelectionPage view) {
  return yyjson_obj_get(view.value, "resource_revision");
}
static inline yyjson_val *bc_maintenance_rt_SourceSelectionPage_get_items(BcMaintenanceRt_SourceSelectionPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_maintenance_rt_SourceSelectionPage_get_next_cursor(BcMaintenanceRt_SourceSelectionPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcMaintenanceRt_BindingDetails;
static inline BcStatus bc_maintenance_rt_BindingDetails_decode(BcSchemaRegistry *registry, yyjson_val *value, BcMaintenanceRt_BindingDetails *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "maintenance_rt", "BindingDetails", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_maintenance_rt_BindingDetails_get_binding(BcMaintenanceRt_BindingDetails view) {
  return yyjson_obj_get(view.value, "binding");
}
static inline yyjson_val *bc_maintenance_rt_BindingDetails_get_projection(BcMaintenanceRt_BindingDetails view) {
  return yyjson_obj_get(view.value, "projection");
}
static inline yyjson_val *bc_maintenance_rt_BindingDetails_get_message(BcMaintenanceRt_BindingDetails view) {
  return yyjson_obj_get(view.value, "message");
}
typedef struct { yyjson_val *value; } BcAverageRt_Root;
static inline BcStatus bc_average_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcAverageRt_SourceArtifact;
static inline BcStatus bc_average_rt_SourceArtifact_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_SourceArtifact *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "SourceArtifact", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_SourceArtifact_get_artifact_id(BcAverageRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_average_rt_SourceArtifact_get_sha256(BcAverageRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "sha256");
}
static inline yyjson_val *bc_average_rt_SourceArtifact_get_byte_length(BcAverageRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_average_rt_SourceArtifact_get_media_type(BcAverageRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_average_rt_SourceArtifact_get_redistribution(BcAverageRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "redistribution");
}
typedef struct { yyjson_val *value; } BcAverageRt_SourceSelectionDescriptor;
static inline BcStatus bc_average_rt_SourceSelectionDescriptor_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_SourceSelectionDescriptor *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "SourceSelectionDescriptor", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_SourceSelectionDescriptor_get_project_revision(BcAverageRt_SourceSelectionDescriptor view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_rt_SourceSelectionDescriptor_get_methodology_profile_revision(BcAverageRt_SourceSelectionDescriptor view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_rt_SourceSelectionDescriptor_get_dataset_revision_refs(BcAverageRt_SourceSelectionDescriptor view) {
  return yyjson_obj_get(view.value, "dataset_revision_refs");
}
static inline yyjson_val *bc_average_rt_SourceSelectionDescriptor_get_resource_revision_refs(BcAverageRt_SourceSelectionDescriptor view) {
  return yyjson_obj_get(view.value, "resource_revision_refs");
}
static inline yyjson_val *bc_average_rt_SourceSelectionDescriptor_get_active_model_revision(BcAverageRt_SourceSelectionDescriptor view) {
  return yyjson_obj_get(view.value, "active_model_revision");
}
static inline yyjson_val *bc_average_rt_SourceSelectionDescriptor_get_purpose(BcAverageRt_SourceSelectionDescriptor view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_average_rt_SourceSelectionDescriptor_get_content_hash(BcAverageRt_SourceSelectionDescriptor view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageRt_SourceAnchorPreparation;
static inline BcStatus bc_average_rt_SourceAnchorPreparation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_SourceAnchorPreparation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "SourceAnchorPreparation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_id(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_workspace_id(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_project_id(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_created_at(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_created_by(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_source_selection(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "source_selection");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_engine_revision(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "engine_revision");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_material_use_revision(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_quantity_revision(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_product_revision(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_mapping_revision(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "mapping_revision");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_original_factor_revision(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "original_factor_revision");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_lifecycle_plan_revision(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "lifecycle_plan_revision");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_source_event(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "source_event");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_source_flow(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "source_flow");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_installation_origin(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "installation_origin");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_no_carbon_snapshot(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "no_carbon_snapshot");
}
static inline yyjson_val *bc_average_rt_SourceAnchorPreparation_get_content_hash(BcAverageRt_SourceAnchorPreparation view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageRt_SourceContext;
static inline BcStatus bc_average_rt_SourceContext_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_SourceContext *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "SourceContext", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_SourceContext_get_project_revision(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_methodology_profile(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "methodology_profile");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_lifecycle_resource_revision(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_lifecycle_plan(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "lifecycle_plan");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_material_use(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "material_use");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_quantity_observation(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "quantity_observation");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_product_revision(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_mapping_decision(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "mapping_decision");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_original_impact(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "original_impact");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_original_declaration(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "original_declaration");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_source_event(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "source_event");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_source_flow(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "source_flow");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_source_anchor(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "source_anchor");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_evidence(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_review_decisions(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "review_decisions");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_source_artifacts(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_current_heads(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "current_heads");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_report_set_id(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_initial_condition(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "initial_condition");
}
static inline yyjson_val *bc_average_rt_SourceContext_get_supported_scope(BcAverageRt_SourceContext view) {
  return yyjson_obj_get(view.value, "supported_scope");
}
typedef struct { yyjson_val *value; } BcAverageRt_Calculation;
static inline BcStatus bc_average_rt_Calculation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_Calculation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "Calculation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_Calculation_get_formula(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "formula");
}
static inline yyjson_val *bc_average_rt_Calculation_get_precision(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "precision");
}
static inline yyjson_val *bc_average_rt_Calculation_get_rounding(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "rounding");
}
static inline yyjson_val *bc_average_rt_Calculation_get_count_rounding(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "count_rounding");
}
static inline yyjson_val *bc_average_rt_Calculation_get_initial_installation_included(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "initial_installation_included");
}
static inline yyjson_val *bc_average_rt_Calculation_get_factor_temporal_policy(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "factor_temporal_policy");
}
static inline yyjson_val *bc_average_rt_Calculation_get_period_start_years(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "period_start_years");
}
static inline yyjson_val *bc_average_rt_Calculation_get_reference_period_years(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "reference_period_years");
}
static inline yyjson_val *bc_average_rt_Calculation_get_service_life_years(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "service_life_years");
}
static inline yyjson_val *bc_average_rt_Calculation_get_quotient(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "quotient");
}
static inline yyjson_val *bc_average_rt_Calculation_get_replacement_count(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "replacement_count");
}
static inline yyjson_val *bc_average_rt_Calculation_get_source_factor_value(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "source_factor_value");
}
static inline yyjson_val *bc_average_rt_Calculation_get_derived_factor_value(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "derived_factor_value");
}
static inline yyjson_val *bc_average_rt_Calculation_get_reporting_module_id(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "reporting_module_id");
}
static inline yyjson_val *bc_average_rt_Calculation_get_physical_replacement_events_emitted(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "physical_replacement_events_emitted");
}
static inline yyjson_val *bc_average_rt_Calculation_get_terminal_instance_history(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "terminal_instance_history");
}
static inline yyjson_val *bc_average_rt_Calculation_get_anchor_semantics(BcAverageRt_Calculation view) {
  return yyjson_obj_get(view.value, "anchor_semantics");
}
typedef struct { yyjson_val *value; } BcAverageRt_ModelRevision;
static inline BcStatus bc_average_rt_ModelRevision_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_ModelRevision *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "ModelRevision", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_id(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_workspace_id(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_project_id(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_created_at(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_created_by(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_contract_version(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_engine_revision(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "engine_revision");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_guard_binary_sha256(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "guard_binary_sha256");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_candidate_ids(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "candidate_ids");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_source_context(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "source_context");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_service_life_source_hash(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "service_life_source_hash");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_calculation(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "calculation");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_normative(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_rt_ModelRevision_get_content_hash(BcAverageRt_ModelRevision view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageRt_PreparedCandidate;
static inline BcStatus bc_average_rt_PreparedCandidate_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_PreparedCandidate *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "PreparedCandidate", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_id(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_workspace_id(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_project_id(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_created_at(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_created_by(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_model(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "model");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_source_document(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "source_document");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_source_evidence(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "source_evidence");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_engineering_declaration(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "engineering_declaration");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_product_revision(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_derived_impact(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "derived_impact");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_state(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_normative(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_rt_PreparedCandidate_get_content_hash(BcAverageRt_PreparedCandidate view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageRt_TargetSelection;
static inline BcStatus bc_average_rt_TargetSelection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_TargetSelection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "TargetSelection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_methodology_profile_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_lifecycle_resource_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_lifecycle_plan_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "lifecycle_plan_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_material_use_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_quantity_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_product_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_mapping_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "mapping_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_impact_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "impact_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_declaration_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "declaration_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_evidence_revision(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "evidence_revision");
}
static inline yyjson_val *bc_average_rt_TargetSelection_get_report_set_id(BcAverageRt_TargetSelection view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
typedef struct { yyjson_val *value; } BcAverageRt_Binding;
static inline BcStatus bc_average_rt_Binding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_Binding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "Binding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_Binding_get_id(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_rt_Binding_get_workspace_id(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_rt_Binding_get_project_id(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_rt_Binding_get_created_at(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_rt_Binding_get_created_by(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_rt_Binding_get_proposal(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "proposal");
}
static inline yyjson_val *bc_average_rt_Binding_get_selection(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "selection");
}
static inline yyjson_val *bc_average_rt_Binding_get_accepted_records(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "accepted_records");
}
static inline yyjson_val *bc_average_rt_Binding_get_review_decisions(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "review_decisions");
}
static inline yyjson_val *bc_average_rt_Binding_get_current_heads(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "current_heads");
}
static inline yyjson_val *bc_average_rt_Binding_get_source_artifacts(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_average_rt_Binding_get_normative(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_rt_Binding_get_content_hash(BcAverageRt_Binding view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageRt_Projection;
static inline BcStatus bc_average_rt_Projection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_Projection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "Projection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_Projection_get_binding_revision(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "binding_revision");
}
static inline yyjson_val *bc_average_rt_Projection_get_model_revision(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_average_rt_Projection_get_source_anchor_revision(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "source_anchor_revision");
}
static inline yyjson_val *bc_average_rt_Projection_get_prepared_source_installed_flow_revision(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "prepared_source_installed_flow_revision");
}
static inline yyjson_val *bc_average_rt_Projection_get_source_installation_event_revision(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "source_installation_event_revision");
}
static inline yyjson_val *bc_average_rt_Projection_get_source_installed_flow_revision(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "source_installed_flow_revision");
}
static inline yyjson_val *bc_average_rt_Projection_get_selection(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "selection");
}
static inline yyjson_val *bc_average_rt_Projection_get_derived_impact(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "derived_impact");
}
static inline yyjson_val *bc_average_rt_Projection_get_source_factor_revision(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "source_factor_revision");
}
static inline yyjson_val *bc_average_rt_Projection_get_period_start_years(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "period_start_years");
}
static inline yyjson_val *bc_average_rt_Projection_get_period_end_years(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "period_end_years");
}
static inline yyjson_val *bc_average_rt_Projection_get_replacement_count(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "replacement_count");
}
static inline yyjson_val *bc_average_rt_Projection_get_no_new_physical_events_or_flows(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "no_new_physical_events_or_flows");
}
static inline yyjson_val *bc_average_rt_Projection_get_normative(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_rt_Projection_get_content_hash(BcAverageRt_Projection view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageRt_PeriodAttribution;
static inline BcStatus bc_average_rt_PeriodAttribution_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_PeriodAttribution *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "PeriodAttribution", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_binding_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "binding_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_model_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_source_anchor_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "source_anchor_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_prepared_source_installed_flow_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "prepared_source_installed_flow_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_stable_line_key(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "stable_line_key");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_source_installation_event_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "source_installation_event_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_source_installed_flow_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "source_installed_flow_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_material_use_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_original_factor_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "original_factor_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_derived_factor_revision(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "derived_factor_revision");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_report_set_id(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_reporting_module_id(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "reporting_module_id");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_period_start_years(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "period_start_years");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_period_end_years(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "period_end_years");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_replacement_count(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "replacement_count");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_semantics(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "semantics");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_physical_anchor_time_years(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "physical_anchor_time_years");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_process_scope(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "process_scope");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_terminal_instance_history(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "terminal_instance_history");
}
static inline yyjson_val *bc_average_rt_PeriodAttribution_get_normative(BcAverageRt_PeriodAttribution view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcAverageRt_SnapshotCapture;
static inline BcStatus bc_average_rt_SnapshotCapture_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_SnapshotCapture *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "SnapshotCapture", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_id(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_workspace_id(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_project_id(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_created_at(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_created_by(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_snapshot_namespace(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "snapshot_namespace");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_snapshot_id(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_input_hash(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_result_hash(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_bindings(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "bindings");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_attributions(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "attributions");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_record_pins(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "record_pins");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_source_artifacts(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_normative(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_rt_SnapshotCapture_get_content_hash(BcAverageRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageRt_PrepareRequest;
static inline BcStatus bc_average_rt_PrepareRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_PrepareRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "PrepareRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_PrepareRequest_get_project_revision(BcAverageRt_PrepareRequest view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_rt_PrepareRequest_get_methodology_profile_revision(BcAverageRt_PrepareRequest view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_rt_PrepareRequest_get_lifecycle_resource_revision(BcAverageRt_PrepareRequest view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_rt_PrepareRequest_get_material_use_revision(BcAverageRt_PrepareRequest view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_rt_PrepareRequest_get_original_factor_revision(BcAverageRt_PrepareRequest view) {
  return yyjson_obj_get(view.value, "original_factor_revision");
}
static inline yyjson_val *bc_average_rt_PrepareRequest_get_report_set_id(BcAverageRt_PrepareRequest view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_average_rt_PrepareRequest_get_reason(BcAverageRt_PrepareRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcAverageRt_BindRequest;
static inline BcStatus bc_average_rt_BindRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_BindRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "BindRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_BindRequest_get_proposal_revision(BcAverageRt_BindRequest view) {
  return yyjson_obj_get(view.value, "proposal_revision");
}
static inline yyjson_val *bc_average_rt_BindRequest_get_selection(BcAverageRt_BindRequest view) {
  return yyjson_obj_get(view.value, "selection");
}
static inline yyjson_val *bc_average_rt_BindRequest_get_reason(BcAverageRt_BindRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcAverageRt_PeriodAttributionView;
static inline BcStatus bc_average_rt_PeriodAttributionView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageRt_PeriodAttributionView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_rt", "PeriodAttributionView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_rt_PeriodAttributionView_get_workspace_id(BcAverageRt_PeriodAttributionView view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_rt_PeriodAttributionView_get_project_id(BcAverageRt_PeriodAttributionView view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_rt_PeriodAttributionView_get_snapshot_id(BcAverageRt_PeriodAttributionView view) {
  return yyjson_obj_get(view.value, "snapshot_id");
}
static inline yyjson_val *bc_average_rt_PeriodAttributionView_get_result_hash(BcAverageRt_PeriodAttributionView view) {
  return yyjson_obj_get(view.value, "result_hash");
}
static inline yyjson_val *bc_average_rt_PeriodAttributionView_get_capture(BcAverageRt_PeriodAttributionView view) {
  return yyjson_obj_get(view.value, "capture");
}
static inline yyjson_val *bc_average_rt_PeriodAttributionView_get_attributions(BcAverageRt_PeriodAttributionView view) {
  return yyjson_obj_get(view.value, "attributions");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_Root;
static inline BcStatus bc_average_v2_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourcePin;
static inline BcStatus bc_average_v2_rt_SourcePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourcePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourcePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourcePin_get_artifact_id(BcAverageV2Rt_SourcePin view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_average_v2_rt_SourcePin_get_content_hash(BcAverageV2Rt_SourcePin view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_average_v2_rt_SourcePin_get_media_type(BcAverageV2Rt_SourcePin view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_average_v2_rt_SourcePin_get_redistribution(BcAverageV2Rt_SourcePin view) {
  return yyjson_obj_get(view.value, "redistribution");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourceArtifact;
static inline BcStatus bc_average_v2_rt_SourceArtifact_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourceArtifact *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourceArtifact", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourceArtifact_get_artifact_id(BcAverageV2Rt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_average_v2_rt_SourceArtifact_get_sha256(BcAverageV2Rt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "sha256");
}
static inline yyjson_val *bc_average_v2_rt_SourceArtifact_get_byte_length(BcAverageV2Rt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_average_v2_rt_SourceArtifact_get_media_type(BcAverageV2Rt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_average_v2_rt_SourceArtifact_get_redistribution(BcAverageV2Rt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "redistribution");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourceSelection;
static inline BcStatus bc_average_v2_rt_SourceSelection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourceSelection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourceSelection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourceSelection_get_project_revision(BcAverageV2Rt_SourceSelection view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceSelection_get_methodology_profile_revision(BcAverageV2Rt_SourceSelection view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceSelection_get_dataset_revision_refs(BcAverageV2Rt_SourceSelection view) {
  return yyjson_obj_get(view.value, "dataset_revision_refs");
}
static inline yyjson_val *bc_average_v2_rt_SourceSelection_get_resource_revision_refs(BcAverageV2Rt_SourceSelection view) {
  return yyjson_obj_get(view.value, "resource_revision_refs");
}
static inline yyjson_val *bc_average_v2_rt_SourceSelection_get_active_model_revision(BcAverageV2Rt_SourceSelection view) {
  return yyjson_obj_get(view.value, "active_model_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceSelection_get_purpose(BcAverageV2Rt_SourceSelection view) {
  return yyjson_obj_get(view.value, "purpose");
}
static inline yyjson_val *bc_average_v2_rt_SourceSelection_get_content_hash(BcAverageV2Rt_SourceSelection view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourceFactsDocument;
static inline BcStatus bc_average_v2_rt_SourceFactsDocument_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourceFactsDocument *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourceFactsDocument", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_id(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_workspace_id(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_project_id(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_created_at(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_created_by(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_contract_version(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_engine_revision(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "engine_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_source_selection(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "source_selection");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_project_revision(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_methodology_profile(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "methodology_profile");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_assessment_scope(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "assessment_scope");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_lifecycle_plan(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "lifecycle_plan");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_active_model_revision(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "active_model_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_source_artifacts(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_element_revisions(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "element_revisions");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_quantity_observations(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "quantity_observations");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_factor_observations(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "factor_observations");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_conversions(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "conversions");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_mapping_decisions(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "mapping_decisions");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_evidence(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "evidence");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_product_revisions(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "product_revisions");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_material_uses(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "material_uses");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_application_requirements(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "application_requirements");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_lifecycle_events(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "lifecycle_events");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_review_decisions(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "review_decisions");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_process_overrides(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "process_overrides");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_declaration_revisions(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "declaration_revisions");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_transport_plans(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "transport_plans");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_energy_inputs(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "energy_inputs");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_water_inputs(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "water_inputs");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_mapping_rules(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "mapping_rules");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_quantity_selections(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "quantity_selections");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_biogenic_stock_records(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "biogenic_stock_records");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_dataset_manifests(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "dataset_manifests");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_resource_revisions(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_no_carbon_snapshot(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "no_carbon_snapshot");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_normative(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactsDocument_get_content_hash(BcAverageV2Rt_SourceFactsDocument view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourcePlanIndex;
static inline BcStatus bc_average_v2_rt_SourcePlanIndex_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourcePlanIndex *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourcePlanIndex", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_id(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_workspace_id(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_project_id(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_created_at(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_created_by(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_contract_version(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_engine_revision(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "engine_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_facts_document(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "facts_document");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_facts_content_hash(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "facts_content_hash");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_source_selection(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "source_selection");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_record_count(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "record_count");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_material_count(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "material_count");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_service_life_count(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "service_life_count");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_no_carbon_snapshot(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "no_carbon_snapshot");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_normative(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanIndex_get_content_hash(BcAverageV2Rt_SourcePlanIndex view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourceAnchor;
static inline BcStatus bc_average_v2_rt_SourceAnchor_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourceAnchor *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourceAnchor", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_id(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_workspace_id(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_project_id(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_created_at(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_created_by(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_contract_version(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_engine_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "engine_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_source_plan_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_material_use_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_quantity_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_product_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_mapping_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "mapping_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_original_factor_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "original_factor_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_lifecycle_plan_revision(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "lifecycle_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_source_event(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "source_event");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_source_flow(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "source_flow");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_installation_origin(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "installation_origin");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_no_carbon_snapshot(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "no_carbon_snapshot");
}
static inline yyjson_val *bc_average_v2_rt_SourceAnchor_get_content_hash(BcAverageV2Rt_SourceAnchor view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_RslWitness;
static inline BcStatus bc_average_v2_rt_RslWitness_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_RslWitness *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "RslWitness", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_id(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_workspace_id(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_project_id(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_created_at(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_created_by(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_contract_version(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_source_plan_revision(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_material_use_revision(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_lifecycle_plan_revision(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "lifecycle_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_entry_ordinal(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "entry_ordinal");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_entry_hash(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "entry_hash");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_service_life(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "service_life");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_evidence_revision_refs(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "evidence_revision_refs");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_unconditional(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "unconditional");
}
static inline yyjson_val *bc_average_v2_rt_RslWitness_get_content_hash(BcAverageV2Rt_RslWitness view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_FormulaKey;
static inline BcStatus bc_average_v2_rt_FormulaKey_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_FormulaKey *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "FormulaKey", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_methodology_profile_revision(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_original_factor_revision(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "original_factor_revision");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_original_declaration_revision(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "original_declaration_revision");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_module_registry_revision(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "module_registry_revision");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_report_set_id(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_reference_period(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "reference_period");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_service_life(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "service_life");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_rsl_conditions(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "rsl_conditions");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_formula(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "formula");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_precision(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "precision");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_rounding(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "rounding");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_initial_installation_included(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "initial_installation_included");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_count_rounding(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "count_rounding");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_source_production_module(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "source_production_module");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_reporting_module_id(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "reporting_module_id");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_factor_temporal_policy(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "factor_temporal_policy");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_process_scope(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "process_scope");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_terminal_instance_history(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "terminal_instance_history");
}
static inline yyjson_val *bc_average_v2_rt_FormulaKey_get_content_hash(BcAverageV2Rt_FormulaKey view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_Calculation;
static inline BcStatus bc_average_v2_rt_Calculation_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_Calculation *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "Calculation", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_Calculation_get_quotient(BcAverageV2Rt_Calculation view) {
  return yyjson_obj_get(view.value, "quotient");
}
static inline yyjson_val *bc_average_v2_rt_Calculation_get_replacement_count(BcAverageV2Rt_Calculation view) {
  return yyjson_obj_get(view.value, "replacement_count");
}
static inline yyjson_val *bc_average_v2_rt_Calculation_get_source_factor_value(BcAverageV2Rt_Calculation view) {
  return yyjson_obj_get(view.value, "source_factor_value");
}
static inline yyjson_val *bc_average_v2_rt_Calculation_get_derived_factor_value(BcAverageV2Rt_Calculation view) {
  return yyjson_obj_get(view.value, "derived_factor_value");
}
static inline yyjson_val *bc_average_v2_rt_Calculation_get_physical_replacement_events_emitted(BcAverageV2Rt_Calculation view) {
  return yyjson_obj_get(view.value, "physical_replacement_events_emitted");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_FactorModel;
static inline BcStatus bc_average_v2_rt_FactorModel_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_FactorModel *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "FactorModel", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_id(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_workspace_id(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_project_id(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_created_at(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_created_by(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_contract_version(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_engine_revision(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "engine_revision");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_source_plan_revision(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_representative_anchor_revision(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "representative_anchor_revision");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_representative_rsl_witness_revision(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "representative_rsl_witness_revision");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_formula_key(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "formula_key");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_calculation(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "calculation");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_candidate_ids(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "candidate_ids");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_guard_binary_sha256(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "guard_binary_sha256");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_normative(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_FactorModel_get_content_hash(BcAverageV2Rt_FactorModel view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_Candidate;
static inline BcStatus bc_average_v2_rt_Candidate_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_Candidate *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "Candidate", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_id(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_workspace_id(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_project_id(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_created_at(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_created_by(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_model(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "model");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_source_document(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "source_document");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_source_evidence(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "source_evidence");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_engineering_declaration(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "engineering_declaration");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_product_revision(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_derived_impact(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "derived_impact");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_state(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "state");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_normative(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_Candidate_get_content_hash(BcAverageV2Rt_Candidate view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_TargetSelection;
static inline BcStatus bc_average_v2_rt_TargetSelection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_TargetSelection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "TargetSelection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_methodology_profile_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_lifecycle_resource_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_lifecycle_plan_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "lifecycle_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_material_use_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_quantity_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_product_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_mapping_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "mapping_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_impact_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "impact_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_declaration_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "declaration_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_evidence_revision(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "evidence_revision");
}
static inline yyjson_val *bc_average_v2_rt_TargetSelection_get_report_set_id(BcAverageV2Rt_TargetSelection view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_Binding;
static inline BcStatus bc_average_v2_rt_Binding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_Binding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "Binding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_id(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_workspace_id(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_project_id(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_created_at(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_created_by(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_contract_version(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_source_plan_revision(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_source_anchor_revision(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "source_anchor_revision");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_rsl_witness_revision(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "rsl_witness_revision");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_candidate_revision(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "candidate_revision");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_factor_model_revision(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "factor_model_revision");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_formula_key_hash(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "formula_key_hash");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_selection(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "selection");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_review_decision_refs(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "review_decision_refs");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_normative(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_Binding_get_content_hash(BcAverageV2Rt_Binding view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourcePlanPrepareRequest;
static inline BcStatus bc_average_v2_rt_SourcePlanPrepareRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourcePlanPrepareRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourcePlanPrepareRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanPrepareRequest_get_project_revision(BcAverageV2Rt_SourcePlanPrepareRequest view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanPrepareRequest_get_methodology_profile_revision(BcAverageV2Rt_SourcePlanPrepareRequest view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanPrepareRequest_get_lifecycle_resource_revision(BcAverageV2Rt_SourcePlanPrepareRequest view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanPrepareRequest_get_reason(BcAverageV2Rt_SourcePlanPrepareRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourcePlanSummary;
static inline BcStatus bc_average_v2_rt_SourcePlanSummary_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourcePlanSummary *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourcePlanSummary", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_workspace_id(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_project_id(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_source_plan_revision(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_project_revision(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_methodology_profile_revision(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_lifecycle_resource_revision(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_record_count(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "record_count");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_material_count(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "material_count");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_service_life_count(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "service_life_count");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_prepared_at(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "prepared_at");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_no_carbon_snapshot(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "no_carbon_snapshot");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_scope(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "scope");
}
static inline yyjson_val *bc_average_v2_rt_SourcePlanSummary_get_normative(BcAverageV2Rt_SourcePlanSummary view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourceFactorChoice;
static inline BcStatus bc_average_v2_rt_SourceFactorChoice_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourceFactorChoice *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourceFactorChoice", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourceFactorChoice_get_revision(BcAverageV2Rt_SourceFactorChoice view) {
  return yyjson_obj_get(view.value, "revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactorChoice_get_label(BcAverageV2Rt_SourceFactorChoice view) {
  return yyjson_obj_get(view.value, "label");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactorChoice_get_value(BcAverageV2Rt_SourceFactorChoice view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactorChoice_get_numerator_unit(BcAverageV2Rt_SourceFactorChoice view) {
  return yyjson_obj_get(view.value, "numerator_unit");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactorChoice_get_reference_basis(BcAverageV2Rt_SourceFactorChoice view) {
  return yyjson_obj_get(view.value, "reference_basis");
}
static inline yyjson_val *bc_average_v2_rt_SourceFactorChoice_get_method(BcAverageV2Rt_SourceFactorChoice view) {
  return yyjson_obj_get(view.value, "method");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourceMaterialRow;
static inline BcStatus bc_average_v2_rt_SourceMaterialRow_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourceMaterialRow *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourceMaterialRow", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_material_use_revision(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_label(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "label");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_quantity(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_product_revision(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_product_name(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "product_name");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_original_factors(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "original_factors");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_service_life(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "service_life");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_rsl_unconditional(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "rsl_unconditional");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_rsl_evidence_refs(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "rsl_evidence_refs");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialRow_get_not_numeric_approval(BcAverageV2Rt_SourceMaterialRow view) {
  return yyjson_obj_get(view.value, "not_numeric_approval");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SourceMaterialPage;
static inline BcStatus bc_average_v2_rt_SourceMaterialPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SourceMaterialPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SourceMaterialPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialPage_get_workspace_id(BcAverageV2Rt_SourceMaterialPage view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialPage_get_project_id(BcAverageV2Rt_SourceMaterialPage view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialPage_get_source_plan_revision(BcAverageV2Rt_SourceMaterialPage view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialPage_get_total_count(BcAverageV2Rt_SourceMaterialPage view) {
  return yyjson_obj_get(view.value, "total_count");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialPage_get_offset(BcAverageV2Rt_SourceMaterialPage view) {
  return yyjson_obj_get(view.value, "offset");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialPage_get_items(BcAverageV2Rt_SourceMaterialPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_average_v2_rt_SourceMaterialPage_get_next_cursor(BcAverageV2Rt_SourceMaterialPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_ModelPrepareRequest;
static inline BcStatus bc_average_v2_rt_ModelPrepareRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_ModelPrepareRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "ModelPrepareRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_ModelPrepareRequest_get_project_revision(BcAverageV2Rt_ModelPrepareRequest view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_v2_rt_ModelPrepareRequest_get_source_plan_revision(BcAverageV2Rt_ModelPrepareRequest view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_ModelPrepareRequest_get_material_use_revision(BcAverageV2Rt_ModelPrepareRequest view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_ModelPrepareRequest_get_original_factor_revision(BcAverageV2Rt_ModelPrepareRequest view) {
  return yyjson_obj_get(view.value, "original_factor_revision");
}
static inline yyjson_val *bc_average_v2_rt_ModelPrepareRequest_get_report_set_id(BcAverageV2Rt_ModelPrepareRequest view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_average_v2_rt_ModelPrepareRequest_get_reason(BcAverageV2Rt_ModelPrepareRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindingCommonSelection;
static inline BcStatus bc_average_v2_rt_BindingCommonSelection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindingCommonSelection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindingCommonSelection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_methodology_profile_revision(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_lifecycle_resource_revision(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_lifecycle_plan_revision(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "lifecycle_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_product_revision(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "product_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_impact_revision(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "impact_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_declaration_revision(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "declaration_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_evidence_revision(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "evidence_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingCommonSelection_get_report_set_id(BcAverageV2Rt_BindingCommonSelection view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindingItemSelection;
static inline BcStatus bc_average_v2_rt_BindingItemSelection_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindingItemSelection *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindingItemSelection", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindingItemSelection_get_material_use_revision(BcAverageV2Rt_BindingItemSelection view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingItemSelection_get_quantity_revision(BcAverageV2Rt_BindingItemSelection view) {
  return yyjson_obj_get(view.value, "quantity_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingItemSelection_get_mapping_revision(BcAverageV2Rt_BindingItemSelection view) {
  return yyjson_obj_get(view.value, "mapping_revision");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindBatchRequest;
static inline BcStatus bc_average_v2_rt_BindBatchRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindBatchRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindBatchRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindBatchRequest_get_project_revision(BcAverageV2Rt_BindBatchRequest view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchRequest_get_source_plan_revision(BcAverageV2Rt_BindBatchRequest view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchRequest_get_candidate_revision(BcAverageV2Rt_BindBatchRequest view) {
  return yyjson_obj_get(view.value, "candidate_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchRequest_get_common_selection(BcAverageV2Rt_BindBatchRequest view) {
  return yyjson_obj_get(view.value, "common_selection");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchRequest_get_items(BcAverageV2Rt_BindBatchRequest view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchRequest_get_reason(BcAverageV2Rt_BindBatchRequest view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindBatchItemResult;
static inline BcStatus bc_average_v2_rt_BindBatchItemResult_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindBatchItemResult *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindBatchItemResult", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindBatchItemResult_get_material_use_revision(BcAverageV2Rt_BindBatchItemResult view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchItemResult_get_binding_revision(BcAverageV2Rt_BindBatchItemResult view) {
  return yyjson_obj_get(view.value, "binding_revision");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindBatchReceipt;
static inline BcStatus bc_average_v2_rt_BindBatchReceipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindBatchReceipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindBatchReceipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_id(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_workspace_id(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_project_id(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_created_at(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_created_by(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_source_plan_revision(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_candidate_revision(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "candidate_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_lifecycle_resource_revision(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_selected_count(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "selected_count");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_bindings(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "bindings");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_scope(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "scope");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_normative(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_BindBatchReceipt_get_content_hash(BcAverageV2Rt_BindBatchReceipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SnapshotPin;
static inline BcStatus bc_average_v2_rt_SnapshotPin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SnapshotPin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SnapshotPin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SnapshotPin_get_namespace(BcAverageV2Rt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotPin_get_id(BcAverageV2Rt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotPin_get_input_hash(BcAverageV2Rt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotPin_get_result_hash(BcAverageV2Rt_SnapshotPin view) {
  return yyjson_obj_get(view.value, "result_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_PeriodAttributionRow;
static inline BcStatus bc_average_v2_rt_PeriodAttributionRow_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_PeriodAttributionRow *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "PeriodAttributionRow", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_source_plan_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_binding_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "binding_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_factor_model_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "factor_model_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_source_anchor_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "source_anchor_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_rsl_witness_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "rsl_witness_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_prepared_source_installed_flow_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "prepared_source_installed_flow_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_source_installation_event_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "source_installation_event_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_source_installed_flow_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "source_installed_flow_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_material_use_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_original_factor_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "original_factor_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_derived_factor_revision(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "derived_factor_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_material_label(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "material_label");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_stable_line_key(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "stable_line_key");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_base_line_key(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "base_line_key");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_inherited_base_snapshot(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "inherited_base_snapshot");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_report_set_id(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "report_set_id");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_source_report_set_id(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "source_report_set_id");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_reporting_module_id(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "reporting_module_id");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_period_start_years(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "period_start_years");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_period_end_years(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "period_end_years");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_replacement_count(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "replacement_count");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_physical_anchor_time_years(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "physical_anchor_time_years");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_semantics(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "semantics");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_process_scope(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "process_scope");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_terminal_instance_history(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "terminal_instance_history");
}
static inline yyjson_val *bc_average_v2_rt_PeriodAttributionRow_get_normative(BcAverageV2Rt_PeriodAttributionRow view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindingSelectionIndex;
static inline BcStatus bc_average_v2_rt_BindingSelectionIndex_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindingSelectionIndex *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindingSelectionIndex", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_id(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_workspace_id(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_project_id(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_created_at(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_created_by(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_contract_version(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_job_id(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "job_id");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_input_hash(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "input_hash");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_methodology_profile_revision(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "methodology_profile_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_lifecycle_resource_revision(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_binding_refs(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "binding_refs");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_normative(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_BindingSelectionIndex_get_content_hash(BcAverageV2Rt_BindingSelectionIndex view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindingProgressRow;
static inline BcStatus bc_average_v2_rt_BindingProgressRow_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindingProgressRow *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindingProgressRow", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressRow_get_binding_revision(BcAverageV2Rt_BindingProgressRow view) {
  return yyjson_obj_get(view.value, "binding_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressRow_get_material_use_revision(BcAverageV2Rt_BindingProgressRow view) {
  return yyjson_obj_get(view.value, "material_use_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressRow_get_candidate_revision(BcAverageV2Rt_BindingProgressRow view) {
  return yyjson_obj_get(view.value, "candidate_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressRow_get_lifecycle_resource_revision(BcAverageV2Rt_BindingProgressRow view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_BindingProgressPage;
static inline BcStatus bc_average_v2_rt_BindingProgressPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_BindingProgressPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "BindingProgressPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_workspace_id(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_project_id(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_source_plan_revision(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "source_plan_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_lifecycle_resource_revision(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "lifecycle_resource_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_candidate_revision(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "candidate_revision");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_observed_at(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "observed_at");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_items(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_next_cursor(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_scope(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "scope");
}
static inline yyjson_val *bc_average_v2_rt_BindingProgressPage_get_normative(BcAverageV2Rt_BindingProgressPage view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_AttributionPage;
static inline BcStatus bc_average_v2_rt_AttributionPage_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_AttributionPage *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "AttributionPage", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_id(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_workspace_id(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_project_id(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_created_at(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_created_by(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_snapshot(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_capture_id(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "capture_id");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_page_index(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "page_index");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_start_ordinal(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "start_ordinal");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_rows(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "rows");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPage_get_content_hash(BcAverageV2Rt_AttributionPage view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_AttributionPagePin;
static inline BcStatus bc_average_v2_rt_AttributionPagePin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_AttributionPagePin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "AttributionPagePin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_AttributionPagePin_get_page_index(BcAverageV2Rt_AttributionPagePin view) {
  return yyjson_obj_get(view.value, "page_index");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPagePin_get_start_ordinal(BcAverageV2Rt_AttributionPagePin view) {
  return yyjson_obj_get(view.value, "start_ordinal");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPagePin_get_row_count(BcAverageV2Rt_AttributionPagePin view) {
  return yyjson_obj_get(view.value, "row_count");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPagePin_get_content_hash(BcAverageV2Rt_AttributionPagePin view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_average_v2_rt_AttributionPagePin_get_artifact(BcAverageV2Rt_AttributionPagePin view) {
  return yyjson_obj_get(view.value, "artifact");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_CustodyRecordPin;
static inline BcStatus bc_average_v2_rt_CustodyRecordPin_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_CustodyRecordPin *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "CustodyRecordPin", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_CustodyRecordPin_get_namespace(BcAverageV2Rt_CustodyRecordPin view) {
  return yyjson_obj_get(view.value, "namespace");
}
static inline yyjson_val *bc_average_v2_rt_CustodyRecordPin_get_kind(BcAverageV2Rt_CustodyRecordPin view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_average_v2_rt_CustodyRecordPin_get_id(BcAverageV2Rt_CustodyRecordPin view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_CustodyRecordPin_get_content_hash(BcAverageV2Rt_CustodyRecordPin view) {
  return yyjson_obj_get(view.value, "content_hash");
}
static inline yyjson_val *bc_average_v2_rt_CustodyRecordPin_get_hash_kind(BcAverageV2Rt_CustodyRecordPin view) {
  return yyjson_obj_get(view.value, "hash_kind");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_CaptureCustodyDocument;
static inline BcStatus bc_average_v2_rt_CaptureCustodyDocument_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_CaptureCustodyDocument *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "CaptureCustodyDocument", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_id(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_workspace_id(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_project_id(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_created_at(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_created_by(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_snapshot(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_source_plan_refs(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "source_plan_refs");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_candidate_refs(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "candidate_refs");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_binding_refs(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "binding_refs");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_record_pins(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "record_pins");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_source_artifacts(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_normative(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_CaptureCustodyDocument_get_content_hash(BcAverageV2Rt_CaptureCustodyDocument view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_SnapshotCaptureIndex;
static inline BcStatus bc_average_v2_rt_SnapshotCaptureIndex_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_SnapshotCaptureIndex *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "SnapshotCaptureIndex", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_id(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_workspace_id(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_project_id(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_created_at(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_created_by(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_contract_version(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "contract_version");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_snapshot(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_custody_document(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "custody_document");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_custody_content_hash(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "custody_content_hash");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_attribution_count(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "attribution_count");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_pages(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "pages");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_complete_attribution_hash(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "complete_attribution_hash");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_normative(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "normative");
}
static inline yyjson_val *bc_average_v2_rt_SnapshotCaptureIndex_get_content_hash(BcAverageV2Rt_SnapshotCaptureIndex view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_PeriodSummary;
static inline BcStatus bc_average_v2_rt_PeriodSummary_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_PeriodSummary *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "PeriodSummary", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_workspace_id(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_project_id(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_snapshot(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_capture_revision(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "capture_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_attribution_count(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "attribution_count");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_period(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "period");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_process_scope(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "process_scope");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_terminal_instance_history(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "terminal_instance_history");
}
static inline yyjson_val *bc_average_v2_rt_PeriodSummary_get_normative(BcAverageV2Rt_PeriodSummary view) {
  return yyjson_obj_get(view.value, "normative");
}
typedef struct { yyjson_val *value; } BcAverageV2Rt_PeriodRows;
static inline BcStatus bc_average_v2_rt_PeriodRows_decode(BcSchemaRegistry *registry, yyjson_val *value, BcAverageV2Rt_PeriodRows *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "average_v2_rt", "PeriodRows", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_workspace_id(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_project_id(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_snapshot(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_capture_revision(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "capture_revision");
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_total_count(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "total_count");
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_offset(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "offset");
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_items(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_average_v2_rt_PeriodRows_get_next_cursor(BcAverageV2Rt_PeriodRows view) {
  return yyjson_obj_get(view.value, "next_cursor");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_Root;
static inline BcStatus bc_water_cycle_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_SourceArtifact;
static inline BcStatus bc_water_cycle_rt_SourceArtifact_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_SourceArtifact *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "SourceArtifact", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_SourceArtifact_get_artifact_id(BcWaterCycleRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "artifact_id");
}
static inline yyjson_val *bc_water_cycle_rt_SourceArtifact_get_sha256(BcWaterCycleRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "sha256");
}
static inline yyjson_val *bc_water_cycle_rt_SourceArtifact_get_byte_length(BcWaterCycleRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "byte_length");
}
static inline yyjson_val *bc_water_cycle_rt_SourceArtifact_get_media_type(BcWaterCycleRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "media_type");
}
static inline yyjson_val *bc_water_cycle_rt_SourceArtifact_get_redistribution(BcWaterCycleRt_SourceArtifact view) {
  return yyjson_obj_get(view.value, "redistribution");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_SourceDocument;
static inline BcStatus bc_water_cycle_rt_SourceDocument_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_SourceDocument *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "SourceDocument", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_kind(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "kind");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_schema_version(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "schema_version");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_cycle_id(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "cycle_id");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_scope_id(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_interval(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_nodes(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "nodes");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_external_inflows(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "external_inflows");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_internal_transfers(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "internal_transfers");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_wastewater_outfalls(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "wastewater_outfalls");
}
static inline yyjson_val *bc_water_cycle_rt_SourceDocument_get_unmodeled_processes(BcWaterCycleRt_SourceDocument view) {
  return yyjson_obj_get(view.value, "unmodeled_processes");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_PrepareInput;
static inline BcStatus bc_water_cycle_rt_PrepareInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_PrepareInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "PrepareInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_PrepareInput_get_source_project(BcWaterCycleRt_PrepareInput view) {
  return yyjson_obj_get(view.value, "source_project");
}
static inline yyjson_val *bc_water_cycle_rt_PrepareInput_get_profile_revision(BcWaterCycleRt_PrepareInput view) {
  return yyjson_obj_get(view.value, "profile_revision");
}
static inline yyjson_val *bc_water_cycle_rt_PrepareInput_get_policy_revision(BcWaterCycleRt_PrepareInput view) {
  return yyjson_obj_get(view.value, "policy_revision");
}
static inline yyjson_val *bc_water_cycle_rt_PrepareInput_get_building_description_revision(BcWaterCycleRt_PrepareInput view) {
  return yyjson_obj_get(view.value, "building_description_revision");
}
static inline yyjson_val *bc_water_cycle_rt_PrepareInput_get_source_artifact(BcWaterCycleRt_PrepareInput view) {
  return yyjson_obj_get(view.value, "source_artifact");
}
static inline yyjson_val *bc_water_cycle_rt_PrepareInput_get_reason(BcWaterCycleRt_PrepareInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_PreparedModel;
static inline BcStatus bc_water_cycle_rt_PreparedModel_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_PreparedModel *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "PreparedModel", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_id(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_workspace_id(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_project_id(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_created_at(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_created_by(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_source_project(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "source_project");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_context_project(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "context_project");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_profile(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "profile");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_policy(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "policy");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_building_description(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "building_description");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_source_artifact(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "source_artifact");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_source_document(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "source_document");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_root_evidence(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "root_evidence");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_model_input_hash(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "model_input_hash");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_water_input_candidates(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "water_input_candidates");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_factor_records(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "factor_records");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_support_evidence(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "support_evidence");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_attribution(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "attribution");
}
static inline yyjson_val *bc_water_cycle_rt_PreparedModel_get_content_hash(BcWaterCycleRt_PreparedModel view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_ReviewInput;
static inline BcStatus bc_water_cycle_rt_ReviewInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_ReviewInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "ReviewInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_ReviewInput_get_source_project(BcWaterCycleRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "source_project");
}
static inline yyjson_val *bc_water_cycle_rt_ReviewInput_get_model_revision(BcWaterCycleRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "model_revision");
}
static inline yyjson_val *bc_water_cycle_rt_ReviewInput_get_decision(BcWaterCycleRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "decision");
}
static inline yyjson_val *bc_water_cycle_rt_ReviewInput_get_accepted_evidence_review_revisions(BcWaterCycleRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "accepted_evidence_review_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_ReviewInput_get_reason(BcWaterCycleRt_ReviewInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_BindInput;
static inline BcStatus bc_water_cycle_rt_BindInput_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_BindInput *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "BindInput", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_source_project(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "source_project");
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_prepared_model_revision(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "prepared_model_revision");
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_expected_binding_revision(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "expected_binding_revision");
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_water_input_revisions(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "water_input_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_factor_revisions(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "factor_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_accepted_review_revisions(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "accepted_review_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_resource_revisions(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindInput_get_reason(BcWaterCycleRt_BindInput view) {
  return yyjson_obj_get(view.value, "reason");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_Binding;
static inline BcStatus bc_water_cycle_rt_Binding_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_Binding *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "Binding", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_id(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_workspace_id(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_project_id(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_created_at(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_created_by(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_cycle_id(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "cycle_id");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_prepared_model_revision(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "prepared_model_revision");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_water_inputs(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "water_inputs");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_resource_revisions(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_record_pins(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "record_pins");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_current_heads(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "current_heads");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_source_artifacts(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_reason(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "reason");
}
static inline yyjson_val *bc_water_cycle_rt_Binding_get_content_hash(BcWaterCycleRt_Binding view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_BindingSources;
static inline BcStatus bc_water_cycle_rt_BindingSources_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_BindingSources *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "BindingSources", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_project_id(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_prepared_model_revision(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "prepared_model_revision");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_source_project(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "source_project");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_current_binding_revision(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "current_binding_revision");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_water_input_revisions(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "water_input_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_factor_revisions(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "factor_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_resource_revisions(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "resource_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_accepted_review_revisions(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "accepted_review_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_BindingSources_get_review_records(BcWaterCycleRt_BindingSources view) {
  return yyjson_obj_get(view.value, "review_records");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_SnapshotCapture;
static inline BcStatus bc_water_cycle_rt_SnapshotCapture_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_SnapshotCapture *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "SnapshotCapture", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_id(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_workspace_id(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_project_id(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_created_at(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_created_by(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_snapshot(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_scenario_revision(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_profile_revision(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "profile_revision");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_policy_revision(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "policy_revision");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_binding_revisions(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "binding_revisions");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_attributions(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "attributions");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_record_pins(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "record_pins");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_source_artifacts(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "source_artifacts");
}
static inline yyjson_val *bc_water_cycle_rt_SnapshotCapture_get_content_hash(BcWaterCycleRt_SnapshotCapture view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_AttributionView;
static inline BcStatus bc_water_cycle_rt_AttributionView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_AttributionView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "AttributionView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_cycle_id(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "cycle_id");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_model_id(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "model_id");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_source_sha256(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "source_sha256");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_scope_id(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_interval(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "interval");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_external_inflow_m3(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "external_inflow_m3");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_wastewater_outflow_m3(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "wastewater_outflow_m3");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_opening_stock_m3(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "opening_stock_m3");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_closing_stock_m3(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "closing_stock_m3");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_loss_m3(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "loss_m3");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_balance_residual_m3(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "balance_residual_m3");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_ports(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "ports");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_internal_transfers(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "internal_transfers");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_unmodeled_processes(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "unmodeled_processes");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_process_coverage(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "process_coverage");
}
static inline yyjson_val *bc_water_cycle_rt_AttributionView_get_contributes_to_ledger(BcWaterCycleRt_AttributionView view) {
  return yyjson_obj_get(view.value, "contributes_to_ledger");
}
typedef struct { yyjson_val *value; } BcWaterCycleRt_SourceChecksView;
static inline BcStatus bc_water_cycle_rt_SourceChecksView_decode(BcSchemaRegistry *registry, yyjson_val *value, BcWaterCycleRt_SourceChecksView *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "water_cycle_rt", "SourceChecksView", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_water_cycle_rt_SourceChecksView_get_snapshot(BcWaterCycleRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "snapshot");
}
static inline yyjson_val *bc_water_cycle_rt_SourceChecksView_get_capture(BcWaterCycleRt_SourceChecksView view) {
  return yyjson_obj_get(view.value, "capture");
}
typedef struct { yyjson_val *value; } BcReviewBatchRt_Root;
static inline BcStatus bc_review_batch_rt_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcReviewBatchRt_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "review_batch_rt", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
typedef struct { yyjson_val *value; } BcReviewBatchRt_ReviewBatchItem;
static inline BcStatus bc_review_batch_rt_ReviewBatchItem_decode(BcSchemaRegistry *registry, yyjson_val *value, BcReviewBatchRt_ReviewBatchItem *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "review_batch_rt", "ReviewBatchItem", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchItem_get_request(BcReviewBatchRt_ReviewBatchItem view) {
  return yyjson_obj_get(view.value, "request");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchItem_get_previous_review_revision(BcReviewBatchRt_ReviewBatchItem view) {
  return yyjson_obj_get(view.value, "previous_review_revision");
}
typedef struct { yyjson_val *value; } BcReviewBatchRt_ReviewBatchRequest;
static inline BcStatus bc_review_batch_rt_ReviewBatchRequest_decode(BcSchemaRegistry *registry, yyjson_val *value, BcReviewBatchRt_ReviewBatchRequest *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "review_batch_rt", "ReviewBatchRequest", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchRequest_get_project_revision(BcReviewBatchRt_ReviewBatchRequest view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchRequest_get_scenario_revision(BcReviewBatchRt_ReviewBatchRequest view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchRequest_get_items(BcReviewBatchRt_ReviewBatchRequest view) {
  return yyjson_obj_get(view.value, "items");
}
typedef struct { yyjson_val *value; } BcReviewBatchRt_ReviewBatchReceipt;
static inline BcStatus bc_review_batch_rt_ReviewBatchReceipt_decode(BcSchemaRegistry *registry, yyjson_val *value, BcReviewBatchRt_ReviewBatchReceipt *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "review_batch_rt", "ReviewBatchReceipt", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_id(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "id");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_workspace_id(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "workspace_id");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_project_id(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "project_id");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_created_at(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "created_at");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_created_by(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "created_by");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_project_revision(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "project_revision");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_scenario_revision(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "scenario_revision");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_items(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "items");
}
static inline yyjson_val *bc_review_batch_rt_ReviewBatchReceipt_get_content_hash(BcReviewBatchRt_ReviewBatchReceipt view) {
  return yyjson_obj_get(view.value, "content_hash");
}
typedef struct { yyjson_val *value; } BcTemplateAnnualEnergy_Root;
static inline BcStatus bc_template_annual_energy_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcTemplateAnnualEnergy_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "template_annual_energy", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_template_annual_energy_Root_get_record_id(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "record_id");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_evidence_ref(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_scope_id(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_service_id(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "service_id");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_input_kind(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "input_kind");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_carrier_id(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "carrier_id");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_calendar_year(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "calendar_year");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_value(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_unit(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "unit");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_energy_boundary(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "energy_boundary");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_model_revision_ref(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "model_revision_ref");
}
static inline yyjson_val *bc_template_annual_energy_Root_get_conversion_ref(BcTemplateAnnualEnergy_Root view) {
  return yyjson_obj_get(view.value, "conversion_ref");
}
typedef struct { yyjson_val *value; } BcTemplateAnnualWater_Root;
static inline BcStatus bc_template_annual_water_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcTemplateAnnualWater_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "template_annual_water", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_template_annual_water_Root_get_record_id(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "record_id");
}
static inline yyjson_val *bc_template_annual_water_Root_get_evidence_ref(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_template_annual_water_Root_get_scope_id(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_template_annual_water_Root_get_service_boundary(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "service_boundary");
}
static inline yyjson_val *bc_template_annual_water_Root_get_calendar_year(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "calendar_year");
}
static inline yyjson_val *bc_template_annual_water_Root_get_value(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_template_annual_water_Root_get_unit(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "unit");
}
static inline yyjson_val *bc_template_annual_water_Root_get_water_source(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "water_source");
}
static inline yyjson_val *bc_template_annual_water_Root_get_factor_ref(BcTemplateAnnualWater_Root view) {
  return yyjson_obj_get(view.value, "factor_ref");
}
typedef struct { yyjson_val *value; } BcTemplateEquipmentSchedule_Root;
static inline BcStatus bc_template_equipment_schedule_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcTemplateEquipmentSchedule_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "template_equipment_schedule", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_record_id(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "record_id");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_evidence_ref(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_equipment_id(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "equipment_id");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_system_id(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "system_id");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_description(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "description");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_model_ref(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "model_ref");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_count(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "count");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_reference_size(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "reference_size");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_service_life_years(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "service_life_years");
}
static inline yyjson_val *bc_template_equipment_schedule_Root_get_age_at_start_years(BcTemplateEquipmentSchedule_Root view) {
  return yyjson_obj_get(view.value, "age_at_start_years");
}
typedef struct { yyjson_val *value; } BcTemplateLifecycleEvents_Root;
static inline BcStatus bc_template_lifecycle_events_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcTemplateLifecycleEvents_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "template_lifecycle_events", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_record_id(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "record_id");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_evidence_ref(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_physical_item_ref(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "physical_item_ref");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_event_type(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "event_type");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_time_years(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "time_years");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_affected_fraction(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "affected_fraction");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_incoming_product_ref(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "incoming_product_ref");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_route_ref(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "route_ref");
}
static inline yyjson_val *bc_template_lifecycle_events_Root_get_event_count_included(BcTemplateLifecycleEvents_Root view) {
  return yyjson_obj_get(view.value, "event_count_included");
}
typedef struct { yyjson_val *value; } BcTemplateMaterialSchedule_Root;
static inline BcStatus bc_template_material_schedule_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcTemplateMaterialSchedule_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "template_material_schedule", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_template_material_schedule_Root_get_source_item_id(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "source_item_id");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_scope_category(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "scope_category");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_description(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "description");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_value_state(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "value_state");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_quantity(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "quantity");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_unit(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "unit");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_quantity_basis(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "quantity_basis");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_product_ref(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "product_ref");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_evidence_ref(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_density_kg_m3(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "density_kg_m3");
}
static inline yyjson_val *bc_template_material_schedule_Root_get_thickness_m(BcTemplateMaterialSchedule_Root view) {
  return yyjson_obj_get(view.value, "thickness_m");
}
typedef struct { yyjson_val *value; } BcTemplateSourceIntensity_Root;
static inline BcStatus bc_template_source_intensity_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcTemplateSourceIntensity_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "template_source_intensity", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_template_source_intensity_Root_get_record_id(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "record_id");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_evidence_ref(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_scope_id(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "scope_id");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_service_id(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "service_id");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_value(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "value");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_unit(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "unit");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_area_revision_ref(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "area_revision_ref");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_period_years(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "period_years");
}
static inline yyjson_val *bc_template_source_intensity_Root_get_model_revision_ref(BcTemplateSourceIntensity_Root view) {
  return yyjson_obj_get(view.value, "model_revision_ref");
}
typedef struct { yyjson_val *value; } BcTemplateTransportLegs_Root;
static inline BcStatus bc_template_transport_legs_Root_decode(BcSchemaRegistry *registry, yyjson_val *value, BcTemplateTransportLegs_Root *out, BcError *error) {
  if (!out) return bc_error(error, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Output view is required");
  out->value = NULL;
  BcStatus status = bc_schema_validate(registry, "template_transport_legs", "@root", value, error);
  if (status == BC_OK) out->value = value;
  return status;
}
static inline yyjson_val *bc_template_transport_legs_Root_get_record_id(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "record_id");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_evidence_ref(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "evidence_ref");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_shipment_id(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "shipment_id");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_leg_id(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "leg_id");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_sequence(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "sequence");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_origin(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "origin");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_destination(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "destination");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_activity_basis(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "activity_basis");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_mass_t(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "mass_t");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_distance_km(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "distance_km");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_vehicle_km(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "vehicle_km");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_trip_count(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "trip_count");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_distance_per_trip_km(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "distance_per_trip_km");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_fuel_quantity(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "fuel_quantity");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_fuel_unit(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "fuel_unit");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_factor_ref(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "factor_ref");
}
static inline yyjson_val *bc_template_transport_legs_Root_get_factor_boundary(BcTemplateTransportLegs_Root view) {
  return yyjson_obj_get(view.value, "factor_boundary");
}
#endif
