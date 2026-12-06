import { IfcImporter } from '@thatopen/fragments';
import { ifcSourceBytes } from './ifcArchive';

export type IfcConvertRequest = {
  id: string;
  bytes: ArrayBuffer;
  sourceHash: string;
  schema: string;
  wasmPath: string;
};
export type IfcConvertResponse =
  | { id: string; type: 'progress'; percent: number }
  | {
      id: string;
      type: 'ready';
      bytes: ArrayBuffer;
      geometryHash: string;
      sourceHash: string;
      innerHash: string;
      archiveMember: string | null;
    }
  | { id: string; type: 'error'; message: string };
const channel = globalThis as unknown as {
  onmessage: ((event: MessageEvent<IfcConvertRequest>) => void) | null;
  postMessage(message: IfcConvertResponse, transfer?: Transferable[]): void;
};
const hash = async (bytes: Uint8Array<ArrayBuffer>) =>
  Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes)), (value) =>
    value.toString(16).padStart(2, '0'),
  ).join('');
let running = false;
channel.onmessage = (event) => {
  if (running) return;
  running = true;
  const request = event.data;
  void (async () => {
    if (
      !request ||
      typeof request.id !== 'string' ||
      !/^[a-f0-9]{64}$/u.test(request.sourceHash) ||
      !['IFC2X3', 'IFC4'].includes(request.schema) ||
      !(request.bytes instanceof ArrayBuffer)
    )
      throw new Error('Neveljaven zahtevek za lokalni prikaz IFC.');
    const origin = globalThis.location.origin;
    const wasm = new URL(request.wasmPath, origin);
    if (
      wasm.origin !== origin ||
      wasm.pathname !== '/viewer-assets/web-ifc/0.0.77/' ||
      wasm.search ||
      wasm.hash
    )
      throw new Error('Pretvornik nima pripetih lokalnih datotek WASM.');
    if ((await hash(new Uint8Array(request.bytes))) !== request.sourceHash)
      throw new Error('Izvirnik IFC nima pričakovanega SHA-256.');
    const source = await ifcSourceBytes(request.bytes);
    const importer = new IfcImporter();
    importer.wasm = { path: wasm.href, absolute: true };
    importer.parseOnce = true;
    importer.webIfcSettings = { COORDINATE_TO_ORIGIN: true, CIRCLE_SEGMENTS: 12 };
    const converted = await importer.process({
      bytes: source.bytes,
      raw: false,
      progressCallback: (progress) =>
        channel.postMessage({
          id: request.id,
          type: 'progress',
          percent: Math.min(100, Math.max(0, Math.round(progress * 100))),
        }),
    });
    if (!converted.length || converted.length > 64 * 1024 * 1024)
      throw new Error('Geometrija presega omejitev prikaza.');
    const bytes = Uint8Array.from(converted);
    channel.postMessage(
      {
        id: request.id,
        type: 'ready',
        bytes: bytes.buffer,
        geometryHash: await hash(bytes),
        sourceHash: request.sourceHash,
        innerHash: await hash(source.bytes),
        archiveMember: source.archiveMember,
      },
      [bytes.buffer],
    );
  })().catch(() => {
    channel.postMessage({
      id: request?.id ?? '',
      type: 'error',
      message:
        'Geometrije tega IFC ni mogoče pripraviti. Izvirnik, metapodatki in količine ostanejo dostopni.',
    });
  });
};
