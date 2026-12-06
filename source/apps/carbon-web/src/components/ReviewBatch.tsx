import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useMutation, useQuery } from '@tanstack/react-query';
import { useSearchParams } from 'react-router';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import type { ReviewArtifact, ReviewSource } from '../domain/review';
import {
  prepareReviewBatch,
  verifyReviewBatchReceipt,
  verifyStoredReviewBatch,
} from '../domain/reviewBatch';
import type { BatchSubject } from '../domain/reviewBatch';
import { Button, Busy, ErrorNotice, Field, JsonDetails, Notice, usePreparedIntent } from './ui';
import type { ReviewBatchRt } from '@building-carbon/contracts';

/** Explicit bounded first reviews. A null previous head never overwrites an existing review. */
type Props = {
  subjects: readonly BatchSubject[];
  records: readonly ReviewSource[];
  artifacts: readonly ReviewArtifact[];
  onReviewed?(): void;
};
export function ReviewBatch(props: Props) {
  useLocale();
  const { session } = useApp(),
    { project } = useProject();
  return (
    <ScopedReviewBatch
      key={`${project.workspace_id}/${project.project_id}/${session.subject}`}
      {...props}
    />
  );
}
function ScopedReviewBatch({ subjects, records, artifacts, onReviewed }: Props) {
  useLocale();
  const { api, session } = useApp(),
    { project } = useProject(),
    [search, setSearch] = useSearchParams();
  const [page, setPage] = useState(0),
    [selected, setSelected] = useState<string[]>([]),
    [reason, setReason] = useState(''),
    [ack, setAck] = useState(false),
    [locked, setLocked] = useState(false);
  const lifetime = useRef<AbortController | null>(null);
  useEffect(() => {
    const controller = new AbortController();
    lifetime.current = controller;
    return () => {
      controller.abort();
      if (lifetime.current === controller) lifetime.current = null;
    };
  }, []);
  const prepared = usePreparedIntent<ReviewBatchRt.ReviewBatchRequest>();
  const attempt = useRef<{
    project: Base.Project;
    subjects: readonly BatchSubject[];
    records: readonly ReviewSource[];
    artifacts: readonly ReviewArtifact[];
    decision: Base.ReviewRequest['decision'];
    reason: string;
  } | null>(null);
  const receiptId = search.get('review_batch');
  const visible = subjects.slice(page * 200, (page + 1) * 200);
  const reset = () => {
    prepared.reset();
    attempt.current = null;
    setLocked(false);
    setAck(false);
    setSelected([]);
    mutation.reset();
  };
  const mutation = useMutation({
    mutationFn: async (decision: Base.ReviewRequest['decision']) => {
      const signal = lifetime.current?.signal;
      if (!signal) throw new DOMException('Pregled ni več odprt.', 'AbortError');
      signal.throwIfAborted();
      if (!ack) throw new Error('Najprej potrdi pregled izbranih izvirnih podatkov.');
      setLocked(true);
      attempt.current ??= structuredClone({
        project,
        subjects: visible.filter((subject) => selected.includes(subject.record.id)),
        records,
        artifacts,
        decision,
        reason,
      });
      const frozen = attempt.current;
      if (frozen.decision !== decision)
        throw new Error('Najprej odpri nov izbor za drugačno odločitev.');
      const command = await prepared.prepare(
        {
          decision,
          project: frozen.project.content_hash,
          subjects: frozen.subjects.map((s) => s.record.id),
          reason: frozen.reason,
        },
        () =>
          prepareReviewBatch(
            frozen.project,
            frozen.subjects,
            frozen.records,
            frozen.artifacts,
            frozen.decision,
            frozen.reason,
            signal,
          ),
      );
      signal.throwIfAborted();
      const result = (
        await api.call('createReviewBatch', {
          path: { project_id: frozen.project.project_id },
          body: command.value,
          ifMatch: command.value.project_revision.content_hash,
          idempotencyKey: command.key,
          signal,
        })
      ).data;
      await verifyReviewBatchReceipt(result, command.value, frozen.project);
      signal.throwIfAborted();
      return result;
    },
    onSuccess: (result) => {
      if (!lifetime.current || lifetime.current.signal.aborted) return;
      setSearch((old) => {
        old.set('review_batch', result.id);
        return old;
      });
      onReviewed?.();
    },
  });
  const receipt = useQuery({
    queryKey: [
      'review-batch',
      project.workspace_id,
      project.project_id,
      session.subject,
      receiptId,
    ],
    enabled: !!receiptId,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getReviewBatch', { path: { batch_id: receiptId! }, signal }))
        .data;
      if (value.id !== receiptId) throw new Error('Strežnik je vrnil drugo potrdilo pregleda.');
      await verifyStoredReviewBatch(value, project);
      return value;
    },
    retry: false,
  });
  return (
    <div className="workflow">
      <h3>{t('Paketni pregled izbranih zapisov')}</h3>
      <p>
        {t(
          'Največ 200 različnih zapisov iste vrste na potrditev. Vsak dobi lasten običajni pregled. Izbor ne spremeni količin ali izvirnikov.',
        )}
      </p>
      <Notice>
        {t(
          'Ta pot ustvari prve preglede. Že obstoječi pregled ustavi celoten paket; spremembo obstoječega pregleda izvedi ločeno. Potrdilo ohrani povezavo v naslovu te strani.',
        )}
      </Notice>
      <p>
        {t('Stran ')}
        {page + 1}
        {t(' od ')}
        {Math.max(1, Math.ceil(subjects.length / 200))} · {visible.length} {t('prikazanih · ')}
        {selected.length}
        {t(' izbranih.')}
      </p>
      <fieldset disabled={locked} className="check-group">
        <legend>{t('Izrecno izbrani zapisi te strani')}</legend>
        <label className="check-label">
          <input
            type="checkbox"
            checked={visible.length > 0 && visible.every((s) => selected.includes(s.record.id))}
            disabled={!visible.length}
            onChange={(e) => {
              setSelected(e.target.checked ? visible.map((s) => s.record.id) : []);
              setAck(false);
            }}
          />
          {t('Izberi vse prikazane zapise te strani')}
        </label>
        {visible.map((subject) => (
          <div key={subject.record.id}>
            <label className="check-label">
              <input
                type="checkbox"
                value={subject.record.id}
                checked={selected.includes(subject.record.id)}
                onChange={(e) => {
                  setSelected(
                    e.target.checked
                      ? [...selected, subject.record.id]
                      : selected.filter((id) => id !== subject.record.id),
                  );
                  setAck(false);
                }}
              />
              {subject.definition === 'Evidence'
                ? subject.record.supported_claim
                : `${subject.record.value ?? 'Neznano'} ${subject.record.unit?.unit_id ?? ''} · ${subject.record.source_path}`}
            </label>
            <JsonDetails
              value={subject.record}
              title={t('Preglej revizijo in dokazne povezave tega zapisa')}
            />
          </div>
        ))}
        <div className="button-row">
          <Button
            variant="outline"
            disabled={page === 0}
            onClick={() => {
              setPage(page - 1);
              setSelected([]);
              setAck(false);
            }}
          >
            {t('Prejšnjih 200 zapisov')}
          </Button>
          <Button
            variant="outline"
            disabled={(page + 1) * 200 >= subjects.length}
            onClick={() => {
              setPage(page + 1);
              setSelected([]);
              setAck(false);
            }}
          >
            {t('Naslednjih 200 zapisov')}
          </Button>
        </div>
        <Field name="review-batch-reason" label={t('Razlog paketnega pregleda')}>
          <input
            id="review-batch-reason"
            value={reason}
            onChange={(e) => {
              setReason(e.target.value);
              setAck(false);
            }}
          />
        </Field>
        <label className="check-label">
          <input type="checkbox" checked={ack} onChange={(e) => setAck(e.target.checked)} />
          {t('Pregledal sem izbrane izvirne podatke in njihove dokazne povezave.')}
        </label>
      </fieldset>
      <ErrorNotice error={mutation.error} />
      {mutation.isPending && <Busy>{t('Preverjam in zapisujem celoten izbrani paket …')}</Busy>}
      <div className="button-row">
        <Button
          disabled={
            !ack ||
            !reason.trim() ||
            selected.length === 0 ||
            mutation.isPending ||
            mutation.isSuccess ||
            (locked && mutation.variables !== 'accepted')
          }
          onClick={() => mutation.mutate('accepted')}
        >
          {t('Sprejmi izbrane preglede')}
        </Button>
        <Button
          variant="outline"
          disabled={
            !ack ||
            !reason.trim() ||
            selected.length === 0 ||
            mutation.isPending ||
            mutation.isSuccess ||
            (locked && mutation.variables !== 'rejected')
          }
          onClick={() => mutation.mutate('rejected')}
        >
          {t('Zavrni izbrane preglede')}
        </Button>
        {locked && (
          <Button variant="outline" disabled={mutation.isPending} onClick={reset}>
            {t('Odpri nov izbor pregledov')}
          </Button>
        )}
      </div>
      {locked && mutation.error && (
        <p>
          {t(
            'Ponovitev iste odločitve ohrani prvotno zahtevo, projektni pečat in ključ. Nov izbor pripraviš izrecno.',
          )}
        </p>
      )}
      <ErrorNotice error={receipt.error} />
      {receipt.data && (
        <>
          <p role="status">
            {t('Preverjeno zgodovinsko potrdilo: ')}
            {receipt.data.items.length}
            {t(' ločenih pregledov. Današnja veljavnost se znova preveri ob uporabi podatkov.')}
          </p>
          <JsonDetails value={receipt.data} title={t('Potrdilo paketnega pregleda')} />
        </>
      )}
    </div>
  );
}
