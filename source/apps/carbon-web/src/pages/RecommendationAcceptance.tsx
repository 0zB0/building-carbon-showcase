import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useQuery, useQueryClient } from '@tanstack/react-query';
import { Link } from 'react-router';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useCoreScenarios, useResources } from '../data';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  Notice,
  Panel,
  useIntentKey,
} from '../components/ui';
import { DataTable } from '../components/DataTable';
import {
  recommendationChoices,
  recommendationCommit,
  recommendationIntent,
  verifyRecommendationAcceptance,
  verifyRecommendationPreview,
} from '../domain/recommendationAcceptance';
import type {
  RecommendationIntent,
  RecommendationResource,
} from '../domain/recommendationAcceptance';

export function RecommendationAcceptance() {
  useLocale();
  const { api } = useApp(),
    parentContext = useProject(),
    { project } = parentContext,
    cache = useQueryClient();
  const resources = useResources(project.project_id, project.content_hash),
    scenarios = useCoreScenarios(project.project_id);
  const resource = resources.resources.find(
    (r): r is RecommendationResource => r.resource_type === 'recommendation_revisions',
  );
  const choices = useQuery({
    queryKey: ['recommendation-choices', project.project_id, resource?.id, resource?.content_hash],
    enabled: !!resource,
    queryFn: () => recommendationChoices(project, resource!),
  });
  const [selected, setSelected] = useState(''),
    [parentId, setParentId] = useState(''),
    [reason, setReason] = useState('');
  const [opened, setOpened] = useState<RecommendationIntent>(),
    [preview, setPreview] = useState<Base.ChangePreview>();
  const [result, setResult] = useState<Base.ScenarioCreationResult>(),
    [error, setError] = useState<unknown>(),
    [busy, setBusy] = useState(false);
  const request = useRef<{ generation: number; projectId: string; controller?: AbortController }>({
      generation: 0,
      projectId: project.project_id,
    }),
    previewKey = useIntentKey(),
    commitKey = useIntentKey();
  const chosen = choices.data?.find((r) => r.id === selected),
    parent = scenarios.data?.items.find((r) => r.id === parentId);
  if (request.current.projectId !== project.project_id) {
    request.current.controller?.abort();
    request.current = { generation: request.current.generation + 1, projectId: project.project_id };
  }
  function invalidate() {
    request.current.controller?.abort();
    request.current.generation++;
    previewKey.reset();
    commitKey.reset();
    setOpened(undefined);
    setPreview(undefined);
    setResult(undefined);
    setError(undefined);
    setBusy(false);
  }
  useEffect(
    () => () => {
      request.current.controller?.abort();
      request.current.generation++;
    },
    [],
  );
  useEffect(() => {
    invalidate();
    setSelected('');
    setParentId('');
    setReason('');
  }, [project.project_id]); // A Project refresh preserves an already frozen failed intent.
  function open() {
    try {
      if (
        !chosen ||
        !parent ||
        resources.isPending ||
        resources.error ||
        scenarios.error ||
        scenarios.hasNextPage
      )
        throw new Error('Najprej naloži celoten nabor trenutnih scenarijev in projektnih virov.');
      invalidate();
      setOpened(recommendationIntent(project, resources.resources, parent, chosen, reason));
    } catch (cause) {
      setError(cause);
    }
  }
  async function run(commit: boolean) {
    if (!opened || busy) return;
    request.current.controller?.abort();
    const controller = new AbortController(),
      generation = ++request.current.generation;
    request.current.controller = controller;
    setBusy(true);
    setError(undefined);
    try {
      if (commit) {
        if (!preview) throw new Error('Najprej pripravi svež predogled.');
        const body = recommendationCommit(opened, preview);
        const response = await api.call('createScenarioRevision', {
          path: { id: opened.project.project_id },
          body,
          ifMatch: preview.project_revision.content_hash,
          idempotencyKey: commitKey.key(body),
          signal: controller.signal,
        });
        const receipt = await verifyRecommendationAcceptance(opened, preview, response.data);
        if (!controller.signal.aborted && request.current.generation === generation) {
          setResult(receipt);
          await Promise.all([
            parentContext.refresh(),
            cache.invalidateQueries({ queryKey: ['scenarios', project.project_id] }),
            cache.invalidateQueries({ queryKey: ['resources', project.project_id] }),
          ]);
        }
      } else {
        const response = await api.call('previewScenarioChange', {
          path: { id: opened.parent.scenario_id },
          body: opened.request,
          ifMatch: opened.parent.content_hash,
          idempotencyKey: previewKey.key(opened.request),
          signal: controller.signal,
        });
        const checked = await verifyRecommendationPreview(opened, response.data);
        if (!controller.signal.aborted && request.current.generation === generation)
          setPreview(checked);
      }
    } catch (cause) {
      if (!controller.signal.aborted && request.current.generation === generation) setError(cause);
    } finally {
      if (request.current.generation === generation) setBusy(false);
    }
  }
  async function closeAndRefresh() {
    invalidate();
    const generation = request.current.generation;
    setBusy(true);
    try {
      await Promise.all([parentContext.refresh(), resources.refresh(), scenarios.refetch()]);
    } catch (cause) {
      if (request.current.generation === generation) setError(cause);
    } finally {
      if (request.current.generation === generation) setBusy(false);
    }
  }
  const inspected =
    opened?.project.project_id === project.project_id ? opened.recommendation : chosen;
  const ready = chosen?.state === 'ready_for_design_decision';
  return (
    <Panel>
      <h2>{t('Pregledana priporočila')}</h2>
      <p>
        {t(
          'Izberi shranjeno primerjavo in jo izrecno sprejmi kot novo projektno vejo. Prvotni rezultati ostanejo nespremenjeni.',
        )}
      </p>
      <ErrorNotice error={resources.error ?? scenarios.error ?? choices.error} />
      <ErrorNotice error={error} />
      {(resources.isPending || scenarios.isPending || choices.isFetching) && (
        <Busy>{t('Nalagam pripeta priporočila in scenarije …')}</Busy>
      )}
      {!resources.isPending && !resource && (
        <Notice>
          {t(
            'Projekt še nima shranjenih priporočil. Najprej ovrednoti primerljive alternative in njihove vire.',
          )}
        </Notice>
      )}
      <Field label={t('Shranjeno priporočilo')} name="recommendation-choice">
        <select
          id="recommendation-choice"
          value={selected}
          disabled={!!opened || busy}
          onChange={(e) => setSelected(e.target.value)}
        >
          <option value="">{t('Izberi priporočilo')}</option>
          {opened && !choices.data?.some((r) => r.id === opened.recommendation.id) && (
            <option value={opened.recommendation.id}>
              {t('Odprta izvorna revizija · ')}
              {opened.recommendation.content_hash.slice(0, 12)}
            </option>
          )}
          {choices.data?.map((r) => (
            <option key={r.id} value={r.id}>
              {r.state === 'ready_for_design_decision'
                ? t('Pripravljeno')
                : r.state === 'accepted_for_design'
                  ? t('Že sprejeto')
                  : t('Potreben pregled')}{' '}
              · {r.content_hash.slice(0, 12)}
            </option>
          ))}
        </select>
      </Field>
      {inspected && (
        <>
          <p>
            {t('Priporočilo ')}
            <Hash value={inspected.content_hash} />
            {t(' · izhodišče')} <Hash value={inspected.baseline_snapshot.result_hash} />
            {t(' · alternativa')} <Hash value={inspected.alternative_snapshot.result_hash} />
          </p>
          <DataTable
            caption={t('Ovrednotena primerjava priporočila')}
            data={[inspected.comparison]}
            columns={[
              {
                key: 'baseline',
                title: 'Izhodišče kg CO₂e',
                value: (r) => r.baseline_known_kgco2e,
              },
              {
                key: 'alternative',
                title: 'Alternativa kg CO₂e',
                value: (r) => r.alternative_known_kgco2e,
              },
              { key: 'delta', title: 'Sprememba kg CO₂e', value: (r) => r.delta_kgco2e },
            ]}
          />
          <p>
            {t('Obseg iskanja: ')}
            {inspected.search_scope.candidate_scenario_revision_ids.length}
            {t(' izrecno ovrednotenih alternativ. Občutljivost: ')}
            {t(inspected.sensitivity.reason)}
          </p>
          <p>
            {inspected.changes.length}
            {t(' pregledanih sprememb ·')} {inspected.unresolved_conditions.length}
            {t(
              ' nerešenih pogojev. Primerjava ne dokazuje najmanjšega vpliva med vsemi možnimi proizvodi.',
            )}
          </p>
          <div className="button-row">
            <Link
              to={`../results?snapshot=${inspected.baseline_snapshot.snapshot_id}&namespace=base`}
            >
              {t('Preberi izhodiščni rezultat')}
            </Link>
            <Link
              to={`../results?snapshot=${inspected.alternative_snapshot.snapshot_id}&namespace=base`}
            >
              {t('Preberi ovrednoteno alternativo')}
            </Link>
          </div>
          {!ready && (
            <Notice tone="warning">{t('Ta revizija ni pripravljena za novo odločitev.')}</Notice>
          )}
        </>
      )}
      <Field label={t('Trenutna izhodiščna veja priporočila')} name="recommendation-parent">
        <select
          id="recommendation-parent"
          value={parentId}
          disabled={!!opened || busy}
          onChange={(e) => setParentId(e.target.value)}
        >
          <option value="">{t('Izberi trenutno vejo')}</option>
          {scenarios.data?.items
            .filter((r) => r.current_head)
            .map((r) => (
              <option key={r.id} value={r.id}>
                {t('Revizija ')}
                {r.version} · {r.content_hash.slice(0, 12)}
              </option>
            ))}
        </select>
      </Field>
      {scenarios.hasNextPage && (
        <Button
          variant="outline"
          disabled={busy || !!opened}
          onClick={() => void scenarios.fetchNextPage()}
        >
          {t('Naloži naslednje scenarije za priporočilo')}
        </Button>
      )}
      <Field label={t('Razlog sprejema priporočila')} name="recommendation-reason">
        <textarea
          id="recommendation-reason"
          value={reason}
          disabled={!!opened || busy}
          onChange={(e) => setReason(e.target.value)}
        />
      </Field>
      {!opened && (
        <Button
          variant="outline"
          disabled={
            busy ||
            !chosen ||
            !ready ||
            !parent ||
            !reason.trim() ||
            resources.isPending ||
            !!resources.error ||
            !!scenarios.error ||
            choices.isFetching
          }
          onClick={open}
        >
          {t('Odpri namero sprejema priporočila')}
        </Button>
      )}
      {opened && opened.project.project_id === project.project_id && (
        <>
          <Notice>
            {t(
              'Odprta namera hrani točne vire, razlog in revizije. Po neuspelem preverjanju jo ponovi z istimi podatki ali jo izrecno zapri in odpri po osvežitvi.',
            )}
          </Notice>
          {busy && <Busy>{t('Preverjam priporočilo in njegove vire …')}</Busy>}
          {!result && (
            <Button disabled={busy} variant="outline" onClick={() => void run(false)}>
              {preview
                ? t('Ponovi isti predogled priporočila')
                : t('Pripravi svež predogled priporočila')}
            </Button>
          )}
          {preview && (
            <div aria-label={t('Predogled sprejema priporočila')}>
              <h3>{t('Posledice sprejema priporočila')}</h3>
              <p>
                {preview.directly_affected_ids.length}
                {t(' neposredno in')} {preview.indirectly_affected_ids.length}
                {t(' posredno prizadetih zapisov. Predogled')} <Hash value={preview.preview_hash} />
              </p>
              {preview.required_reviews.map((r, i) => (
                <Notice key={i} tone="warning">
                  {t('Zahtevan pregled: ')}
                  {t(r.reason)}
                </Notice>
              ))}
              {preview.unresolved_conditions.map((r, i) => (
                <Notice key={i} tone="warning">
                  {t('Nerešen pogoj: ')}
                  {t(r.reason)}
                </Notice>
              ))}
              <Button
                disabled={
                  busy ||
                  !!result ||
                  !preview.committable ||
                  preview.required_reviews.length > 0 ||
                  preview.unresolved_conditions.length > 0 ||
                  Date.parse(preview.expires_at) <= Date.now()
                }
                onClick={() => void run(true)}
              >
                {t('Sprejmi priporočilo in ustvari scenarij')}
              </Button>
            </div>
          )}
          {result && (
            <Notice>
              {t('Priporočilo in nova scenarijska revizija sta shranjena skupaj.')}{' '}
              <Hash value={result.accepted_recommendation_revision!.content_hash} />{' '}
              <Link to="../results">{t('Izračunaj sprejeto vejo.')}</Link>
            </Notice>
          )}
          <Button variant="quiet" disabled={busy} onClick={() => void closeAndRefresh()}>
            {t('Zapri in osveži vhode priporočila')}
          </Button>
        </>
      )}
    </Panel>
  );
}
