import type { Base, WholeLife, PolicyRt } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { ApiError } from '../api/errors';
import type { ApiClient } from '../api/client';
import { canonicalWholeLife, sha256, wholeLifeRecordHash } from './canonical';
import { ref } from './inventory';

export type EnergyPurpose = WholeLife.OperationalModelRevision['purpose'];
export const energyPurposeLabels: Readonly<Record<EnergyPurpose, string>> = {
  operational_prediction: 'Projektna napoved uporabe',
  compliance: 'Regulativni izkaz',
  benchmark: 'Primerjalna referenca',
};

export type EnergyInput = Readonly<{
  name: string;
  purpose: EnergyPurpose | '';
  year: number;
  splitDate: string;
  total: string;
  first: string;
  second: string;
  factor: string;
  service: string;
  boundary: 'building_consumption' | 'delivered_to_system' | 'grid_import';
  dataNature: WholeLife.DeliveredEnergy['data_nature'];
  geography: string;
  technology: string;
  limitations: string;
  reportSetId: string;
  reason: string;
}>;
export function energyProjectContext(
  project: Base.Project,
  evidence: Base.Evidence,
  input: {
    intervention: WholeLife.ProjectContext['intervention_type'];
    boundary: string;
    rule: string;
  },
): WholeLife.ProjectContext {
  const context: WholeLife.ProjectContext = {
    id: crypto.randomUUID(),
    evidence_refs: [{ definition: 'Evidence', revision: ref(evidence) }],
    review_state: 'accepted',
    data_nature: 'declared',
    intervention_type: input.intervention,
    site_location: { ...project.location, precision: 'country' },
    construction_period: null,
    commissioning_year: null,
    areas: [],
    functional_equivalent: {
      use: project.functional_equivalent,
      capacity: {
        state: 'not_declared',
        quantity_kind: 'count',
        reason: 'Zmogljivost ni navedena v tem energetskem vnosu.',
      },
      performance_requirements: [],
    },
    retained_items: [],
    existing_asset_policy_id: null,
    physical_boundary: input.boundary,
    category_statuses: [],
    cutoff_rule_id: input.rule,
  };
  validateContract('whole_life', 'ProjectContext', context);
  return context;
}
const digest = (value: unknown) => sha256(canonicalWholeLife(value));
export const modelInputHash = (
  model: Pick<
    WholeLife.OperationalModelRevision,
    'dependency_refs' | 'external_input_manifest' | 'use_assumption_refs'
  >,
) =>
  digest({
    dependencies: model.dependency_refs,
    external_input_manifest: model.external_input_manifest,
    use_assumption_refs: model.use_assumption_refs,
  });
export const modelInterpretationHash = (model: WholeLife.OperationalModelRevision) =>
  digest(Object.fromEntries(Object.entries(model).filter(([key]) => key !== 'review_ref')));
export const allocationInterpretationHash = (allocation: WholeLife.EnergySourceAllocation) =>
  digest(
    Object.fromEntries(
      Object.entries(allocation).filter(([key]) => key !== 'review_ref' && key !== 'content_hash'),
    ),
  );

/** Decimal conservation uses integer coefficients. No binary floating point. */
export function assertEnergyPartition(total: string, first: string, second: string): void {
  for (const value of [total, first, second])
    validateContract('whole_life', 'NonnegativeDecimal', value);
  const scale = Math.max(...[total, first, second].map((v) => v.split('.')[1]?.length ?? 0));
  const coefficient = (value: string) => {
    const [whole, fraction = ''] = value.split('.');
    return BigInt(whole + fraction.padEnd(scale, '0'));
  };
  if (coefficient(first) + coefficient(second) !== coefficient(total))
    throw new Error('Vsota obeh izrecnih delov se mora točno ujemati z dobavljeno energijo.');
}

export async function buildEnergyDraft(
  input: EnergyInput,
  profile: Base.MethodologyProfileRevision,
  evidence: Base.Evidence,
  actor: string,
) {
  const purpose = input.purpose;
  if (purpose !== 'operational_prediction' && purpose !== 'compliance' && purpose !== 'benchmark')
    throw new Error('Izrecno izberi pravi namen izvornega energetskega rezultata.');
  assertEnergyPartition(input.total, input.first, input.second);
  validateContract('whole_life', 'NonnegativeDecimal', input.factor);
  if (!Number.isSafeInteger(input.year) || input.year < 1900 || input.year > 9998)
    throw new Error('Vnesi veljavno koledarsko leto.');
  const start = `${input.year}-01-01T00:00:00Z`,
    end = `${input.year + 1}-01-01T00:00:00Z`,
    split = `${input.splitDate}T00:00:00Z`;
  if (
    !/^\d{4}-\d{2}-\d{2}$/u.test(input.splitDate) ||
    !Number.isFinite(Date.parse(split)) ||
    new Date(split).toISOString().slice(0, 10) !== input.splitDate ||
    split <= start ||
    split >= end
  )
    throw new Error('Meja razdelitve mora biti veljaven datum znotraj izbranega leta.');
  const report = profile.report_sets.find((r) => r.report_set_id === input.reportSetId);
  if (
    !report ||
    !report.module_refs.some((m) => m.module_id === 'B6') ||
    !profile.module_registry.modules.some((m) => m.module_id === 'B6')
  )
    throw new Error('Izbrani profil in poročevalski obseg morata izrecno podpirati B6.');
  const method = profile.allowed_methods[0],
    indicator = profile.allowed_indicators.find((i) => i === 'GWP-total');
  if (!method || !indicator) throw new Error('Profil nima podprte metode GWP-total.');
  const evidence_refs = [{ definition: 'Evidence' as const, revision: ref(evidence) }],
    source = {
      definition: 'SourceArtifact' as const,
      revision: { id: evidence.source_document_id, content_hash: evidence.source_content_hash },
    };
  const interval: WholeLife.Interval = {
    start,
    end,
    timezone: 'UTC',
    aggregation: 'annual_calendar',
    time_basis: 'calendar_year',
    calendar_year: input.year,
  };
  const common = {
    evidence_refs,
    review_state: 'accepted' as const,
    data_nature: input.dataNature,
  };
  const module = { registry_revision_id: profile.module_registry.id, module_id: 'B6' };
  const coverage: WholeLife.Coverage = {
    coverage_id: crypto.randomUUID(),
    service_id: input.service,
    zone_ids: [],
    system_ids: [],
    interval,
    energy_boundary: input.boundary,
    included_process_ids: [input.service],
    role: 'total',
    parent_coverage_id: null,
    selected_for_calculation: true,
  };
  const factor: WholeLife.FactorRevision = {
    ...common,
    id: crypto.randomUUID(),
    factor_kind: 'energy',
    value: {
      state: 'known',
      value: input.factor,
      raw_value: input.factor,
      quantity_kind: 'climate_impact',
      unit_id: 'kgCO2e',
      evidence_refs,
    },
    reference_quantity: {
      state: 'known',
      value: '1',
      raw_value: '1',
      quantity_kind: 'factor_activity',
      unit_id: 'kWh',
      evidence_refs,
    },
    method,
    indicator_id: indicator,
    geography: input.geography,
    technology: input.technology,
    data_period: interval,
    process_boundary: [input.service],
    energy_basis: 'electricity_delivered',
    temporal_policy: 'static_explicit',
    source_license: 'unknown',
    quality: {
      geographic_fit: 'unknown',
      time_fit: 'unknown',
      technology_fit: 'unknown',
      uncertainty: input.limitations,
    },
    covered_modules: [module],
    applicable_carrier_ids: ['electricity'],
  };
  const modelReviewId = crypto.randomUUID();
  const model: WholeLife.OperationalModelRevision = {
    ...common,
    id: crypto.randomUUID(),
    model_name: input.name,
    model_kind: 'imported_result',
    purpose,
    source_artifact_ref: source,
    method_edition: method.edition,
    tool: null,
    building_description_ref: null,
    external_input_manifest: {
      artifact_ref: source,
      locator: evidence.supported_claim,
      content_hash: evidence.source_content_hash,
    },
    use_assumption_refs: evidence_refs,
    dependency_refs: [],
    model_input_hash: '',
    coverage_manifest: [coverage],
    time_aggregation: {
      policy: 'annual_constant_factor',
      missing_factor_policy: 'reject',
      timezone: 'UTC',
    },
    diagnostics: {
      state: 'accepted',
      warnings: [input.limitations],
      uncovered_services: [],
      unmet_loads: null,
      unmet_hours: null,
    },
    review_ref: { definition: 'InputReviewDecision', id: modelReviewId },
  };
  const sealedModel = { ...model, model_input_hash: await modelInputHash(model) };
  const modelReview: WholeLife.InputReviewDecision = {
    id: modelReviewId,
    reviewed_subject: { definition: 'OperationalModelRevision', id: model.id },
    interpreted_value_hash: await modelInterpretationHash(sealedModel),
    dependency_hashes: [evidence.content_hash, sealedModel.model_input_hash].sort(),
    decision: 'accepted',
    actor,
    reason: input.reason,
    evidence_refs,
    review_state: 'accepted',
    data_nature: 'declared',
  };
  const quantity = (
    value: string,
  ): Extract<WholeLife.DeliveredEnergy['quantity'], { state: 'known' }> => ({
    state: 'known',
    value,
    raw_value: value,
    quantity_kind: 'energy',
    unit_id: 'kWh',
    evidence_refs,
  });
  const delivered: WholeLife.DeliveredEnergy = {
    ...common,
    id: crypto.randomUUID(),
    coverage,
    model_ref: { definition: 'OperationalModelRevision', id: model.id },
    model_input_hash: sealedModel.model_input_hash,
    carrier_id: 'electricity',
    quantity: quantity(input.total),
    quantity_scope: 'absolute_interval_energy',
    factor_ref: { definition: 'FactorRevision', id: factor.id },
    source_kind: 'imported_delivered',
    conversion_ref: null,
    source_intensity_ref: null,
    dependency_refs: [],
    uncounted_auxiliaries: [],
    energy_basis: 'electricity_delivered',
  };
  const policy: WholeLife.PolicyWriteRequest = {
    version: '0.3.0',
    base_methodology_profile_ref: ref(profile),
    method,
    unit_registry_revision_id: crypto.randomUUID(),
    units: [
      {
        unit_id: 'kWh',
        quantity_kind: 'energy',
        scale_to_canonical: '1',
        canonical_unit_id: 'kWh',
        offset_to_canonical: '0',
      },
      {
        unit_id: 'kgCO2e',
        quantity_kind: 'climate_impact',
        scale_to_canonical: '1',
        canonical_unit_id: 'kgCO2e',
        offset_to_canonical: '0',
      },
    ],
    rules: {
      demand_conversion: 'service_share_divided_by_seasonal_efficiency_v1',
      intensity_conversion: 'intensity_times_area_times_year_fraction_v1',
      refrigerant_balance: 'stock_movements_v1',
      treatment_balance: 'parent_output_partition_v1',
      energy_balance: 'bus_and_storage_v1',
      event_replacement: 'discrete_initial_remaining_then_successor_rsl_v1',
      annual_factor_join: 'exact_interval_or_explicit_static_v1',
      export_credit: 'forbidden',
    },
    decimal_context: {
      precision: 28,
      rounding: 'ROUND_HALF_EVEN',
      emax: 999999,
      emin: -999999,
      clamp: 0,
    },
    normative_compliance_claim: false,
    energy_carrier_registry: {
      id: crypto.randomUUID(),
      version: '1',
      carriers: [
        {
          carrier_id: 'electricity',
          label: 'Dobavljena elektrika',
          kind: 'electricity',
          permitted_energy_bases: ['electricity_delivered'],
        },
      ],
    },
  };
  const allocationReviewId = crypto.randomUUID();
  const allocation: WholeLife.EnergySourceAllocation = {
    id: crypto.randomUUID(),
    immutable: true,
    source_ref: { definition: 'DeliveredEnergy', id: delivered.id },
    report_set_id: input.reportSetId,
    allocation_method: 'explicit_quantity_partition_v1',
    review_state: 'accepted',
    evidence_refs,
    reason: input.reason,
    branches: [
      [start, split, input.first],
      [split, end, input.second],
    ].map(([a, b, value]) => ({
      id: crypto.randomUUID(),
      coverage_key: crypto.randomUUID(),
      interval: { ...interval, start: a, end: b },
      reporting_module: module,
      quantity: quantity(value),
    })),
    content_hash: '',
    review_ref: { definition: 'InputReviewDecision', id: allocationReviewId },
  };
  const sealedAllocation = { ...allocation, content_hash: await wholeLifeRecordHash(allocation) };
  const allocationReview: WholeLife.InputReviewDecision = {
    ...modelReview,
    id: allocationReviewId,
    reviewed_subject: { definition: 'EnergySourceAllocation', id: allocation.id },
    interpreted_value_hash: await allocationInterpretationHash(allocation),
    dependency_hashes: [
      evidence.content_hash,
      await digest(delivered),
      await digest({ units: policy.units }),
    ].sort(),
  };
  for (const [definition, record] of Object.entries({
    FactorRevision: factor,
    OperationalModelRevision: sealedModel,
    DeliveredEnergy: delivered,
    EnergySourceAllocation: sealedAllocation,
    PolicyWriteRequest: policy,
  }))
    validateContract('whole_life', definition, record);
  for (const review of [modelReview, allocationReview])
    validateContract('whole_life', 'InputReviewDecision', review);
  return {
    factor,
    model: sealedModel,
    modelReview,
    delivered,
    policy,
    allocation: sealedAllocation,
    allocationReview,
  };
}
export type EnergyDraft = Awaited<ReturnType<typeof buildEnergyDraft>>;
export function energyOnlyPlan(
  policy: WholeLife.ExtensionPolicy,
  allocations: readonly WholeLife.EnergySourceAllocation[],
  reportSet: Base.ReportSet,
): WholeLife.CalculationPlan {
  if (!policy.units.some((u) => u.unit_id === 'kWh' && u.quantity_kind === 'energy'))
    throw new Error('Politika nima enote dobavljene energije kWh.');
  if (!allocations.length || allocations.some((a) => a.report_set_id !== reportSet.report_set_id))
    throw new Error('Politika nima razdelitve za izbrani poročevalski obseg.');
  return {
    active_routes: ['ENERGY_DELIVERED'],
    base_line_keys: [],
    process_owners: allocations.flatMap((a) =>
      a.branches.map((b) => ({
        coverage_key: b.coverage_key,
        owner: { namespace: 'extension' as const, target: a.source_ref },
      })),
    ),
    required_coverage: allocations.flatMap((a) =>
      a.branches.map((b) => ({
        coverage_key: b.coverage_key,
        scope_id: b.id,
        reporting_module: b.reporting_module,
        report_set_id: a.report_set_id,
      })),
    ),
    report_sets: [
      {
        report_set_id: reportSet.report_set_id,
        label: `${reportSet.label} · samo izrecno izbrani B6`,
        whole_life_scope_allowed: false,
        normalization_area_ref: null,
        profile_report_set_id: reportSet.report_set_id,
        normalization_time_basis: null,
      },
    ],
    allow_partial: true,
    allow_conditional: false,
    energy_source_allocations: allocations,
  };
}
export type PolicyKind = PolicyRt.PolicyBindingPage['kind'];
export async function verifyPolicyPage<K extends PolicyKind>(
  page: PolicyRt.PolicyBindingPage,
  kind: K,
  policy: Base.RevisionRef,
  workspaceId: string,
  projectId: string,
  cursor?: string,
): Promise<Extract<PolicyRt.PolicyBindingPage, { kind: K }>> {
  if (
    page.kind !== kind ||
    page.policy_revision.id !== policy.id ||
    page.policy_revision.content_hash !== policy.content_hash ||
    page.workspace_id !== workspaceId ||
    page.project_id !== projectId ||
    (cursor && page.next_cursor === cursor)
  )
    throw new ApiError(
      502,
      'POLICY_BINDING_PIN_MISMATCH',
      'Vrnjene vezave ne pripadajo izbranemu pravilniku ali strani.',
    );
  for (const item of page.items)
    if (
      item.record.id !== item.revision.id ||
      (await wholeLifeRecordHash(item.record)) !== item.revision.content_hash ||
      ('content_hash' in item.record && item.record.content_hash !== item.revision.content_hash)
    )
      throw new ApiError(
        502,
        'POLICY_BINDING_RECORD_MISMATCH',
        'Pripeta vezava nima pravilnega SHA-256.',
      );
  return page as Extract<PolicyRt.PolicyBindingPage, { kind: K }>;
}
/** Complete small policy authoring closure; large closures retain paged inspection. */
export async function readPolicyBindings<K extends PolicyKind>(
  api: ApiClient,
  kind: K,
  policy: Base.RevisionRef,
  workspaceId: string,
  projectId: string,
  signal?: AbortSignal,
) {
  const items: Array<PolicyRt.PolicyBindingPage['items'][number]> = [];
  let cursor: string | undefined,
    token: string | undefined,
    total: number | undefined,
    bytes = 0;
  const seen = new Set<string>();
  do {
    const page = await verifyPolicyPage(
      (
        await api.call('getWholeLifePolicyBindingPage', {
          path: { id: policy.id, kind },
          query: { limit: 200, ...(cursor ? { cursor } : {}) },
          signal,
        })
      ).data,
      kind,
      policy,
      workspaceId,
      projectId,
      cursor,
    );
    if (
      (token && token !== page.list_snapshot_token) ||
      (total !== undefined && total !== page.total_items)
    )
      throw new ApiError(
        409,
        'POLICY_BINDING_LIST_CHANGED',
        'Vezave pravilnika so se med branjem spremenile.',
      );
    token = page.list_snapshot_token;
    total = page.total_items;
    bytes += new TextEncoder().encode(JSON.stringify(page.items)).length;
    if (bytes > 16 * 1024 * 1024 || items.length + page.items.length > 10000)
      throw new Error(
        'Celotne vezave presegajo omejitev priprave plana. Uporabi manjši izrecno opredeljen pravilnik.',
      );
    items.push(...page.items);
    cursor = page.next_cursor ?? undefined;
    if (cursor && seen.has(cursor)) throw new Error('Strežnik je ponovil stran vezav pravilnika.');
    if (cursor) seen.add(cursor);
  } while (cursor);
  if (items.length !== total) throw new Error('Manjkajo pripete vezave pravilnika.');
  return items as Array<Extract<PolicyRt.PolicyBindingPage, { kind: K }>['items'][number]>;
}
