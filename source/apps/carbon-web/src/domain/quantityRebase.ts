import type { Base, Quantity, Ui } from '@building-carbon/contracts';
import { ApiError, validateContract } from '../api/client';
import { hashRecord, canonicalJson as plain, quantityHash } from './canonical';
export { quantityHash } from './canonical';
import { ref } from './inventory';

export const samePin = (a: Base.RevisionRef | null, b: Base.RevisionRef | null): boolean =>
  !!a && !!b && a.id === b.id && a.content_hash === b.content_hash;
type ScenarioPins = Pick<
  Ui.ScenarioSummary,
  | 'id'
  | 'content_hash'
  | 'workspace_id'
  | 'project_id'
  | 'scenario_id'
  | 'resource_revision_refs'
  | 'dataset_revision_refs'
>;
export function quantityRebaseRequest(
  parent: ScenarioPins,
  project: Base.Project,
  slot: Quantity.InventorySlot,
  revisions: readonly Quantity.InventoryRevision[],
  reason: string,
): Quantity.RebasePreviewRequest {
  if (
    project.workspace_id !== parent.workspace_id ||
    project.project_id !== parent.project_id ||
    slot.project_id !== parent.project_id ||
    slot.workspace_id !== parent.workspace_id
  )
    throw new Error('Scenarij, inventar in projekt morajo pripadati istemu prostoru in projektu.');
  const target = revisions.find((revision) =>
    samePin(ref(revision), slot.current_inventory_revision_ref),
  );
  if (
    !target ||
    target.source_inventory_id !== slot.source_inventory_id ||
    target.dataset_id !== slot.dataset_id ||
    !samePin(target.dataset_revision_ref, slot.current_dataset_revision_ref)
  )
    throw new Error('Trenutni inventar nima točno prebrane objavljene revizije.');
  const old = parent.dataset_revision_refs.filter((pin) =>
    revisions.some(
      (revision) =>
        revision.source_inventory_id === slot.source_inventory_id &&
        revision.dataset_id === slot.dataset_id &&
        samePin(revision.dataset_revision_ref, pin),
    ),
  );
  if (old.length !== 1 || samePin(old[0], target.dataset_revision_ref))
    throw new Error('Scenarij mora imeti eno starejšo pripeto zbirko izbranega inventarja.');
  if (
    !project.active_dataset_revision_refs.some((pin) => samePin(pin, target.dataset_revision_ref))
  )
    throw new Error('Ciljna zbirka izbranega inventarja ni aktivna v projektu.');
  const request: Quantity.RebasePreviewRequest = {
    expected_project_revision_ref: ref(project),
    expected_scenario_revision_ref: ref(parent),
    target_state: {
      base_project_revision: ref(project),
      resource_revision_refs: parent.resource_revision_refs,
      dataset_revision_refs: parent.dataset_revision_refs
        .map((pin) => (samePin(pin, old[0]) ? target.dataset_revision_ref : pin))
        .sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0)),
    },
    reason,
  };
  validateContract('quantity', 'RebasePreviewRequest', request);
  return request;
}
export async function verifyRebasePreview(
  preview: Quantity.RebasePreview,
  expected: {
    projectId: string;
    workspaceId: string;
    scenarioId: string;
    request?: Quantity.RebasePreviewRequest;
  },
): Promise<void> {
  if (
    preview.project_id !== expected.projectId ||
    preview.workspace_id !== expected.workspaceId ||
    preview.scenario_id !== expected.scenarioId ||
    (await quantityHash(preview, 'preview_hash')) !== preview.preview_hash ||
    (await quantityHash(preview.target_state)) !== preview.target_state_hash ||
    (expected.request &&
      (plain(preview.target_state) !== plain(expected.request.target_state) ||
        !samePin(preview.parent_revision_ref, expected.request.expected_scenario_revision_ref) ||
        !samePin(
          preview.expected_project_revision_ref,
          expected.request.expected_project_revision_ref,
        )))
  )
    throw new ApiError(
      502,
      'REBASE_PREVIEW_PIN_MISMATCH',
      'Predogled ne ustreza izbranemu projektu, scenariju in točnim vhodom.',
    );
}
export async function verifyRebaseReceipt(
  receipt: Quantity.RebaseReceipt,
  preview: Quantity.RebasePreview,
): Promise<void> {
  const scenario = receipt.scenario_revision;
  if (
    receipt.workspace_id !== preview.workspace_id ||
    receipt.project_id !== preview.project_id ||
    receipt.scenario_id !== preview.scenario_id ||
    !samePin(receipt.preview_ref, { id: preview.id, content_hash: preview.preview_hash }) ||
    !samePin(receipt.project_revision_ref, preview.expected_project_revision_ref) ||
    scenario.scenario_id !== preview.scenario_id ||
    scenario.project_id !== preview.project_id ||
    scenario.workspace_id !== preview.workspace_id ||
    !samePin(scenario.parent_revision, preview.parent_revision_ref) ||
    scenario.changes.length !== 0 ||
    !samePin(scenario.base_project_revision, preview.target_state.base_project_revision) ||
    plain(scenario.resource_revision_refs) !== plain(preview.target_state.resource_revision_refs) ||
    plain(scenario.dataset_revision_refs) !== plain(preview.target_state.dataset_revision_refs) ||
    (await hashRecord(scenario)).content_hash !== scenario.content_hash ||
    (await quantityHash(receipt, 'content_hash')) !== receipt.content_hash
  )
    throw new ApiError(
      502,
      'REBASE_RECEIPT_PIN_MISMATCH',
      'Potrdilo ne ohrani točno sprejetega stanja scenarija.',
    );
}
