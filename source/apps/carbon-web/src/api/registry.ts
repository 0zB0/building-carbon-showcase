import type { ContractFamily, ContractMap, ContractResult } from '@building-carbon/contracts';
import { validators } from './validators.generated.mjs';

/** Same strict contracts, compiled at build time so CSP needs no unsafe-eval. */
export class BrowserContractRegistry {
  validate(family: string, definition: string, value: unknown): ContractResult<unknown> {
    const invalid = (code: string) => ({
      ok: false as const,
      errors: [{ code, path: '', keyword: 'capability' }],
    });
    if (typeof family !== 'string' || typeof definition !== 'string')
      return invalid('CONTRACT_SELECTOR_REQUIRED');
    if (!Object.hasOwn(validators, family)) return invalid('CONTRACT_FAMILY_UNKNOWN');
    const familyValidators = validators[family];
    if (!Object.hasOwn(familyValidators, definition)) return invalid('CONTRACT_DEFINITION_UNKNOWN');
    const check = familyValidators[definition];
    if (check(value)) return { ok: true, value };
    return {
      ok: false,
      errors: (check.errors ?? []).map((error) => ({
        code: `SCHEMA_${error.keyword.toUpperCase()}`,
        path: error.instancePath,
        keyword: error.keyword,
      })),
    };
  }
  decode<F extends ContractFamily, D extends keyof ContractMap[F] & string>(
    family: F,
    definition: D,
    value: unknown,
  ): ContractResult<ContractMap[F][D]> {
    return this.validate(family, definition, value) as ContractResult<ContractMap[F][D]>;
  }
}
