import type { AverageRt, Base } from '@building-carbon/contracts';
import { ApiError, validateContract } from '../api/client';
import type { ApiClient } from '../api/client';
import { coreResourceTypes } from '../data';
import { canonicalBase, hashRecord, sha256 } from './canonical';
import { samePin, verifyEpdPool } from './epdSourceSets';
import type { EpdSourcePool } from './epdSourceSets';
import { ref } from './inventory';
import { acceptedObservation, confirmsResourceWrite } from './reviewProposal';
import type { ReviewSource } from './review';
import { buildMaterialMappingRule } from './mapping';

export const averageReplacementDisclosure =
  'Ločena nenormativna projektna konvencija: začetna proizvodnja A1–A3 in povprečni prispevek proizvodnje zamenjav B4 v obdobju 0–T. Ne določa datumov fizičnih zamenjav, končne kohorte, prevoza, vgradnje ali odstranitve; ni celovit B4 ali trditev skladnosti s standardom.';

export type AverageCatalog = Extract<Base.RevisionedResource, { resource_type: 'manual_catalog' }>;
export type AverageLifecycle = Extract<
  Base.RevisionedResource,
  { resource_type: 'lifecycle_plan' }
>;
export type AverageSources = Readonly<{
  project: Base.Project;
  etag: string;
  profile: Base.MethodologyProfileRevision;
  resources: readonly Base.RevisionedResource[];
  lifecycle: AverageLifecycle;
  catalog: AverageCatalog | null;
  pool: EpdSourcePool;
  materials: readonly Base.MaterialUseRevision[];
  quantities: readonly Base.QuantityObservation[];
  elements: readonly Base.ElementRevision[];
}>;

const literal = (value: unknown, expected: string) =>
  !!value && typeof value === 'object' && 'literal' in value && value.literal === expected;
export function averageReplacementOptIn(profile: Base.MethodologyProfileRevision): boolean {
  return averageReplacementConvention(profile, '1');
}

export function averageReplacementOptInV2(profile: Base.MethodologyProfileRevision): boolean {
  return averageReplacementConvention(profile, '2');
}

function averageReplacementConvention(
  profile: Base.MethodologyProfileRevision,
  revision: '1' | '2',
): boolean {
  const count = profile.rules.filter((r) => r.rule_kind === 'replacement_count'),
    schedule = profile.rules.filter((r) => r.rule_kind === 'replacement_schedule');
  if (count.length !== 1 || schedule.length !== 1 || profile.normative_compliance_claim)
    return false;
  const c = count[0],
    s = schedule[0],
    p = c.parameters;
  return (
    c.strategy_id === 'engineering_average_replacement_count' &&
    s.strategy_id === 'period_aggregate_no_physical_replacement_schedule' &&
    [c, s].every(
      (r) =>
        r.strategy_revision === revision &&
        r.choice_status === 'project_choice' &&
        r.verification_status === 'explicit_project_convention',
    ) &&
    literal(p.formula, 'max(0,divide_28_HALF_EVEN(T,RSL)-1)') &&
    p.precision === '28' &&
    literal(p.rounding, 'ROUND_HALF_EVEN') &&
    literal(p.count_rounding, 'none') &&
    p.initial_included === false &&
    literal(p.period_attribution, 'whole_reference_period_B4') &&
    literal(p.time_anchor, 'genuine_installation_only') &&
    literal(p.factor_temporal_policy, 'static_explicit') &&
    literal(p.process_scope, 'replacement_production_only') &&
    literal(p.source_production_module, 'A1-A3') &&
    literal(p.derived_reporting_module, 'B4') &&
    literal(p.terminal_instance_history, 'not_modelled_outside_supported_scope') &&
    literal(p.transport_installation_disposal, 'outside_supported_scope') &&
    s.parameters.physical_replacement_events === false &&
    s.parameters.terminal_cohort === false
  );
}

function unique<T extends { id: string; content_hash: string }>(rows: readonly T[]): T[] {
  const result = new Map<string, T>();
  for (const row of rows) {
    const previous = result.get(row.id);
    if (previous && !samePin(ref(previous), ref(row)))
      throw new Error('Ista izvorna identiteta ima različni vsebini. Znova preberi vire.');
    result.set(row.id, row);
  }
  return [...result.values()];
}

/** Reads only actual current public resources; no numeric snapshot is required. */
export async function readAverageSources(
  api: ApiClient,
  projectId: string,
  profile: Base.MethodologyProfileRevision,
  signal?: AbortSignal,
): Promise<AverageSources> {
  const opened = await api.call('getProject', { path: { id: projectId }, signal }),
    project = opened.data;
  if (
    !opened.etag ||
    project.status !== 'active' ||
    project.methodology_profile_revision_id !== profile.id ||
    profile.workspace_id !== project.workspace_id ||
    (await hashRecord(project)).content_hash !== project.content_hash ||
    (await hashRecord(profile)).content_hash !== profile.content_hash ||
    (await hashRecord(profile.module_registry)).content_hash !==
      profile.module_registry.content_hash
  )
    throw new Error('Projekt in izbrani profil nimata točne trenutne pripete vsebine.');
  if (!averageReplacementOptIn(profile))
    throw new Error('Profil nima izrecne nenormativne konvencije povprečnih zamenjav.');
  const resources: Base.RevisionedResource[] = [];
  for (const resource_type of coreResourceTypes) {
    try {
      const resource = (
        await api.call('getProjectResource', { path: { id: projectId, resource_type }, signal })
      ).data;
      if (
        resource.resource_type !== resource_type ||
        resource.project_id !== projectId ||
        resource.workspace_id !== project.workspace_id ||
        (await hashRecord(resource)).content_hash !== resource.content_hash
      )
        throw new Error('Trenutni projektni vir nima pravilne točne vsebine.');
      resources.push(resource);
    } catch (error) {
      if (!(error instanceof ApiError && error.status === 404)) throw error;
    }
  }
  const lifecycle = resources.find(
      (r): r is AverageLifecycle => r.resource_type === 'lifecycle_plan',
    ),
    catalog =
      resources.find((r): r is AverageCatalog => r.resource_type === 'manual_catalog') ?? null;
  if (!lifecycle)
    throw new Error('Najprej avtoriraj dejanski življenjski scenarij in izvorno RSL.');
  const products: Base.ProductRevision[] = [...(catalog?.payload.products ?? [])],
    declarations: Base.DeclarationRevision[] = [...(catalog?.payload.declarations ?? [])],
    impacts: Base.ImpactObservation[] = [...(catalog?.payload.impacts ?? [])],
    evidence: Base.Evidence[] = [...(catalog?.payload.evidence ?? [])],
    materials: Base.MaterialUseRevision[] = [],
    quantities: Base.QuantityObservation[] = [],
    elements: Base.ElementRevision[] = [];
  let bytes = new TextEncoder().encode(JSON.stringify(resources)).length,
    count = 0;
  for (const pin of project.active_dataset_revision_refs) {
    const manifest = (await api.call('getDatasetManifest', { path: { id: pin.id }, signal })).data;
    if (
      !samePin(ref(manifest), pin) ||
      manifest.workspace_id !== project.workspace_id ||
      (await hashRecord(manifest)).content_hash !== pin.content_hash
    )
      throw new Error('Izvorna zbirka ne ustreza trenutni projektni priponki.');
    for (const kind of [
      'material_use',
      'quantity',
      'product',
      'declaration',
      'impact',
      'evidence',
      'element_revision',
    ] as const) {
      const section = manifest.sections.find((s) => s.kind === kind);
      if (!section) continue;
      const pins = new Map(section.record_refs.map((p) => [p.id, p.content_hash])),
        seen = new Set<string>(),
        cursors = new Set<string>();
      if (pins.size !== section.record_count || pins.size !== section.record_refs.length)
        throw new Error('Izvorni odsek nima enoličnih priponk.');
      let cursor: string | undefined;
      do {
        const page = (
          await api.call('listDatasetRecords', {
            path: { id: pin.id },
            query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
            signal,
          })
        ).data;
        if (
          page.kind !== kind ||
          !samePin(page.dataset_revision_ref, pin) ||
          page.section_hash !== section.section_hash ||
          page.items.length > 200
        )
          throw new Error('Izvorna stran ne pripada točnemu odseku zbirke.');
        for (const row of page.items) {
          if (
            seen.has(row.id) ||
            pins.get(row.id) !== row.content_hash ||
            row.workspace_id !== project.workspace_id ||
            (await hashRecord(row)).content_hash !== row.content_hash
          )
            throw new Error('Izvorni zapis je podvojen ali nima pripete točne vsebine.');
          seen.add(row.id);
        }
        if (page.kind === 'material_use') materials.push(...page.items);
        if (page.kind === 'quantity') quantities.push(...page.items);
        if (page.kind === 'product') products.push(...page.items);
        if (page.kind === 'declaration') declarations.push(...page.items);
        if (page.kind === 'impact') impacts.push(...page.items);
        if (page.kind === 'evidence') evidence.push(...page.items);
        if (page.kind === 'element_revision') elements.push(...page.items);
        bytes += new TextEncoder().encode(JSON.stringify(page.items)).length;
        count += page.items.length;
        if (bytes > 16 * 1024 * 1024 || count > 50000)
          throw new Error('Izvorni nabor presega mejo obrazca. Izberi ožji projektni nabor.');
        cursor = page.next_cursor ?? undefined;
        if (cursor && cursors.has(cursor)) throw new Error('Strežnik je ponovil izvorno stran.');
        if (cursor) cursors.add(cursor);
      } while (cursor);
      if (seen.size !== pins.size) throw new Error('Manjka del izrecno pripetih izvornih zapisov.');
    }
  }
  for (const resource of resources)
    if (resource.resource_type === 'quantity_selections')
      quantities.push(...resource.payload.observations);
  const after = await api.call('getProject', { path: { id: projectId }, signal });
  if (!samePin(ref(project), ref(after.data)) || opened.etag !== after.etag)
    throw new Error('Projekt se je med branjem spremenil. Izrecno znova odpri vire.');
  return {
    project,
    etag: opened.etag,
    profile,
    resources,
    lifecycle,
    catalog,
    pool: await verifyEpdPool(project, { products, declarations, impacts, evidence }),
    materials: unique(materials),
    quantities: unique(quantities),
    elements: unique(elements),
  };
}

export function averageQuantity(context: AverageSources, material: Base.MaterialUseRevision) {
  const selections = context.resources.flatMap((r) =>
    r.resource_type === 'quantity_selections'
      ? r.payload.selections.filter((s) => s.material_use_id === material.id)
      : [],
  );
  if (selections.length > 1) throw new Error('Postavka ima več izbranih količin.');
  return context.quantities.find(
    (q) => q.id === (selections[0]?.quantity_observation_id ?? material.quantity_observation_id),
  );
}
/** Author a rule from the current explicit quantity choice; native preview verifies its review. */
export async function averageMaterialMappingRule(
  context: AverageSources,
  material: Base.MaterialUseRevision,
  product: Base.ProductRevision,
  actor: string,
): Promise<Base.MappingRule> {
  const materials = context.materials.filter((row) => row.id === material.id),
    products = context.pool.products.filter((row) => row.id === product.id),
    applications = context.resources.flatMap((resource) =>
      resource.resource_type === 'application_requirements'
        ? resource.payload.filter((row) => row.id === material.application_requirements_revision_id)
        : [],
    ),
    quantity = averageQuantity(context, material);
  if (
    materials.length !== 1 ||
    !samePin(ref(materials[0]), ref(material)) ||
    products.length !== 1 ||
    !samePin(ref(products[0]), ref(product)) ||
    applications.length !== 1 ||
    !quantity?.unit ||
    quantity.value_state !== 'known' ||
    quantity.status.review !== 'accepted' ||
    quantity.value === null ||
    material.workspace_id !== context.project.workspace_id ||
    quantity.workspace_id !== material.workspace_id ||
    product.workspace_id !== material.workspace_id ||
    applications[0].workspace_id !== material.workspace_id
  )
    throw new Error(
      'Trenutni proizvod, postavka, izbrana količina ali aplikacijska zahteva ni točno razrešena.',
    );
  for (const record of [material, quantity, product, applications[0]])
    if ((await hashRecord(record)).content_hash !== record.content_hash)
      throw new Error('Izvorni zapis povezave nima točnega nespremenljivega pečata.');
  if (quantity.id === material.quantity_observation_id)
    return buildMaterialMappingRule(material, quantity, product, applications[0], actor);
  if (quantity.subject_id !== material.id)
    throw new Error('Izbrana količina ne pripada točni materialni postavki.');
  // The selected QuantitySelection remains a separate source. Never rewrite
  // MaterialUse.quantity_observation_id or its immutable hash to satisfy the legacy helper.
  const rule: Base.MappingRule = await hashRecord({
    id: crypto.randomUUID(),
    workspace_id: material.workspace_id,
    created_at: new Date().toISOString(),
    created_by: actor,
    rule_id: crypto.randomUUID(),
    version: '1',
    scope: 'material_use_override' as const,
    scope_id: material.id,
    priority: 100,
    conditions: [
      { field: 'unit_dimension' as const, operator: 'eq' as const, value: quantity.unit.dimension },
    ],
    target_product_revision: ref(product),
    application_requirements_revision: ref(applications[0]),
    review_state: 'accepted' as const,
  });
  validateContract('base', 'MappingRule', rule);
  return rule;
}
export function averageMaterialLabel(
  context: AverageSources,
  material: Base.MaterialUseRevision,
): string {
  const element = context.elements.find((e) => e.id === material.element_revision_id),
    quantity = averageQuantity(context, material);
  return `${element?.ifc_class ?? 'Materialna postavka'} · ${quantity?.value ?? 'neznana količina'} ${quantity?.unit?.unit_id ?? ''} · ${quantity?.source_path ?? material.content_hash.slice(0, 8)}`;
}
export function averageOriginalFactors(context: AverageSources): Base.ImpactObservation[] {
  return context.pool.impacts.filter(
    (i) =>
      i.covered_module_ids.length === 1 &&
      i.covered_module_ids[0] === 'A1-A3' &&
      i.declaration_state === 'declared' &&
      i.value !== null &&
      i.status.review === 'accepted',
  );
}

export function averagePrepareRequest(
  context: AverageSources,
  materialId: string,
  factorId: string,
  reportSetId: string,
  reason: string,
): AverageRt.PrepareRequest {
  const material = context.materials.find((m) => m.id === materialId),
    factor = averageOriginalFactors(context).find((i) => i.id === factorId),
    report = context.profile.report_sets.find((s) => s.report_set_id === reportSetId);
  if (!material || material.inclusion !== 'included' || !factor || !report || !reason.trim())
    throw new Error('Izberi dejansko vključeno postavko, izvorni faktor, pogled in razlog.');
  if (
    !report.module_refs.some((m) => m.module_id === 'A1-A3') ||
    !report.module_refs.some((m) => m.module_id === 'B4')
  )
    throw new Error('Pogled mora izrecno obsegati začetno A1–A3 in povprečno proizvodnjo B4.');
  const request = {
    project_revision: ref(context.project),
    methodology_profile_revision: ref(context.profile),
    lifecycle_resource_revision: ref(context.lifecycle),
    material_use_revision: ref(material),
    original_factor_revision: ref(factor),
    report_set_id: reportSetId,
    reason,
  };
  validateContract('average_rt', 'PrepareRequest', request);
  return request;
}

export async function verifyAverageProposal(
  proposal: AverageRt.PreparedCandidate,
  project: Pick<Base.Project, 'project_id' | 'workspace_id'>,
  request?: AverageRt.PrepareRequest,
): Promise<AverageRt.PreparedCandidate> {
  validateContract('average_rt', 'PreparedCandidate', proposal);
  for (const value of [
    proposal,
    proposal.model,
    proposal.source_evidence,
    proposal.engineering_declaration,
    proposal.product_revision,
    proposal.derived_impact,
  ])
    if (
      value.workspace_id !== project.workspace_id ||
      (await hashRecord(value)).content_hash !== value.content_hash
    )
      throw new Error('Izpeljani zapis nima točne potrjene vsebine.');
  const source = proposal.model.source_context,
    calculation = proposal.model.calculation,
    encoded = canonicalBase(proposal.model);
  if (
    proposal.project_id !== project.project_id ||
    proposal.model.project_id !== project.project_id ||
    source.project_revision.project_id !== project.project_id ||
    !averageReplacementOptIn(source.methodology_profile) ||
    (await sha256(encoded)) !== proposal.source_document.sha256 ||
    new TextEncoder().encode(encoded).length !== proposal.source_document.byte_length ||
    proposal.source_evidence.source_text !== encoded ||
    proposal.source_evidence.source_document_id !== proposal.source_document.artifact_id ||
    proposal.source_evidence.source_content_hash !== proposal.source_document.sha256 ||
    calculation.source_factor_value !== source.original_impact.value ||
    calculation.derived_factor_value !== proposal.derived_impact.value ||
    proposal.derived_impact.declaration_revision_id !== proposal.engineering_declaration.id ||
    source.source_anchor.no_carbon_snapshot !== true ||
    source.source_event.time_years !== '0' ||
    source.source_event.event_type !== 'install'
  )
    throw new Error('Predlog ni točna izpeljava iz pripetega vira in obdobja.');
  if (
    request &&
    (!samePin(ref(source.project_revision), request.project_revision) ||
      !samePin(ref(source.methodology_profile), request.methodology_profile_revision) ||
      !samePin(ref(source.lifecycle_resource_revision), request.lifecycle_resource_revision) ||
      !samePin(ref(source.material_use), request.material_use_revision) ||
      !samePin(ref(source.original_impact), request.original_factor_revision) ||
      source.report_set_id !== request.report_set_id)
  )
    throw new Error('Strežnik je zamenjal izrecno izbrani izvor predloga.');
  return proposal;
}

export function isAveragePromotion(
  original: Base.ImpactObservation,
  accepted: Base.ImpactObservation,
): boolean {
  if (accepted.status.review !== 'accepted') return false;
  const normalize = (v: Base.ImpactObservation) => {
    const { id, content_hash, created_at, created_by, ...rest } = v;
    void id;
    void content_hash;
    void created_at;
    void created_by;
    return { ...rest, status: { ...rest.status, review: 'candidate' } };
  };
  return canonicalBase(normalize(original)) === canonicalBase(normalize(accepted));
}
export function averageAdoptedImpacts(
  context: AverageSources,
  proposal: AverageRt.PreparedCandidate,
) {
  return (
    context.catalog?.payload.impacts.filter((v) =>
      isAveragePromotion(proposal.derived_impact, v),
    ) ?? []
  );
}
function appendExact<T extends { id: string; content_hash: string }>(
  rows: readonly T[],
  value: T,
): T[] {
  const old = rows.find((r) => r.id === value.id);
  if (old && !samePin(ref(old), ref(value)))
    throw new Error('Obstoječe nespremenljive revizije ni dovoljeno prepisati.');
  return old ? [...rows] : [...rows, value];
}
export async function averageAdoptionWrite(
  context: AverageSources,
  proposal: AverageRt.PreparedCandidate,
  actor: string,
  reason: string,
): Promise<{ impact: Base.ImpactObservation; body: Base.ResourceWriteRequest }> {
  await verifyAverageProposal(proposal, context.project);
  const source = proposal.model.source_context,
    material = context.materials.find((m) => m.id === source.material_use.id),
    quantity = material ? averageQuantity(context, material) : undefined;
  if (
    !samePin(ref(context.profile), ref(source.methodology_profile)) ||
    !samePin(ref(context.lifecycle.payload), ref(source.lifecycle_plan)) ||
    canonicalBase(context.project.reference_period) !==
      canonicalBase(source.project_revision.reference_period) ||
    !material ||
    !samePin(ref(material), ref(source.material_use)) ||
    !quantity ||
    !samePin(ref(quantity), ref(source.quantity_observation))
  )
    throw new Error(
      'Izvorni podatki izpeljave so se spremenili. Začni novo izpeljavo iz trenutnih virov.',
    );
  if (!reason.trim()) throw new Error('Vnesi razlog objave izpeljanega kandidata.');
  if (averageAdoptedImpacts(context, proposal).length)
    throw new Error('Izpeljani faktor je že objavljen. Izberi in preglej njegovo točno revizijo.');
  const previous = context.catalog?.payload ?? {
      products: [],
      declarations: [],
      impacts: [],
      evidence: [],
    },
    impact = await acceptedObservation(
      'ImpactObservation',
      proposal.derived_impact,
      actor,
      new Date().toISOString(),
    ),
    body: Base.ResourceWriteRequest = {
      resource_type: 'manual_catalog',
      previous_revision: context.catalog ? ref(context.catalog) : null,
      payload: {
        products: appendExact(previous.products, proposal.product_revision),
        declarations: appendExact(previous.declarations, proposal.engineering_declaration),
        impacts: appendExact(previous.impacts, impact),
        evidence: appendExact(previous.evidence, proposal.source_evidence),
      },
      reason,
    };
  validateContract('base', 'ResourceWriteRequest', body);
  return { impact, body };
}
export async function verifyAverageAdoption(
  resource: Base.RevisionedResource,
  body: Base.ResourceWriteRequest,
) {
  if (
    !confirmsResourceWrite(resource, body) ||
    (await hashRecord(resource)).content_hash !== resource.content_hash
  )
    throw new Error('Katalog ne potrjuje točno poslanih novih revizij.');
  return resource;
}
export function averageReviewSources(context: AverageSources): ReviewSource[] {
  return [
    { definition: 'MethodologyProfileRevision', record: context.profile },
    ...context.pool.products.map((record) => ({ definition: 'ProductRevision' as const, record })),
    ...context.pool.declarations.map((record) => ({
      definition: 'DeclarationRevision' as const,
      record,
    })),
    ...context.pool.impacts.map((record) => ({ definition: 'ImpactObservation' as const, record })),
    ...context.pool.evidence.map((record) => ({ definition: 'Evidence' as const, record })),
  ];
}
export function averageScenarioWrite(
  context: AverageSources,
  reason: string,
): Base.ScenarioCreateRequest {
  if (!reason.trim()) throw new Error('Vnesi razlog novega dejanskega scenarija.');
  return {
    parent_revision_id: null,
    baseline_revision_id: null,
    changes: [],
    reason,
    base_project_revision: ref(context.project),
    resource_revision_refs: context.resources.map((r) => ({
      resource_type: r.resource_type,
      revision: ref(r),
    })),
    dataset_revision_refs: context.project.active_dataset_revision_refs,
  };
}
export function averageBindingRequest(
  context: AverageSources,
  proposal: AverageRt.PreparedCandidate,
  impactId: string,
  mapping: Base.MappingDecision,
  reason: string,
): AverageRt.BindRequest {
  const source = proposal.model.source_context,
    material = context.materials.find((m) => m.id === source.material_use.id),
    quantity = material ? averageQuantity(context, material) : undefined,
    impact = averageAdoptedImpacts(context, proposal).find((v) => v.id === impactId),
    product = context.pool.products.find((p) => p.id === proposal.product_revision.id),
    declaration = context.pool.declarations.find(
      (d) => d.id === proposal.engineering_declaration.id,
    ),
    evidence = context.pool.evidence.find((e) => e.id === proposal.source_evidence.id);
  if (
    !reason.trim() ||
    !material ||
    !quantity ||
    !impact ||
    !product ||
    !declaration ||
    !evidence ||
    !samePin(ref(material), ref(source.material_use)) ||
    !samePin(ref(quantity), ref(source.quantity_observation)) ||
    !samePin(ref(product), ref(proposal.product_revision)) ||
    !samePin(ref(declaration), ref(proposal.engineering_declaration)) ||
    !samePin(ref(evidence), ref(proposal.source_evidence)) ||
    mapping.decision !== 'accepted' ||
    mapping.material_use_id !== material.id ||
    !samePin(mapping.product_revision, ref(product))
  )
    throw new Error(
      'Vezava zahteva točne objavljene zapise, nespremenjeno količino in sprejeto novo povezavo.',
    );
  const request: AverageRt.BindRequest = {
    proposal_revision: ref(proposal),
    reason,
    selection: {
      methodology_profile_revision: ref(context.profile),
      lifecycle_resource_revision: ref(context.lifecycle),
      lifecycle_plan_revision: ref(context.lifecycle.payload),
      material_use_revision: ref(material),
      quantity_revision: ref(quantity),
      product_revision: ref(product),
      mapping_revision: ref(mapping),
      impact_revision: ref(impact),
      declaration_revision: ref(declaration),
      evidence_revision: ref(evidence),
      report_set_id: source.report_set_id,
    },
  };
  validateContract('average_rt', 'BindRequest', request);
  return request;
}
export async function verifyAverageBinding(
  binding: AverageRt.Binding,
  project: Base.Project,
  request?: AverageRt.BindRequest,
) {
  validateContract('average_rt', 'Binding', binding);
  if (
    binding.workspace_id !== project.workspace_id ||
    binding.project_id !== project.project_id ||
    (await hashRecord(binding)).content_hash !== binding.content_hash ||
    (request &&
      (!samePin(ref(binding.proposal), request.proposal_revision) ||
        canonicalBase(binding.selection) !== canonicalBase(request.selection)))
  )
    throw new Error('Potrdilo vezave ne potrjuje točnega zahtevanega izbora.');
  await verifyAverageProposal(binding.proposal, project);
  const records = binding.accepted_records,
    expected = [
      [records.product_revision, binding.selection.product_revision],
      [records.mapping_decision, binding.selection.mapping_revision],
      [records.derived_impact, binding.selection.impact_revision],
      [records.engineering_declaration, binding.selection.declaration_revision],
      [records.source_evidence, binding.selection.evidence_revision],
    ] as const;
  for (const [record, pin] of expected)
    if (
      record.workspace_id !== project.workspace_id ||
      !samePin(ref(record), pin) ||
      (await hashRecord(record)).content_hash !== record.content_hash
    )
      throw new Error('Sprejeti zapisi ne ustrezajo točnim priponkam potrdila vezave.');
  if (
    !isAveragePromotion(binding.proposal.derived_impact, records.derived_impact) ||
    !samePin(ref(records.product_revision), ref(binding.proposal.product_revision)) ||
    !samePin(ref(records.engineering_declaration), ref(binding.proposal.engineering_declaration)) ||
    !samePin(ref(records.source_evidence), ref(binding.proposal.source_evidence)) ||
    records.mapping_decision.decision !== 'accepted' ||
    records.mapping_decision.material_use_id !== binding.selection.material_use_revision.id ||
    !samePin(records.mapping_decision.product_revision, binding.selection.product_revision)
  )
    throw new Error('Vezava je zamenjala izpeljano vrednost, dokazilo ali pregledano povezavo.');
  return binding;
}
