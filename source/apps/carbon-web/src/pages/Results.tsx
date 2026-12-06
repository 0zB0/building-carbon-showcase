import { t, useLocale, getLocale } from '../i18n';
import { PvNumericChecks } from './PvNumeric';
import { SnapshotSourceLane } from '../components/SnapshotSourceLane';
import { useEffect, useRef, useState } from 'react';
import { Link, useSearchParams } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, WholeLife } from '@building-carbon/contracts';
import {
  Activity,
  ArrowLeftRight,
  Calculator,
  Download,
  FileCheck2,
  GitBranch,
  Square,
} from 'lucide-react';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/client';
import { JobEventDecoder } from '../api/events';
import { followJobEvents } from '../api/jobUpdates';
import { DataTable } from '../components/DataTable';
import { definitionSchema, SchemaFields, seed } from '../components/SchemaForm';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  PageTitle,
  Panel,
  State,
  useIntentKey,
} from '../components/ui';
import { useCoreScenarios, useHistory, useResources } from '../data';
import { downloadBlob, sha256 } from '../domain/canonical';
import { ref } from '../domain/inventory';
import { WholeLifeFlow } from './WholeLife';
import { BaseSnapshotView } from './BaseSnapshotView';
import { AssessmentReviews } from './AssessmentReviews';
import { ProductAlternativeEditor, QuantityAlternativeEditor } from './ProductAlternativeEditor';
import { ComparisonDetails } from './ComparisonDetails';
import { QuantityRebase } from './QuantityRebase';
import { PhysicalChanges } from './PhysicalChanges';
import { TransportAllocationDisclosure } from '../components/TransportAllocationDisclosure';
import { RecommendationAcceptance } from './RecommendationAcceptance';
import { PvSourceChecks } from './PvSources';
import { AveragePeriodDisclosure } from '../components/AveragePeriodDisclosure';
import { WaterCycleDisclosure } from '../components/WaterCycleDisclosure';

const terminalStates = new Set(['succeeded', 'failed', 'cancelled', 'superseded']);
const operationLabels: Record<Base.Job['operation'], string> = {
  import_prepare: 'Priprava uvoza',
  import_commit: 'Sprejem uvoza',
  mapping_preview: 'Predogled povezav',
  mapping_commit: 'Sprejem povezav',
  extraction: 'Izluščenje podatkov',
  calculation: 'Izračun',
  report: 'Priprava poročila',
};
export function JobPanel({
  jobId,
  namespace = 'base',
  onResult,
}: {
  jobId: string;
  namespace?: 'base' | 'whole_life_inputs_0_3';
  onResult?(job: Base.Job): void;
}) {
  useLocale();
  const { api } = useApp(),
    client = useQueryClient(),
    intent = useIntentKey(),
    [reason, setReason] = useState(''),
    [streamFallback, setStreamFallback] = useState(false);
  const delivered = useRef('');
  const streamState = useRef({ jobId, decoder: new JobEventDecoder() });
  if (streamState.current.jobId !== jobId)
    streamState.current = { jobId, decoder: new JobEventDecoder() };
  const query = useQuery({
    queryKey: ['job', namespace, jobId],
    queryFn: ({ signal }) =>
      namespace === 'base'
        ? api.call('getJob', { path: { id: jobId }, signal })
        : api.call('getWholeLifeJob', { path: { id: jobId }, signal }),
    refetchInterval: (q) =>
      terminalStates.has(q.state.data?.data.state ?? '') ||
      (q.state.error instanceof ApiError && [401, 403, 404].includes(q.state.error.status))
        ? false
        : 2000,
  });
  const state = query.data?.data.state;
  useEffect(() => {
    const job = query.data?.data;
    if (job?.state === 'succeeded' && job.result && delivered.current !== job.result.content_hash) {
      delivered.current = job.result.content_hash;
      onResult?.(job);
    }
  }, [query.data, onResult]);
  useEffect(() => {
    if (namespace !== 'base' || !state || terminalStates.has(state)) return;
    const controller = new AbortController();
    void followJobEvents(api, jobId, controller.signal, streamState.current, {
      onBatch: () => {
        void client.invalidateQueries({ queryKey: ['job', namespace, jobId] });
      },
      onConnected: () => setStreamFallback(false),
      onError: (error) => {
        setStreamFallback(true);
        if (!(error instanceof ApiError && [401, 403, 404].includes(error.status)))
          void query.refetch();
      },
    });
    return () => controller.abort();
    // Finite batches retain their cursor; authoritative reads never replay a command.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [api, jobId, namespace, state, client]);
  const cancel = useMutation({
    mutationFn: async () => {
      if (namespace === 'base')
        await api.call('cancelJob', {
          path: { id: jobId },
          body: { reason },
          idempotencyKey: intent.key({ jobId, reason }),
        });
      else
        await api.call('cancelWholeLifeJob', {
          path: { id: jobId },
          ifMatch: query.data?.etag ?? undefined,
          idempotencyKey: intent.key({ jobId }),
        });
    },
    onSuccess: () => {
      intent.reset();
      void query.refetch();
    },
  });
  if (query.isPending)
    return (
      <Panel>
        <Busy>{t('Nalagam opravilo …')}</Busy>
      </Panel>
    );
  const job = query.data?.data;
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{job ? t(operationLabels[job.operation]) : t('Opravilo')}</h2>
          <small>{jobId}</small>
        </div>
        {job && <State value={job.state} />}
      </div>
      <ErrorNotice
        error={query.error}
        retry={() => {
          void query.refetch();
        }}
      />
      {job && (
        <>
          <p>
            {job.progress.stage}: {job.progress.completed_units}
            {job.progress.total_units !== undefined && ` / ${job.progress.total_units}`}
            {t(' enot')}
          </p>
          {job.progress.total_units !== undefined && job.progress.total_units > 0 && (
            <progress
              max={job.progress.total_units}
              value={job.progress.completed_units}
              aria-label={t('Faza {0}', { 0: job.progress.stage })}
            />
          )}
          {!terminalStates.has(job.state) && (
            <p className="muted">
              {t('Obdelava teče. Ta pogled lahko zapustiš; opravilo ostane v zgodovini projekta.')}
            </p>
          )}
          {streamFallback && !terminalStates.has(job.state) && (
            <small>{t('Napredek se osvežuje prek bralnika opravil.')}</small>
          )}
          {job.failure && (
            <ErrorNotice
              error={
                new ApiError(job.failure.status, job.failure.code, job.failure.detail, job.failure)
              }
            />
          )}
          {!terminalStates.has(job.state) && job.state !== 'cancel_requested' && (
            <form
              className="inline-form"
              onSubmit={(e) => {
                e.preventDefault();
                cancel.mutate();
              }}
            >
              <Field label={t('Razlog prekinitve')} name={`cancel-${jobId}`}>
                <input
                  id={`cancel-${jobId}`}
                  required
                  value={reason}
                  onChange={(e) => setReason(e.target.value)}
                />
              </Field>
              <Button variant="outline" disabled={cancel.isPending}>
                <Square size={13} aria-hidden="true" />
                {t('Zahtevaj prekinitev')}
              </Button>
            </form>
          )}
          <ErrorNotice error={cancel.error} />
          {job.result && (
            <JsonDetails value={job.result} title={t('Referenca objavljenega rezultata')} />
          )}
        </>
      )}
    </Panel>
  );
}
export function Jobs() {
  useLocale();
  const { project } = useProject(),
    [search, setSearch] = useSearchParams(),
    history = useHistory(project.project_id, 'jobs');
  const id = search.get('job'),
    namespace =
      search.get('namespace') === 'whole_life_inputs_0_3' ? 'whole_life_inputs_0_3' : 'base';
  return (
    <>
      <PageTitle
        eyebrow="12 / Izvajanje"
        title={t('Opravila tega projekta')}
        icon={Activity}
        tone="amber"
        description={t(
          'Trajno stanje in faze obdelave. Uspeh opravila vodi v točni reader objavljenega rezultata.',
        )}
      />
      {id && <JobPanel jobId={id} namespace={namespace} />}
      <ErrorNotice
        error={history.error}
        retry={() => {
          void history.refetch();
        }}
      />
      {history.isPending ? (
        <Busy />
      ) : (
        <Panel className="flush">
          <DataTable
            data={history.data?.items ?? []}
            caption={t('Projektna opravila')}
            columns={[
              {
                key: 'created',
                title: 'Ustvarjeno',
                value: (r) => r.created_at,
                render: (r) => (
                  <button
                    className="text-link"
                    onClick={() => setSearch({ job: r.id, namespace: r.namespace })}
                  >
                    {new Date(r.created_at).toLocaleString(getLocale())}
                  </button>
                ),
              },
              {
                key: 'namespace',
                title: 'Podatkovna pot',
                value: (r) => (r.namespace === 'base' ? 'Osnovna' : 'Celoten življenjski cikel'),
              },
              {
                key: 'state',
                title: 'Stanje',
                value: (r) => r.state,
                render: (r) => <State value={r.state} />,
              },
            ]}
          />
        </Panel>
      )}
      {history.data?.next_cursor && (
        <Button variant="outline" onClick={history.loadNext} disabled={history.isLoadingMore}>
          {t('Naloži naslednja opravila')}
        </Button>
      )}
    </>
  );
}
export function Results({ embedded = false }: { embedded?: boolean } = {}) {
  useLocale();
  const { project, profile, etag } = useProject(),
    { api } = useApp(),
    [search, setSearch] = useSearchParams(),
    cache = useQueryClient(),
    intent = useIntentKey();
  const scenarios = useCoreScenarios(project.project_id),
    resources = useResources(project.project_id, project.content_hash),
    history = useHistory(project.project_id, 'calculations');
  const [scenarioId, setScenarioId] = useState(''),
    [reason, setReason] = useState(''),
    [partial, setPartial] = useState(false),
    [conditional, setConditional] = useState(false),
    [reportSets, setReportSets] = useState<string[]>([]);
  const calculationQuery =
    !embedded || !search.get('section') || search.get('section') === 'calculation';
  const jobId = calculationQuery ? search.get('job') : null,
    snapshotId = calculationQuery ? search.get('snapshot') : null,
    namespace =
      search.get('namespace') === 'whole_life_inputs_0_3' ? 'whole_life_inputs_0_3' : 'base';
  const snapshot = useQuery({
    queryKey: ['snapshot', namespace, snapshotId],
    enabled: !!snapshotId,
    queryFn: async ({ signal }) =>
      namespace === 'base'
        ? (await api.call('getCalculationSummary', { path: { id: snapshotId! }, signal })).data
        : (await api.call('getWholeLifeCalculation', { path: { id: snapshotId! }, signal })).data,
  });
  const createRoot = useMutation({
    mutationFn: async () => {
      const body: Base.ScenarioCreateRequest = {
        parent_revision_id: null,
        baseline_revision_id: null,
        changes: [],
        reason,
        base_project_revision: ref(project),
        resource_revision_refs: resources.resources.map((r) => ({
          resource_type: r.resource_type,
          revision: ref(r),
        })),
        dataset_revision_refs: project.active_dataset_revision_refs,
      };
      return (
        await api.call('createScenarioRevision', {
          path: { id: project.project_id },
          body,
          ifMatch: etag,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (result) => {
      intent.reset();
      setScenarioId(result.scenario_revision.id);
      void scenarios.refetch();
    },
  });
  const selected = scenarios.data?.items.find((s) => s.id === scenarioId);
  const missingBaselineInputs = (['assessment_scope', 'lifecycle_plan'] as const).filter(
    (type) => !resources.resources.some((resource) => resource.resource_type === type),
  );
  const calculate = useMutation({
    mutationFn: async () => {
      if (!selected || !profile) throw new Error('Izberi scenarij in preveri metodološki profil.');
      const body: Base.CalculationRequest = {
        scenario_revision_id: selected.id,
        methodology_profile_revision_id: profile.id,
        report_set_ids: reportSets,
        allow_partial: partial,
        allow_conditional: conditional,
      };
      return (
        await api.call('enqueueCalculation', {
          path: { id: selected.scenario_id },
          body,
          ifMatch: selected.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setSearch({ job: operation.job_id, ...(embedded ? { section: 'calculation' } : {}) });
      void cache.invalidateQueries({ queryKey: ['history', project.project_id] });
    },
  });
  return (
    <>
      {!embedded && (
        <PageTitle
          eyebrow="08 / Deterministični izračun"
          title={t('Izračun')}
          icon={Calculator}
          description={t(
            'Rezultat je nespremenljiv posnetek izbranega scenarija, vhodov in metodologije.',
          )}
        />
      )}
      <Panel>
        <div className="panel-heading">
          <div>
            <h2>{t('Osnovni scenarij')}</h2>
            <p>{t('Nov scenarij pripne trenutne revizije projekta, popisa in virov.')}</p>
          </div>
          <GitBranch size={22} aria-hidden="true" />
        </div>
        <form
          className="inline-form"
          onSubmit={(e) => {
            e.preventDefault();
            createRoot.mutate();
          }}
        >
          <Field label={t('Razlog osnovnega scenarija')} name="root-reason">
            <input
              id="root-reason"
              required
              value={reason}
              onChange={(e) => setReason(e.target.value)}
            />
          </Field>
          <Button
            variant="outline"
            disabled={
              createRoot.isPending ||
              resources.isPending ||
              !!resources.error ||
              missingBaselineInputs.length > 0 ||
              project.status !== 'active'
            }
          >
            {t('Ustvari osnovni scenarij')}
          </Button>
        </form>
        {!resources.isPending && !resources.error && missingBaselineInputs.length > 0 && (
          <Notice>
            {t('Pred osnovnim scenarijem shrani')}{' '}
            {missingBaselineInputs.includes('assessment_scope') && (
              <Link to="../scope">{t('obseg ocene')}</Link>
            )}
            {missingBaselineInputs.length === 2 && t(' in ')}
            {missingBaselineInputs.includes('lifecycle_plan') && (
              <Link to="../lifecycle">{t('življenjski scenarij')}</Link>
            )}
            {t('. Neopredeljene aktivnosti ostanejo izrecno manjkajoči podatki.')}
          </Notice>
        )}
        <ErrorNotice error={createRoot.error ?? resources.error} />
        {createRoot.data && (
          <p role="status">
            {t('Ustvarjena je scenarijska revizija ')}
            {createRoot.data.scenario_revision.version}.
          </p>
        )}
        <hr />
        <form
          onSubmit={(e) => {
            e.preventDefault();
            calculate.mutate();
          }}
        >
          <Field label={t('Pregledana scenarijska revizija')} name="calculation-scenario">
            <select
              id="calculation-scenario"
              required
              value={scenarioId}
              onChange={(e) => setScenarioId(e.target.value)}
            >
              <option value="">{t('Izberi scenarij')}</option>
              {scenarios.data?.items.map((s) => (
                <option key={s.id} value={s.id} disabled={!s.current_head}>
                  {s.parent_revision ? t('Alternativa') : t('Osnovni scenarij')}
                  {t(' · revizija ')}
                  {s.version} · {s.content_hash.slice(0, 8)} · {s.state}
                  {!s.current_head ? t(' · zgodovinska') : ''}
                </option>
              ))}
            </select>
          </Field>
          <fieldset className="check-group">
            <legend>{t('Poročilni sklopi')}</legend>
            {profile?.report_sets.map((set) => (
              <label className="check-label" key={set.report_set_id}>
                <input
                  type="checkbox"
                  checked={reportSets.includes(set.report_set_id)}
                  onChange={(e) =>
                    setReportSets(
                      e.target.checked
                        ? [...reportSets, set.report_set_id]
                        : reportSets.filter((s) => s !== set.report_set_id),
                    )
                  }
                />
                {t(set.label)} · {set.module_refs.map((m) => m.module_id).join(', ')}
              </label>
            ))}
          </fieldset>
          <div className="check-group">
            <label className="check-label">
              <input
                type="checkbox"
                checked={partial}
                onChange={(e) => setPartial(e.target.checked)}
              />
              {t('Dovoli delni rezultat z izrecno prikazanimi manjkajočimi podatki')}
            </label>
            <label className="check-label">
              <input
                type="checkbox"
                checked={conditional}
                onChange={(e) => setConditional(e.target.checked)}
              />
              {t('Dovoli pogojni rezultat z navedenimi omejitvami')}
            </label>
          </div>
          <ErrorNotice error={scenarios.error ?? calculate.error} />
          <Button
            disabled={
              calculate.isPending ||
              !selected?.current_head ||
              !reportSets.length ||
              project.status !== 'active'
            }
          >
            <Calculator size={17} aria-hidden="true" />
            {t('Zaženi izračun')}
          </Button>
        </form>
        {scenarios.data?.next_cursor && (
          <Button
            type="button"
            variant="outline"
            disabled={scenarios.isLoadingMore}
            onClick={scenarios.loadNext}
          >
            {t('Naloži naslednje scenarije')}
          </Button>
        )}
        {selected && <JsonDetails value={selected} title={t('Preglej pripete vhode scenarija')} />}
      </Panel>
      {jobId && (
        <JobPanel
          jobId={jobId}
          namespace={namespace}
          onResult={(job) => {
            if (
              job.result &&
              [
                'calculation',
                'calculation_snapshot',
                'extended_calculation',
                'extended_calculation_snapshot',
                'whole_life_calculation',
              ].includes(job.result.resource_type)
            ) {
              setSearch({
                snapshot: job.result.resource_id,
                namespace,
                ...(embedded ? { section: 'calculation' } : {}),
              });
              void history.refetch();
            }
          }}
        />
      )}
      {snapshotId && snapshot.isPending && <Busy>{t('Nalagam nespremenljivi rezultat …')}</Busy>}
      <ErrorNotice error={snapshot.error} />
      {snapshot.data &&
        ('input_bundle' in snapshot.data ? (
          <SnapshotView snapshot={snapshot.data} namespace="whole_life_inputs_0_3" />
        ) : (
          <BaseSnapshotView snapshot={snapshot.data} />
        ))}
      <HistoryTable
        history={history.data}
        isPending={history.isPending}
        error={history.error}
        next={history.loadNext}
        loadingMore={history.isLoadingMore}
        kind="calculations"
        onSelect={(item) =>
          setSearch({
            snapshot: item.id,
            namespace: item.namespace,
            ...(embedded ? { section: 'calculation' } : {}),
          })
        }
      />
      <WholeLifeFlow />
    </>
  );
}
export function SnapshotView({
  snapshot,
  namespace,
}: {
  snapshot: Base.CalculationSnapshot | WholeLife.ExtendedCalculationSnapshot;
  namespace: 'base' | 'whole_life_inputs_0_3';
}) {
  useLocale();
  const { project } = useProject();
  if (snapshot.input_bundle.project_id !== project.project_id)
    return (
      <Notice tone="warning">
        {t('Izbrani posnetek pripada drugemu projektu. Odpri ga v njegovem projektnem kontekstu.')}
      </Notice>
    );
  const base = namespace === 'base' ? (snapshot as Base.CalculationSnapshot) : null;
  const lines = base
    ? base.lines.map((l) => ({
        key: l.stable_line_key,
        module: l.reporting_module_id,
        activity: `${l.activity.value} ${l.activity.unit.unit_id}`,
        result: l.result_kgco2e,
        evidence: l.evidence_ids,
        factor: l.factor_observation_id,
      }))
    : (snapshot as WholeLife.ExtendedCalculationSnapshot).lines.map((l) => ({
        key: l.stable_line_key,
        module: l.reporting_module.module_id,
        activity: `${l.activity_value} ${l.activity_unit_id}`,
        result: l.result_kgco2e,
        evidence: l.evidence_refs.map((e) => e.revision.id),
        factor: l.factor.target.definition,
      }));
  return (
    <>
      <Panel>
        <div className="panel-heading">
          <div>
            <h2>{t('Objavljeni rezultat')}</h2>
            <p>
              {new Date(snapshot.created_at).toLocaleString(getLocale())} ·{' '}
              {namespace === 'base' ? t('Osnovni izračun') : t('Razširjeni izračun')}
            </p>
          </div>
          <State value={snapshot.state} />
        </div>
        {base?.newer_changes_available && (
          <Notice tone="warning">
            {t('Na voljo so novejši vhodi. Ta rezultat ostaja pripet na prikazani posnetek.')}
          </Notice>
        )}
        <div className="result-grid">
          {snapshot.report_totals.map((total) => (
            <div className="result-card" key={total.report_set_id}>
              <p>{'label' in total ? t(total.label) : total.report_set_id}</p>
              <strong>
                {total.known_total_kgco2e}
                <small>{t('kg CO₂e')}</small>
              </strong>
              <span>
                {'complete' in total
                  ? total.complete
                  : total.complete_for_profile
                    ? t('Celoten zahtevani sklop')
                    : t('Znani del · nepopolna pokritost')}
              </span>
              {'normalization' in total && total.normalization && (
                <p>
                  {total.normalization.total_per_m2}
                  {t(' kg CO₂e/m² ·')}{' '}
                  {total.normalization.time_basis === 'per_year'
                    ? t('na leto')
                    : t('{0} let', { 0: total.normalization.period_years })}
                </p>
              )}
            </div>
          ))}
        </div>
        <p className="muted">
          {t(
            'Manjkajoče vrednosti niso ničle. Modul D se prikazuje ločeno v svojem poročilnem sklopu.',
          )}
        </p>
        {namespace === 'whole_life_inputs_0_3' &&
          (
            snapshot as WholeLife.ExtendedCalculationSnapshot
          ).input_bundle.calculation_plan.report_sets.some(
            (set) => !set.whole_life_scope_allowed,
          ) && (
            <Notice tone="warning">
              {t(
                'Izbrani plan ne dovoljuje trditve o celotnem življenjskem ciklu. Seštevek velja za izrecno izbrane tokove, obsege in intervale.',
              )}
            </Notice>
          )}
        {namespace === 'whole_life_inputs_0_3' &&
          (snapshot as WholeLife.ExtendedCalculationSnapshot).input_bundle.calculation_plan
            .base_line_keys.length === 0 && (
            <Notice>
              {t('Osnovne materialne vrstice niso vključene v ta razširjeni seštevek.')}
            </Notice>
          )}
        <div className="inline-meta">
          {t('Rezultat ')}
          <Hash value={snapshot.result_hash} />
          {t(' · Vhod')} <Hash value={snapshot.input_bundle.input_hash} />
        </div>
        <Button asChild variant="outline">
          <Link to={`../reports?snapshot=${snapshot.id}&namespace=${namespace}`}>
            {t('Pripravi osnutek poročila')}
          </Link>
        </Button>
      </Panel>
      <SnapshotSourceLane key={`source/${snapshot.id}/${snapshot.result_hash}`}>
        <AveragePeriodDisclosure
          key={`${snapshot.id}/${snapshot.result_hash}`}
          snapshotId={snapshot.id}
          resultHash={snapshot.result_hash}
        />
        {namespace === 'whole_life_inputs_0_3' && (
          <WaterCycleDisclosure
            key={`water/${snapshot.id}/${snapshot.result_hash}`}
            snapshotId={snapshot.id}
            inputHash={snapshot.input_bundle.input_hash}
            resultHash={snapshot.result_hash}
          />
        )}
        {namespace === 'whole_life_inputs_0_3' && (
          <PvSourceChecks
            key={`pv-source/${snapshot.id}/${snapshot.result_hash}`}
            snapshotId={snapshot.id}
            resultHash={snapshot.result_hash}
          />
        )}
        {namespace === 'whole_life_inputs_0_3' && (
          <PvNumericChecks snapshotId={snapshot.id} resultHash={snapshot.result_hash} />
        )}
      </SnapshotSourceLane>
      <Panel className="flush">
        <div className="panel-padding">
          <h2>{t('Sledljive računske vrstice')}</h2>
        </div>
        <DataTable
          data={lines}
          caption={t('Računska knjiga vplivov')}
          columns={[
            { key: 'module', title: 'Modul', value: (r) => r.module },
            { key: 'activity', title: 'Aktivnost', value: (r) => r.activity },
            { key: 'result', title: 'kg CO₂e', value: (r) => r.result },
            { key: 'factor', title: 'Faktor', value: (r) => r.factor },
            {
              key: 'proof',
              title: 'Dokazila',
              value: (r) => r.evidence.join(', '),
              render: (r) => (
                <details>
                  <summary>
                    {r.evidence.length}
                    {t(' dokazil')}
                  </summary>
                  {r.evidence.map((e) => (
                    <p key={e}>
                      <code>{e}</code>
                    </p>
                  ))}
                </details>
              ),
            },
          ]}
        />
        {!base &&
          (snapshot as WholeLife.ExtendedCalculationSnapshot).lines
            .filter(
              (line) =>
                line.origin.namespace === 'extension' &&
                line.origin.target.definition === 'TransportLegExtension',
            )
            .map((line) => (
              <TransportAllocationDisclosure
                key={`${snapshot.id}/${snapshot.result_hash}/${line.stable_line_key}`}
                target={{
                  snapshotId: snapshot.id,
                  resultHash: snapshot.result_hash,
                  workspaceId: snapshot.workspace_id,
                  projectId: project.project_id,
                  line,
                }}
                products={
                  (snapshot as WholeLife.ExtendedCalculationSnapshot).input_bundle.base_bundle
                    .product_revisions
                }
              />
            ))}
      </Panel>
      <Panel>
        <h2>{t('Pokritost in omejitve')}</h2>
        {base ? (
          <>
            <State
              value={
                base.coverage.completeness === 'complete' ? 'current' : base.coverage.completeness
              }
            />
            <p>
              {base.coverage.material_use_count}
              {t(' materialnih postavk ·')} {base.coverage.unknown_mass_count}
              {t(' postavk z neznano maso')}
            </p>
            {base.coverage.limitations.map((l, i) => (
              <Notice key={i} tone="warning">
                {l}
              </Notice>
            ))}
            <DataTable
              caption={t('Pokritost po obsegu in modulu')}
              data={base.coverage.cells}
              columns={[
                { key: 'scope', title: 'Obseg', value: (r) => r.scope_id },
                { key: 'module', title: 'Modul', value: (r) => r.module.module_id },
                { key: 'state', title: 'Pokritost', value: (r) => r.state },
                { key: 'reason', title: 'Razlog', value: (r) => r.reason ?? '—' },
              ]}
            />
          </>
        ) : (
          <JsonDetails title={t('Preberi razširjeno pokritost')} value={snapshot.coverage} />
        )}
        <JsonDetails title={t('Celoten nespremenljivi posnetek')} value={snapshot} />
      </Panel>
    </>
  );
}
function HistoryTable({
  history,
  isPending,
  error,
  kind,
  onSelect,
  next,
  loadingMore,
}: {
  next?: () => void;
  loadingMore?: boolean;
  history?: WholeLife.HistoryPage;
  isPending: boolean;
  error: unknown;
  kind: 'calculations' | 'reports';
  onSelect(item: WholeLife.HistoryItem): void;
}) {
  useLocale();
  return (
    <Panel className="flush">
      <div className="panel-padding">
        <h2>{kind === 'calculations' ? t('Zgodovina izračunov') : t('Shranjena poročila')}</h2>
        <ErrorNotice error={error} />
      </div>
      {isPending ? (
        <Busy />
      ) : (
        <DataTable
          caption={kind === 'calculations' ? t('Izračuni') : t('Poročila')}
          data={history?.items ?? []}
          columns={[
            {
              key: 'created',
              title: 'Ustvarjeno',
              value: (r) => r.created_at,
              render: (r) => (
                <button className="text-link" onClick={() => onSelect(r)}>
                  {new Date(r.created_at).toLocaleString(getLocale())}
                </button>
              ),
            },
            {
              key: 'ns',
              title: 'Podatkovna pot',
              value: (r) => (r.namespace === 'base' ? 'Osnovna' : 'Celoten življenjski cikel'),
            },
            {
              key: 'state',
              title: 'Stanje',
              value: (r) => r.state,
              render: (r) => <State value={r.state} />,
            },
            {
              key: 'hash',
              title: 'Vsebina',
              value: (r) => r.content_hash,
              render: (r) => <Hash value={r.content_hash} />,
            },
          ]}
        />
      )}
      {history?.next_cursor && (
        <div className="panel-padding">
          <p className="muted">
            {t('Seznam je delen; naloženih ')}
            {history.items.length}
            {t(' zapisov.')}
          </p>
          <Button variant="outline" onClick={next} disabled={loadingMore}>
            {t('Naloži naslednje')}
          </Button>
        </div>
      )}
    </Panel>
  );
}
export function Alternatives({
  initialParentId = '',
  embedded = false,
}: { initialParentId?: string; embedded?: boolean } = {}) {
  useLocale();
  const { project } = useProject(),
    { api, session } = useApp(),
    scenarios = useCoreScenarios(project.project_id),
    resources = useResources(project.project_id, project.content_hash),
    intent = useIntentKey();
  const [parentId, setParentId] = useState(initialParentId),
    [reason, setReason] = useState(''),
    [change, setChange] = useState<unknown>();
  const parent = scenarios.data?.items.find((s) => s.id === parentId);
  const preview = useMutation({
    mutationFn: async () => {
      if (!parent) throw new Error('Izberi osnovno scenarijsko revizijo.');
      if (scenarios.error || resources.error || resources.isPending)
        throw new Error('Najprej preberi celoten trenutni nabor scenarijev in projektnih vhodov.');
      const body: Base.ChangePreviewRequest = {
        base_scenario_revision: ref(parent),
        changes: Array.isArray(change)
          ? (change as Base.ScenarioChange[])
          : [change as Base.ScenarioChange],
        reason,
        proposed_input_state: {
          base_project_revision: ref(project),
          resource_revision_refs: resources.resources.map((r) => ({
            resource_type: r.resource_type,
            revision: ref(r),
          })),
          dataset_revision_refs: project.active_dataset_revision_refs,
        },
      };
      return (
        await api.call('previewScenarioChange', {
          path: { id: parent.scenario_id },
          body,
          ifMatch: parent.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: () => intent.reset(),
  });
  const commit = useMutation({
    mutationFn: async () => {
      if (!preview.data || !parent) throw new Error('Najprej pripravi predogled.');
      const p = preview.data;
      const body: Base.ScenarioCreateRequest = {
        parent_revision_id: parent.id,
        baseline_revision_id: parent.baseline_revision?.id ?? parent.id,
        changes: p.changes,
        expected_preview_hash: p.preview_hash,
        reason,
        base_project_revision: p.proposed_input_state.base_project_revision,
        resource_revision_refs: p.proposed_input_state.resource_revision_refs,
        dataset_revision_refs: p.proposed_input_state.dataset_revision_refs,
      };
      return (
        await api.call('createScenarioRevision', {
          path: { id: project.project_id },
          body,
          ifMatch: p.project_revision.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: () => {
      intent.reset();
      void scenarios.refetch();
    },
  });
  const edit = (next: unknown) => {
    setChange(next);
    preview.reset();
    commit.reset();
  };
  return (
    <>
      {!embedded && (
        <PageTitle
          eyebrow="09 / Alternative"
          title={t('Spremeni vhod. Ohrani sled.')}
          icon={GitBranch}
          tone="violet"
          description={t(
            'Alternativa nastane iz pregledane spremembe. Stari rezultat ostane nespremenjen.',
          )}
        />
      )}
      <QuantityRebase />
      <PhysicalChanges />
      <RecommendationAcceptance />
      <Panel>
        <h2>{t('Tipizirana scenarijska sprememba')}</h2>
        <Field label={t('Izhodiščna revizija')} name="alternative-parent">
          <select
            id="alternative-parent"
            value={parentId}
            onChange={(e) => {
              setParentId(e.target.value);
              edit(undefined);
            }}
          >
            <option value="">{t('Izberi scenarij')}</option>
            {scenarios.data?.items.map((s) => (
              <option key={s.id} value={s.id}>
                {t('Revizija ')}
                {s.version} · {s.content_hash.slice(0, 12)}
              </option>
            ))}
          </select>
        </Field>
        {parent && (
          <QuantityAlternativeEditor
            key={'quantity-' + parent.id}
            parent={parent}
            scenarios={scenarios.data?.items ?? []}
            reason={reason}
            onPrepared={edit}
            onInvalidated={() => edit(undefined)}
          />
        )}
        {parent && (
          <ProductAlternativeEditor
            key={parent.id}
            parent={parent}
            scenarios={scenarios.data?.items ?? []}
            reason={reason}
            onPrepared={edit}
            onInvalidated={() => edit(undefined)}
          />
        )}
        {change &&
        typeof change === 'object' &&
        'type' in change &&
        change.type === 'product_substitution' ? (
          <p role="status">{t('Zamenjava proizvoda je pripravljena za predogled.')}</p>
        ) : null}
        <details>
          <summary>{t('Napredni vnos drugih tipiziranih sprememb')}</summary>
          <Button
            variant="outline"
            onClick={() =>
              edit(
                seed(definitionSchema('base', 'ScenarioChange'), 'base', {
                  workspaceId: project.workspace_id,
                  projectId: project.project_id,
                  actor: session.subject,
                }),
              )
            }
          >
            {t('Dodaj spremembo')}
          </Button>
          {Array.isArray(change) && (
            <JsonDetails
              value={change}
              title={t('Količina in ponovni pregled povezave istega proizvoda')}
            />
          )}
          {change !== undefined && !Array.isArray(change) && (
            <SchemaFields
              schema={definitionSchema('base', 'ScenarioChange')}
              family="base"
              value={change}
              onChange={edit}
              label={t('Sprememba')}
            />
          )}
        </details>
        <Field label={t('Razlog alternative')} name="alternative-reason">
          <input
            id="alternative-reason"
            value={reason}
            onChange={(e) => {
              setReason(e.target.value);
              if (Array.isArray(change))
                setChange(
                  change.map((c: Base.ScenarioChange) => ({ ...c, reason: e.target.value })),
                );
              else if (
                change &&
                typeof change === 'object' &&
                'type' in change &&
                change.type === 'product_substitution'
              )
                setChange({ ...change, reason: e.target.value });
              preview.reset();
              commit.reset();
            }}
          />
        </Field>
        <ErrorNotice error={scenarios.error} retry={() => void scenarios.refetch()} />
        <ErrorNotice error={resources.error} retry={() => void resources.refresh()} />
        <ErrorNotice error={preview.error} />
        {parent && !parent.current_head && (
          <Notice tone="warning">
            {t(
              'Izbrana revizija je zgodovinska. Za nov predogled izberi trenutno revizijo scenarija.',
            )}
          </Notice>
        )}
        <Button
          disabled={
            !parent ||
            !parent.current_head ||
            !!scenarios.error ||
            !!resources.error ||
            resources.isPending ||
            change === undefined ||
            !reason ||
            preview.isPending ||
            project.status !== 'active'
          }
          onClick={() => preview.mutate()}
        >
          {t('Pripravi predogled spremembe')}
        </Button>
        {preview.data && (
          <div className="preview-result">
            <h3>{t('Posledice spremembe')}</h3>
            <p>
              {t('Neposredno prizadeto: ')}
              {preview.data.directly_affected_ids.length}
              {t(' · Posredno:')} {preview.data.indirectly_affected_ids.length}
            </p>
            {preview.data.required_reviews.map((r, i) => (
              <Notice key={i} tone="warning">
                {t('Zahtevan pregled: ')}
                {t(r.reason)}
              </Notice>
            ))}
            {preview.data.unresolved_conditions.map((c, i) => (
              <Notice key={i} tone="warning">
                {t(c.reason)}
              </Notice>
            ))}
            <JsonDetails value={preview.data} title={t('Preglej odvisnosti in pine')} />
            <ErrorNotice error={commit.error} />
            <Button
              disabled={
                !preview.data.committable ||
                Date.parse(preview.data.expires_at) <= Date.now() ||
                commit.isPending ||
                commit.isSuccess
              }
              onClick={() => commit.mutate()}
            >
              {t('Sprejmi novo alternativno vejo')}
            </Button>
            {commit.data && (
              <p role="status">
                {t('Alternativna revizija ')}
                {commit.data.scenario_revision.version}
                {t(' je shranjena.')} <Link to="../results">{t('Zaženi njen izračun.')}</Link>
              </p>
            )}
          </div>
        )}
      </Panel>
      <Panel>
        <h2>{t('Shranjene scenarijske revizije')}</h2>
        <DataTable
          caption={t('Scenarijske revizije')}
          data={scenarios.data?.items ?? []}
          columns={[
            { key: 'version', title: 'Revizija', value: (s) => s.version },
            {
              key: 'state',
              title: 'Stanje',
              value: (s) => s.state,
              render: (s) => <State value={s.state} />,
            },
            {
              key: 'hash',
              title: 'Vsebina',
              value: (s) => s.content_hash,
              render: (s) => <Hash value={s.content_hash} />,
            },
            { key: 'changes', title: 'Spremembe', value: (s) => s.change_count },
            {
              key: 'head',
              title: 'Trenutna revizija',
              value: (s) => (s.current_head ? 'Da' : 'Zgodovinska'),
            },
          ]}
        />
        {scenarios.data?.next_cursor && (
          <Button variant="outline" disabled={scenarios.isLoadingMore} onClick={scenarios.loadNext}>
            {t('Naloži naslednje scenarije')}
          </Button>
        )}
      </Panel>
    </>
  );
}
export function Compare({
  initialBaselineId = '',
  embedded = false,
}: { initialBaselineId?: string; embedded?: boolean } = {}) {
  useLocale();
  const { project } = useProject(),
    { api } = useApp(),
    cache = useQueryClient(),
    [search, setSearch] = useSearchParams(),
    history = useHistory(project.project_id, 'calculations'),
    intent = useIntentKey();
  const comparisonId = search.get('comparison');
  const saved = useQuery({
    queryKey: ['saved-comparison', project.project_id, comparisonId],
    enabled: !!comparisonId,
    staleTime: 60000,
    queryFn: async ({ signal }) => {
      const value = (
        await api.call('getComparisonSummary', { path: { id: comparisonId! }, signal })
      ).data;
      const sources = await Promise.all(
        [value.baseline_snapshot_id, value.alternative_snapshot_id].map(
          async (id) => (await api.call('getCalculationSummary', { path: { id }, signal })).data,
        ),
      );
      if (
        value.id !== comparisonId ||
        value.workspace_id !== project.workspace_id ||
        sources.some(
          (source) =>
            source.project_id !== project.project_id ||
            source.workspace_id !== project.workspace_id,
        )
      )
        throw new ApiError(
          502,
          'COMPARISON_CONTEXT_MISMATCH',
          'Shranjena primerjava ne pripada izbranemu projektu in njegovima rezultatoma.',
        );
      return value;
    },
  });
  const [baseline, setBaseline] = useState(initialBaselineId),
    [alternative, setAlternative] = useState(''),
    [reportSet, setReportSet] = useState(''),
    [mode, setMode] = useState<Base.ComparisonRequest['delta_mode']>('full_scope'),
    [reason, setReason] = useState(''),
    [attribution, setAttribution] =
      useState<Base.Comparison['change_attribution']>('design_change');
  const baselineItem = history.data?.items.find((i) => i.id === baseline),
    alternativeItem = history.data?.items.find((i) => i.id === alternative);
  const sameNamespace =
    baselineItem && alternativeItem && baselineItem.namespace === alternativeItem.namespace;
  const snapshot = useQuery({
    queryKey: ['comparison-baseline', baselineItem?.namespace, baseline],
    enabled: !!baselineItem,
    queryFn: async ({ signal }) =>
      baselineItem?.namespace === 'base'
        ? (await api.call('getCalculationSummary', { path: { id: baseline }, signal })).data
        : (await api.call('getWholeLifeCalculation', { path: { id: baseline }, signal })).data,
  });
  const comparison = useMutation({
    mutationFn: async () => {
      if (!sameNamespace || !baselineItem || !alternativeItem || baseline === alternative)
        throw new Error('Izberi dva različna posnetka iz iste podatkovne poti.');
      if (baselineItem.namespace === 'base') {
        const body: Base.ComparisonRequest = {
          baseline_snapshot_id: baseline,
          alternative_snapshot_id: alternative,
          report_set_id: reportSet,
          delta_mode: mode,
        };
        const result = (
          await api.call('createComparisonSummary', { body, idempotencyKey: intent.key(body) })
        ).data;
        if (
          result.workspace_id !== project.workspace_id ||
          result.baseline_snapshot_id !== baseline ||
          result.alternative_snapshot_id !== alternative ||
          result.report_set_id !== reportSet ||
          result.delta_mode !== mode
        )
          throw new ApiError(
            502,
            'COMPARISON_SUMMARY_PIN_MISMATCH',
            'Povzetek primerjave se ne ujema z izbranima rezultatoma.',
          );
        return result;
      }
      const body: WholeLife.ExtendedComparisonRequest = {
        baseline: { id: baseline, result_hash: baselineItem.content_hash },
        alternative: { id: alternative, result_hash: alternativeItem.content_hash },
        report_set_id: reportSet,
        delta_mode: mode,
        change_attribution: attribution,
        reason,
      };
      return (
        await api.call('compareWholeLifeCalculations', { body, idempotencyKey: intent.key(body) })
      ).data;
    },
    onSuccess: (value) => {
      intent.reset();
      if ('comparison_hash' in value) {
        cache.setQueryData(['saved-comparison', project.project_id, value.id], value);
        setSearch({ comparison: value.id, ...(embedded ? { section: 'compare' } : {}) });
      }
    },
  });
  const result = comparison.data ?? saved.data;
  return (
    <>
      {!embedded && (
        <PageTitle
          eyebrow="10 / Odločitev"
          title={t('Primerjava')}
          icon={ArrowLeftRight}
          tone="violet"
          description={t(
            'Primerjaj točna rezultata z enako metodologijo in opredeljenim fizičnim obsegom.',
          )}
        />
      )}
      <Panel>
        <form
          className="form-grid"
          onSubmit={(e) => {
            e.preventDefault();
            comparison.mutate();
          }}
        >
          {[
            ['baseline', 'Izhodiščni rezultat', baseline, setBaseline],
            ['alternative', 'Alternativni rezultat', alternative, setAlternative],
          ].map(([id, label, value, setter]) => (
            <Field key={id as string} label={label as string} name={id as string}>
              <select
                id={id as string}
                required
                value={value as string}
                onChange={(e) => {
                  (setter as (v: string) => void)(e.target.value);
                  comparison.reset();
                }}
              >
                <option value="">{t('Izberi rezultat')}</option>
                {history.data?.items.map((i) => (
                  <option key={`${i.namespace}-${i.id}`} value={i.id}>
                    {new Date(i.created_at).toLocaleString(getLocale())} ·{' '}
                    {i.namespace === 'base' ? t('osnovni') : t('razširjeni')} ·{' '}
                    {i.content_hash.slice(0, 8)}
                  </option>
                ))}
              </select>
            </Field>
          ))}
          <Field label={t('Poročilni sklop')} name="comparison-report-set">
            <select
              id="comparison-report-set"
              required
              value={reportSet}
              onChange={(e) => {
                setReportSet(e.target.value);
                comparison.reset();
              }}
            >
              <option value="">{t('Izberi sklop')}</option>
              {snapshot.data?.report_totals.map((s) => (
                <option key={s.report_set_id}>{s.report_set_id}</option>
              ))}
            </select>
          </Field>
          <Field label={t('Obseg primerjave')} name="comparison-mode">
            <select
              id="comparison-mode"
              value={mode}
              onChange={(e) => {
                setMode(e.target.value as typeof mode);
                comparison.reset();
              }}
            >
              <option value="full_scope">{t('Celoten obseg')}</option>
              <option value="matched_scope">{t('Ujemajoči se obseg')}</option>
              <option value="conditional">{t('Pogojna primerjava')}</option>
            </select>
          </Field>
          {baselineItem?.namespace === 'whole_life_inputs_0_3' && (
            <>
              <Field label={t('Vzrok spremembe')} name="comparison-attribution">
                <select
                  id="comparison-attribution"
                  value={attribution}
                  onChange={(e) => setAttribution(e.target.value as typeof attribution)}
                >
                  {[
                    'design_change',
                    'quantity_correction',
                    'data_update',
                    'methodology_change',
                    'mixed',
                  ].map((a) => (
                    <option key={a}>{a}</option>
                  ))}
                </select>
              </Field>
              <Field label={t('Razlog primerjave')} name="comparison-reason">
                <input
                  id="comparison-reason"
                  required
                  value={reason}
                  onChange={(e) => setReason(e.target.value)}
                />
              </Field>
            </>
          )}
          <div className="full-width">
            <ErrorNotice
              error={history.error ?? snapshot.error ?? comparison.error ?? saved.error}
            />
            {history.data?.next_cursor && (
              <Button
                type="button"
                variant="outline"
                onClick={history.loadNext}
                disabled={history.isLoadingMore}
              >
                {t('Naloži naslednje rezultate')}
              </Button>
            )}
            {baselineItem && alternativeItem && !sameNamespace && (
              <Notice tone="warning">
                {t('Osnovnega in razširjenega rezultata ne moreš primerjati z isto operacijo.')}
              </Notice>
            )}
            <Button disabled={!sameNamespace || baseline === alternative || comparison.isPending}>
              {t('Preveri primerljivost in primerjaj')}
            </Button>
          </div>
        </form>
      </Panel>
      {saved.isFetching && !result && (
        <Busy>{t('Nalagam shranjeno primerjavo in njena pripeta rezultata.')}</Busy>
      )}
      {result && (
        <Panel>
          <div className="panel-heading">
            <h2>{t('Rezultat primerjave')}</h2>
            <State value={result.status} />
          </div>
          {'delta_mode' in result && result.delta_mode === 'matched_scope' && (
            <Notice>
              {t(
                'Primerjava je omejena na ujemajoče se znane prispevke. Manjkajoči moduli ostajajo neznani.',
              )}
            </Notice>
          )}
          {'comparison_hash' in result && (
            <div className="button-row">
              <Button asChild variant="outline">
                <Link to={`../results?snapshot=${result.baseline_snapshot_id}&namespace=base`}>
                  {t('Odpri izhodiščni rezultat')}
                </Link>
              </Button>
              <Button asChild variant="outline">
                <Link to={`../results?snapshot=${result.alternative_snapshot_id}&namespace=base`}>
                  {t('Odpri alternativni rezultat')}
                </Link>
              </Button>
              <Button asChild variant="outline">
                <Link to={`../compare?comparison=${result.id}`}>
                  {t('Odpri shranjeno primerjavo')}
                </Link>
              </Button>
            </div>
          )}
          {'delta_kgco2e' in result && (
            <div className="result-grid">
              <div className="result-card">
                <p>{t('Izhodišče')}</p>
                <strong>
                  {result.baseline_known_kgco2e}
                  <small>{t('kg CO₂e')}</small>
                </strong>
              </div>
              <div className="result-card">
                <p>{t('Alternativa')}</p>
                <strong>
                  {result.alternative_known_kgco2e}
                  <small>{t('kg CO₂e')}</small>
                </strong>
              </div>
              <div className="result-card">
                <p>{t('Razlika')}</p>
                <strong>
                  {result.delta_kgco2e}
                  <small>{t('kg CO₂e')}</small>
                </strong>
                <span>
                  {result.percent_saving !== undefined && result.percent_saving !== null
                    ? t('{0} % prihranka', { 0: result.percent_saving })
                    : (('percent_saving_unavailable_reason' in result
                        ? result.percent_saving_unavailable_reason
                        : 'percent_unavailable_reason' in result
                          ? result.percent_unavailable_reason
                          : null) ?? t('Odstotek ni veljaven za to primerjavo.'))}
                </span>
              </div>
            </div>
          )}
          {'condition_results' in result &&
            result.condition_results.map((c, i) => (
              <Notice key={i} tone={c.status === 'compatible' ? 'info' : 'warning'}>
                {t(c.reason)}
              </Notice>
            ))}
          {'comparison_hash' in result ? (
            <ComparisonDetails key={result.comparison_hash} summary={result} />
          ) : (
            <JsonDetails value={result} title={t('Preglej pokritost in izpuščene obsege')} />
          )}
        </Panel>
      )}
    </>
  );
}
export function Reports({
  initialSnapshotId,
  embedded = false,
}: { initialSnapshotId?: string; embedded?: boolean } = {}) {
  useLocale();
  const { project } = useProject(),
    { api, reportTemplateId } = useApp(),
    [search, setSearch] = useSearchParams(),
    history = useHistory(project.project_id, 'reports'),
    calculations = useHistory(project.project_id, 'calculations'),
    intent = useIntentKey();
  const downloadController = useRef<AbortController | null>(null);
  const snapshotId = search.get('snapshot') ?? initialSnapshotId,
    reportId = search.get('report'),
    jobId = search.get('job'),
    namespace =
      search.get('namespace') === 'whole_life_inputs_0_3' ? 'whole_life_inputs_0_3' : 'base';
  useEffect(() => () => downloadController.current?.abort(), [reportId, namespace]);
  const [purpose, setPurpose] = useState(''),
    [template, setTemplate] = useState(reportTemplateId ?? ''),
    [sourceDistribution, setSourceDistribution] =
      useState<Base.ReportRequest['source_distribution']>('references_only'),
    [formats, setFormats] = useState<Base.ReportRequest['formats']>(['csv', 'portable_json']);
  const readSource = async (id: string, signal: AbortSignal) => {
    const value =
      namespace === 'base'
        ? (await api.call('getCalculationSummary', { path: { id }, signal })).data
        : (await api.call('getWholeLifeCalculation', { path: { id }, signal })).data;
    if (
      value.id !== id ||
      value.project_id !== project.project_id ||
      value.workspace_id !== project.workspace_id
    )
      throw new ApiError(
        502,
        'REPORT_SOURCE_CONTEXT_MISMATCH',
        'Rezultat poročila se ne ujema z izbranim projektom in delovnim prostorom.',
      );
    return value;
  };
  const snapshot = useQuery({
    queryKey: ['report-source', namespace, project.project_id, snapshotId],
    enabled: !!snapshotId,
    queryFn: ({ signal }) => readSource(snapshotId!, signal),
  });
  const report = useQuery({
    queryKey: ['report', namespace, project.project_id, reportId],
    enabled: !!reportId,
    queryFn: async ({ signal }) => {
      const value =
        namespace === 'base'
          ? (await api.call('getReport', { path: { id: reportId! }, signal })).data
          : (await api.call('getWholeLifeReport', { path: { id: reportId! }, signal })).data;
      if (value.id !== reportId || value.workspace_id !== project.workspace_id)
        throw new ApiError(
          502,
          'REPORT_CONTEXT_MISMATCH',
          'Poročilo se ne ujema z zahtevano oznako in delovnim prostorom.',
        );
      const source = await readSource(value.snapshot_id, signal);
      if (source.result_hash !== value.snapshot_result_hash)
        throw new ApiError(
          502,
          'REPORT_RESULT_PIN_MISMATCH',
          'Poročilo ni pripeto na točni prebrani rezultat.',
        );
      return value;
    },
  });
  const generate = useMutation({
    mutationFn: async () => {
      if (!snapshot.data) throw new Error('Izberi nespremenljiv rezultat.');
      const body: Base.ReportRequest = {
        snapshot_result_hash: snapshot.data.result_hash,
        purpose,
        template_revision: template,
        formats,
        source_distribution: sourceDistribution,
        requested_initial_status: 'generated',
      };
      return namespace === 'base'
        ? (
            await api.call('enqueueReport', {
              path: { id: snapshot.data.id },
              body,
              idempotencyKey: intent.key(body),
            })
          ).data
        : (
            await api.call('generateWholeLifeReport', {
              path: { id: snapshot.data.id },
              body,
              idempotencyKey: intent.key(body),
            })
          ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setSearch({
        job: 'job_id' in operation ? operation.job_id : operation.id,
        namespace,
        ...(embedded ? { section: 'reports' } : {}),
      });
    },
  });
  const download = useMutation({
    mutationFn: async (
      target:
        | { kind: 'artifact'; artifact: Base.PublishedReport['artifacts'][number] }
        | { kind: 'manifest' | 'bundle' },
    ) => {
      downloadController.current?.abort();
      const abort = new AbortController();
      downloadController.current = abort;
      try {
        if (target.kind === 'artifact') {
          const artifact = target.artifact;
          const blob = await api.artifact(artifact.artifact_id, artifact.artifact_hash, {
            signal: abort.signal,
          });
          return {
            blob,
            filename: `porocilo-${reportId}.${artifact.format === 'portable_json' ? 'json' : artifact.format}`,
          };
        }
        if (!reportId) throw new Error('Najprej preberi shranjeno poročilo.');
        const operation =
          target.kind === 'bundle'
            ? namespace === 'base'
              ? 'getReportBundle'
              : 'getWholeLifeReportBundle'
            : namespace === 'base'
              ? 'getReportManifest'
              : 'getWholeLifeReportManifest';
        const result = await api.call(operation, {
          path: { id: reportId },
          signal: abort.signal,
        });
        if (
          !result.etag ||
          !/^"[a-f0-9]{64}"$/u.test(result.etag) ||
          (await sha256(await result.data.arrayBuffer())) !== result.etag.slice(1, -1)
        )
          throw new ApiError(
            502,
            target.kind === 'bundle'
              ? 'REPORT_BUNDLE_HASH_MISMATCH'
              : 'REPORT_MANIFEST_HASH_MISMATCH',
            target.kind === 'bundle'
              ? 'Preneseni ZIP se ne ujema s preverjenim strežniškim prstnim odtisom.'
              : 'Preneseni manifest se ne ujema s preverjenim strežniškim prstnim odtisom.',
          );
        if (
          target.kind === 'bundle' &&
          result.data.type.split(';')[0].trim().toLowerCase() !== 'application/zip'
        )
          throw new ApiError(
            502,
            'REPORT_BUNDLE_TYPE_MISMATCH',
            'Strežnik ni vrnil pričakovanega arhiva ZIP.',
          );
        abort.signal.throwIfAborted();
        return {
          blob: result.data,
          filename:
            target.kind === 'bundle'
              ? `porocilo-${reportId}.zip`
              : `porocilo-${reportId}-manifest.json`,
        };
      } finally {
        if (downloadController.current === abort) downloadController.current = null;
      }
    },
    onSuccess: ({ blob, filename }) => downloadBlob(blob, filename),
  });
  return (
    <>
      {!embedded && (
        <PageTitle
          eyebrow="11 / Poročilo in pregled"
          title={t('Poročilo')}
          icon={FileCheck2}
          tone="blue"
          description={t(
            'Osnutek nastane iz točnega posnetka. Izdaja zahteva odobreno oceno in dovoljenje izdajatelja.',
          )}
        />
      )}
      <Panel>
        <h2>{t('Pripravi osnutek')}</h2>
        <form
          className="form-grid"
          onSubmit={(e) => {
            e.preventDefault();
            generate.mutate();
          }}
        >
          <div className="full-width">
            <Field label={t('Rezultat za poročilo')} name="report-snapshot">
              <select
                id="report-snapshot"
                required
                value={snapshotId ?? ''}
                onChange={(e) => {
                  const item = calculations.data?.items.find((i) => i.id === e.target.value);
                  if (item)
                    setSearch({
                      snapshot: item.id,
                      namespace: item.namespace,
                      ...(embedded ? { section: 'reports' } : {}),
                    });
                }}
              >
                <option value="">{t('Izberi rezultat')}</option>
                {calculations.data?.items.map((i) => (
                  <option key={i.id} value={i.id}>
                    {new Date(i.created_at).toLocaleString(getLocale())} ·{' '}
                    {i.content_hash.slice(0, 12)} ·{' '}
                    {i.namespace === 'base' ? t('osnovni') : t('razširjeni')}
                  </option>
                ))}
              </select>
            </Field>
          </div>
          <Field label={t('Namen poročila')} name="report-purpose">
            <input
              id="report-purpose"
              required
              value={purpose}
              onChange={(e) => setPurpose(e.target.value)}
            />
          </Field>
          <Field
            label={t('Izdaja predloge')}
            name="report-template"
            hint={t('Točna podprta izdaja strežniške predloge.')}
          >
            <input
              id="report-template"
              required
              value={template}
              onChange={(e) => setTemplate(e.target.value)}
            />
          </Field>
          <fieldset className="check-group full-width">
            <legend>{t('Formati')}</legend>
            {(['pdf', 'csv', 'portable_json'] as const).map((f) => (
              <label className="check-label" key={f}>
                <input
                  type="checkbox"
                  checked={formats.includes(f)}
                  onChange={(e) =>
                    setFormats(e.target.checked ? [...formats, f] : formats.filter((x) => x !== f))
                  }
                />
                {f === 'portable_json' ? t('Prenosljivi JSON') : f.toUpperCase()}
              </label>
            ))}
          </fieldset>
          <div className="full-width">
            <Field
              label={t('Izvirniki v poročilnem ZIP')}
              name="report-source-distribution"
              hint={t(
                'Strežnik preveri dejanske pravice vsakega vira. Omejeni izvirniki ostanejo reference.',
              )}
            >
              <select
                id="report-source-distribution"
                value={sourceDistribution}
                onChange={(e) =>
                  setSourceDistribution(e.target.value as Base.ReportRequest['source_distribution'])
                }
              >
                <option value="references_only">{t('Samo reference virov')}</option>
                <option value="allowed_sources_only">
                  {t('Dodaj izvirnike z dovoljenim razpošiljanjem')}
                </option>
              </select>
            </Field>
          </div>
          <div className="full-width">
            <Notice>
              {t(
                'ZIP združi izbrane izvoze in manifesta izvora. Omejenih izvirnikov ne razpošilja.',
              )}
            </Notice>
            <ErrorNotice error={calculations.error ?? snapshot.error ?? generate.error} />
            {calculations.data?.next_cursor && (
              <Button
                type="button"
                variant="outline"
                onClick={calculations.loadNext}
                disabled={calculations.isLoadingMore}
              >
                {t('Naloži naslednje rezultate')}
              </Button>
            )}
            <Button
              disabled={
                !snapshot.data ||
                !formats.length ||
                generate.isPending ||
                project.status !== 'active'
              }
            >
              {t('Pripravi osnutek poročila')}
            </Button>
          </div>
        </form>
      </Panel>
      {jobId && (
        <JobPanel
          jobId={jobId}
          namespace={namespace}
          onResult={(job) => {
            if (
              job.result &&
              ['report', 'published_report', 'extended_report'].includes(job.result.resource_type)
            ) {
              setSearch({
                report: job.result.resource_id,
                namespace,
                ...(embedded ? { section: 'reports' } : {}),
              });
              void history.refetch();
            }
          }}
        />
      )}
      <ErrorNotice error={report.error} />
      {reportId && report.isPending && <Busy>{t('Nalagam poročilo …')}</Busy>}
      {report.data && (
        <Panel>
          <div className="panel-heading">
            <div>
              <h2>{report.data.purpose}</h2>
              <p>
                {t('Predloga ')}
                {report.data.template_revision}
                {t(' · rezultat')} <Hash value={report.data.snapshot_result_hash} />
              </p>
            </div>
            <State value={report.data.status} />
          </div>
          <div className="button-row">
            {report.data.artifacts.map((a) => (
              <Button
                key={a.artifact_id}
                variant="outline"
                disabled={download.isPending}
                onClick={() => download.mutate({ kind: 'artifact', artifact: a })}
              >
                <Download size={16} aria-hidden="true" />
                {t('Prenesi ')}
                {a.format === 'portable_json' ? t('JSON') : a.format.toUpperCase()}
              </Button>
            ))}
            <Button
              variant="outline"
              disabled={download.isPending}
              onClick={() => download.mutate({ kind: 'bundle' })}
            >
              {t('Prenesi poročilo ZIP')}
            </Button>
            <Button
              variant="outline"
              disabled={download.isPending}
              onClick={() => download.mutate({ kind: 'manifest' })}
            >
              {t('Prenesi manifest izvora')}
            </Button>
            {download.isPending && (
              <Button variant="outline" onClick={() => downloadController.current?.abort()}>
                {t('Prekliči prenos poročila')}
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
          <JsonDetails value={report.data} title={t('Preberi podatke poročila')} />
          <AssessmentWorkflow
            snapshotId={report.data.snapshot_id}
            namespace={namespace}
            report={report.data}
            onChanged={() => {
              void report.refetch();
              void history.refetch();
            }}
          />
        </Panel>
      )}
      <HistoryTable
        history={history.data}
        isPending={history.isPending}
        error={history.error}
        next={history.loadNext}
        loadingMore={history.isLoadingMore}
        kind="reports"
        onSelect={(item) =>
          setSearch({
            report: item.id,
            namespace: item.namespace,
            ...(embedded ? { section: 'reports' } : {}),
          })
        }
      />
    </>
  );
}
function AssessmentWorkflow({
  snapshotId,
  namespace,
  report,
  onChanged,
}: {
  snapshotId: string;
  namespace: 'base' | 'whole_life_inputs_0_3';
  report: Base.PublishedReport;
  onChanged(): void;
}) {
  useLocale();
  const { api } = useApp(),
    intent = useIntentKey(),
    [reason, setReason] = useState(''),
    [reviewIds, setReviewIds] = useState<readonly string[] | null>(null);
  const snapshot = useQuery({
    queryKey: ['snapshot', namespace, snapshotId],
    queryFn: async ({ signal }) =>
      namespace === 'base'
        ? (await api.call('getCalculationSummary', { path: { id: snapshotId }, signal })).data
        : (await api.call('getWholeLifeCalculation', { path: { id: snapshotId }, signal })).data,
  });
  const assessmentId = snapshot.data?.assessment_revision_ref.id;
  const assessment = useQuery({
    queryKey: ['assessment', namespace, assessmentId],
    enabled: !!assessmentId,
    queryFn: ({ signal }) =>
      namespace === 'base'
        ? api.call('getAssessmentRevision', { path: { id: assessmentId! }, signal })
        : api.call('getWholeLifeAssessmentRevision', { path: { id: assessmentId! }, signal }),
  });
  const transition = useMutation({
    mutationFn: async (to: Base.AssessmentTransitionRequest['to_state']) => {
      if (!assessment.data) throw new Error('Ocena še ni prebrana.');
      const body: Base.AssessmentTransitionRequest = {
        from_state: assessment.data.data.workflow.state,
        to_state: to,
        assessment_revision: ref(assessment.data.data.assessment_revision),
        review_decision_ids: to === 'approved' ? [...(reviewIds ?? [])] : [],
        reason,
      };
      return api.call(
        namespace === 'base' ? 'transitionAssessmentRevision' : 'transitionWholeLifeAssessment',
        {
          path: { id: assessmentId! },
          body,
          ifMatch: assessment.data.etag ?? assessment.data.data.workflow.state_hash,
          idempotencyKey: intent.key(body),
        },
      );
    },
    onSuccess: () => {
      intent.reset();
      void assessment.refetch();
      onChanged();
    },
  });
  const issue = useMutation({
    mutationFn: async () => {
      if (!assessment.data) throw new Error('Ocena še ni prebrana.');
      const body: Base.ReportTransitionRequest = {
        from_state: report.status,
        to_state: 'issued',
        snapshot_result_hash: report.snapshot_result_hash,
        approved_assessment_revision: ref(assessment.data.data.assessment_revision),
        reason,
      };
      return api.call(namespace === 'base' ? 'transitionReport' : 'transitionWholeLifeReport', {
        path: { id: report.id },
        body,
        ifMatch: report.state_hash,
        idempotencyKey: intent.key(body),
      });
    },
    onSuccess: () => {
      intent.reset();
      onChanged();
    },
  });
  const state = assessment.data?.data.workflow.state;
  const next: Partial<Record<Base.AssessmentState['state'], Base.AssessmentState['state'][]>> = {
    draft: ['in_review'],
    in_review: ['changes_requested', 'approved'],
    changes_requested: ['in_review'],
    approved: ['changes_requested'],
    issued: [],
  };
  return (
    <div className="workflow">
      <h3>{t('Pregled ocene')}</h3>
      {state && <State value={state} />}
      <ErrorNotice error={assessment.error ?? transition.error ?? issue.error} />
      <Field label={t('Razlog pregleda ali izdaje')} name="workflow-reason">
        <input id="workflow-reason" value={reason} onChange={(e) => setReason(e.target.value)} />
      </Field>
      {assessment.data && snapshot.data && (
        <AssessmentReviews
          key={assessmentId}
          assessment={ref(assessment.data.data.assessment_revision)}
          snapshot={snapshot.data}
          onConfirmed={setReviewIds}
        />
      )}
      <div className="button-row">
        {state &&
          next[state]?.map((to) => (
            <Button
              key={to}
              variant="outline"
              disabled={
                !reason || transition.isPending || (to === 'approved' && reviewIds === null)
              }
              onClick={() => transition.mutate(to)}
            >
              {
                {
                  in_review: 'Predaj v pregled',
                  changes_requested: 'Zahtevaj popravke',
                  approved: 'Odobri oceno',
                  draft: 'Vrni v osnutek',
                  issued: 'Izdaj',
                }[to]
              }
            </Button>
          ))}
        {state === 'approved' && report.status === 'generated' && (
          <Button disabled={!reason || issue.isPending} onClick={() => issue.mutate()}>
            {t('Izdaj poročilo')}
          </Button>
        )}
      </div>
      <p className="muted">{t('Strežnik za vsako dejanje preveri projektno članstvo in vlogo.')}</p>
    </div>
  );
}
