import { parseTransportJSON } from '@building-carbon/contracts';

/** Strict browser transport subset, matching the shared parser's safe integers,
 * duplicate-key and depth guards. Only explicitly listed generated scenario
 * responses may exceed the shared public 16 MiB policy. Decimal data stay strings. */
export function parseGeneratedTransportJSON(text: string): unknown {
  if (text.length <= 16 * 1024 * 1024) return parseTransportJSON(text);
  if (text.length > 64 * 1024 * 1024) throw new Error('JSON_TRANSPORT_SIZE_LIMIT');
  let inside = false;
  let stringStart = 0;
  const stack: Array<{ object: boolean; expectKey: boolean; keys: Set<string> }> = [];
  for (let i = 0; i < text.length; i++) {
    const char = text[i];
    if (inside) {
      if (char === '\\') i++;
      else if (char === '"') {
        inside = false;
        const top = stack.at(-1);
        if (top?.object && top.expectKey) {
          let key: string;
          try {
            key = JSON.parse(text.slice(stringStart, i + 1)) as string;
          } catch {
            throw new Error('INVALID_JSON_SYNTAX');
          }
          if (top.keys.has(key)) throw new Error('JSON_DUPLICATE_KEY');
          top.keys.add(key);
          top.expectKey = false;
        }
      }
      continue;
    }
    if (char === '"') {
      inside = true;
      stringStart = i;
      continue;
    }
    if (char === '{' || char === '[') {
      stack.push({ object: char === '{', expectKey: char === '{', keys: new Set() });
      if (stack.length > 64) throw new Error('JSON_TRANSPORT_DEPTH_LIMIT');
    } else if (char === '}' || char === ']') stack.pop();
    else if (char === ',') {
      const top = stack.at(-1);
      if (top?.object) top.expectKey = true;
    }
    if (char === '-' || (char !== undefined && char >= '0' && char <= '9')) {
      const start = i;
      while (i + 1 < text.length && /[0-9eE+.\-]/u.test(text[i + 1] ?? '')) i++;
      const raw = text.slice(start, i + 1);
      if (!/^-?(?:0|[1-9][0-9]*)$/u.test(raw) || raw === '-0' || !Number.isSafeInteger(Number(raw)))
        throw new Error('UNSAFE_OR_NONCANONICAL_JSON_INTEGER');
    }
  }
  try {
    return JSON.parse(text) as unknown;
  } catch {
    throw new Error('INVALID_JSON_SYNTAX');
  }
}
