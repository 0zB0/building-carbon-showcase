import type { Base, IfcRt } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { ref } from './inventory';
import { hashRecord } from './canonical';

export interface IfcInterpretationContext {
  project: Base.Project;
  dataset: Base.DatasetManifest;
  model: Base.ModelRevision;
  element: Base.ElementRevision;
  material: Base.MaterialUseRevision;
  profile: Base.MethodologyProfileRevision;
}
const samePin = (left: Base.RevisionRef | null, right: Base.RevisionRef | null): boolean =>
  left === null || right === null
    ? left === right
    : left.id === right.id && left.content_hash === right.content_hash;

export function isExactIfcQuantity(
  source: IfcInterpretationContext,
  quantity: Base.QuantityObservation,
): boolean {
  const volume = ['installed_net_volume', 'installed_gross_volume'].includes(
      quantity.quantity_semantics,
    ),
    area = ['installed_net_area', 'installed_gross_area'].includes(quantity.quantity_semantics);
  return (
    quantity.workspace_id === source.project.workspace_id &&
    quantity.subject_id === source.element.id &&
    quantity.method === 'ifc_qto' &&
    quantity.algorithm_revision === 'carbon.ifc.exact-qto/1.0.0' &&
    quantity.status.review === 'candidate' &&
    quantity.value_state === 'known' &&
    quantity.value !== undefined &&
    (!quantity.value.startsWith('-') || /^-0(?:\.0+)?$/u.test(quantity.value)) &&
    quantity.net_gross !== 'unknown' &&
    !!quantity.unit &&
    quantity.unit.registry_revision_id === source.profile.module_registry.id &&
    source.profile.module_registry.units.filter(
      (unit) =>
        unit.unit_id === quantity.unit!.unit_id &&
        unit.dimension === (volume ? 'volume' : area ? 'area' : '__unsupported__'),
    ).length === 1 &&
    source.dataset.sections.some(
      (section) =>
        section.kind === 'quantity' &&
        section.record_refs.some((pin) => samePin(pin, ref(quantity))),
    )
  );
}
export function ifcInterpretationInput(
  source: IfcInterpretationContext,
  resource: Base.RevisionedResource | null,
  inclusion: 'included' | 'excluded',
  quantity: Base.QuantityObservation | null,
  reason: string,
  exclusionReason: string,
  rule: string,
): IfcRt.Input {
  const { project, dataset, model, element, material, profile } = source;
  const has = (kind: Base.DatasetRecordKind, value: { id: string; content_hash: string }) =>
    dataset.sections.some(
      (section) =>
        section.kind === kind &&
        section.record_refs.some(
          (record) => record.id === value.id && record.content_hash === value.content_hash,
        ),
    );
  if (
    project.workspace_id !== dataset.workspace_id ||
    project.workspace_id !== model.workspace_id ||
    project.workspace_id !== element.workspace_id ||
    project.workspace_id !== material.workspace_id ||
    project.workspace_id !== profile.workspace_id ||
    project.methodology_profile_revision_id !== profile.id ||
    project.status !== 'active' ||
    dataset.state !== 'accepted' ||
    !project.active_dataset_revision_refs.some(
      (pin) => pin.id === dataset.id && pin.content_hash === dataset.content_hash,
    ) ||
    !has('model_revision', model) ||
    !has('element_revision', element) ||
    !has('material_use', material) ||
    !dataset.artifacts.some(
      (artifact) =>
        artifact.artifact_id === model.source_artifact_id &&
        artifact.content_hash === model.source_hash &&
        artifact.role === 'source_model',
    ) ||
    element.model_revision.id !== model.id ||
    element.model_revision.content_hash !== model.content_hash ||
    material.element_revision_id !== element.id
  )
    throw new Error('Model, element in postavka se ne ujemajo z isto pripeto zbirko projekta.');
  if (
    material.inclusion !== 'unresolved' ||
    (material.fraction !== undefined && material.fraction !== '1')
  )
    throw new Error('Ta postavka zahteva drug izrecen postopek spremembe obsega ali razdelitve.');
  if (
    resource &&
    (resource.project_id !== project.project_id ||
      resource.workspace_id !== project.workspace_id ||
      resource.resource_type !== 'quantity_selections')
  )
    throw new Error('Trenutni izbor količin pripada drugemu projektu ali vrsti vira.');
  if (inclusion === 'included' && (!quantity || !isExactIfcQuantity(source, quantity)))
    throw new Error('Izberi točno znano izvorno količino IFC istega elementa in zbirke.');
  const input: IfcRt.Input = {
    expected_project_revision: ref(project),
    source_dataset_revision: ref(dataset),
    model_revision: ref(model),
    source_material_use_revision: ref(material),
    expected_quantity_resource_revision: resource ? ref(resource) : null,
    inclusion,
    selected_quantity_revision: inclusion === 'included' && quantity ? ref(quantity) : null,
    quantity_acceptance: inclusion === 'included' ? 'accept_source_value' : 'none',
    reason,
    ...(inclusion === 'excluded' ? { exclusion_reason: exclusionReason, scope_rule_id: rule } : {}),
  };
  validateContract('ifc_rt', 'Input', input);
  return input;
}

export async function verifyIfcInterpretationReceipt(
  result: IfcRt.Receipt,
  body: IfcRt.Input,
  source: IfcInterpretationContext,
): Promise<void> {
  validateContract('ifc_rt', 'Receipt', result);
  const artifactPins = source.dataset.artifacts.map((artifact) => ({
      id: artifact.artifact_id,
      content_hash: artifact.content_hash,
    })),
    included = body.inclusion === 'included',
    changed = (next: Base.RevisionRef | null, previous: Base.RevisionRef | null) =>
      next !== null && !samePin(next, previous),
    artifactsMatch =
      result.source_artifacts.length === artifactPins.length &&
      new Set(result.source_artifacts.map((artifact) => artifact.id)).size ===
        result.source_artifacts.length &&
      artifactPins.every((artifact) =>
        result.source_artifacts.some((pin) => samePin(pin, artifact)),
      );
  if (
    result.project_id !== source.project.project_id ||
    result.workspace_id !== source.project.workspace_id ||
    !samePin(result.source_project_revision, body.expected_project_revision) ||
    !samePin(result.source_dataset_revision, body.source_dataset_revision) ||
    !samePin(result.source_material_use_revision, body.source_material_use_revision) ||
    !samePin(result.model_revision, body.model_revision) ||
    !samePin(result.source_quantity_revision, body.selected_quantity_revision) ||
    !samePin(
      result.previous_quantity_resource_revision,
      body.expected_quantity_resource_revision,
    ) ||
    result.inclusion !== body.inclusion ||
    result.quantity_acceptance !== body.quantity_acceptance ||
    result.reason !== body.reason ||
    result.exclusion_reason !== body.exclusion_reason ||
    result.scope_rule_id !== body.scope_rule_id ||
    !changed(result.material_use_revision, body.source_material_use_revision) ||
    !changed(result.dataset_revision, body.source_dataset_revision) ||
    !changed(result.project_revision, body.expected_project_revision) ||
    (included
      ? !changed(result.quantity_revision, body.selected_quantity_revision) ||
        !result.quantity_selection_revision ||
        !result.quantity_review_revision ||
        !changed(result.quantity_resource_revision, body.expected_quantity_resource_revision)
      : result.quantity_revision !== null ||
        result.quantity_selection_revision !== null ||
        result.quantity_review_revision !== null ||
        !samePin(result.quantity_resource_revision, body.expected_quantity_resource_revision)) ||
    !artifactsMatch ||
    (await hashRecord(result)).content_hash !== result.content_hash
  )
    throw new Error(
      'Potrdilo se ne ujema z zahtevano točno postavko, količino, izvirniki in objavo.',
    );
}
