import type { Base } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { hashRecord } from './canonical';
import { ref } from './inventory';
export async function buildMaterialMappingRule(
  material: Base.MaterialUseRevision,
  quantity: Base.QuantityObservation,
  product: Base.ProductRevision,
  application: Base.ApplicationRequirementSet,
  actor: string,
): Promise<Base.MappingRule> {
  if (quantity.id !== material.quantity_observation_id || !quantity.unit)
    throw new Error('Najprej razreši točno materialno količino in njeno enoto.');
  if (application.id !== material.application_requirements_revision_id)
    throw new Error('Aplikacijska zahteva ne pripada izbrani materialni reviziji.');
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
    application_requirements_revision: ref(application),
    review_state: 'accepted' as const,
  });
  validateContract('base', 'MappingRule', rule);
  return rule;
}
