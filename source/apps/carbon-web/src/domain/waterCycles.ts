import type { Base, WaterCycleRt, WholeLife } from '@building-carbon/contracts';
import type { ApiClient } from '../api/client';
import { ApiError, validateContract } from '../api/client';
import { hashRecord, wholeLifeRecordHash } from './canonical';
import { samePin } from './epdSourceSets';
import { ref } from './inventory';

export type WaterInputsResource = Extract<
  WholeLife.ExtensionResourceRevision,
  { resource_type: 'operational_inputs' }
>;
export type WaterModelsResource = Extract<
  WholeLife.ExtensionResourceRevision,
  { resource_type: 'operational_models' }
>;
export type WaterEvidenceCatalog = Extract<
  Base.RevisionedResource,
  { resource_type: 'manual_catalog' }
>;

export async function waterEvidenceCatalog(
  api: ApiClient,
  project: Base.Project,
  signal?: AbortSignal,
): Promise<WaterEvidenceCatalog | null> {
  try {
    const value = (
      await api.call('getProjectResource', {
        path: { id: project.project_id, resource_type: 'manual_catalog' },
        signal,
      })
    ).data;
    if (
      value.resource_type !== 'manual_catalog' ||
      value.project_id !== project.project_id ||
      value.workspace_id !== project.workspace_id ||
      (await hashRecord(value)).content_hash !== value.content_hash
    )
      throw new Error('Projektni katalog dokazil nima točnega obsega in pečata.');
    return value;
  } catch (error) {
    if (error instanceof ApiError && error.status === 404) return null;
    throw error;
  }
}

export function attachWaterEvidence(
  model: WaterCycleRt.PreparedModel,
  catalog: WaterEvidenceCatalog | null,
  reason: string,
): Base.ResourceWriteRequest {
  const payload = catalog?.payload ?? { products: [], declarations: [], impacts: [], evidence: [] };
  const previous = payload.evidence.find((e) => e.id === model.root_evidence.id);
  if (previous && !samePin(previous, model.root_evidence))
    throw new Error('Dokazilo z isto identiteto ima drugo vsebino.');
  const body: Base.ResourceWriteRequest = {
    resource_type: 'manual_catalog',
    previous_revision: catalog ? ref(catalog) : null,
    payload: {
      ...payload,
      evidence: previous ? payload.evidence : [...payload.evidence, model.root_evidence],
    },
    reason,
  };
  validateContract('base', 'ResourceWriteRequest', body);
  return body;
}

export function waterCycleOptIn(profile: Base.MethodologyProfileRevision): boolean {
  const rules = profile.rules.filter((r) => r.strategy_id === 'water_cycle_external_owners_v1');
  if (profile.normative_compliance_claim || rules.length !== 1) return false;
  const rule = rules[0];
  const literal = (value: unknown, text: string) =>
    !!value && typeof value === 'object' && 'literal' in value && value.literal === text;
  return (
    rule.rule_kind === 'other' &&
    rule.strategy_revision === '1' &&
    rule.choice_status === 'project_choice' &&
    rule.verification_status === 'explicit_project_convention' &&
    literal(rule.parameters.source_kind, 'building-carbon-water-cycle-source') &&
    literal(rule.parameters.source_version, '0.1.0') &&
    rule.parameters.balance_tolerance_m3 === '0' &&
    literal(
      rule.parameters.arithmetic_recipe,
      'BASE28_HALF_EVEN_node_and_external_port_totals_v1',
    ) &&
    rule.parameters.internal_transfer_numeric_owner === false
  );
}

export async function waterResource<T extends 'operational_models' | 'operational_inputs'>(
  api: ApiClient,
  projectId: string,
  type: T,
  signal?: AbortSignal,
): Promise<{
  slot: WholeLife.ResourceSlot;
  current: Extract<WholeLife.ExtensionResourceRevision, { resource_type: T }> | null;
}> {
  const slot = (
    await api.call('getWholeLifeResourceSlot', {
      path: { project_id: projectId, resource_type: type },
      signal,
    })
  ).data;
  const current = slot.current_revision
    ? (
        await api.call('getWholeLifeResourceRevision', {
          path: { id: slot.current_revision.revision.id },
          signal,
        })
      ).data
    : null;
  if (
    slot.project_id !== projectId ||
    slot.resource_type !== type ||
    (current &&
      (current.project_id !== projectId ||
        current.resource_type !== type ||
        !samePin(current, slot.current_revision!.revision) ||
        (await wholeLifeRecordHash(current)) !== current.content_hash))
  )
    throw new Error('Vodni vir ne pripada projektu ali nima točno pripete vsebine.');
  return {
    slot,
    current: current as Extract<WholeLife.ExtensionResourceRevision, { resource_type: T }> | null,
  };
}

export async function verifyWaterModel(
  model: WaterCycleRt.PreparedModel,
  project: Base.Project,
): Promise<void> {
  validateContract('water_cycle_rt', 'PreparedModel', model);
  if (
    model.workspace_id !== project.workspace_id ||
    model.project_id !== project.project_id ||
    model.context_project.project_id !== project.project_id ||
    model.context_project.workspace_id !== project.workspace_id ||
    model.profile.id !== model.context_project.methodology_profile_revision_id ||
    !waterCycleOptIn(model.profile) ||
    !samePin(model.source_project, model.context_project) ||
    model.root_evidence.id !== model.id ||
    model.root_evidence.source_document_id !== model.source_artifact.artifact_id ||
    model.root_evidence.source_content_hash !== model.source_artifact.sha256 ||
    (await hashRecord(model)).content_hash !== model.content_hash ||
    (await hashRecord(model.root_evidence)).content_hash !== model.root_evidence.content_hash
  )
    throw new Error(
      'Vodni model nima doslednega projektnega obsega, izvirnika in nespremenljivega pečata.',
    );
}

export async function verifyWaterBindingSources(
  view: WaterCycleRt.BindingSources,
  model: WaterCycleRt.PreparedModel,
): Promise<void> {
  validateContract('water_cycle_rt', 'BindingSources', view);
  if (view.project_id !== model.project_id || !samePin(view.prepared_model_revision, model))
    throw new Error('Prikazane odobritve niso pripete na izbrani vodni model.');
  const pins = new Map(
    view.accepted_review_revisions.map((p) => [`${p.namespace}/${p.kind}/${p.id}`, p]),
  );
  const seen = new Set<string>();
  for (const item of view.review_records) {
    const key = `${item.namespace}/${item.kind}/${item.revision.id}`;
    const expected = pins.get(key);
    const digest =
      item.namespace === 'base'
        ? (await hashRecord(item.record)).content_hash
        : await wholeLifeRecordHash(item.record);
    if (
      seen.has(key) ||
      !expected ||
      item.revision.id !== item.record.id ||
      !samePin(item.revision, expected) ||
      digest !== item.revision.content_hash ||
      item.record.decision !== 'accepted'
    )
      throw new Error('Končna odobritev nima točnega sprejetega zapisa in pripetega SHA-256.');
    seen.add(key);
  }
  if (
    pins.size !== view.accepted_review_revisions.length ||
    seen.size !== pins.size ||
    new Set(view.resource_revisions.map((r) => r.resource_type)).size !== 3
  )
    throw new Error('Seznam končnih odobritev ali virov je podvojen oziroma nepopoln.');
}

export function waterBindRequest(
  model: WaterCycleRt.PreparedModel,
  sources: WaterCycleRt.BindingSources,
  reason: string,
): WaterCycleRt.BindInput {
  if (!samePin(sources.prepared_model_revision, model) || sources.project_id !== model.project_id)
    throw new Error('Najprej ponovno preberi odobritve za izbrani model.');
  const body: WaterCycleRt.BindInput = {
    source_project: sources.source_project,
    prepared_model_revision: ref(model),
    expected_binding_revision: sources.current_binding_revision,
    water_input_revisions: sources.water_input_revisions,
    factor_revisions: sources.factor_revisions,
    accepted_review_revisions: sources.accepted_review_revisions,
    resource_revisions: sources.resource_revisions,
    reason,
  };
  validateContract('water_cycle_rt', 'BindInput', body);
  return body;
}

export async function waterInputAdoption(
  model: WaterCycleRt.PreparedModel,
  slot: WholeLife.ResourceSlot,
  current: WaterInputsResource | null,
  reason: string,
): Promise<WholeLife.ResourceWriteRequest> {
  const candidates = model.water_input_candidates;
  const ids = new Set(candidates.map((w) => w.id));
  if (
    ids.size !== candidates.length ||
    slot.project_id !== model.project_id ||
    slot.resource_type !== 'operational_inputs'
  )
    throw new Error('Kandidati ali trenutni vodni vir nimajo pravilnega obsega.');
  const original = current?.payload ?? {
    demands: [],
    delivered: [],
    intensities: [],
    demand_conversions: [],
    energy_balances: [],
    water_inputs: [],
  };
  for (const candidate of candidates) {
    const previous = original.water_inputs.find((w) => w.id === candidate.id);
    if (
      previous &&
      (await wholeLifeRecordHash({ ...previous, review_state: 'candidate' })) !==
        (await wholeLifeRecordHash(candidate))
    )
      throw new Error(
        'Trenutni vodni vhod z isto identiteto ima spremenjeno količino ali vir. Najprej ponovno preglej model.',
      );
  }
  const body: WholeLife.ResourceWriteRequest = {
    expected_slot_etag: slot.slot_etag,
    expected_current_revision: current ? ref(current) : null,
    replacement: {
      resource_type: 'operational_inputs',
      payload: {
        ...original,
        water_inputs: [
          ...original.water_inputs.filter((w) => !ids.has(w.id)),
          ...candidates.map((w) => ({ ...w, review_state: 'accepted' as const })),
        ],
      },
    },
    reason,
  };
  validateContract('whole_life', 'ResourceWriteRequest', body);
  return body;
}

export async function freshWaterProject(api: ApiClient, expected: Base.Project, profileId: string) {
  const opened = await api.call('getProject', { path: { id: expected.project_id } });
  if (
    !opened.etag ||
    opened.data.status !== 'active' ||
    opened.data.project_id !== expected.project_id ||
    opened.data.workspace_id !== expected.workspace_id ||
    opened.data.methodology_profile_revision_id !== profileId
  )
    throw new Error(
      'Projekt ali izbrani metodološki profil se je spremenil. Ponovno preberi trenutne podatke.',
    );
  return opened;
}
