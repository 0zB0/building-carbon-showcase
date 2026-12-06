import type { Base, WholeLife } from '@building-carbon/contracts';

/** Candidate display only. Native freeze/calculation verifies the full selected
 * source, model review, conversion arithmetic and overlapping physical scope. */
export function demandPlanOptions(resources: readonly WholeLife.ExtensionResourceRevision[]) {
  const models = resources.flatMap((r) =>
    r.resource_type === 'operational_models' ? r.payload.models : [],
  );
  const inputs = resources.flatMap((r) =>
    r.resource_type === 'operational_inputs' ? [r.payload] : [],
  );
  const demands = inputs.flatMap((p) => p.demands);
  return inputs
    .flatMap((p) => p.delivered)
    .filter((output) => {
      if (!('id' in output.model_ref)) return false;
      const modelId = output.model_ref.id;
      const found = models.filter((m) => m.id === modelId);
      if (found.length !== 1) return false;
      const model = found[0];
      return (
        model.review_state === 'accepted' &&
        output.review_state === 'accepted' &&
        output.quantity.state === 'known' &&
        output.quantity.unit_id === 'kWh' &&
        output.coverage.selected_for_calculation &&
        output.model_input_hash === model.model_input_hash &&
        demands.some(
          (d) =>
            'id' in d.model_ref &&
            d.model_ref.id === model.id &&
            d.model_input_hash === model.model_input_hash &&
            d.review_state === 'accepted',
        )
      );
    });
}
export function addDemandEnergyPlanOwners(
  profile: Base.MethodologyProfileRevision,
  resources: readonly WholeLife.ExtensionResourceRevision[],
  selectedIds: readonly string[],
  plan: WholeLife.CalculationPlan,
): WholeLife.CalculationPlan {
  if (!selectedIds.length) return plan;
  if (new Set(selectedIds).size !== selectedIds.length)
    throw new Error('Končni energijski tok je izbran večkrat.');
  const options = demandPlanOptions(resources);
  const factors = resources.flatMap((r) =>
    r.resource_type === 'project_context' ? r.payload.factors : [],
  );
  const owners = [...plan.process_owners],
    cells = [...plan.required_coverage];
  let derived = false;
  for (const id of selectedIds) {
    const matches = options.filter((e) => e.id === id);
    if (matches.length !== 1) throw new Error('Končni energijski tok manjka v točni pripeti veji.');
    const output = matches[0],
      factorId = 'id' in output.factor_ref ? output.factor_ref.id : null;
    const fs = factors.filter((f) => f.id === factorId),
      factor = fs[0];
    if (
      fs.length !== 1 ||
      factor.review_state !== 'accepted' ||
      factor.factor_kind !== 'energy' ||
      factor.energy_basis !== output.energy_basis ||
      typeof output.carrier_id !== 'string' ||
      !factor.applicable_carrier_ids?.includes(output.carrier_id)
    )
      throw new Error('Končni energijski tok nima pregledanega faktorja istega nosilca in osnove.');
    const modules = factor.covered_modules.filter(
      (m) => m.module_id === 'B6' && m.registry_revision_id === profile.module_registry.id,
    );
    if (
      modules.length !== 1 ||
      factor.covered_modules.length !== 1 ||
      output.coverage.energy_boundary === 'service_output'
    )
      throw new Error('Faktor potrebuje izrecno končno energijsko mejo B6.');
    if (plan.energy_source_allocations?.some((a) => a.source_ref.id === id))
      throw new Error('Razdeljeni vir ne more dobiti še nerazdeljenega računskega lastnika.');
    const module = modules[0],
      reports = plan.report_sets.filter((r) =>
        profile.report_sets.some(
          (s) =>
            s.report_set_id === r.profile_report_set_id &&
            s.module_refs.some(
              (m) =>
                m.module_id === module.module_id &&
                m.registry_revision_id === module.registry_revision_id,
            ),
        ),
      );
    if (!reports.length) throw new Error('Poročevalski obseg ne vsebuje izbranega B6.');
    const key = `delivered-energy:${id}`;
    if (
      owners.some(
        (o) =>
          o.coverage_key === key ||
          (o.owner.namespace === 'extension' &&
            o.owner.target.definition === 'DeliveredEnergy' &&
            o.owner.target.id === id),
      )
    )
      throw new Error('Končni energijski tok že ima računskega lastnika.');
    owners.push({
      coverage_key: key,
      owner: { namespace: 'extension', target: { definition: 'DeliveredEnergy', id } },
    });
    for (const report of reports)
      cells.push({
        coverage_key: key,
        scope_id: output.coverage.coverage_id,
        reporting_module: module,
        report_set_id: report.report_set_id,
      });
    derived ||= output.source_kind === 'derived_from_demand';
  }
  return {
    ...plan,
    active_routes: [
      ...plan.active_routes.filter((r) => r !== 'ENERGY_DELIVERED' && r !== 'ENERGY_DEMAND'),
      ...(derived ? ['ENERGY_DEMAND' as const] : []),
      'ENERGY_DELIVERED',
    ],
    process_owners: owners,
    required_coverage: cells,
  };
}

export function demandEnergyOnlyPlan(
  policy: WholeLife.ExtensionPolicy,
  profile: Base.MethodologyProfileRevision,
  resources: readonly WholeLife.ExtensionResourceRevision[],
  selectedIds: readonly string[],
  reportSetId: string,
): WholeLife.CalculationPlan {
  if (
    !selectedIds.length ||
    policy.base_methodology_profile_ref.id !== profile.id ||
    policy.base_methodology_profile_ref.content_hash !== profile.content_hash ||
    !policy.units.some((u) => u.unit_id === 'kWh' && u.quantity_kind === 'energy')
  )
    throw new Error('Izberi končne tokove in pravilnik istega profila z enoto kWh.');
  const report = profile.report_sets.find(
    (r) => r.report_set_id === reportSetId && r.module_refs.some((m) => m.module_id === 'B6'),
  );
  if (!report) throw new Error('Izrecno izberi dovoljen poročevalski obseg B6.');
  return addDemandEnergyPlanOwners(profile, resources, selectedIds, {
    active_routes: [],
    base_line_keys: [],
    process_owners: [],
    required_coverage: [],
    report_sets: [
      {
        report_set_id: report.report_set_id,
        label: `${report.label} · izrecno izbrani B6`,
        profile_report_set_id: report.report_set_id,
        whole_life_scope_allowed: false,
        normalization_area_ref: null,
        normalization_time_basis: null,
      },
    ],
    energy_source_allocations: [],
    allow_partial: true,
    allow_conditional: false,
  });
}
