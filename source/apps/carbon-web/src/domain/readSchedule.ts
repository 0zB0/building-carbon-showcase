import { read, utils } from 'xlsx';
import { checkSpreadsheetBudget } from './workbenchSchedule';
import type { ScheduleSheet } from './workbenchSchedule';
export function parseSchedule(
  input: ArrayBuffer,
  options: { preserveUncachedFormulas?: boolean } = {},
): ScheduleSheet[] {
  const bytes = new Uint8Array(input);
  checkSpreadsheetBudget(bytes);
  const book = read(bytes, {
    type: 'array',
    raw: true,
    cellFormula: true,
    sheetStubs: options.preserveUncachedFormulas === true,
    cellHTML: false,
    bookVBA: false,
    sheetRows: 5002,
  });
  if (book.SheetNames.length > 50) throw new Error('Popis presega 50 listov.');
  let cells = 0;
  const sheets: ScheduleSheet[] = book.SheetNames.map((name) => {
    const source = book.Sheets[name];
    const range = utils.decode_range(source['!fullref'] ?? source['!ref'] ?? 'A1');
    if (range.e.r >= 5000 || range.e.c > 100)
      throw new Error('List presega 5000 vrstic ali 101 stolpec. Razdeli popis.');
    cells += (range.e.r + 1) * (range.e.c + 1);
    if (cells > 500000) throw new Error('Popis presega 500.000 celic.');
    return {
      name,
      rows: Array.from({ length: range.e.r + 1 }, (_, r) =>
        Array.from({ length: range.e.c + 1 }, (_, c) => {
          const cell = source[utils.encode_cell({ r, c })];
          // SheetJS represents an uncached formula stub with a synthetic v=0.
          const value = cell?.t === 'z' ? null : cell?.v;
          return {
            value: ['string', 'number', 'boolean'].includes(typeof value) ? value : null,
            ...(cell?.f ? { formula: cell.f } : {}),
          };
        }),
      ),
    };
  });
  return sheets;
}
