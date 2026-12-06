import { Ajv2020 } from 'ajv/dist/2020.js';
import formatsModule from 'ajv-formats';
import type { AnySchemaObject, ErrorObject, ValidateFunction } from 'ajv';
import { schemas } from '../generated/schemas.js';
import type { ContractFamily, ContractMap } from '../generated/contracts.js';
export type * from '../generated/contracts.js';

export type ContractError = Readonly<{ code: string; path: string; keyword: string }>;
export type ContractResult<T> =
  | Readonly<{ ok: true; value: T }>
  | Readonly<{ ok: false; errors: ReadonlyArray<ContractError> }>;

/** One owned registry per browser/worker context; no schema fetch or mutation. */
export class ContractRegistry {
  private readonly ajv: InstanceType<typeof Ajv2020>;
  private readonly ids = new Map<string, string>();
  private readonly validators = new Map<string, ValidateFunction>();

  constructor() {
    this.ajv = new Ajv2020({
      strict: true, strictTypes: false, strictRequired: false,
      allErrors: false, ownProperties: true, coerceTypes: false,
      useDefaults: false, removeAdditional: false, validateFormats: true,
    });
    formatsModule.default(this.ajv, { mode: 'full' });
    this.ajv.addFormat('binary', true); // OpenAPI annotation; not a file validator.
    for (const keyword of [
      'x-semantic-validation', 'x-canonicalization-v1',
      'x-canonicalization', 'x-discriminator',
    ]) this.ajv.addKeyword({ keyword, valid: true });
    for (const entry of schemas) {
      const schema = entry.schema as unknown as AnySchemaObject;
      this.ids.set(entry.family, schema.$id as string);
      this.ajv.addSchema(schema);
    }
  }

  /** Structural validation only; caller must still enforce domain invariants. */
  validate(family: string, definition: string, value: unknown): ContractResult<unknown> {
    if (typeof family !== 'string' || typeof definition !== 'string') {
      return { ok: false, errors: [{ code: 'CONTRACT_SELECTOR_REQUIRED', path: '', keyword: 'capability' }] };
    }
    const id = this.ids.get(family);
    if (!id) return { ok: false, errors: [{ code: 'CONTRACT_FAMILY_UNKNOWN', path: '', keyword: 'capability' }] };
    const key = `${family}:${definition}`;
    let validate = this.validators.get(key);
    if (!validate) {
      const ref = definition === '@root' ? id : `${id}#/$defs/${definition.replaceAll('~', '~0').replaceAll('/', '~1')}`;
      try { validate = this.ajv.getSchema(ref); }
      catch { validate = undefined; }
      if (!validate) return { ok: false, errors: [{ code: 'CONTRACT_DEFINITION_UNKNOWN', path: '', keyword: 'capability' }] };
      this.validators.set(key, validate);
    }
    if (validate(value)) return { ok: true, value };
    const errors = (validate.errors ?? []).map((error: ErrorObject) => ({
      code: `SCHEMA_${error.keyword.toUpperCase()}`, path: error.instancePath, keyword: error.keyword,
    }));
    return { ok: false, errors };
  }

  /** A caller cannot select a result type unrelated to the chosen definition. */
  decode<F extends ContractFamily, D extends keyof ContractMap[F] & string>(
    family: F, definition: D, value: unknown,
  ): ContractResult<ContractMap[F][D]> {
    return this.validate(family, definition, value) as ContractResult<ContractMap[F][D]>;
  }
}

/** Transport guard: decimal quantities remain strings; unsafe metadata integers
 * fail before JSON.parse can silently change their value. Not a hash serializer. */
export function parseTransportJSON(text: string): unknown {
  if (text.length > 16 * 1024 * 1024) throw new Error('JSON_TRANSPORT_SIZE_LIMIT');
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
          try { key = JSON.parse(text.slice(stringStart, i + 1)) as string; }
          catch { throw new Error('INVALID_JSON_SYNTAX'); }
          if (top.keys.has(key)) throw new Error('JSON_DUPLICATE_KEY');
          top.keys.add(key);
          top.expectKey = false;
        }
      }
      continue;
    }
    if (char === '"') { inside = true; stringStart = i; continue; }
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
      if (!/^-?(?:0|[1-9][0-9]*)$/u.test(raw) || raw === '-0' || !Number.isSafeInteger(Number(raw))) {
        throw new Error('UNSAFE_OR_NONCANONICAL_JSON_INTEGER');
      }
    }
  }
  try { return JSON.parse(text) as unknown; }
  catch { throw new Error('INVALID_JSON_SYNTAX'); }
}
