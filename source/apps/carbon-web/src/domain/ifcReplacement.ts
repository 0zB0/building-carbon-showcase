import type { Base, IfcRt } from '@building-carbon/contracts';
import type { ApiClient } from '../api/client';
import { validateContract } from '../api/client';
import { canonicalBase, hashRecord, sha256 } from './canonical';
import { ref } from './inventory';

export const sameRevision = (a: Base.RevisionRef, b: Base.RevisionRef): boolean =>
  a.id === b.id && a.content_hash === b.content_hash;

export interface IfcReplacementDataset {
  manifest: Base.DatasetManifest;
  models: Base.ModelRevision[];
  elements: Base.ElementRevision[];
  materials: Base.MaterialUseRevision[];
  quantities: Base.QuantityObservation[];
  evidence: Base.Evidence[];
}

/** Read every page of the pinned section. A partial list cannot become an identity proposal. */
export async function readIfcReplacementDataset(
  api: ApiClient,
  revision: Base.RevisionRef,
  workspace: string,
  state: 'accepted' | 'prepared',
  signal?: AbortSignal,
): Promise<IfcReplacementDataset> {
  const manifest = (await api.call('getDatasetManifest', { path: { id: revision.id }, signal }))
    .data;
  if (
    !sameRevision(manifest, revision) ||
    manifest.workspace_id !== workspace ||
    manifest.state !== state ||
    (await hashRecord(manifest)).content_hash !== manifest.content_hash
  )
    throw new Error('Zbirka se ne ujema s pripeto revizijo, delovnim prostorom ali stanjem.');

  async function section<K extends Base.DatasetRecordKind>(kind: K) {
    const sections = manifest.sections.filter((item) => item.kind === kind);
    if (!sections.length) return [];
    if (sections.length !== 1) throw new Error('Zbirka vsebuje ponovljeno vrsto zapisov.');
    const declared = sections[0];
    if (declared.record_count > 100_000 || declared.record_count !== declared.record_refs.length)
      throw new Error('Deklarirano število zapisov ni podprto ali se ne ujema z referencami.');
    const expected = new Map(declared.record_refs.map((pin) => [pin.id, pin.content_hash]));
    if (expected.size !== declared.record_count)
      throw new Error('Zbirka vsebuje več revizij istega identifikatorja.');
    const values: Extract<Base.DatasetRecordsPage, { kind: K }>['items'][number][] = [];
    const cursors = new Set<string>();
    let cursor: string | undefined;
    do {
      signal?.throwIfAborted();
      const page = (
        await api.call('listDatasetRecords', {
          path: { id: revision.id },
          query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
          signal,
        })
      ).data;
      if (
        page.kind !== kind ||
        !sameRevision(page.dataset_revision_ref, revision) ||
        page.section_hash !== declared.section_hash ||
        (page.next_cursor !== null && (!page.items.length || cursors.has(page.next_cursor)))
      )
        throw new Error('Strani zapisov so nepopolne, ponovljene ali pripadajo drugi zbirki.');
      for (const item of page.items) {
        if (
          item.workspace_id !== workspace ||
          expected.get(item.id) !== item.content_hash ||
          (await hashRecord(item)).content_hash !== item.content_hash
        )
          throw new Error('Zapis se ne ujema s točno pripeto izvorno referenco.');
        expected.delete(item.id);
        values.push(item as (typeof values)[number]);
      }
      if (values.length > declared.record_count) throw new Error('Vrnjeno je preveč zapisov.');
      cursor = page.next_cursor ?? undefined;
      if (cursor) cursors.add(cursor);
    } while (cursor);
    if (expected.size || values.length !== declared.record_count)
      throw new Error('Pred pripravo povezav je treba prebrati celotno pripeto zbirko.');
    return values;
  }
  const [models, elements, materials, quantities, evidence] = await Promise.all([
    section('model_revision'),
    section('element_revision'),
    section('material_use'),
    section('quantity'),
    section('evidence'),
  ]);
  if (models.length !== 1) throw new Error('Izbrana zbirka mora vsebovati točno en model IFC.');
  if (
    elements.some((item) => !sameRevision(item.model_revision, models[0])) ||
    materials.some(
      (item) => !elements.some((element) => element.id === item.element_revision_id),
    ) ||
    !manifest.artifacts.some(
      (artifact) =>
        artifact.role === 'source_model' &&
        artifact.artifact_id === models[0].source_artifact_id &&
        artifact.content_hash === models[0].source_hash,
    )
  )
    throw new Error('Model, elementi in postavke nimajo enotne izvorne povezave.');
  return { manifest, models, elements, materials, quantities, evidence };
}

export async function verifyReplacementPreview(
  value: IfcRt.ReplacementPreview,
  project: Base.Project,
  expected?: IfcRt.ReplacementPreviewInput,
): Promise<void> {
  validateContract('ifc_rt', 'ReplacementPreview', value);
  const excluded = new Set(['id', 'created_at', 'created_by', 'preview_hash', 'expires_at']);
  const body = Object.fromEntries(Object.entries(value).filter(([key]) => !excluded.has(key)));
  if (
    value.workspace_id !== project.workspace_id ||
    value.project_id !== project.project_id ||
    (await sha256(canonicalBase(body))) !== value.preview_hash ||
    (expected &&
      (!sameRevision(value.source_project_revision, expected.expected_project_revision) ||
        !sameRevision(value.previous_model_revision, expected.previous_model_revision) ||
        !sameRevision(value.prepared_dataset_revision, expected.prepared_dataset_revision) ||
        value.import_id !== expected.import_id))
  )
    throw new Error(
      'Predogled zamenjave se ne ujema s projektom, zahtevkom ali vsebinskim odtisom.',
    );
}

export type IfcMappingGroup = IfcRt.IdentityMappingInput['groups'][number];
export function identityMappingInput(
  preview: IfcRt.ReplacementPreview,
  previous: IfcReplacementDataset,
  prepared: IfcReplacementDataset,
  groups: IfcMappingGroup[],
  reason: string,
  previousMapping: Base.RevisionRef | null = null,
): IfcRt.IdentityMappingInput {
  if (
    !sameRevision(previous.manifest, preview.previous_dataset_revision) ||
    !sameRevision(prepared.manifest, preview.prepared_dataset_revision) ||
    !sameRevision(previous.models[0], preview.previous_model_revision) ||
    !sameRevision(prepared.models[0], preview.new_model_revision)
  )
    throw new Error('Izbrani stari in novi zapisi niso iz istega predogleda.');
  const usedSource = new Set<string>(),
    usedTarget = new Set<string>();
  const owns = (
    pins: readonly Base.RevisionRef[],
    records: readonly { id: string; content_hash: string }[],
  ) => pins.every((pin) => records.some((item) => sameRevision(pin, item)));
  for (const group of groups) {
    const source = group.source_material_use_revisions,
      target = group.target_material_use_revisions;
    if (
      !owns(source, previous.materials) ||
      !owns(target, prepared.materials) ||
      (group.kind === 'one_to_one' && (source.length !== 1 || target.length !== 1)) ||
      (group.kind === 'split' && (source.length !== 1 || target.length < 2)) ||
      (group.kind === 'merge' && (source.length < 2 || target.length !== 1)) ||
      group.evidence_refs.some(
        (pin) =>
          ![...previous.evidence, ...prepared.evidence].some((item) => sameRevision(pin, item)),
      )
    )
      throw new Error(
        'Izberi izrecne, pripete postavke in dokazila z ustreznim razmerjem povezave.',
      );
    for (const [pins, used] of [
      [source, usedSource],
      [target, usedTarget],
    ] as const)
      for (const pin of pins) {
        if (used.has(pin.id)) throw new Error('Ista fizična postavka je izbrana večkrat.');
        used.add(pin.id);
      }
    if (
      (group.target_inclusion === 'included' && group.quantity_mode === 'none') ||
      (group.target_inclusion === 'excluded' &&
        (group.quantity_mode !== 'none' || group.transfer_product_mapping)) ||
      (group.quantity_mode === 'transfer_manual_override' &&
        (group.source_quantity_revisions.length !== source.length ||
          group.target_quantity_revisions.length !== 0)) ||
      (group.quantity_mode === 'target_source_qto' &&
        (group.target_quantity_revisions.length !== target.length ||
          !owns(group.target_quantity_revisions, prepared.quantities)))
    )
      throw new Error('Način prenosa zahteva izrecen izbor pripadajočih količin.');
  }
  const input = {
    preview_hash: preview.preview_hash,
    previous_mapping_revision: previousMapping,
    groups,
    reason,
  };
  validateContract('ifc_rt', 'IdentityMappingInput', input);
  return input;
}

export async function verifyIdentityMapping(
  value: IfcRt.IdentityMappingRevision,
  preview: IfcRt.ReplacementPreview,
): Promise<void> {
  validateContract('ifc_rt', 'IdentityMappingRevision', value);
  if (
    value.workspace_id !== preview.workspace_id ||
    value.project_id !== preview.project_id ||
    !sameRevision(value.preview_revision, { id: preview.id, content_hash: preview.preview_hash }) ||
    (await hashRecord(value)).content_hash !== value.content_hash
  )
    throw new Error('Načrt prenosa se ne ujema s projektom, predogledom ali vsebinskim odtisom.');
}

export function replacementConfirmation(
  mapping: IfcRt.IdentityMappingRevision,
  evidence: string[],
  subjects: string[],
  reason: string,
  decision: 'confirmed' | 'rejected' = 'confirmed',
): IfcRt.MappingConfirmInput {
  const exact = (selected: readonly string[], required: readonly string[]) =>
    selected.length === required.length &&
    new Set(selected).size === selected.length &&
    required.every((hash) => selected.includes(hash));
  if (
    mapping.status !== 'proposed' ||
    (decision === 'confirmed' &&
      (!exact(evidence, mapping.required_evidence_hashes) ||
        !exact(subjects, mapping.required_transfer_subject_hashes)))
  )
    throw new Error(
      'Vsako zahtevano dokazilo in vsaka nova številčna razlaga zahtevata ločeno potrditev.',
    );
  const input: IfcRt.MappingConfirmInput = {
    content_hash: mapping.content_hash,
    decision,
    accepted_evidence_hashes: evidence,
    accepted_transfer_subject_hashes: subjects,
    reason,
  };
  validateContract('ifc_rt', 'MappingConfirmInput', input);
  return input;
}

export async function verifyReplacementReceipt(
  value: IfcRt.ReplacementReceipt,
  project: Base.Project,
  preview?: IfcRt.ReplacementPreview,
  mapping?: IfcRt.IdentityMappingRevision,
  jobId?: string,
): Promise<void> {
  validateContract('ifc_rt', 'ReplacementReceipt', value);
  if (
    value.workspace_id !== project.workspace_id ||
    value.project_id !== project.project_id ||
    (await hashRecord(value)).content_hash !== value.content_hash ||
    (jobId && (value.job_id !== jobId || value.id !== jobId)) ||
    (preview &&
      (!sameRevision(value.preview_revision, {
        id: preview.id,
        content_hash: preview.preview_hash,
      }) ||
        !sameRevision(value.source_project_revision, preview.source_project_revision) ||
        !sameRevision(value.previous_model_revision, preview.previous_model_revision) ||
        !sameRevision(value.previous_dataset_revision, preview.previous_dataset_revision) ||
        value.import_id !== preview.import_id)) ||
    (mapping &&
      (!value.confirmed_mapping_revision ||
        !sameRevision(value.confirmed_mapping_revision, ref(mapping)) ||
        mapping.status !== 'confirmed'))
  )
    throw new Error(
      'Potrdilo objave se ne ujema z izbranim projektom, predogledom ali potrjenim načrtom.',
    );
}
