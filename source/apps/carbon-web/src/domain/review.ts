import type { Base, ContractMap } from '@building-carbon/contracts';
import { BrowserContractRegistry } from '../api/registry.ts';
import { hashRecord } from './canonical.ts';

export type ReviewSubjects = {
  Evidence: Base.Evidence;
  QuantityObservation: Base.QuantityObservation;
  ImpactObservation: Base.ImpactObservation;
  MappingDecision: Base.MappingDecision;
  MethodologyProfileRevision: Base.MethodologyProfileRevision;
};
export type ReviewSource = Readonly<{
  definition: keyof ContractMap['base'] & string;
  record: unknown;
}>;
export type ReviewArtifact = Pick<
  Base.DatasetArtifactRef,
  'artifact_id' | 'content_hash' | 'media_type' | 'redistribution'
>;
type JsonRecord = Record<string, unknown>;
const registry = new BrowserContractRegistry();
const object = (value: unknown): value is JsonRecord =>
  value !== null && typeof value === 'object' && !Array.isArray(value);

export class ReviewDependencyError extends Error {
  readonly code: string;
  constructor(code: string, message: string) {
    super(message);
    this.name = 'ReviewDependencyError';
    this.code = code;
  }
}
function same(left: unknown, right: unknown): boolean {
  if (Object.is(left, right)) return true;
  if (Array.isArray(left) && Array.isArray(right))
    return left.length === right.length && left.every((value, index) => same(value, right[index]));
  if (object(left) && object(right))
    return (
      Object.keys(left).length === Object.keys(right).length &&
      Object.entries(left).every(
        ([key, value]) => Object.hasOwn(right, key) && same(value, right[key]),
      )
    );
  return false;
}

export type ReviewDependencyReader = <D extends keyof ReviewSubjects>(
  definition: D,
  subject: ReviewSubjects[D],
) => Promise<readonly string[]>;

/** One immutable prepared request only. Discard this reader when its source
 * intent changes; it neither caches current permissions nor authorizes reviews.
 * Mirrors packages/scenarios/src/review.c without inferred source/profile hashes. */
export function createReviewDependencyReader(
  records: readonly ReviewSource[],
  artifacts: readonly ReviewArtifact[],
): ReviewDependencyReader {
  const fail = (code: string, detail: string): never => {
    throw new ReviewDependencyError(code, detail);
  };
  if (records.length > 100_000)
    fail('SCENARIO_RECORD_LIMIT', 'Naložena dokazna zbirka presega dovoljeno velikost.');
  const sealed = new WeakMap<object, Set<string>>();
  const index = new Map<string, JsonRecord[]>();
  const artifactIndex = new Map<string, ReviewArtifact[]>();
  let steps = 0;
  const step = () => {
    if (++steps > 2_000_000)
      fail('SCENARIO_REFERENCE_LIMIT', 'Dokazna vezava presega dovoljeno število korakov.');
  };
  async function seal(kind: string, value: JsonRecord) {
    if (sealed.get(value)?.has(kind)) return;
    const checked = registry.validate('base', kind, value);
    if (!checked.ok)
      fail(
        'REVIEW_DEPENDENCY_SCHEMA_INVALID',
        `Pripeti zapis ${kind} ne ustreza zamrznjeni pogodbi.`,
      );
    if ((await hashRecord(value)).content_hash !== value.content_hash)
      fail(
        'REVIEW_DEPENDENCY_HASH_MISMATCH',
        `Vsebina zapisa ${kind} se ne ujema s pripetim SHA-256.`,
      );
    const kinds = sealed.get(value) ?? new Set<string>();
    kinds.add(kind);
    sealed.set(value, kinds);
  }
  function put(kind: string, value: unknown) {
    if (!object(value) || typeof value.id !== 'string')
      fail('REVIEW_DEPENDENCY_SCHEMA_INVALID', `Zapis ${kind} nima nespremenljive identitete.`);
    const key = `${kind}:${(value as JsonRecord).id}`;
    const matches = index.get(key);
    if (matches) matches.push(value as JsonRecord);
    else index.set(key, [value as JsonRecord]);
  }
  for (const item of records) {
    put(item.definition, item.record);
    if (item.definition === 'MethodologyProfileRevision' && object(item.record))
      put('ModuleRegistryRevision', item.record.module_registry);
  }
  for (const artifact of artifacts) {
    const matches = artifactIndex.get(artifact.artifact_id);
    if (matches) matches.push(artifact);
    else artifactIndex.set(artifact.artifact_id, [artifact]);
  }
  return async function read<D extends keyof ReviewSubjects>(
    definition: D,
    subject: ReviewSubjects[D],
  ): Promise<readonly string[]> {
    const hashes = new Set<string>();
    const addHash = (hash: unknown) => {
      if (typeof hash !== 'string' || !/^[a-f0-9]{64}$/u.test(hash))
        fail('REVIEW_DEPENDENCY_HASH_INVALID', 'Odvisnost nima veljavnega točnega SHA-256.');
      hashes.add(hash as string);
    };
    async function dependency(kind: string, pin: unknown) {
      step();
      const id = object(pin) ? pin.id : pin;
      if (typeof id !== 'string')
        fail('REVIEW_DEPENDENCY_MISSING', `Manjka identiteta odvisnosti ${kind}.`);
      const matches = index.get(`${kind}:${id}`) ?? [];
      if (!matches.length)
        fail('REVIEW_DEPENDENCY_MISSING', `Najprej naloži točno odvisnost ${kind} ${id}.`);
      const found = matches[0];
      if (matches.some((value) => !same(value, found)))
        fail('AMBIGUOUS_DEPENDENCY', `Identiteta ${kind} ${id} ima več različnih vsebin.`);
      if (object(pin) && (pin.id !== found.id || pin.content_hash !== found.content_hash))
        fail('REVIEW_DEPENDENCY_PIN_MISMATCH', `Odvisnost ${kind} se ne ujema s pripeto revizijo.`);
      await seal(kind, found);
      addHash(found.content_hash);
      return found;
    }
    async function evidenceAndUnits(value: unknown, depth = 0): Promise<void> {
      step();
      if (depth > 64) fail('SCENARIO_DEPTH_LIMIT', 'Dokazna vezava presega dovoljeno globino.');
      if (object(value)) {
        if (Array.isArray(value.evidence_ids))
          for (const id of value.evidence_ids) await dependency('Evidence', id);
        if (value.registry_revision_id !== undefined)
          await dependency('ModuleRegistryRevision', value.registry_revision_id);
        for (const child of Object.values(value)) await evidenceAndUnits(child, depth + 1);
      } else if (Array.isArray(value))
        for (const child of value) await evidenceAndUnits(child, depth + 1);
    }
    await seal(definition, subject as unknown as JsonRecord);
    if (definition === 'Evidence') {
      const evidence = subject as Base.Evidence;
      const matching = artifactIndex.get(evidence.source_document_id) ?? [];
      if (!matching.length)
        fail('REVIEW_ARTIFACT_MISSING', 'Izvirni artefakt dokazila še ni razrešen.');
      for (const artifact of matching) {
        if (artifact.content_hash !== evidence.source_content_hash)
          fail(
            'REVIEW_ARTIFACT_HASH_MISMATCH',
            'Izvirni artefakt nima SHA-256 pregledovanega dokazila.',
          );
        addHash(artifact.content_hash);
      }
    } else {
      await evidenceAndUnits(subject);
      if (definition === 'ImpactObservation') {
        const impact = subject as Base.ImpactObservation;
        await dependency('DeclarationRevision', impact.declaration_revision_id);
        await dependency('ModuleRegistryRevision', impact.module_registry_revision_id);
      }
      if (definition === 'MethodologyProfileRevision')
        addHash((subject as Base.MethodologyProfileRevision).module_registry.content_hash);
      if (definition === 'MappingDecision') {
        const decision = subject as Base.MappingDecision;
        const product = await dependency('ProductRevision', decision.product_revision);
        const rule = await dependency('MappingRule', decision.mapping_rule_revision);
        const use = await dependency('MaterialUseRevision', decision.material_use_id);
        await dependency('ApplicationRequirementSet', rule.application_requirements_revision);
        await dependency('ApplicationRequirementSet', use.application_requirements_revision_id);
        await dependency('QuantityObservation', use.quantity_observation_id);
        for (const source of records)
          if (
            source.definition === 'QuantitySelection' &&
            object(source.record) &&
            source.record.material_use_id === use.id
          ) {
            await dependency('QuantitySelection', source.record.id);
            await dependency('QuantityObservation', source.record.quantity_observation_id);
          }
        for (const source of records)
          if (
            source.definition === 'ImpactObservation' &&
            object(source.record) &&
            source.record.product_variant_id === product.product_variant_id
          ) {
            await seal('ImpactObservation', source.record);
            addHash(source.record.content_hash);
            await evidenceAndUnits(source.record);
          }
        await evidenceAndUnits(product);
      }
    }
    if (!hashes.size) fail('REVIEW_DEPENDENCY_EMPTY', 'Predmet nima razrešene dokazne odvisnosti.');
    return [...hashes].sort();
  };
}

/** Single-subject compatibility entry point with its own fresh work budget. */
export async function reviewDependencyHashes<D extends keyof ReviewSubjects>(
  definition: D,
  subject: ReviewSubjects[D],
  records: readonly ReviewSource[],
  artifacts: readonly ReviewArtifact[],
): Promise<readonly string[]> {
  return createReviewDependencyReader(records, artifacts)(definition, subject);
}
