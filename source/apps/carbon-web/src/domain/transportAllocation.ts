import type { PhysicalRt, WholeLife } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { canonicalBase, hashRecord, sha256, wholeLifeRecordHash } from './canonical';

export type TransportAllocationTarget = {
  snapshotId: string;
  resultHash: string;
  workspaceId: string;
  projectId: string;
  line: WholeLife.ExtendedLedgerLine;
};
export type TransportAllocationView = {
  index: Extract<PhysicalRt.TransportAllocationViewIndex, { availability: 'available' }>;
  rows: PhysicalRt.TransportAllocationPage['rows'];
  nextCursor: string | null;
};
export const transportAllocationKey = (target: TransportAllocationTarget) =>
  `${target.workspaceId}/${target.projectId}/${target.snapshotId}/${target.resultHash}/${target.line.stable_line_key}`;

function byteOrder(a: string, b: string): number {
  const encoder = new TextEncoder();
  const left = encoder.encode(a),
    right = encoder.encode(b);
  for (let i = 0; i < Math.min(left.length, right.length); i++)
    if (left[i] !== right[i]) return left[i] < right[i] ? -1 : 1;
  return left.length === right.length ? 0 : left.length < right.length ? -1 : 1;
}

export async function appendTransportAllocationPage(
  target: TransportAllocationTarget,
  page: PhysicalRt.TransportAllocationPage,
  previous?: TransportAllocationView,
): Promise<TransportAllocationView> {
  validateContract('physical_rt', 'TransportAllocationPage', page);
  const index = page.index;
  const lineHash = await wholeLifeRecordHash(target.line);
  if (
    index.availability !== 'available' ||
    index.contributes_to_ledger !== false ||
    index.workspace_id !== target.workspaceId ||
    index.project_id !== target.projectId ||
    index.snapshot.snapshot_id !== target.snapshotId ||
    index.snapshot.result_hash !== target.resultHash ||
    index.stable_line_key !== target.line.stable_line_key ||
    index.line_revision.id !== target.line.id ||
    index.line_revision.content_hash !== lineHash ||
    index.source_result_kgco2e !== target.line.result_kgco2e ||
    index.allocated_total_kgco2e !== index.source_result_kgco2e ||
    index.difference_kgco2e !== '0' ||
    index.row_count > 4096 ||
    index.content_hash !== (await hashRecord(index)).content_hash ||
    (previous && previous.index.content_hash !== index.content_hash)
  )
    throw new Error('Razrez ne pripada izbrani nespremenljivi transportni postavki.');
  const rows = [...(previous?.rows ?? []), ...page.rows];
  if (
    !page.rows.length ||
    rows.length > index.row_count ||
    rows.length > 4096 ||
    (previous && page.next_cursor && page.next_cursor === previous.nextCursor)
  )
    throw new Error('Stran razreza je prazna, ponovljena ali presega pregledani obseg.');
  for (let i = 0; i < rows.length; i++) {
    if (
      rows[i].content_hash !== (await hashRecord(rows[i])).content_hash ||
      (i && byteOrder(rows[i - 1].physical_scope_id, rows[i].physical_scope_id) >= 0)
    )
      throw new Error('Vrstice razreza niso nespremenjene ali ponavljajo fizični obseg.');
  }
  if (
    page.next_cursor === null &&
    (rows.length !== index.row_count || (await sha256(canonicalBase(rows))) !== index.rows_hash)
  )
    throw new Error('Celoten razrez se ne ujema s pregledanim zapisom.');
  if (page.next_cursor !== null && rows.length >= index.row_count)
    throw new Error('Kazalec razreza presega celoten zapis.');
  return { index, rows, nextCursor: page.next_cursor };
}
