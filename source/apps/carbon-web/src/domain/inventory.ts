import type { Base, Quantity, TemplateMaterialSchedule } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { sha256 } from './canonical';

export const csvColumns = [
  'source_item_id',
  'scope_category',
  'description',
  'value_state',
  'quantity',
  'unit',
  'quantity_basis',
  'product_ref',
  'evidence_ref',
  'density_kg_m3',
  'thickness_m',
] as const;
export function materialCsv(rows: readonly TemplateMaterialSchedule.Root[]): string {
  const ids = new Set<string>();
  const cell = (value: unknown) => {
    const s = value === null || value === undefined ? '' : String(value);
    return /[",\r\n]/u.test(s) ? `"${s.replaceAll('"', '""')}"` : s;
  };
  for (const row of rows) {
    validateContract('template_material_schedule', '@root', row);
    if (ids.has(row.source_item_id))
      throw new Error(`Podvojena izvorna oznaka: ${row.source_item_id}`);
    ids.add(row.source_item_id);
  }
  return (
    [
      csvColumns.join(','),
      ...rows.map((row) => csvColumns.map((k) => cell(row[k])).join(',')),
    ].join('\r\n') + '\r\n'
  );
}
export async function quantityPrepareOptions(
  file: File,
  slot: Quantity.InventorySlot,
  context: Quantity.SupportContext,
  mode: Quantity.PrepareOptions['import_mode'],
  reason: string,
  requirements: Base.RevisionRef,
): Promise<Quantity.PrepareOptions> {
  if (context.project_revision.project_id !== slot.project_id)
    throw new Error('Podporni kontekst pripada drugemu projektu.');
  if (
    !context.application_requirements_resource.payload.some(
      (item) => item.id === requirements.id && item.content_hash === requirements.content_hash,
    )
  )
    throw new Error('Izbrani nabor aplikacijskih zahtev ni v pripetem podpornem kontekstu.');
  const result: Quantity.PrepareOptions = {
    source_inventory_id: slot.source_inventory_id,
    import_mode: mode,
    previous_inventory_revision_ref: slot.current_inventory_revision_ref,
    previous_dataset_revision_ref: slot.current_dataset_revision_ref,
    expected_inventory_slot_etag: slot.slot_etag,
    expected_project_revision_ref: {
      id: context.project_revision.id,
      content_hash: context.project_revision.content_hash,
    },
    source_hash: await sha256(await file.arrayBuffer()),
    application_requirements_revision_ref: requirements,
    format_id: 'material_schedule_csv_v1',
    format_revision: '1.0.0',
    external_processing: 'forbidden',
    acknowledged_scope_disjoint: true,
    reason,
    support_context_ref: { id: context.id, content_hash: context.content_hash },
  };
  validateContract('quantity', 'PrepareOptions', result);
  return result;
}
export function quantityCommit(
  preview: Quantity.ImportPreview,
  reason: string,
): Quantity.CommitCommand {
  return {
    expected_preview_hash: preview.preview_hash,
    accepted_options_hash: preview.options_hash,
    accepted_source_hash: preview.options.source_hash,
    expected_inventory_slot_etag: preview.options.expected_inventory_slot_etag,
    expected_project_revision_ref: preview.options.expected_project_revision_ref,
    acknowledged_removed_source_item_ids: preview.removed_source_item_ids,
    reason,
  };
}
export const ref = (value: { id: string; content_hash: string }): Base.RevisionRef => ({
  id: value.id,
  content_hash: value.content_hash,
});
