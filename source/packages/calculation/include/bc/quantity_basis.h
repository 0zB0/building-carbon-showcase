#ifndef BC_QUANTITY_BASIS_H
#define BC_QUANTITY_BASIS_H
#include "bc/json.h"
#include "bc/schema.h"
/* New geometric/assembly and net/gross mass meanings require a sourced factor
 * basis. A shared unit such as m2 does not equate one side, footprint and all
 * exterior faces. Binding uses the existing frozen BASE.ReferenceCondition:
 * property_namespace=urn:building-carbon:quantity-semantics,
 * property_id=quantity_semantics, property_revision=1, operator=eq,
 * value=the exact QuantityObservation.quantity_semantics, evidence_ids nonempty.
 * The caller still validates ordinary reviews, source custody and full basis
 * equivalence. This pure check creates no approval or implicit conversion.
 * Legacy quantities without such a condition keep their previous behavior. */
BcStatus bc_quantity_basis_semantics(yyjson_val *quantity, yyjson_val *reference_basis,
                                      bool *required, bool *compatible, BcError *);
/* Adopted ProductProperty convention urn:building-carbon:quantity-basis/v1.
 * This derives scoped frozen facts, never a global density or a new approval.
 * Evidence callbacks validate the caller's current or captured authority. The
 * exact same resolver is used by mapping, source construction and frozen math.
 * Same-unit input retains the allocation-free legacy semantics check. */
typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    yyjson_val *quantity, *material_use, *product, *registry, *reference_basis;
    BcStatus (*evidence)(void *context, yyjson_val *ids, bool *accepted, BcError *);
    BcStatus (*step)(void *context, BcError *);
    void *context;
    /* Required only by the separately opted-in gross-solid/moisture paths. */
    yyjson_val *profile;
} BcQuantityBasisContext;
typedef struct {
    bool required, compatible, converted;
    const char *code;
    BcJson conversions; /* owned array, empty doc for a direct compatible path */
    char profile_marker[129]; /* nonempty only for the opt-in v2 strategy */
} BcQuantityBasisResult;
#define BC_QUANTITY_BASIS_MARKER_REASON "source_quantity_basis_v2/1; explicit_project_convention"
BcStatus bc_quantity_basis_resolve(const BcQuantityBasisContext *, BcQuantityBasisResult *, BcError *);
/* Physical transport only: a real volume-declared Product may independently
 * declare the existing reviewed VOLUME_DENSITY source path. Derive kg from
 * actual flow activity in the selected Quantity's unit. Neither the Product's
 * EPD basis nor its factor/Quantity is changed; no ConversionObservation is
 * manufactured or published. Only explicit net solid-volume semantics, exact
 * registered units and the caller's Evidence/scope/budget gates are supported. */
BcStatus bc_quantity_basis_transport_volume_mass(const BcQuantityBasisContext *, BcStringView,
                                                  BcString *mass_kg, BcError *);
BcStatus bc_quantity_basis_mapping(const BcQuantityBasisContext *, const BcQuantityBasisResult *, yyjson_val *mapping, BcError *);
void bc_quantity_basis_result_free(BcQuantityBasisResult *);
#endif
