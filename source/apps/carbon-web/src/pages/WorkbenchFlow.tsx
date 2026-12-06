import { useLocale } from '../i18n';
import type { Base } from '@building-carbon/contracts';
import type { ReviewArtifact, ReviewSource } from '../domain/review';
import { useWorkbenchSession } from '../components/WorkbenchSession';
import { WorkbenchReview } from '../components/WorkbenchReview';
import { WorkbenchCalculation } from '../components/WorkbenchCalculation';
import { AssessmentBoundary } from './ProjectInputs';
import { ResourceEditor } from './Resources';
import { Matching } from './Sources';
import { Alternatives, Compare, Reports } from './Results';
import { useCoreScenarios } from '../data';
import { useProject } from '../App';

export default function WorkbenchFlow(props: {
  evidence: Base.Evidence[];
  records: ReviewSource[];
  artifacts: ReviewArtifact[];
}) {
  useLocale();
  const session = useWorkbenchSession(),
    { project } = useProject();
  const scenarios = useCoreScenarios(project.project_id);
  const step = session.journey.step;
  if (step === 'review') return <WorkbenchReview {...props} />;
  if (step === 'scope')
    return (
      <>
        <AssessmentBoundary />
        <ResourceEditor type="lifecycle_plan" />
      </>
    );
  if (step === 'matching') {
    const id =
      session.journey.scenarioId ??
      scenarios.data?.items.find((s) => s.current_head && !s.parent_revision)?.id ??
      '';
    return (
      <>
        <WorkbenchCalculation prepareOnly />
        <Matching
          workbench={{
            scenarioId: id,
            draft: session.journey.matching,
            onDraft: (matching) => session.setJourney((old) => ({ ...old, matching })),
          }}
        />
      </>
    );
  }
  if (step === 'calculation') return <WorkbenchCalculation />;
  if (step === 'comparison')
    return (
      <>
        <Alternatives initialParentId={session.journey.scenarioId} />
        <Compare initialBaselineId={session.journey.calculation?.resultId} />
      </>
    );
  if (step === 'report')
    return <Reports initialSnapshotId={session.journey.calculation?.resultId} />;
  return null;
}
