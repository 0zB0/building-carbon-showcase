import { epdDecimal } from './epdProposal.ts';

export type GwpComponentCheck = Readonly<{
  rowIndex: number;
  status: 'consistent_with_rounding' | 'inconsistent';
  rawValues: Readonly<{ total: string; fossil: string; biogenic: string; luluc: string }>;
}>;
const decimal = (raw: string) => {
  if (raw.length > 48) throw new Error('GWP_COMPONENT_BOUND');
  epdDecimal(raw);
  const m = raw.match(/^(-?)(\d+)(?:[.,](\d+))?(?:E([+-]?\d{1,2}))?$/iu)!;
  return {
    coefficient: BigInt(m[1] + m[2] + (m[3] ?? '')),
    exponent: Number(m[4] ?? 0) - (m[3]?.length ?? 0),
  };
};

/** Same-column, consecutive GWP rows only. Overlapping rounding intervals are
 * not an inconsistency; this check never computes a replacement factor. */
export function checkGwpComponents(
  rows: readonly (readonly string[])[],
  rowIndex: number,
  columnIndex: number,
): GwpComponentCheck | undefined {
  const group = rows.slice(rowIndex, rowIndex + 4);
  if (
    group.length !== 4 ||
    !['fossil', 'biogenic', 'luluc'].every((name, i) => {
      const label = group[i + 1][0]?.toLowerCase().replace(/[\s_()‐‑–—−-]/gu, '') ?? '';
      return (
        label === 'gwp' + name ||
        (label.startsWith('globalwarmingpotential') && label.endsWith('gwp' + name))
      );
    }) ||
    group.some((r) => !/^kg\s*CO\s*2\s*[- ]?\s*e(?:q(?:uiv)?)?\.?$/iu.test(r[1] ?? ''))
  )
    return undefined;
  const raw = group.map((r) => r[columnIndex] ?? '');
  try {
    const parts = raw.map(decimal),
      exponent = Math.min(...parts.map((p) => p.exponent));
    const multipliers = parts.map((p) => 10n ** BigInt(p.exponent - exponent));
    const values = parts.map((p, i) => p.coefficient * multipliers[i]);
    const delta = values[0] - values[1] - values[2] - values[3];
    const allowanceTwice = multipliers.reduce((a, b) => a + b, 0n);
    return {
      rowIndex,
      status:
        2n * (delta < 0n ? -delta : delta) <= allowanceTwice
          ? 'consistent_with_rounding'
          : 'inconsistent',
      rawValues: { total: raw[0], fossil: raw[1], biogenic: raw[2], luluc: raw[3] },
    };
  } catch {
    return undefined;
  }
}
