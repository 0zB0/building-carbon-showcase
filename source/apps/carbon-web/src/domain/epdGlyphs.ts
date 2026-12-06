import type { EpdTextItem } from './epdProposal.ts';
import { epdDecimal } from './epdProposal.ts';

type Matrix = [number, number, number, number, number, number];
type Codes = Readonly<Record<string, number>>;
type Operators = { fnArray: readonly number[]; argsArray: readonly unknown[] };
const matrix = (v: unknown): Matrix | null => {
  if (!Array.isArray(v) && !ArrayBuffer.isView(v)) return null;
  const a = Array.from(v as ArrayLike<number>);
  return a.length === 6 && a.every(Number.isFinite) ? (a as Matrix) : null;
};
const multiply = (a: Matrix, b: Matrix): Matrix => [
  a[0] * b[0] + a[2] * b[1],
  a[1] * b[0] + a[3] * b[1],
  a[0] * b[2] + a[2] * b[3],
  a[1] * b[2] + a[3] * b[3],
  a[0] * b[4] + a[2] * b[5] + a[4],
  a[1] * b[4] + a[3] * b[5] + a[5],
];

/** Recover only drawn U+00AD numeric signs from a fresh, positioned glyph run.
 * No OCR, word dehyphenation, guessed sign, arbitrary PDF operator interpreter
 * or change to the original extracted text is involved. Unsupported geometry
 * keeps the original text and therefore the ordinary manual-review guard. */
export function recoverNumericGlyphs(
  items: readonly EpdTextItem[],
  ops: Operators,
  c: Codes,
): EpdTextItem[] {
  if (
    ops.fnArray.length !== ops.argsArray.length ||
    ops.fnArray.length > 200000 ||
    ops.fnArray.some((f) => [c.paintFormXObjectBegin, c.beginGroup, c.beginAnnotation].includes(f))
  )
    return [...items];
  type State = {
    ctm: Matrix;
    font: string;
    size: number;
    spacing: number;
    word: number;
    scale: number;
    rise: number;
    mode: number;
  };
  let state: State = {
    ctm: [1, 0, 0, 1, 0, 0],
    font: '',
    size: 0,
    spacing: 0,
    word: 0,
    scale: 100,
    rise: 0,
    mode: 0,
  };
  const stack: State[] = [],
    recovered = new Map<number, EpdTextItem['numericGlyph']>();
  const collisions = new Set<number>();
  let fresh: Matrix | null = null;
  for (let index = 0; index < ops.fnArray.length; index++) {
    const f = ops.fnArray[index],
      arg = ops.argsArray[index];
    const a: unknown[] = Array.isArray(arg) ? arg : [];
    const positioned = fresh;
    fresh = null;
    if (f === c.save) {
      if (stack.length > 100) return [...items];
      stack.push({ ...state, ctm: [...state.ctm] });
    } else if (f === c.restore) {
      const prior = stack.pop();
      if (!prior) return [...items];
      state = prior;
    } else if (f === c.transform) {
      const m = matrix(a);
      if (!m) return [...items];
      state.ctm = multiply(state.ctm, m);
    } else if (f === c.setFont) {
      state.font = typeof a[0] === 'string' ? a[0] : '';
      state.size = typeof a[1] === 'number' ? a[1] : 0;
    } else if (f === c.setGState) state.font = '';
    else if (f === c.setCharSpacing) state.spacing = Number(a[0]);
    else if (f === c.setWordSpacing) state.word = Number(a[0]);
    else if (f === c.setHScale) state.scale = Number(a[0]);
    else if (f === c.setTextRise) state.rise = Number(a[0]);
    else if (f === c.setTextRenderingMode) state.mode = Number(a[0]);
    else if (f === c.setTextMatrix) fresh = matrix(a.length === 1 ? a[0] : a);
    else if (
      f === c.showText &&
      positioned &&
      state.font &&
      state.size > 0 &&
      state.size <= 200 &&
      state.spacing === 0 &&
      state.word === 0 &&
      state.scale === 100 &&
      state.rise === 0 &&
      state.mode === 0
    ) {
      if (!Array.isArray(a[0]) || a[0].length > 100) continue;
      let raw = '',
        width = 0,
        lost = 0,
        valid = true;
      for (const value of a[0]) {
        if (typeof value === 'number') {
          if (value !== 0) valid = false;
          continue;
        }
        const g = value as {
          unicode?: unknown;
          width?: unknown;
          isInFont?: unknown;
          isSpace?: unknown;
          isRotated?: unknown;
        } | null;
        if (
          !g ||
          typeof g.unicode !== 'string' ||
          g.unicode.length !== 1 ||
          typeof g.width !== 'number' ||
          !Number.isFinite(g.width) ||
          g.width <= 0 ||
          g.width > 2000 ||
          g.isInFont !== true ||
          g.isSpace ||
          g.isRotated
        ) {
          valid = false;
          break;
        }
        raw += g.unicode;
        width += g.width;
        if (g.unicode === '\u00ad') lost += g.width;
      }
      if (!valid || !lost || !/^\u00ad?\d+(?:[.,]\d+)?(?:E[+\u00ad-]?\d{1,2})?$/iu.test(raw))
        continue;
      const text = raw.replace(/\u00ad/gu, '-');
      try {
        epdDecimal(text);
      } catch {
        continue;
      }
      const t = multiply(state.ctm, positioned);
      if (Math.abs(t[1]) > 1e-7 || Math.abs(t[2]) > 1e-7 || t[0] <= 0 || t[3] <= 0) continue;
      const factor = (state.size * t[0]) / 1000,
        renderedWidth = width * factor;
      const matches = items.flatMap((item, i) =>
        item.fontName === state.font &&
        item.text === raw.replace(/\u00ad/gu, '') &&
        Math.abs(item.x - t[4]) < 0.05 &&
        Math.abs(item.y - t[5]) < 0.05 &&
        Math.abs(item.height - state.size * t[3]) < 0.05 &&
        Math.abs(item.width + lost * factor - renderedWidth) < 0.05
          ? [i]
          : [],
      );
      if (matches.length !== 1) continue;
      const i = matches[0];
      if (recovered.has(i)) {
        collisions.add(i);
        continue;
      }
      recovered.set(i, {
        text,
        rawUnicode: raw,
        operatorIndex: index,
        fontName: state.font,
        originalText: items[i].text,
        renderedWidth,
      });
    }
  }
  return items.map((item, i) =>
    recovered.has(i) && !collisions.has(i) ? { ...item, numericGlyph: recovered.get(i) } : item,
  );
}
