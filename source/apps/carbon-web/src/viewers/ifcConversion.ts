import { IFC_SOURCE_MAX_BYTES } from './ifcArchive';
import { sha256 } from '../domain/canonical';
import type { IfcConvertRequest, IfcConvertResponse } from './ifc-convert.worker';

export type IfcGeometryProvenance = {
  sourceHash: string;
  geometryHash: string;
  innerHash: string;
  archiveMember: string | null;
  converter: 'fragments-3.6.0/web-ifc-0.0.77';
  coordinateMode: 'recentered';
  circleSegments: 12;
  quantitativeUse: false;
};
export async function convertIfcGeometry(
  blob: Blob,
  sourceHash: string,
  schema: string,
  signal: AbortSignal,
  onProgress: (percent: number) => void,
) {
  signal.throwIfAborted();
  if (!blob.size || blob.size > IFC_SOURCE_MAX_BYTES)
    throw new Error('Izvirnik IFC presega omejitev prikaza.');
  const bytes = await blob.arrayBuffer();
  signal.throwIfAborted();
  return new Promise<{ blob: Blob; provenance: IfcGeometryProvenance }>((resolve, reject) => {
    const id = crypto.randomUUID();
    let worker: Worker | undefined,
      finished = false;
    const finish = (
      error?: unknown,
      result?: { blob: Blob; provenance: IfcGeometryProvenance },
    ) => {
      if (finished) return;
      finished = true;
      window.clearTimeout(timeout);
      signal.removeEventListener('abort', abort);
      worker?.terminate();
      if (error) reject(error);
      else if (result) resolve(result);
    };
    const abort = () => finish(signal.reason ?? new DOMException('Preklicano.', 'AbortError'));
    const timeout = window.setTimeout(
      () =>
        finish(
          new Error(
            'Čas za lokalno pripravo geometrije je potekel. Metapodatki in količine ostanejo dostopni.',
          ),
        ),
      45_000,
    );
    signal.addEventListener('abort', abort, { once: true });
    if (signal.aborted) {
      abort();
      return;
    }
    try {
      worker = new Worker(new URL('./ifc-convert.worker.ts', import.meta.url), { type: 'module' });
      worker.onerror = () =>
        finish(
          new Error('Lokalni pretvornik geometrije ni dosegljiv. Preveri prikaz in poskusi znova.'),
        );
      worker.onmessage = (event: MessageEvent<IfcConvertResponse>) => {
        if (finished || event.data?.id !== id) return;
        const result = event.data;
        if (result.type === 'progress') {
          if (Number.isFinite(result.percent))
            onProgress(Math.min(100, Math.max(0, result.percent)));
        } else if (result.type === 'error') finish(new Error(result.message));
        else if (result.type === 'ready') {
          if (
            !(result.bytes instanceof ArrayBuffer) ||
            !result.bytes.byteLength ||
            result.bytes.byteLength > 64 * 1024 * 1024 ||
            result.sourceHash !== sourceHash ||
            !/^[a-f0-9]{64}$/u.test(result.geometryHash) ||
            !/^[a-f0-9]{64}$/u.test(result.innerHash) ||
            !(
              result.archiveMember === null ||
              (typeof result.archiveMember === 'string' && result.archiveMember.length <= 128)
            )
          ) {
            finish(new Error('Geometrija se ne ujema s preverjenim izvirnikom.'));
            return;
          }
          void sha256(result.bytes).then(
            (actual) => {
              if (finished) return;
              if (actual !== result.geometryHash) {
                finish(new Error('Geometrija nima pričakovanega SHA-256.'));
                return;
              }
              finish(undefined, {
                blob: new Blob([result.bytes], { type: 'application/octet-stream' }),
                provenance: {
                  sourceHash,
                  geometryHash: actual,
                  innerHash: result.innerHash,
                  archiveMember: result.archiveMember,
                  converter: 'fragments-3.6.0/web-ifc-0.0.77',
                  coordinateMode: 'recentered',
                  circleSegments: 12,
                  quantitativeUse: false,
                },
              });
            },
            (error) => finish(error),
          );
        }
      };
      const request: IfcConvertRequest = {
        id,
        bytes,
        sourceHash,
        schema,
        wasmPath: `${window.location.origin}/viewer-assets/web-ifc/0.0.77/`,
      };
      worker.postMessage(request, [bytes]);
    } catch (error) {
      finish(error);
    }
  });
}
