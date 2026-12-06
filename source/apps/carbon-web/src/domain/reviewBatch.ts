import type { Base, ReviewBatchRt } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { hashRecord } from './canonical';
import { ref } from './inventory';
import { createReviewDependencyReader } from './review';
import type { ReviewArtifact, ReviewSource } from './review';

export type BatchSubject =
  | { definition: 'Evidence'; record: Base.Evidence }
  | { definition: 'QuantityObservation'; record: Base.QuantityObservation };
const scopes = {
  Evidence: {
    type: 'evidence_anchor',
    scope: 'evidence_anchor',
    fields: ['/locator', '/source_text', '/supported_claim'],
  },
  QuantityObservation: {
    type: 'quantity_observation',
    scope: 'quantity_value',
    fields: ['/value', '/unit', '/measurement_basis', '/net_gross'],
  },
} as const;

export async function prepareReviewBatch(
  project: Base.Project,
  subjects: readonly BatchSubject[],
  records: readonly ReviewSource[],
  artifacts: readonly ReviewArtifact[],
  decision: Base.ReviewRequest['decision'],
  reason: string,
  signal?: AbortSignal,
): Promise<ReviewBatchRt.ReviewBatchRequest> {
  if (
    !reason.trim() ||
    subjects.length === 0 ||
    subjects.length > 200 ||
    new Set(subjects.map((s) => s.record.id)).size !== subjects.length ||
    subjects.some((s) => s.definition !== subjects[0].definition)
  )
    throw new Error('Izberi od 1 do 200 različnih zapisov iste vrste in navedi razlog.');
  if ((await hashRecord(project)).content_hash !== project.content_hash)
    throw new Error('Projekt nima točnega vsebinskega pečata.');
  const items: ReviewBatchRt.ReviewBatchItem[] = [];
  const readDependencies = createReviewDependencyReader(records, artifacts);
  for (const subject of subjects) {
    signal?.throwIfAborted();
    if (subject.record.workspace_id !== project.workspace_id)
      throw new Error('Predmet pregleda ne pripada delovnemu prostoru.');
    if (
      decision === 'accepted' &&
      subject.definition === 'QuantityObservation' &&
      subject.record.status.review !== 'accepted'
    )
      throw new Error(
        'Količina najprej potrebuje ločeno shranjeno revizijo s predlaganim sprejetim stanjem.',
      );
    const config = scopes[subject.definition];
    const dependency_hashes =
      subject.definition === 'Evidence'
        ? await readDependencies('Evidence', subject.record)
        : await readDependencies('QuantityObservation', subject.record);
    items.push({
      previous_review_revision: null,
      request: {
        subject_type: config.type,
        approval_scope: config.scope,
        field_paths: config.fields,
        decision,
        reason,
        subject_revision: ref(subject.record),
        reviewed_content_hash: subject.record.content_hash,
        interpreted_value_hash: subject.record.content_hash,
        dependency_hashes,
      },
    });
  }
  signal?.throwIfAborted();
  const value: ReviewBatchRt.ReviewBatchRequest = {
    project_revision: ref(project),
    scenario_revision: null,
    items,
  };
  validateContract('review_batch_rt', 'ReviewBatchRequest', value);
  return value;
}

const samePin = (a: Base.RevisionRef | null, b: Base.RevisionRef | null) =>
  a === null || b === null ? a === b : a.id === b.id && a.content_hash === b.content_hash;
const sameSet = (a: readonly string[], b: readonly string[]) =>
  a.length === b.length && new Set(a).size === a.length && a.every((s) => b.includes(s));

export async function verifyStoredReviewBatch(
  receipt: ReviewBatchRt.ReviewBatchReceipt,
  project: Base.Project,
): Promise<void> {
  validateContract('review_batch_rt', 'ReviewBatchReceipt', receipt);
  if (
    receipt.project_id !== project.project_id ||
    receipt.workspace_id !== project.workspace_id ||
    (await hashRecord(receipt)).content_hash !== receipt.content_hash
  )
    throw new Error('Potrdilo paketnega pregleda nima točnega projekta ali pečata.');
  const ids = new Set<string>(),
    reviewIds = new Set<string>(),
    types = new Set<string>();
  for (const item of receipt.items) {
    const review = item.review_decision;
    if (
      review.workspace_id !== project.workspace_id ||
      reviewIds.has(review.id) ||
      ids.has(review.subject_id) ||
      review.subject_id !== review.subject_revision.id ||
      review.subject_content_hash !== review.subject_revision.content_hash ||
      !samePin(ref(await hashRecord(review)), item.review_revision)
    )
      throw new Error('Potrdilo ne vsebuje točnih različnih nespremenljivih pregledov.');
    ids.add(review.subject_id);
    reviewIds.add(review.id);
    types.add(review.subject_type);
  }
  if (types.size !== 1) throw new Error('Potrdilo združuje različne vrste pregledov.');
}

export async function verifyReviewBatchReceipt(
  receipt: ReviewBatchRt.ReviewBatchReceipt,
  request: ReviewBatchRt.ReviewBatchRequest,
  project: Base.Project,
): Promise<void> {
  await verifyStoredReviewBatch(receipt, project);
  if (
    !samePin(receipt.project_revision, request.project_revision) ||
    !samePin(receipt.scenario_revision, request.scenario_revision) ||
    receipt.items.length !== request.items.length
  )
    throw new Error('Potrdilo se ne ujema z izrecno zahtevanim paketom.');
  for (let i = 0; i < request.items.length; i++) {
    const expected = request.items[i].request,
      actual = receipt.items[i].review_decision;
    if (
      !samePin(actual.subject_revision, expected.subject_revision) ||
      actual.decision !== expected.decision ||
      actual.subject_type !== expected.subject_type ||
      actual.approval_scope !== expected.approval_scope ||
      actual.reason !== expected.reason ||
      actual.interpreted_value_hash !== expected.interpreted_value_hash ||
      actual.subject_content_hash !== expected.reviewed_content_hash ||
      !sameSet(actual.field_paths, expected.field_paths) ||
      !sameSet(actual.dependency_hashes, expected.dependency_hashes)
    )
      throw new Error('Strežnik ni potrdil vseh točno izbranih odločitev in njihovih dokazov.');
  }
}
