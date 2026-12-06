import type { Base, IfcRt } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import type { ApiClient } from '../api/client';
import { canonicalBase, hashRecord } from './canonical';
import type { IfcInterpretationContext } from './ifcInterpretation';
import { ref } from './inventory';

export const IFC_QUANTITY_ALGORITHM = 'carbon.ifc.filled-orthogonal-solids/1.0.0';
type Kind = Exclude<IfcRt.QuantityInterpretationInput['accepted_measurement_semantics'], 'none'>;
const meanings: Record<string, string> = {
  installed_net_volume: 'Neto vgrajeni volumen',
  installed_gross_volume: 'Bruto volumen pred odprtinami',
  installed_net_area: 'Izvorna neto površina brez določene smeri',
  installed_gross_area: 'Izvorna bruto površina brez določene smeri',
  installed_net_side_area: 'Neto površina ene strani',
  installed_gross_side_area: 'Bruto površina ene strani',
  installed_net_footprint_area: 'Neto tlorisna površina',
  installed_gross_footprint_area: 'Bruto tlorisna površina',
  installed_total_surface_area: 'Vse zunanje ploskve z razkritji odprtin',
  installed_net_mass: 'Neto vgrajena masa',
  installed_gross_mass: 'Bruto masa pred odprtinami',
  layer_net_volume: 'Absolutni neto volumen sloja',
  constituent_net_volume: 'Absolutni neto volumen sestavine',
  assembly_net_volume: 'Neto volumen popolne sestave',
};
export interface QuantityMeaningOption {
  readonly value: string;
  readonly label: string;
  readonly dimension: Base.UnitRef['dimension'];
}
export const quantityMeaningOptions: readonly QuantityMeaningOption[] = Object.entries(
  meanings,
).map(([value, label]) => ({
  value,
  label,
  dimension: value.includes('mass') ? 'mass' : value.includes('volume') ? 'volume' : 'area',
}));
export function quantityMeaningCondition(
  value: string,
  unit: Base.UnitRef,
  evidenceId: string,
): Base.ReferenceCondition {
  if (
    !quantityMeaningOptions.some(
      (item) => item.value === value && item.dimension === unit.dimension,
    )
  )
    throw new Error('Merski pomen faktorja se ne ujema z izbrano referenčno enoto.');
  return {
    property_namespace: 'urn:building-carbon:quantity-semantics',
    property_id: 'quantity_semantics',
    property_revision: '1',
    operator: 'eq',
    value,
    evidence_ids: [evidenceId],
  };
}
export const ifcQuantityMeaning = (quantity: Base.QuantityObservation): string =>
  meanings[quantity.quantity_semantics] ?? quantity.quantity_semantics;
export const ifcQuantityOrigin = (quantity: Base.QuantityObservation): string =>
  quantity.method === 'ifc_qto'
    ? 'Izvorni IFC QTO'
    : quantity.method === 'geometry'
      ? 'Preverjeni polni solidi'
      : quantity.method === 'assembly_derivation'
        ? 'Dokazana razdelitev ali sestava'
        : quantity.method;
const pin = (a: Base.RevisionRef | null | undefined, b: Base.RevisionRef | null | undefined) =>
  a == null || b == null
    ? a == null && b == null
    : a.id === b.id && a.content_hash === b.content_hash;
const inSection = (
  dataset: Base.DatasetManifest,
  kind: Base.DatasetRecordKind,
  value: Base.RevisionRef,
) =>
  dataset.sections.some(
    (section) => section.kind === kind && section.record_refs.some((r) => pin(r, value)),
  );
const kindMatches = (
  kind: Kind,
  q: Base.QuantityObservation,
  basis: IfcRt.QuantityDerivationProof['basis'],
) => {
  const suffix = q.net_gross === 'gross' ? 'gross' : 'net';
  if (q.method === 'ifc_qto') {
    const role =
      q.unit?.dimension === 'mass' ? 'mass' : q.unit?.dimension === 'volume' ? 'volume' : 'area';
    return (
      basis === 'source_qto' &&
      kind === `source_qto_${suffix}_${role}` &&
      q.algorithm_revision === 'carbon.ifc.exact-qto/1.0.0'
    );
  }
  if (q.algorithm_revision !== IFC_QUANTITY_ALGORITHM) return false;
  if (q.method === 'assembly_derivation')
    return (
      kind === q.quantity_semantics &&
      kind === `${basis}_net_volume` &&
      ['layer', 'constituent', 'assembly'].includes(basis)
    );
  if (q.method !== 'geometry' || basis !== 'geometry') return false;
  return kind === `geometry_${q.quantity_semantics.replace(/^installed_/u, '')}`;
};

export function assertIfcQuantityContext(
  source: IfcInterpretationContext,
  resource: Base.RevisionedResource | null,
): void {
  const { project, dataset, model, element, material, profile } = source;
  if (
    [dataset, model, element, material, profile].some(
      (r) => r.workspace_id !== project.workspace_id,
    ) ||
    project.status !== 'active' ||
    dataset.state !== 'accepted' ||
    project.methodology_profile_revision_id !== profile.id ||
    !project.active_dataset_revision_refs.some((r) => pin(r, dataset)) ||
    !inSection(dataset, 'model_revision', model) ||
    !inSection(dataset, 'element_revision', element) ||
    !inSection(dataset, 'material_use', material) ||
    !pin(element.model_revision, model) ||
    material.element_revision_id !== element.id ||
    material.inclusion !== 'unresolved' ||
    (material.fraction !== undefined && material.fraction !== '1') ||
    !dataset.artifacts.some(
      (a) =>
        a.artifact_id === model.source_artifact_id &&
        a.content_hash === model.source_hash &&
        a.role === 'source_model',
    )
  )
    throw new Error(
      'Projekt, zbirka, model, element in nerešena postavka morajo pripadati isti točni reviziji.',
    );
  if (
    resource &&
    (resource.resource_type !== 'quantity_selections' ||
      resource.project_id !== project.project_id ||
      resource.workspace_id !== project.workspace_id)
  )
    throw new Error('Izbor količin pripada drugemu projektu ali drugi vrsti vira.');
}
async function verifyContextHashes(source: IfcInterpretationContext): Promise<void> {
  for (const record of [
    source.project,
    source.dataset,
    source.model,
    source.element,
    source.material,
    source.profile,
  ])
    if ((await hashRecord(record)).content_hash !== record.content_hash)
      throw new Error('Prikazana pripeta revizija nima veljavnega vsebinskega hasha.');
}

export async function verifyIfcQuantityProof(
  source: IfcInterpretationContext,
  quantity: Base.QuantityObservation,
  proof: IfcRt.QuantityDerivationProof,
): Promise<void> {
  validateContract('ifc_rt', 'QuantityDerivationProof', proof);
  assertIfcQuantityContext(source, null);
  await verifyContextHashes(source);
  if (
    proof.workspace_id !== source.project.workspace_id ||
    proof.project_id !== source.project.project_id ||
    proof.id !== quantity.id ||
    !inSection(source.dataset, 'quantity', quantity) ||
    quantity.subject_id !== source.element.id ||
    !pin(proof.material_use_revision, source.material) ||
    !pin(proof.element_revision, source.element) ||
    !pin(proof.model_revision, source.model) ||
    proof.source_artifact.id !== source.model.source_artifact_id ||
    proof.source_artifact.content_hash !== source.model.source_hash ||
    canonicalBase(proof.quantity) !== canonicalBase(quantity) ||
    !kindMatches(proof.measurement_kind, quantity, proof.basis) ||
    (quantity.method === 'ifc_qto'
      ? proof.geometry_settings !== null
      : proof.geometry_quality !== 'usable' ||
        quantity.geometry_quality !== 'usable' ||
        proof.geometry_settings?.algorithm_revision !== IFC_QUANTITY_ALGORITHM ||
        proof.geometry_settings.source_schema !== source.model.schema_id ||
        !proof.geometry_settings.opening_subtractions) ||
    proof.source_step_ids.length !== new Set(proof.source_step_ids).size ||
    proof.source_inputs.length !== proof.source_step_ids.length ||
    !proof.source_step_ids.every(
      (id) => proof.source_inputs.filter((v) => v.step_id === id).length === 1,
    ) ||
    proof.opening_step_ids.length !== new Set(proof.opening_step_ids).size ||
    proof.evidence_revisions.length !== quantity.evidence_ids.length ||
    !quantity.evidence_ids.every(
      (id) => proof.evidence_revisions.filter((e) => e.id === id).length === 1,
    ) ||
    (proof.component !== null &&
      !source.material.assembly_path.includes(proof.component.parent_physical_scope_id)) ||
    (await hashRecord(quantity)).content_hash !== quantity.content_hash ||
    (await hashRecord(proof)).content_hash !== proof.content_hash
  )
    throw new Error(
      'Dokaz količine se ne ujema s točno postavko, izvorom, merskim pomenom ali zgoščeno vrednostjo.',
    );
}

export function isUsableIfcQuantity(
  source: IfcInterpretationContext,
  q: Base.QuantityObservation,
): boolean {
  const dimension = q.quantity_semantics.includes('mass')
    ? 'mass'
    : q.quantity_semantics.includes('volume')
      ? 'volume'
      : q.quantity_semantics.includes('area')
        ? 'area'
        : null;
  const derived = q.method === 'geometry' || q.method === 'assembly_derivation';
  return (
    q.workspace_id === source.project.workspace_id &&
    q.subject_id === source.element.id &&
    q.quantity_semantics in meanings &&
    q.status.review === 'candidate' &&
    q.value_state === 'known' &&
    q.value !== undefined &&
    /^(0|[1-9][0-9]*)(\.[0-9]+)?$/u.test(q.value) &&
    q.net_gross !== 'unknown' &&
    dimension !== null &&
    q.unit?.registry_revision_id === source.profile.module_registry.id &&
    source.profile.module_registry.units.filter(
      (u) => u.unit_id === q.unit?.unit_id && u.dimension === dimension,
    ).length === 1 &&
    (derived
      ? q.algorithm_revision === IFC_QUANTITY_ALGORITHM && q.geometry_quality === 'usable'
      : q.method === 'ifc_qto' && q.algorithm_revision === 'carbon.ifc.exact-qto/1.0.0') &&
    inSection(source.dataset, 'quantity', q)
  );
}

/** Reads only the displayed immutable dataset. Every required Evidence pin,
 * section hash and canonical hash must agree; pagination cannot substitute a
 * newer dataset or silently leave a required locator/text undisplayed. */
export async function readIfcQuantityEvidence(
  api: ApiClient,
  source: IfcInterpretationContext,
  proof: IfcRt.QuantityDerivationProof,
  signal?: AbortSignal,
): Promise<readonly Base.Evidence[]> {
  const section = source.dataset.sections.find((s) => s.kind === 'evidence');
  if (!section) throw new Error('Pripeta zbirka nima dokazil.');
  const found = new Map<string, Base.Evidence>(),
    seen = new Set<string>();
  let cursor: string | undefined;
  for (let pageNumber = 0; pageNumber < 64; pageNumber++) {
    const page = (
      await api.call('listDatasetRecords', {
        path: { id: source.dataset.id },
        query: { kind: 'evidence', limit: 200, ...(cursor ? { cursor } : {}) },
        signal,
      })
    ).data;
    if (
      page.kind !== 'evidence' ||
      !pin(page.dataset_revision_ref, source.dataset) ||
      page.section_hash !== section.section_hash
    )
      throw new Error('Stran dokazil ne pripada prikazani nespremenljivi zbirki.');
    for (const evidence of page.items)
      if (proof.evidence_revisions.some((p) => pin(p, evidence))) {
        if (
          !inSection(source.dataset, 'evidence', evidence) ||
          (await hashRecord(evidence)).content_hash !== evidence.content_hash ||
          !source.dataset.artifacts.some(
            (a) =>
              a.artifact_id === evidence.source_document_id &&
              a.content_hash === evidence.source_content_hash,
          )
        )
          throw new Error('Dokazilo nima točnega pripetega izvora in veljavnega hasha.');
        found.set(evidence.id, evidence);
      }
    if (found.size === proof.evidence_revisions.length)
      return proof.evidence_revisions.map((p) => found.get(p.id)!);
    if (!page.next_cursor) break;
    if (seen.has(page.next_cursor)) throw new Error('Stran dokazil ponavlja isti kazalec.');
    seen.add(page.next_cursor);
    cursor = page.next_cursor;
  }
  throw new Error('Vsa točna dokazila še niso dostopna. Ponovi branje pripete zbirke.');
}

export async function ifcQuantityInput(
  source: IfcInterpretationContext,
  resource: Base.RevisionedResource | null,
  inclusion: 'included' | 'excluded',
  quantity: Base.QuantityObservation | null,
  proof: IfcRt.QuantityDerivationProof | null,
  reason: string,
  exclusionReason: string,
  rule: string,
): Promise<IfcRt.QuantityInterpretationInput> {
  assertIfcQuantityContext(source, resource);
  if (resource && (await hashRecord(resource)).content_hash !== resource.content_hash)
    throw new Error('Prikazani izbor količin nima veljavnega hasha.');
  if (!reason.trim()) throw new Error('Vnesi utemeljitev točnega pregleda.');
  if (inclusion === 'included') {
    if (!quantity || !proof || !isUsableIfcQuantity(source, quantity))
      throw new Error('Izberi točno znano količino in njen dokaz iste postavke.');
    await verifyIfcQuantityProof(source, quantity, proof);
  } else await verifyContextHashes(source);
  const body: IfcRt.QuantityInterpretationInput = {
    expected_project_revision: ref(source.project),
    source_dataset_revision: ref(source.dataset),
    model_revision: ref(source.model),
    source_material_use_revision: ref(source.material),
    expected_quantity_resource_revision: resource ? ref(resource) : null,
    inclusion,
    selected_quantity_revision: inclusion === 'included' && quantity ? ref(quantity) : null,
    quantity_derivation_revision: inclusion === 'included' && proof ? ref(proof) : null,
    accepted_measurement_semantics:
      inclusion === 'included' && proof ? proof.measurement_kind : 'none',
    quantity_acceptance:
      inclusion === 'excluded'
        ? 'none'
        : quantity?.method === 'geometry'
          ? 'accept_geometry_value'
          : quantity?.method === 'assembly_derivation'
            ? 'accept_assembly_value'
            : 'accept_source_value',
    reason,
    ...(inclusion === 'excluded' ? { exclusion_reason: exclusionReason, scope_rule_id: rule } : {}),
  };
  validateContract('ifc_rt', 'QuantityInterpretationInput', body);
  return body;
}

export async function verifyIfcQuantityReceipt(
  receipt: IfcRt.QuantityInterpretationReceipt,
  input: IfcRt.QuantityInterpretationInput,
  source: IfcInterpretationContext,
): Promise<void> {
  validateContract('ifc_rt', 'QuantityInterpretationReceipt', receipt);
  const included = input.inclusion === 'included',
    changed = (a: Base.RevisionRef | null, b: Base.RevisionRef | null) => a !== null && !pin(a, b);
  const artifacts = source.dataset.artifacts.map((a) => ({
    id: a.artifact_id,
    content_hash: a.content_hash,
  }));
  if (
    receipt.project_id !== source.project.project_id ||
    receipt.workspace_id !== source.project.workspace_id ||
    !pin(receipt.source_project_revision, input.expected_project_revision) ||
    !pin(receipt.source_dataset_revision, input.source_dataset_revision) ||
    !pin(receipt.model_revision, input.model_revision) ||
    !pin(receipt.source_material_use_revision, input.source_material_use_revision) ||
    !pin(receipt.source_quantity_revision, input.selected_quantity_revision) ||
    !pin(receipt.quantity_derivation_revision, input.quantity_derivation_revision) ||
    !pin(receipt.previous_quantity_resource_revision, input.expected_quantity_resource_revision) ||
    receipt.accepted_measurement_semantics !== input.accepted_measurement_semantics ||
    receipt.quantity_acceptance !== input.quantity_acceptance ||
    receipt.inclusion !== input.inclusion ||
    receipt.reason !== input.reason ||
    receipt.exclusion_reason !== input.exclusion_reason ||
    receipt.scope_rule_id !== input.scope_rule_id ||
    !changed(receipt.material_use_revision, input.source_material_use_revision) ||
    !changed(receipt.dataset_revision, input.source_dataset_revision) ||
    !changed(receipt.project_revision, input.expected_project_revision) ||
    (included
      ? !changed(receipt.quantity_revision, input.selected_quantity_revision) ||
        !receipt.quantity_selection_revision ||
        !receipt.quantity_review_revision ||
        !changed(receipt.quantity_resource_revision, input.expected_quantity_resource_revision)
      : receipt.quantity_revision !== null ||
        receipt.quantity_selection_revision !== null ||
        receipt.quantity_review_revision !== null ||
        !pin(receipt.quantity_resource_revision, input.expected_quantity_resource_revision)) ||
    receipt.source_artifacts.length !== artifacts.length ||
    new Set(receipt.source_artifacts.map((a) => a.id)).size !== artifacts.length ||
    !artifacts.every((a) => receipt.source_artifacts.some((b) => pin(a, b))) ||
    (await hashRecord(receipt)).content_hash !== receipt.content_hash
  )
    throw new Error(
      'Potrdilo ne ustreza prikazanemu dokazu, merskemu pomenu, izvorom in točnemu ukazu.',
    );
}
