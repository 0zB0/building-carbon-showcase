import type { Base, SourceRt } from '@building-carbon/contracts';
import { canonicalBase, hashRecord, sha256 } from './canonical';

export type UrlSourceRow = { url: string; expectedHash: string };
export type UrlImportKind = Exclude<Base.ImportRequest['import_kind'], 'quantity_csv'>;
export function publicSourceUrl(value: string): string {
  const raw = value.trim();
  let url: URL;
  try {
    url = new URL(raw);
  } catch {
    throw new Error('Vnesi celotno javno povezavo HTTP ali HTTPS.');
  }
  const authority = raw.match(/^[a-z]+:\/\/([^/?#]*)/i)?.[1] ?? '';
  if (
    !['http:', 'https:'].includes(url.protocol) ||
    url.username ||
    url.password ||
    authority.includes('@') ||
    raw.includes('#') ||
    raw.includes('\\') ||
    /[\u0000-\u0020\u007f]/.test(raw) ||
    (url.port && url.port !== (url.protocol === 'https:' ? '443' : '80')) ||
    url.href.length > 2048
  )
    throw new Error(
      'Uporabi povezavo HTTP(S) brez prijavnih podatkov, fragmenta ali nestandardnih vrat.',
    );
  return url.href;
}
export function urlImportRequest(
  kind: UrlImportKind,
  rows: readonly UrlSourceRow[],
  reason: string,
): Base.ImportRequest {
  if (!reason.trim() || rows.length < 1 || rows.length > 8)
    throw new Error('Vnesi razlog in od ene do osem povezav.');
  const sources: Base.SourceInput[] = rows.map((row) => {
    const url = publicSourceUrl(row.url),
      hash = row.expectedHash.trim().toLowerCase();
    if (hash && !/^[0-9a-f]{64}$/.test(hash))
      throw new Error('Pričakovani SHA-256 mora imeti natanko 64 šestnajstiških znakov.');
    return { kind: 'remote_url', url, ...(hash ? { expected_hash: hash } : {}) };
  });
  return { import_kind: kind, sources, external_processing: 'forbidden', reason: reason.trim() };
}
export async function verifyUrlImportPreview(
  value: Base.ImportPreview,
  project: Base.Project,
): Promise<void> {
  const preimage = Object.fromEntries(
    Object.entries(value).filter(
      ([key]) => !['id', 'created_at', 'created_by', 'preview_hash', 'expires_at'].includes(key),
    ),
  );
  if (
    value.workspace_id !== project.workspace_id ||
    value.project_id !== project.project_id ||
    value.preview_hash !== (await sha256(canonicalBase(preimage)))
  )
    throw new Error('Predogled povezav se ne ujema s projektom ali preverjenim hashom.');
}
export async function verifySourceReceipt(
  value: SourceRt.Receipt,
  artifact: Pick<Base.DatasetArtifactRef, 'artifact_id' | 'content_hash' | 'media_type'>,
  project: Base.Project,
): Promise<void> {
  if (
    value.id !== artifact.artifact_id ||
    value.source_document_id !== artifact.artifact_id ||
    value.workspace_id !== project.workspace_id ||
    value.project_id !== project.project_id ||
    value.source_content_hash !== artifact.content_hash ||
    value.retrieval.sha256 !== artifact.content_hash ||
    value.retrieval.media_type !== artifact.media_type ||
    (await hashRecord(value)).content_hash !== value.content_hash
  )
    throw new Error('Potrdilo prenosa ne pripada izbranemu izvirniku.');
}
