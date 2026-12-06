import type { Base } from '@building-carbon/contracts';
import { epdDecimal, epdLines, epdMethodMatches } from './epdProposal.ts';
import type { EpdProposal, EpdTextItem, EpdTextPage } from './epdProposal.ts';
import type { OcrObservation } from './epdOcr.ts';

type Issue = NonNullable<EpdProposal['review']>['issues'][number];
type Condition = NonNullable<EpdProposal['review']>['conditions'][number];
const normal = (s: string) =>
  s
    .normalize('NFKC')
    .replace(/[‐‑–—−\u00ad]/gu, '-')
    .replace(/Α/gu, 'A')
    .replace(/\s+/gu, ' ')
    .trim();
const issue = (code: string, field: string, message: string, permanent = false): Issue => ({
  code,
  field,
  message,
  blocking: true,
  ...(permanent ? { permanent } : {}),
});
const unique = (s: readonly string[]) => [...new Set(s.filter(Boolean))];
const datePattern =
  '(?:\\d{4}\\s*-\\s*\\d{2}\\s*-\\s*\\d{2}|\\d{2}\\s*\\.\\s*\\d{2}\\s*\\.\\s*\\d{4})';
function isoDate(s: string): string {
  const raw = s.replace(/\s/gu, '');
  const value = /^\d{2}\.\d{2}\.\d{4}$/u.test(raw)
    ? raw.slice(6) + '-' + raw.slice(3, 5) + '-' + raw.slice(0, 2)
    : raw;
  const date = new Date(value + 'T00:00:00Z');
  return /^\d{4}-\d{2}-\d{2}$/u.test(value) &&
    Number.isFinite(date.getTime()) &&
    date.toISOString().slice(0, 10) === value
    ? value
    : '';
}
export function epdMetadata(pages: readonly EpdTextPage[]) {
  if (!pages.length || pages.length > 40 || pages.some((p) => p.items.length > 20000))
    throw new Error('EPD_METADATA_BOUND');
  const rows = pages.map(epdLines);
  const texts = rows.map((rs) => normal(rs.map((r) => r.text).join('\n')));
  const flows = pages.map((p) => normal(p.items.map((i) => i.text).join(' ')));
  const cover = texts[0];
  const all = texts.join('\n');
  if (all.length > 2_000_000) throw new Error('EPD_METADATA_BOUND');
  const ids = unique(
    [
      ...cover.matchAll(
        /\b(?:EPD\s*-\s*IES\s*-\s*\d+(?:\s*:\s*\d+)?|HUB\s*-\s*\d+|NEPD\s*-\s*[\dA-Z]+(?:\s*-\s*[\dA-Z]+)+|EPD\s*-\s*[A-Z]{2,8}\s*-\s*\d+[A-Z0-9]*(?:\s*-\s*[A-Z0-9]+)+)/gu,
      ),
    ].map((m) => m[0].replace(/\s*([:-])\s*/gu, '$1')),
  );
  const documentId = ids.length === 1 ? ids[0] : '';
  const operator = /EPD\s+Hub/iu.test(all)
    ? 'https://www.epdhub.com'
    : /EPD-Norge|Norwegian EPD|EPD Norway/iu.test(all)
      ? 'https://www.epd-norge.no'
      : /Institut Bauen und Umwelt|ibu-epd\.com/iu.test(all)
        ? 'https://www.ibu-epd.com'
        : /EPD International AB|environdec\.com/iu.test(all)
          ? 'https://www.environdec.com'
          : '';
  const dates = (label: string) =>
    unique(
      [...texts.slice(0, 3), ...flows.slice(0, 3)].flatMap((text) =>
        [
          ...text.matchAll(new RegExp('(?:' + label + ')\\s*:?\\s*(' + datePattern + ')', 'giu')),
        ].map((m) => isoDate(m[1])),
      ),
    );
  const starts = dates('Published on|Publication date|Issue date');
  const ends = dates('Valid until|Valid to');
  const revisions = dates('last updated on|Version date|Revision date');
  const unitPattern =
    /declared unit(?!\s+mass)(?:\s+VP\s*-\s*\d+)?\s*[:/]?\s*(?:is\s+|of\s+)?(?:(one\s*\(1\)\s+cubic\s+met(?:er|re)\s*\(m\s*3\s*\))|(\d+(?:[.,]\d+)?)\s*(kg|m\s*[23]|t)\b)/giu;
  const basisEvidence: string[] = [];
  const bases = unique(
    [...texts, ...flows].flatMap((text) =>
      [...text.matchAll(unitPattern)]
        .filter(
          (m) =>
            !/\b(?:mass|weight)\b[^.;]{0,100}$/iu.test(
              text.slice(Math.max(0, m.index! - 100), m.index),
            ),
        )
        .map((m) => {
          basisEvidence.push(m[0]);
          return m[1] ? '1|m3' : epdDecimal(m[2]) + '|' + m[3].replace(/\s/gu, '');
        }),
    ),
  );
  const [basisQuantity = '', basisUnit = ''] = bases.length === 1 ? bases[0].split('|') : [];
  const pcr = unique(
    rows
      .flatMap((rs) =>
        rs
          .filter((r) => /(?:\bPCR\b|product category rules|Solid wood products)/iu.test(r.text))
          .map((r) => r.text),
      )
      .filter((s) => /version|\d{4}|solid wood products/iu.test(s)),
  ).slice(0, 12);
  const coverRows = rows[0].map((r) => r.text);
  const labelled = flows[0].match(
    /Product name\s*:?\s*(.{3,180}?)(?=Manufacturer|The Norwegian|Declaration number|$)/iu,
  )?.[1];
  const titleRows = coverRows.filter(
    (s) =>
      !/environmental|^declaration$|^of multiple products|^Product$|accordance|^as per|^from$|^®$|owner|publisher|programme|program |declaration number|registration|EPD|valid |issue date|publication|^published|^version date|https?:|www\.|created with|ISO\s*\d|^\d+$/iu.test(
        s,
      ),
  );
  const name = labelled?.trim() || titleRows[0] || '';
  const conditions: Condition[] = [];
  const definitions: [string, RegExp][] = [
    ['thermal_resistance', /thermal resistance|R-value|\bR\s*=\s*\d/iu],
    [
      'reference_density',
      /density of reference product|average density|raw density|density of \d/iu,
    ],
    [
      'reference_thickness',
      /thickness of reference product|reference product is.{0,40}thick|notional thickness|thickness.{0,15}\d/iu,
    ],
    ['wood_moisture', /moisture (?:at delivery|of|content)/iu],
  ];
  for (const [id, pattern] of definitions) {
    const quotes = unique(
      rows.slice(0, 9).flatMap((rs, pi) =>
        rs.flatMap((r, ri) =>
          pattern.test(r.text)
            ? [
                `PDF ${pages[pi].index + 1}: ` +
                  rs
                    .slice(ri, ri + 2)
                    .map((x) => x.text)
                    .join(' '),
              ]
            : [],
        ),
      ),
    ).slice(0, 6);
    if (quotes.length) conditions.push({ id, value: quotes.join('\n') });
  }
  const groups =
    /multiple products|representative product|average all production|industry average/iu.test(
      texts.slice(0, 3).join(' '),
    );
  return {
    documentId,
    operator,
    name,
    validFrom: starts.length === 1 ? starts[0] : '',
    validUntil: ends.length === 1 ? ends[0] : '',
    declarationVersion: revisions.length === 1 ? revisions[0] : '',
    basisQuantity,
    basisUnit,
    bases,
    basisEvidence: unique(basisEvidence),
    pcr,
    conditions,
    groups,
    cover,
    texts,
    flows,
    rows,
  };
}

export type NativeEpdCell = Readonly<{
  rawValue: string;
  value: string;
  item: EpdTextItem;
  context: string;
}>;
const grossNetPattern = /^(-?\d+(?:[.,]\d+)?)\s*\((-?\d+(?:[.,]\d+)?)\)\s*\*$/u;
const numericText = (item: EpdTextItem) => item.numericGlyph?.text ?? item.text;
/** Bind the labelled GWP row to the explicit aggregate header; never search a PDF for a matching number. */
export function nativeEpdCells(page: EpdTextPage, observation?: OcrObservation): NativeEpdCell[] {
  if (page.rotate !== 0 || page.userUnit !== 1 || page.view.length !== 4) return [];
  const [left, bottom, right, top] = page.view;
  const inside = (item: EpdTextItem) => {
    if (!observation) return true;
    const x = ((item.x + item.width / 2 - left) / (right - left)) * observation.imageWidth;
    const y = ((top - item.y) / (top - bottom)) * observation.imageHeight;
    const b = observation.box;
    return x >= b.x && x <= b.x + b.width && y >= b.y && y <= b.y + b.height;
  };
  const rows = epdLines({ ...page, items: page.items.filter(inside) });
  const headerNodes = (items: readonly EpdTextItem[]) => {
    const nodes: { label: string; center: number }[] = [];
    for (let index = 0; index < items.length; index++) {
      let consumed = 0;
      for (let length = Math.min(3, items.length - index); length >= 1; length--) {
        const group = items.slice(index, index + length);
        if (group.some((x, i) => i && x.x - group[i - 1].x - group[i - 1].width > 10)) continue;
        const label = normal(group.map((i) => i.text).join(' '));
        if (/^(?:A1\s*-\s*(?:A)?3|A[1-5]|B[1-7]|C[1-4]|D)$/u.test(label)) {
          const x = group[0].x,
            end = group.at(-1)!;
          nodes.push({ label, center: (x + end.x + end.width) / 2 });
          consumed = length;
          break;
        }
      }
      if (consumed) index += consumed - 1;
    }
    return nodes;
  };
  const result: NativeEpdCell[] = [];
  for (const labelRow of rows) {
    if (
      !/^(?:GWP\s*[-_]?\s*(?:total|tot)(?:[^a-z]|$)|Global\s*Warming\s*Potential\s*total)/iu.test(
        normal(labelRow.text),
      )
    )
      continue;
    const kgCo2 = rows
      .filter((r) => Math.abs(r.y - labelRow.y) < 22)
      .flatMap((r) => r.items)
      .filter((i) => /^kg\s*CO/iu.test(normal(i.text)))
      .some(
        (anchor) =>
          /^kg\s*CO\s*2(?:\s|[-.e]|$)/iu.test(normal(anchor.text)) ||
          page.items.some(
            (i) =>
              /^2(?:\s*(?:e|eq)\.?)?$/iu.test(normal(i.text)) &&
              i.x >= anchor.x &&
              i.x <= anchor.x + anchor.width + 9 &&
              Math.abs(i.y - anchor.y) < 8,
          ),
      );
    if (!kgCo2) continue;
    const headers = rows
      .filter((r) => r.y > labelRow.y && r.y - labelRow.y < 110)
      .map((row) => ({ row, nodes: headerNodes(row.items) }))
      .filter((h) => h.nodes.some((n) => /^A1\s*-\s*(?:A)?3$/u.test(n.label)));
    headers.sort((a, b) => a.row.y - b.row.y);
    if (!headers.length) continue;
    const header = headers[0];
    const aggregate = header.nodes.filter((n) => /^A1\s*-\s*(?:A)?3$/u.test(n.label));
    if (aggregate.length !== 1) continue;
    const center = aggregate[0].center;
    const before = header.nodes.filter((n) => n.center < center).at(-1)?.center;
    const after = header.nodes.find((n) => n.center > center)?.center;
    const half = Math.min(
      before === undefined ? 30 : (center - before) / 2,
      after === undefined ? 30 : (after - center) / 2,
    );
    const candidates = rows
      .filter((r) => Math.abs(r.y - labelRow.y) <= 15 && r.y < header.row.y)
      .flatMap((r) => {
        const numeric = r.items.filter((i) => {
          try {
            if (!grossNetPattern.test(normal(i.text))) epdDecimal(normal(numericText(i)));
            return true;
          } catch {
            return false;
          }
        });
        if (numeric.length < 3) return [];
        return numeric
          .filter((i) => Math.abs(i.x + i.width / 2 - center) < half)
          .map((item) => ({ item, row: r }));
      });
    const nearest = candidates.length
      ? Math.min(...candidates.map((c) => Math.abs(c.row.y - labelRow.y)))
      : Infinity;
    const closest = candidates.filter((c) => Math.abs(c.row.y - labelRow.y) <= nearest + 0.8);
    if (closest.length !== 1) continue;
    const { item, row } = closest[0];
    result.push({
      rawValue: numericText(item),
      value: grossNetPattern.test(normal(item.text)) ? '' : epdDecimal(normal(numericText(item))),
      item: item.numericGlyph ? { ...item, width: item.numericGlyph.renderedWidth } : item,
      context: header.row.text + '\n' + labelRow.text + '\n' + row.text,
    });
  }
  return result;
}

/** A linked same-page footnote explains the pair, but does not choose its
 * accounting treatment. Both source numbers must independently match OCR. */
function qualifiedInterpretation(
  page: EpdTextPage,
  native: readonly NativeEpdCell[],
  raw: string,
): NonNullable<EpdProposal['review']>['qualifiedInterpretation'] {
  const ocr = normal(raw).match(grossNetPattern);
  if (!ocr) return undefined;
  const matches = native.filter((n) => {
    const pair = normal(n.rawValue).match(grossNetPattern);
    return (
      pair &&
      epdDecimal(pair[1]) === epdDecimal(ocr[1]) &&
      epdDecimal(pair[2]) === epdDecimal(ocr[2])
    );
  });
  if (matches.length !== 1) return undefined;
  const rows = epdLines(page);
  const notes = rows.flatMap((r, i) =>
    /^\*\s*The (?:first|fi\s+rst) value is the gross value\b/iu.test(r.text)
      ? [
          rows
            .slice(i, i + 3)
            .map((x) => x.text)
            .join(' '),
        ]
      : [],
  );
  if (
    notes.length !== 1 ||
    !/gross value\s*-\s*it includes the impact from the incineration of secondary fuels\./iu.test(
      notes[0],
    ) ||
    !/value in brackets \(net value\) does not include the impact from the incineration of secondary fuels\./iu.test(
      notes[0],
    )
  )
    return undefined;
  const tail = notes[0].match(
    /value in brackets \(net value\) does not include the impact from the incineration of secondary fuels\./iu,
  )!;
  const sourceQuote = notes[0].slice(0, tail.index! + tail[0].length);
  return {
    kind: 'gross_net',
    gross: epdDecimal(ocr[1]),
    net: epdDecimal(ocr[2]),
    sourceQuote,
    pageIndex: page.index,
  };
}

function methodFor(meta: ReturnType<typeof epdMetadata>, page: EpdTextPage) {
  const local = meta.texts.find((_, i) => page.index === i) ?? '';
  const family =
    /EN\s*15804\s*\+\s*A1|EN\s*15804:2012\s*\+\s*A1/iu.test(local) &&
    !/EN\s*15804\s*\+\s*A2/iu.test(local)
      ? 'EN15804+A1'
      : /EN\s*15804(?:\s*:\s*2012)?\s*\+\s*A2/iu.test(meta.cover + ' ' + local)
        ? 'EN15804+A2'
        : '';
  const refs = (text: string) =>
    unique([...text.matchAll(/\bEF\s*(3\.[01])\b/giu)].map((m) => m[1]));
  const localEf = refs(local);
  const ef = localEf.length ? localEf : refs(meta.texts.join(' '));
  const edition = /2019\s*\/\s*AC\s*:\s*2021/u.test(meta.texts.join(' ')) ? '2019/AC:2021' : '';
  return {
    family,
    edition,
    characterizationPackage: ef.length === 1 ? 'EF' : '',
    characterizationRevision: ef.length === 1 ? ef[0] : '',
  };
}

/** Generic drafts preserve uncertainty; only independent source-cell agreement fills the factor value. */
export function generalOcrProposals(
  pages: readonly EpdTextPage[],
  observations: readonly OcrObservation[],
  sourceHash: string,
  today: string,
): EpdProposal[] {
  const meta = epdMetadata(pages);
  const proposals: EpdProposal[] = [];
  for (const o of observations) {
    if (o.sourceHash !== sourceHash || !/^[a-f0-9]{64}$/u.test(o.modelDigest)) continue;
    if (
      ![o.imageWidth, o.imageHeight, o.box.x, o.box.y, o.box.width, o.box.height].every(
        Number.isSafeInteger,
      ) ||
      o.imageWidth <= 0 ||
      o.imageHeight <= 0 ||
      o.imageWidth > 3200 ||
      o.imageHeight > 3200 ||
      o.box.x < 0 ||
      o.box.y < 0 ||
      o.box.width <= 0 ||
      o.box.height <= 0 ||
      o.box.x + o.box.width > o.imageWidth ||
      o.box.y + o.box.height > o.imageHeight
    )
      continue;
    const page = pages.find((p) => p.index === o.pageIndex);
    if (!page || page.rotate !== 0 || page.userUnit !== 1 || page.view.length !== 4) continue;
    const native = nativeEpdCells(page, o);
    const [x0, y0, x1, y1] = page.view;
    const sourceText = page.items
      .filter((i) => {
        const x = ((i.x + i.width / 2 - x0) / (x1 - x0)) * o.imageWidth;
        const y = ((y1 - i.y) / (y1 - y0)) * o.imageHeight;
        return (
          x >= o.box.x && x <= o.box.x + o.box.width && y >= o.box.y && y <= o.box.y + o.box.height
        );
      })
      .map((i) => i.text)
      .join(' ');
    const controls = (
      sourceText.match(/[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f-\u009f]/gu) ?? []
    ).length;
    const damagedEncoding = controls >= 8 && controls / sourceText.length > 0.05;
    const qualified = o.qualifiedCells ?? [];
    for (const cell of [...o.cells, ...qualified]) {
      const numericValue = 'value' in cell && typeof cell.value === 'string' ? cell.value : '';
      const ambiguous = !numericValue;
      if (
        !ambiguous &&
        (('indicator' in cell && cell.indicator !== 'GWP-total') ||
          ('module' in cell && cell.module !== 'A1-A3'))
      )
        continue;
      if (!ambiguous) {
        try {
          if (epdDecimal(normal(cell.rawCell)) !== numericValue) continue;
        } catch {
          continue;
        }
      }
      const matches = ambiguous ? [] : native.filter((n) => n.value === numericValue);
      const componentCheck = o.componentChecks?.find((c) => c.rowIndex === cell.rowIndex);
      const componentConflict = componentCheck?.status === 'inconsistent';
      const interpretation = ambiguous
        ? qualifiedInterpretation(page, native, cell.rawCell)
        : undefined;
      const numeric =
        ambiguous || componentConflict || damagedEncoding
          ? 'ambiguous'
          : matches.length === 1
            ? 'source_checked'
            : 'ocr_only';
      const issues: Issue[] = [];
      if (damagedEncoding)
        issues.push(
          issue(
            'SOURCE_TEXT_ENCODING_DAMAGED',
            'value',
            'Besedilna plast tabele vsebuje poškodovane znake pisave. OCR ne popravi izvirnika; preveri sliko in kakovost deklaracije.',
          ),
        );
      if (componentConflict)
        issues.push(
          issue(
            'GWP_COMPONENT_MISMATCH',
            'value',
            `OCR kaže neskladje med GWP-total in vsoto fossil + biogenic + luluc, tudi ob upoštevanju zaokroževanja: ${JSON.stringify(componentCheck.rawValues)}. Preveri izvirnik; nadomestna vrednost se ne izračuna.`,
          ),
        );
      if (interpretation)
        issues.push(
          issue(
            'GROSS_NET_CHOICE_REQUIRED',
            'sourceValueVariant',
            'Opomba v izvirniku loči bruto vrednost (vključno s sežigom sekundarnih goriv) in neto vrednost (brez tega vpliva). Obe sta preverjeni, izbira ostane ročna.',
          ),
        );
      const numeratorUnit =
        native.length || ('numeratorUnit' in cell && cell.numeratorUnit === 'kgCO2e')
          ? 'kgCO2e'
          : '';
      if (!numeratorUnit)
        issues.push(
          issue(
            'IMPACT_UNIT_UNRESOLVED',
            'numeratorUnit',
            'Enota vpliva kg CO₂e ni neodvisno prepoznana. Ne uporablja se pretvorba ali privzeta enota.',
          ),
        );
      if (!meta.documentId)
        issues.push(
          issue(
            'IDENTITY_UNRESOLVED',
            'documentId',
            'Identiteta deklaracije ni nedvoumna. Preveri naslovnico.',
          ),
        );
      if (!meta.name)
        issues.push(
          issue('PRODUCT_NAME_UNRESOLVED', 'name', 'Izberi točen proizvod iz izvirnika.'),
        );
      if (!meta.operator)
        issues.push(
          issue('PROGRAMME_UNRESOLVED', 'operator', 'Programski operater ni potrjen v izvirniku.'),
        );
      if (!meta.basisUnit)
        issues.push(
          issue(
            'DECLARED_UNIT_UNRESOLVED',
            'basisUnit',
            'Deklarirana količina/enota manjka ali ima več razlag. Gostota se ne uporablja za samodejno pretvorbo.',
          ),
        );
      if (!meta.validFrom || !meta.validUntil)
        issues.push(
          issue(
            'DATES_UNRESOLVED',
            'validUntil',
            'Datumi deklaracije manjkajo ali so v konfliktu.',
          ),
        );
      if (!meta.declarationVersion)
        issues.push(
          issue(
            'DECLARATION_VERSION_REVIEW',
            'declarationVersion',
            'Točno izdajo deklaracije potrdi iz izvirnika; datum objave ni samodejno izdaja.',
          ),
        );
      if (!meta.groups)
        issues.push(
          issue(
            'REPRESENTATIVENESS_REVIEW',
            'representativeness',
            'Reprezentativnost proizvoda/obrata potrdi iz izvirnika.',
          ),
        );
      if (meta.validUntil && meta.validUntil < today)
        issues.push(
          issue(
            'DECLARATION_EXPIRED',
            'validUntil',
            'Deklaracija je potekla. Nov numerični vnos iz tega predloga je onemogočen.',
            true,
          ),
        );
      if (meta.validFrom && meta.validFrom > today)
        issues.push(
          issue('DECLARATION_NOT_YET_VALID', 'validFrom', 'Deklaracija še ne velja.', true),
        );
      if (numeric !== 'source_checked' && !componentConflict && !damagedEncoding)
        issues.push(
          issue(
            ambiguous
              ? 'QUALIFIED_CELL'
              : native.length
                ? 'SOURCE_NUMBER_CONFLICT'
                : 'SOURCE_CELL_UNCONFIRMED',
            'value',
            ambiguous
              ? 'Celica vsebuje več vrednosti ali kvalifikator. Vrednost moraš določiti po pregledu izvirnika.'
              : native.length
                ? 'OCR in besedilna celica se ne ujemata (tudi predznak šteje). Vrednost ostane prazna.'
                : 'OCR-vrednost nima neodvisno potrjene besedilne celice. Potreben je pregled slike; vrednost ostane prazna.',
          ),
        );
      const method = methodFor(meta, page);
      if (!method.family || !method.edition || !method.characterizationRevision)
        issues.push(
          issue(
            'METHOD_UNRESOLVED',
            'method',
            'Izdaja metode ali paket karakterizacije nista izrecno potrjena. EF 3.1 se ne privzame.',
          ),
        );
      if (meta.pcr.length !== 1)
        issues.push(
          issue(
            'PCR_REVIEW_REQUIRED',
            'pcr',
            'PCR in njegovo izdajo potrdi iz izvirnika; različne ali komplementarne navedbe so ohranjene.',
          ),
        );
      if (meta.groups)
        issues.push(
          issue(
            'REPRESENTATIVE_PRODUCT_REVIEW',
            'name',
            'Deklaracija pokriva skupino ali reprezentativni proizvod. Preveri, za kateri proizvod veljajo številke.',
          ),
        );
      if (meta.conditions.length)
        issues.push(
          issue(
            'REFERENCE_CONDITIONS_REVIEW',
            'conditions',
            'Preveri gostoto, debelino, toplotno upornost oziroma vlažnost. Pogoji bodo ohranjeni v referenčni osnovi.',
          ),
        );
      if (
        observations.reduce((n, x) => n + x.cells.length + (x.qualifiedCells?.length ?? 0), 0) > 1
      )
        issues.push(
          issue(
            'SCENARIO_REVIEW_REQUIRED',
            'sourceScenario',
            'Obstaja več tabel, povzetkov ali scenarijev. Scenarij določi izrecno; najnižja vrednost se ne izbere samodejno.',
          ),
        );
      if (!ambiguous && numericValue.startsWith('-'))
        issues.push(
          issue(
            'BIOGENIC_REVIEW',
            'value',
            'Negativni GWP A1–A3 ni dokaz koristi skozi celoten življenjski cikel. Preveri biogeni ogljik in končne faze.',
          ),
        );
      const context = `PDF ${page.index + 1}; table ${o.ocrResultId}; row ${cell.rowIndex}; column ${cell.columnIndex}`;
      const [left, bottom, right, top] = page.view;
      const n = matches[0]?.item;
      const rectangle = n
        ? {
            x: String(n.x - left),
            y: String(top - n.y - n.height),
            width: String(n.width),
            height: String(n.height * 1.25),
          }
        : {
            x: String((o.box.x / o.imageWidth) * (right - left)),
            y: String((o.box.y / o.imageHeight) * (top - bottom)),
            width: String((o.box.width / o.imageWidth) * (right - left)),
            height: String((o.box.height / o.imageHeight) * (top - bottom)),
          };
      const provenance = {
        pipeline: 'general-epd-review-0.2.0',
        source_sha256: sourceHash,
        layout_attempt: o.layoutAttemptId,
        layout_result: o.layoutResultId,
        ocr_attempt: o.ocrAttemptId,
        ocr_result: o.ocrResultId,
        ocr_model: o.model,
        ocr_model_digest: o.modelDigest,
        crop_sha256: o.pngSha256,
        native_values: native.map((n) => n.rawValue),
        native_numeric_glyph_recovery: native.flatMap((n) =>
          n.item.numericGlyph ? [n.item.numericGlyph] : [],
        ),
        source_text_encoding: { suspicious_controls: controls, damaged: damagedEncoding },
        component_check: componentCheck ?? null,
        qualified_interpretation: interpretation ?? null,
        ocr_raw_cell: cell.rawCell,
        issues,
        conditions: meta.conditions,
        declared_unit_evidence: meta.basisEvidence,
        declared_method_evidence: meta.texts
          .filter((s) => /\bEF\s*3\.[01]/iu.test(s))
          .map((s) => s.slice(0, 3000)),
      };
      const value = numeric === 'source_checked' ? numericValue : '';
      proposals.push({
        acquisition: 'ocr',
        rawValue: cell.rawCell,
        methodLabel:
          [method.family, method.characterizationPackage, method.characterizationRevision]
            .filter(Boolean)
            .join(' / ') || 'Metoda zahteva pregled',
        fields: {
          name: meta.name,
          operator: meta.operator,
          documentId: meta.documentId,
          standard:
            method.family === 'EN15804+A2'
              ? 'EN 15804+A2' + (method.edition ? ' ' + method.edition : '')
              : '',
          pcr: meta.pcr.length === 1 ? meta.pcr[0] : '',
          validFrom: meta.validFrom,
          validUntil: meta.validUntil,
          verification: 'unknown',
          representativeness: meta.groups ? 'group_specific' : '',
          declarationVersion: meta.declarationVersion,
          sourceText:
            meta.cover +
            '\n' +
            meta.pcr.join('\n') +
            '\n' +
            (matches[0]?.context ?? '') +
            '\n' +
            JSON.stringify(provenance),
          claim: `${meta.documentId || 'Nepotrjena identiteta'}: kandidat GWP-total A1-A3, izvorni zapis ${cell.rawCell}; deklarirana osnova ${meta.basisQuantity} ${meta.basisUnit}; ${context}.`,
          value,
          basisQuantity: meta.basisQuantity,
          basisUnit: meta.basisUnit,
          numeratorUnit,
          indicator: 'GWP-total',
          sourceScenario: '',
          reason: 'Pregled splošnega predloga iz izvirnega EPD.',
        },
        locator: {
          kind: 'pdf',
          page_index: page.index,
          page_width: String(right - left),
          page_height: String(top - bottom),
          coordinate_origin: 'top_left',
          rotation_degrees: 0,
          box_type: 'crop_box',
          rectangles: [rectangle],
        },
        review: {
          numeric,
          issues,
          declaredMethod: method,
          conditions: meta.conditions,
          context,
          ...(interpretation ? { qualifiedInterpretation: interpretation } : {}),
        },
        warnings: [
          'Status v programu in tehnično primerljivost preveri ločeno.',
          ...issues.map((i) => i.message),
        ],
      });
    }
  }
  return proposals;
}

export function proposalMethodMatches(
  method: Base.MethodReference,
  proposal: EpdProposal,
): boolean {
  if (!proposal.review) return epdMethodMatches(method);
  const m = proposal.review.declaredMethod;
  return (
    !!m.family &&
    !!m.edition &&
    !!m.characterizationRevision &&
    method.family === m.family &&
    method.edition === m.edition &&
    method.characterization_package === m.characterizationPackage &&
    method.characterization_revision === m.characterizationRevision &&
    method.time_horizon_years === '100'
  );
}

export function reviewedReferenceConditions(proposal: EpdProposal, fields: Record<string, string>) {
  const conditions = [...(proposal.review?.conditions ?? [])];
  if (proposal.review?.qualifiedInterpretation) {
    if (!['gross', 'net'].includes(fields.sourceValueVariant))
      throw new Error('Izberi bruto/neto obravnavo.');
    conditions.push({
      id: 'secondary_fuel_incineration',
      value: fields.sourceValueVariant === 'gross' ? 'included (gross)' : 'excluded (net)',
    });
  }
  return conditions;
}

export function validateProposalReview(
  proposal: EpdProposal,
  fields: Record<string, string>,
  method: Base.MethodReference,
) {
  if (!proposal.review) {
    if (!epdMethodMatches(method)) throw new Error('Metoda predloga se ne ujema.');
    return;
  }
  const r = proposal.review;
  const permanent = r.issues.find((i) => i.permanent);
  if (permanent) throw new Error(permanent.message);
  if (r.qualifiedInterpretation) {
    const q = r.qualifiedInterpretation;
    if (
      !['gross', 'net'].includes(fields.sourceValueVariant) ||
      fields.value !== (fields.sourceValueVariant === 'gross' ? q.gross : q.net)
    )
      throw new Error(
        'Izrecno izberi bruto/neto obravnavo in vnesi pripadajočo preverjeno vrednost.',
      );
  }
  if (fields.reviewAcknowledged !== 'yes' || (fields.reviewResolution ?? '').trim().length < 24)
    throw new Error(
      'Izrecno preglej nerešene podatke in zapiši utemeljitev pregleda (najmanj 24 znakov).',
    );
  for (const key of [
    'documentId',
    'name',
    'operator',
    'basisQuantity',
    'basisUnit',
    'numeratorUnit',
    'pcr',
    'validFrom',
    'validUntil',
    'declarationVersion',
    'value',
    'sourceScenario',
    'representativeness',
  ])
    if (!fields[key]?.trim()) throw new Error(`Ročni pregled ni dopolnil polja: ${key}.`);
  for (const key of ['documentId', 'basisQuantity', 'basisUnit', 'validFrom', 'validUntil'])
    if (proposal.fields[key] && fields[key] !== proposal.fields[key])
      throw new Error(
        'Identitete in izrecno deklarirane osnove ni dovoljeno tiho spremeniti ali pretvarjati.',
      );
  const m = r.declaredMethod;
  if (
    (m.family && method.family !== m.family) ||
    (m.edition && method.edition !== m.edition) ||
    (m.characterizationPackage && method.characterization_package !== m.characterizationPackage) ||
    (m.characterizationRevision && method.characterization_revision !== m.characterizationRevision)
  )
    throw new Error('Izbrana metoda nasprotuje izrecni navedbi v izvirniku.');
  if (
    !proposalMethodMatches(method, proposal) &&
    (fields.methodReviewEvidence ?? '').trim().length < 24
  )
    throw new Error(
      'Manjkajočo izdajo metode potrdi z izrecnim navedkom in stranjo iz pregledanega vira.',
    );
  if (
    (r.conditions.length || r.qualifiedInterpretation) &&
    (fields.referenceConditionsReview ?? '').trim().length < 24
  )
    throw new Error('Izrecno potrdi pogoje referenčnega proizvoda in opiši morebitna neskladja.');
  if (
    !isoDate(fields.validFrom) ||
    !isoDate(fields.validUntil) ||
    fields.validFrom > fields.validUntil
  )
    throw new Error('Datumi deklaracije niso veljavni.');
  epdDecimal(fields.value);
}
