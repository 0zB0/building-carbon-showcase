import type { Base, MaintenanceRt, Ui } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import type { ApiClient } from '../api/client';
import { canonicalBase, hashRecord, wholeLifeRecordHash } from './canonical';
import { ref } from './inventory';
import type { PhysicalInputContext } from './physicalInputs';
import { samePhysicalPin } from './physicalChanges';

export const maintenanceStrategy = 'aggregate_once_at_last_covered_maintenance_v1';
export const maintenanceDisclosure =
  'Nepregleden skupni vpliv obdobja se knjiži enkrat ob zadnjem pokritem servisu. To ni letna razporeditev emisij ali normativna odobritev. Neznana življenjska doba ostane negotova meja: ne dokazuje neprekinjene kohorte v celotnem obdobju in ne podaljša zaloge.';
type Item = MaintenanceRt.SourceSelectionPage['items'][number];
export type MaintenanceChoice<D extends Item['selection']['definition']> = Extract<
  Item,
  { selection: { definition: D } }
>;
export type MaintenanceSources = Readonly<{
  aggregates: readonly MaintenanceChoice<'DeclaredEventAggregation'>[];
  equipment: readonly MaintenanceChoice<'EquipmentInstance'>[];
  events: readonly MaintenanceChoice<'LifecycleEventExtension'>[];
  factors: readonly MaintenanceChoice<'FactorRevision'>[];
}>;
export type MaintenanceContext = Readonly<{
  input: PhysicalInputContext;
  baseline: Ui.ScenarioSummary;
  sources: MaintenanceSources;
}>;
export type MaintenanceDraft = Readonly<{
  materialId: string;
  aggregateId: string;
  equipmentId: string;
  eventIds: readonly string[];
  factorId: string;
  impactId: string;
  reportSetId: string;
  reason: string;
  sourceAcknowledged: boolean;
  temporalAcknowledged: boolean;
}>;
export const emptyMaintenanceDraft = (): MaintenanceDraft => ({
  materialId: '',
  aggregateId: '',
  equipmentId: '',
  eventIds: [],
  factorId: '',
  impactId: '',
  reportSetId: '',
  reason: '',
  sourceAcknowledged: false,
  temporalAcknowledged: false,
});
const definitions = {
  aggregate: 'DeclaredEventAggregation',
  equipment: 'EquipmentInstance',
  event: 'LifecycleEventExtension',
  factor: 'FactorRevision',
} as const;
function decimal(value: string): string {
  if (!/^(?:0|[1-9]\d*)(?:\.\d+)?$/u.test(value))
    throw new Error('Vir mora vsebovati izrecno decimalno vrednost brez eksponenta.');
  return value.includes('.') ? value.replace(/0+$/u, '').replace(/\.$/u, '') : value;
}
function compare(a: string, b: string): number {
  const [aw, af = ''] = decimal(a).split('.'),
    [bw, bf = ''] = decimal(b).split('.');
  if (aw.length !== bw.length) return aw.length - bw.length;
  if (aw !== bw) return aw < bw ? -1 : 1;
  const scale = Math.max(af.length, bf.length),
    x = af.padEnd(scale, '0'),
    y = bf.padEnd(scale, '0');
  return x === y ? 0 : x < y ? -1 : 1;
}
function lifetimeArithmetic(a: string, b: string, subtract: boolean): string {
  const [aw, af = ''] = decimal(a).split('.'),
    [bw, bf = ''] = decimal(b).split('.'),
    scale = Math.max(af.length, bf.length),
    left = BigInt(aw + af.padEnd(scale, '0')),
    right = BigInt(bw + bf.padEnd(scale, '0')),
    value = subtract ? left - right : left + right;
  if (value <= 0n)
    throw new Error(
      'Pripeto pravilo zahteva poseg na začetku; neprekinjena servisna kohorta ni dokazana.',
    );
  const raw = value.toString().padStart(scale + 1, '0');
  return decimal(scale ? `${raw.slice(0, -scale)}.${raw.slice(-scale)}` : raw);
}
export function validateMaintenanceCohort(
  equipment: MaintenanceChoice<'EquipmentInstance'>['value'],
  profile: Base.MethodologyProfileRevision,
  period: Base.Project['reference_period'],
  firstEvent: string,
  lastEvent: string,
): void {
  const installation = equipment.installation_state,
    life = equipment.service_life,
    remaining = installation.kind === 'retained' ? installation.remaining_life : null;
  const known = (q: typeof life): string | undefined => {
    if (q?.state !== 'known') return undefined;
    if (q.quantity_kind !== 'time' || q.unit_id !== 'yr' || compare(q.value, '0') <= 0)
      throw new Error('Znana življenjska doba mora biti izrecna pozitivna količina časa v yr.');
    return q.value;
  };
  const rsl = known(life),
    explicit = known(remaining);
  if (installation.kind === 'new' && compare(installation.installed_at_years, firstEvent) > 0)
    throw new Error('Pokriti servis je pred izvorno namestitvijo opreme.');
  if (rsl === undefined && explicit === undefined) return;
  for (const [kind, strategy] of [
    ['replacement_schedule', 'discrete_k_times_service_life'],
    ['endpoint', 'strictly_before_reference_period'],
  ]) {
    const rules = profile.rules.filter((r) => r.rule_kind === kind);
    if (
      rules.length !== 1 ||
      rules[0].strategy_id !== strategy ||
      rules[0].strategy_revision !== '1' ||
      !['fixed', 'project_choice'].includes(rules[0].choice_status)
    )
      throw new Error(
        'Znana življenjska doba zahteva točno pripeto diskretno pravilo zamenjav in strogo mejo obdobja.',
      );
  }
  if (period.unit.dimension !== 'time' || period.unit.unit_id !== 'year')
    throw new Error('Projektno obdobje mora uporabljati točno pripeto enoto BASE year.');
  let first: string | undefined;
  if (rsl !== undefined)
    first =
      installation.kind === 'new'
        ? lifetimeArithmetic(installation.installed_at_years, rsl, false)
        : lifetimeArithmetic(rsl, installation.age_years, true);
  if (explicit !== undefined) {
    if (first !== undefined && compare(first, explicit) !== 0)
      throw new Error(
        'Izvorna preostala doba se ne ujema z življenjsko dobo, zmanjšano za starost.',
      );
    first = explicit;
  }
  if (first !== undefined && compare(first, period.value) < 0 && compare(first, lastEvent) <= 0)
    throw new Error(
      'Pripeto pravilo spremeni izvorno kohorto pred zadnjim servisom ali ob njem; vrstni red v istem letu ni dokazan.',
    );
}
export function maintenanceOptIn(
  profile: Base.MethodologyProfileRevision,
): Base.ProfileRule | undefined {
  const rules = profile.rules.filter((r) => r.strategy_id === maintenanceStrategy);
  const rule = rules.length === 1 ? rules[0] : undefined;
  const literal = (v: unknown, expected: string) =>
    !!v && typeof v === 'object' && 'literal' in v && v.literal === expected;
  return rule?.strategy_revision === '1' &&
    rule.choice_status === 'project_choice' &&
    rule.verification_status === 'explicit_project_convention' &&
    literal(rule.parameters.application_basis, 'aggregate_once') &&
    literal(rule.parameters.count_basis, 'one_installed_item')
    ? rule
    : undefined;
}
export async function readMaintenanceChoices(
  api: ApiClient,
  project: Base.Project,
  kind: keyof typeof definitions,
  signal?: AbortSignal,
): Promise<Item[]> {
  const items: Item[] = [],
    ids = new Set<string>(),
    cursors = new Set<string>();
  let cursor: string | undefined, resource: Base.RevisionRef | null | undefined;
  do {
    const page = (
      await api.call('listDeclaredMaintenanceSources', {
        path: { project_id: project.project_id },
        query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
        signal,
      })
    ).data;
    signal?.throwIfAborted();
    validateContract('maintenance_rt', 'SourceSelectionPage', page);
    if (
      page.workspace_id !== project.workspace_id ||
      page.project_id !== project.project_id ||
      page.kind !== kind ||
      (resource !== undefined && canonicalBase(resource) !== canonicalBase(page.resource_revision))
    )
      throw new Error('Izvorna stran je zamenjala projekt, vrsto ali pripeto revizijo vira.');
    resource = page.resource_revision;
    for (const item of page.items) {
      if (
        item.selection.definition !== definitions[kind] ||
        ('workspace_id' in item.value && item.value.workspace_id !== project.workspace_id) ||
        item.selection.revision.id !== item.value.id ||
        ids.has(item.value.id) ||
        !resource ||
        !samePhysicalPin(resource, item.selection.resource_revision) ||
        (await wholeLifeRecordHash(item.value)) !== item.selection.revision.content_hash
      )
        throw new Error('Izvorni zapis nima enolične točne vsebine in revizije vira.');
      ids.add(item.value.id);
      items.push(item);
    }
    if (items.length > 20000) throw new Error('Izvorni nabor presega mejo obrazca.');
    cursor = page.next_cursor ?? undefined;
    if (cursor && cursors.has(cursor))
      throw new Error('Strežnik je ponovil stran izvornih podatkov.');
    if (cursor) cursors.add(cursor);
  } while (cursor);
  return items;
}
export async function readMaintenanceSources(
  api: ApiClient,
  project: Base.Project,
  signal?: AbortSignal,
): Promise<MaintenanceSources> {
  const [aggregates, equipment, events, factors] = await Promise.all(
    (['aggregate', 'equipment', 'event', 'factor'] as const).map((kind) =>
      readMaintenanceChoices(api, project, kind, signal),
    ),
  );
  return {
    aggregates: aggregates as MaintenanceSources['aggregates'],
    equipment: equipment as MaintenanceSources['equipment'],
    events: events as MaintenanceSources['events'],
    factors: factors as MaintenanceSources['factors'],
  };
}
function one<T extends { value: { id: string } }>(
  rows: readonly T[],
  id: string,
  label: string,
): T {
  const selected = rows.filter((v) => v.value.id === id);
  if (selected.length !== 1) throw new Error(`Izrecno izberi ${label} iz prebranega vira.`);
  return selected[0];
}
export async function maintenanceBindingWrite(
  context: MaintenanceContext,
  draft: MaintenanceDraft,
): Promise<MaintenanceRt.BindingWrite> {
  const { input, baseline, sources } = context,
    { project, profile, source, pool } = input;
  const rule = maintenanceOptIn(profile);
  if (!rule)
    throw new Error(
      'Pripeti profil nima izrecne projektne strategije za enkratno knjiženje agregata.',
    );
  if (!baseline.current_head || !samePhysicalPin(ref(baseline), source.snapshot.scenario_revision))
    throw new Error('Izberi trenutno izhodiščno revizijo in njen dejanski objavljeni izračun.');
  if (!draft.reason.trim() || !draft.sourceAcknowledged || !draft.temporalAcknowledged)
    throw new Error('Vpiši razlog in izrecno potrdi pregled virov ter časovno konvencijo.');
  const material = source.materials.find((m) => m.id === draft.materialId),
    mapping = source.mappings.find((m) => m.material_use_id === draft.materialId),
    quantity = source.quantities?.find((q) => q.id === material?.quantity_observation_id),
    product = source.products.find((p) => p.id === mapping?.product_revision.id);
  if (
    !material ||
    material.inclusion !== 'included' ||
    !mapping ||
    mapping.decision !== 'accepted' ||
    !quantity ||
    quantity.value_state !== 'known' ||
    decimal(quantity.value!) !== '1' ||
    quantity.unit?.unit_id !== 'item' ||
    quantity.unit.dimension !== 'count' ||
    !product ||
    !samePhysicalPin(mapping.product_revision, ref(product))
  )
    throw new Error(
      'Ta pot zahteva eno dejansko vključeno opremo z znano količino 1 item in točnim pregledanim mappingom.',
    );
  const aggregate = one(sources.aggregates, draft.aggregateId, 'agregat'),
    equipment = one(sources.equipment, draft.equipmentId, 'opremo');
  const a = aggregate.value,
    e = equipment.value;
  if (
    a.application_basis !== 'aggregate_once' ||
    a.scaling_rule_id !== rule.rule_id ||
    a.physical_scope_id !== material.physical_scope_id ||
    e.physical_scope_id !== material.physical_scope_id ||
    e.count !== 1 ||
    e.product_ref?.definition !== 'ProductRevision' ||
    !samePhysicalPin(e.product_ref.revision, ref(product)) ||
    compare(a.declared_service_period_years, project.reference_period.value) !== 0
  )
    throw new Error(
      'Agregat, obdobje, oprema in pripeti produkt ne opisujejo istega fizičnega predmeta.',
    );
  if (!draft.eventIds.length || new Set(draft.eventIds).size !== draft.eventIds.length)
    throw new Error('Izrecno izberi vse različne dogodke, ki jih agregat že vključuje.');
  const events = draft.eventIds
    .map((id) => one(sources.events, id, 'pokriti servis'))
    .sort((x, y) => compare(x.value.time_years, y.value.time_years));
  const covered = new Set(a.covered_event_refs.map((v) => v.id));
  if (
    covered.size !== events.length ||
    covered.size !== a.covered_event_refs.length ||
    compare(a.event_count_included, String(events.length)) !== 0
  )
    throw new Error('Število in seznam izbranih dogodkov se ne ujemata s pokritostjo agregata.');
  for (let i = 0; i < events.length; i++) {
    const v = events[i].value;
    if (
      !covered.has(v.id) ||
      v.event_type !== 'maintain' ||
      decimal(v.affected_fraction) !== '1' ||
      v.physical_item_ref.id !== e.id ||
      v.aggregation_ref?.id !== a.id ||
      v.reporting_module.module_id !== 'B2' ||
      compare(v.time_years, '0') <= 0 ||
      compare(v.time_years, a.declared_service_period_years) >= 0 ||
      (i > 0 && compare(events[i - 1].value.time_years, v.time_years) >= 0)
    )
      throw new Error(
        'Izbrani servis nima iste opreme, polnega deleža, enoličnega časa in pokritosti B2.',
      );
  }
  const impact = pool.impacts.find((v) => v.id === draft.impactId),
    declaration = pool.declarations.find((v) => v.id === impact?.declaration_revision_id);
  if (
    !impact ||
    !declaration ||
    impact.product_variant_id !== product.product_variant_id ||
    !product.declaration_revision_ids.includes(declaration.id) ||
    impact.declaration_state !== 'declared' ||
    impact.value == null ||
    impact.covered_module_ids.length !== 1 ||
    impact.covered_module_ids[0] !== 'B2' ||
    decimal(impact.reference_basis.quantity) !== '1' ||
    impact.reference_basis.unit.unit_id !== 'item' ||
    impact.reference_basis.unit.dimension !== 'count'
  )
    throw new Error(
      'Izberi dejanski posvojeni faktor B2 za isti produkt in osnovo 1 item; vnos agregata faktorja ne odobri.',
    );
  let factor: MaintenanceChoice<'FactorRevision'> | null = null;
  if (a.factor_ref.definition === 'ImpactObservation') {
    if (!samePhysicalPin(a.factor_ref.revision, ref(impact)))
      throw new Error('Izvorni agregat imenuje drug točen faktor BASE.');
  } else {
    factor = one(sources.factors, draft.factorId, 'izvorni faktor');
    if (a.factor_ref.id !== factor.value.id) throw new Error('Izbran je drug izvorni faktor.');
  }
  const report = profile.report_sets.find((r) => r.report_set_id === draft.reportSetId);
  if (
    !report?.module_refs.some(
      (v) => v.module_id === 'B2' && v.registry_revision_id === impact.module_registry_revision_id,
    )
  )
    throw new Error('Izberi pripeti prikaz, ki izrecno vsebuje B2.');
  const lifecycle = input.resources.find((r) => r.resource_type === 'lifecycle_plan');
  if (!lifecycle || lifecycle.resource_type !== 'lifecycle_plan')
    throw new Error('Najprej javno avtoriraj osnovni življenjski načrt.');
  const last = events[events.length - 1].value.time_years;
  validateMaintenanceCohort(e, profile, project.reference_period, events[0].value.time_years, last);
  if (
    lifecycle.payload.events.some(
      (v) =>
        v.physical_scope_id === material.physical_scope_id &&
        v.event_type !== 'maintain' &&
        v.event_type !== 'install' &&
        compare(v.time_years, last) <= 0,
    )
  )
    throw new Error(
      'Nepregleden agregat ne sme prečkati zamenjave, obnove ali odstranitve te opreme.',
    );
  const now = new Date().toISOString().replace(/\.\d{3}Z$/u, 'Z');
  const markers = await Promise.all(
    events.map(({ value }) =>
      hashRecord({
        id: crypto.randomUUID(),
        workspace_id: project.workspace_id,
        created_at: now,
        created_by: input.actor,
        event_type: 'maintain' as const,
        time_years: value.time_years,
        physical_scope_id: material.physical_scope_id,
        affected_fraction: '1',
        rule_id: rule.rule_id,
      }),
    ),
  );
  const plan = await hashRecord({
    ...lifecycle.payload,
    id: crypto.randomUUID(),
    created_at: now,
    created_by: input.actor,
    events: [
      ...lifecycle.payload.events.filter(
        (v) => v.physical_scope_id !== material.physical_scope_id || v.event_type !== 'maintain',
      ),
      ...markers,
    ],
  });
  const evidence = new Map<string, Base.RevisionRef>();
  const selected: readonly {
    value: { evidence_refs: readonly { revision: Base.RevisionRef }[] };
  }[] = [aggregate, equipment, ...events, ...(factor ? [factor] : [])];
  const lifeEvidence = [
    e.service_life,
    e.installation_state.kind === 'retained' ? e.installation_state.remaining_life : null,
  ].flatMap((v) => (v?.state === 'known' ? v.evidence_refs : []));
  for (const v of [...selected.flatMap(({ value }) => value.evidence_refs), ...lifeEvidence]) {
    const actual = pool.evidence.find((x) => samePhysicalPin(ref(x), v.revision));
    if (
      !actual ||
      (evidence.has(actual.id) && !samePhysicalPin(evidence.get(actual.id)!, v.revision))
    )
      throw new Error('Izvorni Evidence ni v točnem prebranem naboru ali je dvoumen.');
    evidence.set(actual.id, ref(actual));
  }
  if (!evidence.size) throw new Error('Originalni izvorni Evidence je obvezen.');
  const body: MaintenanceRt.BindingWrite = {
    resource_write: {
      resource_type: 'lifecycle_plan',
      previous_revision: ref(lifecycle),
      payload: plan,
      reason: draft.reason.trim(),
    },
    selection: {
      base_scenario_revision: ref(baseline),
      methodology_profile_revision: ref(profile),
      profile_rule_id: rule.rule_id,
      material_use_revision: ref(material),
      quantity_revision: ref(quantity),
      product_revision: ref(product),
      mapping_revision: ref(mapping),
      impact_revision: ref(impact),
      declaration_revision: ref(declaration),
      report_set_id: report.report_set_id,
      aggregate: aggregate.selection,
      equipment: equipment.selection,
      events: events.map((v) => v.selection),
      source_factor: factor?.selection ?? null,
      evidence_revisions: [...evidence.values()].sort((x, y) => x.id.localeCompare(y.id)),
    },
  };
  validateContract('maintenance_rt', 'BindingWrite', body);
  return body;
}
export async function verifyMaintenanceDetails(
  value: MaintenanceRt.BindingDetails,
  request?: MaintenanceRt.BindingWrite,
): Promise<MaintenanceRt.BindingDetails> {
  validateContract('maintenance_rt', 'BindingDetails', value);
  const { binding, projection } = value;
  if (
    (await hashRecord(binding)).content_hash !== binding.content_hash ||
    (await hashRecord(projection)).content_hash !== projection.content_hash ||
    !samePhysicalPin(projection.binding_revision, ref(binding)) ||
    binding.normative !== false ||
    projection.normative !== false ||
    binding.temporal_policy !== maintenanceStrategy ||
    projection.temporal_policy !== maintenanceStrategy ||
    projection.events.length !== binding.selection.events.length ||
    projection.events.length === 0 ||
    !projection.events.some((e) => samePhysicalPin(ref(e), projection.anchor_event_revision)) ||
    projection.flow.event_id !== projection.anchor_event_revision.id ||
    projection.flow.activity.value !== '1' ||
    projection.flow.activity.unit.unit_id !== 'item' ||
    projection.selection.factor_observation_ids.length !== 1 ||
    projection.selection.factor_observation_ids[0] !== binding.selection.impact_revision.id ||
    (request && canonicalBase(binding.selection) !== canonicalBase(request.selection))
  )
    throw new Error('Shranjena vezava ali enkratni fizični predlog nima točnih pripetih vsebin.');
  return value;
}
