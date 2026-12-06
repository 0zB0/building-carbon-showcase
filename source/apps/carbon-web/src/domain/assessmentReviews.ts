import type { Ui } from '@building-carbon/contracts';
import { ApiError } from '../api/errors';
import { hashRecord, wholeLifeRecordHash } from './canonical';

export type FrozenInputReview = Ui.AssessmentInputReviewPage['items'][number];
export async function verifyFrozenInputReview(
  item: FrozenInputReview,
  context: { project_id: string; workspace_id: string },
): Promise<void> {
  const decision = item.review_decision;
  const hash =
    'review_namespace' in item
      ? await wholeLifeRecordHash(decision)
      : (await hashRecord(decision)).content_hash;
  if (
    decision.id !== item.review_revision.id ||
    hash !== item.review_revision.content_hash ||
    ('content_hash' in decision && decision.content_hash !== hash)
  )
    throw new ApiError(
      502,
      'ASSESSMENT_REVIEW_HASH_MISMATCH',
      'Vsebina pregleda se ne ujema z zamrznjeno revizijo.',
    );
  if (
    'review_kind' in item &&
    item.review_kind === 'InputAcceptanceReview' &&
    (item.review_decision.project_id !== context.project_id ||
      item.review_decision.workspace_id !== context.workspace_id)
  )
    throw new ApiError(
      502,
      'ASSESSMENT_REVIEW_CONTEXT_MISMATCH',
      'Razširjeni pregled ne pripada izbranemu projektu in delovnemu prostoru.',
    );
}
export function frozenReviewDescription(item: FrozenInputReview) {
  if (!('review_namespace' in item))
    return {
      family: 'Osnovni pregled',
      subject: item.review_decision.subject_type,
      scope: item.review_decision.approval_scope,
      hash: item.review_decision.subject_content_hash,
      hashLabel: 'Revizija predmeta',
    };
  if (item.review_kind === 'InputAcceptanceReview')
    return {
      family: 'Sprejem razširjenega vhoda',
      subject: item.review_decision.subject.definition,
      scope: 'Sprejem točnega vira',
      hash: item.review_decision.subject.revision.content_hash,
      hashLabel: 'Revizija predmeta',
    };
  return {
    family: 'Dokazni pregled razširjenega vhoda',
    subject: item.review_decision.reviewed_subject.definition,
    scope: 'Pregled interpretirane vrednosti',
    hash: item.review_decision.interpreted_value_hash,
    hashLabel: 'Interpretirana vrednost',
  };
}
