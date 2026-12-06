import type { Base, Ui, PhysicalRt } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import type { ApiClient } from '../api/client';
import { canonicalBase, hashRecord, sha256 } from './canonical';
import { ref } from './inventory';

export const samePhysicalPin = (a: Base.RevisionRef, b: Base.RevisionRef) =>
  a.id === b.id && a.content_hash === b.content_hash;
export type PhysicalResourceType = 'transport_plan' | 'lifecycle_plan' | 'energy_inputs';
export type PhysicalResource<T extends PhysicalResourceType> = Extract<
  Base.RevisionedResource,
  { resource_type: T }
>;
export type PhysicalAuthoringBase = Readonly<{
  project: Base.Project;
  etag: string;
  profile: Base.MethodologyProfileRevision;
  resources: readonly Base.RevisionedResource[];
  source: Readonly<{
    snapshot: Ui.CalculationSummary;
    lines: readonly Base.CalculationLine[];
    materials: readonly Base.MaterialUseRevision[];
    mappings: readonly Base.MappingDecision[];
    products: readonly Base.ProductRevision[];
    quantities?: readonly Base.QuantityObservation[];
  }>;
  actor: string;
}>;
export const physicalPurposeLabels: Record<Base.PhysicalFlow['purpose'], string> = {
  installed_product: 'Vgrajeni proizvod',
  replacement_product: 'Nadomestni proizvod',
  construction_loss: 'Gradbena izguba',
  removed_product: 'Odstranjeni proizvod',
  packaging: 'Embalaža',
  transport: 'Prevoz',
  energy: 'Energija',
  water: 'Voda',
  refrigerant: 'Hladivo',
  other: 'Druga aktivnost',
};
export const physicalEventLabels: Record<Base.LifecycleEvent['event_type'], string> = {
  install: 'Vgradnja',
  maintain: 'Vzdrževanje',
  repair: 'Popravilo',
  replace: 'Zamenjava',
  refurbish: 'Obnova',
  remove: 'Odstranitev',
  dispose: 'Odstranjevanje',
};
export function physicalResource<T extends PhysicalResourceType>(
  base: PhysicalAuthoringBase,
  type: T,
): PhysicalResource<T> | undefined {
  return base.resources.find((r) => r.resource_type === type) as PhysicalResource<T> | undefined;
}
export function physicalDecimal(raw: string, name: string, positive = false): string {
  const input = raw.trim();
  if (!/^(?:0|[1-9]\d*)(?:\.\d+)?$/u.test(input))
    throw new Error(`${name}: vnesi izrecno nenegativno decimalno vrednost s piko.`);
  const value = input.includes('.') ? input.replace(/0+$/u, '').replace(/\.$/u, '') : input;
  if (positive && value === '0') throw new Error(`${name} mora biti večji od nič.`);
  return value;
}
function fraction(raw: string): string {
  const value = physicalDecimal(raw, 'Delež', true);
  if (!/^(?:0\.\d+|1)$/u.test(value)) throw new Error('Delež mora biti večji od nič in največ 1.');
  return value;
}
function required(value: string, label: string): string {
  if (!value.trim()) throw new Error(`Vpiši ${label}.`);
  return value.trim();
}
export function physicalUnit(
  profile: Base.MethodologyProfileRevision,
  unitId: string,
  dimension: Base.UnitRef['dimension'],
): Base.UnitRef {
  const unit = profile.module_registry.units.find(
    (u) => u.unit_id === unitId && u.dimension === dimension,
  );
  if (!unit) throw new Error(`Pripeti profil nima registrirane enote ${unitId} (${dimension}).`);
  return { registry_revision_id: profile.module_registry.id, unit_id: unitId, dimension };
}
export function physicalEvidence(
  evidence: readonly Base.Evidence[],
  ids: readonly string[],
): Base.Evidence[] {
  if (!ids.length || new Set(ids).size !== ids.length)
    throw new Error('Izrecno izberi vsaj eno različno dokazilo.');
  return ids.map((id) => {
    const item = evidence.find((e) => e.id === id);
    if (!item) throw new Error('Izbrano dokazilo ni v pripetem naboru.');
    return item;
  });
}
export async function verifyPhysicalSnapshot(
  snapshot: Base.CalculationSnapshot,
  expected: { id: string; result_hash: string },
  project: Base.Project,
): Promise<Base.CalculationSnapshot> {
  validateContract('base', 'CalculationSnapshot', snapshot);
  const bundle = snapshot.input_bundle;
  const omit = (value: object, keys: readonly string[]) =>
    Object.fromEntries(Object.entries(value).filter(([k]) => !keys.includes(k)));
  const result = await sha256(
    canonicalBase({
      ...omit(snapshot, [
        'id',
        'created_at',
        'created_by',
        'result_hash',
        'published_at',
        'newer_changes_available',
        'publication_guard',
        'assessment_revision_ref',
        'input_bundle',
        'lines',
      ]),
      input_hash: bundle.input_hash,
      lines: snapshot.lines.map((line) => omit(line, ['id', 'created_at', 'created_by'])),
    }),
  );
  const input = await sha256(
    canonicalBase(omit(bundle, ['id', 'created_at', 'created_by', 'input_hash'])),
  );
  if (
    snapshot.id !== expected.id ||
    snapshot.result_hash !== expected.result_hash ||
    result !== expected.result_hash ||
    bundle.input_hash !== input ||
    snapshot.workspace_id !== project.workspace_id ||
    bundle.workspace_id !== project.workspace_id ||
    bundle.project_id !== project.project_id
  )
    throw new Error('Izbrani shranjeni izračun nima točnih pripetih vhodov, projekta ali SHA-256.');
  for (const flow of bundle.physical_flows) {
    const event = bundle.lifecycle_events.find((e) => e.id === flow.event_id);
    if (
      flow.workspace_id !== project.workspace_id ||
      !event ||
      event.physical_scope_id !== flow.scope_id ||
      (await hashRecord(flow)).content_hash !== flow.content_hash ||
      (await hashRecord(event)).content_hash !== event.content_hash
    )
      throw new Error('Fizični tok ali dogodek izračuna nima pravilne pripete vsebine.');
  }
  return snapshot;
}
export function physicalFlowLabel(
  bundle: Base.CalculationInputBundle,
  flow: Base.PhysicalFlow,
): string {
  const material = bundle.material_uses.find((m) => m.physical_scope_id === flow.scope_id);
  const mapping =
    material && bundle.mapping_decisions.find((m) => m.material_use_id === material.id);
  const product =
    mapping && bundle.product_revisions.find((p) => p.id === mapping.product_revision.id);
  const quantity = bundle.quantity_observations.find((q) => q.id === flow.quantity_observation_id);
  const event = bundle.lifecycle_events.find((e) => e.id === flow.event_id);
  return `${product?.name ?? quantity?.measurement_basis ?? physicalPurposeLabels[flow.purpose]} · ${physicalPurposeLabels[flow.purpose]} · ${flow.activity.value} ${flow.activity.unit.unit_id} · leto ${event?.time_years ?? 'neznano'}`;
}
function metadata(base: PhysicalAuthoringBase) {
  return {
    id: crypto.randomUUID(),
    workspace_id: base.project.workspace_id,
    project_id: base.project.project_id,
    created_at: new Date().toISOString(),
    created_by: base.actor,
  };
}
export type TransportLegDraft = {
  origin: string;
  destination: string;
  mode: '' | Base.TransportLeg['mode'];
  distance: string;
  distanceUnit: string;
  distanceBasis: '' | Base.TransportLeg['distance_basis'];
  mass: string;
  massUnit: string;
  factorId: string;
  vehicleClass: string;
  fuel: string;
  load: string;
  emptyReturn: '' | 'yes' | 'no';
  fuelBoundary: string;
  evidenceIds: string[];
  transportVolume?: Base.Measurement;
};
export const emptyTransportLeg = (): TransportLegDraft => ({
  origin: '',
  destination: '',
  mode: '',
  distance: '',
  distanceUnit: '',
  distanceBasis: '',
  mass: '',
  massUnit: '',
  factorId: '',
  vehicleClass: '',
  fuel: '',
  load: '',
  emptyReturn: '',
  fuelBoundary: '',
  evidenceIds: [],
});
export async function transportResourceWrite(
  base: PhysicalAuthoringBase,
  flowId: string,
  legs: readonly TransportLegDraft[],
  factors: readonly Base.ImpactObservation[],
  evidence: readonly Base.Evidence[],
  reason: string,
  previousPlanId?: string,
): Promise<Extract<Base.ResourceWriteRequest, { resource_type: 'transport_plan' }>> {
  const source = base.source.lines.find((line) => line.physical_flow_id === flowId);
  if (!source) throw new Error('Izberi dejanski fizični tok iz vrstice pripetega izračuna.');
  if (!legs.length || legs.length > 128) throw new Error('Izrecno določi 1–128 etap prevoza.');
  const rows: Base.TransportLeg[] = legs.map((leg, i) => {
    const factor = factors.find((f) => f.id === leg.factorId);
    if (
      !factor ||
      factor.declaration_state !== 'declared' ||
      factor.value === undefined ||
      factor.reference_basis.unit.dimension !== 'mass_distance' ||
      !factor.covered_module_ids.includes('A4')
    )
      throw new Error('Izberi izrecno navedeni faktor A4 na registrirano maso × razdaljo.');
    if (!leg.mode || !leg.distanceBasis || !leg.emptyReturn)
      throw new Error('Določi način, osnovo razdalje in prazno povratno pot.');
    return {
      leg_id: crypto.randomUUID(),
      sequence: i + 1,
      origin: required(leg.origin, 'izvor etape'),
      destination: required(leg.destination, 'cilj etape'),
      mode: leg.mode,
      distance: {
        value: physicalDecimal(leg.distance, 'Razdalja'),
        unit: physicalUnit(base.profile, leg.distanceUnit, 'length'),
      },
      distance_basis: leg.distanceBasis,
      activity_basis: 'tonne_km',
      mass: {
        value: physicalDecimal(leg.mass, 'Masa'),
        unit: physicalUnit(base.profile, leg.massUnit, 'mass'),
      },
      ...(leg.transportVolume ? { transport_volume: leg.transportVolume } : {}),
      factor_observation_id: factor.id,
      vehicle_class: required(leg.vehicleClass, 'razred vozila'),
      fuel: required(leg.fuel, 'gorivo'),
      load_assumption: required(leg.load, 'predpostavko zasedenosti'),
      empty_return_included: leg.emptyReturn === 'yes',
      fuel_boundary: required(leg.fuelBoundary, 'mejo goriva'),
      evidence_ids: physicalEvidence(evidence, leg.evidenceIds).map((e) => e.id),
    };
  });
  const plan = await hashRecord({
    ...metadata(base),
    physical_flow_id: source.physical_flow_id,
    trip_mode: 'allocated_average' as const,
    legs: rows,
  });
  const current = physicalResource(base, 'transport_plan');
  if (previousPlanId && !current?.payload.some((p) => p.id === previousPlanId))
    throw new Error('Izbrani prejšnji prevozni načrt ni v pripeti projektni reviziji.');
  const body = {
    resource_type: 'transport_plan' as const,
    previous_revision: current ? ref(current) : null,
    payload: previousPlanId
      ? current!.payload.map((p) => (p.id === previousPlanId ? plan : p))
      : [...(current?.payload ?? []), plan],
    reason: required(reason, 'razlog'),
  };
  validateContract('base', 'ResourceWriteRequest', body);
  return body;
}
export type LifecycleDraft =
  | {
      kind: 'service_life';
      materialId: string;
      years: string;
      nature: '' | 'declared_reference' | 'estimated_project';
      evidenceIds: string[];
    }
  | {
      kind: 'event';
      eventType: '' | 'replace' | 'refurbish' | 'remove';
      sourceEventId: string;
      years: string;
      fraction: string;
      ruleId: string;
    }
  | {
      kind: 'end_route';
      materialId: string;
      factorIds: string[];
      routeId: string;
      boundary: string;
      fraction: string;
      evidenceIds: string[];
      previous?: { materialId: string; routeId: string };
    };
export async function lifecycleResourceWrite(
  base: PhysicalAuthoringBase,
  draft: LifecycleDraft,
  evidence: readonly Base.Evidence[],
  reason: string,
): Promise<Extract<Base.ResourceWriteRequest, { resource_type: 'lifecycle_plan' }>> {
  const current = physicalResource(base, 'lifecycle_plan');
  if (!current) throw new Error('Najprej shrani izrecno opredeljen začetni življenjski načrt.');
  const proofIds =
    draft.kind === 'event' ? [] : physicalEvidence(evidence, draft.evidenceIds).map((e) => e.id);
  const payload = { ...structuredClone(current.payload), ...metadata(base) };
  if (draft.kind === 'service_life') {
    const material = base.source.materials.find((m) => m.id === draft.materialId);
    if (!material || !draft.nature)
      throw new Error('Izberi materialno uporabo in naravo življenjske dobe.');
    if (payload.service_lives.some((r) => r.material_use_id === material.id && r.conditions.length))
      throw new Error(
        'Obstoječa pogojna življenjska doba zahteva izrecno pregledano vezavo pogojev; obrazec je ne sme spremeniti v brezpogojno.',
      );
    if (
      payload.events.some(
        (e) => e.physical_scope_id === material.physical_scope_id && e.event_type !== 'install',
      )
    )
      throw new Error(
        'Izbrani material že ima izrecne posege; samodejnega urnika ni dovoljeno dodati prek njih.',
      );
    payload.service_lives = [
      ...payload.service_lives.filter((r) => r.material_use_id !== material.id),
      {
        material_use_id: material.id,
        value: {
          value: physicalDecimal(draft.years, 'Življenjska doba', true),
          unit: physicalUnit(base.profile, 'year', 'time'),
        },
        kind: draft.nature,
        conditions: [],
        evidence_ids: proofIds,
      },
    ];
  } else if (draft.kind === 'event') {
    const event = current.payload.events.find((e) => e.id === draft.sourceEventId);
    if (!event?.new_instance_id || !draft.eventType)
      throw new Error('Izberi dejanski izvorni dogodek z znano vgrajeno instanco in vrsto posega.');
    const rule = base.profile.rules.find(
      (r) => r.rule_id === draft.ruleId && r.rule_kind === 'replacement_schedule',
    );
    if (!rule) throw new Error('Izberi dejansko pravilo urnika iz pripetega profila.');
    const material = base.source.materials.find(
      (m) => m.physical_scope_id === event.physical_scope_id,
    );
    if (material && payload.service_lives.some((r) => r.material_use_id === material.id))
      throw new Error(
        'Samodejna življenjska doba in izrecni poseg istega materiala zahtevata ločeno pregledano politiko.',
      );
    const common = metadata(base);
    const record = await hashRecord({
      id: common.id,
      workspace_id: common.workspace_id,
      created_at: common.created_at,
      created_by: common.created_by,
      event_type: draft.eventType,
      time_years: physicalDecimal(draft.years, 'Čas posega'),
      physical_scope_id: event.physical_scope_id,
      affected_fraction: fraction(draft.fraction),
      previous_instance_id: event.new_instance_id,
      ...(draft.eventType === 'remove' ? {} : { new_instance_id: crypto.randomUUID() }),
      rule_id: rule.rule_id,
    });
    // This is an explicit project design decision. The frozen event has no
    // source Evidence field; author/reason and exact plan/preview pins preserve
    // its design provenance without claiming a reviewed measured source fact.
    payload.events = [...payload.events, record];
  } else {
    if (!base.source.materials.some((m) => m.id === draft.materialId) || !draft.factorIds.length)
      throw new Error('Izberi dejansko materialno uporabo in faktorje poti.');
    if (
      draft.previous &&
      !payload.end_of_life_routes.some(
        (r) =>
          r.material_use_id === draft.previous!.materialId &&
          r.route_id === draft.previous!.routeId,
      )
    )
      throw new Error('Izbrana prejšnja pot ni v pripetem življenjskem načrtu.');
    const kept = payload.end_of_life_routes.filter(
      (r) =>
        !draft.previous ||
        r.material_use_id !== draft.previous.materialId ||
        r.route_id !== draft.previous.routeId,
    );
    if (kept.some((r) => r.material_use_id === draft.materialId && r.route_id === draft.routeId))
      throw new Error('Ta material že ima izbrano pot. Izrecno odpri njeno novo revizijo.');
    payload.end_of_life_routes = [
      ...kept,
      {
        material_use_id: draft.materialId,
        route_id: required(draft.routeId, 'dokazano pot'),
        fraction: fraction(draft.fraction),
        end_of_waste_boundary: required(draft.boundary, 'mejo konca statusa odpadka'),
        factor_observation_ids: [...draft.factorIds],
        evidence_ids: proofIds,
      },
    ];
  }
  const sealed = await hashRecord(payload);
  const body = {
    resource_type: 'lifecycle_plan' as const,
    previous_revision: ref(current),
    payload: sealed,
    reason: required(reason, 'razlog'),
  };
  validateContract('base', 'ResourceWriteRequest', body);
  return body;
}
export type AnnualEnergyDraft = {
  kind: '' | Base.EnergyInput['input_kind'];
  service: string;
  carrier: string;
  unitId: string;
  years: Array<{ year: string; value: string; factorId: string; unitId?: string }>;
  evidenceIds: string[];
  modelEvidenceId: string;
  efficiency: string;
};
export async function energyResourceWrite(
  base: PhysicalAuthoringBase,
  draft: AnnualEnergyDraft,
  factors: readonly Base.ImpactObservation[],
  evidence: readonly Base.Evidence[],
  reason: string,
  previousInputId?: string,
): Promise<Extract<Base.ResourceWriteRequest, { resource_type: 'energy_inputs' }>> {
  if (!draft.kind)
    throw new Error('Izberi, ali je podatek koristna potreba, dobavljena ali merjena energija.');
  const period = base.project.reference_period.value;
  if (!/^\d+$/u.test(period) || Number(period) > 401)
    throw new Error('Letni BASE vnos zahteva izrecno celo referenčno obdobje.');
  const proofs = physicalEvidence(evidence, draft.evidenceIds);
  const modelSource = proofs.find((e) => e.id === draft.modelEvidenceId);
  if (!modelSource) throw new Error('Izberi točno dokazilo izvora modela med pripetimi dokazili.');
  if (draft.years.length !== Number(period))
    throw new Error('Določi vsako leto referenčnega obdobja; manjkajoča leta ne pomenijo ničel.');
  const seen = new Set<number>();
  const years = draft.years.map((row) => {
    if (!/^\d{4}$/u.test(row.year)) throw new Error('Izrecno določi koledarsko leto.');
    const year = Number(row.year);
    if (
      year < base.project.assessment_start_year ||
      year >= base.project.assessment_start_year + Number(period) ||
      year > 2300 ||
      seen.has(year)
    )
      throw new Error('Letni interval je zunaj obdobja ali se ponavlja.');
    seen.add(year);
    const factor = factors.find((f) => f.id === row.factorId);
    if (
      !factor ||
      factor.declaration_state !== 'declared' ||
      factor.value === undefined ||
      !factor.covered_module_ids.includes('B6')
    )
      throw new Error('Za vsako leto izrecno izberi navedeni faktor B6.');
    return {
      calendar_year: year,
      quantity: {
        value: physicalDecimal(row.value, `Količina za ${year}`),
        unit: physicalUnit(base.profile, row.unitId ?? draft.unitId, 'energy'),
      },
      factor_observation_id: factor.id,
    };
  });
  const current = physicalResource(base, 'energy_inputs');
  const previous = previousInputId
    ? current?.payload.find((e) => e.id === previousInputId)
    : undefined;
  const record = await hashRecord({
    ...metadata(base),
    input_kind: draft.kind,
    service_id: required(draft.service, 'storitev'),
    carrier_id: required(draft.carrier, 'energent'),
    year_values: years,
    model_input_hash: modelSource.source_content_hash,
    dependency_revision_ids: previous?.dependency_revision_ids ?? [],
    evidence_ids: proofs.map((e) => e.id),
    ...(draft.kind === 'service_demand'
      ? {
          conversion: {
            rule_id: 'service_demand_to_delivered_v1',
            efficiency_or_scop: physicalDecimal(draft.efficiency, 'Izkoristek ali SCOP', true),
            evidence_ids: proofs.map((e) => e.id),
          },
        }
      : {}),
  });
  if (previousInputId && !current?.payload.some((e) => e.id === previousInputId))
    throw new Error('Izbrani prejšnji energetski vir ni v pripeti projektni reviziji.');
  const body = {
    resource_type: 'energy_inputs' as const,
    previous_revision: current ? ref(current) : null,
    payload: previousInputId
      ? current!.payload.map((e) => (e.id === previousInputId ? record : e))
      : [...(current?.payload ?? []), record],
    reason: required(reason, 'razlog'),
  };
  validateContract('base', 'ResourceWriteRequest', body);
  return body;
}
export const physicalArrayHash = (items: readonly unknown[]) => sha256(canonicalBase(items));

export type PhysicalPreviewBase = Readonly<{
  project: Base.Project;
  profile: Base.MethodologyProfileRevision;
  parent: Ui.ScenarioSummary;
  resources: readonly Base.RevisionedResource[];
  previousResources: readonly Base.RevisionedResource[];
}>;
export function physicalBinding(
  resources: readonly Base.RevisionedResource[],
  type: PhysicalResourceType,
) {
  const resource = resources.find((r) => r.resource_type === type);
  if (type === 'transport_plan')
    return resource?.resource_type === type && resource.payload.length
      ? { transport_plan_revisions: resource.payload.map(ref) }
      : null;
  if (type === 'energy_inputs')
    return resource?.resource_type === type && resource.payload.length
      ? { energy_input_revisions: resource.payload.map(ref) }
      : null;
  const water = resources.find((r) => r.resource_type === 'water_inputs');
  return resource?.resource_type === 'lifecycle_plan'
    ? {
        lifecycle_plan_revision: ref(resource.payload),
        water_input_revisions: water?.payload.map(ref) ?? [],
      }
    : null;
}
export function physicalPreviewRequest(
  base: PhysicalPreviewBase,
  types: readonly PhysicalResourceType[],
  subject: Base.MaterialUseRevision | null,
  reason: string,
): Base.ChangePreviewRequest {
  if (!types.length || new Set(types).size !== types.length || !base.parent.current_head)
    throw new Error('Izberi trenutno izhodiščno revizijo in izrecne fizične spremembe.');
  const changes = types.map((type) => {
    const before = physicalBinding(base.previousResources, type),
      after = physicalBinding(base.resources, type);
    if (!after || canonicalBase(before) === canonicalBase(after))
      throw new Error(
        'Izbrani fizični vir nima novega dejanskega stanja. Najprej shrani novo revizijo vhoda.',
      );
    if (type !== 'energy_inputs' && (!subject || subject.inclusion !== 'included'))
      throw new Error(
        'Izrecno izberi vključeno materialno uporabo za prevoz ali življenjski načrt.',
      );
    return {
      change_id: crypto.randomUUID(),
      type:
        type === 'transport_plan'
          ? 'transport_change'
          : type === 'lifecycle_plan'
            ? 'lifecycle_change'
            : 'energy_change',
      subject_id: type === 'energy_inputs' ? base.project.project_id : subject!.id,
      field_path:
        type === 'transport_plan'
          ? '/transport_plan'
          : type === 'lifecycle_plan'
            ? '/lifecycle_plan'
            : '/energy_inputs',
      previous_value: before,
      new_value: after,
      reason: required(reason, 'razlog spremembe'),
      affected_scope_ids: [
        type === 'energy_inputs' ? base.project.project_id : subject!.physical_scope_id,
      ],
    } as Base.ScenarioChange;
  });
  const body: Base.ChangePreviewRequest = {
    base_scenario_revision: ref(base.parent),
    changes,
    proposed_input_state: {
      base_project_revision: ref(base.project),
      resource_revision_refs: base.resources.map((r) => ({
        resource_type: r.resource_type,
        revision: ref(r),
      })),
      dataset_revision_refs: base.project.active_dataset_revision_refs,
    },
    reason: required(reason, 'razlog predogleda'),
  };
  validateContract('base', 'ChangePreviewRequest', body);
  return body;
}
export async function verifyPhysicalPreview(
  preview: Base.ChangePreview,
  request: Base.ChangePreviewRequest,
  project: Base.Project,
) {
  validateContract('base', 'ChangePreview', preview);
  const omit = Object.fromEntries(
    Object.entries(preview).filter(
      ([key]) => !['id', 'created_at', 'created_by', 'preview_hash', 'expires_at'].includes(key),
    ),
  );
  if (
    preview.project_id !== project.project_id ||
    preview.workspace_id !== project.workspace_id ||
    !samePhysicalPin(preview.base_scenario_revision, request.base_scenario_revision) ||
    !samePhysicalPin(preview.project_revision, ref(project)) ||
    canonicalBase(preview.changes) !== canonicalBase(request.changes) ||
    canonicalBase(preview.proposed_input_state) !== canonicalBase(request.proposed_input_state) ||
    (await sha256(canonicalBase(omit))) !== preview.preview_hash
  )
    throw new Error('Predogled ne vsebuje točno oddanega projekta, sprememb in pripetih virov.');
  return preview;
}
export type PhysicalKind = PhysicalRt.PhysicalRecordPage['kind'];
export type PhysicalPage<K extends PhysicalKind> = Extract<
  PhysicalRt.PhysicalRecordPage,
  { kind: K }
>;
export type PhysicalChoice<K extends PhysicalKind> = PhysicalPage<K>['items'][number];
export const physicalSourceKey = (choice: PhysicalRt.PhysicalSourceLineChoice) =>
  `${choice.line_revision.id}:${choice.line_revision.content_hash}:${choice.snapshot_index_revision.id}:${choice.snapshot_index_revision.content_hash}`;
export async function verifyPhysicalPage<K extends PhysicalKind>(
  page: PhysicalRt.PhysicalRecordPage,
  kind: K,
  preview: Base.ChangePreview,
  profile: Base.MethodologyProfileRevision,
  cursor?: string,
): Promise<PhysicalPage<K>> {
  validateContract('physical_rt', 'PhysicalRecordPage', page);
  const index = page.index;
  if (
    page.kind !== kind ||
    index.id !== preview.id ||
    index.workspace_id !== preview.workspace_id ||
    index.project_id !== preview.project_id ||
    index.preview_revision.id !== preview.id ||
    index.preview_revision.content_hash !== preview.preview_hash ||
    index.preview_hash !== preview.preview_hash ||
    !samePhysicalPin(index.project_revision, preview.project_revision) ||
    !samePhysicalPin(index.methodology_profile_revision, ref(profile)) ||
    !samePhysicalPin(index.base_scenario_revision, preview.base_scenario_revision) ||
    index.expires_at !== preview.expires_at ||
    (await hashRecord(index)).content_hash !== index.content_hash ||
    (cursor && page.next_cursor === cursor) ||
    page.items.length > 200
  )
    throw new Error('Stran fizičnih zapisov ne pripada točnemu predogledu, profilu ali strani.');
  for (const item of page.items) {
    const { flow, event } = item;
    if (
      flow.workspace_id !== preview.workspace_id ||
      event.workspace_id !== preview.workspace_id ||
      flow.event_id !== event.id ||
      flow.scope_id !== event.physical_scope_id ||
      (await hashRecord(flow)).content_hash !== flow.content_hash ||
      (await hashRecord(event)).content_hash !== event.content_hash
    )
      throw new Error('Fizični tok in dogodek nimata pravilne točne vezave ali SHA-256.');
    if ('flow_revision' in item) {
      if (!samePhysicalPin(item.flow_revision, ref(flow)))
        throw new Error('Pin fizičnega toka je zamenjan.');
    } else {
      const line = item.line;
      if (
        line.workspace_id !== preview.workspace_id ||
        line.id !== item.line_revision.id ||
        (await hashRecord(line)).content_hash !== item.line_revision.content_hash ||
        line.physical_flow_id !== flow.id ||
        line.event_id !== event.id ||
        line.scope_id !== flow.scope_id ||
        !index.source_snapshot_refs.some((p) => samePhysicalPin(p, item.snapshot_index_revision))
      )
        throw new Error(
          'Izvorna vrstica nima točnega toka, dogodka ali priče shranjenega izračuna.',
        );
    }
  }
  return page as PhysicalPage<K>;
}
export async function readPhysicalChoices<K extends PhysicalKind>(
  api: ApiClient,
  kind: K,
  preview: Base.ChangePreview,
  profile: Base.MethodologyProfileRevision,
): Promise<{ index: PhysicalRt.PhysicalPreviewIndex; items: PhysicalChoice<K>[] }> {
  const items: PhysicalChoice<K>[] = [],
    cursors = new Set<string>(),
    keys = new Set<string>();
  let cursor: string | undefined,
    index: PhysicalRt.PhysicalPreviewIndex | undefined,
    bytes = 0;
  do {
    const page = await verifyPhysicalPage(
      (
        await api.call('getPhysicalPreviewRecords', {
          path: { preview_id: preview.id },
          query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
        })
      ).data,
      kind,
      preview,
      profile,
      cursor,
    );
    if (index && !samePhysicalPin(ref(index), ref(page.index)))
      throw new Error('Indeks fizičnega predogleda se je med stranmi spremenil.');
    index = page.index;
    for (const item of page.items) {
      const key =
        'flow_revision' in item
          ? `${item.flow_revision.id}:${item.flow_revision.content_hash}`
          : physicalSourceKey(item);
      if (keys.has(key)) throw new Error('Fizični predogled ponavlja isti točen zapis.');
      keys.add(key);
    }
    items.push(...(page.items as readonly PhysicalChoice<K>[]));
    bytes += new TextEncoder().encode(canonicalBase(page.items)).length;
    if (items.length > 160000 || bytes > 64 * 1024 * 1024)
      throw new Error('Fizični predogled presega omejitev priprave obrazca.');
    cursor = page.next_cursor ?? undefined;
    if (cursor && cursors.has(cursor))
      throw new Error('Strežnik je ponovil stran fizičnega predogleda.');
    if (cursor) cursors.add(cursor);
  } while (cursor);
  if (
    !index ||
    items.length !== (kind === 'flow' ? index.flow_count : index.source_line_count) ||
    (await physicalArrayHash(items)) !==
      (kind === 'flow' ? index.flow_choices_hash : index.source_line_choices_hash)
  )
    throw new Error('Fizični predogled nima popolnega pripetega števila in SHA-256 zapisov.');
  return { index, items };
}
export async function physicalOverrideWrite(
  base: PhysicalAuthoringBase,
  preview: Base.ChangePreview,
  source: PhysicalRt.PhysicalSourceLineChoice,
  replacements: readonly PhysicalRt.PhysicalFlowChoice[],
  evidence: readonly Base.Evidence[],
  evidenceIds: readonly string[],
  reason: string,
  existingWitnesses: readonly PhysicalRt.PhysicalSourceLineChoice[],
  mode: Base.ProcessOverride['mode'] = 'replace_whole_aggregate',
): Promise<PhysicalRt.PhysicalLifecycleResourceWrite> {
  if (mode !== 'replace_whole_aggregate')
    throw new Error(
      'AGGREGATE_NOT_DECOMPOSABLE: pripeta vrstica nima dokazane razčlenitve komponent.',
    );
  const current = physicalResource(base, 'lifecycle_plan');
  if (
    !current ||
    !samePhysicalPin(ref(base.project), preview.project_revision) ||
    Date.parse(preview.expires_at) <= Date.now()
  )
    throw new Error('Odpri točen trenutni življenjski načrt in nepretečen fizični predogled.');
  if (
    !replacements.length ||
    new Set(replacements.map((r) => r.flow.id)).size !== replacements.length
  )
    throw new Error('Izrecno izberi različne dejanske nadomestne tokove.');
  if (
    replacements.some(
      (r) =>
        r.flow.id === source.flow.id ||
        r.flow.scope_id !== source.flow.scope_id ||
        r.flow.event_id !== source.flow.event_id ||
        !r.report_set_ids.includes(source.line.report_set_id),
    )
  )
    throw new Error(
      'Nadomestni tok mora ohraniti točen fizični obseg, dogodek in poročevalski pogled.',
    );
  if (current.payload.process_overrides.some((o) => o.source_contribution_id === source.line.id))
    throw new Error(
      'Izbrana izvorna vrstica že ima nadomestitev. Odpri njen izrecni pregled pred spremembo.',
    );
  const override: Base.ProcessOverride = {
    source_contribution_id: source.line.id,
    mode,
    replacement_flow_ids: replacements.map((r) => r.flow.id),
    evidence_ids: physicalEvidence(evidence, evidenceIds).map((e) => e.id),
    reason: required(reason, 'razlog celotne nadomestitve'),
  };
  const payload = await hashRecord({
    ...structuredClone(current.payload),
    ...metadata(base),
    process_overrides: [...current.payload.process_overrides, override],
  });
  const allSources = payload.process_overrides.map((o) => {
    const choices =
      o.source_contribution_id === source.line.id
        ? [source]
        : existingWitnesses.filter((w) => w.line.id === o.source_contribution_id);
    if (choices.length !== 1)
      throw new Error('Vsaka ohranjena nadomestitev zahteva eno izrecno izbrano točno pričo.');
    return {
      line_revision: choices[0].line_revision,
      snapshot_index_revision: choices[0].snapshot_index_revision,
    };
  });
  const body: PhysicalRt.PhysicalLifecycleResourceWrite = {
    resource_write: {
      resource_type: 'lifecycle_plan',
      previous_revision: ref(current),
      payload,
      reason: override.reason,
    },
    preview_revision: { id: preview.id, content_hash: preview.preview_hash },
    source_line_choices: allSources,
  };
  validateContract('physical_rt', 'PhysicalLifecycleResourceWrite', body);
  return body;
}
