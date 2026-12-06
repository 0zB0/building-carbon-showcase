import { t, useLocale } from '../i18n';
import { RotateCw } from 'lucide-react';
import { useEffect, useRef, useState } from 'react';
import { Link, useSearchParams } from 'react-router';
import { useInfiniteQuery, useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { AverageV2Rt, Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useCoreScenarios } from '../data';
import {
  Button,
  Busy,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  PageTitle,
  Panel,
  State,
  usePreparedIntent,
} from '../components/ui';
import {
  averageReplacementDisclosure,
  averageReplacementOptInV2,
  verifyAverageAdoption,
} from '../domain/averageReplacements';
import {
  averageV2AdoptedImpacts,
  averageV2AdoptionWrite,
  averageV2BindRequest,
  averageV2ModelRequest,
  averageV2PlanRequest,
  averageV2ReviewSources,
  averageV2ScenarioWrite,
  createAverageV2RequestLane,
  readAverageV2Context,
  verifyAverageV2Candidate,
  verifyAverageV2MaterialPage,
  verifyAverageV2Plan,
  verifyAverageV2Receipt,
  verifyAverageV2Progress,
} from '../domain/averageReplacementsV2';
import type { AverageV2Context } from '../domain/averageReplacementsV2';
import { hashRecord } from '../domain/canonical';
import { samePin } from '../domain/epdSourceSets';
import { ref } from '../domain/inventory';
import { AverageReplacementsV2Mapping } from './AverageReplacementsV2Mapping';
import { SubjectReview } from './Sources';
import { JobPanel } from './Results';

const unit = (value: Base.UnitRef | null | undefined) =>
  value
    ? ({ m3: 'm³', m2: 'm²', year: 'let', kg: 'kg', item: 'kos' }[value.unit_id] ?? value.unit_id)
    : 'enota ni znana';
export function AverageReplacementsV2({ embedded = false }: { embedded?: boolean }) {
  useLocale();
  const { project } = useProject();
  return <AverageV2Flow key={project.project_id} embedded={embedded} />;
}
function AverageV2Flow({ embedded }: { embedded: boolean }) {
  useLocale();
  const { api, session } = useApp(),
    { project, profile, refresh } = useProject(),
    cache = useQueryClient();
  const [search, setSearch] = useSearchParams();
  const [context, setContext] = useState<AverageV2Context | null>(null),
    [reason, setReason] = useState(''),
    [sourceAck, setSourceAck] = useState(false),
    [periodAck, setPeriodAck] = useState(false),
    [adoptAck, setAdoptAck] = useState(false),
    [bindAck, setBindAck] = useState(false),
    [partialAck, setPartialAck] = useState(false),
    [conditionalAck, setConditionalAck] = useState(false),
    [locked, setLocked] = useState(''),
    [representativeId, setRepresentativeId] = useState(''),
    [factorId, setFactorId] = useState(''),
    [reportId, setReportId] = useState(''),
    [impactId, setImpactId] = useState(''),
    [selectedIds, setSelectedIds] = useState<readonly string[]>([]),
    [basisId, setBasisId] = useState(''),
    [batchRows, setBatchRows] = useState<readonly AverageV2Rt.SourceMaterialRow[]>([]),
    [mappings, setMappings] = useState<readonly Base.MappingDecision[]>([]),
    [mappingBasis, setMappingBasis] = useState<Base.ScenarioRevision | null>(null),
    [receipt, setReceipt] = useState<AverageV2Rt.BindBatchReceipt | null>(null),
    [ready, setReady] = useState<Base.ScenarioRevision | null>(null),
    [jobId, setJobId] = useState(''),
    [resultHash, setResultHash] = useState(''),
    [actionError, setActionError] = useState<unknown>(null),
    [pages, setPages] = useState<readonly { cursor?: string; offset: number }[]>([{ offset: 0 }]);
  const planIntent = usePreparedIntent<{
      body: AverageV2Rt.SourcePlanPrepareRequest;
      context: AverageV2Context;
    }>(),
    modelIntent = usePreparedIntent<{ body: AverageV2Rt.ModelPrepareRequest; etag: string }>(),
    adoptIntent = usePreparedIntent<{
      body: Base.ResourceWriteRequest;
      impact: Base.ImpactObservation;
      etag: string;
    }>(),
    bindIntent = usePreparedIntent<{
      body: AverageV2Rt.BindBatchRequest;
      context: AverageV2Context;
    }>(),
    scenarioIntent = usePreparedIntent<{ body: Base.ScenarioCreateRequest; etag: string }>(),
    calculateIntent = usePreparedIntent<Base.CalculationRequest>();
  const lifetime = useRef<AbortController | null>(null);
  const [requestLane] = useState(createAverageV2RequestLane);
  const jobCurrent = useRef<(() => boolean) | null>(null);
  useEffect(() => {
    const controller = new AbortController();
    lifetime.current = controller;
    return () => {
      controller.abort();
      lifetime.current?.abort();
      lifetime.current = null;
    };
  }, [api, session.subject]);
  function flight() {
    const controller = lifetime.current;
    if (!controller || controller.signal.aborted)
      throw new DOMException('Obrazec je zaprt.', 'AbortError');
    return {
      signal: controller.signal,
      current: () => lifetime.current === controller && !controller.signal.aborted,
    };
  }
  function native<T>(signal: AbortSignal, operation: (signal: AbortSignal) => Promise<T>) {
    const controller = lifetime.current;
    if (!controller || controller.signal.aborted)
      throw new DOMException('Obrazec je zaprt.', 'AbortError');
    const bound = AbortSignal.any([signal, controller.signal]);
    return requestLane(bound, () => operation(bound));
  }
  function update(values: Record<string, string>) {
    setSearch((old) => {
      const next = new URLSearchParams(old);
      for (const [key, value] of Object.entries(values)) {
        if (value) next.set(key, value);
        else next.delete(key);
      }
      return next;
    });
  }
  async function fresh(signal: AbortSignal) {
    if (!profile) throw new Error('Izberi profil projekta.');
    return readAverageV2Context(api, project.project_id, profile, signal);
  }
  const candidateId = search.get('candidate'),
    explicitPlanId = search.get('plan'),
    snapshotId = search.get('snapshot');
  const scopeKey = `${explicitPlanId ?? ''}:${candidateId ?? ''}`;
  const lastScope = useRef(scopeKey);
  useEffect(() => {
    if (lastScope.current === scopeKey) return;
    lastScope.current = scopeKey;
    lifetime.current?.abort();
    lifetime.current = new AbortController();
    planIntent.reset();
    modelIntent.reset();
    adoptIntent.reset();
    bindIntent.reset();
    scenarioIntent.reset();
    calculateIntent.reset();
    setLocked('');
    setBatchRows([]);
    setMappings([]);
    setMappingBasis(null);
    setReceipt(null);
    setReady(null);
    setImpactId('');
    setJobId('');
    setResultHash('');
    setBindAck(false);
    setPartialAck(false);
    setConditionalAck(false);
  }, [scopeKey]);
  const candidateQuery = useQuery({
    queryKey: ['average-v2-candidate', project.project_id, candidateId],
    enabled: !!candidateId,
    retry: false,
    queryFn: ({ signal }) =>
      native(signal, async (bound) =>
        verifyAverageV2Candidate(
          (
            await api.call('getAverageReplacementCandidateV2', {
              path: { candidate_id: candidateId! },
              signal: bound,
            })
          ).data,
          project,
        ),
      ),
  });
  const planId = explicitPlanId ?? candidateQuery.data?.model.source_plan_revision.id;
  const planQuery = useQuery({
    queryKey: ['average-v2-plan', project.project_id, planId],
    enabled: !!planId,
    retry: false,
    queryFn: ({ signal }) =>
      native(signal, async (bound) =>
        verifyAverageV2Plan(
          (
            await api.call('getAverageReplacementSourcePlanV2', {
              path: { source_plan_id: planId! },
              signal: bound,
            })
          ).data,
          project,
        ),
      ),
  });
  const plan = planQuery.data;
  const mismatch =
    !!plan &&
    !!candidateQuery.data &&
    !samePin(plan.source_plan_revision, candidateQuery.data.model.source_plan_revision);
  const candidate = mismatch ? undefined : candidateQuery.data;
  const progress = useInfiniteQuery({
    queryKey: [
      'average-v2-progress',
      project.project_id,
      plan?.source_plan_revision,
      candidate?.id,
      candidate?.content_hash,
    ],
    enabled: !!plan && !!candidate,
    retry: false,
    initialPageParam: undefined as string | undefined,
    queryFn: ({ signal, pageParam }) =>
      native(signal, async (bound) =>
        verifyAverageV2Progress(
          (
            await api.call('getAverageReplacementBindingProgressV2', {
              path: { source_plan_id: plan!.source_plan_revision.id },
              query: {
                limit: 200,
                candidate_id: candidate!.id,
                lifecycle_resource_id: plan!.lifecycle_resource_revision.id,
                lifecycle_resource_hash: plan!.lifecycle_resource_revision.content_hash,
                ...(pageParam ? { cursor: pageParam } : {}),
              },
              signal: bound,
            })
          ).data,
          plan!,
          candidate!,
          pageParam,
        ),
      ),
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
  const observed = progress.data?.pages.flatMap((p) => p.items) ?? [];
  const progressRepeated =
    new Set(observed.map((r) => r.binding_revision.id)).size !== observed.length ||
    new Set(observed.map((r) => r.material_use_revision.id)).size !== observed.length;
  const savedIds = new Set(progressRepeated ? [] : observed.map((r) => r.material_use_revision.id));
  useEffect(() => {
    setPages([{ offset: 0 }]);
    setSelectedIds([]);
    setRepresentativeId('');
    setFactorId('');
  }, [plan?.source_plan_revision.id, plan?.source_plan_revision.content_hash]);
  const position = pages.at(-1)!;
  const materials = useQuery({
    queryKey: [
      'average-v2-materials',
      plan?.source_plan_revision.id,
      plan?.source_plan_revision.content_hash,
      position.cursor,
    ],
    enabled: !!plan,
    retry: false,
    queryFn: ({ signal }) =>
      native(signal, async (bound) =>
        verifyAverageV2MaterialPage(
          (
            await api.call('getAverageReplacementSourceMaterialsV2', {
              path: { source_plan_id: plan!.source_plan_revision.id },
              query: { limit: 200, ...(position.cursor ? { cursor: position.cursor } : {}) },
              signal: bound,
            })
          ).data,
          plan!,
          position.offset,
          position.cursor,
        ),
      ),
  });
  const scenarios = useCoreScenarios(project.project_id);
  const basis = scenarios.data?.items.find((s) => s.id === basisId && s.current_head);
  const representative = materials.data?.items.find(
    (r) => r.material_use_revision.id === representativeId,
  );
  const selected =
    materials.data?.items.filter((r) => selectedIds.includes(r.material_use_revision.id)) ?? [];
  const impacts = context && candidate ? averageV2AdoptedImpacts(context, candidate) : [];
  const impact = impacts.find((i) => i.id === impactId);
  const reviewSources = context ? averageV2ReviewSources(context) : [];

  const open = useMutation({
    mutationFn: async () => {
      const active = flight();
      return { context: await fresh(active.signal), active };
    },
    onSuccess: ({ context: value, active }) => {
      if (active.current()) setContext(value);
    },
  });
  const preparePlan = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!sourceAck || !reason.trim()) throw new Error('Potrdi izvorno pripravo in vnesi razlog.');
      setLocked('plan');
      const intent = await planIntent.prepare({ project: project.project_id, reason }, async () => {
        const current = await fresh(active.signal);
        return { body: averageV2PlanRequest(current, reason), context: current };
      });
      const value = verifyAverageV2Plan(
        (
          await native(active.signal, (bound) =>
            api.call('prepareAverageReplacementSourcePlanV2', {
              path: { project_id: project.project_id },
              body: intent.value.body,
              ifMatch: intent.value.context.etag,
              idempotencyKey: intent.key,
              signal: bound,
            }),
          )
        ).data,
        project,
        intent.value.body,
      );
      return { value, context: intent.value.context, active };
    },
    onSuccess: ({ value, context: current, active }) => {
      if (!active.current()) return;
      cache.setQueryData(
        ['average-v2-plan', project.project_id, value.source_plan_revision.id],
        value,
      );
      setContext(current);
      update({ plan: value.source_plan_revision.id, candidate: '', batch: '', snapshot: '' });
      setLocked('');
      planIntent.reset();
    },
  });
  const prepareModel = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!plan || !representative || !periodAck)
        throw new Error('Izberi reprezentativno postavko in potrdi omejeni model obdobja.');
      setLocked('model');
      const intent = await modelIntent.prepare(
        {
          plan: plan.source_plan_revision,
          row: representative.material_use_revision,
          factorId,
          reportId,
          reason,
        },
        async () => {
          const current = await fresh(active.signal);
          return {
            body: averageV2ModelRequest(current, plan, representative, factorId, reportId, reason),
            etag: current.etag,
          };
        },
      );
      const value = await verifyAverageV2Candidate(
        (
          await native(active.signal, (bound) =>
            api.call('prepareAverageReplacementModelV2', {
              path: { source_plan_id: plan.source_plan_revision.id },
              body: intent.value.body,
              ifMatch: intent.value.etag,
              idempotencyKey: intent.key,
              signal: bound,
            }),
          )
        ).data,
        project,
        plan,
        intent.value.body,
      );
      return { value, active };
    },
    onSuccess: ({ value, active }) => {
      if (!active.current()) return;
      cache.setQueryData(['average-v2-candidate', project.project_id, value.id], value);
      update({ candidate: value.id, batch: '', snapshot: '' });
      setLocked('');
      modelIntent.reset();
      setAdoptAck(false);
      setImpactId('');
      setBatchRows([]);
      setMappings([]);
      setReceipt(null);
      setReady(null);
    },
  });
  const adopt = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!candidate || !plan || !adoptAck)
        throw new Error('Izrecno potrdi objavo ločene inženirske izpeljave.');
      setLocked('adopt');
      const intent = await adoptIntent.prepare({ candidate: ref(candidate), reason }, async () => {
        const current = await fresh(active.signal);
        return {
          ...(await averageV2AdoptionWrite(current, plan, candidate, session.subject, reason)),
          etag: current.etag,
        };
      });
      const written = (
        await api.call('putProjectResource', {
          path: { id: project.project_id, resource_type: 'manual_catalog' },
          body: intent.value.body,
          ifMatch: intent.value.etag,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      await verifyAverageAdoption(written, intent.value.body);
      return { current: await fresh(active.signal), active };
    },
    onSuccess: async ({ current, active }) => {
      if (active.current()) {
        setContext(current);
        setLocked('');
        adoptIntent.reset();
        await refresh();
      }
    },
  });
  const bind = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!plan || !candidate || !impact || !bindAck || !batchRows.length)
        throw new Error('Potrdi točno serijo po običajnih pregledih in povezavah.');
      setLocked('bind');
      const intent = await bindIntent.prepare(
        {
          plan: plan.source_plan_revision,
          candidate: ref(candidate),
          impact: ref(impact),
          rows: batchRows.map((r) => r.material_use_revision),
          mappings: mappings.map(ref),
          reason,
        },
        async () => {
          const current = await fresh(active.signal);
          return {
            body: averageV2BindRequest(
              current,
              plan,
              candidate,
              impact,
              batchRows,
              mappings,
              reason,
            ),
            context: current,
          };
        },
      );
      const value = await verifyAverageV2Receipt(
        (
          await native(active.signal, (bound) =>
            api.call('bindAverageReplacementsV2', {
              path: { project_id: project.project_id },
              body: intent.value.body,
              ifMatch: intent.value.context.etag,
              idempotencyKey: intent.key,
              signal: bound,
            }),
          )
        ).data,
        intent.value.context,
        intent.value.body,
      );
      return { value, active };
    },
    onSuccess: ({ value, active }) => {
      if (active.current()) {
        setReceipt(value);
        update({ batch: value.id });
        setLocked('');
        bindIntent.reset();
        setBindAck(false);
        setSelectedIds([]);
        void progress.refetch();
      }
    },
  });
  const create = useMutation({
    mutationFn: async () => {
      const active = flight();
      const source = mappingBasis ?? basis;
      if (!source || (!receipt && (!observed.length || progressRepeated)))
        throw new Error('Najprej odpri dejansko shranjene vezave in izberi izvorni scenarij.');
      setLocked('scenario');
      const intent = await scenarioIntent.prepare(
        {
          basis: ref(source),
          receipt: receipt ? ref(receipt) : null,
          observed: observed.map((r) => r.binding_revision),
          reason,
        },
        async () => {
          const current = await fresh(active.signal);
          return { body: averageV2ScenarioWrite(current, source, reason), etag: current.etag };
        },
      );
      const value = (
        await api.call('createScenarioRevision', {
          path: { id: project.project_id },
          body: intent.value.body,
          ifMatch: intent.value.etag,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      if (
        value.scenario_revision.project_id !== project.project_id ||
        (await hashRecord(value.scenario_revision)).content_hash !==
          value.scenario_revision.content_hash
      )
        throw new Error('Novi scenarij nima pravilnega projektnega pečata.');
      return { value, active };
    },
    onSuccess: ({ value, active }) => {
      if (active.current()) {
        setReady(value.scenario_revision);
        setLocked('');
        scenarioIntent.reset();
      }
    },
  });
  const calculate = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (
        !ready ||
        !candidate ||
        !profile ||
        !partialAck ||
        !conditionalAck ||
        ready.state === 'blocked'
      )
        throw new Error('Izrecno potrdi delni obseg proizvodnje in pogojni inženirski model.');
      setLocked('calculate');
      const intent = await calculateIntent.prepare(
        { scenario: ref(ready), candidate: ref(candidate), partialAck, conditionalAck },
        async () => ({
          scenario_revision_id: ready.id,
          methodology_profile_revision_id: profile.id,
          allow_partial: partialAck,
          allow_conditional: conditionalAck,
          report_set_ids: [candidate.model.formula_key.report_set_id],
        }),
      );
      const value = (
        await api.call('enqueueCalculation', {
          path: { id: ready.scenario_id },
          body: intent.value,
          ifMatch: ready.content_hash,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      return { value, active };
    },
    onSuccess: ({ value, active }) => {
      if (active.current()) {
        jobCurrent.current = active.current;
        setJobId(value.job_id);
        setLocked('');
        calculateIntent.reset();
      }
    },
  });
  const result = useQuery({
    queryKey: ['average-v2-result', project.project_id, snapshotId, resultHash],
    enabled: !!snapshotId,
    retry: false,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getCalculationSummary', { path: { id: snapshotId! }, signal }))
        .data;
      if (
        value.id !== snapshotId ||
        value.workspace_id !== project.workspace_id ||
        value.project_id !== project.project_id ||
        (resultHash && value.result_hash !== resultHash)
      )
        throw new Error('Rezultat ne pripada točno dejanskemu opravilu in projektu.');
      return value;
    },
  });
  function resetIntent() {
    lifetime.current?.abort();
    lifetime.current = new AbortController();
    setLocked('');
    planIntent.reset();
    modelIntent.reset();
    adoptIntent.reset();
    bindIntent.reset();
    scenarioIntent.reset();
    calculateIntent.reset();
    preparePlan.reset();
    prepareModel.reset();
    adopt.reset();
    bind.reset();
    create.reset();
    calculate.reset();
  }
  const pending =
    open.isPending ||
    preparePlan.isPending ||
    prepareModel.isPending ||
    adopt.isPending ||
    bind.isPending ||
    create.isPending ||
    calculate.isPending;
  const currentError =
    actionError ??
    open.error ??
    preparePlan.error ??
    prepareModel.error ??
    adopt.error ??
    bind.error ??
    create.error ??
    calculate.error ??
    planQuery.error ??
    candidateQuery.error ??
    materials.error;
  return (
    <>
      <PageTitle
        embedded={embedded}
        eyebrow="Projektna inženirska konvencija v2"
        title={t('Povprečne zamenjave po serijah')}
        icon={RotateCw}
        description={t(
          'Skupni pripeti viri, ločen izpeljani faktor in izrecne vezave materialnih postavk.',
        )}
      />
      <Notice>{averageReplacementDisclosure}</Notice>
      <Notice>
        {t(
          'Prikaz uporablja strani največ 200 postavk in serije največ 200 vezav. Shranjena serija ni dokaz dokončanega projekta ali novega numeričnega pregleda. Zmogljivost običajnega izračuna z 10.000 postavkami ni samodejno dokaz zmogljivosti te ločene poti.',
        )}
      </Notice>
      {(!profile || !averageReplacementOptInV2(profile)) && (
        <Notice tone="warning">
          {t('Projekt nima izrecnega profila v2. ')}
          <Link to="../scope">{t('Odpri profil projekta.')}</Link>
        </Notice>
      )}
      {mismatch && (
        <Notice tone="warning">
          {t('Povezava združuje kandidata in drug izvorni načrt. Nadaljevanje je zavrnjeno.')}
        </Notice>
      )}
      <Panel>
        <h2>{t('1. Pripni dejanske pregledane izvorne podatke')}</h2>
        <p>
          {t(
            'Potrebna je že pregledana izvorna povezava proizvoda. Priprava ne potrebuje numeričnega posnetka. Manjkajočo povezavo uredi z dejanskim blokiranim scenarijem v',
          )}{' '}
          <Link to="../results">{t('Rezultatih')}</Link>
          {t(' in običajnim')} <Link to="../matching">{t('pregledom povezave')}</Link>.
        </p>
        <Field label={t('Razlog priprave in odločitve')} name="average-v2-reason">
          <input
            id="average-v2-reason"
            value={reason}
            disabled={pending || !!locked}
            onChange={(e) => setReason(e.target.value)}
          />
        </Field>
        <Field label={t('Izrecna izvorna priprava')} name="average-v2-source-ack">
          <label>
            <input
              id="average-v2-source-ack"
              type="checkbox"
              checked={sourceAck}
              disabled={pending || !!locked}
              onChange={(e) => setSourceAck(e.target.checked)}
            />
            {t(
              'Pripni dejanski projekt, življenjski vir in pregledano izvorno povezavo; brez numerične odobritve.',
            )}
          </label>
        </Field>
        <div className="button-row">
          <Button
            variant="outline"
            disabled={pending || !!locked || !profile}
            onClick={() => open.mutate()}
          >
            {t('Preberi trenutni projekt in življenjski vir')}
          </Button>
          <Button
            disabled={
              pending || (locked !== '' && locked !== 'plan') || !sourceAck || !reason.trim()
            }
            onClick={() => preparePlan.mutate()}
          >
            {locked === 'plan' ? t('Ponovi isto pripravo načrta') : t('Pripravi izvorni načrt')}
          </Button>
        </div>
        {planQuery.isPending && planId && <Busy>{t('Preverjam pripeti izvorni načrt …')}</Busy>}
        {plan && (
          <p role="status">
            {t('Pripetih ')}
            {plan.material_count}
            {t(' postavk · ')}
            {plan.service_life_count}
            {t(' izvornih življenjskih dob · brez numeričnega posnetka. ')}
            <Hash value={plan.source_plan_revision.content_hash} />
          </p>
        )}
      </Panel>
      {plan && (
        <Panel>
          <h2>{t('2. Izberi izvor za model in postavke za preverjanje')}</h2>
          <p>
            {t(
              'Količine ostanejo izvorne. Skupina se ne sklepa iz podobnih imen ali izbranih vrstic; vsak material, RSL in faktor preveri strežnik.',
            )}
          </p>
          {materials.isPending && <Busy>{t('Nalagam največ 200 postavk …')}</Busy>}
          {materials.data && (
            <>
              <p>
                {t('Prikaz ')}
                {materials.data.offset + (materials.data.items.length ? 1 : 0)}–
                {materials.data.offset + materials.data.items.length}
                {t(' od')} {materials.data.total_count}.
              </p>
              <div className="button-row">
                <Button
                  variant="outline"
                  disabled={!!batchRows.length || !!locked}
                  onClick={() =>
                    setSelectedIds(
                      materials
                        .data!.items.filter((r) => !savedIds.has(r.material_use_revision.id))
                        .map((r) => r.material_use_revision.id),
                    )
                  }
                >
                  {t('Izberi prikazane brez že opažene vezave za preverjanje')}
                </Button>
                <Button
                  variant="quiet"
                  disabled={!!batchRows.length || !!locked}
                  onClick={() => setSelectedIds([])}
                >
                  {t('Počisti izbor')}
                </Button>
              </div>
              <div className="table-scroll">
                <table>
                  <thead>
                    <tr>
                      <th>{t('Vezava')}</th>
                      <th>{t('Izvor modela')}</th>
                      <th>{t('Material')}</th>
                      <th>{t('Proizvod')}</th>
                      <th>{t('Izvorna količina')}</th>
                      <th>{t('RSL')}</th>
                    </tr>
                  </thead>
                  <tbody>
                    {materials.data.items.map((row) => (
                      <tr key={row.material_use_revision.id}>
                        <td>
                          {savedIds.has(row.material_use_revision.id) ? (
                            <span>{t('Shranjena vezava (opazovano)')}</span>
                          ) : (
                            <input
                              type="checkbox"
                              aria-label={t('Vključi {0} v serijo', { 0: row.label })}
                              checked={selectedIds.includes(row.material_use_revision.id)}
                              disabled={!!batchRows.length || !!locked}
                              onChange={(e) =>
                                setSelectedIds((old) =>
                                  e.target.checked
                                    ? [...old, row.material_use_revision.id]
                                    : old.filter((id) => id !== row.material_use_revision.id),
                                )
                              }
                            />
                          )}
                        </td>
                        <td>
                          <input
                            type="radio"
                            name="average-v2-representative"
                            aria-label={t('Izvor modela {0}', { 0: row.label })}
                            checked={representativeId === row.material_use_revision.id}
                            disabled={!!locked || !!candidate}
                            onChange={() => {
                              setRepresentativeId(row.material_use_revision.id);
                              setFactorId('');
                            }}
                          />
                        </td>
                        <td>{t(row.label)}</td>
                        <td>{row.product_name ?? t('Proizvod ni razrešen')}</td>
                        <td>
                          {row.quantity?.value_state === 'known'
                            ? `${row.quantity.value} ${unit(row.quantity.unit)}`
                            : t('Količina ni znana')}
                        </td>
                        <td>
                          {row.service_life
                            ? `${row.service_life.value} ${unit(row.service_life.unit)}${row.rsl_unconditional ? '' : ' · pogojna'}`
                            : t('Ni izvornega podatka')}
                        </td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
              <div className="button-row">
                <Button
                  variant="outline"
                  disabled={pages.length <= 1 || !!batchRows.length || !!locked}
                  onClick={() => {
                    setPages((old) => old.slice(0, -1));
                    setSelectedIds([]);
                  }}
                >
                  {t('Prejšnja stran')}
                </Button>
                <Button
                  variant="outline"
                  disabled={!materials.data.next_cursor || !!batchRows.length || !!locked}
                  onClick={() => {
                    setPages((old) => [
                      ...old,
                      {
                        cursor: materials.data!.next_cursor!,
                        offset: materials.data!.offset + materials.data!.items.length,
                      },
                    ]);
                    setSelectedIds([]);
                  }}
                >
                  {t('Naslednjih največ 200')}
                </Button>
              </div>
            </>
          )}
          {!candidate && (
            <>
              <Field label={t('Izvorni proizvodni faktor A1–A3')} name="average-v2-factor">
                <select
                  id="average-v2-factor"
                  value={factorId}
                  disabled={!!locked}
                  onChange={(e) => setFactorId(e.target.value)}
                >
                  <option value="">{t('Izberi točen faktor')}</option>
                  {representative?.original_factors.map((f) => (
                    <option key={f.revision.id} value={f.revision.id}>
                      {t(f.label)} · {f.value} {unit(f.numerator_unit)} /{' '}
                      {f.reference_basis.quantity} {unit(f.reference_basis.unit)}
                    </option>
                  ))}
                </select>
              </Field>
              <Field label={t('Poročilni nabor')} name="average-v2-report">
                <select
                  id="average-v2-report"
                  value={reportId}
                  disabled={!!locked}
                  onChange={(e) => setReportId(e.target.value)}
                >
                  <option value="">{t('Izberi nabor profila')}</option>
                  {profile?.report_sets.map((r) => (
                    <option key={r.report_set_id} value={r.report_set_id}>
                      {t(r.label)}
                    </option>
                  ))}
                </select>
              </Field>
              <Field label={t('Izrecni omejeni model obdobja')} name="average-v2-period-ack">
                <label>
                  <input
                    id="average-v2-period-ack"
                    type="checkbox"
                    checked={periodAck}
                    disabled={!!locked}
                    onChange={(e) => setPeriodAck(e.target.checked)}
                  />
                  {t(
                    'Izbiram povprečno proizvodnjo za celotno obdobje 0–T. Namestitev pri 0 je samo izvorna sled, ne datum zamenjave.',
                  )}
                </label>
              </Field>
              <Button
                disabled={
                  pending ||
                  (locked !== '' && locked !== 'model') ||
                  !representative ||
                  !factorId ||
                  !reportId ||
                  !periodAck ||
                  !reason.trim()
                }
                onClick={() => prepareModel.mutate()}
              >
                {locked === 'model'
                  ? t('Ponovi isti model')
                  : t('Pripravi ločeni inženirski model')}
              </Button>
            </>
          )}
        </Panel>
      )}
      {candidate && plan && (
        <>
          <Panel>
            <h2>{t('Shranjene vezave po ponovnem odprtju')}</h2>
            <Notice>
              {t(
                'To je strežniško opazovanje že shranjenih vezav, ne ponovna odobritev virov ali dokaz dokončanosti projekta. Neopažena postavka še ni dokaz, da nima vezave.',
              )}
            </Notice>
            <p>
              {t('Prebranih ')}
              {progressRepeated ? 0 : observed.length}
              {t(' shranjenih vezav za ta kandidat in točno življenjsko revizijo.')}
            </p>
            {progress.data?.pages.at(-1) && (
              <p>
                {t('Čas zadnjega opazovanja: ')}
                {progress.data.pages.at(-1)!.observed_at}
              </p>
            )}
            <div className="button-row">
              <Button
                variant="outline"
                disabled={progress.isFetching}
                onClick={() => {
                  void progress.refetch();
                }}
              >
                {t('Osveži dejansko shranjene vezave')}
              </Button>
              <Button
                variant="outline"
                disabled={!progress.hasNextPage || progress.isFetchingNextPage || progressRepeated}
                onClick={() => {
                  void progress.fetchNextPage();
                }}
              >
                {t('Naslednjih največ 200 shranjenih vezav')}
              </Button>
            </div>
            <ErrorNotice
              error={
                progressRepeated
                  ? new Error('Napredek je med branjem ponovil vezavo. Izrecno osveži opazovanje.')
                  : progress.error
              }
            />
            {!impact && observed.length > 0 && (
              <>
                <Field
                  label={t('Izvorni scenarij po ponovnem odprtju')}
                  name="average-v2-restored-basis"
                >
                  <select
                    id="average-v2-restored-basis"
                    value={basisId}
                    disabled={!!locked}
                    onChange={(e) => setBasisId(e.target.value)}
                  >
                    <option value="">{t('Izberi dejanski trenutni scenarij')}</option>
                    {scenarios.data?.items
                      .filter((s) => s.current_head)
                      .map((s) => (
                        <option key={s.id} value={s.id}>
                          {t('Revizija ')}
                          {s.version} ·{' '}
                          {s.state === 'blocked'
                            ? t('blokirana')
                            : s.state === 'conditional'
                              ? t('pogojna')
                              : t('trenutna')}
                        </option>
                      ))}
                  </select>
                </Field>
                {scenarios.data?.next_cursor && (
                  <Button
                    variant="outline"
                    disabled={scenarios.isLoadingMore}
                    onClick={scenarios.loadNext}
                  >
                    {t('Naslednja stran scenarijev')}
                  </Button>
                )}
                <ErrorNotice error={scenarios.error} />
              </>
            )}
          </Panel>
          <Panel>
            <h2>{t('3. Objavi ločeno izpeljavo in jo običajno preglej')}</h2>
            <p>
              {t('Izvorni faktor ')}
              {candidate.model.calculation.source_factor_value}
              {t(' → izpeljani')} {candidate.model.calculation.derived_factor_value}
              {t('; T')} {candidate.model.formula_key.reference_period.value}
              {t(' / RSL')} {candidate.model.formula_key.service_life.value} − 1 ={' '}
              {candidate.model.calculation.replacement_count}
              {t('. Brez zaokroževanja števila zamenjav in brez fizičnega razporeda.')}
            </p>
            <p>
              {candidate.product_revision.name}
              {t(' · inženirska izpeljava · obdobje 0–')}
              {candidate.model.formula_key.reference_period.value}
              {t(' let · delni obseg proizvodnje')}
            </p>
            <Field label={t('Objava kandidata za ločeni pregled')} name="average-v2-adopt-ack">
              <label>
                <input
                  id="average-v2-adopt-ack"
                  type="checkbox"
                  checked={adoptAck}
                  disabled={!!locked}
                  onChange={(e) => setAdoptAck(e.target.checked)}
                />
                {t(
                  'Objavi novi proizvod, interno deklaracijo, dokazilo in predlagani faktor. To še ne ustvari človeškega pregleda.',
                )}
              </label>
            </Field>
            <div className="button-row">
              <Button
                disabled={
                  pending ||
                  (locked !== '' && locked !== 'adopt') ||
                  !adoptAck ||
                  impacts.length > 0 ||
                  !reason.trim()
                }
                onClick={() => adopt.mutate()}
              >
                {t('Objavi izpeljavo v običajnem katalogu')}
              </Button>
              <Button
                variant="outline"
                disabled={pending || !!locked}
                onClick={() => open.mutate()}
              >
                {t('Znova preberi objavo in vire pregledov')}
              </Button>
            </div>
            {impacts.length > 0 && (
              <>
                <Field
                  label={t('Točno objavljena revizija izpeljanega faktorja')}
                  name="average-v2-impact"
                >
                  <select
                    id="average-v2-impact"
                    value={impactId}
                    disabled={!!locked || !!batchRows.length}
                    onChange={(e) => setImpactId(e.target.value)}
                  >
                    <option value="">{t('Izberi objavljeno revizijo')}</option>
                    {impacts.map((i) => (
                      <option key={i.id} value={i.id}>
                        {i.value} · {i.created_at}
                      </option>
                    ))}
                  </select>
                </Field>
                <h3>{t('Pregled dokazila izpeljave')}</h3>
                <p>{candidate.source_evidence.supported_claim}</p>
                <SubjectReview
                  key={candidate.source_evidence.id}
                  subject={candidate.source_evidence}
                  type="evidence_anchor"
                  scope="evidence_anchor"
                  fields={[
                    '/source_document_id',
                    '/source_content_hash',
                    '/locator',
                    '/supported_claim',
                  ]}
                  dependencies={{
                    definition: 'Evidence',
                    records: reviewSources,
                    artifacts: [
                      {
                        artifact_id: candidate.source_document.artifact_id,
                        content_hash: candidate.source_document.sha256,
                        media_type: candidate.source_document.media_type,
                        redistribution: candidate.source_document.redistribution,
                      },
                    ],
                  }}
                />
                {impact && (
                  <>
                    <h3>{t('Pregled izpeljanega faktorja')}</h3>
                    <SubjectReview
                      key={impact.id}
                      subject={impact}
                      type="impact_observation"
                      scope="impact_value"
                      fields={['/value', '/reference_basis', '/covered_module_ids', '/method']}
                      dependencies={{
                        definition: 'ImpactObservation',
                        records: reviewSources,
                        artifacts: [],
                      }}
                    />
                  </>
                )}
              </>
            )}
            <JsonDetails
              title={t('Točne izvorne priponke in nespremenljivi kandidat')}
              value={candidate}
            />
          </Panel>
          {impact && (
            <Panel>
              <h2>{t('4. Preglej povezave in potrdi serijo največ 200')}</h2>
              <p>
                {t('Izbranih ')}
                {selected.length}
                {t(
                  ' postavk na trenutni strani. Vsaka potrebuje novo običajno povezavo z objavljenim proizvodom. Ista življenjska revizija velja skozi vse serije; njenega vira se ne menja samodejno.',
                )}
              </p>
              <Field
                label={t('Dejanski osnovni scenarij za izvorne priponke')}
                name="average-v2-basis"
              >
                <select
                  id="average-v2-basis"
                  value={basisId}
                  disabled={!!batchRows.length || !!locked}
                  onChange={(e) => setBasisId(e.target.value)}
                >
                  <option value="">{t('Izberi dejanski trenutni scenarij')}</option>
                  {scenarios.data?.items
                    .filter((s) => s.current_head)
                    .map((s) => (
                      <option key={s.id} value={s.id}>
                        {t('Revizija ')}
                        {s.version} ·{' '}
                        {s.state === 'blocked'
                          ? t('blokirana')
                          : s.state === 'conditional'
                            ? t('pogojna')
                            : t('trenutna')}
                      </option>
                    ))}
                </select>
              </Field>
              {scenarios.data?.next_cursor && (
                <Button
                  variant="outline"
                  disabled={scenarios.isLoadingMore}
                  onClick={scenarios.loadNext}
                >
                  {t('Naslednja stran scenarijev')}
                </Button>
              )}
              <ErrorNotice error={scenarios.error} />
              {!batchRows.length && (
                <Button
                  disabled={!basis || !selected.length || !reason.trim() || !!locked}
                  onClick={() => {
                    setBatchRows(selected);
                    setMappings([]);
                    setReceipt(null);
                    setBindAck(false);
                    setReady(null);
                  }}
                >
                  {t('Odpri običajni pregled izbrane serije')}
                </Button>
              )}
              {batchRows.length > 0 && basis && (
                <AverageReplacementsV2Mapping
                  key={`${candidate.content_hash}:${batchRows.map((r) => r.material_use_revision.content_hash).join(':')}`}
                  plan={plan}
                  candidate={candidate}
                  rows={batchRows}
                  basis={basis}
                  reason={reason}
                  onAccepted={(values, source) => {
                    setMappings(values);
                    setMappingBasis(source);
                  }}
                />
              )}
              <Field
                label={t('Izrecna vezava celotne pregledane serije')}
                name="average-v2-bind-ack"
              >
                <label>
                  <input
                    id="average-v2-bind-ack"
                    type="checkbox"
                    checked={bindAck}
                    disabled={!!locked}
                    onChange={(e) => setBindAck(e.target.checked)}
                  />
                  {t('Potrdi samo teh ')}
                  {batchRows.length}
                  {t(
                    ' točnih postavk, količin, novih povezav in pregledanega faktorja. Delni odgovor ni uspeh.',
                  )}
                </label>
              </Field>
              <Button
                disabled={
                  pending ||
                  (locked !== '' && locked !== 'bind') ||
                  !bindAck ||
                  !batchRows.length ||
                  mappings.length !== batchRows.length ||
                  !!receipt
                }
                onClick={() => bind.mutate()}
              >
                {locked === 'bind' ? t('Ponovi isto serijo vezav') : t('Potrdi točno serijo vezav')}
              </Button>
              {receipt && (
                <>
                  <Notice>
                    {t('Strežnik je shranil ')}
                    {receipt.selected_count}
                    {t(
                      ' vezav te serije. To ni numerična odobritev ali dokaz dokončanosti projekta.',
                    )}
                  </Notice>
                  <JsonDetails title={t('Točno potrdilo shranjene serije')} value={receipt} />
                  <Button
                    variant="outline"
                    onClick={() => {
                      setBatchRows([]);
                      setMappings([]);
                      setReceipt(null);
                      setBindAck(false);
                    }}
                  >
                    {t('Izrecno izberi naslednjo serijo')}
                  </Button>
                </>
              )}
            </Panel>
          )}
          {(receipt || (observed.length > 0 && !progressRepeated)) && (
            <Panel>
              <h2>{t('5. Ustvari nov scenarij in dejanski izračun')}</h2>
              <Notice tone="warning">
                {t(
                  'Ta model zajema samo začetno proizvodnjo in povprečno proizvodnjo zamenjav. Prevoz, vgradnja, odstranjevanje in končna kohorta niso v tem modelu. Opravljene serije ne dokazujejo popolnega obsega.',
                )}
              </Notice>
              <Button
                disabled={
                  pending ||
                  (locked !== '' && locked !== 'scenario') ||
                  !!ready ||
                  (!mappingBasis && !basis) ||
                  !reason.trim()
                }
                onClick={() => create.mutate()}
              >
                {t('Ustvari nov dejanski scenarij')}
              </Button>
              {ready && (
                <p>
                  {t('Scenarij: ')}
                  <State value={ready.state} /> · <Hash value={ready.content_hash} />
                </p>
              )}
              <Field label={t('Dovoljenje za delni obseg proizvodnje')} name="average-v2-partial">
                <label>
                  <input
                    id="average-v2-partial"
                    type="checkbox"
                    checked={partialAck}
                    disabled={!!locked}
                    onChange={(e) => setPartialAck(e.target.checked)}
                  />
                  {t(
                    'Izrecno dovolim delni obseg in bom preveril manjkajoče procese ter izključitve.',
                  )}
                </label>
              </Field>
              <Field
                label={t('Dovoljenje za pogojni inženirski model')}
                name="average-v2-conditional"
              >
                <label>
                  <input
                    id="average-v2-conditional"
                    type="checkbox"
                    checked={conditionalAck}
                    disabled={!!locked}
                    onChange={(e) => setConditionalAck(e.target.checked)}
                  />
                  {t('Izrecno sprejemam nenormativno modelno konvencijo.')}
                </label>
              </Field>
              <Button
                disabled={
                  !ready ||
                  ready.state === 'blocked' ||
                  !partialAck ||
                  !conditionalAck ||
                  pending ||
                  (locked !== '' && locked !== 'calculate')
                }
                onClick={() => calculate.mutate()}
              >
                {t('Zaženi dejanski izračun')}
              </Button>
              {jobId && (
                <JobPanel
                  jobId={jobId}
                  onResult={(job) => {
                    if (jobCurrent.current?.() && job.operation === 'calculation' && job.result) {
                      setResultHash(job.result.content_hash);
                      update({ snapshot: job.result.resource_id });
                    }
                  }}
                />
              )}
            </Panel>
          )}
        </>
      )}
      {result.data && (
        <Panel>
          <h2>{t('Objavljeni rezultat')}</h2>
          <p>
            {result.data.report_totals.map((r) => `${r.known_total_kgco2e} kg CO₂e`).join(' · ')}
          </p>
          <Notice>
            {t(
              'Preveri dejansko pokritost in pripis celotnemu obdobju na rezultatu. Namestitev pri letu 0 ni datum povprečne zamenjave.',
            )}
          </Notice>
          <Link to={`../results?snapshot=${result.data.id}`}>
            {t('Odpri rezultat, pokritost in pripis obdobju')}
          </Link>
        </Panel>
      )}
      <ErrorNotice error={currentError ?? result.error} />
      {locked && (
        <Notice tone="warning">
          {t('Namen, telo, priponke in ključ ponovitve ostanejo zamrznjeni tudi ob napaki 412.')}{' '}
          <Button variant="quiet" disabled={pending} onClick={resetIntent}>
            {t('Izrecno znova odpri namen s trenutnimi viri')}
          </Button>
        </Notice>
      )}
      <Button
        variant="quiet"
        disabled={pending}
        onClick={() => {
          resetIntent();
          setActionError(null);
          open.reset();
          update({ plan: '', candidate: '', batch: '', snapshot: '' });
          setContext(null);
          setImpactId('');
          setBatchRows([]);
          setMappings([]);
          setReceipt(null);
          setReady(null);
          setJobId('');
          setSourceAck(false);
          setPeriodAck(false);
          setAdoptAck(false);
          setBindAck(false);
          setPartialAck(false);
          setConditionalAck(false);
        }}
      >
        {t('Začni nov ločen izvorni načrt')}
      </Button>
    </>
  );
}
