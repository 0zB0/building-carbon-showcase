import { hashRecord } from './canonical';
type Obj = Record<string, unknown>;
const object = (value: unknown): value is Obj =>
  value !== null && typeof value === 'object' && !Array.isArray(value);

/** Revisions edited by a form receive new identities; exact untouched records keep their pins. */
export async function finalizeBaseRecords(value: unknown, original: unknown): Promise<unknown> {
  const previous = new Map<string, Obj>(),
    records = new Map<string, Obj>(),
    identities = new Map<string, string>();
  function collect(input: unknown, into: Map<string, Obj>) {
    if (Array.isArray(input)) input.forEach((x) => collect(x, into));
    else if (object(input)) {
      if (typeof input.id === 'string' && 'content_hash' in input && 'workspace_id' in input)
        into.set(input.id, input);
      Object.values(input).forEach((x) => collect(x, into));
    }
  }
  collect(original, previous);
  collect(value, records);
  for (const [id, record] of records)
    if (previous.has(id) && JSON.stringify(record) !== JSON.stringify(previous.get(id)))
      identities.set(id, crypto.randomUUID());
  const pending = new Map<string, Promise<Obj>>();
  async function revision(id: string, ancestry: ReadonlySet<string>): Promise<Obj> {
    if (ancestry.has(id)) throw new Error('Krožna odvisnost zapisov. Preglej reference.');
    if (pending.has(id)) return pending.get(id)!;
    const promise = (async () => {
      const record = records.get(id)!,
        next: Obj = {},
        path = new Set([...ancestry, id]);
      for (const [key, v] of Object.entries(record))
        if (key !== 'content_hash')
          next[key] = key === 'id' ? (identities.get(id) ?? id) : await transform(v, path);
      return hashRecord(next);
    })();
    pending.set(id, promise);
    return promise;
  }
  async function transform(
    input: unknown,
    ancestry: ReadonlySet<string> = new Set(),
  ): Promise<unknown> {
    if (typeof input === 'string') return identities.get(input) ?? input;
    if (Array.isArray(input)) return Promise.all(input.map((value) => transform(value, ancestry)));
    if (!object(input)) return input;
    if (typeof input.id === 'string' && records.get(input.id) === input)
      return revision(input.id, ancestry);
    if (
      typeof input.id === 'string' &&
      typeof input.content_hash === 'string' &&
      Object.keys(input).length === 2 &&
      records.has(input.id)
    ) {
      const target = await revision(input.id, ancestry);
      return { id: target.id, content_hash: target.content_hash };
    }
    return Object.fromEntries(
      await Promise.all(
        Object.entries(input).map(async ([k, v]) => [k, await transform(v, ancestry)]),
      ),
    );
  }
  return transform(value);
}
