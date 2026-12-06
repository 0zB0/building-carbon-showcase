import type { Quantity, TemplateMaterialSchedule } from '@building-carbon/contracts';
import { epdDecimal } from './epdProposal';

export type ScheduleCell = { value: string | number | boolean | null; formula?: string };
export type ScheduleSheet = { name: string; rows: ScheduleCell[][] };
export type ScheduleMapping = {
  format?: 'ifc_layers_v1';
  header: number;
  description: number;
  quantity: number;
  unit: number;
  code: number;
  quantityColumns: number[];
};
export type ScheduleLine = {
  key: string;
  sheet: string;
  row: number;
  quantityCell: string;
  rawQuantity: string;
  rawUnit: string;
  item: TemplateMaterialSchedule.Root;
  issues: string[];
  importable: boolean;
};
const normalize = (s: string) =>
  s
    .normalize('NFD')
    .replace(/[\u0300-\u036f]/gu, '')
    .trim()
    .toLowerCase();
const text = (c: ScheduleCell | undefined) => (c?.value == null ? '' : String(c.value).trim());
export function columnName(index: number): string {
  let s = '';
  for (let n = index + 1; n; n = Math.floor((n - 1) / 26))
    s = String.fromCharCode(65 + ((n - 1) % 26)) + s;
  return s;
}
export function detectScheduleMapping(sheet: ScheduleSheet): ScheduleMapping | null {
  for (let index = 0; index < Math.min(sheet.rows.length, 100); index++) {
    const row = sheet.rows[index].map((c) => normalize(text(c)));
    if (
      [
        'globalid',
        'ifcclass',
        'oznaka',
        'ime',
        'etaza',
        'sloj',
        'material',
        'kategorija',
        'debelina_m',
        'povrsina_m2',
        'prostornina_m3',
        'gostota_kg_m3',
        'masa_kg',
      ].every((name, column) => row[column] === name)
    )
      return {
        format: 'ifc_layers_v1',
        header: index,
        description: 6,
        quantity: 10,
        unit: 10,
        code: 0,
        quantityColumns: [10],
      };
    const description = row.findIndex((v) => ['opis del', 'opis', 'description'].includes(v));
    const unit = row.findIndex((v) => ['em', 'e.m.', 'enota', 'unit'].includes(v));
    const quantityColumns = row.flatMap((v, i) =>
      ['kolicina', 'quantity'].includes(v) ? [i] : [],
    );
    if (description < 0 || unit < 0 || !quantityColumns.length) continue;
    const code = row.findIndex((v) =>
      ['source_item_id', 'oznaka', 'sifra', 'postavka'].includes(v),
    );
    return {
      header: index,
      description,
      unit,
      quantity: quantityColumns[0],
      code: code < 0 ? 0 : code,
      quantityColumns,
    };
  }
  return null;
}
const units: Record<string, TemplateMaterialSchedule.Root['unit']> = {
  kg: 'kg',
  t: 't',
  m: 'm',
  m2: 'm2',
  'm²': 'm2',
  m3: 'm3',
  'm³': 'm3',
  item: 'item',
  kos: 'item',
  kom: 'item',
};
export function materialDescriptionIssues(description: string): string[] {
  const issues: string[] = [];
  const componentTerms = [
    'mineralna volna',
    'folija',
    'parna zapora',
    'ab plošča',
    'ab stena',
    'mavčn',
    'podkonstrukcij',
  ];
  if (
    /komplet/iu.test(description) &&
    componentTerms.filter((v) => description.toLowerCase().includes(v)).length > 1
  )
    issues.push('Sestavljena postavka: potrdi razdelitev materialov in prepreči dvojno štetje.');
  if (/demontaž|odstranitev|rušit/iu.test(description))
    issues.push(
      'Odstranjevanje obstoječega materiala; ne povezuj samodejno s proizvodnjo novega izdelka.',
    );
  return issues;
}
export function scheduleLines(
  sheet: ScheduleSheet,
  mapping: ScheduleMapping,
  filename: string,
  sourceHash: string,
): ScheduleLine[] {
  if (mapping.format === 'ifc_layers_v1')
    return ifcLayerLines(sheet, mapping.header, filename, sourceHash);
  const result: ScheduleLine[] = [];
  const headers = sheet.rows[mapping.header].map((c) => normalize(text(c)));
  const indexOf = (name: string) => headers.indexOf(name);
  for (let index = mapping.header + 1; index < sheet.rows.length; index++) {
    const row = sheet.rows[index];
    const description = text(row[mapping.description]),
      code = text(row[mapping.code]);
    const rawUnit = text(row[mapping.unit]),
      rawQuantity = text(row[mapping.quantity]);
    // Keep unsupported measured items for review; omit headings and unmeasured continuation text.
    if (
      !description ||
      !code ||
      (!rawUnit && !rawQuantity) ||
      /^(skupaj|total|subtotal)\b/iu.test(description)
    )
      continue;
    const key = `${sheet.name}!${index + 1}`;
    const unit = units[rawUnit.toLowerCase().replace(/\.$/u, '')] ?? null;
    const issues: string[] = [];
    let quantity: string | null = null;
    try {
      quantity = epdDecimal(rawQuantity);
      if (quantity.startsWith('-')) {
        quantity = null;
        throw new Error('negative');
      }
    } catch {
      issues.push('Količina manjka ali ni nedvoumna nenegativna številka.');
    }
    if (!unit)
      issues.push(`Enota »${rawUnit || '?'}« ni podprta; potrebna je razdelitev ali ročni vnos.`);
    if (row[mapping.quantity]?.formula)
      issues.push(
        'Količina je shranjen rezultat Excelove formule; preveri jo v izvirniku. Formula se ne izvaja.',
      );
    issues.push(...materialDescriptionIssues(description));
    const sourceId = indexOf('source_item_id') >= 0 ? code : `${sheet.name}:${code}`;
    if (sourceId.length > 300)
      issues.push('Izvorna oznaka je predolga; potreben je ročni pregled.');
    const optionalMeasure = (field: string) => {
      const raw = text(row[indexOf(field)]);
      if (!raw) return null;
      try {
        const value = epdDecimal(raw);
        if (Number(value) <= 0) throw new Error('range');
        return value;
      } catch {
        issues.push(`Neveljavna vrednost ${field}; preveri izvirnik.`);
        return null;
      }
    };
    const density = optionalMeasure('density_kg_m3'),
      thickness = optionalMeasure('thickness_m');
    const declaredState = text(row[indexOf('value_state')]);
    if (declaredState && declaredState !== 'known')
      issues.push('Izvirnik količine ne označuje kot znane; potreben je ročni pregled.');
    const known =
      quantity !== null && unit !== null && (!declaredState || declaredState === 'known');
    const basisText = text(row[indexOf('quantity_basis')]);
    const basis = ['net_installed', 'gross_element', 'delivered', 'purchased', 'unknown'].includes(
      basisText,
    )
      ? (basisText as TemplateMaterialSchedule.Root['quantity_basis'])
      : 'unknown';
    if (basis === 'unknown')
      issues.push('Neto, bruto ali dobavljena osnova količine ni opredeljena.');
    result.push({
      key,
      sheet: sheet.name,
      row: index + 1,
      quantityCell: `${columnName(mapping.quantity)}${index + 1}`,
      rawQuantity,
      rawUnit,
      issues,
      importable: known && sourceId.length <= 300,
      item: {
        source_item_id: sourceId,
        scope_category: text(row[indexOf('scope_category')]) || sheet.name,
        description,
        value_state: known ? 'known' : 'unknown',
        quantity: known ? quantity : null,
        unit: known ? unit : null,
        quantity_basis: basis,
        product_ref: text(row[indexOf('product_ref')]) || null,
        evidence_ref:
          `SHA256:${sourceHash}; ${key}; ${columnName(mapping.quantity)}${index + 1}; ${filename}`.slice(
            0,
            300,
          ),
        density_kg_m3: density,
        thickness_m: thickness,
      },
    });
  }
  const ids = new Map<string, number>();
  for (const row of result)
    ids.set(row.item.source_item_id, (ids.get(row.item.source_item_id) ?? 0) + 1);
  for (const row of result) {
    if (ids.get(row.item.source_item_id)! > 1) {
      row.importable = false;
      row.issues.push('Podvojena izvorna oznaka postavke.');
    }
  }
  return result;
}

/** Organiser's material-layer schedule. Read Elementi, never its SUMIFS summary.
 * A layer is identified by GlobalId + Sloj, not by GlobalId alone. Source net/gross
 * semantics are not invented from the column name; they need an IFC/source review. */
function ifcLayerLines(
  sheet: ScheduleSheet,
  header: number,
  filename: string,
  sourceHash: string,
): ScheduleLine[] {
  const lines: ScheduleLine[] = [];
  for (let index = header + 1; index < sheet.rows.length; index++) {
    const row = sheet.rows[index];
    if (!text(row[0]) || !text(row[6])) continue;
    const measure = (column: number) => {
      if (!text(row[column]) || row[column]?.formula) return null;
      try {
        const value = epdDecimal(text(row[column]));
        return value.startsWith('-') ? null : value;
      } catch {
        return null;
      }
    };
    const column =
      normalize(text(row[7])) === 'steel' && measure(12) !== null
        ? 12
        : measure(10) !== null
          ? 10
          : measure(9) !== null
            ? 9
            : 10;
    const quantity = measure(column),
      unit = column === 12 ? 'kg' : column === 10 ? 'm3' : 'm2';
    const issues = ['Preveri osnovo količine v pripetem IFC-modelu.'];
    if (column === 9)
      issues.push(
        'Znana je samo površina. Manjkajoča masa in prostornina nista ničli. Preveri, ali EPD pokriva ta sestavni del.',
      );
    if (text(row[5]) === 'A')
      issues.push(
        'Armatura je ločena postavka; ne uporabi betonskega faktorja, ki jo že vključuje.',
      );
    if (quantity === null)
      issues.push('Količina manjka ali je formula brez preverjenega rezultata.');
    const sourceId = `${text(row[0])}:${text(row[5])}`;
    lines.push({
      key: `${sheet.name}!${index + 1}`,
      sheet: sheet.name,
      row: index + 1,
      quantityCell: `${columnName(column)}${index + 1}`,
      rawQuantity: text(row[column]),
      rawUnit: unit,
      issues,
      importable: quantity !== null,
      item: {
        source_item_id: sourceId,
        scope_category: `${text(row[4])} / ${text(row[2])}`,
        description: `${text(row[6])} · ${text(row[3])} · sloj ${text(row[5])}`,
        value_state: quantity === null ? 'unknown' : 'known',
        quantity,
        unit: quantity === null ? null : unit,
        quantity_basis: 'unknown',
        product_ref: null,
        evidence_ref:
          `SHA256:${sourceHash}; ${sheet.name}!${columnName(column)}${index + 1}; ${filename}`.slice(
            0,
            300,
          ),
        density_kg_m3: measure(11) === '0' ? null : measure(11),
        thickness_m: measure(8) === '0' ? null : measure(8),
      },
    });
  }
  const counts = new Map<string, number>();
  for (const l of lines)
    counts.set(l.item.source_item_id, (counts.get(l.item.source_item_id) ?? 0) + 1);
  for (const l of lines)
    if (counts.get(l.item.source_item_id)! > 1) {
      l.importable = false;
      l.issues.push('Podvojen element in sloj; potreben je pregled.');
    }
  return lines;
}

/** ZIP central-directory budget before a spreadsheet library expands any XLSX member. */
export function checkSpreadsheetBudget(bytes: Uint8Array): void {
  if (!bytes.byteLength || bytes.byteLength > 16 * 1024 * 1024)
    throw new Error('Popis mora biti manjši od 16 MiB.');
  if (bytes[0] !== 0x50 || bytes[1] !== 0x4b) return;
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let end = -1;
  for (let i = bytes.length - 22; i >= Math.max(0, bytes.length - 65557); i--)
    if (v.getUint32(i, true) === 0x06054b50) {
      end = i;
      break;
    }
  if (end < 0) throw new Error('Neveljaven arhiv XLSX.');
  const count = v.getUint16(end + 10, true),
    start = v.getUint32(end + 16, true);
  if (count > 2000 || count === 0xffff || start === 0xffffffff)
    throw new Error('Arhiv XLSX presega omejitev.');
  let offset = start,
    expanded = 0;
  for (let i = 0; i < count; i++) {
    if (offset + 46 > end || v.getUint32(offset, true) !== 0x02014b50)
      throw new Error('Neveljaven imenik XLSX.');
    if (v.getUint16(offset + 8, true) & 1) throw new Error('Šifrirani popisi niso podprti.');
    expanded += v.getUint32(offset + 24, true);
    if (expanded > 64 * 1024 * 1024) throw new Error('Razširjeni XLSX presega 64 MiB.');
    offset +=
      46 +
      v.getUint16(offset + 28, true) +
      v.getUint16(offset + 30, true) +
      v.getUint16(offset + 32, true);
  }
}

export function sourceLineAlreadyImported(
  line: ScheduleLine,
  sourceHash: string,
  entries: readonly Quantity.InventoryEntry[],
): boolean {
  return entries.some(
    (entry) =>
      entry.source_item_id === line.item.source_item_id &&
      entry.source_row.evidence_ref.includes(`SHA256:${sourceHash}`),
  );
}
