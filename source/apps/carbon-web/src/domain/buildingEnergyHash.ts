import { sha256 } from './canonical';

// Energy inputs use SI floating-point values; the accepted carbon-record
// canonicalization intentionally permits integers only and must stay unchanged.
function encode(value: unknown): string {
  if (typeof value === 'number' && !Number.isFinite(value))
    throw new Error('ENERGY_HASH_FINITE_NUMBER_REQUIRED');
  if (value === undefined) throw new Error('ENERGY_HASH_VALUE_REQUIRED');
  if (Array.isArray(value)) return `[${value.map(encode).join(',')}]`;
  if (value !== null && typeof value === 'object')
    return `{${Object.entries(value)
      .sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0))
      .map(([key, child]) => `${JSON.stringify(key)}:${encode(child)}`)
      .join(',')}}`;
  return JSON.stringify(value);
}

export async function hashEnergyRecord<T extends object>(
  value: T,
): Promise<T & { content_hash: string }> {
  const body = Object.fromEntries(Object.entries(value).filter(([key]) => key !== 'content_hash'));
  return {
    ...value,
    content_hash: await sha256(encode({ canonicalization: 'ifc-energy-json-v1', value: body })),
  };
}
