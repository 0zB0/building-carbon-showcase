import { t, useLocale } from '../i18n';
import { useEffect, useRef } from 'react';
import { useInfiniteQuery, useMutation } from '@tanstack/react-query';
import type { Ui } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { ApiError } from '../api/errors';
import { DataTable } from '../components/DataTable';
import { Button, ErrorNotice, Hash, Notice } from '../components/ui';
import { downloadBlob } from '../domain/canonical';

type Kind = Ui.ComparisonItemPage['kind'];
const alignmentLabels = {
  matched: 'Usklajeno',
  baseline_only: 'Samo izhodišče',
  alternative_only: 'Samo alternativa',
  unresolved: 'Nerazrešeno',
};
const attributionLabels = {
  design_change: 'Sprememba zasnove',
  quantity_correction: 'Popravek količine',
  data_update: 'Posodobitev podatkov',
  methodology_change: 'Sprememba metodologije',
  mixed: 'Več vzrokov spremembe',
};
function count(summary: Ui.ComparisonSummary, kind: Kind) {
  return kind === 'coverage_alignment'
    ? summary.coverage_alignment_count
    : kind === 'omitted_baseline_scope_ids'
      ? summary.omitted_baseline_scope_count
      : summary.omitted_alternative_scope_count;
}
function ItemPage({
  summary,
  kind,
  label,
}: {
  summary: Ui.ComparisonSummary;
  kind: Kind;
  label: string;
}) {
  useLocale();
  const { api } = useApp();
  const query = useInfiniteQuery({
    queryKey: ['comparison-items', summary.id, summary.comparison_hash, kind],
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ signal, pageParam }) => {
      const page = (
        await api.call('getComparisonItemPage', {
          path: { id: summary.id, kind },
          query: { limit: 200, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data;
      if (
        page.comparison_id !== summary.id ||
        page.comparison_hash !== summary.comparison_hash ||
        page.kind !== kind ||
        page.total_items !== count(summary, kind) ||
        (page.next_cursor && page.next_cursor === pageParam)
      )
        throw new ApiError(
          502,
          'COMPARISON_PAGE_PIN_MISMATCH',
          'Stran primerjave se ne ujema s pripetim rezultatom in pokritostjo.',
        );
      return page;
    },
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
  const pages = query.data?.pages ?? [];
  const alignments = pages.flatMap((page) =>
    page.kind === 'coverage_alignment' ? page.items : [],
  );
  const omissions = pages.flatMap((page) => (page.kind !== 'coverage_alignment' ? page.items : []));
  const loaded = alignments.length + omissions.length;
  return (
    <section>
      <h3>{t(label)}</h3>
      <p>
        {t('Naloženo ')}
        {loaded}
        {t(' od ')}
        {count(summary, kind)}
        {t(' zapisov.')}
      </p>
      <ErrorNotice error={query.error} />
      {query.isPending && <p role="status">{t('Nalagam podrobnosti primerjave.')}</p>}
      {kind === 'coverage_alignment' ? (
        <DataTable
          caption={t(label)}
          data={alignments}
          columns={[
            { key: 'before', title: 'Izhodiščni obseg', value: (item) => item.baseline_scope_id },
            {
              key: 'after',
              title: 'Alternativni obseg',
              value: (item) => item.alternative_scope_id,
            },
            {
              key: 'modules',
              title: 'Moduli',
              value: (item) => item.module_refs.map((module) => module.module_id).join(', '),
            },
            { key: 'state', title: 'Ujemanje', value: (item) => alignmentLabels[item.status] },
            { key: 'reason', title: 'Razlog', value: (item) => item.reason },
          ]}
        />
      ) : omissions.length > 0 ? (
        <DataTable
          caption={t(label)}
          data={omissions}
          columns={[{ key: 'scope', title: 'Fizični obseg', value: (id) => id }]}
        />
      ) : null}
      {query.hasNextPage && (
        <Button
          type="button"
          variant="outline"
          disabled={query.isFetchingNextPage}
          onClick={() => void query.fetchNextPage()}
        >
          {t('Naloži naslednje: ')}
          {label.toLowerCase()}
        </Button>
      )}
      {query.isSuccess && !query.hasNextPage && loaded !== count(summary, kind) && (
        <Notice tone="warning">
          {t('Nabor se ne ujema s pripetim povzetkom. Znova preberi primerjavo.')}
        </Notice>
      )}
    </section>
  );
}
export function ComparisonDetails({ summary }: { summary: Ui.ComparisonSummary }) {
  useLocale();
  const { api } = useApp(),
    controller = useRef<AbortController | null>(null);
  useEffect(() => () => controller.current?.abort(), []);
  const download = useMutation({
    mutationFn: async (kind: 'full' | 'diff') => {
      controller.current?.abort();
      const abort = new AbortController();
      controller.current = abort;
      try {
        const result = await api.call(kind === 'full' ? 'getFullComparison' : 'getComparisonDiff', {
          path: { id: summary.id },
          signal: abort.signal,
        });
        const expected = kind === 'full' ? summary.comparison_hash : summary.diff_hash;
        if (result.etag !== `"${expected}"`)
          throw new ApiError(
            502,
            'COMPARISON_DOWNLOAD_PIN_MISMATCH',
            'Prenos se ne ujema z izbrano nespremenljivo primerjavo.',
          );
        return { kind, blob: result.data };
      } finally {
        if (controller.current === abort) controller.current = null;
      }
    },
    onSuccess: ({ kind, blob }) => downloadBlob(blob, `comparison-${summary.id}-${kind}.json`),
  });
  return (
    <div>
      <p>
        {t('Primerjava ')}
        <Hash value={summary.comparison_hash} />
        {t(' · Razlike')} <Hash value={summary.diff_hash} />
      </p>
      <p>
        {t('Vrsta spremembe: ')}
        {t(attributionLabels[summary.change_attribution])}. {summary.attribution_reason}
      </p>
      <ItemPage summary={summary} kind="coverage_alignment" label={t('Ujemanje pokritosti')} />
      <ItemPage
        summary={summary}
        kind="omitted_baseline_scope_ids"
        label={t('Izpuščeni izhodiščni obsegi')}
      />
      <ItemPage
        summary={summary}
        kind="omitted_alternative_scope_ids"
        label={t('Izpuščeni alternativni obsegi')}
      />
      <div className="button-row">
        <Button
          variant="outline"
          disabled={download.isPending}
          onClick={() => download.mutate('full')}
        >
          {t('Prenesi polno primerjavo JSON')}
        </Button>
        <Button
          variant="outline"
          disabled={download.isPending}
          onClick={() => download.mutate('diff')}
        >
          {t('Prenesi podrobne razlike JSON')}
        </Button>
        {download.isPending && (
          <Button variant="outline" onClick={() => controller.current?.abort()}>
            {t('Prekliči prenos primerjave')}
          </Button>
        )}
      </div>
      <ErrorNotice
        error={
          download.error instanceof DOMException && download.error.name === 'AbortError'
            ? null
            : download.error
        }
      />
    </div>
  );
}
