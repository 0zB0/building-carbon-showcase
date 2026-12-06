import { t, useLocale } from '../i18n';
import { RotateCw } from 'lucide-react';
import { useEffect, useRef, useState } from 'react';
import { Link, useSearchParams } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { AverageRt, Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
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
  averageAdoptedImpacts,
  averageAdoptionWrite,
  averageBindingRequest,
  averageMaterialLabel,
  averageOriginalFactors,
  averagePrepareRequest,
  averageReplacementDisclosure,
  averageReplacementOptIn,
  averageReviewSources,
  averageScenarioWrite,
  readAverageSources,
  verifyAverageAdoption,
  verifyAverageBinding,
  verifyAverageProposal,
} from '../domain/averageReplacements';
import type { AverageSources } from '../domain/averageReplacements';
import { canonicalBase, hashRecord, sha256 } from '../domain/canonical';
import { ref } from '../domain/inventory';
import { samePin } from '../domain/epdSourceSets';
import { AverageReplacementMapping } from './AverageReplacementMapping';
import { SubjectReview } from './Sources';
import { JobPanel } from './Results';

export function AverageReplacements({ embedded = false }: { embedded?: boolean }) {
  useLocale();
  const { project } = useProject();
  return <AverageReplacementFlow key={project.project_id} embedded={embedded} />;
}

function AverageReplacementFlow({ embedded }: { embedded: boolean }) {
  useLocale();
  const { api, session } = useApp(),
    { project, profile, refresh } = useProject(),
    cache = useQueryClient(),
    [search, setSearch] = useSearchParams();
  const [opened, setOpened] = useState<AverageSources | null>(null),
    [materialId, setMaterialId] = useState(''),
    [factorId, setFactorId] = useState(''),
    [reportSetId, setReportSetId] = useState(''),
    [reason, setReason] = useState(''),
    [sourceAck, setSourceAck] = useState(false),
    [periodAck, setPeriodAck] = useState(false),
    [adoptionAck, setAdoptionAck] = useState(false),
    [bindingAck, setBindingAck] = useState(false),
    [partialAck, setPartialAck] = useState(false),
    [conditionalAck, setConditionalAck] = useState(false),
    [originalMapping, showOriginalMapping] = useState(false),
    [originalProductId, setOriginalProductId] = useState(''),
    [prepareLocked, setPrepareLocked] = useState(false),
    [adoptLocked, setAdoptLocked] = useState(false),
    [bindingLocked, setBindingLocked] = useState(false),
    [impactId, setImpactId] = useState(''),
    [mapping, setMapping] = useState<Base.MappingDecision | null>(null),
    [scenario, setScenario] = useState<Base.ScenarioRevision | null>(null),
    [jobId, setJobId] = useState(''),
    [resultHash, setResultHash] = useState(''),
    [actionError, setActionError] = useState<unknown>(null);
  const prepared = usePreparedIntent<AverageRt.PrepareRequest>(),
    adopted = usePreparedIntent<{
      impact: Base.ImpactObservation;
      body: Base.ResourceWriteRequest;
    }>(),
    bound = usePreparedIntent<{
      body: AverageRt.BindRequest;
      etag: string;
      project: Base.Project;
    }>(),
    scenarioIntent = usePreparedIntent<{ body: Base.ScenarioCreateRequest; etag: string }>(),
    calculationIntent = usePreparedIntent<Base.CalculationRequest>();
  const lifetime = useRef<AbortController | null>(null);
  useEffect(() => {
    const controller = new AbortController();
    lifetime.current = controller;
    return () => {
      controller.abort();
      lifetime.current?.abort();
      lifetime.current = null;
    };
  }, [api, session.subject]);
  function nextLifetime() {
    lifetime.current?.abort();
    lifetime.current = new AbortController();
  }
  function flight() {
    const controller = lifetime.current;
    if (!controller || controller.signal.aborted)
      throw new DOMException('Obrazec je zaprt.', 'AbortError');
    return {
      signal: controller.signal,
      current: () => lifetime.current === controller && !controller.signal.aborted,
    };
  }
  function updateSearch(values: Record<string, string>) {
    setSearch((old) => {
      const next = new URLSearchParams(old);
      for (const [key, value] of Object.entries(values)) {
        if (value) next.set(key, value);
        else next.delete(key);
      }
      return next;
    });
  }
  const proposalId = search.get('proposal'),
    bindingId = search.get('binding'),
    snapshotId = search.get('snapshot'),
    mappingId = search.get('mapping_preview');
  const proposalQuery = useQuery({
    queryKey: ['average-proposal', project.project_id, proposalId],
    enabled: !!proposalId,
    queryFn: async ({ signal }) =>
      verifyAverageProposal(
        (
          await api.call('getAverageReplacementProposal', {
            path: { proposal_id: proposalId! },
            signal,
          })
        ).data,
        project,
      ),
    retry: false,
  });
  const bindingQuery = useQuery({
    queryKey: ['average-binding', project.project_id, bindingId],
    enabled: !!bindingId,
    queryFn: async ({ signal }) =>
      verifyAverageBinding(
        (
          await api.call('getAverageReplacementBinding', {
            path: { binding_id: bindingId! },
            signal,
          })
        ).data,
        project,
      ),
    retry: false,
  });
  const proposal = proposalQuery.data ?? bindingQuery.data?.proposal;
  const restoredMapping = useQuery({
    queryKey: ['average-mapping', project.project_id, mappingId, proposal?.content_hash],
    enabled: !!mappingId && !!proposal,
    queryFn: async ({ signal }) => {
      const preview = (
          await api.call('getStoredMappingPreview', { path: { id: mappingId! }, signal })
        ).data,
        omit = Object.fromEntries(
          Object.entries(preview).filter(
            ([k]) => !['id', 'created_at', 'created_by', 'preview_hash', 'expires_at'].includes(k),
          ),
        ),
        decisions = preview.decisions.filter(
          (d) =>
            d.decision === 'accepted' &&
            d.material_use_id === proposal!.model.source_context.material_use.id &&
            samePin(d.product_revision, ref(proposal!.product_revision)),
        );
      if (
        preview.project_id !== project.project_id ||
        preview.workspace_id !== project.workspace_id ||
        decisions.length !== 1 ||
        (await sha256(canonicalBase(omit))) !== preview.preview_hash
      )
        throw new Error('Odprta povezava ne pripada izbranemu izpeljanemu proizvodu in postavki.');
      return decisions[0];
    },
    retry: false,
  });
  const selectedMapping =
    mapping ?? restoredMapping.data ?? bindingQuery.data?.accepted_records.mapping_decision;
  function startNewModel() {
    nextLifetime();
    updateSearch({ proposal: '', binding: '', mapping_preview: '', snapshot: '' });
    setOpened(null);
    setMapping(null);
    setScenario(null);
    setJobId('');
    setResultHash('');
    setImpactId('');
    setPrepareLocked(false);
    setAdoptLocked(false);
    setBindingLocked(false);
    setSourceAck(false);
    setPeriodAck(false);
    setAdoptionAck(false);
    setBindingAck(false);
    setPartialAck(false);
    setConditionalAck(false);
    setMaterialId('');
    setFactorId('');
    setReportSetId('');
    setOriginalProductId('');
    prepared.reset();
    adopted.reset();
    bound.reset();
    scenarioIntent.reset();
    calculationIntent.reset();
    prepare.reset();
    adopt.reset();
    bind.reset();
    create.reset();
    calculate.reset();
    open.reset();
    setActionError(null);
  }
  const open = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!profile) throw new Error('Najprej naloži pripeti projektni profil.');
      const context = await readAverageSources(api, project.project_id, profile, active.signal);
      return { context, active };
    },
    onSuccess: ({ context, active }) => {
      if (!active.current()) return;
      setOpened(context);
      prepared.reset();
      adopted.reset();
      bound.reset();
      scenarioIntent.reset();
      calculationIntent.reset();
      setPrepareLocked(false);
      setAdoptLocked(false);
      setBindingLocked(false);
      setSourceAck(false);
      setPeriodAck(false);
      setAdoptionAck(false);
      setBindingAck(false);
      setPartialAck(false);
      setConditionalAck(false);
      prepare.reset();
      adopt.reset();
      bind.reset();
      setActionError(null);
    },
  });
  const prepare = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!opened || !sourceAck || !periodAck)
        throw new Error('Preberi in izrecno potrdi točne vire ter omejeni obseg konvencije.');
      setPrepareLocked(true);
      const intent = await prepared.prepare(
        { project: opened.project.content_hash, materialId, factorId, reportSetId, reason },
        async () => averagePrepareRequest(opened, materialId, factorId, reportSetId, reason),
      );
      const candidate = await verifyAverageProposal(
        (
          await api.call('prepareAverageReplacement', {
            path: { project_id: project.project_id },
            body: intent.value,
            ifMatch: opened.etag,
            idempotencyKey: intent.key,
            signal: active.signal,
          })
        ).data,
        opened.project,
        intent.value,
      );
      return { candidate, active };
    },
    onSuccess: ({ candidate, active }) => {
      if (!active.current()) return;
      cache.setQueryData(['average-proposal', project.project_id, candidate.id], candidate);
      updateSearch({ proposal: candidate.id, binding: '', mapping_preview: '', snapshot: '' });
      setMapping(null);
      setImpactId('');
    },
  });
  const adopt = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!opened || !proposal || !adoptionAck)
        throw new Error('Izrecno potrdi prvo objavo izpeljanega podatka za ločen pregled.');
      setAdoptLocked(true);
      const intent = await adopted.prepare(
        {
          proposal: proposal.content_hash,
          catalog: opened.catalog?.content_hash,
          project: opened.project.content_hash,
          reason,
        },
        () => averageAdoptionWrite(opened, proposal, session.subject, reason),
      );
      const resource = (
        await api.call('putProjectResource', {
          path: { id: project.project_id, resource_type: 'manual_catalog' },
          body: intent.value.body,
          ifMatch: opened.etag,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      await verifyAverageAdoption(resource, intent.value.body);
      const context = await readAverageSources(
        api,
        project.project_id,
        opened.profile,
        active.signal,
      );
      return { context, impact: intent.value.impact, active };
    },
    onSuccess: async ({ context, impact, active }) => {
      if (!active.current()) return;
      setOpened(context);
      setImpactId(impact.id);
      adopted.reset();
      setAdoptLocked(false);
      await refresh();
    },
  });
  const bind = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!opened || !proposal || !selectedMapping || !bindingAck)
        throw new Error('Izberi dejansko sprejeto povezavo, objavljeni faktor in potrdi vezavo.');
      setBindingLocked(true);
      const intent = await bound.prepare(
        {
          proposal: proposal.content_hash,
          mapping: selectedMapping.content_hash,
          impactId,
          reason,
        },
        async () => {
          const context = await readAverageSources(
            api,
            project.project_id,
            opened.profile,
            active.signal,
          );
          return {
            body: averageBindingRequest(context, proposal, impactId, selectedMapping, reason),
            etag: context.etag,
            project: context.project,
          };
        },
      );
      const receipt = await verifyAverageBinding(
        (
          await api.call('bindAverageReplacement', {
            path: { project_id: project.project_id },
            body: intent.value.body,
            ifMatch: intent.value.etag,
            idempotencyKey: intent.key,
            signal: active.signal,
          })
        ).data,
        intent.value.project,
        intent.value.body,
      );
      return { receipt, active };
    },
    onSuccess: async ({ receipt, active }) => {
      if (!active.current()) return;
      cache.setQueryData(['average-binding', project.project_id, receipt.id], receipt);
      updateSearch({ binding: receipt.id });
      await refresh();
    },
  });
  const create = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!bindingQuery.data || !opened)
        throw new Error('Najprej potrdi dejansko vezavo pregledanega izpeljanega vira.');
      const intent = await scenarioIntent.prepare(
        { binding: bindingQuery.data.content_hash, reason },
        async () => {
          const context = await readAverageSources(
            api,
            project.project_id,
            opened.profile,
            active.signal,
          );
          return { body: averageScenarioWrite(context, reason), etag: context.etag };
        },
      );
      const result = (
        await api.call('createScenarioRevision', {
          path: { id: project.project_id },
          body: intent.value.body,
          ifMatch: intent.value.etag,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      if (
        result.scenario_revision.project_id !== project.project_id ||
        (await hashRecord(result.scenario_revision)).content_hash !==
          result.scenario_revision.content_hash
      )
        throw new Error('Novi scenarij nima točne projektne vsebine.');
      return { scenario: result.scenario_revision, active };
    },
    onSuccess: ({ scenario: value, active }) => {
      if (active.current()) setScenario(value);
    },
  });
  const calculate = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!scenario || !proposal || scenario.state === 'blocked')
        throw new Error('Najprej ustvari nov neblokiran scenarij.');
      if (!partialAck || !conditionalAck)
        throw new Error('Izrecno potrdi delni proizvodni obseg in pogojni inženirski model.');
      const intent = await calculationIntent.prepare(
        {
          scenario: scenario.content_hash,
          proposal: proposal.content_hash,
          partialAck,
          conditionalAck,
        },
        async () => ({
          scenario_revision_id: scenario.id,
          methodology_profile_revision_id: proposal.model.source_context.methodology_profile.id,
          report_set_ids: [proposal.model.source_context.report_set_id],
          allow_partial: partialAck,
          allow_conditional: conditionalAck,
        }),
      );
      const operation = (
        await api.call('enqueueCalculation', {
          path: { id: scenario.scenario_id },
          body: intent.value,
          ifMatch: scenario.content_hash,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      return { operation, active };
    },
    onSuccess: ({ operation, active }) => {
      if (active.current()) setJobId(operation.job_id);
    },
  });
  const summary = useQuery({
    queryKey: ['average-result', project.project_id, snapshotId, resultHash],
    enabled: !!snapshotId,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getCalculationSummary', { path: { id: snapshotId! }, signal }))
        .data;
      if (
        value.id !== snapshotId ||
        value.project_id !== project.project_id ||
        value.workspace_id !== project.workspace_id ||
        (resultHash && value.result_hash !== resultHash)
      )
        throw new Error('Rezultat ne pripada dejanskemu opravilu in projektu.');
      return value;
    },
    retry: false,
  });
  async function result(job: Base.Job) {
    const active = flight();
    if (!job.result || job.operation !== 'calculation') return;
    if (!active.current()) return;
    setResultHash(job.result.content_hash);
    updateSearch({ snapshot: job.result.resource_id });
  }
  const source = proposal?.model.source_context,
    calculation = proposal?.model.calculation,
    selectedMaterial = opened?.materials.find(
      (m) => m.id === (source?.material_use.id ?? materialId),
    ),
    factor = opened?.pool.impacts.find((i) => i.id === factorId),
    originalProducts =
      opened?.pool.products.filter(
        (p) =>
          !factor ||
          (p.product_variant_id === factor.product_variant_id &&
            p.declaration_revision_ids.includes(factor.declaration_revision_id)),
      ) ?? [],
    originalProduct = originalProducts.find((p) => p.id === originalProductId),
    impacts = opened && proposal ? averageAdoptedImpacts(opened, proposal) : [],
    chosenImpact = impacts.find((i) => i.id === impactId),
    candidateProduct = opened?.pool.products.find((p) => p.id === proposal?.product_revision.id),
    reviewSources = opened ? averageReviewSources(opened) : [],
    busy =
      open.isPending ||
      prepare.isPending ||
      adopt.isPending ||
      bind.isPending ||
      create.isPending ||
      calculate.isPending;
  const bindingMismatch =
    bindingQuery.data && proposal && !samePin(ref(bindingQuery.data.proposal), ref(proposal));
  return (
    <>
      <PageTitle
        embedded={embedded}
        eyebrow="Projektna inženirska konvencija"
        title={t('Povprečne zamenjave')}
        icon={RotateCw}
        description={t(
          'Iz pregledanega izvornega faktorja pripravi ločen povprečni prispevek proizvodnje za celotno obdobje.',
        )}
      />
      <Notice>{averageReplacementDisclosure}</Notice>
      <Notice>
        {t(
          'Inženirska različica v1 podpira največ 128 povprečnih vezav v izbranem projektnem naboru. Večje nabore strežnik izrecno zavrne; podatki se ne krajšajo samodejno. Dokaz običajnega izračuna z 10.000 postavkami ne dokazuje zmogljivosti tega ločenega modela.',
        )}
        <details>
          <summary>{t('Meje pripetih izvorov in potrdila')}</summary>
          <p>
            {t(
              'Do 256 dokazil, 512 pregledov, 256 izvornih datotek in 512 pripetih izvornih glav. Potrdilo podpira do 256 pripisov obdobju in 8.192 točnih zapisnih priponk.',
            )}
          </p>
        </details>
      </Notice>
      {(!profile || !averageReplacementOptIn(profile)) && (
        <Notice tone="warning">
          {t(
            'Projekt nima izrecno izbranega profila povprečnih zamenjav. Obstoječi diskretni profili ostanejo pri svojih pravilih. ',
          )}
          <Link to="../scope">{t('Odpri namen in profil projekta.')}</Link>
        </Notice>
      )}
      <Panel>
        <h2>{t('1. Preberi dejanske izvorne podatke')}</h2>
        <p>
          {t(
            'Priprava uporabi trenutni projekt, izvorno količino, življenjski scenarij in že pregledano povezavo proizvoda. Ne potrebuje numeričnega izračuna. Manjkajoča izvorna povezava zahteva dejanski blokiran scenarij in običajni pregled povezave.',
          )}
        </p>
        <Button
          disabled={busy || !profile || !averageReplacementOptIn(profile)}
          onClick={() => {
            nextLifetime();
            open.mutate();
          }}
        >
          {opened ? t('Izrecno znova odpri trenutne vire') : t('Naloži trenutne vire')}
        </Button>
        <ErrorNotice error={open.error} />
        {open.isPending && <Busy>{t('Preverjam pripete zbirke in vire …')}</Busy>}
        {opened && (
          <>
            <p>
              {t('Projektna osnova ')}
              <Hash value={opened.project.content_hash} />
              {t(' · življenjski scenarij')} <Hash value={opened.lifecycle.content_hash} />
            </p>
            <Field label={t('Materialna postavka')} name="average-material">
              <select
                id="average-material"
                value={source?.material_use.id ?? materialId}
                disabled={prepareLocked || !!proposal || busy}
                onChange={(e) => setMaterialId(e.target.value)}
              >
                <option value="">{t('Izberi postavko iz dejanske zbirke')}</option>
                {opened.materials
                  .filter((m) => m.inclusion === 'included')
                  .map((m) => (
                    <option key={m.id} value={m.id}>
                      {averageMaterialLabel(opened, m)}
                    </option>
                  ))}
              </select>
            </Field>
            <Field label={t('Izvorni faktor začetne proizvodnje A1–A3')} name="average-factor">
              <select
                id="average-factor"
                value={source?.original_impact.id ?? factorId}
                disabled={prepareLocked || !!proposal || busy}
                onChange={(e) => {
                  setFactorId(e.target.value);
                  setOriginalProductId('');
                }}
              >
                <option value="">{t('Izberi izvorni faktor')}</option>
                {averageOriginalFactors(opened).map((i) => (
                  <option key={i.id} value={i.id}>
                    {opened.pool.products.find((p) => p.product_variant_id === i.product_variant_id)
                      ?.name ?? t('Izvorni proizvod')}{' '}
                    · {i.value} {i.numerator_unit.unit_id}/{i.reference_basis.quantity}{' '}
                    {i.reference_basis.unit.unit_id} · {i.content_hash.slice(0, 8)}
                  </option>
                ))}
              </select>
            </Field>
            <Field label={t('Omejeni poročevalski pogled')} name="average-report">
              <select
                id="average-report"
                value={source?.report_set_id ?? reportSetId}
                disabled={prepareLocked || !!proposal || busy}
                onChange={(e) => setReportSetId(e.target.value)}
              >
                <option value="">{t('Izberi dejanski pogled profila')}</option>
                {opened.profile.report_sets.map((s) => (
                  <option key={s.report_set_id} value={s.report_set_id}>
                    {t(s.label)}
                  </option>
                ))}
              </select>
            </Field>
          </>
        )}
        <Field label={t('Razlog priprave in objave izpeljave')} name="average-reason">
          <textarea
            id="average-reason"
            value={reason}
            disabled={prepareLocked || adoptLocked || bindingLocked || busy}
            onChange={(e) => setReason(e.target.value)}
          />
        </Field>
        {opened && !proposal && (
          <>
            <label className="check-label">
              <input
                type="checkbox"
                checked={sourceAck}
                disabled={prepareLocked}
                onChange={(e) => setSourceAck(e.target.checked)}
              />
              {t(
                'Pregledal sem izbrane vire; izvorna količina in faktor se z izpeljavo ne spremenita.',
              )}
            </label>
            <label className="check-label">
              <input
                type="checkbox"
                checked={periodAck}
                disabled={prepareLocked}
                onChange={(e) => setPeriodAck(e.target.checked)}
              />
              {t(
                'Izrecno izbiram nenormativen prispevek proizvodnje za obdobje 0–T brez datumov fizičnih zamenjav in celovitega B4.',
              )}
            </label>
            <ErrorNotice error={prepare.error} />
            <Button
              disabled={
                !materialId ||
                !factorId ||
                !reportSetId ||
                !reason.trim() ||
                !sourceAck ||
                !periodAck ||
                busy
              }
              onClick={() => prepare.mutate()}
            >
              {t('Pripravi povprečni izpeljani kandidat')}
            </Button>
            <Button variant="quiet" onClick={() => showOriginalMapping((v) => !v)}>
              {t('Uredi manjkajočo izvorno povezavo')}
            </Button>
            {originalMapping && (
              <>
                <Field
                  label={t('Izvorni proizvod za pregledano povezavo')}
                  name="average-original-product"
                >
                  <select
                    id="average-original-product"
                    value={originalProductId}
                    onChange={(e) => setOriginalProductId(e.target.value)}
                  >
                    <option value="">{t('Izberi dejanski izvorni proizvod')}</option>
                    {originalProducts.map((p) => (
                      <option key={p.id} value={p.id}>
                        {p.name} · {p.version} · {p.content_hash.slice(0, 8)}
                      </option>
                    ))}
                  </select>
                </Field>
                {selectedMaterial && originalProduct && (
                  <AverageReplacementMapping
                    key={`original-${opened.project.content_hash}-${selectedMaterial.id}-${originalProduct.id}`}
                    context={opened}
                    material={selectedMaterial}
                    target={originalProduct}
                    phase="original"
                    onAccepted={() => {
                      setActionError(null);
                      void refresh();
                    }}
                  />
                )}
              </>
            )}
          </>
        )}
      </Panel>
      <ErrorNotice
        error={proposalQuery.error ?? bindingQuery.error ?? restoredMapping.error ?? actionError}
      />
      {bindingMismatch && (
        <Notice tone="warning">
          {t('Odprta vezava pripada drugemu predlogu. Nova dejanja so onemogočena.')}
        </Notice>
      )}
      {proposal && calculation && source && (
        <>
          <Panel>
            <h2>{t('2. Preglej izvorno in izpeljano vrednost')}</h2>
            <div className="form-grid">
              <div className="fixed-value">
                <span>{t('Izvorni A1–A3 faktor')}</span>
                <strong>
                  {calculation.source_factor_value} {source.original_impact.numerator_unit.unit_id}/
                  {source.original_impact.reference_basis.quantity}{' '}
                  {source.original_impact.reference_basis.unit.unit_id}
                </strong>
              </div>
              <div className="fixed-value">
                <span>{t('Izpeljani B4 faktor proizvodnje za obdobje')}</span>
                <strong>
                  {calculation.derived_factor_value}{' '}
                  {proposal.derived_impact.numerator_unit.unit_id}/
                  {proposal.derived_impact.reference_basis.quantity}{' '}
                  {proposal.derived_impact.reference_basis.unit.unit_id}
                </strong>
              </div>
            </div>
            <p>
              {t('Obdobje T = ')}
              {calculation.reference_period_years}
              {t(' let · izvorna RSL =')} {calculation.service_life_years}
              {t(' let · povprečno število zamenjav =')} {calculation.replacement_count}.
            </p>
            <p>
              {t(
                'max(0, T/RSL − 1); decimalna natančnost 28, HALF_EVEN, brez zaokroževanja števila zamenjav na celo število.',
              )}
            </p>
            <p>
              {t('Izvorna količina ostane ')}
              {source.quantity_observation.value} {source.quantity_observation.unit?.unit_id}
              {t(
                '. Namestitev v letu 0 je izvorna priponka; prispevek B4 se nanaša na celotno obdobje 0–',
              )}
              {calculation.reference_period_years}
              {t(', ne na dogodek v letu 0. Fizičnih zamenjav model ne ustvari.')}
            </p>
            <p>
              {t(
                'Interna inženirska izjava: brez trditve standarda, PCR ali neodvisne verifikacije.',
              )}
            </p>
            <JsonDetails
              value={proposal.model}
              title={t('Pripeti model, izvorni podatki in izpeljava')}
            />
            <p>
              <Hash value={proposal.content_hash} />
            </p>
            <Button variant="outline" disabled={busy} onClick={startNewModel}>
              {t('Začni novo izpeljavo iz trenutnih virov')}
            </Button>
            <p className="muted">
              {t('Obstoječi predlog in potrdila ostanejo nespremenljiva zgodovina.')}
            </p>
          </Panel>
          <Panel>
            <h2>{t('3. Objavi izpeljani zapis v običajnem katalogu')}</h2>
            <p>
              {t(
                'Objava doda nov proizvodni zapis, interno izjavo, izvorno dokazilo in novo revizijo faktorja. Predlagano sprejeto stanje podatka še ni človeški pregled in ne dovoli izračuna.',
              )}
            </p>
            {!opened && <Notice>{t('Za objavo ali vezavo najprej naloži trenutne vire.')}</Notice>}
            {opened && !impacts.length && (
              <>
                <label className="check-label">
                  <input
                    type="checkbox"
                    checked={adoptionAck}
                    disabled={adoptLocked}
                    onChange={(e) => setAdoptionAck(e.target.checked)}
                  />
                  {t(
                    'Objavljam točen izpeljani podatek za ločen pregled. Izvorni faktor in količina ostaneta ohranjena.',
                  )}
                </label>
                <ErrorNotice error={adopt.error} />
                <Button
                  disabled={!adoptionAck || !reason.trim() || busy}
                  onClick={() => adopt.mutate()}
                >
                  {t('Objavi izpeljani kandidat za pregled')}
                </Button>
              </>
            )}
            {impacts.length > 0 && (
              <>
                <p role="status">
                  {t(
                    'Izpeljani faktor je dejansko objavljen. Potrebna sta točna običajna pregleda.',
                  )}
                </p>
                <Field
                  label={t('Objavljena revizija izpeljanega faktorja')}
                  name="average-adopted-impact"
                >
                  <select
                    id="average-adopted-impact"
                    value={impactId}
                    disabled={bindingLocked}
                    onChange={(e) => setImpactId(e.target.value)}
                  >
                    <option value="">{t('Izberi dejansko objavljeno revizijo')}</option>
                    {impacts.map((i) => (
                      <option key={i.id} value={i.id}>
                        {i.value} · {i.created_at} · {i.content_hash.slice(0, 10)}
                      </option>
                    ))}
                  </select>
                </Field>
                <h3>{t('Pregled dokazila izpeljave')}</h3>
                <p>{proposal.source_evidence.supported_claim}</p>
                <JsonDetails
                  value={proposal.source_evidence}
                  title={t('Točno dokazilo izpeljave')}
                />
                <SubjectReview
                  key={proposal.source_evidence.id}
                  subject={proposal.source_evidence}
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
                        artifact_id: proposal.source_document.artifact_id,
                        content_hash: proposal.source_document.sha256,
                        media_type: proposal.source_document.media_type,
                        redistribution: proposal.source_document.redistribution,
                      },
                    ],
                  }}
                />
                {chosenImpact && (
                  <>
                    <h3>{t('Pregled izpeljanega faktorja')}</h3>
                    <SubjectReview
                      key={chosenImpact.id}
                      subject={chosenImpact}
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
          </Panel>
          {opened && selectedMaterial && candidateProduct && impacts.length > 0 && (
            <Panel>
              <h2>{t('4. Poveži novi proizvod z izvorno postavko')}</h2>
              <p>
                {t(
                  'Nova različica proizvoda zahteva običajni predogled in izrecni sprejem povezave. Obstoječa izvorna povezava se ne šteje kot pregled nove različice.',
                )}
              </p>
              <AverageReplacementMapping
                key={`derived-${opened.project.content_hash}-${selectedMaterial.id}-${candidateProduct.id}`}
                context={opened}
                material={selectedMaterial}
                target={candidateProduct}
                phase="derived"
                onAccepted={(decision, preview) => {
                  setMapping(decision);
                  updateSearch({ mapping_preview: preview.id });
                }}
              />
            </Panel>
          )}
          <Panel>
            <h2>{t('5. Potrdi točno pregledano vezavo')}</h2>
            <p>
              {t(
                'Strežnik preveri aktualne preglede, dovoljenja in izvorne datoteke ter ohrani točne priponke. Sprememba vira zahteva novo izrecno pripravo.',
              )}
            </p>
            {selectedMapping && (
              <p>
                {t('Pregledana nova povezava ')}
                <Hash value={selectedMapping.content_hash} />
              </p>
            )}
            <label className="check-label">
              <input
                type="checkbox"
                checked={bindingAck}
                disabled={bindingLocked}
                onChange={(e) => setBindingAck(e.target.checked)}
              />
              {t(
                'Potrjujem objavljeni faktor, novo povezavo in prispevek proizvodnje za celotno obdobje.',
              )}
            </label>
            <ErrorNotice error={bind.error} />
            <Button
              disabled={
                !opened ||
                !selectedMapping ||
                !chosenImpact ||
                !bindingAck ||
                !reason.trim() ||
                busy ||
                !!bindingMismatch ||
                !!bindingQuery.data
              }
              onClick={() => bind.mutate()}
            >
              {t('Potrdi vezavo pregledanih podatkov')}
            </Button>
            {bindingQuery.data && !bindingMismatch && (
              <>
                <p role="status">
                  {t('Točna vezava je potrjena. ')}
                  <Hash value={bindingQuery.data.content_hash} />
                </p>
                <JsonDetails value={bindingQuery.data} title={t('Potrdilo izvorne vezave')} />
              </>
            )}
          </Panel>
          {bindingQuery.data && !bindingMismatch && (
            <Panel>
              <h2>{t('6. Ustvari nov scenarij in izvedi izračun')}</h2>
              <p>
                {t(
                  'Izračun uporabi nespremenjeno izvorno količino, začetni A1–A3 faktor in ločeni izpeljani prispevek B4. Prejšnji izvorni scenariji ostanejo zgodovina.',
                )}
              </p>
              <Notice tone="warning">
                {t(
                  'Rezultat je delen (complete=false): začetna in povprečna proizvodnja zamenjav. Prevoz, vgradnja, odpadki in končna obdelava zamenjav niso vključeni. To ni celovit B4 ali normativen izračun življenjskega cikla.',
                )}
              </Notice>
              <ErrorNotice error={create.error ?? calculate.error ?? summary.error} />
              <Button
                disabled={busy || !opened || !reason.trim() || !!scenario}
                onClick={() => create.mutate()}
              >
                {t('Ustvari nov scenarij s potrjeno vezavo')}
              </Button>
              {scenario && (
                <>
                  <p>
                    {t('Nov scenarij ')}
                    <State value={scenario.state} /> · <Hash value={scenario.content_hash} />
                  </p>
                  <label className="check-label">
                    <input
                      type="checkbox"
                      checked={partialAck}
                      disabled={busy || !!jobId}
                      onChange={(e) => setPartialAck(e.target.checked)}
                    />
                    {t(
                      'Izrecno dovolim delni rezultat samo za začetno in povprečno proizvodnjo zamenjav; izključeni procesi ostanejo manjkajoči.',
                    )}
                  </label>
                  <label className="check-label">
                    <input
                      type="checkbox"
                      checked={conditionalAck}
                      disabled={busy || !!jobId}
                      onChange={(e) => setConditionalAck(e.target.checked)}
                    />
                    {t(
                      'Izrecno dovolim pogojni nenormativni inženirski model za obdobje 0–T brez fizičnih datumov zamenjav.',
                    )}
                  </label>
                  <Button
                    disabled={
                      busy ||
                      scenario.state === 'blocked' ||
                      !partialAck ||
                      !conditionalAck ||
                      !!jobId
                    }
                    onClick={() => calculate.mutate()}
                  >
                    {t('Izračunaj začetno in povprečno proizvodnjo')}
                  </Button>
                </>
              )}
              {jobId && (
                <JobPanel
                  jobId={jobId}
                  onResult={(job) => {
                    void result(job);
                  }}
                />
              )}
              {summary.data && (
                <>
                  <h3>{t('Dejanski rezultat')}</h3>
                  {summary.data.report_totals.map((r) => (
                    <p key={r.report_set_id}>
                      <strong>
                        {r.known_total_kgco2e}
                        {t(' kgCO₂e')}
                      </strong>{' '}
                      · {r.report_set_id}
                      {!r.complete && <span>{t(' · Delni rezultat (complete=false)')}</span>}
                    </p>
                  ))}
                  <Button asChild>
                    <Link to={`../results?snapshot=${summary.data.id}&namespace=base`}>
                      {t('Odpri rezultat s pripisom obdobju 0–T')}
                    </Link>
                  </Button>
                </>
              )}
            </Panel>
          )}
        </>
      )}
      <p>
        <Link to="../sources">{t('Viri in običajni pregledi')}</Link> ·{' '}
        <Link to="../lifecycle">{t('Življenjski scenarij in RSL')}</Link> ·{' '}
        <Link to="../jobs">{t('Opravila in zgodovina')}</Link>
      </p>
    </>
  );
}
