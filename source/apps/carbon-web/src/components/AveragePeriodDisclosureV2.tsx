import { t, useLocale } from '../i18n';
import { useSnapshotSourceRead } from './SnapshotSourceLane';
import { useState } from 'react';
import { useQuery } from '@tanstack/react-query';
import type { AverageV2Rt, Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { validateContract } from '../api/client';
import { samePin } from '../domain/epdSourceSets';
import { DataTable } from './DataTable';
import { Busy, Button, ErrorNotice, Hash, Notice, Panel } from './ui';

type ExpectedSnapshot = Readonly<{
  workspaceId: string;
  projectId: string;
  snapshotId: string;
  resultHash: string;
}>;

export function verifyAveragePeriodSummaryV2(
  summary: AverageV2Rt.PeriodSummary,
  expected: ExpectedSnapshot,
): void {
  validateContract('average_v2_rt', 'PeriodSummary', summary);
  const captured = summary.capture_revision !== null;
  if (
    summary.workspace_id !== expected.workspaceId ||
    summary.project_id !== expected.projectId ||
    summary.snapshot.id !== expected.snapshotId ||
    summary.snapshot.result_hash !== expected.resultHash ||
    (captured &&
      (!summary.period || !summary.process_scope || !summary.terminal_instance_history)) ||
    (!captured &&
      (summary.attribution_count !== 0 ||
        summary.period !== null ||
        summary.process_scope !== null ||
        summary.terminal_instance_history !== null))
  )
    throw new Error('Obdobni zajem ne pripada izbranemu rezultatu ali nima doslednega obsega.');
}

export function verifyAveragePeriodRowsV2(
  page: AverageV2Rt.PeriodRows,
  summary: AverageV2Rt.PeriodSummary,
  expectedOffset: number,
): void {
  validateContract('average_v2_rt', 'PeriodRows', page);
  if (
    page.workspace_id !== summary.workspace_id ||
    page.project_id !== summary.project_id ||
    page.snapshot.namespace !== summary.snapshot.namespace ||
    page.snapshot.id !== summary.snapshot.id ||
    page.snapshot.input_hash !== summary.snapshot.input_hash ||
    page.snapshot.result_hash !== summary.snapshot.result_hash ||
    !page.capture_revision ||
    !summary.capture_revision ||
    !samePin(page.capture_revision, summary.capture_revision) ||
    page.offset !== expectedOffset ||
    page.total_count !== summary.attribution_count ||
    page.offset + page.items.length > page.total_count ||
    page.offset + page.items.length < page.total_count !== (page.next_cursor !== null) ||
    (page.next_cursor !== null && page.items.length === 0)
  )
    throw new Error('Stran obdobnih pripisov ne ustreza točnemu zajemu in položaju.');
  const owners = new Set<string>();
  for (const row of page.items) {
    const owner = `${row.report_set_id}/${row.stable_line_key}`;
    if (
      owners.has(owner) ||
      row.period_start_years !== summary.period?.start_years ||
      row.period_end_years !== summary.period?.end_years
    )
      throw new Error('Obdobni pripis je podvojen ali ima drugo obdobje.');
    owners.add(owner);
  }
}

export function useAveragePeriodSummaryV2(
  {
    snapshotId,
    resultHash,
  }: {
    snapshotId: string;
    resultHash: string;
  },
  enabled = true,
) {
  const { project } = useProject(),
    { api, session } = useApp();
  const sourceRead = useSnapshotSourceRead();
  return useQuery({
    queryKey: [
      'average-v2-period',
      session.subject,
      project.workspace_id,
      project.project_id,
      snapshotId,
      resultHash,
    ],
    enabled,
    gcTime: 0,
    retry: false,
    queryFn: async ({ signal }) => {
      const value = (
        await sourceRead(signal, () =>
          api.call('getAverageReplacementPeriodSummaryV2', {
            path: { snapshot_id: snapshotId },
            signal,
          }),
        )
      ).data;
      verifyAveragePeriodSummaryV2(value, {
        workspaceId: project.workspace_id,
        projectId: project.project_id,
        snapshotId,
        resultHash,
      });
      return value;
    },
  });
}

type PeriodProps = {
  snapshotId: string;
  resultHash: string;
  preparedSummary?: AverageV2Rt.PeriodSummary;
};

export function AveragePeriodDisclosureV2(props: PeriodProps) {
  useLocale();
  const { project } = useProject(),
    { session } = useApp();
  return (
    <PeriodView
      key={`${session.subject}/${project.workspace_id}/${project.project_id}/${props.snapshotId}/${props.resultHash}`}
      {...props}
    />
  );
}

function PeriodView({ snapshotId, resultHash, preparedSummary }: PeriodProps) {
  useLocale();
  const { project } = useProject(),
    { api, session } = useApp();
  const sourceRead = useSnapshotSourceRead();
  const [pages, setPages] = useState<Array<{ cursor?: string; offset: number }>>([{ offset: 0 }]);
  const current = pages.at(-1)!;
  const summary = useAveragePeriodSummaryV2({ snapshotId, resultHash }, !preparedSummary);
  const value = preparedSummary ?? summary.data;
  const rows = useQuery({
    queryKey: [
      'average-v2-period-rows',
      session.subject,
      project.workspace_id,
      project.project_id,
      snapshotId,
      resultHash,
      value?.capture_revision?.content_hash,
      current.cursor,
    ],
    enabled: !!value?.capture_revision,
    gcTime: 0,
    retry: false,
    queryFn: async ({ signal }) => {
      const page = (
        await sourceRead(signal, () =>
          api.call('getAverageReplacementPeriodRowsV2', {
            path: { snapshot_id: snapshotId },
            query: { limit: 200, ...(current.cursor ? { cursor: current.cursor } : {}) },
            signal,
          }),
        )
      ).data;
      verifyAveragePeriodRowsV2(page, value!, current.offset);
      if (page.next_cursor && pages.some((p) => p.cursor === page.next_cursor))
        throw new Error('Strežnik je ponovil prejšnji kazalec strani.');
      return page;
    },
  });
  if (!value && summary.isPending)
    return (
      <Panel>
        <Busy>{t('Preverjam zajem povprečnih zamenjav …')}</Busy>
      </Panel>
    );
  if (!value && summary.isError)
    return (
      <Panel>
        <h2>{t('Obdobni zajem ni preverjen')}</h2>
        <ErrorNotice error={summary.error} retry={() => void summary.refetch()} />
      </Panel>
    );
  if (!value?.capture_revision) return null;
  return (
    <Panel>
      <h2>{t('Povprečna proizvodnja zamenjav skozi obdobje')}</h2>
      <Notice tone="warning">
        {t(
          'Nenormativni inženirski model. B4 obsega proizvodnjo zamenjav v celotnem obdobju. Prevoz, vgradnja, odpadki in končna obdelava zahtevajo ločene podatke. Ta model ne določa datumov fizičnih zamenjav ali končnega vgrajenega stanja.',
        )}
      </Notice>
      <p>
        {t('Obdobje ')}
        {value.period?.start_years}–{value.period?.end_years}
        {t(' let. Prvotna namestitev v letu 0 ostane izvorna povezava.')}
      </p>
      <p>
        {t('Skupaj ')}
        {value.attribution_count}
        {t(' pripisov v zajemu. Prikaz nalaga največ 200 na stran.')}
      </p>
      {rows.isPending ? (
        <Busy>{t('Nalagam stran pripisov …')}</Busy>
      ) : rows.isError ? (
        <ErrorNotice error={rows.error} retry={() => void rows.refetch()} />
      ) : (
        <>
          <p>
            {t('Prikaz ')}
            {rows.data.items.length ? rows.data.offset + 1 : 0}–
            {rows.data.offset + rows.data.items.length}
            {t(' od ')}
            {rows.data.total_count}
            {t(' pripisov.')}
          </p>
          <DataTable
            caption={t('Pripisi proizvodnje zamenjav B4 v pripetem obdobju')}
            data={rows.data.items}
            columns={[
              { key: 'material', title: 'Postavka', value: (r) => r.material_label },
              { key: 'report', title: 'Pogled', value: (r) => r.report_set_id },
              {
                key: 'period',
                title: 'Obdobje',
                value: (r) => `${r.period_start_years}–${r.period_end_years} let`,
              },
              {
                key: 'count',
                title: 'Povprečno število zamenjav',
                value: (r) => r.replacement_count,
              },
              {
                key: 'source',
                title: 'Izvor in vezava',
                value: (r) => r.factor_model_revision.content_hash,
                render: (r) => (
                  <details>
                    <summary>{t('Model, postavka in dokazila')}</summary>
                    <Pins
                      values={[
                        ['Model', r.factor_model_revision],
                        ['Vezava', r.binding_revision],
                        ['Izvorni načrt', r.source_plan_revision],
                        ['Izvorna namestitev', r.source_anchor_revision],
                        ['Dokaz življenjske dobe', r.rsl_witness_revision],
                        ['Izvorni faktor', r.original_factor_revision],
                        ['Izpeljani faktor', r.derived_factor_revision],
                      ]}
                    />
                    <p>
                      {t('Vrstica: ')}
                      <Hash value={r.stable_line_key} />
                    </p>
                  </details>
                ),
              },
            ]}
          />
          <div className="actions">
            <Button
              disabled={pages.length === 1 || rows.isFetching}
              onClick={() => setPages((old) => old.slice(0, -1))}
            >
              {t('Prejšnja stran')}
            </Button>
            <Button
              disabled={!rows.data.next_cursor || rows.isFetching}
              onClick={() => {
                if (rows.data.next_cursor)
                  setPages((old) => [
                    ...old,
                    {
                      cursor: rows.data.next_cursor!,
                      offset: rows.data.offset + rows.data.items.length,
                    },
                  ]);
              }}
            >
              {t('Naslednja stran')}
            </Button>
          </div>
        </>
      )}
      <p>
        {t('Zajem ob izračunu: ')}
        <Hash value={value.capture_revision.content_hash} />
      </p>
    </Panel>
  );
}

function Pins({ values }: { values: Array<[string, Base.RevisionRef]> }) {
  useLocale();
  return (
    <>
      {values.map(([name, pin]) => (
        <p key={name}>
          {name}: <Hash value={pin.content_hash} />
        </p>
      ))}
    </>
  );
}
