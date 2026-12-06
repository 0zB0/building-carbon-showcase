import { t, useLocale } from '../i18n';
import { useSnapshotSourceRead } from './SnapshotSourceLane';
import { useQuery } from '@tanstack/react-query';
import type { WaterCycleRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { validateContract } from '../api/client';
import { hashRecord } from '../domain/canonical';
import { samePin } from '../domain/epdSourceSets';
import { Busy, ErrorNotice, Hash, Panel } from './ui';
import { WaterCycleAttribution } from './WaterCycleAttribution';

export async function verifyWaterSourceChecks(
  view: WaterCycleRt.SourceChecksView,
  expected: {
    workspaceId: string;
    projectId: string;
    snapshotId: string;
    inputHash: string;
    resultHash: string;
  },
): Promise<void> {
  validateContract('water_cycle_rt', 'SourceChecksView', view);
  const pin = view.snapshot;
  if (
    pin.snapshot_id !== expected.snapshotId ||
    pin.result_hash !== expected.resultHash ||
    pin.input_hash !== expected.inputHash
  )
    throw new Error('Vodni prikaz ni pripet na izbrani rezultat.');
  const capture = view.capture;
  if (
    capture &&
    (capture.workspace_id !== expected.workspaceId ||
      capture.project_id !== expected.projectId ||
      capture.snapshot.snapshot_id !== expected.snapshotId ||
      capture.snapshot.result_hash !== expected.resultHash ||
      capture.snapshot.input_hash !== expected.inputHash ||
      !samePin(capture.snapshot.index_revision, pin.index_revision) ||
      (await hashRecord(capture)).content_hash !== capture.content_hash)
  )
    throw new Error('Zgodovinski vodni zajem nima točnega obsega in nespremenljivega pečata.');
}

export function WaterCycleDisclosure(props: {
  snapshotId: string;
  inputHash: string;
  resultHash: string;
}) {
  useLocale();
  const { api } = useApp(),
    { project } = useProject();
  const sourceRead = useSnapshotSourceRead();
  const checks = useQuery({
    queryKey: [
      'water-cycle-snapshot',
      project.workspace_id,
      project.project_id,
      props.snapshotId,
      props.inputHash,
      props.resultHash,
    ],
    queryFn: async ({ signal }) => {
      const value = (
        await sourceRead(signal, () =>
          api.call('getWaterCycleSourceChecks', {
            path: { snapshot_id: props.snapshotId },
            query: { result_hash: props.resultHash },
            signal,
          }),
        )
      ).data;
      await verifyWaterSourceChecks(value, {
        workspaceId: project.workspace_id,
        projectId: project.project_id,
        ...props,
      });
      return value;
    },
    retry: false,
    gcTime: 0,
  });
  if (checks.isPending) return <Busy>{t('Preverjam zgodovinska vodna dokazila …')}</Busy>;
  if (checks.error)
    return (
      <ErrorNotice
        error={checks.error}
        retry={() => {
          void checks.refetch();
        }}
      />
    );
  const capture = checks.data?.capture;
  if (!capture) return null;
  return (
    <Panel>
      <h2>{t('Voda: dokazila izbranega izračuna')}</h2>
      <p>
        {t(
          'Prikaz uporablja bilanco in odobritve ob tem izračunu. Poznejše spremembe projektnih virov ga ne nadomestijo.',
        )}
      </p>
      <p>
        {t('Pripeti zajem: ')}
        <Hash value={capture.content_hash} /> · {capture.binding_revisions.length} {t('vezav.')}
      </p>
      {capture.attributions.map((view) => (
        <section key={`${view.cycle_id}/${view.model_id}`}>
          <WaterCycleAttribution view={view} />
        </section>
      ))}
    </Panel>
  );
}
