import type { Base, WholeLife } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { energyProjectContext, modelInputHash, modelInterpretationHash } from './energy';
import type { EnergyPurpose } from './energy';
import { ref } from './inventory';

export const demandCarriers = {
  electricity: {
    carrier_id: 'electricity',
    label: 'Elektrika',
    kind: 'electricity',
    permitted_energy_bases: ['electricity_delivered'],
  },
  natural_gas: {
    carrier_id: 'natural_gas',
    label: 'Zemeljski plin',
    kind: 'fuel',
    permitted_energy_bases: ['LHV', 'HHV'],
  },
  biomethane: {
    carrier_id: 'biomethane',
    label: 'Biometan',
    kind: 'fuel',
    permitted_energy_bases: ['LHV', 'HHV'],
  },
} as const;
export type DemandCarrier = keyof typeof demandCarriers;
export type EfficiencyKind = WholeLife.DemandConversion['allocations'][number]['efficiency_kind'];
export const efficiencyLabels: Record<EfficiencyKind, string> = {
  SCOP: 'Sezonski SCOP',
  SEER: 'Sezonski SEER',
  seasonal_system_efficiency: 'Sezonski izkoristek sistema',
  seasonal_boiler_efficiency: 'Sezonski izkoristek kotla',
};
export type DemandFactorInput = {
  dataNature: WholeLife.FactorRevision['data_nature'] | '';
  startDate: string;
  endDate: string;
  temporalUse: '' | 'static_explicit';
  value: string;
  evidenceId: string;
  geography: string;
  technology: string;
  limitations: string;
  processes: string;
};
export type DemandSupplyInput = {
  dataNature: WholeLife.TechnicalSystem['data_nature'] | '';
  name: string;
  share: string;
  carrier: DemandCarrier | '';
  basis: WholeLife.EnergyBasis | '';
  efficiency: string;
  efficiencyKind: EfficiencyKind | '';
  efficiencyEvidenceId: string;
  testMethod: string;
  conditions: string;
  included: '' | 'none' | 'listed';
  includedProcesses: string;
  control: string;
  factor: DemandFactorInput;
};
export type DemandFinalInput = {
  dataNature: WholeLife.DeliveredEnergy['data_nature'] | '';
  name: string;
  service: string;
  quantity: string;
  startDate: string;
  endDate: string;
  system: string;
  control: string;
  carrier: DemandCarrier | '';
  basis: WholeLife.EnergyBasis | '';
  evidenceId: string;
  factor: DemandFactorInput;
};
export type EnergyDemandInput = {
  name: string;
  purpose: EnergyPurpose | '';
  dataNature: WholeLife.EnergyDemand['data_nature'] | '';
  service: string;
  quantity: string;
  evidenceId: string;
  startDate: string;
  endDate: string;
  boundary: 'building_consumption' | 'delivered_to_system' | 'grid_import' | '';
  reportSetId: string;
  methodId: string;
  limitations: string;
  reason: string;
  intervention: WholeLife.ProjectContext['intervention_type'] | '';
  physicalBoundary: string;
  contextRule: string;
  supplies: DemandSupplyInput[];
  finals: DemandFinalInput[];
};
export const emptyDemandFactor = (): DemandFactorInput => ({
  dataNature: '',
  startDate: '',
  endDate: '',
  temporalUse: '',
  processes: '',
  value: '',
  evidenceId: '',
  geography: '',
  technology: '',
  limitations: '',
});
export const emptyDemandSupply = (): DemandSupplyInput => ({
  dataNature: '',
  name: '',
  share: '',
  carrier: '',
  basis: '',
  efficiency: '',
  efficiencyKind: '',
  efficiencyEvidenceId: '',
  testMethod: '',
  conditions: '',
  included: '',
  includedProcesses: '',
  control: '',
  factor: emptyDemandFactor(),
});
export const emptyDemandFinal = (): DemandFinalInput => ({
  dataNature: '',
  name: '',
  service: '',
  quantity: '',
  startDate: '',
  endDate: '',
  system: '',
  control: '',
  carrier: '',
  basis: '',
  evidenceId: '',
  factor: emptyDemandFactor(),
});
export const emptyEnergyDemand = (): EnergyDemandInput => ({
  name: '',
  purpose: '',
  dataNature: '',
  service: '',
  quantity: '',
  evidenceId: '',
  startDate: '',
  endDate: '',
  boundary: '',
  reportSetId: '',
  methodId: '',
  limitations: '',
  reason: '',
  intervention: '',
  physicalBoundary: '',
  contextRule: '',
  supplies: [emptyDemandSupply()],
  finals: [],
});

const required = (value: string, label: string) => {
  if (!value.trim()) throw new Error(`Izrecno navedi: ${label}.`);
  return value;
};
function ratio(value: string) {
  validateContract('whole_life', 'NonnegativeDecimal', value);
  if (value.length > 80)
    throw new Error('Vnos presega omejitev tega vodenega decimalnega predogleda.');
  const [whole, fraction = ''] = value.split('.');
  return { n: BigInt(whole + fraction), d: 10n ** BigInt(fraction.length) };
}
function round28(n: bigint, d: bigint): string {
  if (d <= 0n) throw new Error('Sezonski izkoristek mora biti pozitiven.');
  if (n === 0n) return '0';
  let exponent = n.toString().length - d.toString().length;
  if (exponent >= 0 ? n < d * 10n ** BigInt(exponent) : n * 10n ** BigInt(-exponent) < d)
    exponent--;
  const places = 27 - exponent,
    numerator = places >= 0 ? n * 10n ** BigInt(places) : n;
  const denominator = places >= 0 ? d : d * 10n ** BigInt(-places);
  let value = numerator / denominator;
  const remainder = numerator % denominator;
  if (remainder * 2n > denominator || (remainder * 2n === denominator && value % 2n === 1n))
    value++;
  let text = value.toString();
  if (places <= 0) return text + '0'.repeat(-places);
  text = text.padStart(places + 1, '0');
  return (text.slice(0, -places) + '.' + text.slice(-places)).replace(/\.?0+$/u, '');
}
/** Candidate presentation of the existing native BASE28 operation order.
 * Native conversion independently validates every published derived output. */
export function demandFinalQuantity(useful: string, share: string, efficiency: string): string {
  const q = ratio(useful),
    s = ratio(share),
    e = ratio(efficiency);
  if (s.n > s.d || e.n === 0n)
    throw new Error('Delež mora biti med 0 in 1, sezonski izkoristek pa pozitiven.');
  const normalized = ratio(round28(q.n, q.d)),
    normalizedEfficiency = ratio(round28(e.n, e.d));
  const allocated = ratio(round28(normalized.n * s.n, normalized.d * s.d));
  return round28(allocated.n * normalizedEfficiency.d, allocated.d * normalizedEfficiency.n);
}
function assertShares(supplies: readonly DemandSupplyInput[]) {
  if (!supplies.length || supplies.length > 8)
    throw new Error('Ta vodena pot zahteva od 1 do 8izrecnih sistemskih deležev.');
  let n = 0n,
    d = 1n;
  for (const supply of supplies) {
    const r = ratio(supply.share);
    if (!r.n || r.n > r.d) throw new Error('Vsak izrecni delež mora biti večji od0in največ1.');
    n = n * r.d + r.n * d;
    d *= r.d;
  }
  if (n !== d) throw new Error('Izrecni deleži koristne potrebe se morajo točno sešteti v1.');
}
export function demandInterval(startDate: string, endDate: string): WholeLife.Interval {
  const parse = (date: string) => {
    const value = `${date}T00:00:00Z`;
    if (
      !/^\d{4}-\d{2}-\d{2}$/u.test(date) ||
      !Number.isFinite(Date.parse(value)) ||
      new Date(value).toISOString().slice(0, 10) !== date
    )
      throw new Error('Navedi dejanska začetni in končni datum iz vira.');
    return value;
  };
  const start = parse(startDate),
    end = parse(endDate);
  if (end <= start) throw new Error('Konec intervala mora biti za začetkom.');
  const interval: WholeLife.Interval = {
    start,
    end,
    timezone: 'UTC',
    aggregation: 'explicit_interval',
    time_basis: 'actual_elapsed',
  };
  validateContract('whole_life', 'Interval', interval);
  return interval;
}
export async function buildEnergyDemandDraft(
  input: EnergyDemandInput,
  profile: Base.MethodologyProfileRevision,
  project: Base.Project,
  evidence: readonly Base.Evidence[],
  actor: string,
) {
  if (!['operational_prediction', 'compliance', 'benchmark'].includes(input.purpose))
    throw new Error('Izrecno izberi pravi namen vira.');
  const nature = (value: string) => {
    if (!['declared', 'modeled', 'assumed', 'measured_document'].includes(value))
      throw new Error('Izrecno izberi naravo vsakega izvornega podatka.');
    return value as WholeLife.EnergyDemand['data_nature'];
  };
  nature(input.dataNature);
  if (
    profile.id !== project.methodology_profile_revision_id ||
    profile.workspace_id !== project.workspace_id
  )
    throw new Error('Profil ne pripada točnemu projektu in delovnemu prostoru.');
  if (
    !input.intervention ||
    !input.boundary ||
    !profile.element_scope_rule_ids.includes(input.contextRule)
  )
    throw new Error('Izrecno izberi kontekst, mejo in pravilo iz profila.');
  for (const [value, label] of [
    [input.name, 'ime vira'],
    [input.service, 'storitev koristne potrebe'],
    [input.limitations, 'omejitve vira'],
    [input.reason, 'razlog pregleda'],
    [input.physicalBoundary, 'fizična meja'],
  ])
    required(value, label);
  ratio(input.quantity);
  assertShares(input.supplies);
  if (input.finals.length > 8)
    throw new Error('Ta vodena pot pripravi največ 8 ločeno navedenih končnih tokov.');
  const report = profile.report_sets.find((r) => r.report_set_id === input.reportSetId);
  if (!report?.module_refs.some((m) => m.module_id === 'B6'))
    throw new Error('Izrecno izberi dovoljeni poročevalski obseg B6.');
  const method = profile.allowed_methods.find((m) => m.method_revision_id === input.methodId);
  if (!method || !profile.allowed_indicators.includes('GWP-total'))
    throw new Error('Izberi dejansko metodo GWP-total iz profila.');
  const usedEvidence = new Map<string, Base.Evidence>();
  const source = (id: string) => {
    const e = evidence.find((row) => row.id === id);
    if (!e) throw new Error('Izberi dejansko shranjeno dokazilo za vsak izvorni podatek.');
    usedEvidence.set(e.id, e);
    return e;
  };
  const evidenceRefs = (e: Base.Evidence[]) =>
    [...new Map(e.map((row) => [row.id, row])).values()].map((row) => ({
      definition: 'Evidence' as const,
      revision: ref(row),
    }));
  const rootEvidence = source(input.evidenceId),
    rootRefs = evidenceRefs([rootEvidence]);
  const interval = demandInterval(input.startDate, input.endDate),
    module = {
      registry_revision_id: profile.module_registry.id,
      module_id: 'B6',
    };
  const modelId = crypto.randomUUID(),
    modelReviewId = crypto.randomUUID(),
    demandId = crypto.randomUUID(),
    conversionId = crypto.randomUUID();
  const modelRef = {
    definition: 'OperationalModelRevision' as const,
    id: modelId,
  };
  const common = {
    review_state: 'accepted' as const,
    data_nature: input.dataNature as WholeLife.EnergyDemand['data_nature'],
  };
  const known = (
    value: string,
    e: Base.Evidence,
  ): Extract<WholeLife.DeliveredEnergy['quantity'], { state: 'known' }> => ({
    state: 'known',
    value,
    raw_value: value,
    quantity_kind: 'energy',
    unit_id: 'kWh',
    evidence_refs: evidenceRefs([e]),
  });
  const carrierRows = new Map<string, WholeLife.EnergyCarrier>();
  const carrier = (id: DemandCarrier | '', basis: WholeLife.EnergyBasis | '') => {
    const row = id && demandCarriers[id];
    if (!row || !basis || !(row.permitted_energy_bases as readonly string[]).includes(basis))
      throw new Error('Izrecno izberi združljiva nosilec in energijska osnova.');
    carrierRows.set(id, {
      ...row,
      permitted_energy_bases: [...row.permitted_energy_bases],
    });
    return { id, basis } as { id: DemandCarrier; basis: WholeLife.EnergyBasis };
  };
  const factors: WholeLife.FactorRevision[] = [],
    systems: WholeLife.TechnicalSystem[] = [];
  let delivered: WholeLife.DeliveredEnergy[] = [];
  const coverage = (
    service: string,
    span: WholeLife.Interval,
    boundary: WholeLife.Coverage['energy_boundary'],
    systemIds: string[],
  ): WholeLife.Coverage => ({
    coverage_id: crypto.randomUUID(),
    service_id: service,
    zone_ids: [],
    system_ids: systemIds,
    interval: span,
    energy_boundary: boundary,
    included_process_ids: [service],
    role: 'total',
    parent_coverage_id: null,
    selected_for_calculation: true,
  });
  const factor = (
    data: DemandFactorInput,
    id: DemandCarrier,
    basis: WholeLife.EnergyBasis,
    _service: string,
    _span: WholeLife.Interval,
  ) => {
    ratio(data.value);
    if (data.temporalUse !== 'static_explicit')
      throw new Error('Časovno uporabo faktorja je treba izrecno potrditi iz njegovega vira.');
    const factorNature = nature(data.dataNature),
      span = demandInterval(data.startDate, data.endDate);
    const e = source(data.evidenceId),
      refs = evidenceRefs([e]);
    for (const [value, label] of [
      [data.geography, 'geografija faktorja'],
      [data.technology, 'tehnologija faktorja'],
      [data.limitations, 'omejitve faktorja'],
      [data.processes, 'izrecna meja procesov faktorja'],
    ])
      required(value, label);
    const record: WholeLife.FactorRevision = {
      ...common,
      id: crypto.randomUUID(),
      evidence_refs: refs,
      data_nature: factorNature,
      factor_kind: 'energy',
      value: {
        state: 'known',
        value: data.value,
        raw_value: data.value,
        quantity_kind: 'climate_impact',
        unit_id: 'kgCO2e',
        evidence_refs: refs,
      },
      reference_quantity: {
        state: 'known',
        value: '1',
        raw_value: '1',
        quantity_kind: 'factor_activity',
        unit_id: 'kWh',
        evidence_refs: refs,
      },
      method,
      indicator_id: 'GWP-total',
      geography: data.geography,
      technology: data.technology,
      data_period: span,
      process_boundary: data.processes
        .split(',')
        .map((v) => v.trim())
        .filter(Boolean),
      energy_basis: basis,
      temporal_policy: 'static_explicit',
      source_license: 'unknown',
      quality: {
        geographic_fit: 'unknown',
        time_fit: 'unknown',
        technology_fit: 'unknown',
        uncertainty: data.limitations,
      },
      covered_modules: [module],
      applicable_carrier_ids: [id],
    };
    factors.push(record);
    return record;
  };
  const system = (
    name: string,
    service: string,
    control: string,
    conditions: WholeLife.ReferenceConditions,
    id: DemandCarrier,
    e: Base.Evidence,
    shareBasis: 'useful_demand' | 'delivered_energy',
    dataNature: string,
  ) => {
    required(name, 'opis izrecnega enostoritvenega sistema');
    required(control, 'krmiljenje oziroma opis sistema iz vira');
    const record: WholeLife.TechnicalSystem = {
      ...common,
      id: crypto.randomUUID(),
      evidence_refs: evidenceRefs([rootEvidence, e]),
      data_nature: nature(dataNature),
      service_types: [service],
      served_zone_refs: [],
      served_scope_ids: [project.project_id],
      component_refs: [],
      carrier_ids: [id],
      service_allocation:
        shareBasis === 'delivered_energy'
          ? []
          : [
              {
                service_id: service,
                zone_id: null,
                share: '1',
                share_basis: shareBasis,
                rule_id: 'service_share_divided_by_seasonal_efficiency_v1',
              },
            ],
      connections: [],
      design_conditions: conditions,
      control_strategy: `${name}: ${control}`,
      backup_system_refs: [],
    };
    systems.push(record);
    return record;
  };
  const demandCoverage = coverage(input.service, interval, 'service_output', []);
  const conversionAllocations: Array<WholeLife.DemandConversion['allocations'][number]> = [];
  const conversion: WholeLife.DemandConversion = {
    ...common,
    data_nature: 'modeled',
    id: conversionId,
    evidence_refs: rootRefs,
    demand_ref: { definition: 'EnergyDemand', id: demandId },
    rule_id: 'service_share_divided_by_seasonal_efficiency_v1',
    allocations: conversionAllocations,
  };
  const supplyResults: Array<{
    name: string;
    share: string;
    efficiency: string;
    quantity: string;
    systemId: string;
  }> = [];
  for (const data of input.supplies) {
    if (!data.efficiencyKind || !efficiencyLabels[data.efficiencyKind])
      throw new Error(
        'Izrecno izberi sezonski pomen učinkovitosti; točkovni COP ni samodejno SCOP.',
      );
    if (data.included !== 'none' && data.included !== 'listed')
      throw new Error('Izrecno opredeli procese, že vključene v sezonski faktor.');
    required(data.testMethod, 'metoda sezonskega faktorja');
    required(data.conditions, 'referenčni pogoji sezonskega faktorja');
    const included =
      data.included === 'listed'
        ? required(data.includedProcesses, 'vključeni procesi')
            .split(/[\n,]/u)
            .map((s) => s.trim())
            .filter(Boolean)
        : [];
    const c = carrier(data.carrier, data.basis),
      e = source(data.efficiencyEvidenceId),
      f = factor(data.factor, c.id, c.basis, input.service, interval);
    const conditions = {
      test_method: data.testMethod,
      description: data.conditions,
    };
    const sys = system(
      data.name,
      input.service,
      data.control,
      conditions,
      c.id,
      e,
      'useful_demand',
      data.dataNature,
    );
    const value = demandFinalQuantity(input.quantity, data.share, data.efficiency),
      outputId = crypto.randomUUID();
    conversionAllocations.push({
      system_ref: { definition: 'TechnicalSystem', id: sys.id },
      service_id: input.service,
      carrier_id: c.id,
      share_of_useful_demand: data.share,
      efficiency: {
        state: 'known',
        value: data.efficiency,
        raw_value: data.efficiency,
        quantity_kind: 'dimensionless',
        unit_id: '1',
        evidence_refs: evidenceRefs([e]),
      },
      efficiency_kind: data.efficiencyKind,
      reference_conditions: conditions,
      included_loss_processes: included,
      additional_energy_refs: [],
      output_ref: { definition: 'DeliveredEnergy', id: outputId },
      energy_basis: c.basis,
    });
    delivered.push({
      ...common,
      data_nature: 'modeled',
      id: outputId,
      evidence_refs: evidenceRefs([rootEvidence, e]),
      coverage: coverage(input.service, interval, input.boundary, [sys.id]),
      model_ref: modelRef,
      model_input_hash: '',
      carrier_id: c.id,
      quantity: known(value, rootEvidence),
      quantity_scope: 'absolute_interval_energy',
      factor_ref: { definition: 'FactorRevision', id: f.id },
      source_kind: 'derived_from_demand',
      conversion_ref: { definition: 'DemandConversion', id: conversionId },
      source_intensity_ref: null,
      dependency_refs: [],
      uncounted_auxiliaries: [input.limitations],
      energy_basis: c.basis,
    });
    supplyResults.push({
      name: data.name,
      share: data.share,
      efficiency: data.efficiency,
      quantity: value,
      systemId: sys.id,
    });
  }
  for (const data of input.finals) {
    const c = carrier(data.carrier, data.basis),
      e = source(data.evidenceId),
      span = demandInterval(data.startDate, data.endDate);
    ratio(data.quantity);
    required(data.service, 'storitev ločene končne porabe');
    required(data.name, 'ime ločenega končnega vira');
    const f = factor(data.factor, c.id, c.basis, data.service, span);
    let sys: WholeLife.TechnicalSystem | undefined;
    if (data.system === 'own')
      sys = system(
        data.name,
        data.service,
        data.control,
        {
          test_method: 'source_declared_final_energy',
          description: required(data.control, 'opis ločenega končnega sistema iz vira'),
        },
        c.id,
        e,
        'delivered_energy',
        data.dataNature,
      );
    else {
      const index = /^supply:[0-7]$/u.test(data.system) ? Number(data.system.split(':')[1]) : -1;
      sys = systems[index];
      if (!sys || !sys.carrier_ids.includes(c.id))
        throw new Error(
          'Ločena poraba mora izrecno izbrati svoj ali točen združljivi oskrbni sistem.',
        );
      // Selecting this exact system for another service is an explicit source
      // assertion. It does not share the useful-demand conversion or divide
      // an already-final quantity by its seasonal efficiency.
      if (!sys.service_types.includes(data.service)) {
        sys = {
          ...sys,
          service_types: [...sys.service_types, data.service],
          evidence_refs: [
            ...new Map(
              [...sys.evidence_refs, ...evidenceRefs([e])].map((v) => [
                v.revision.id + v.revision.content_hash,
                v,
              ]),
            ).values(),
          ],
        };
        systems[index] = sys;
      }
    }
    delivered.push({
      ...common,
      id: crypto.randomUUID(),
      evidence_refs: evidenceRefs([e]),
      coverage: coverage(data.service, span, input.boundary, [sys.id]),
      model_ref: modelRef,
      model_input_hash: '',
      carrier_id: c.id,
      quantity: known(data.quantity, e),
      quantity_scope: 'absolute_interval_energy',
      factor_ref: { definition: 'FactorRevision', id: f.id },
      source_kind: 'imported_delivered',
      data_nature: nature(data.dataNature),
      conversion_ref: null,
      source_intensity_ref: null,
      dependency_refs: [],
      uncounted_auxiliaries: [input.limitations],
      energy_basis: c.basis,
    });
  }
  const sourceRef = {
    definition: 'SourceArtifact' as const,
    revision: {
      id: rootEvidence.source_document_id,
      content_hash: rootEvidence.source_content_hash,
    },
  };
  let model: WholeLife.OperationalModelRevision = {
    ...common,
    id: modelId,
    evidence_refs: rootRefs,
    model_name: input.name,
    model_kind: 'imported_result',
    purpose: input.purpose as EnergyPurpose,
    source_artifact_ref: sourceRef,
    method_edition: method.edition,
    tool: null,
    building_description_ref: null,
    external_input_manifest: {
      artifact_ref: sourceRef,
      locator: rootEvidence.supported_claim,
      content_hash: rootEvidence.source_content_hash,
    },
    use_assumption_refs: evidenceRefs([...usedEvidence.values()]),
    dependency_refs: [
      ...systems.map((s) => ({
        namespace: 'extension' as const,
        target: { definition: 'TechnicalSystem' as const, id: s.id },
      })),
      ...factors.map((f) => ({
        namespace: 'extension' as const,
        target: { definition: 'FactorRevision' as const, id: f.id },
      })),
    ],
    model_input_hash: '',
    coverage_manifest: [demandCoverage, ...delivered.map((d) => d.coverage)],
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
  model = { ...model, model_input_hash: await modelInputHash(model) };
  delivered = delivered.map((record) => ({ ...record, model_input_hash: model.model_input_hash }));
  const demand: WholeLife.EnergyDemand = {
    ...common,
    id: demandId,
    evidence_refs: rootRefs,
    coverage: demandCoverage,
    model_ref: modelRef,
    model_input_hash: model.model_input_hash,
    quantity: known(input.quantity, rootEvidence),
    quantity_scope: 'absolute_interval_energy',
    conversion_allocation_ref: {
      definition: 'DemandConversion',
      id: conversionId,
    },
    dependency_refs: [],
    uncounted_auxiliaries: [input.limitations],
  };
  const modelReview: WholeLife.InputReviewDecision = {
    id: modelReviewId,
    reviewed_subject: { definition: 'OperationalModelRevision', id: model.id },
    interpreted_value_hash: await modelInterpretationHash(model),
    dependency_hashes: [
      ...new Set(
        [...usedEvidence.values()].map((e) => e.content_hash).concat(model.model_input_hash),
      ),
    ].sort(),
    decision: 'accepted',
    actor,
    reason: input.reason,
    evidence_refs: evidenceRefs([...usedEvidence.values()]),
    review_state: 'accepted',
    data_nature: 'declared',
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
      {
        unit_id: '1',
        quantity_kind: 'dimensionless',
        scale_to_canonical: '1',
        canonical_unit_id: '1',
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
      carriers: [...carrierRows.values()],
    },
  };
  const allocations: WholeLife.EnergySourceAllocation[] = [];
  const allocationReviews: WholeLife.InputReviewDecision[] = [];
  const context = energyProjectContext(project, rootEvidence, {
    intervention: input.intervention,
    boundary: input.physicalBoundary,
    rule: input.contextRule,
  });
  for (const [definition, records] of Object.entries({
    ProjectContext: [context],
    FactorRevision: factors,
    TechnicalSystem: systems,
    OperationalModelRevision: [model],
    InputReviewDecision: [modelReview, ...allocationReviews],
    EnergyDemand: [demand],
    DemandConversion: [conversion],
    DeliveredEnergy: delivered,
    EnergySourceAllocation: allocations,
    PolicyWriteRequest: [policy],
  }))
    for (const record of records) validateContract('whole_life', definition, record);
  return {
    context,
    factors,
    systems,
    model,
    modelReview,
    demand,
    conversion,
    delivered,
    policy,
    allocations,
    allocationReviews,
    supplyResults,
    evidence: [...usedEvidence.values()],
  };
}
export type EnergyDemandDraft = Awaited<ReturnType<typeof buildEnergyDemandDraft>>;
