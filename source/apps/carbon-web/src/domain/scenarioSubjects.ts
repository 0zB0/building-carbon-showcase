import type { Base, Ui } from '@building-carbon/contracts';
import { ApiError } from '../api/errors';
import { hashRecord } from './canonical';

export type SubjectKind = Ui.ScenarioSubjectPage['kind'];
export type SubjectPage<K extends SubjectKind> = Extract<Ui.ScenarioSubjectPage, { kind: K }>;
export type SubjectItem<K extends SubjectKind> = SubjectPage<K>['items'][number];
export type SubjectFilters = Readonly<{
  record_id?: string;
  material_use_id?: string;
  product_variant_id?: string;
}>;
const samePin = (a: Base.RevisionRef, b: Base.RevisionRef) =>
  a.id === b.id && a.content_hash === b.content_hash;
const fail = (code: string, detail: string): never => {
  throw new ApiError(502, code, detail);
};

export async function verifySubjectPage<K extends SubjectKind>(
  page: Ui.ScenarioSubjectPage,
  kind: K,
  scenario: Base.RevisionRef,
  projectId: string,
  workspaceId: string,
  filters: SubjectFilters,
  cursor?: string,
): Promise<SubjectPage<K>> {
  if (
    page.kind !== kind ||
    page.project_id !== projectId ||
    !samePin(page.scenario_revision, scenario)
  )
    fail('SCENARIO_SUBJECT_PIN_MISMATCH', 'Zapisi ne pripadajo izbrani scenarijski reviziji.');
  if (page.next_cursor && page.next_cursor === cursor)
    fail(
      'SCENARIO_SUBJECT_CURSOR_REPEATED',
      'Strežnik je ponovil isto stran zgodovinskih zapisov.',
    );
  for (const item of page.items) {
    const record = item.record;
    if (
      record.workspace_id !== workspaceId ||
      !samePin(item.revision, record) ||
      (await hashRecord(record)).content_hash !== item.revision.content_hash ||
      (filters.record_id && record.id !== filters.record_id) ||
      (filters.material_use_id &&
        ('material_use_id' in record ? record.material_use_id : record.id) !==
          filters.material_use_id) ||
      (filters.product_variant_id &&
        (!('product_variant_id' in record) ||
          record.product_variant_id !== filters.product_variant_id))
    )
      fail(
        'SCENARIO_SUBJECT_RECORD_MISMATCH',
        'Vsebina zgodovinskega zapisa se ne ujema s pripeto revizijo in filtrom.',
      );
    const review = item.review;
    if (review) {
      const decision = review.review_decision;
      if (
        decision.workspace_id !== workspaceId ||
        review.review_revision.id !== decision.id ||
        (await hashRecord(decision)).content_hash !== review.review_revision.content_hash ||
        decision.subject_id !== record.id ||
        decision.subject_content_hash !== item.revision.content_hash ||
        !samePin(decision.subject_revision, item.revision) ||
        decision.interpreted_value_hash !== item.revision.content_hash
      )
        fail('SCENARIO_SUBJECT_REVIEW_MISMATCH', 'Pregled ni vezan na točno prikazano vsebino.');
    }
  }
  return page as SubjectPage<K>;
}

export type ProductBinding = Readonly<{
  material: SubjectItem<'material_use'>;
  mapping: SubjectItem<'mapping_decision'>;
  product: SubjectItem<'product'>;
  requirements: SubjectItem<'application_requirements'>;
}>;
export function productBindingState(binding: ProductBinding): Base.ProductSubstitutionState {
  const { material, mapping, product, requirements } = binding;
  const review = mapping.review;
  const decision = review?.review_decision;
  if (
    mapping.record.material_use_id !== material.record.id ||
    !samePin(mapping.record.product_revision, product.revision) ||
    material.record.application_requirements_revision_id !== requirements.record.id ||
    mapping.record.decision !== 'accepted' ||
    mapping.record.condition_results.some((condition) => condition.status !== 'compatible') ||
    !review?.current_head ||
    decision?.decision !== 'accepted' ||
    decision.approval_scope !== 'mapping' ||
    decision.subject_type !== 'mapping_decision' ||
    decision.subject_id !== mapping.revision.id ||
    decision.subject_content_hash !== mapping.revision.content_hash ||
    !samePin(decision.subject_revision, mapping.revision) ||
    decision.interpreted_value_hash !== mapping.revision.content_hash
  )
    throw new Error(
      'Izbrana povezava potrebuje veljaven izrecni pregled in združljive aplikacijske zahteve.',
    );
  return {
    product_revision: product.revision,
    mapping_decision_revision: mapping.revision,
    application_requirements_revision: requirements.revision,
  };
}
export function productSubstitution(
  previous: ProductBinding,
  next: ProductBinding,
  reason: string,
  changeId: string,
): Base.ProductSubstitutionChange {
  if (!samePin(previous.material.revision, next.material.revision))
    throw new Error('Zamenjava proizvoda mora ohraniti točno materialno uporabo in fizični obseg.');
  const before = productBindingState(previous),
    after = productBindingState(next);
  if (samePin(before.product_revision, after.product_revision))
    throw new Error('Izberi drug proizvod; izbrana zamenjava ne spremeni proizvoda.');
  if (!reason.trim()) throw new Error('Vpiši razlog zamenjave proizvoda.');
  return {
    change_id: changeId,
    type: 'product_substitution',
    subject_id: previous.material.record.id,
    field_path: '/product_mapping',
    previous_value: before,
    new_value: after,
    reason: reason.trim(),
    affected_scope_ids: [previous.material.record.physical_scope_id],
  };
}

export type QuantityBinding = Readonly<{
  material: SubjectItem<'material_use'>;
  selection: SubjectItem<'quantity_selection'>;
  quantity: SubjectItem<'quantity'>;
}>;
function quantityState(b: QuantityBinding): Base.QuantityOverrideState {
  const q = b.quantity.record,
    review = b.quantity.review,
    d = review?.review_decision;
  if (
    b.selection.record.material_use_id !== b.material.record.id ||
    b.selection.record.quantity_observation_id !== q.id ||
    q.value_state !== 'known' ||
    q.status.review !== 'accepted' ||
    !review?.current_head ||
    d?.decision !== 'accepted' ||
    d.subject_type !== 'quantity_observation' ||
    d.approval_scope !== 'quantity_value' ||
    d.subject_id !== q.id ||
    !samePin(d.subject_revision, b.quantity.revision) ||
    d.interpreted_value_hash !== b.quantity.revision.content_hash ||
    d.subject_content_hash !== b.quantity.revision.content_hash ||
    (q.method === 'manual_override' && !b.selection.record.manual_override)
  )
    throw new Error('Količina mora imeti svoj točen sprejeti pregled in izrecno izbiro.');
  return {
    quantity_observation_revision: b.quantity.revision,
    quantity_selection_revision: b.selection.revision,
  };
}
export function quantityOverride(
  previous: QuantityBinding,
  next: QuantityBinding,
  reason: string,
  changeId: string,
): Base.QuantityOverrideChange {
  if (!samePin(previous.material.revision, next.material.revision) || !reason.trim())
    throw new Error(
      'Količinski scenarij mora ohraniti isto materialno uporabo in fizični obseg ter imeti razlog.',
    );
  const before = quantityState(previous),
    after = quantityState(next);
  if (
    samePin(before.quantity_observation_revision, after.quantity_observation_revision) ||
    JSON.stringify(previous.quantity.record.unit) !== JSON.stringify(next.quantity.record.unit) ||
    previous.quantity.record.quantity_semantics !== next.quantity.record.quantity_semantics ||
    previous.quantity.record.net_gross !== next.quantity.record.net_gross
  )
    throw new Error(
      'Izberi drugo pregledano količino z enako enoto, pomenom in neto/bruto osnovo.',
    );
  return {
    change_id: changeId,
    type: 'quantity_override',
    subject_id: previous.material.record.id,
    field_path: '/quantity_selection',
    previous_value: before,
    new_value: after,
    reason: reason.trim(),
    affected_scope_ids: [previous.material.record.physical_scope_id],
  };
}

/** Quantity changes also refresh their dependent mapping review. The frozen
 * product identity must stay identical; the second typed binding records the
 * new review, rather than silently inheriting an obsolete mapping choice. */
export function quantityScenarioChanges(
  previous: QuantityBinding,
  next: QuantityBinding,
  previousProduct: ProductBinding,
  nextProduct: ProductBinding,
  reason: string,
  quantityChangeId: string,
  mappingChangeId: string,
): Base.ScenarioChange[] {
  if (
    !samePin(previous.material.revision, previousProduct.material.revision) ||
    !samePin(next.material.revision, nextProduct.material.revision) ||
    !samePin(previousProduct.product.revision, nextProduct.product.revision) ||
    !samePin(previousProduct.requirements.revision, nextProduct.requirements.revision)
  )
    throw new Error(
      'Količinski scenarij zahteva isti pripeti proizvod in iste aplikacijske zahteve.',
    );
  const quantity = quantityOverride(previous, next, reason, quantityChangeId);
  const before = productBindingState(previousProduct),
    after = productBindingState(nextProduct);
  if (samePin(before.mapping_decision_revision, after.mapping_decision_revision)) return [quantity];
  return [
    quantity,
    {
      change_id: mappingChangeId,
      type: 'product_substitution',
      subject_id: previous.material.record.id,
      field_path: '/product_mapping',
      previous_value: before,
      new_value: after,
      reason:
        reason.trim() +
        ' Same product; explicit refresh of its dependent mapping review for the changed quantity.',
      affected_scope_ids: [previous.material.record.physical_scope_id],
    },
  ];
}
