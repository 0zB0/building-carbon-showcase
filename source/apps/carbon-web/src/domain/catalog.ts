import type { Base } from '@building-carbon/contracts';
import { hashRecord } from './canonical';
import { validateContract } from '../api/client';
import { quantityMeaningCondition } from './ifcQuantities';

export interface CatalogEntry {
  name: string;
  operator: string;
  documentId: string;
  standard: string;
  pcr: string;
  validFrom: string;
  validUntil: string;
  verification: Base.DeclarationRevision['third_party_verification'];
  artifact: { id: string; content_hash: string };
  sourceText: string;
  locator?: Base.SourceLocator;
  claim: string;
  value: string;
  rawValue?: string;
  acquisition?: Base.DataStatus['acquisition'];
  declarationStatus?: Base.DeclarationRevision['declaration_status'];
  statusEvidence?: Base.Evidence;
  declarationVersion?: string;
  basisQuantity: string;
  basisUnit: Base.UnitRef;
  /** Explicit sourced measurement meaning; blank preserves legacy behavior. */
  quantitySemantics?: string;
  referenceConditions?: readonly Readonly<{ id: string; value: string }>[];
  numeratorUnit: Base.UnitRef;
  method: Base.MethodReference;
  indicator: string;
  coveredModuleIds: readonly string[];
  sourceScenario: string;
  representativeness: Base.DataStatus['representativeness'];
  property?: {
    id: string;
    namespace: string;
    revision: string;
    value: string;
    testNotApplicableReason: string;
  };
}
export async function buildCatalogEntry(
  input: CatalogEntry,
  workspaceId: string,
  actor: string,
  timestamp: string,
): Promise<Base.ManualCatalog> {
  const metadata = () => ({
    id: crypto.randomUUID(),
    workspace_id: workspaceId,
    created_at: timestamp,
    created_by: actor,
  });
  const evidence = await hashRecord({
    ...metadata(),
    source_document_id: input.artifact.id,
    source_content_hash: input.artifact.content_hash,
    locator: input.locator ?? { kind: 'manual' as const, reason: input.claim, author: actor },
    source_text: input.sourceText,
    supported_claim: input.claim,
  });
  const declaration = await hashRecord({
    ...metadata(),
    declaration_id: crypto.randomUUID(),
    version: input.declarationVersion ?? '1',
    program_operator_namespace: input.operator,
    program_document_id: input.documentId,
    standard_references: [input.standard],
    pcr_references: [input.pcr],
    valid_from: input.validFrom,
    valid_until: input.validUntil,
    declaration_status: input.declarationStatus ?? 'active',
    third_party_verification: input.verification,
    evidence_ids: [evidence.id, ...(input.statusEvidence ? [input.statusEvidence.id] : [])],
  });
  const variantId = crypto.randomUUID();
  const meaning = input.quantitySemantics?.trim();
  const basis: Base.ReferenceBasis = {
    quantity: input.basisQuantity,
    unit: input.basisUnit,
    basis_kind: 'declared_unit',
    product_variant_id: variantId,
    conditions: [
      ...(meaning ? [quantityMeaningCondition(meaning, input.basisUnit, evidence.id)] : []),
      ...(input.referenceConditions ?? []).map((condition) => ({
        property_namespace: 'urn:building-carbon:epd-source-condition',
        property_id: condition.id,
        property_revision: '1',
        operator: 'eq' as const,
        value: condition.value,
        evidence_ids: [evidence.id],
      })),
    ],
    included_component_ids: [],
    coverage_status: 'explicit',
    evidence_ids: [evidence.id],
  };
  const product = await hashRecord({
    ...metadata(),
    product_id: crypto.randomUUID(),
    product_variant_id: variantId,
    version: '1',
    name: input.name,
    declaration_revision_ids: [declaration.id],
    reference_basis: basis,
    properties: input.property
      ? [
          {
            property_id: input.property.id,
            property_namespace: input.property.namespace,
            property_revision: input.property.revision,
            value: input.property.value,
            evidence_ids: [evidence.id],
            reference_conditions: [],
            scaling: { mode: 'forbidden' as const, validity_conditions: [] },
            test_method: {
              kind: 'not_applicable' as const,
              reason: input.property.testNotApplicableReason,
            },
            applicability: { conditions: [], limitations: [] },
          },
        ]
      : [],
  });
  const impact = await hashRecord({
    ...metadata(),
    product_variant_id: variantId,
    declaration_revision_id: declaration.id,
    method: input.method,
    indicator_id: input.indicator,
    numerator_unit: input.numeratorUnit,
    module_registry_revision_id: input.basisUnit.registry_revision_id,
    covered_module_ids: input.coveredModuleIds,
    source_scenario_id: input.sourceScenario,
    reference_basis: basis,
    declaration_state: 'declared' as const,
    raw_value: input.rawValue ?? input.value,
    raw_code: 'declared',
    value: input.value,
    evidence_ids: [evidence.id],
    status: {
      acquisition: input.acquisition ?? 'manual',
      review: 'candidate' as const,
      representativeness: input.representativeness,
    },
  });
  const catalog: Base.ManualCatalog = {
    products: [product],
    declarations: [declaration],
    impacts: [impact],
    evidence: [evidence],
  };
  validateContract('base', 'ManualCatalog', catalog);
  return catalog;
}
