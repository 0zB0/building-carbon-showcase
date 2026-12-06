import type { Base, EpdRt } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { hashRecord } from './canonical';
import { ref } from './inventory';

export interface EpdMetadataDraft {
  name: string;
  operator: string;
  documentId: string;
  standards: string[];
  pcrs: string[];
  validFrom: string;
  validUntil: string;
  verification: Base.DeclarationRevision['third_party_verification'];
  declarationStatus: Base.DeclarationRevision['declaration_status'];
  basisQuantity: string;
  basisUnitId: string;
  basisKind: Base.ReferenceBasis['basis_kind'];
  conditions: Base.ReferenceCondition[];
  includedComponentIds: string[];
  coverage: Base.ReferenceBasis['coverage_status'];
}

export type EpdContextDraft = Pick<
  EpdRt.ContextInput,
  | 'import_kind'
  | 'bindings'
  | 'source_identity'
  | 'source_version'
  | 'source_reference_unit'
  | 'reference_flow_id'
  | 'reference_flow_version'
  | 'representativeness'
  | 'source_scenario'
  | 'reason'
>;

/** Author explicit metadata. No source method, unit, variant or impact is inferred. */
export async function buildEpdContextInput(
  draft: EpdContextDraft,
  metadata: EpdMetadataDraft,
  source: EpdRt.Source,
  evidence: readonly Base.Evidence[],
  profile: Base.MethodologyProfileRevision,
  actor: string,
  timestamp: string,
): Promise<EpdRt.ContextInput> {
  if (
    !evidence.length ||
    evidence.some((item) => item.workspace_id !== profile.workspace_id) ||
    !evidence.some(
      (item) =>
        item.source_document_id === source.artifact_id &&
        item.source_content_hash === source.content_hash,
    )
  )
    throw new Error('Izberi dokazilo iz istega delovnega prostora za točen izvirni artefakt.');
  const unit = profile.module_registry.units.find((item) => item.unit_id === metadata.basisUnitId);
  if (!unit) throw new Error('Referenčna enota ni v pripetem projektnem registru.');
  const ids = new Set(evidence.map((item) => item.id));
  for (const condition of metadata.conditions)
    if (condition.evidence_ids.some((id) => !ids.has(id)))
      throw new Error('Vsak referenčni pogoj mora imeti izbrano točno dokazilo.');
  for (const binding of draft.bindings) {
    if (
      !profile.allowed_methods.some(
        (method) => method.method_revision_id === binding.method_revision_id,
      ) ||
      !profile.allowed_indicators.includes(binding.indicator_id) ||
      !profile.module_registry.units.some((item) => item.unit_id === binding.numerator_unit_id) ||
      binding.modules.some(
        (item) =>
          !profile.module_registry.modules.some(
            (module) => module.module_id === item.target_module_id,
          ),
      )
    )
      throw new Error('Izbrana metoda, kazalnik, enota ali modul ni v pripetem profilu.');
  }
  const common = () => ({
    id: crypto.randomUUID(),
    workspace_id: profile.workspace_id,
    created_at: timestamp,
    created_by: actor,
  });
  const declaration = await hashRecord({
    ...common(),
    declaration_id: crypto.randomUUID(),
    version: '1',
    program_operator_namespace: metadata.operator,
    program_document_id: metadata.documentId,
    standard_references: metadata.standards,
    pcr_references: metadata.pcrs,
    valid_from: metadata.validFrom,
    valid_until: metadata.validUntil,
    declaration_status: metadata.declarationStatus,
    third_party_verification: metadata.verification,
    evidence_ids: [...ids],
  });
  const variant = crypto.randomUUID();
  const product = await hashRecord({
    ...common(),
    product_id: crypto.randomUUID(),
    product_variant_id: variant,
    version: '1',
    name: metadata.name,
    declaration_revision_ids: [declaration.id],
    reference_basis: {
      quantity: metadata.basisQuantity,
      unit: {
        registry_revision_id: profile.module_registry.id,
        unit_id: unit.unit_id,
        dimension: unit.dimension,
      },
      basis_kind: metadata.basisKind,
      product_variant_id: variant,
      conditions: metadata.conditions,
      included_component_ids: metadata.includedComponentIds,
      coverage_status: metadata.coverage,
      evidence_ids: [...ids],
    },
    properties: [],
  });
  const result: EpdRt.ContextInput = {
    ...draft,
    source,
    profile_ref: ref(profile),
    product,
    declaration,
    evidence_refs: evidence.map(ref).sort((left, right) => left.id.localeCompare(right.id)),
  };
  validateContract('epd_rt', 'ContextInput', result);
  return result;
}

/** Reuse the authorized immutable source identity; uploading identical bytes is a new source ID. */
export function epdNormalizationRequest(context: EpdRt.Context): Base.ImportRequest {
  return {
    import_kind: context.import_kind,
    sources: [
      {
        kind: 'stored_artifact',
        artifact_id: context.source.artifact_id,
        content_hash: context.source.content_hash,
      },
    ],
    external_processing: 'forbidden',
    reason: `Normalize reviewed EPD context ${context.id}: ${context.reason}`.slice(0, 2000),
  };
}
