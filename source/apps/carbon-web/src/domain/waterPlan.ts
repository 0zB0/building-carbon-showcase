import type { Base, WholeLife } from '@building-carbon/contracts';

/** Display candidates only. Native freeze still proves reviews, bindings and boundaries. */
export function waterPlanOptions(resources: readonly WholeLife.ExtensionResourceRevision[]) {
  return resources.flatMap((resource) =>
    resource.resource_type === 'operational_inputs'
      ? resource.payload.water_inputs.filter(
          (water) =>
            water.review_state === 'accepted' &&
            water.quantity.state === 'known' &&
            water.source_type !== 'reuse',
        )
      : [],
  );
}

export function addWaterPlanOwners(
  profile: Base.MethodologyProfileRevision,
  resources: readonly WholeLife.ExtensionResourceRevision[],
  selectedIds: readonly string[],
  plan: WholeLife.CalculationPlan,
): WholeLife.CalculationPlan {
  if (selectedIds.length === 0) return plan;
  if (new Set(selectedIds).size !== selectedIds.length)
    throw new Error('Izbira vodnih tokov podvaja isti vir.');
  const options = new Map(waterPlanOptions(resources).map((water) => [water.id, water]));
  const factors = new Map(
    resources.flatMap((resource) =>
      resource.resource_type === 'project_context'
        ? resource.payload.factors.map((f) => [f.id, f] as const)
        : [],
    ),
  );
  const owners = [...plan.process_owners],
    coverage = [...plan.required_coverage];
  for (const id of selectedIds) {
    const water = options.get(id);
    if (!water) throw new Error('Izbrani zunanji vodni tok manjka v točni pripeti reviziji.');
    const factor = factors.get(water.factor_ref.id);
    if (!factor || factor.review_state !== 'accepted' || factor.factor_kind !== 'water')
      throw new Error('Vodni tok nima pregledanega vodnega faktorja v pripetem Contextu.');
    const modules = factor.covered_modules.filter(
      (module) =>
        module.module_id === 'B7' && module.registry_revision_id === profile.module_registry.id,
    );
    if (modules.length !== 1 || factor.covered_modules.length !== 1)
      throw new Error('Vodni faktor mora imeti točno opredeljen modul B7 iz izbranega profila.');
    const module = modules[0];
    const reports = plan.report_sets.filter((report) =>
      profile.report_sets.some(
        (set) =>
          set.report_set_id === report.profile_report_set_id &&
          set.module_refs.some(
            (ref) =>
              ref.module_id === module.module_id &&
              ref.registry_revision_id === module.registry_revision_id,
          ),
      ),
    );
    if (reports.length === 0) throw new Error('Izbrani poročevalski obseg ne vključuje modula B7.');
    const key = `water-cycle:${water.id}`;
    if (
      owners.some(
        (owner) =>
          owner.coverage_key === key ||
          (owner.owner.namespace === 'extension' &&
            owner.owner.target.definition === 'WaterInputExtension' &&
            owner.owner.target.id === id),
      )
    )
      throw new Error('Vodni tok že ima računskega lastnika v planu.');
    owners.push({
      coverage_key: key,
      owner: { namespace: 'extension', target: { definition: 'WaterInputExtension', id } },
    });
    for (const report of reports)
      coverage.push({
        coverage_key: key,
        scope_id: water.scope_id,
        reporting_module: module,
        report_set_id: report.report_set_id,
      });
  }
  return { ...plan, process_owners: owners, required_coverage: coverage };
}
