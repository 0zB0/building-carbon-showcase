import type { Base, Quantity } from '@building-carbon/contracts';
import type { ApiClient } from '../api/client';
import { validateContract } from '../api/client';
import { hashRecord, quantityHash } from './canonical';
import { ref } from './inventory';
import { acceptedObservation } from './reviewProposal';
import type { QuantitySelectionRevision } from './reviewProposal';

export type QuantityBatchSources = {
  inventory: Quantity.InventoryRevision;
  quantities: Base.QuantityObservation[];
  evidence: Base.Evidence[];
  artifacts: readonly Base.DatasetArtifactRef[];
};

export async function readQuantityBatchSources(
  api: ApiClient,
  project: Base.Project,
  inventory: Quantity.InventoryRevision,
  signal: AbortSignal,
): Promise<QuantityBatchSources> {
  validateContract('quantity', 'InventoryRevision', inventory);
  if (
    inventory.project_id !== project.project_id ||
    inventory.workspace_id !== project.workspace_id ||
    (await quantityHash(inventory, 'content_hash')) !== inventory.content_hash ||
    !project.active_dataset_revision_refs.some(
      (pin) =>
        pin.id === inventory.dataset_revision_ref.id &&
        pin.content_hash === inventory.dataset_revision_ref.content_hash,
    )
  )
    throw new Error('Izbrani inventar ni točno pripet v trenutni projekt.');
  const manifest = (
    await api.call('getDatasetManifest', {
      path: { id: inventory.dataset_revision_ref.id },
      signal,
    })
  ).data;
  if (
    manifest.id !== inventory.dataset_revision_ref.id ||
    manifest.content_hash !== inventory.dataset_revision_ref.content_hash ||
    manifest.workspace_id !== project.workspace_id ||
    (await hashRecord(manifest)).content_hash !== manifest.content_hash
  )
    throw new Error('Zbirka količin nima točne pripete vsebine.');
  let bytes = 0;
  async function rows<K extends 'quantity' | 'evidence'>(
    kind: K,
  ): Promise<Array<K extends 'quantity' ? Base.QuantityObservation : Base.Evidence>> {
    const section = manifest.sections.find((s) => s.kind === kind);
    if (!section || section.record_count > 100000)
      throw new Error('Manjka omejeni izvorni nabor za pregled.');
    const pins = new Map(section.record_refs.map((pin) => [pin.id, pin.content_hash]));
    if (pins.size !== section.record_count || section.record_refs.length !== section.record_count)
      throw new Error('Manifest podvaja izvorne revizije.');
    const result: Array<Base.QuantityObservation | Base.Evidence> = [],
      ids = new Set<string>(),
      cursors = new Set<string>();
    let cursor: string | undefined;
    do {
      signal.throwIfAborted();
      const page = (
        await api.call('listDatasetRecords', {
          path: { id: manifest.id },
          query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
          signal,
        })
      ).data;
      if (
        page.kind !== kind ||
        page.dataset_revision_ref.id !== manifest.id ||
        page.dataset_revision_ref.content_hash !== manifest.content_hash ||
        page.section_hash !== section.section_hash ||
        page.items.length > 200 ||
        (page.next_cursor && page.items.length === 0)
      )
        throw new Error('Stran izvora ne ustreza točnemu manifestu.');
      bytes += new TextEncoder().encode(JSON.stringify(page.items)).byteLength;
      if (bytes > 32 * 1024 * 1024 || result.length + page.items.length > section.record_count)
        throw new Error('Izvorni pregled presega omejitev podatkov.');
      for (const record of page.items as readonly (Base.QuantityObservation | Base.Evidence)[]) {
        if (ids.has(record.id) || pins.get(record.id) !== record.content_hash)
          throw new Error('Stran podvaja zapis ali spreminja pripeto revizijo.');
        ids.add(record.id);
        result.push(record);
      }
      cursor = page.next_cursor ?? undefined;
      if (cursor && cursors.has(cursor))
        throw new Error('Strežnik je ponovil stran izvornih podatkov.');
      if (cursor) cursors.add(cursor);
    } while (cursor);
    if (result.length !== section.record_count) throw new Error('Manjka del pripetih izvorov.');
    return result as Array<K extends 'quantity' ? Base.QuantityObservation : Base.Evidence>;
  }
  const quantities = await rows('quantity'),
    evidence = await rows('evidence');
  return { inventory, quantities, evidence, artifacts: manifest.artifacts };
}

/** A single ordinary resource proposal preserves numeric/source fields. Each new
 * quantity still needs its separate ordinary review before calculation. */
export async function quantityBatchProposal(
  project: Base.Project,
  source: QuantityBatchSources,
  previous: QuantitySelectionRevision | null,
  reason: string,
  actor: string,
  timestamp: string,
  signal: AbortSignal,
): Promise<Extract<Base.ResourceWriteRequest, { resource_type: 'quantity_selections' }>> {
  if (
    !reason.trim() ||
    !actor ||
    source.inventory.entries.length === 0 ||
    source.inventory.entries.length > 10000
  )
    throw new Error('Za paket navedi razlog in izberi inventar z največ 10.000 postavkami.');
  if (
    source.inventory.project_id !== project.project_id ||
    source.inventory.workspace_id !== project.workspace_id ||
    !project.active_dataset_revision_refs.some(
      (pin) =>
        pin.id === source.inventory.dataset_revision_ref.id &&
        pin.content_hash === source.inventory.dataset_revision_ref.content_hash,
    )
  )
    throw new Error('Inventar ne pripada trenutnemu projektu.');
  if (
    previous &&
    (previous.project_id !== project.project_id ||
      previous.workspace_id !== project.workspace_id ||
      (await hashRecord(previous)).content_hash !== previous.content_hash)
  )
    throw new Error('Prejšnji vir izbir nima točnega obsega ali pečata.');
  const original = new Map(source.quantities.map((q) => [q.id, q])),
    observations = [...(previous?.payload.observations ?? [])],
    selections = [...(previous?.payload.selections ?? [])];
  const materialIds = new Set(selections.map((s) => s.material_use_id));
  for (const entry of source.inventory.entries) {
    signal.throwIfAborted();
    const quantity = original.get(entry.quantity_observation_ref.id);
    if (
      !quantity ||
      quantity.content_hash !== entry.quantity_observation_ref.content_hash ||
      quantity.workspace_id !== project.workspace_id
    )
      throw new Error('Inventar nima točne izvorne količine za vsako postavko.');
    if (materialIds.has(entry.material_use_revision_ref.id))
      throw new Error('Postavka že ima izbiro količine. Obstoječo izbiro preglej ločeno.');
    materialIds.add(entry.material_use_revision_ref.id);
    const proposed = await acceptedObservation('QuantityObservation', quantity, actor, timestamp);
    if (proposed.id !== quantity.id) observations.push(proposed);
    selections.push(
      await hashRecord({
        id: crypto.randomUUID(),
        workspace_id: project.workspace_id,
        created_at: timestamp,
        created_by: actor,
        material_use_id: entry.material_use_revision_ref.id,
        quantity_observation_id: proposed.id,
        manual_override: false,
        reason,
      }),
    );
  }
  signal.throwIfAborted();
  const request = {
    resource_type: 'quantity_selections' as const,
    previous_revision: previous ? ref(previous) : null,
    payload: { observations, selections },
    reason,
  };
  validateContract('base', 'ResourceWriteRequest', request);
  if (new TextEncoder().encode(JSON.stringify(request)).byteLength > 16 * 1024 * 1024)
    throw new Error('Celotni predlog presega 16 MiB. Noben del predloga ni objavljen.');
  return request;
}
