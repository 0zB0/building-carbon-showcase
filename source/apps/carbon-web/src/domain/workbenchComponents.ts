import type { ScheduleLine } from './workbenchSchedule';

export type ComponentProposal = {
  id: string;
  name: string;
  sourceQuote: string;
  source: { parent: string; reference: string | null; sheet: string; row: number; cell: string };
  quantity: string | null;
  unit: 'm3' | null;
  thicknessM: string | null;
  formula: string | null;
  issues: string[];
  candidateOnly: true;
};

// Decimal multiplication, without a floating-point round trip. These values
// remain proposals, never observations accepted for calculation.
export function multiplyDecimal(a: string, b: string): string {
  if (![a, b].every((v) => /^\d{1,18}(?:\.\d{1,12})?$/u.test(v)))
    throw new Error('Pretvorba potrebuje dve nenegativni decimalni vrednosti.');
  const scale = (a.split('.')[1]?.length ?? 0) + (b.split('.')[1]?.length ?? 0);
  let digits = (BigInt(a.replace('.', '')) * BigInt(b.replace('.', ''))).toString();
  if (scale) {
    digits = digits.padStart(scale + 1, '0');
    digits = `${digits.slice(0, -scale)}.${digits.slice(-scale)}`
      .replace(/0+$/u, '')
      .replace(/\.$/u, '');
  }
  return digits;
}

/** Only explicit material clauses and a single explicit thickness in that same
 * clause are interpreted. Names, units or the neighbouring layer cannot supply
 * missing evidence. The parent must be replaced, not added to the components. */
export function componentProposals(line: ScheduleLine): ComponentProposal[] {
  const clauses = line.item.description
    .split(/\n|;/u)
    .map((s) => s.trim())
    .filter(Boolean);
  const materials: [string, RegExp][] = [
    ['Mineralna volna', /mineraln\w*\s+voln\w*/iu],
    ['Beton', /\bAB\s+(?:plošč\w*|sten\w*)|\bbeton\w*/iu],
    ['Les', /\b(?:les\w*|CLT)\b/iu],
    ['Jeklo', /\b(?:jekl\w*|armatur\w*)/iu],
    ['Toplotna izolacija', /\b(?:EPS|XPS|PIR)\b/iu],
    ['Folija / parna zapora', /folij\w*|parn\w*\s+zapor\w*/iu],
  ];
  const result: ComponentProposal[] = [];
  for (const [index, quote] of clauses.entries()) {
    const matched = materials.filter(([, re]) => re.test(quote));
    for (const [name] of matched) {
      const issues = ['Potrdi, da se celotna izvorna površina nanaša na to komponento.'];
      const dimensions = [
        ...quote.matchAll(
          /(?:\bd\s*=|debelin\w*\s*(?:=|:)?\s*)\s*(\d+(?:[.,]\d+)?)\s*(mm|cm|m)\b/giu,
        ),
      ];
      let thicknessM: string | null = null,
        quantity: string | null = null;
      if (matched.length === 1 && dimensions.length === 1) {
        const d = dimensions[0];
        thicknessM = multiplyDecimal(
          d[1].replace(',', '.'),
          d[2].toLowerCase() === 'mm' ? '0.001' : d[2].toLowerCase() === 'cm' ? '0.01' : '1',
        );
        if (thicknessM === '0') thicknessM = null;
      }
      if (!thicknessM)
        issues.push('Debelina te komponente ni nedvoumno določena v isti vrstici opisa.');
      if (line.item.unit === 'm2' && line.item.quantity && thicknessM)
        quantity = multiplyDecimal(line.item.quantity, thicknessM);
      else issues.push('Prostornine ni mogoče dokazati iz izvorne površine in debeline.');
      if (line.item.quantity_basis === 'unknown')
        issues.push('Osnova količine (neto, bruto ali dobavljena) ostaja neznana.');
      if (/demontaž|odstranitev|rušit/iu.test(line.item.description))
        issues.push('Odstranjevanje: preveri življenjsko fazo pred povezovanjem s proizvodom.');
      issues.push('Izdelek, lastnosti in ustreznost EPD ostanejo za ročni pregled.');
      result.push({
        id: `${line.key}:component:${index}:${name}`,
        name,
        sourceQuote: quote,
        source: {
          parent: line.item.source_item_id,
          reference: line.item.evidence_ref,
          sheet: line.sheet,
          row: line.row,
          cell: line.quantityCell,
        },
        quantity,
        unit: quantity === null ? null : 'm3',
        thicknessM,
        formula:
          quantity === null ? null : `${line.item.quantity} m² × ${thicknessM} m = ${quantity} m³`,
        issues,
        candidateOnly: true,
      });
    }
  }
  return result.length > 1 || result.some((p) => p.quantity !== null) ? result : [];
}
