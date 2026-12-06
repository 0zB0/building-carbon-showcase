import english from './en.json';
import { getPreferences } from '../preferences';
export { useLocale, getLocale } from '../preferences';

const catalog: Readonly<Record<string, string>> = english;
const normalize = (text: string) => text.replace(/\s+/gu, ' ').trim();
const escape = (text: string) => text.replace(/[.*+?^${}()|[\]\\]/gu, '\\$&');
const resolvedMessages = new Map<string, string>();
const patterns = Object.entries(catalog)
  // Require a specific sentence, never a generic '{0}' or '{0} · {1}' pattern.
  .filter(
    ([source]) => /\{\d+\}/u.test(source) && source.replace(/\{\d+\}/gu, '').trim().length >= 16,
  )
  .sort(([a], [b]) => b.replace(/\{\d+\}/gu, '').length - a.replace(/\{\d+\}/gu, '').length)
  .map(([source, target]) => {
    const indices: string[] = [];
    const parts = source.split(/(\{\d+\})/u);
    const expression = parts
      .map((part) => {
        if (!/^\{\d+\}$/u.test(part)) return escape(part);
        indices.push(part.slice(1, -1));
        return '(.+?)';
      })
      .join('');
    return { expression: new RegExp(`^${expression}$`, 'u'), indices, target };
  });

/** UI messages only. Document excerpts, product names and form values remain source data. */
export function t(source: string, values?: Readonly<Record<string, unknown>>): string {
  const key = normalize(source);
  let translated = key;
  if (getPreferences().language === 'en') {
    translated = catalog[key] ?? key;
    // Domain errors are composed before rendering. Match complete known messages only.
    if (!(key in catalog) && !values && resolvedMessages.has(key)) {
      translated = resolvedMessages.get(key)!;
    } else if (!(key in catalog) && !values && key.length <= 2000) {
      for (const pattern of patterns) {
        const match = pattern.expression.exec(key);
        if (!match) continue;
        translated = pattern.target.replace(/\{(\d+)\}/gu, (_, index: string) => {
          const position = pattern.indices.indexOf(index);
          return position < 0 ? `{${index}}` : match[position + 1];
        });
        break;
      }
      if (resolvedMessages.size >= 1000) resolvedMessages.clear();
      resolvedMessages.set(key, translated);
    }
  }
  if (values)
    translated = translated.replace(/\{(\d+)\}/gu, (placeholder, key: string) =>
      Object.hasOwn(values, key) ? String(values[key] ?? '') : placeholder,
    );
  const leading = source.match(/^\s*/u)?.[0] ?? '';
  const trailing = source.match(/\s*$/u)?.[0] ?? '';
  return key ? leading + translated + trailing : source;
}
