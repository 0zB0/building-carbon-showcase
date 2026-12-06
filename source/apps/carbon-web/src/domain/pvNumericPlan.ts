import type { Base, WholeLife } from '@building-carbon/contracts';
import { pvNumericOptIn } from './pvNumeric';

/** Choices are factual candidates. Native freeze proves current ordinary reviews
 * and exact original source/factor/profile. Export never becomes an owner. */
export function pvNumericPlanOptions(resources: readonly WholeLife.ExtensionResourceRevision[]) {
  const models = resources.flatMap((r) =>
    r.resource_type === 'operational_models' ? r.payload.models : [],
  );
  return resources.flatMap((r) =>
    r.resource_type === 'operational_inputs'
      ? r.payload.delivered.filter((output) => {
          if (!('id' in output.model_ref)) return false;
          const modelId = output.model_ref.id;
          const matches = models.filter((m) => m.id === modelId);
          if (matches.length > 1) throw new Error('PV model se podvaja v pripeti veji.');
          const model = matches[0];
          return (
            model?.tool?.name === 'carbon.pv-net-delivery-allocation' &&
            model.review_state === 'accepted' &&
            output.review_state === 'accepted' &&
            output.quantity.state === 'known' &&
            output.quantity.unit_id === 'kWh' &&
            output.source_kind === 'imported_delivered' &&
            output.model_input_hash === model.model_input_hash &&
            output.coverage.selected_for_calculation
          );
        })
      : [],
  );
}
export function addPvNumericPlanOwners(
  profile: Base.MethodologyProfileRevision,
  resources: readonly WholeLife.ExtensionResourceRevision[],
  selectedIds: readonly string[],
  plan: WholeLife.CalculationPlan,
): WholeLife.CalculationPlan {
  if (!selectedIds.length) return plan;
  if (!pvNumericOptIn(profile) || new Set(selectedIds).size !== selectedIds.length)
    throw new Error('Izbira PV lastne rabe potrebuje izrecni profil in enega lastnika na vir.');
  const options = pvNumericPlanOptions(resources),
    owners = [...plan.process_owners],
    cells = [...plan.required_coverage];
  const factors = resources.flatMap((r) =>
    r.resource_type === 'project_context' ? r.payload.factors : [],
  );
  for (const id of selectedIds) {
    const matches = options.filter((v) => v.id === id);
    if (matches.length !== 1) throw new Error('Točna PV lastna raba manjka v pripeti veji.');
    const output = matches[0];
    const factorId = 'id' in output.factor_ref ? output.factor_ref.id : null,
      factorMatches = factors.filter((v) => v.id === factorId),
      factor = factorMatches[0];
    if (
      factorMatches.length !== 1 ||
      factor.review_state !== 'accepted' ||
      factor.energy_basis !== 'electricity_delivered' ||
      factor.process_boundary.length !== 1 ||
      factor.process_boundary[0] !== 'pv_net_delivery_operational_generation_excluding_equipment_v1'
    )
      throw new Error('PV lastna raba nima točno pregledanega faktorja z neto izhodno mejo.');
    const modules = factor.covered_modules.filter(
      (m) => m.module_id === 'B6' && m.registry_revision_id === profile.module_registry.id,
    );
    if (
      modules.length !== 1 ||
      factor.covered_modules.length !== 1 ||
      output.coverage.energy_boundary !== 'building_consumption'
    )
      throw new Error('PV lastna raba potrebuje samo izrecno mejo B6.');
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
    if (!reports.length) throw new Error('Poročevalski obseg ne vsebuje PV lastne rabe B6.');
    const key = `pv-net-delivery:${id}`;
    if (
      owners.some(
        (v) =>
          v.coverage_key === key ||
          (v.owner.namespace === 'extension' &&
            v.owner.target.definition === 'DeliveredEnergy' &&
            v.owner.target.id === id),
      )
    )
      throw new Error('PV lastna raba že ima lastnika v planu.');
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
  }
  return {
    ...plan,
    active_routes: [
      ...plan.active_routes.filter((v) => v !== 'ENERGY_DELIVERED'),
      'ENERGY_DELIVERED',
    ],
    process_owners: owners,
    required_coverage: cells,
  };
}
