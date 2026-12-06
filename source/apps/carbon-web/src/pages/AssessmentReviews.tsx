import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useInfiniteQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import type { Base, Ui } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { ApiError } from '../api/client';
import { frozenReviewDescription, verifyFrozenInputReview } from '../domain/assessmentReviews';
import { DataTable } from '../components/DataTable';
import { Button, ErrorNotice, Hash, JsonDetails, Notice } from '../components/ui';

export function AssessmentReviews({
  assessment,
  snapshot,
  onConfirmed,
}: {
  assessment: Base.RevisionRef;
  snapshot: Pick<Ui.CalculationSummary, 'id' | 'result_hash' | 'project_id' | 'workspace_id'>;
  onConfirmed(ids: readonly string[] | null): void;
}) {
  useLocale();
  const { api } = useApp(),
    cache = useQueryClient();
  const [acknowledged, setAcknowledged] = useState<string | null>(null);
  const stop = useRef(false);
  const key = [
    'assessment-reviews',
    assessment.id,
    assessment.content_hash,
    snapshot.id,
    snapshot.result_hash,
  ];
  useEffect(
    () => () => {
      stop.current = true;
    },
    [],
  );
  const reviews = useInfiniteQuery({
    queryKey: key,
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ signal, pageParam }) => {
      const page = (
        await api.call('getAssessmentInputReviewPage', {
          path: { id: assessment.id },
          query: { limit: 200, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data;
      if (
        page.assessment_revision.id !== assessment.id ||
        page.assessment_revision.content_hash !== assessment.content_hash ||
        page.snapshot_id !== snapshot.id ||
        page.result_hash !== snapshot.result_hash
      )
        throw new ApiError(
          502,
          'ASSESSMENT_REVIEW_PIN_MISMATCH',
          'Pregledi ne pripadajo izbrani oceni in rezultatu.',
        );
      for (const item of page.items) await verifyFrozenInputReview(item, snapshot);
      if (page.next_cursor && page.next_cursor === pageParam)
        throw new ApiError(
          502,
          'ASSESSMENT_REVIEW_CURSOR_REPEATED',
          'Strežnik je ponovil isto stran pregledov.',
        );
      return page;
    },
    getNextPageParam: (p) => p.next_cursor ?? undefined,
  });
  const pages = reviews.data?.pages ?? [],
    rows = pages.flatMap((p) => p.items);
  const total = pages[0]?.total_items;
  const consistent =
    pages.every((p) => p.total_items === total) &&
    new Set(rows.map((r) => r.review_revision.id)).size === rows.length;
  const complete =
    consistent && total !== undefined && rows.length === total && !reviews.hasNextPage;
  const accepted =
    complete && rows.every((r) => r.current_head && r.review_decision.decision === 'accepted');
  const idsKey = accepted
    ? rows
        .map((r) => `${r.review_revision.id}:${r.review_revision.content_hash}`)
        .sort()
        .join(',')
    : '';
  const confirmed = accepted && acknowledged !== null && acknowledged === idsKey;
  useEffect(() => {
    onConfirmed(confirmed ? rows.map((r) => r.review_revision.id) : null);
  }, [confirmed, idsKey, onConfirmed]);
  const load = useMutation({
    mutationFn: async () => {
      stop.current = false;
      setAcknowledged(null);
      let result = await reviews.refetch();
      while (!stop.current && result.data?.pages.at(-1)?.next_cursor && !result.error) {
        if ((result.data?.pages.flatMap((p) => p.items).length ?? 0) >= 50000)
          throw new Error('Presežena je omejitev zamrznjenega nabora pregledov.');
        result = await reviews.fetchNextPage({ cancelRefetch: false });
      }
      if (result.error) throw result.error;
    },
  });
  return (
    <section aria-label={t('Zamrznjeni pregledi vhodov')}>
      <h4>{t('Pregledi vhodov pripete ocene')}</h4>
      <p>
        {t('Naloženo ')}
        {rows.length}
        {t(' od ')}
        {total ?? '…'}
        {t(' dejanskih pregledov.')}
      </p>
      <ErrorNotice
        error={
          reviews.error ??
          load.error ??
          (!consistent
            ? new Error('Nabor pregledov je nedosleden. Znova ga naloži pred odločitvijo.')
            : null)
        }
      />
      <DataTable
        caption={t('Pregledi zamrznjenih vhodov')}
        data={rows}
        columns={[
          {
            key: 'family',
            title: 'Vrsta pregleda',
            value: (r) => frozenReviewDescription(r).family,
          },
          { key: 'subject', title: 'Predmet', value: (r) => frozenReviewDescription(r).subject },
          { key: 'scope', title: 'Obseg pregleda', value: (r) => frozenReviewDescription(r).scope },
          { key: 'decision', title: 'Odločitev', value: (r) => r.review_decision.decision },
          {
            key: 'current',
            title: 'Še velja',
            value: (r) => (r.current_head ? 'Da' : 'Nadomeščen'),
          },
          {
            key: 'hash',
            title: 'Prstni odtis',
            value: (r) => frozenReviewDescription(r).hash,
            render: (r) => (
              <>
                <Hash value={frozenReviewDescription(r).hash} />
                <small>{frozenReviewDescription(r).hashLabel}</small>
              </>
            ),
          },
          {
            key: 'reason',
            title: 'Dokazna vezava',
            value: (r) => r.review_decision.reason,
            render: (r) => <JsonDetails title={t('Preglej točno odločitev')} value={r} />,
          },
        ]}
      />
      {reviews.hasNextPage && (
        <Button
          type="button"
          variant="outline"
          disabled={load.isPending || reviews.isFetchingNextPage}
          onClick={() => void reviews.fetchNextPage()}
        >
          {t('Naloži naslednjo stran pregledov')}
        </Button>
      )}
      <Button
        type="button"
        variant="outline"
        disabled={load.isPending || reviews.isPending}
        onClick={() => load.mutate()}
      >
        {t('Znova preveri celoten nabor pregledov')}
      </Button>
      {load.isPending && (
        <Button
          type="button"
          variant="outline"
          onClick={() => {
            stop.current = true;
            void cache.cancelQueries({ queryKey: key });
          }}
        >
          {t('Prekliči nalaganje pregledov')}
        </Button>
      )}
      {!accepted && complete && (
        <Notice tone="warning">
          {t(
            'Vsaj en pregled je zavrnjen ali nadomeščen. Ocena potrebuje popravek in nov izračun.',
          )}
        </Notice>
      )}
      <label className="check-label">
        <input
          type="checkbox"
          checked={confirmed}
          disabled={!accepted || load.isPending}
          onChange={(e) => setAcknowledged(e.target.checked ? idsKey : null)}
        />
        {t('Potrjujem pregled tega točnega zamrznjenega nabora odločitev pred odobritvijo.')}
      </label>
    </section>
  );
}
