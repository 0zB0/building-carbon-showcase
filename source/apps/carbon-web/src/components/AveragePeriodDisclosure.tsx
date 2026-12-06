import { t, useLocale } from '../i18n';
import { useQuery } from '@tanstack/react-query';
import type { AverageRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { validateContract } from '../api/client';
import { DataTable } from './DataTable';
import { Busy, ErrorNotice, Hash, Notice, Panel } from './ui';
import { AveragePeriodDisclosureV2, useAveragePeriodSummaryV2 } from './AveragePeriodDisclosureV2';

export function verifyAveragePeriodView(
  value: AverageRt.PeriodAttributionView,
  expected: { workspaceId: string; projectId: string; snapshotId: string; resultHash: string },
): void {
  validateContract('average_rt', 'PeriodAttributionView', value);
  if (
    value.workspace_id !== expected.workspaceId ||
    value.project_id !== expected.projectId ||
    value.snapshot_id !== expected.snapshotId ||
    value.result_hash !== expected.resultHash ||
    (!value.capture && value.attributions.length !== 0)
  )
    throw new Error('Časovna pripisovanja ne pripadajo izbranemu rezultatu in projektu.');
  const owners = new Set<string>();
  for (const row of value.attributions) {
    const key = `${row.report_set_id}/${row.stable_line_key}`;
    if (owners.has(key)) throw new Error('Ista vrstica ima več časovnih pripisov.');
    owners.add(key);
  }
}

export function AveragePeriodDisclosure({
  snapshotId,
  resultHash,
}: {
  snapshotId: string;
  resultHash: string;
}) {
  useLocale();
  const discovery = useAveragePeriodSummaryV2({ snapshotId, resultHash });
  if (discovery.isPending)
    return (
      <Panel>
        <Busy>{t('Preverjam vrsto obdobnega zajema …')}</Busy>
      </Panel>
    );
  if (discovery.isError)
    return (
      <Panel>
        <h2>{t('Obdobni zajem ni preverjen')}</h2>
        <ErrorNotice error={discovery.error} retry={() => void discovery.refetch()} />
      </Panel>
    );
  return discovery.data.capture_revision ? (
    <AveragePeriodDisclosureV2
      snapshotId={snapshotId}
      resultHash={resultHash}
      preparedSummary={discovery.data}
    />
  ) : (
    <AveragePeriodDisclosureV1 snapshotId={snapshotId} resultHash={resultHash} />
  );
}

function AveragePeriodDisclosureV1({
  snapshotId,
  resultHash,
}: {
  snapshotId: string;
  resultHash: string;
}) {
  useLocale();
  const { project } = useProject(),
    { api } = useApp();
  const query = useQuery({
    queryKey: ['average-period-attributions', project.project_id, snapshotId, resultHash],
    retry: false,
    queryFn: async ({ signal }) => {
      const value = (
        await api.call('getAverageReplacementAttributions', {
          path: { snapshot_id: snapshotId },
          signal,
        })
      ).data;
      verifyAveragePeriodView(value, {
        workspaceId: project.workspace_id,
        projectId: project.project_id,
        snapshotId,
        resultHash,
      });
      return value;
    },
  });
  if (query.isPending)
    return (
      <Panel>
        <Busy>{t('Preverjam časovne pripise rezultata …')}</Busy>
      </Panel>
    );
  if (query.isError)
    return (
      <Panel>
        <h2>{t('Časovni pripisi niso preverjeni')}</h2>
        <ErrorNotice error={query.error} retry={() => void query.refetch()} />
      </Panel>
    );
  if (!query.data.capture) return null;
  return (
    <Panel>
      <h2>{t('Povprečna proizvodnja zamenjav skozi obdobje')}</h2>
      <Notice tone="warning">
        {t(
          'Nenormativni inženirski model. B4 obsega samo proizvodnjo zamenjav; prevoz, vgradnja, odpadki in končna obdelava so zunaj tega modela. To ni celovit B4 ali celoten življenjski cikel stavbe.',
        )}
      </Notice>
      <p>
        {t(
          'Spodnji prispevek velja za celotno navedeno obdobje. Prvotna namestitev v letu 0 je izvorna povezava. Model ne določa datumov fizičnih zamenjav ali zgodovine končne vgrajenega stanja.',
        )}
      </p>
      <DataTable
        caption={t('Obdobje pripisa proizvodnje zamenjav B4')}
        data={query.data.attributions}
        columns={[
          { key: 'module', title: 'Modul', value: (r) => r.reporting_module_id },
          {
            key: 'period',
            title: 'Celotno obdobje',
            value: (r) => `${r.period_start_years}–${r.period_end_years} let`,
          },
          { key: 'count', title: 'Povprečno število zamenjav', value: (r) => r.replacement_count },
          { key: 'scope', title: 'Vključeni proces', value: () => 'Proizvodnja zamenjav' },
          {
            key: 'source',
            title: 'Pripeti model in vrstica',
            value: (r) => `${r.model_revision.content_hash} / ${r.stable_line_key}`,
            render: (r) => (
              <details>
                <summary>{t('Model, vezava in izvor')}</summary>
                <p>
                  {t('Model: ')}
                  <Hash value={r.model_revision.content_hash} />
                </p>
                <p>
                  {t('Vezava: ')}
                  <Hash value={r.binding_revision.content_hash} />
                </p>
                <p>
                  {t('Izvor: ')}
                  <Hash value={r.source_anchor_revision.content_hash} />
                </p>
                <p>
                  {t('Izvorni faktor: ')}
                  <Hash value={r.original_factor_revision.content_hash} />
                </p>
                <p>
                  {t('Izpeljani faktor: ')}
                  <Hash value={r.derived_factor_revision.content_hash} />
                </p>
                <p>
                  {t('Vrstica: ')}
                  <Hash value={r.stable_line_key} />
                </p>
              </details>
            ),
          },
        ]}
      />
      <p>
        {t('Zajem ob objavi: ')}
        <Hash value={query.data.capture.content_hash} />
      </p>
    </Panel>
  );
}
