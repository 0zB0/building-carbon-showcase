import type { Base, EpdSetRt } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { canonicalBase, hashRecord } from './canonical';
import { ref } from './inventory';

export const epdSourceLimit = 16 * 1024 * 1024;
export const sourceFormats: Record<EpdSetRt.Representation['format'], string> = {
  pdf: 'PDF',
  ilcd_epd: 'ILCD EPD XML',
  openepd: 'openEPD JSON',
  manual_source: 'Ročno interpretiran izvirnik',
};
export const programmeStates: Record<EpdSetRt.ProgrammeStatusInput['status'], string> = {
  unknown: 'Neznano',
  active: 'Aktiven',
  withdrawn: 'Umaknjen',
  expired: 'Potekel',
  superseded: 'Nadomeščen',
};
export const declarationStates: Record<EpdSetRt.CellObservation['declaration_state'], string> = {
  declared: 'Deklarirano',
  not_declared: 'Ni deklarirano',
  missing: 'Manjka',
  not_applicable: 'Se ne uporablja',
  excluded: 'Izključeno',
};
export const cellStates: Record<EpdSetRt.Cell['state'], string> = {
  consistent: 'Skladne navedbe',
  conflict: 'Različne navedbe',
  unknown: 'Neznana ali nepopolna navedba',
};
export const samePin = (a: Base.RevisionRef | null, b: Base.RevisionRef | null) =>
  a === null || b === null ? a === b : a.id === b.id && a.content_hash === b.content_hash;
const equal = (a: unknown, b: unknown) => canonicalBase(a) === canonicalBase(b);
const uniquePins = (pins: readonly Base.RevisionRef[]) => [
  ...new Map(pins.map((p) => [`${p.id}:${p.content_hash}`, p])).values(),
];
export type EpdSourcePool = Readonly<{
  products: readonly Base.ProductRevision[];
  declarations: readonly Base.DeclarationRevision[];
  impacts: readonly Base.ImpactObservation[];
  evidence: readonly Base.Evidence[];
}>;

export async function verifyEpdPool(
  project: Base.Project,
  pool: EpdSourcePool,
): Promise<EpdSourcePool> {
  const kinds = [
    'ProductRevision',
    'DeclarationRevision',
    'ImpactObservation',
    'Evidence',
  ] as const;
  const arrays = [pool.products, pool.declarations, pool.impacts, pool.evidence];
  const result: unknown[][] = [];
  for (const [index, rows] of arrays.entries()) {
    const ids = new Map<string, string>(),
      kept: unknown[] = [];
    for (const row of rows) {
      validateContract('base', kinds[index], row);
      if (
        row.workspace_id !== project.workspace_id ||
        (await hashRecord(row)).content_hash !== row.content_hash
      )
        throw new Error('Pripeta revizija EPD nima točne vsebine ali pripada drugemu prostoru.');
      const old = ids.get(row.id);
      if (old && old !== row.content_hash)
        throw new Error('Ista identiteta EPD ima različni pripeti vsebini.');
      if (!old) kept.push(structuredClone(row));
      ids.set(row.id, row.content_hash);
    }
    result.push(kept);
  }
  return {
    products: result[0] as Base.ProductRevision[],
    declarations: result[1] as Base.DeclarationRevision[],
    impacts: result[2] as Base.ImpactObservation[],
    evidence: result[3] as Base.Evidence[],
  };
}

export type RepresentationDraft = Readonly<{
  format: EpdSetRt.Representation['format'] | '';
  declarationId: string;
  identityEvidenceIds: readonly string[];
  claims: readonly Readonly<{ productId: string; impactId: string }>[];
}>;
export function declarationIdentity(
  declaration: Base.DeclarationRevision,
): EpdSetRt.DeclarationIdentity {
  return {
    program_operator_namespace: declaration.program_operator_namespace,
    program_document_id: declaration.program_document_id,
    version: declaration.version,
  };
}
export function buildRepresentation(
  identity: EpdSetRt.DeclarationIdentity,
  draft: RepresentationDraft,
  source: EpdSetRt.Source,
  pool: EpdSourcePool,
): EpdSetRt.Representation {
  const declaration = pool.declarations.find((d) => d.id === draft.declarationId);
  if (!declaration || !equal(identity, declarationIdentity(declaration)) || !draft.format)
    throw new Error(
      'Izberi deklaracijo z isto točno identiteto programa, dokumenta in različice ter obliko vira.',
    );
  const evidence = draft.identityEvidenceIds.map((id) => pool.evidence.find((e) => e.id === id));
  if (
    !evidence.length ||
    evidence.some(
      (e) =>
        !e ||
        e.source_document_id !== source.artifact_id ||
        e.source_content_hash !== source.content_hash ||
        !declaration.evidence_ids.includes(e.id),
    )
  )
    throw new Error(
      'Identiteto mora dokazovati izrecno izbrano dokazilo te deklaracije iz istega izvirnika.',
    );
  const claims = draft.claims.map((choice) => {
    const product = pool.products.find((p) => p.id === choice.productId),
      impact = pool.impacts.find((i) => i.id === choice.impactId);
    if (
      !product ||
      !impact ||
      !product.declaration_revision_ids.includes(declaration.id) ||
      impact.declaration_revision_id !== declaration.id ||
      impact.product_variant_id !== product.product_variant_id ||
      !(impact.evidence_ids ?? []).some((id) =>
        pool.evidence.some(
          (e) =>
            e.id === id &&
            e.source_document_id === source.artifact_id &&
            e.source_content_hash === source.content_hash,
        ),
      )
    )
      throw new Error(
        'Izberi točen proizvod in opazovanje, ki pripadata tej deklaraciji in izvirniku.',
      );
    return { product_ref: ref(product), impact_ref: ref(impact) };
  });
  const representation: EpdSetRt.Representation = {
    source,
    format: draft.format,
    declaration_ref: ref(declaration),
    identity_evidence_refs: evidence.map((e) => ref(e!)),
    claims,
  };
  validateContract('epd_set_rt', 'Representation', representation);
  return representation;
}
export function sourceSetInput(
  identity: EpdSetRt.DeclarationIdentity,
  representations: readonly EpdSetRt.Representation[],
  reason: string,
  previous: EpdSetRt.SourceSetDetails | null,
): EpdSetRt.SourceSetInput {
  if (
    previous &&
    (!samePin(ref(previous.source_set), previous.current_source_set_ref) ||
      !equal(identity, previous.source_set.identity))
  )
    throw new Error('Nova izdaja zahteva izrecno pripeto trenutno povezavo iste identitete EPD.');
  const input: EpdSetRt.SourceSetInput = {
    identity: structuredClone(identity),
    representations: structuredClone([...representations]),
    reason,
    expected_previous_ref: previous ? ref(previous.source_set) : null,
  };
  validateContract('epd_set_rt', 'SourceSetInput', input);
  return input;
}

export async function verifySourceSetDetails(
  details: EpdSetRt.SourceSetDetails,
  project: Base.Project,
): Promise<void> {
  validateContract('epd_set_rt', 'SourceSetDetails', details);
  const set = details.source_set;
  if (
    set.project_id !== project.project_id ||
    set.workspace_id !== project.workspace_id ||
    (await hashRecord(set)).content_hash !== set.content_hash
  )
    throw new Error('Povezava virov EPD ne pripada projektu ali nima točnega SHA-256.');
  for (const record of [details.review, details.programme_status])
    if (
      record &&
      (record.project_id !== project.project_id ||
        record.workspace_id !== project.workspace_id ||
        record.identity_key !== set.identity_key ||
        (await hashRecord(record)).content_hash !== record.content_hash)
    )
      throw new Error('Pregled ali stanje programa ne ustreza točni povezavi virov EPD.');
  if (details.review && !samePin(details.review.source_set_ref, ref(set)))
    throw new Error('Pregled pripada drugi reviziji virov EPD.');
  for (const cell of set.cells)
    for (const observation of cell.observations) {
      const representation = set.representations[observation.representation_index];
      if (
        !representation ||
        !representation.claims.some(
          (c) =>
            samePin(c.product_ref, observation.product_ref) &&
            samePin(c.impact_ref, observation.impact_ref),
        )
      )
        throw new Error(
          'Celica se ne nanaša na dejansko pripeto predstavitev in točni proizvod ter opazovanje.',
        );
    }
  if (details.programme_status && !equal(details.programme_status.identity, set.identity))
    throw new Error('Stanje programa pripada drugi identiteti EPD.');
  if (
    details.review_etag !== `"${details.review?.content_hash ?? set.content_hash}"` ||
    details.programme_etag !== `"${details.programme_status?.content_hash ?? set.content_hash}"`
  )
    throw new Error('Povezava virov EPD nima točnih preconditions pregleda in programa.');
  if (
    details.available_for_new_numeric_use &&
    (!samePin(ref(set), details.current_source_set_ref) ||
      details.review?.decision !== 'accepted' ||
      details.programme_status?.status !== 'active' ||
      !samePin(details.programme_status.source_set_ref, ref(set)))
  )
    throw new Error(
      'Potrdilo navaja razpoložljivost brez trenutnega pregleda in aktivnega programa.',
    );
}
export async function verifySourceSetCreated(
  input: EpdSetRt.SourceSetInput,
  details: EpdSetRt.SourceSetDetails,
  project: Base.Project,
): Promise<void> {
  await verifySourceSetDetails(details, project);
  const set = details.source_set;
  if (
    !equal(input.identity, set.identity) ||
    !equal(input.representations, set.representations) ||
    input.reason !== set.reason ||
    !samePin(input.expected_previous_ref, set.previous_ref) ||
    !samePin(ref(set), details.current_source_set_ref) ||
    details.review !== null
  )
    throw new Error('Potrdilo ne vsebuje točno poslanih izvirnikov, deklaracij in postavk EPD.');
}

export type CellDraft = Readonly<{
  cellKey: string;
  choice: string;
  evidenceIds: readonly string[];
  reason: string;
}>;
export const observationToken = (o: EpdSetRt.CellObservation) =>
  `${o.impact_ref.id}:${o.impact_ref.content_hash}`;
export function initialCellDecisions(set: EpdSetRt.SourceSet): CellDraft[] {
  return set.cells.map((c) => ({ cellKey: c.cell_key, choice: '', evidenceIds: [], reason: '' }));
}
export function observationText(observation: EpdSetRt.CellObservation): string {
  return `${declarationStates[observation.declaration_state]} · ${observation.value === null ? 'brez numerične vrednosti' : observation.value}`;
}
export function verifySourceSetPool(set: EpdSetRt.SourceSet, pool: EpdSourcePool): void {
  for (const representation of set.representations) {
    const declaration = pool.declarations.find((d) =>
      samePin(ref(d), representation.declaration_ref),
    );
    if (!declaration || !equal(declarationIdentity(declaration), set.identity))
      throw new Error(
        'Najprej naloži točno pripeto deklaracijo in njeno identiteto; trenutna druga izdaja je ne nadomesti.',
      );
    for (const pin of representation.identity_evidence_refs)
      if (!pool.evidence.some((e) => samePin(ref(e), pin)))
        throw new Error('Dokazilo pripete identitete še ni točno razrešeno.');
  }
  for (const cell of set.cells)
    for (const observation of cell.observations) {
      const impact = pool.impacts.find((i) => samePin(ref(i), observation.impact_ref)),
        product = pool.products.find((p) => samePin(ref(p), observation.product_ref));
      if (
        !impact ||
        !product ||
        impact.product_variant_id !== cell.scope.product_variant_id ||
        product.product_variant_id !== cell.scope.product_variant_id ||
        product.product_id !== cell.scope.product_id ||
        (product.plant_id ?? null) !== cell.scope.plant_id ||
        !equal(impact.method, cell.scope.method) ||
        impact.indicator_id !== cell.scope.indicator_id ||
        impact.module_registry_revision_id !== cell.scope.module_registry_revision_id ||
        !product.declaration_revision_ids.includes(impact.declaration_revision_id) ||
        !equal(impact.numerator_unit, cell.scope.numerator_unit) ||
        !equal([...impact.covered_module_ids].sort(), [...cell.scope.covered_module_ids].sort()) ||
        impact.source_scenario_id !== cell.scope.source_scenario_id ||
        impact.status.representativeness !== cell.scope.representativeness ||
        impact.declaration_state !== observation.declaration_state ||
        (impact.value ?? null) !== observation.value ||
        !observation.evidence_refs.every(
          (pin) =>
            (impact.evidence_ids ?? []).includes(pin.id) &&
            pool.evidence.some((e) => samePin(ref(e), pin)),
        )
      )
        throw new Error(
          'Prikazana celica ne ustreza točnemu proizvodu, opazovanju ali dokazilom. Brez pripetih izvirnih zapisov pregled ni mogoč.',
        );
    }
}
export function reviewSourceSetInput(
  details: EpdSetRt.SourceSetDetails,
  drafts: readonly CellDraft[],
  decision: 'accepted' | 'rejected',
  reason: string,
): EpdSetRt.SourceSetReviewInput {
  if (!samePin(ref(details.source_set), details.current_source_set_ref))
    throw new Error('Zgodovinske povezave ni mogoče sprejeti kot trenutne.');
  const cells: EpdSetRt.CellDecision[] =
    decision === 'rejected'
      ? []
      : details.source_set.cells.map((cell) => {
          const draft = drafts.find((d) => d.cellKey === cell.cell_key);
          if (!draft || !draft.choice || !draft.reason.trim())
            throw new Error('Vsaka celica zahteva izrecno izbiro ali izključitev in svoj razlog.');
          const selected = cell.observations.find((o) => observationToken(o) === draft.choice),
            excluding = draft.choice === 'exclude';
          if (!excluding && !selected)
            throw new Error('Izbrana vrednost ne pripada točni celici EPD.');
          const allowed = uniquePins(
            (selected ? [selected] : cell.observations).flatMap((o) => o.evidence_refs),
          );
          const evidence = draft.evidenceIds.map((id) => allowed.find((p) => p.id === id));
          if (
            !evidence.length ||
            evidence.some((e) => !e) ||
            (selected &&
              !selected.evidence_refs.every((p) => evidence.some((e) => e && samePin(e, p))))
          )
            throw new Error(
              'Izrecno pripni vsa dokazila izbrane vrednosti oziroma relevantno dokazilo izključitve.',
            );
          return {
            cell_key: cell.cell_key,
            decision: excluding ? 'exclude' : 'select',
            selected_observation_ref: selected ? selected.impact_ref : null,
            evidence_refs: evidence as Base.RevisionRef[],
            reason: draft.reason,
          };
        });
  const input: EpdSetRt.SourceSetReviewInput = {
    decision,
    cell_decisions: cells,
    reason,
    expected_source_set_ref: ref(details.source_set),
  };
  validateContract('epd_set_rt', 'SourceSetReviewInput', input);
  return input;
}
export async function verifySourceSetReviewed(
  input: EpdSetRt.SourceSetReviewInput,
  before: EpdSetRt.SourceSetDetails,
  after: EpdSetRt.SourceSetDetails,
  project: Base.Project,
): Promise<void> {
  await verifySourceSetDetails(after, project);
  const review = after.review;
  if (
    !samePin(ref(before.source_set), ref(after.source_set)) ||
    !review ||
    !samePin(review.source_set_ref, input.expected_source_set_ref) ||
    !samePin(review.previous_review_ref, before.review ? ref(before.review) : null) ||
    review.decision !== input.decision ||
    review.reason !== input.reason ||
    !equal(review.cell_decisions, input.cell_decisions)
  )
    throw new Error('Potrdilo pregleda ne vsebuje točno pregledanih celic in izbranih dokazil.');
}

export type ProgrammeDraft = Readonly<{
  status: EpdSetRt.ProgrammeStatusInput['status'];
  checkedAt: string;
  authority: EpdSetRt.ProgrammeStatusInput['authority_basis'] | '';
  uri: string;
  evidenceIds: readonly string[];
  reason: string;
}>;
export function programmeStatusInput(
  details: EpdSetRt.SourceSetDetails,
  draft: ProgrammeDraft,
  evidence: readonly Base.Evidence[],
  now: string,
): EpdSetRt.ProgrammeStatusInput {
  const checkedAt = draft.checkedAt.length === 16 ? `${draft.checkedAt}:00Z` : draft.checkedAt;
  if (
    !draft.authority ||
    !Number.isFinite(Date.parse(checkedAt)) ||
    Date.parse(checkedAt) > Date.parse(now) ||
    (details.programme_status &&
      Date.parse(checkedAt) < Date.parse(details.programme_status.checked_at))
  )
    throw new Error(
      'Izberi uradno podlago in veljaven čas preverjanja, ki ni v prihodnosti ali pred prejšnjim pregledom.',
    );
  const refs = draft.evidenceIds.map((id) => evidence.find((e) => e.id === id));
  if (
    !refs.length ||
    refs.some(
      (e) =>
        !e ||
        !e.source_text.includes(details.source_set.identity.program_document_id) ||
        !e.source_text.includes(draft.uri),
    )
  )
    throw new Error(
      'Stanje programa zahteva izrecno dokazilo, ki navaja ta dokument EPD in naslov programa.',
    );
  const input: EpdSetRt.ProgrammeStatusInput = {
    status: draft.status,
    checked_at: checkedAt,
    authority_basis: draft.authority,
    programme_uri: draft.uri,
    evidence_refs: refs.map((e) => ref(e!)),
    reason: draft.reason,
    expected_previous_ref: details.programme_status ? ref(details.programme_status) : null,
    expected_source_set_ref: ref(details.source_set),
  };
  validateContract('epd_set_rt', 'ProgrammeStatusInput', input);
  return input;
}
export async function verifyProgrammeRecorded(
  input: EpdSetRt.ProgrammeStatusInput,
  before: EpdSetRt.SourceSetDetails,
  after: EpdSetRt.SourceSetDetails,
  project: Base.Project,
): Promise<void> {
  await verifySourceSetDetails(after, project);
  const status = after.programme_status;
  if (
    !samePin(ref(before.source_set), ref(after.source_set)) ||
    !status ||
    !samePin(status.source_set_ref, input.expected_source_set_ref) ||
    !samePin(status.previous_ref, input.expected_previous_ref) ||
    status.status !== input.status ||
    status.checked_at !== input.checked_at ||
    status.authority_basis !== input.authority_basis ||
    status.programme_uri !== input.programme_uri ||
    status.reason !== input.reason ||
    !equal(status.evidence_refs, input.evidence_refs)
  )
    throw new Error('Potrdilo stanja programa ne vsebuje točno pregledane uradne podlage.');
}
