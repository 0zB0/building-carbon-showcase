import type { AverageV2Rt, Base, Ui } from '@building-carbon/contracts';
import { ApiError, validateContract } from '../api/client';
import type { ApiClient } from '../api/client';
import { averageReplacementOptInV2, isAveragePromotion } from './averageReplacements';
import type { AverageCatalog, AverageLifecycle } from './averageReplacements';
import { canonicalBase, hashRecord, sha256 } from './canonical';
import { samePin } from './epdSourceSets';
import { ref } from './inventory';
import { acceptedObservation } from './reviewProposal';
import type { ReviewSource } from './review';
import { verifySubjectPage } from './scenarioSubjects';

export type AverageV2Context = Readonly<{
  project: Base.Project;
  etag: string;
  profile: Base.MethodologyProfileRevision;
  lifecycle: AverageLifecycle;
  catalog: AverageCatalog | null;
}>;
export type AverageV2MappedRow = Readonly<{
  row: AverageV2Rt.SourceMaterialRow;
  material: Base.MaterialUseRevision;
  requirements: Base.ApplicationRequirementSet;
}>;

/* One page owns a finite set of heavy native requests. Preserve server
 * admission for other callers while avoiding this page racing with itself.
 * Aborting a queued caller rejects promptly but never frees a preceding turn. */
export function createAverageV2RequestLane() {
  let tail: Promise<void> = Promise.resolve();
  return function run<T>(signal: AbortSignal, operation: () => Promise<T>): Promise<T> {
    signal.throwIfAborted();
    const turn = tail.then(() => {
      signal.throwIfAborted();
      return operation();
    });
    tail = turn.then(
      () => undefined,
      () => undefined,
    );
    return new Promise<T>((resolve, reject) => {
      const abort = () => {
        signal.removeEventListener('abort', abort);
        reject(signal.reason ?? new DOMException('Zahteva je preklicana.', 'AbortError'));
      };
      signal.addEventListener('abort', abort, { once: true });
      turn.then(
        (value) => {
          signal.removeEventListener('abort', abort);
          resolve(value);
        },
        (error) => {
          signal.removeEventListener('abort', abort);
          reject(error);
        },
      );
      if (signal.aborted) abort();
    });
  };
}

export async function readAverageV2Context(
  api: ApiClient,
  projectId: string,
  profile: Base.MethodologyProfileRevision,
  signal?: AbortSignal,
): Promise<AverageV2Context> {
  const opened = await api.call('getProject', { path: { id: projectId }, signal });
  const project = opened.data;
  if (
    !opened.etag ||
    project.status !== 'active' ||
    project.project_id !== projectId ||
    project.workspace_id !== profile.workspace_id ||
    project.methodology_profile_revision_id !== profile.id ||
    !averageReplacementOptInV2(profile) ||
    (await hashRecord(project)).content_hash !== project.content_hash ||
    (await hashRecord(profile)).content_hash !== profile.content_hash
  )
    throw new Error('Trenutni projekt nima točno izbranega nenormativnega profila v2.');
  async function resource(type: 'lifecycle_plan' | 'manual_catalog') {
    const value = (
      await api.call('getProjectResource', {
        path: { id: projectId, resource_type: type },
        signal,
      })
    ).data;
    if (
      value.resource_type !== type ||
      value.workspace_id !== project.workspace_id ||
      value.project_id !== projectId ||
      (await hashRecord(value)).content_hash !== value.content_hash
    )
      throw new Error('Projektni vir nima pravilnega obsega in nespremenljivega pečata.');
    return value;
  }
  const lifecycle = await resource('lifecycle_plan');
  if (lifecycle.resource_type !== 'lifecycle_plan') throw new Error('Manjka življenjski scenarij.');
  let catalog: AverageCatalog | null = null;
  try {
    const current = await resource('manual_catalog');
    if (current.resource_type !== 'manual_catalog') throw new Error('Neveljaven katalog.');
    catalog = current;
  } catch (error) {
    if (!(error instanceof ApiError && error.status === 404)) throw error;
  }
  return { project, etag: opened.etag, profile, lifecycle, catalog };
}

export function averageV2PlanRequest(
  context: AverageV2Context,
  reason: string,
): AverageV2Rt.SourcePlanPrepareRequest {
  const body = {
    project_revision: ref(context.project),
    methodology_profile_revision: ref(context.profile),
    lifecycle_resource_revision: ref(context.lifecycle),
    reason,
  };
  validateContract('average_v2_rt', 'SourcePlanPrepareRequest', body);
  return body;
}
export function verifyAverageV2Plan(
  value: AverageV2Rt.SourcePlanSummary,
  project: Pick<Base.Project, 'workspace_id' | 'project_id'>,
  request?: AverageV2Rt.SourcePlanPrepareRequest,
) {
  validateContract('average_v2_rt', 'SourcePlanSummary', value);
  if (
    value.workspace_id !== project.workspace_id ||
    value.project_id !== project.project_id ||
    (request &&
      (!samePin(value.project_revision, request.project_revision) ||
        !samePin(value.methodology_profile_revision, request.methodology_profile_revision) ||
        !samePin(value.lifecycle_resource_revision, request.lifecycle_resource_revision)))
  )
    throw new Error('Izvorni načrt ne potrjuje točno zahtevanega projekta in virov.');
  return value;
}
export async function verifyAverageV2MaterialPage(
  page: AverageV2Rt.SourceMaterialPage,
  plan: AverageV2Rt.SourcePlanSummary,
  offset: number,
  cursor?: string,
) {
  validateContract('average_v2_rt', 'SourceMaterialPage', page);
  if (
    page.workspace_id !== plan.workspace_id ||
    page.project_id !== plan.project_id ||
    !samePin(page.source_plan_revision, plan.source_plan_revision) ||
    page.offset !== offset ||
    page.total_count !== plan.material_count ||
    page.items.length > 200 ||
    page.offset + page.items.length > page.total_count ||
    (page.next_cursor !== null) !== page.offset + page.items.length < page.total_count ||
    (page.next_cursor && (page.next_cursor === cursor || page.items.length === 0))
  )
    throw new Error('Stran materialov ni točen neprekinjen del izbranega načrta.');
  const ids = new Set<string>();
  for (const row of page.items) {
    if (ids.has(row.material_use_revision.id))
      throw new Error('Stran ponavlja isto materialno postavko.');
    ids.add(row.material_use_revision.id);
    if (
      row.quantity &&
      (row.quantity.workspace_id !== plan.workspace_id ||
        (await hashRecord(row.quantity)).content_hash !== row.quantity.content_hash)
    )
      throw new Error('Izbrana izvorna količina nima pravilnega pečata.');
    if (
      new Set(row.original_factors.map((f) => f.revision.id)).size !== row.original_factors.length
    )
      throw new Error('Stran ponavlja identiteto izvornega faktorja.');
  }
  return page;
}
export function averageV2ModelRequest(
  context: AverageV2Context,
  plan: AverageV2Rt.SourcePlanSummary,
  row: AverageV2Rt.SourceMaterialRow,
  factorId: string,
  reportSetId: string,
  reason: string,
): AverageV2Rt.ModelPrepareRequest {
  const choices = row.original_factors.filter((f) => f.revision.id === factorId);
  if (
    choices.length !== 1 ||
    !row.quantity ||
    row.quantity.value_state !== 'known' ||
    !row.service_life ||
    !row.rsl_unconditional ||
    !samePin(plan.methodology_profile_revision, ref(context.profile)) ||
    !samePin(plan.lifecycle_resource_revision, ref(context.lifecycle))
  )
    throw new Error('Izberi točen izvorni faktor, znano količino in brezpogojno izvorno RSL.');
  const body: AverageV2Rt.ModelPrepareRequest = {
    project_revision: ref(context.project),
    source_plan_revision: plan.source_plan_revision,
    material_use_revision: row.material_use_revision,
    original_factor_revision: choices[0].revision,
    report_set_id: reportSetId,
    reason,
  };
  validateContract('average_v2_rt', 'ModelPrepareRequest', body);
  return body;
}
export async function verifyAverageV2Candidate(
  value: AverageV2Rt.Candidate,
  project: Pick<Base.Project, 'project_id' | 'workspace_id'>,
  plan?: AverageV2Rt.SourcePlanSummary,
  request?: AverageV2Rt.ModelPrepareRequest,
) {
  validateContract('average_v2_rt', 'Candidate', value);
  for (const record of [
    value,
    value.model,
    value.model.formula_key,
    value.source_evidence,
    value.engineering_declaration,
    value.product_revision,
    value.derived_impact,
  ]) {
    if (
      ('workspace_id' in record && record.workspace_id !== project.workspace_id) ||
      (await hashRecord(record)).content_hash !== record.content_hash
    )
      throw new Error('Kandidat ali njegov izvorni zapis nima točnega pečata.');
  }
  const model = value.model,
    source = value.source_document,
    encoded = canonicalBase(model);
  if (
    value.project_id !== project.project_id ||
    model.project_id !== project.project_id ||
    source.artifact_id !== model.candidate_ids.artifact_id ||
    value.id !== model.candidate_ids.candidate_id ||
    (await sha256(encoded)) !== source.sha256 ||
    new TextEncoder().encode(encoded).length !== source.byte_length ||
    value.source_evidence.source_text !== encoded ||
    value.source_evidence.source_document_id !== source.artifact_id ||
    value.source_evidence.source_content_hash !== source.sha256 ||
    model.calculation.derived_factor_value !== value.derived_impact.value ||
    value.derived_impact.declaration_revision_id !== value.engineering_declaration.id ||
    !value.product_revision.declaration_revision_ids.includes(value.engineering_declaration.id) ||
    (plan && !samePin(model.source_plan_revision, plan.source_plan_revision)) ||
    (request &&
      (!samePin(model.source_plan_revision, request.source_plan_revision) ||
        !samePin(model.formula_key.original_factor_revision, request.original_factor_revision) ||
        model.formula_key.report_set_id !== request.report_set_id))
  )
    throw new Error('Kandidat ne potrjuje izbranega načrta, faktorja in točnih izvornih bajtov.');
  return value;
}

function appendExact<T extends Base.RevisionRef>(rows: readonly T[], value: T): T[] {
  const old = rows.filter((r) => r.id === value.id);
  if (old.length > 1 || (old.length === 1 && !samePin(old[0], value)))
    throw new Error('Obstoječe nespremenljive revizije ni dovoljeno prepisati.');
  return old.length ? [...rows] : [...rows, value];
}
export function averageV2AdoptedImpacts(
  context: AverageV2Context,
  candidate: AverageV2Rt.Candidate,
) {
  return (
    context.catalog?.payload.impacts.filter((i) =>
      isAveragePromotion(candidate.derived_impact, i),
    ) ?? []
  );
}
export async function averageV2AdoptionWrite(
  context: AverageV2Context,
  plan: AverageV2Rt.SourcePlanSummary,
  candidate: AverageV2Rt.Candidate,
  actor: string,
  reason: string,
): Promise<{ body: Base.ResourceWriteRequest; impact: Base.ImpactObservation }> {
  await verifyAverageV2Candidate(candidate, context.project, plan);
  if (
    !reason.trim() ||
    !samePin(plan.methodology_profile_revision, ref(context.profile)) ||
    !samePin(plan.lifecycle_resource_revision, ref(context.lifecycle)) ||
    canonicalBase(candidate.model.formula_key.reference_period) !==
      canonicalBase(context.project.reference_period)
  )
    throw new Error(
      'Izvorni profil, obdobje ali življenjski vir se je spremenil. Znova pripravi izpeljavo.',
    );
  if (averageV2AdoptedImpacts(context, candidate).length)
    throw new Error('Izpeljani faktor je že objavljen. Izberi njegovo točno revizijo za pregled.');
  const old = context.catalog?.payload ?? {
    products: [],
    declarations: [],
    impacts: [],
    evidence: [],
  };
  const impact = await acceptedObservation(
    'ImpactObservation',
    candidate.derived_impact,
    actor,
    new Date().toISOString(),
  );
  const body: Base.ResourceWriteRequest = {
    resource_type: 'manual_catalog',
    previous_revision: context.catalog ? ref(context.catalog) : null,
    payload: {
      products: appendExact(old.products, candidate.product_revision),
      declarations: appendExact(old.declarations, candidate.engineering_declaration),
      impacts: appendExact(old.impacts, impact),
      evidence: appendExact(old.evidence, candidate.source_evidence),
    },
    reason,
  };
  validateContract('base', 'ResourceWriteRequest', body);
  return { body, impact };
}
export function averageV2ReviewSources(context: AverageV2Context): ReviewSource[] {
  return [
    { definition: 'MethodologyProfileRevision', record: context.profile },
    ...(context.catalog?.payload.products.map((record) => ({
      definition: 'ProductRevision' as const,
      record,
    })) ?? []),
    ...(context.catalog?.payload.declarations.map((record) => ({
      definition: 'DeclarationRevision' as const,
      record,
    })) ?? []),
    ...(context.catalog?.payload.impacts.map((record) => ({
      definition: 'ImpactObservation' as const,
      record,
    })) ?? []),
    ...(context.catalog?.payload.evidence.map((record) => ({
      definition: 'Evidence' as const,
      record,
    })) ?? []),
  ];
}
export type AverageV2ScenarioBasis = Pick<
  Ui.ScenarioSummary,
  'workspace_id' | 'project_id' | 'dataset_revision_refs' | 'resource_revision_refs'
>;
export function averageV2ScenarioWrite(
  context: AverageV2Context,
  basis: AverageV2ScenarioBasis,
  reason: string,
): Base.ScenarioCreateRequest {
  if (
    basis.project_id !== context.project.project_id ||
    basis.workspace_id !== context.project.workspace_id ||
    canonicalBase(basis.dataset_revision_refs) !==
      canonicalBase(context.project.active_dataset_revision_refs) ||
    !basis.resource_revision_refs.some(
      (r) => r.resource_type === 'lifecycle_plan' && samePin(r.revision, ref(context.lifecycle)),
    )
  )
    throw new Error('Izberi dejanski scenarij z istimi izvornimi zbirkami in življenjskim virom.');
  const refs = basis.resource_revision_refs.filter((r) => r.resource_type !== 'manual_catalog');
  if (context.catalog)
    refs.push({ resource_type: 'manual_catalog', revision: ref(context.catalog) });
  const body: Base.ScenarioCreateRequest = {
    parent_revision_id: null,
    baseline_revision_id: null,
    changes: [],
    reason,
    base_project_revision: ref(context.project),
    resource_revision_refs: refs,
    dataset_revision_refs: context.project.active_dataset_revision_refs,
  };
  validateContract('base', 'ScenarioCreateRequest', body);
  return body;
}

/** Resolve only explicitly selected rows and their exact application records.
 * No complete SourceFacts document or dataset is downloaded by this workflow. */
export async function readAverageV2MappingRows(
  api: ApiClient,
  project: Base.Project,
  scenario: Base.RevisionRef,
  rows: readonly AverageV2Rt.SourceMaterialRow[],
  signal?: AbortSignal,
): Promise<AverageV2MappedRow[]> {
  if (
    !rows.length ||
    rows.length > 200 ||
    new Set(rows.map((r) => r.material_use_revision.id)).size !== rows.length
  )
    throw new Error('Izberi od 1 do 200 enoličnih materialnih postavk.');
  const applications = new Map<string, Base.ApplicationRequirementSet>();
  const result: AverageV2MappedRow[] = [];
  for (const row of rows) {
    signal?.throwIfAborted();
    const filter = { record_id: row.material_use_revision.id };
    const page = await verifySubjectPage(
      (
        await api.call('getScenarioSubjectPage', {
          path: { id: scenario.id, kind: 'material_use' },
          query: { limit: 2, ...filter },
          signal,
        })
      ).data,
      'material_use',
      scenario,
      project.project_id,
      project.workspace_id,
      filter,
    );
    if (
      page.items.length !== 1 ||
      page.next_cursor ||
      !samePin(page.items[0].revision, row.material_use_revision)
    )
      throw new Error('Scenarij nima točne izbrane materialne postavke.');
    const material = page.items[0].record;
    let requirements = applications.get(material.application_requirements_revision_id);
    if (!requirements) {
      const reqFilter = { record_id: material.application_requirements_revision_id };
      const reqPage = await verifySubjectPage(
        (
          await api.call('getScenarioSubjectPage', {
            path: { id: scenario.id, kind: 'application_requirements' },
            query: { limit: 2, ...reqFilter },
            signal,
          })
        ).data,
        'application_requirements',
        scenario,
        project.project_id,
        project.workspace_id,
        reqFilter,
      );
      if (reqPage.items.length !== 1 || reqPage.next_cursor)
        throw new Error('Aplikacijska zahteva ni enolično pripeta scenariju.');
      requirements = reqPage.items[0].record;
      applications.set(requirements.id, requirements);
    }
    result.push({ row, material, requirements });
  }
  return result;
}
export async function averageV2MappingRule(
  selected: AverageV2MappedRow,
  product: Base.ProductRevision,
  actor: string,
): Promise<Base.MappingRule> {
  const { row, material, requirements } = selected;
  const quantity = row.quantity;
  if (
    !quantity?.unit ||
    quantity.value_state !== 'known' ||
    quantity.value === null ||
    quantity.status.review !== 'accepted' ||
    !samePin(ref(material), row.material_use_revision) ||
    material.application_requirements_revision_id !== requirements.id ||
    [material, product, requirements, quantity].some(
      (r) => r.workspace_id !== material.workspace_id,
    ) ||
    (quantity.id !== material.quantity_observation_id && quantity.subject_id !== material.id)
  )
    throw new Error(
      'Povezava zahteva točno postavko, izbrano pregledano količino in aplikacijsko zahtevo.',
    );
  for (const record of [material, product, requirements, quantity])
    if ((await hashRecord(record)).content_hash !== record.content_hash)
      throw new Error('Izvorni zapis povezave nima pravilnega nespremenljivega pečata.');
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
    application_requirements_revision: ref(requirements),
    review_state: 'accepted' as const,
  });
  validateContract('base', 'MappingRule', rule);
  return rule;
}
export function averageV2BindRequest(
  context: AverageV2Context,
  plan: AverageV2Rt.SourcePlanSummary,
  candidate: AverageV2Rt.Candidate,
  impact: Base.ImpactObservation,
  rows: readonly AverageV2Rt.SourceMaterialRow[],
  mappings: readonly Base.MappingDecision[],
  reason: string,
): AverageV2Rt.BindBatchRequest {
  if (
    !rows.length ||
    rows.length > 200 ||
    new Set(rows.map((r) => r.material_use_revision.id)).size !== rows.length ||
    !isAveragePromotion(candidate.derived_impact, impact) ||
    !samePin(plan.source_plan_revision, candidate.model.source_plan_revision) ||
    !samePin(plan.lifecycle_resource_revision, ref(context.lifecycle))
  )
    throw new Error(
      'Serija zahteva od 1 do 200 enoličnih postavk in točen objavljen izpeljani faktor.',
    );
  const items = rows.map((row) => {
    const choices = mappings.filter(
      (m) =>
        m.material_use_id === row.material_use_revision.id &&
        m.decision === 'accepted' &&
        samePin(m.product_revision, ref(candidate.product_revision)),
    );
    if (
      choices.length !== 1 ||
      !row.quantity ||
      row.quantity.value_state !== 'known' ||
      !row.rsl_unconditional
    )
      throw new Error(
        'Vsaka izbrana postavka potrebuje svojo točno pregledano količino in novo sprejeto povezavo.',
      );
    return {
      material_use_revision: row.material_use_revision,
      quantity_revision: ref(row.quantity),
      mapping_revision: ref(choices[0]),
    };
  });
  const body: AverageV2Rt.BindBatchRequest = {
    project_revision: ref(context.project),
    source_plan_revision: plan.source_plan_revision,
    candidate_revision: ref(candidate),
    common_selection: {
      methodology_profile_revision: ref(context.profile),
      lifecycle_resource_revision: ref(context.lifecycle),
      lifecycle_plan_revision: ref(context.lifecycle.payload),
      product_revision: ref(candidate.product_revision),
      impact_revision: ref(impact),
      declaration_revision: ref(candidate.engineering_declaration),
      evidence_revision: ref(candidate.source_evidence),
      report_set_id: candidate.model.formula_key.report_set_id,
    },
    items,
    reason,
  };
  validateContract('average_v2_rt', 'BindBatchRequest', body);
  return body;
}
export async function verifyAverageV2Receipt(
  value: AverageV2Rt.BindBatchReceipt,
  context: AverageV2Context,
  request: AverageV2Rt.BindBatchRequest,
) {
  validateContract('average_v2_rt', 'BindBatchReceipt', value);
  if (
    value.workspace_id !== context.project.workspace_id ||
    value.project_id !== context.project.project_id ||
    (await hashRecord(value)).content_hash !== value.content_hash ||
    !samePin(value.source_plan_revision, request.source_plan_revision) ||
    !samePin(value.candidate_revision, request.candidate_revision) ||
    !samePin(
      value.lifecycle_resource_revision,
      request.common_selection.lifecycle_resource_revision,
    ) ||
    value.selected_count !== request.items.length ||
    value.bindings.length !== request.items.length ||
    new Set(value.bindings.map((r) => r.material_use_revision.id)).size !== value.bindings.length ||
    value.bindings.some(
      (r) => !request.items.some((i) => samePin(i.material_use_revision, r.material_use_revision)),
    )
  )
    throw new Error(
      'Potrdilo ne pokriva točno celotne oddane serije. Delni odgovor ni uspešna vezava.',
    );
  return value;
}
export function verifyAverageV2Progress(
  page: AverageV2Rt.BindingProgressPage,
  plan: AverageV2Rt.SourcePlanSummary,
  candidate: AverageV2Rt.Candidate,
  cursor?: string,
) {
  validateContract('average_v2_rt', 'BindingProgressPage', page);
  if (
    page.workspace_id !== plan.workspace_id ||
    page.project_id !== plan.project_id ||
    !samePin(page.source_plan_revision, plan.source_plan_revision) ||
    !samePin(page.lifecycle_resource_revision, plan.lifecycle_resource_revision) ||
    !page.candidate_revision ||
    !samePin(page.candidate_revision, ref(candidate)) ||
    page.items.length > 200 ||
    (page.next_cursor && (page.next_cursor === cursor || !page.items.length)) ||
    new Set(page.items.map((r) => r.binding_revision.id)).size !== page.items.length ||
    new Set(page.items.map((r) => r.material_use_revision.id)).size !== page.items.length ||
    page.items.some(
      (r) =>
        !samePin(r.candidate_revision, ref(candidate)) ||
        !samePin(r.lifecycle_resource_revision, plan.lifecycle_resource_revision),
    )
  )
    throw new Error(
      'Napredek ne pripada točnemu načrtu, kandidatu in življenjski reviziji ali ponavlja vezavo.',
    );
  return page;
}
