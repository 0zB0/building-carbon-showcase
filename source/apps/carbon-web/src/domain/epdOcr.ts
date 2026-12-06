import { epdDecimal, proposeEpd } from './epdProposal.ts';
import type { EpdProposal, EpdTextPage } from './epdProposal.ts';
import { generalOcrProposals } from './epdReview.ts';
import { checkGwpComponents } from './epdChecks.ts';
import type { GwpComponentCheck } from './epdChecks.ts';

export const LAYOUT_MODEL_SHA = '70bd316b0582769ec968829fd1feb1a6a58b7c941b938327e551b6b12b45c137';
export type TableBox = Readonly<{
  x: number;
  y: number;
  width: number;
  height: number;
  score: string;
}>;
export type OcrCell = Readonly<{
  rawValue: string;
  value: string;
  rawCell: string;
  rowIndex: number;
  columnIndex: number;
  indicator: 'GWP-total';
  module: 'A1-A3';
  numeratorUnit?: 'kgCO2e';
}>;
export type OcrObservation = Readonly<{
  pageIndex: number;
  imageWidth: number;
  imageHeight: number;
  box: TableBox;
  layoutAttemptId: string;
  layoutResultId: string;
  ocrAttemptId: string;
  ocrResultId: string;
  model: string;
  modelDigest: string;
  pngSha256: string;
  sourceHash: string;
  cells: readonly OcrCell[];
  issues: readonly string[];
  componentChecks?: readonly GwpComponentCheck[];
  qualifiedCells?: readonly Readonly<{
    rawCell: string;
    rowIndex: number;
    columnIndex: number;
    numeratorUnit?: 'kgCO2e';
  }>[];
}>;
const clean = (s: string) =>
  s
    .replace(/<[^>]*>/gu, '')
    .replace(/&nbsp;/gu, ' ')
    .replace(/&minus;/gu, '-')
    .replace(/&amp;/gu, '&')
    .normalize('NFKC')
    .replace(/[‐‑–—−]/gu, '-')
    .replace(/Α/gu, 'A')
    .replace(/\s+/gu, ' ')
    .trim();

/** Strict OTSL geometry, not a first-number regex. Qualifiers remain unresolved. */
export function readOcrTable(text: string): {
  cells: OcrCell[];
  issues: string[];
  rows: string[][];
  qualifiedCells: {
    rawCell: string;
    rowIndex: number;
    columnIndex: number;
    numeratorUnit?: 'kgCO2e';
  }[];
  componentChecks: GwpComponentCheck[];
} {
  if (!text || text.length > 200000 || !text.includes('<fcel>') || !text.includes('<nl>'))
    throw new Error('OCR_TABLE_PROTOCOL_INVALID');
  const rows: string[][] = [];
  for (const rawRow of text.split('<nl>')) {
    const row: string[] = [];
    for (const match of rawRow.matchAll(
      /<(fcel|ecel|lcel|ucel|xcel)>(.*?)(?=<(?:fcel|ecel|lcel|ucel|xcel)>|$)/gsu,
    )) {
      const column = row.length;
      row.push(
        match[1] === 'fcel'
          ? clean(match[2])
          : match[1] === 'lcel'
            ? (row.at(-1) ?? '')
            : match[1] === 'ucel'
              ? (rows.at(-1)?.[column] ?? '')
              : '',
      );
    }
    if (row.length > 64 || rows.length > 512) throw new Error('OCR_TABLE_SHAPE_BOUND');
    if (row.length) rows.push(row);
  }
  const cells: OcrCell[] = [],
    issues: string[] = [],
    qualifiedCells: {
      rawCell: string;
      rowIndex: number;
      columnIndex: number;
      numeratorUnit?: 'kgCO2e';
    }[] = [];
  let column: number | undefined;
  for (const [rowIndex, row] of rows.entries()) {
    const columns = row.flatMap((s, i) => (/^A1\s*-\s*(?:A)?3$/u.test(s) ? [i] : []));
    if (columns.length > 1) {
      column = undefined;
      issues.push('OCR_AGGREGATE_COLUMN_AMBIGUOUS');
      continue;
    }
    if (columns.length === 1) {
      column = columns[0];
      continue;
    }
    if (column === undefined) continue;
    const label = row[0]?.toLowerCase() ?? '';
    if (
      !/^(?:gwp\s*[-_]?\s*(?:total|tot|t)(?:[^a-z]|$)|global\s*warming\s*potential[ ,]*(?:\(?total\)?))/u.test(
        label,
      )
    )
      continue;
    const rawCell = row[column];
    const numerator = /^kg\s*CO\s*2\s*[- ]?\s*e(?:q(?:uiv)?)?\.?$/iu.test(row[1] ?? '')
      ? { numeratorUnit: 'kgCO2e' as const }
      : {};
    if (!rawCell) {
      issues.push('OCR_VALUE_MISSING');
      continue;
    }
    try {
      const value = epdDecimal(rawCell);
      cells.push({
        rawValue: rawCell,
        rawCell,
        value,
        rowIndex,
        columnIndex: column,
        indicator: 'GWP-total',
        module: 'A1-A3',
        ...numerator,
      });
    } catch {
      issues.push('OCR_QUALIFIED_OR_AMBIGUOUS_CELL: ' + rawCell);
      if (/^[-+]?\d|^(?:MND|MNR|ND|NR|-|N\/A)$/iu.test(rawCell))
        qualifiedCells.push({ rawCell, rowIndex, columnIndex: column, ...numerator });
    }
  }
  if (!cells.length && !issues.length) issues.push('OCR_TARGET_NOT_FOUND');
  const componentChecks = [...cells, ...qualifiedCells].flatMap((c) => {
    const check = checkGwpComponents(rows, c.rowIndex, c.columnIndex);
    return check ? [check] : [];
  });
  return { cells, issues, rows, qualifiedCells, componentChecks };
}

export function layoutTables(
  text: string,
  width: number,
  height: number,
  imageHash: string,
): TableBox[] {
  const value = JSON.parse(text);
  if (
    value?.model !== 'PP-DocLayoutV3' ||
    value.model_sha256 !== LAYOUT_MODEL_SHA ||
    value.image_sha256 !== imageHash ||
    value.width !== width ||
    value.height !== height ||
    !Array.isArray(value.tables) ||
    value.tables.length > 32
  )
    throw new Error('OCR_LAYOUT_SOURCE_OR_MODEL_MISMATCH');
  return value.tables.map((box: TableBox) => {
    if (
      ![box.x, box.y, box.width, box.height].every(Number.isSafeInteger) ||
      box.x < 0 ||
      box.y < 0 ||
      box.width < 1 ||
      box.height < 1 ||
      box.x + box.width > width ||
      box.y + box.height > height ||
      typeof box.score !== 'string' ||
      !/^(?:0\.\d+|1\.0+)$/u.test(box.score) ||
      !Number.isFinite(Number(box.score)) ||
      Number(box.score) < 0.5 ||
      Number(box.score) > 1
    )
      throw new Error('OCR_LAYOUT_BOX_INVALID');
    return box;
  });
}

/** OCR must agree with independently extracted, eligible source metadata and cell geometry. */
export function groundedOcrProposals(
  pages: readonly EpdTextPage[],
  observations: readonly OcrObservation[],
  sourceHash: string,
  today: string,
): readonly EpdProposal[] {
  let proposals: readonly EpdProposal[];
  try {
    proposals = proposeEpd(pages, today);
  } catch {
    return generalOcrProposals(pages, observations, sourceHash, today);
  }
  return proposals.flatMap((proposal) => {
    const page = pages.find((p) => p.index === proposal.locator.page_index)!;
    const rectangle = proposal.locator.rectangles[0];
    const matches = observations.filter((o) => {
      if (
        o.pageIndex !== page.index ||
        o.sourceHash !== sourceHash ||
        !/^[a-f0-9]{64}$/u.test(o.modelDigest)
      )
        return false;
      const x = (Number(rectangle.x) / (page.view[2] - page.view[0])) * o.imageWidth;
      const y = (Number(rectangle.y) / (page.view[3] - page.view[1])) * o.imageHeight;
      const w = (Number(rectangle.width) / (page.view[2] - page.view[0])) * o.imageWidth;
      const h = (Number(rectangle.height) / (page.view[3] - page.view[1])) * o.imageHeight;
      return (
        x >= o.box.x &&
        y >= o.box.y &&
        x + w <= o.box.x + o.box.width &&
        y + h <= o.box.y + o.box.height &&
        !o.issues.some((s) => s.startsWith('OCR_QUALIFIED') || s.includes('AMBIGUOUS')) &&
        o.cells.length === 1 &&
        o.cells[0].value === proposal.fields.value
      );
    });
    if (matches.length !== 1) return [];
    const o = matches[0];
    if (o.componentChecks?.some((c) => c.status === 'inconsistent'))
      return generalOcrProposals(pages, [o], sourceHash, today);
    return [
      {
        ...proposal,
        acquisition: 'ocr' as const,
        fields: {
          ...proposal.fields,
          sourceText:
            proposal.fields.sourceText +
            '\n' +
            JSON.stringify({
              pipeline: 'automatic-layout-minicpm-ocr-0.1.0',
              source_sha256: sourceHash,
              layout_model_sha256: LAYOUT_MODEL_SHA,
              layout_attempt: o.layoutAttemptId,
              layout_result: o.layoutResultId,
              ocr_model: o.model,
              ocr_model_digest: o.modelDigest,
              ocr_attempt: o.ocrAttemptId,
              ocr_result: o.ocrResultId,
              crop_sha256: o.pngSha256,
              page_index: o.pageIndex,
              table_box: o.box,
              ocr_raw_cell: o.cells[0].rawCell,
            }),
          reason:
            'Pregled predloga OCR iz samodejno zaznane tabele; celica in metapodatki preverjeni proti izvirniku.',
        },
        warnings: [
          'MiniCPM-OCR je prebral samodejno zaznano tabelo. Število se ujema z neodvisno izvorno celico.',
          ...proposal.warnings,
        ],
      },
    ];
  });
}
