import type { EpdAiRequest, EpdAiResult } from '../domain/epdAi';
import { groundedOcrProposals, layoutTables, readOcrTable } from '../domain/epdOcr';
import type { OcrObservation } from '../domain/epdOcr';
import type { EpdProposal } from '../domain/epdProposal';
import { abortable } from './artifact';
import { readEpdPages } from './readEpdPdf';

async function png(canvas: HTMLCanvasElement, signal: AbortSignal) {
  const blob = await abortable(
    new Promise<Blob>((resolve, reject) =>
      canvas.toBlob((b) => (b ? resolve(b) : reject(new Error('OCR_RENDER_FAILED'))), 'image/png'),
    ),
    signal,
  );
  const bytes = await blob.arrayBuffer();
  if (bytes.byteLength > 8 * 1024 * 1024) throw new Error('OCR_IMAGE_BOUND');
  const hash = [...new Uint8Array(await crypto.subtle.digest('SHA-256', bytes))]
    .map((b) => b.toString(16).padStart(2, '0'))
    .join('');
  const base64 = await abortable(
    new Promise<string>((resolve, reject) => {
      const reader = new FileReader();
      reader.onload = () => resolve(String(reader.result).split(',')[1]);
      reader.onerror = () => reject(new Error('OCR_IMAGE_READ_FAILED'));
      reader.readAsDataURL(blob);
    }),
    signal,
  );
  return { hash, base64 };
}

function inference(result: EpdAiResult, artifact: { artifact_id: string; content_hash: string }) {
  if (
    result.source_artifact_id !== artifact.artifact_id ||
    result.source_hash !== artifact.content_hash
  )
    throw new Error('OCR_SOURCE_MISMATCH');
  if (result.state !== 'completed_candidate' || !result.inference)
    throw new Error(result.error_code || 'OCR_INFERENCE_FAILED');
  return result.inference;
}

/** All pages and all detected tables; no manual page/box or answer is accepted as input. */
export async function readEpdOcrPdf(
  blob: Blob,
  artifact: { artifact_id: string; content_hash: string },
  model: string,
  call: (request: EpdAiRequest) => Promise<EpdAiResult>,
  signal: AbortSignal,
  progress: (message: string) => void,
): Promise<{
  observations: OcrObservation[];
  proposals: readonly EpdProposal[];
  reviewReason: string;
  pageCount: number;
}> {
  const observations: OcrObservation[] = [];
  let tableCount = 0;
  const request = (
    mode: 'table_layout' | 'table_ocr',
    image: string,
    region: unknown,
  ): EpdAiRequest => ({
    provider: 'ollama',
    model: mode === 'table_layout' ? 'PP-DocLayoutV3' : model,
    mode,
    artifact_id: artifact.artifact_id,
    source_hash: artifact.content_hash,
    system: '',
    text: 'Table Recognition:',
    schema: null,
    png_base64: image,
    source_region: JSON.stringify(region),
    external_processing_consent: false,
    permission_reason: '',
  });
  const pages = await readEpdPages(blob, signal, async (page, textPage, total) => {
    progress(`Zaznavam tabele: stran ${textPage.index + 1}/${total}.`);
    const initial = page.getViewport({ scale: 1 });
    const viewport = page.getViewport({ scale: 3000 / Math.max(initial.width, initial.height) });
    const canvas = document.createElement('canvas');
    canvas.width = Math.ceil(viewport.width);
    canvas.height = Math.ceil(viewport.height);
    const context = canvas.getContext('2d');
    if (!context) throw new Error('OCR_CANVAS_UNAVAILABLE');
    const render = page.render({ canvas, canvasContext: context, viewport, background: 'white' });
    const cancel = () => render.cancel();
    signal.addEventListener('abort', cancel, { once: true });
    try {
      await abortable(render.promise, signal);
      const full = await png(canvas, signal);
      const layout = await call(
        request('table_layout', full.base64, {
          page_index: textPage.index,
          image_width: canvas.width,
          image_height: canvas.height,
          png_sha256: full.hash,
          region: 'full_page',
        }),
      );
      const boxes = layoutTables(
        inference(layout, artifact).text,
        canvas.width,
        canvas.height,
        full.hash,
      );
      tableCount += boxes.length;
      if (tableCount > 80) throw new Error('OCR_DOCUMENT_TABLE_BOUND');
      for (const [index, box] of boxes.entries()) {
        signal.throwIfAborted();
        progress(
          `Berem tabelo ${index + 1}/${boxes.length}: stran ${textPage.index + 1}/${total}.`,
        );
        const crop = document.createElement('canvas');
        crop.width = box.width;
        crop.height = box.height;
        const cropContext = crop.getContext('2d');
        if (!cropContext) throw new Error('OCR_CANVAS_UNAVAILABLE');
        cropContext.drawImage(
          canvas,
          box.x,
          box.y,
          box.width,
          box.height,
          0,
          0,
          box.width,
          box.height,
        );
        try {
          const image = await png(crop, signal);
          const result = await call(
            request('table_ocr', image.base64, {
              page_index: textPage.index,
              image_width: canvas.width,
              image_height: canvas.height,
              box,
              png_sha256: image.hash,
              layout_result_id: layout.id,
            }),
          );
          const output = inference(result, artifact);
          if (
            output.actual_model !== model ||
            !/^[a-f0-9]{64}$/u.test(output.preflight_local_model_digest ?? '')
          )
            throw new Error('OCR_LOCAL_MODEL_PROOF_MISSING');
          let parsed: ReturnType<typeof readOcrTable>;
          try {
            parsed = readOcrTable(output.text);
          } catch {
            parsed = {
              cells: [],
              issues: ['OCR_TABLE_PROTOCOL_INVALID'],
              rows: [],
              qualifiedCells: [],
              componentChecks: [],
            };
          }
          observations.push({
            pageIndex: textPage.index,
            imageWidth: canvas.width,
            imageHeight: canvas.height,
            box,
            layoutAttemptId: layout.attempt_id,
            layoutResultId: layout.id,
            ocrAttemptId: result.attempt_id,
            ocrResultId: result.id,
            model: output.actual_model,
            modelDigest: output.preflight_local_model_digest!,
            pngSha256: image.hash,
            sourceHash: artifact.content_hash,
            cells: parsed.cells,
            issues: parsed.issues,
            qualifiedCells: parsed.qualifiedCells,
            componentChecks: parsed.componentChecks,
          });
        } finally {
          crop.width = crop.height = 0;
        }
      }
    } finally {
      signal.removeEventListener('abort', cancel);
      canvas.width = canvas.height = 0;
    }
  });
  let proposals: readonly EpdProposal[] = [],
    reviewReason = '';
  try {
    proposals = groundedOcrProposals(
      pages,
      observations,
      artifact.content_hash,
      new Date().toISOString().slice(0, 10),
    );
  } catch (e) {
    reviewReason = e instanceof Error ? e.message : 'OCR_METADATA_REVIEW_REQUIRED';
  }
  if (!proposals.length && !reviewReason)
    reviewReason = 'OCR ni potrdil ene neodvisne izvorne celice. Prenos v katalog ni omogočen.';
  return { observations, proposals, reviewReason, pageCount: pages.length };
}
