import { useEffect, useState } from 'react';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { readBoundedBytes } from '../api/client';

export const PDF_MAX_BYTES = 32 * 1024 * 1024;
export const FRAGMENTS_MAX_BYTES = 64 * 1024 * 1024;
export const FRAGMENTS_EXPANDED_MAX_BYTES = 128 * 1024 * 1024;
export const VIEWER_TIMEOUT_MS = 45_000;

export function cancelled(error: unknown) {
  return error instanceof DOMException && error.name === 'AbortError';
}

export function abortable<T>(operation: Promise<T>, signal: AbortSignal): Promise<T> {
  return new Promise((resolve, reject) => {
    const abort = () => reject(signal.reason ?? new DOMException('Preklicano.', 'AbortError'));
    if (signal.aborted) {
      abort();
      return;
    }
    signal.addEventListener('abort', abort, { once: true });
    operation.then(
      (value) => {
        signal.removeEventListener('abort', abort);
        resolve(value);
      },
      (error) => {
        signal.removeEventListener('abort', abort);
        reject(error);
      },
    );
  });
}

/** Private source bytes live only for this mounted viewer, outside the query cache. */
export function useArtifact(
  artifact: Pick<Base.DatasetArtifactRef, 'artifact_id' | 'content_hash'>,
  maxBytes: number,
  enabled = true,
) {
  const { api } = useApp();
  const [attempt, setAttempt] = useState(0);
  const [state, setState] = useState<{
    blob: Blob | null;
    error: unknown;
    loading: boolean;
    loaded: number;
    total: number | null;
  }>({ blob: null, error: null, loading: true, loaded: 0, total: null });
  useEffect(() => {
    if (!enabled) return;
    const controller = new AbortController();
    const timeout = window.setTimeout(
      () => controller.abort(new DOMException('Čas za prenos vira je potekel.', 'TimeoutError')),
      VIEWER_TIMEOUT_MS,
    );
    setState({ blob: null, error: null, loading: true, loaded: 0, total: null });
    void api
      .artifact(artifact.artifact_id, artifact.content_hash, {
        maxBytes,
        signal: controller.signal,
        onProgress: (loaded, total) => {
          if (!controller.signal.aborted) setState((old) => ({ ...old, loaded, total }));
        },
      })
      .then(
        (blob) => {
          if (!controller.signal.aborted) setState((old) => ({ ...old, blob, loading: false }));
        },
        (error) => {
          if (!cancelled(error)) setState((old) => ({ ...old, error, loading: false }));
        },
      )
      .finally(() => window.clearTimeout(timeout));
    return () => {
      window.clearTimeout(timeout);
      controller.abort();
    };
  }, [api, artifact.artifact_id, artifact.content_hash, maxBytes, attempt, enabled]);
  return { ...state, retry: () => setAttempt((old) => old + 1) };
}

/** Deflate output is bounded before handing bytes to the Fragments worker. */
export async function fragmentBytes(blob: Blob, signal: AbortSignal) {
  const start = new Uint8Array(await blob.slice(0, 2).arrayBuffer());
  const deflated =
    start.length === 2 && (start[0] & 15) === 8 && ((start[0] << 8) | start[1]) % 31 === 0;
  const stream = deflated
    ? blob.stream().pipeThrough(new DecompressionStream('deflate'))
    : blob.stream();
  const bytes = await readBoundedBytes(stream, FRAGMENTS_EXPANDED_MAX_BYTES, signal);
  // The published 3.6 IfcImporter calls builder.finish() without the optional
  // "0001" identifier. Validate its root table instead of rejecting real output.
  if (bytes.length < 12)
    throw new Error(
      'Artefakt ni podprta datoteka Fragments 3.x. Izvirni IFC potrebuje strežniško pretvorbo.',
    );
  const view = new DataView(bytes.buffer),
    root = view.getUint32(0, true);
  if (root < 4 || root >= bytes.length - 4)
    throw new Error('Datoteka Fragments ima neveljavno glavo.');
  const table = root - view.getInt32(root, true);
  if (table < 4 || table > bytes.length - 4)
    throw new Error('Datoteka Fragments ima neveljavno tabelo.');
  const tableSize = view.getUint16(table, true),
    objectSize = view.getUint16(table + 2, true);
  if (
    tableSize < 26 ||
    tableSize > 512 ||
    table + tableSize > bytes.length ||
    objectSize < 8 ||
    root + objectSize > bytes.length
  )
    throw new Error('Datoteka Fragments nima podprte strukture modela.');
  return bytes;
}

export function transferLabel(loaded: number, total: number | null) {
  const size = (bytes: number) => `${(bytes / 1024 / 1024).toFixed(1)} MiB`;
  return total === null ? size(loaded) : `${size(loaded)} / ${size(total)}`;
}
