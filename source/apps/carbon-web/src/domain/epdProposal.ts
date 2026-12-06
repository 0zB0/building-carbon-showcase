import type { Base } from '@building-carbon/contracts';
import { hubProgrammeValidity } from './epdProgramme.ts';

export type EpdTextItem = Readonly<{
  text: string;
  x: number;
  y: number;
  width: number;
  height: number;
  fontName?: string;
  numericGlyph?: Readonly<{
    text: string;
    rawUnicode: string;
    operatorIndex: number;
    fontName: string;
    originalText: string;
    renderedWidth: number;
  }>;
}>;
export type EpdTextPage = Readonly<{
  index: number;
  view: readonly number[];
  rotate: number;
  userUnit: number;
  items: readonly EpdTextItem[];
}>;
export type EpdProposal = Readonly<{
  acquisition?: 'llm_candidate' | 'parsed' | 'ocr';
  fields: Record<string, string>;
  rawValue: string;
  locator: Extract<Base.SourceLocator, { kind: 'pdf' }>;
  methodLabel: string;
  warnings: readonly string[];
  review?: Readonly<{
    numeric: 'source_checked' | 'ocr_only' | 'ambiguous';
    issues: readonly Readonly<{
      code: string;
      message: string;
      field: string;
      blocking: boolean;
      permanent?: boolean;
    }>[];
    declaredMethod: Readonly<{
      family: string;
      edition: string;
      characterizationPackage: string;
      characterizationRevision: string;
    }>;
    conditions: readonly Readonly<{ id: string; value: string }>[];
    context: string;
    qualifiedInterpretation?: Readonly<{
      kind: 'gross_net';
      gross: string;
      net: string;
      sourceQuote: string;
      pageIndex: number;
    }>;
  }>;
}>;

export function epdMethodMatches(method: Base.MethodReference): boolean {
  return (
    method.family === 'EN15804+A2' &&
    method.edition === '2019/AC:2021' &&
    method.characterization_package === 'EF' &&
    method.characterization_revision === '3.1' &&
    method.time_horizon_years === '100'
  );
}

/** Eligibility for a reviewer choice, never an approval of the source. */
export function epdProgrammeEvidenceMatches(
  evidence: Base.Evidence,
  documentId: string,
  fields?: Record<string, string>,
): boolean {
  if (fields && hubProgrammeValidity(evidence, fields, new Date().toISOString().slice(0, 10)))
    return true;
  const match = documentId.match(/^EPD-IES-(\d+)(?::\d+)?$/u);
  if (!match || evidence.locator.kind !== 'web_excerpt') return false;
  try {
    const url = new URL(evidence.locator.url);
    return (
      url.protocol === 'https:' &&
      ['www.environdec.com', 'environdec.com'].includes(url.hostname) &&
      url.pathname === `/library/epd${Number(match[1])}` &&
      evidence.source_text.includes(documentId) &&
      /\bStatus\s+Valid\b/u.test(evidence.source_text)
    );
  } catch {
    return false;
  }
}

const clean = (s: string) =>
  s
    .normalize('NFKC')
    .replace(/[‐‑–−]/gu, '-')
    .replace(/Α/gu, 'A')
    .replace(/\s+/gu, ' ')
    .trim();

/** Values never round-trip through IEEE-754. Ambiguous thousands separators are refused. */
export function epdDecimal(raw: string): string {
  const m = clean(raw).match(/^(-?)(\d+)(?:[.,](\d+))?(?:E([+-]?\d{1,2}))?$/iu);
  if (!m) throw new Error('Nejasna ali nedeklarirana številčna celica EPD.');
  const digits = m[2] + (m[3] ?? ''),
    point = m[2].length + Number(m[4] ?? 0);
  const value =
    point <= 0
      ? '0.' + '0'.repeat(-point) + digits
      : point >= digits.length
        ? digits + '0'.repeat(point - digits.length)
        : digits.slice(0, point) + '.' + digits.slice(point);
  const [integer, fraction = ''] = value.split('.');
  const canonical =
    integer.replace(/^0+(?=\d)/u, '') +
    (fraction.replace(/0+$/u, '') ? '.' + fraction.replace(/0+$/u, '') : '');
  return /^0(?:\.0*)?$/u.test(canonical) ? '0' : m[1] + canonical;
}

export function epdLines(page: EpdTextPage): { text: string; items: EpdTextItem[]; y: number }[] {
  const rows: { text: string; items: EpdTextItem[]; y: number }[] = [];
  for (const item of [...page.items].sort((a, b) => b.y - a.y || a.x - b.x)) {
    // Items are sorted by descending baseline; only the last row can match.
    let row = rows.at(-1);
    if (row && Math.abs(row.y - item.y) >= 0.8) row = undefined;
    if (!row) {
      row = { text: '', items: [], y: item.y };
      rows.push(row);
    }
    row.items.push(item);
  }
  for (const row of rows) {
    row.items.sort((a, b) => a.x - b.x);
    row.text = clean(
      row.items
        .map((item, index) => {
          const previous = row.items[index - 1];
          return (
            (previous &&
            /\d$/u.test(previous.text) &&
            /^\d/u.test(item.text) &&
            Math.abs(item.x - previous.x - previous.width) < 0.8
              ? ''
              : ' ') + item.text
          );
        })
        .join(''),
    );
  }
  return rows;
}

/** Bounded English EN15804+A2 / EF3.1 concrete-table adapter; no inferred method or default factor. */
export function proposeEpd(pages: readonly EpdTextPage[], today: string): readonly EpdProposal[] {
  if (!pages.length || pages.length > 40 || pages.some((p) => p.items.length > 20000))
    throw new Error('EPD presega omejitev 40 strani oziroma 20.000 besedilnih zapisov na stran.');
  const pageLines = pages.map(epdLines),
    cover = pageLines[0].map((r) => r.text).join('\n');
  const all = pageLines.map((rs) => rs.map((r) => r.text).join('\n')).join('\n');
  const flowText = pages.map((p) => p.items.map((i) => i.text).join(' ')).join('\n');
  if (all.length > 2_000_000) throw new Error('Besedilo EPD presega omejitev.');
  const documentId = cover.match(
    /EPD registration number\s*:?\s*(EPD-IES-\d+(?::\d+)?|S-P-\d+)/iu,
  )?.[1];
  const date = (label: string) =>
    cover.match(new RegExp(label + '\\s*:?\\s*(\\d{4}-\\d{2}-\\d{2})', 'iu'))?.[1];
  const validFrom = date('Publication date'),
    validUntil = date('Valid until');
  const name = pageLines[0].find((r) => /^(?:VELTER.*)?C\d+\/\d+/u.test(r.text))?.text;
  const standard = cover.match(/(?:EN\s+)?15804:2012\+A2:2019(?:\/AC:2021)?/u)?.[0];
  const pcrMatches = [
    ...all.matchAll(
      /PCR 2019:14[^\n]{0,100}?(?:\n[^\n]{0,100}?)?Version\s+(\d+\.\d+(?:\.\d+)?)/giu,
    ),
  ];
  const pcrVersions = [...new Set(pcrMatches.map((m) => m[1]))];
  const pcr = pcrVersions.length === 1 ? pcrVersions[0] : '';
  const basis = flowText.match(
    /declared unit is\s+(?:one\s*\(1\)\s+cubic\s+met(?:er|re)\s*\(m\s*3\s*\)|1\s*m\s*3)/iu,
  )?.[0];
  if (
    !documentId ||
    !validFrom ||
    !validUntil ||
    !name ||
    !standard ||
    !pcrVersions.length ||
    !basis ||
    !all.includes('EPD International AB') ||
    !/EF\s*3\.1/u.test(all) ||
    /EF\s*3\.0/u.test(all)
  )
    throw new Error(
      'Format ni zanesljivo prepoznan. Potrebni so identiteta, datumi, proizvod, PCR, deklarirani 1 m³ in izrecna EF 3.1. Uporabi ročni pregled.',
    );
  if (validFrom > today || validUntil < today)
    throw new Error('Datumi EPD ne dovoljujejo nove uporabe na izbrani datum.');
  const proposals: EpdProposal[] = [];
  pages.forEach((page, pageIndex) => {
    if (page.userUnit !== 1 || page.rotate !== 0 || page.view.length !== 4) return;
    const rows = pageLines[pageIndex];
    for (const row of rows) {
      if (!/^GWP-(?:tot|total)\s+kg CO\s*2 eq\./iu.test(row.text)) continue;
      const headers = rows.filter(
        (r) =>
          r.y > row.y &&
          r.y - row.y < 45 &&
          /\bA1-A3\b/u.test(r.text) &&
          /\bA4\b/u.test(r.text) &&
          /\bA5\b/u.test(r.text),
      );
      if (headers.length !== 1) continue;
      const column = headers[0].items.filter((i) => clean(i.text) === 'A1-A3');
      if (column.length !== 1) continue;
      const center = column[0].x + column[0].width / 2;
      const cells = row.items.filter(
        (i) =>
          Math.abs(i.x + i.width / 2 - center) < 7 &&
          /^-?\d+[.,]\d+E[+-]\d+$/iu.test(clean(i.text)),
      );
      if (cells.length !== 1) continue;
      if (cells[0].numericGlyph)
        throw new Error(
          'Obnovljeni predznak glifa zahteva neodvisno preverjanje OCR in ročni pregled.',
        );
      const cell = cells[0],
        rawValue = cell.text.trim(),
        value = epdDecimal(rawValue);
      const [left, bottom, right, top] = page.view;
      const y = top - row.y - cell.height;
      if (right <= left || top <= bottom || cell.x < left || y < 0 || cell.x + cell.width > right)
        continue;
      const sourceText = [
        cover,
        ...pcrMatches.map((m) => m[0]),
        basis,
        all.match(/[^\n]*EF\s*3\.1[^\n]*/u)![0],
        headers[0].text,
        row.text,
      ].join('\n');
      proposals.push({
        fields: {
          name,
          operator: 'https://www.environdec.com',
          documentId,
          standard,
          pcr: pcr ? `PCR 2019:14 Version ${pcr}` : '',
          validFrom,
          validUntil,
          verification: 'unknown',
          representativeness: /multiple products|average.*product group/iu.test(cover)
            ? 'group_specific'
            : 'product_specific',
          declarationVersion: date('Revision date') ?? validFrom,
          sourceText,
          claim: `${documentId}: GWP-total A1-A3 = ${rawValue} kg CO2 eq. / 1 m3; EF 3.1; PDF stran ${page.index + 1}.`,
          value,
          basisQuantity: '1',
          basisUnit: 'm3',
          numeratorUnit: 'kgCO2e',
          indicator: 'GWP-total',
          sourceScenario: 'declared-A1-A3',
          reason: 'Pregled lokalno izluščenega predloga iz izvirnega EPD PDF.',
        },
        rawValue,
        methodLabel: 'EN 15804+A2 / EF 3.1',
        locator: {
          kind: 'pdf',
          page_index: page.index,
          page_width: String(right - left),
          page_height: String(top - bottom),
          coordinate_origin: 'top_left',
          rotation_degrees: 0,
          box_type: 'crop_box',
          rectangles: [
            {
              x: String(cell.x - left),
              y: String(y),
              width: String(cell.width),
              height: String(cell.height * 1.25),
            },
          ],
        },
        warnings: [
          ...(pcr
            ? []
            : [
                `Besedilna plast vsebuje več izdaj PCR (${pcrVersions.join(', ')}). Preveri vidno stran in izrecno vnesi pravo izdajo.`,
              ]),
          'Predlog potrebuje ločen pregled dokazila in faktorja.',
          'Datum izteka ne dokazuje trenutnega statusa v programu.',
          'Primerjava pokriva proizvodnjo A1–A3. Tehnično ustreznost, obrat in reprezentativnost preveri posebej.',
        ],
      });
    }
  });
  if (!proposals.length)
    throw new Error(
      'Ni nedvoumne celice GWP-total pod stolpcem A1–A3. Ničla ali nadomestni faktor nista bila ustvarjena.',
    );
  return proposals;
}
