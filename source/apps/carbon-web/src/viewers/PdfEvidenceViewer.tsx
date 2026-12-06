import { t, useLocale } from '../i18n';
import { useEffect, useId, useRef, useState } from 'react';
import type { PointerEvent } from 'react';
import type { Base } from '@building-carbon/contracts';
import { AnnotationMode, getDocument, PDFWorker } from 'pdfjs-dist';
import type {
  PDFDocumentLoadingTask,
  PDFDocumentProxy,
  PDFPageProxy,
  RenderTask,
} from 'pdfjs-dist/types/src/display/api';
import type { PageViewport } from 'pdfjs-dist';
import pdfWorkerUrl from 'pdfjs-dist/build/pdf.worker.min.mjs?url';
import { Busy, Button, ErrorNotice, Field, JsonDetails, Notice } from '../components/ui';
import {
  abortable,
  cancelled,
  PDF_MAX_BYTES,
  transferLabel,
  useArtifact,
  VIEWER_TIMEOUT_MS,
} from './artifact';
import { anchorRectangles, regionFromViewport } from './pdfCoordinates';
import type { PdfLocator } from './pdfCoordinates';

const ASSETS = '/viewer-assets/pdfjs/6.5.438/';
const MAX_PIXELS = 12_000_000;
export type PdfArtifact = Pick<
  Base.DatasetArtifactRef,
  'artifact_id' | 'content_hash' | 'media_type' | 'redistribution'
>;
export type PdfRegionDraft = Readonly<{ artifact: PdfArtifact; locator: PdfLocator }>;

export default function PdfEvidenceViewer({
  artifact,
  locator,
  onClose,
  onRegionSelected,
}: {
  artifact: PdfArtifact;
  locator?: PdfLocator;
  onClose: () => void;
  onRegionSelected?: (draft: PdfRegionDraft) => void;
}) {
  useLocale();
  const source = useArtifact(artifact, PDF_MAX_BYTES);
  const [document, setDocument] = useState<PDFDocumentProxy | null>(null),
    [error, setError] = useState<unknown>(null);
  const [pageNumber, setPageNumber] = useState((locator?.page_index ?? 0) + 1),
    [zoom, setZoom] = useState(1),
    [turn, setTurn] = useState(0);
  const [rendering, setRendering] = useState(false),
    [text, setText] = useState('');
  const [rendered, setRendered] = useState<{ page: PDFPageProxy; viewport: PageViewport } | null>(
    null,
  );
  const [draft, setDraft] = useState<PdfLocator | null>(null),
    [selecting, setSelecting] = useState(false);
  const [coordinateValues, setCoordinateValues] = useState({
    x: '0',
    y: '0',
    width: '10',
    height: '10',
  });
  const [drag, setDrag] = useState<{ start: number[]; end: number[] } | null>(null);
  const canvas = useRef<HTMLCanvasElement>(null),
    scroll = useRef<HTMLDivElement>(null),
    id = useId();

  useEffect(() => {
    setPageNumber((locator?.page_index ?? 0) + 1);
    setDraft(null);
    setTurn(0);
  }, [artifact.artifact_id, locator]);
  useEffect(() => {
    if (!source.blob) return;
    const controller = new AbortController();
    const timeout = window.setTimeout(
      () => controller.abort(new DOMException('Čas za odpiranje PDF je potekel.', 'TimeoutError')),
      VIEWER_TIMEOUT_MS,
    );
    let worker: Worker | undefined,
      pdfWorker: PDFWorker | undefined,
      task: PDFDocumentLoadingTask | undefined;
    setError(null);
    setDocument(null);
    void (async () => {
      const bytes = new Uint8Array(await source.blob!.arrayBuffer());
      controller.signal.throwIfAborted();
      if (
        !new TextDecoder('ascii')
          .decode(bytes.subarray(0, Math.min(bytes.length, 1024)))
          .includes('%PDF-')
      )
        throw new Error('Vsebina artefakta ni PDF. Vrsta datoteke ni bila določena samo po imenu.');
      worker = new Worker(pdfWorkerUrl, { type: 'module', name: 'carbon-pdf' });
      worker.addEventListener(
        'error',
        () =>
          controller.abort(new Error('PDF worker se ni naložil. Preveri lokalna sredstva in CSP.')),
        { once: true },
      );
      pdfWorker = PDFWorker.create({ port: worker });
      task = getDocument({
        data: bytes,
        worker: pdfWorker,
        cMapUrl: ASSETS + 'cmaps/',
        standardFontDataUrl: ASSETS + 'standard_fonts/',
        wasmUrl: ASSETS + 'wasm/',
        iccUrl: ASSETS + 'iccs/',
        enableXfa: false,
        useWasm: false,
        useWorkerFetch: true,
        stopAtErrors: true,
        maxImageSize: MAX_PIXELS,
        canvasMaxAreaInBytes: MAX_PIXELS * 4,
        disableWorkerRendering: true,
        disableAutoFetch: true,
        disableStream: true,
        disableRange: true,
      });
      task.onPassword = () => {
        controller.abort(
          new Error('PDF je zaščiten z geslom. Ta pregledovalnik ne odpira zaščitenih virov.'),
        );
      };
      const pdf = await abortable(task.promise, controller.signal);
      controller.signal.throwIfAborted();
      if (pdf.numPages > 20_000)
        throw new Error('Število strani presega omejitev pregledovalnika.');
      setDocument(pdf);
    })()
      .catch((failure) => {
        if (!cancelled(failure)) setError(failure);
        if (!controller.signal.aborted) controller.abort();
        void task?.destroy().catch(() => {});
        pdfWorker?.destroy();
        worker?.terminate();
      })
      .finally(() => window.clearTimeout(timeout));
    return () => {
      window.clearTimeout(timeout);
      controller.abort();
      void task?.destroy().catch(() => {});
      pdfWorker?.destroy();
      worker?.terminate();
    };
  }, [source.blob]);

  useEffect(() => {
    if (!document || !canvas.current) return;
    const controller = new AbortController();
    let render: RenderTask | undefined, page: PDFPageProxy | undefined;
    const timeout = window.setTimeout(
      () => controller.abort(new DOMException('Čas za izris strani je potekel.', 'TimeoutError')),
      VIEWER_TIMEOUT_MS,
    );
    setRendering(true);
    setRendered(null);
    setText('');
    setDraft(null);
    setError(null);
    void (async () => {
      if (pageNumber < 1 || pageNumber > document.numPages)
        throw new Error('Dokazna stran ne obstaja v pripetem PDF.');
      page = await abortable(document.getPage(pageNumber), controller.signal);
      const rotation = (page.rotate + turn) % 360;
      const basic = page.getViewport({ scale: 1, rotation });
      const available = Math.max(220, (scroll.current?.clientWidth ?? 800) - 32);
      const viewport = page.getViewport({
        scale: Math.min(2, available / basic.width) * zoom,
        rotation,
      });
      const pixelRatio = Math.min(window.devicePixelRatio || 1, 2);
      const width = Math.ceil(viewport.width * pixelRatio),
        height = Math.ceil(viewport.height * pixelRatio);
      if (
        ![width, height].every((n) => Number.isFinite(n) && n > 0 && n <= 8192) ||
        width * height > MAX_PIXELS
      )
        throw new Error('Stran presega varno velikost platna. Zmanjšaj povečavo.');
      const target = canvas.current!;
      target.width = width;
      target.height = height;
      target.style.width = `${viewport.width}px`;
      target.style.height = `${viewport.height}px`;
      render = page.render({
        canvas: target,
        viewport,
        transform: pixelRatio === 1 ? undefined : [pixelRatio, 0, 0, pixelRatio, 0, 0],
        annotationMode: AnnotationMode.DISABLE,
      });
      await abortable(render.promise, controller.signal);
      const content = await abortable(page.getTextContent(), controller.signal);
      controller.signal.throwIfAborted();
      setText(
        content.items
          .flatMap((item) => ('str' in item ? [item.str + (item.hasEOL ? '\n' : ' ')] : []))
          .join('')
          .slice(0, 100_000),
      );
      setRendered({ page, viewport });
      setRendering(false);
    })()
      .catch((failure) => {
        if (
          !cancelled(failure) &&
          !(failure instanceof Error && failure.name === 'RenderingCancelledException')
        ) {
          setError(failure);
          setRendering(false);
        }
        render?.cancel();
      })
      .finally(() => window.clearTimeout(timeout));
    return () => {
      window.clearTimeout(timeout);
      controller.abort();
      render?.cancel();
      // Wait for cancellation before releasing the page's render resources.
      void (render?.promise ?? Promise.resolve()).catch(() => {}).then(() => page?.cleanup());
      if (canvas.current) {
        canvas.current.width = 0;
        canvas.current.height = 0;
      }
    };
  }, [document, pageNumber, zoom, turn]);

  let rectangles: ReturnType<typeof anchorRectangles> = [],
    anchorError: string | null = null;
  const currentLocator = draft ?? (locator?.page_index === pageNumber - 1 ? locator : null);
  if (rendered && currentLocator) {
    try {
      rectangles = anchorRectangles(currentLocator, rendered.page, rendered.viewport);
    } catch (failure) {
      anchorError = failure instanceof Error ? failure.message : 'Lokator ni razrešen.';
    }
  }
  function position(event: PointerEvent<HTMLDivElement>) {
    const bounds = event.currentTarget.getBoundingClientRect();
    return [
      Math.max(0, Math.min(bounds.width, event.clientX - bounds.left)),
      Math.max(0, Math.min(bounds.height, event.clientY - bounds.top)),
    ];
  }
  function selectFromFields() {
    if (!rendered) return;
    try {
      const width = rendered.page.view[2] - rendered.page.view[0],
        height = rendered.page.view[3] - rendered.page.view[1];
      const candidate: PdfLocator = {
        kind: 'pdf',
        page_index: pageNumber - 1,
        page_width: String(width),
        page_height: String(height),
        coordinate_origin: 'top_left',
        rotation_degrees: rendered.page.rotate as PdfLocator['rotation_degrees'],
        box_type: 'crop_box',
        rectangles: [coordinateValues],
      };
      if (
        !Object.values(coordinateValues).every((value) => /^(?:0|[1-9]\d*)(?:\.\d+)?$/u.test(value))
      )
        throw new Error('Koordinate vnesi kot nenegativne decimalne nize s piko.');
      anchorRectangles(candidate, rendered.page, rendered.viewport);
      setDraft(candidate);
      setError(null);
    } catch (failure) {
      setError(failure);
    }
  }
  const busy = source.loading || (!document && !error && !source.error);
  return (
    <div className="source-viewer" aria-label={t('Pregledovalnik PDF')}>
      <div className="viewer-toolbar">
        <strong>
          {t('Izvirni PDF · ')}
          {source.blob ? t('preverjen SHA-256') : t('preverjanje vira')}
        </strong>
        <Button variant="outline" onClick={onClose}>
          {busy ? t('Prekliči odpiranje PDF') : t('Zapri PDF')}
        </Button>
      </div>
      {source.loading && (
        <Busy>
          {t('Prenašam izvirnik · ')}
          {transferLabel(source.loaded, source.total)}
        </Busy>
      )}
      {!source.loading && busy && <Busy>{t('Odpiram izvirnik …')}</Busy>}
      <ErrorNotice error={source.error ?? error} retry={source.error ? source.retry : undefined} />
      {document && (
        <>
          <div className="viewer-toolbar">
            <Button
              variant="outline"
              disabled={pageNumber <= 1}
              onClick={() => setPageNumber((n) => n - 1)}
            >
              {t('Prejšnja stran')}
            </Button>
            <Field label={t('Stran / {0}', { 0: document.numPages })} name={`${id}-page`}>
              <input
                id={`${id}-page`}
                type="number"
                min="1"
                max={document.numPages}
                value={pageNumber}
                onChange={(event) => {
                  const n = Number(event.target.value);
                  if (Number.isSafeInteger(n) && n >= 1 && n <= document.numPages) setPageNumber(n);
                }}
              />
            </Field>
            <Button
              variant="outline"
              disabled={pageNumber >= document.numPages}
              onClick={() => setPageNumber((n) => n + 1)}
            >
              {t('Naslednja stran')}
            </Button>
            <Button
              variant="outline"
              disabled={zoom <= 0.5}
              onClick={() => setZoom((n) => n - 0.25)}
              aria-label={t('Zmanjšaj PDF')}
            >
              −
            </Button>
            <span>{Math.round(zoom * 100)} %</span>
            <Button
              variant="outline"
              disabled={zoom >= 2}
              onClick={() => setZoom((n) => n + 0.25)}
              aria-label={t('Povečaj PDF')}
            >
              +
            </Button>
            <Button variant="outline" onClick={() => setTurn((n) => (n + 90) % 360)}>
              {t('Zasukaj pogled')}
            </Button>
            {locator && (
              <Button variant="quiet" onClick={() => setPageNumber(locator.page_index + 1)}>
                {t('Pojdi na dokazno stran ')}
                {locator.page_index + 1}
              </Button>
            )}
          </div>
          {rendering && (
            <Busy>
              {t('Rišem stran ')}
              {pageNumber} …
            </Busy>
          )}
          {anchorError && <Notice tone="warning">{anchorError}</Notice>}
          <div className="pdf-scroll" ref={scroll}>
            <div
              className={`pdf-page${selecting ? ' selecting' : ''}`}
              style={
                rendered
                  ? { width: rendered.viewport.width, height: rendered.viewport.height }
                  : undefined
              }
              onPointerDown={(event) => {
                if (!selecting || !rendered || event.button !== 0) return;
                event.currentTarget.setPointerCapture(event.pointerId);
                const start = position(event);
                setDrag({ start, end: start });
              }}
              onPointerMove={(event) => {
                if (drag) setDrag({ ...drag, end: position(event) });
              }}
              onPointerUp={(event) => {
                if (!drag || !rendered) return;
                try {
                  setDraft(
                    regionFromViewport(
                      pageNumber - 1,
                      rendered.page,
                      rendered.viewport,
                      drag.start,
                      position(event),
                    ),
                  );
                  setError(null);
                } catch (failure) {
                  setError(failure);
                }
                setDrag(null);
                setSelecting(false);
              }}
              onPointerCancel={() => {
                setDrag(null);
                setSelecting(false);
              }}
            >
              <canvas
                ref={canvas}
                aria-label={t('PDF, stran {0}. Besedilo je pod prikazom.', { 0: pageNumber })}
              />
              {rectangles.map((rect, index) => (
                <div
                  key={index}
                  className={`pdf-anchor${draft ? ' draft' : ''}`}
                  style={rect}
                  aria-hidden="true"
                />
              ))}
              {drag && (
                <div
                  className="pdf-anchor draft"
                  aria-hidden="true"
                  style={{
                    left: Math.min(drag.start[0], drag.end[0]),
                    top: Math.min(drag.start[1], drag.end[1]),
                    width: Math.abs(drag.start[0] - drag.end[0]),
                    height: Math.abs(drag.start[1] - drag.end[1]),
                  }}
                />
              )}
            </div>
          </div>
          <details className="viewer-text">
            <summary>{t('Besedilo prikazane strani')}</summary>
            <p className="prewrap">
              {text ||
                t('Na strani ni izluščenega besedila. Shranjeni izsek dokazila ostane dostopen.')}
            </p>
          </details>
          <p className="muted">
            {t(
              'Omejitev ogleda: 32 MiB vira in 12 milijonov pik na stran ali sliko. Večje slike so izpuščene; izvirnik je dosegljiv s pooblaščenim prenosom.',
            )}
          </p>
          {onRegionSelected && rendered && (
            <div className="viewer-region">
              <h3>{t('Izberi mesto za nov kandidat dokazila')}</h3>
              <p>
                {t(
                  'Izbor ostane lokalen do shranitve ročnega kataloga. Izvirno dokazilo in njegov pregled se ne spremenita.',
                )}
              </p>
              <Button
                variant="outline"
                onClick={() => {
                  setSelecting(!selecting);
                  setDrag(null);
                }}
                aria-pressed={selecting}
              >
                {selecting ? t('Prekliči risanje območja') : t('Označi območje s kazalcem')}
              </Button>
              <details>
                <summary>{t('Izberi območje s tipkovnico')}</summary>
                <p>{t('Koordinate v PDF točkah, od zgornjega levega kota nezasukane strani.')}</p>
                <div className="viewer-coordinates">
                  {(['x', 'y', 'width', 'height'] as const).map((key) => (
                    <Field
                      key={key}
                      label={{ x: 'Levo', y: 'Zgoraj', width: 'Širina', height: 'Višina' }[key]}
                      name={`${id}-${key}`}
                    >
                      <input
                        id={`${id}-${key}`}
                        inputMode="decimal"
                        value={coordinateValues[key]}
                        onChange={(event) =>
                          setCoordinateValues((old) => ({ ...old, [key]: event.target.value }))
                        }
                      />
                    </Field>
                  ))}
                </div>
                <Button variant="outline" onClick={selectFromFields}>
                  {t('Prikaži vneseno območje')}
                </Button>
              </details>
              {draft && !anchorError && (
                <>
                  <JsonDetails title={t('Lokalni PDF lokator')} value={draft} />
                  <Button onClick={() => onRegionSelected({ artifact, locator: draft })}>
                    {t('Uporabi območje v novem kandidatu')}
                  </Button>
                </>
              )}
            </div>
          )}
        </>
      )}
    </div>
  );
}
