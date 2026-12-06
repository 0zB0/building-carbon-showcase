import type { Base, Ui } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { canonicalBase, hashRecord, sha256 } from './canonical';
import { ref } from './inventory';

export type RecommendationResource = Extract<
  Base.RevisionedResource,
  { resource_type: 'recommendation_revisions' }
>;
export type RecommendationIntent = {
  project: Base.Project;
  parent: Ui.ScenarioSummary;
  recommendation: Base.RecommendationRevision;
  request: Base.ChangePreviewRequest;
};
const samePin = (a: Base.RevisionRef, b: Base.RevisionRef) =>
  a.id === b.id && a.content_hash === b.content_hash;
const same = (a: unknown, b: unknown) => canonicalBase(a) === canonicalBase(b);

export async function recommendationChoices(
  project: Base.Project,
  resource: RecommendationResource,
) {
  validateContract('base', 'RevisionedResource', resource);
  if (
    resource.project_id !== project.project_id ||
    resource.workspace_id !== project.workspace_id ||
    resource.content_hash !== (await hashRecord(resource)).content_hash
  )
    throw new Error(
      'Shranjena priporočila ne pripadajo izbranemu projektu ali nimajo točne vsebine.',
    );
  const ids = new Set<string>(),
    logical = new Set<string>();
  for (const row of resource.payload) {
    if (
      row.project_id !== project.project_id ||
      row.workspace_id !== project.workspace_id ||
      row.content_hash !== (await hashRecord(row)).content_hash ||
      ids.has(row.id) ||
      logical.has(row.recommendation_id)
    )
      throw new Error('Priporočila vsebujejo spremenjene, tuje ali dvoumne revizije.');
    ids.add(row.id);
    logical.add(row.recommendation_id);
  }
  return resource.payload;
}

export function recommendationIntent(
  project: Base.Project,
  resources: readonly Base.RevisionedResource[],
  parent: Ui.ScenarioSummary,
  recommendation: Base.RecommendationRevision,
  reason: string,
): RecommendationIntent {
  validateContract('base', 'RecommendationRevision', recommendation);
  if (
    !parent.current_head ||
    parent.project_id !== project.project_id ||
    parent.workspace_id !== project.workspace_id ||
    recommendation.project_id !== project.project_id ||
    recommendation.workspace_id !== project.workspace_id ||
    recommendation.state !== 'ready_for_design_decision' ||
    recommendation.decision ||
    !recommendation.immutable ||
    !recommendation.baseline_preserved ||
    recommendation.unresolved_conditions.length ||
    !recommendation.changes.length ||
    recommendation.comparison.status !== 'comparable' ||
    !reason.trim()
  )
    throw new Error(
      'Izberi trenutno izhodišče, pripravljeno priporočilo in izrecen razlog odločitve.',
    );
  const current = resources.find((r) => r.resource_type === 'recommendation_revisions');
  if (
    !current ||
    current.resource_type !== 'recommendation_revisions' ||
    !current.payload.some((r) => samePin(ref(r), ref(recommendation)))
  )
    throw new Error('Izbrano priporočilo ni v pripetem trenutnem naboru.');
  const request: Base.ChangePreviewRequest = {
    base_scenario_revision: ref(parent),
    changes: structuredClone(recommendation.changes),
    reason: reason.trim(),
    proposed_input_state: {
      base_project_revision: ref(project),
      resource_revision_refs: resources.map((r) => ({
        resource_type: r.resource_type,
        revision: ref(r),
      })),
      dataset_revision_refs: project.active_dataset_revision_refs,
    },
  };
  validateContract('base', 'ChangePreviewRequest', request);
  return structuredClone({ project, parent, recommendation, request });
}

export async function verifyRecommendationPreview(
  intent: RecommendationIntent,
  preview: Base.ChangePreview,
) {
  validateContract('base', 'ChangePreview', preview);
  const body = Object.fromEntries(
    Object.entries(preview).filter(
      ([key]) => !['id', 'created_at', 'created_by', 'preview_hash', 'expires_at'].includes(key),
    ),
  );
  if (
    preview.workspace_id !== intent.project.workspace_id ||
    preview.project_id !== intent.project.project_id ||
    !samePin(preview.base_scenario_revision, intent.request.base_scenario_revision) ||
    !samePin(preview.project_revision, ref(intent.project)) ||
    !same(preview.changes, intent.recommendation.changes) ||
    !same(preview.proposed_input_state, intent.request.proposed_input_state) ||
    (await sha256(canonicalBase(body))) !== preview.preview_hash
  )
    throw new Error(
      'Predogled ne vsebuje točno izbranega priporočila, izhodišča in pripetih virov.',
    );
  return preview;
}
export function recommendationCommit(
  intent: RecommendationIntent,
  preview: Base.ChangePreview,
): Base.ScenarioCreateRequest {
  if (
    !preview.committable ||
    preview.required_reviews.length ||
    preview.unresolved_conditions.length ||
    Date.parse(preview.expires_at) <= Date.now()
  )
    throw new Error('Pred potrditvijo opravi zahtevane preglede in pripravi veljaven predogled.');
  const body: Base.ScenarioCreateRequest = {
    parent_revision_id: intent.parent.id,
    baseline_revision_id: intent.recommendation.baseline_snapshot.scenario_revision.id,
    changes: preview.changes,
    expected_preview_hash: preview.preview_hash,
    reason: intent.request.reason,
    source_recommendation_revision: ref(intent.recommendation),
    ...preview.proposed_input_state,
  };
  validateContract('base', 'ScenarioCreateRequest', body);
  return body;
}

export async function verifyRecommendationAcceptance(
  intent: RecommendationIntent,
  preview: Base.ChangePreview,
  result: Base.ScenarioCreationResult,
) {
  validateContract('base', 'ScenarioCreationResult', result);
  const scenario = result.scenario_revision,
    accepted = result.accepted_recommendation_revision,
    original = intent.recommendation;
  if (
    !accepted ||
    accepted.id === original.id ||
    accepted.recommendation_id !== original.recommendation_id ||
    accepted.version !== original.version + 1 ||
    accepted.state !== 'accepted_for_design' ||
    accepted.project_id !== intent.project.project_id ||
    accepted.workspace_id !== intent.project.workspace_id ||
    accepted.content_hash !== (await hashRecord(accepted)).content_hash ||
    !accepted.decision ||
    accepted.decision.decision !== 'accepted_for_design' ||
    accepted.decision.reason !== intent.request.reason ||
    !accepted.decision.created_scenario_revision ||
    !samePin(accepted.decision.created_scenario_revision, ref(scenario)) ||
    scenario.id === original.baseline_snapshot.scenario_revision.id ||
    scenario.content_hash !== (await hashRecord(scenario)).content_hash ||
    scenario.project_id !== intent.project.project_id ||
    scenario.workspace_id !== intent.project.workspace_id ||
    !scenario.parent_revision ||
    !samePin(scenario.parent_revision, ref(intent.parent)) ||
    !scenario.baseline_revision ||
    !samePin(scenario.baseline_revision, original.baseline_snapshot.scenario_revision) ||
    !same(scenario.changes, original.changes) ||
    scenario.committed_preview_hash !== preview.preview_hash ||
    !samePin(scenario.base_project_revision, preview.proposed_input_state.base_project_revision) ||
    !same(
      {
        resource_revision_refs: scenario.resource_revision_refs,
        dataset_revision_refs: scenario.dataset_revision_refs,
      },
      {
        resource_revision_refs: preview.proposed_input_state.resource_revision_refs,
        dataset_revision_refs: preview.proposed_input_state.dataset_revision_refs,
      },
    ) ||
    !result.change_preview ||
    result.change_preview.id !== preview.id ||
    result.change_preview.preview_hash !== preview.preview_hash
  )
    throw new Error(
      'Potrdilo ne dokazuje atomske potrditve izbranega priporočila in nove scenarijske revizije.',
    );
  const omit = (value: Base.RecommendationRevision) =>
    Object.fromEntries(
      Object.entries(value).filter(
        ([key]) =>
          ![
            'id',
            'created_at',
            'created_by',
            'version',
            'state',
            'decision',
            'content_hash',
          ].includes(key),
      ),
    );
  if (!same(omit(accepted), omit(original)))
    throw new Error(
      'Potrjeno priporočilo spreminja prvotno primerjavo, izhodišče ali pregledane spremembe.',
    );
  return result;
}
