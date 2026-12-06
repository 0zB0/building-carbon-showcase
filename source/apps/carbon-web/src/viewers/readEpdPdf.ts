import { getDocument, PDFWorker, OPS } from 'pdfjs-dist';
import type { PDFPageProxy } from 'pdfjs-dist';
import pdfWorkerUrl from 'pdfjs-dist/build/pdf.worker.min.mjs?url';
import { abortable } from './artifact';
import { proposeEpd } from '../domain/epdProposal';
import type { EpdTextPage, EpdTextItem } from '../domain/epdProposal';
import { recoverNumericGlyphs } from '../domain/epdGlyphs';

/** Only the already authenticated, SHA-verified original is accepted; no URL/provider fetch. */
export async function readEpdPages(
  blob: Blob,
  signal: AbortSignal,
  visit?: (page: PDFPageProxy, text: EpdTextPage, total: number) => Promise<void>,
) {
  if (blob.size > 16 * 1024 * 1024) throw new Error('EPD presega omejitev 16 MiB.');
  signal.throwIfAborted();
  const bytes = new Uint8Array(await blob.arrayBuffer());
  signal.throwIfAborted();
  const worker = new Worker(pdfWorkerUrl, { type: 'module', name: 'carbon-epd-proposal' });
  const pdfWorker = PDFWorker.create({ port: worker });
  const task = getDocument({
    data: bytes,
    worker: pdfWorker,
    cMapUrl: '/viewer-assets/pdfjs/6.5.438/cmaps/',
    standardFontDataUrl: '/viewer-assets/pdfjs/6.5.438/standard_fonts/',
    wasmUrl: '/viewer-assets/pdfjs/6.5.438/wasm/',
    enableXfa: false,
    useWasm: false,
    useWorkerFetch: true,
    stopAtErrors: true,
    disableAutoFetch: true,
    disableStream: true,
    disableRange: true,
  });
  const cancel = () => {
    void task.destroy().catch(() => {});
    worker.terminate();
  };
  const workerError = () => cancel();
  signal.addEventListener('abort', cancel, { once: true });
  worker.addEventListener('error', workerError, { once: true });
  task.onPassword = () => cancel();
  try {
    const document = await abortable(task.promise, signal);
    if (document.numPages > 40) throw new Error('Predlog podpira največ 40 strani.');
    const pages: EpdTextPage[] = [];
    for (let index = 0; index < document.numPages; index++) {
      signal.throwIfAborted();
      const page = await abortable(document.getPage(index + 1), signal);
      try {
        const content = await abortable(page.getTextContent(), signal);
        if (content.items.length > 20000)
          throw new Error('Stran presega omejitev besedilnih zapisov.');
        let items: EpdTextItem[] = content.items.flatMap((item) =>
          'str' in item && item.str.trim()
            ? [
                {
                  text: item.str,
                  x: item.transform[4],
                  y: item.transform[5],
                  width: item.width,
                  height: item.height,
                  fontName: item.fontName,
                },
              ]
            : [],
        );
        if (
          page.rotate === 0 &&
          page.userUnit === 1 &&
          items.some((i) => /GWP|Warming Potential/iu.test(i.text))
        ) {
          const operators = await abortable(page.getOperatorList(), signal);
          items = recoverNumericGlyphs(items, operators, OPS);
        }
        const textPage: EpdTextPage = {
          index,
          view: page.view,
          rotate: page.rotate,
          userUnit: page.userUnit,
          items,
        };
        pages.push(textPage);
        if (visit) await visit(page, textPage, document.numPages);
      } finally {
        page.cleanup();
      }
    }
    return pages;
  } finally {
    signal.removeEventListener('abort', cancel);
    worker.removeEventListener('error', workerError);
    await task.destroy().catch(() => {});
    pdfWorker.destroy();
    worker.terminate();
  }
}

export async function readEpdPdf(blob: Blob, signal: AbortSignal) {
  return proposeEpd(await readEpdPages(blob, signal), new Date().toISOString().slice(0, 10));
}
