import { t, useLocale } from '../i18n';
import { useSnapshotSourceRead } from '../components/SnapshotSourceLane';
import { useEffect, useRef, useState } from 'react';
import { Link } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, PvNumericRt, WholeLife } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError, validateContract } from '../api/client';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  usePreparedIntent,
} from '../components/ui';
import { downloadBlob, hashRecord, wholeLifeRecordHash } from '../domain/canonical';
import { ref } from '../domain/inventory';
import {
  buildPvNumericModel,
  pvNumericOptIn,
  pvNumericBytes,
  verifyPvNumericCapture,
  verifyPvNumericUpload,
} from '../domain/pvNumeric';
import { SubjectReview } from './Sources';

function Ports({ document }: { document: PvNumericRt.PvSourceDocument }) {
  useLocale();
  return (
    <>
      <p>
        <strong>{t('Letna PV bilanca')}</strong> · {document.interval.start.slice(0, 10)}–
        {document.interval.end.slice(0, 10)}
      </p>
      <dl className="metadata-grid">
        <dt>{t('Proizvodnja')}</dt>
        <dd>
          {document.generation_kwh}
          {t(' kWh')}
        </dd>
        <dt>{t('Lastna raba')}</dt>
        <dd>
          {document.self_consumption_kwh}
          {t(' kWh')}
        </dd>
        <dt>{t('Izvoz')}</dt>
        <dd>
          {document.export_kwh}
          {t(' kWh')}
        </dd>
        <dt>{t('Izgube zunaj hranilnika')}</dt>
        <dd>
          {document.non_storage_losses_kwh}
          {t(' kWh')}
        </dd>
      </dl>
      <p className="muted">
        {t(
          'Izrecni faktor na neto dobavljeno kWh. Samo lastna raba je B6; izvoz se razkrije ločeno brez dobropisa.',
        )}
      </p>
      <p className="muted">
        {t('Izvor:')}{' '}
        {
          {
            synthetic: 'sintetični preizkus',
            project_assumption: 'projektna predpostavka',
            measured_document: 'merilni dokument',
          }[document.authority]
        }
        .
      </p>
    </>
  );
}
export function PvNumericAuthoring() {
  useLocale();
  const { project } = useProject();
  return <PvNumericProject key={project.project_id} />;
}
function PvNumericProject() {
  useLocale();
  const { project, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient();
  const [open, setOpen] = useState(false),
    [file, setFile] = useState<File | null>(null),
    [uploaded, setUploaded] = useState<PvNumericRt.SourceUploadResult | null>(null),
    [adopted, setAdopted] = useState(false),
    [review, setReview] = useState<Base.ReviewDecision | null>(null),
    [reason, setReason] = useState(''),
    [confirmed, setConfirmed] = useState(false),
    [delivered, setDelivered] = useState<WholeLife.DeliveredEnergy | null>(null),
    [outputReason, setOutputReason] = useState(''),
    [outputConfirmed, setOutputConfirmed] = useState(false),
    [published, setPublished] = useState<WholeLife.ExtensionResourceRevision | null>(null);
  const uploadIntent = usePreparedIntent<{ raw: Uint8Array<ArrayBuffer>; match: string }>(),
    adoptionIntent = usePreparedIntent<{ body: Base.ResourceWriteRequest; match: string }>(),
    modelIntent = usePreparedIntent<WholeLife.ResourceWriteRequest>();
  const outputIntent = usePreparedIntent<WholeLife.ResourceWriteRequest>();
  const fileControl = useRef<HTMLInputElement>(null);
  const shownSource = useRef<string | null>(null);
  shownSource.current = uploaded?.evidence.id ?? null;
  const lifetime = useRef<AbortController | null>(null);
  useEffect(() => {
    const controller = new AbortController();
    lifetime.current = controller;
    return () => {
      controller.abort();
      lifetime.current?.abort();
      lifetime.current = null;
    };
  }, []);
  function capture() {
    const controller = lifetime.current;
    const current = () =>
      !!controller && lifetime.current === controller && !controller.signal.aborted;
    const check = () => {
      if (!current()) throw new DOMException('PV obrazec je zaprt ali zamenjan.', 'AbortError');
    };
    check();
    return { signal: controller!.signal, current, check, projectId: project.project_id };
  }
  function resetSource() {
    lifetime.current?.abort();
    lifetime.current = new AbortController();
    uploadIntent.reset();
    adoptionIntent.reset();
    modelIntent.reset();
    upload.reset();
    adopt.reset();
    accept.reset();
    setUploaded(null);
    setAdopted(false);
    setReview(null);
    setPublished(null);
    setDelivered(null);
    setOutputConfirmed(false);
    output.reset();
    outputIntent.reset();
    setConfirmed(false);
  }
  const upload = useMutation({
    mutationFn: async () => {
      const flight = capture();
      if (!file || file.size < 1 || file.size > pvNumericBytes)
        throw new Error('Izberi izvirni JSON do 256 KiB.');
      const command = await uploadIntent.prepare(
        {
          project: flight.projectId,
          name: file.name,
          size: file.size,
          modified: file.lastModified,
        },
        async () => {
          const current = await api.call('getProject', {
            path: { id: flight.projectId },
            signal: flight.signal,
          });
          flight.check();
          return {
            raw: new Uint8Array(await file.arrayBuffer()),
            match: current.data.content_hash,
          };
        },
      );
      flight.check();
      const result = await api.call('uploadPvNumericSource', {
        path: { project_id: flight.projectId },
        body: command.value.raw,
        ifMatch: command.value.match,
        idempotencyKey: command.key,
        signal: flight.signal,
      });
      flight.check();
      await verifyPvNumericUpload(result.data, command.value.raw, project);
      flight.check();
      return { value: result.data, flight };
    },
    onSuccess: async ({ value, flight }) => {
      if (!flight.current()) return;
      setUploaded(value);
      setAdopted(false);
      setReview(null);
      setPublished(null);
      setConfirmed(false);
      await refresh();
    },
  });
  const adopt = useMutation({
    mutationFn: async () => {
      const flight = capture();
      if (!uploaded) throw new Error('Najprej naloži izvorni vir.');
      const command = await adoptionIntent.prepare(
        { project: flight.projectId, source: uploaded.source, evidence: uploaded.evidence },
        async () => {
          let old: Base.RevisionedResource | null = null;
          try {
            old = (
              await api.call('getProjectResource', {
                path: { id: flight.projectId, resource_type: 'manual_catalog' },
                signal: flight.signal,
              })
            ).data;
          } catch (error) {
            if (!(error instanceof ApiError && error.status === 404)) throw error;
          }
          flight.check();
          if (
            old &&
            (old.resource_type !== 'manual_catalog' ||
              old.project_id !== flight.projectId ||
              (await hashRecord(old)).content_hash !== old.content_hash)
          )
            throw new Error('Katalog nima točne veljavne revizije.');
          const payload: Base.ManualCatalog =
            old?.resource_type === 'manual_catalog'
              ? old.payload
              : { products: [], declarations: [], impacts: [], evidence: [] };
          const existing = payload.evidence.find((e) => e.id === uploaded.evidence.id);
          if (existing && existing.content_hash !== uploaded.evidence.content_hash)
            throw new Error('Isti dokaz ima drugo vsebino.');
          flight.check();
          const current = (
            await api.call('getProject', { path: { id: flight.projectId }, signal: flight.signal })
          ).data;
          flight.check();
          const body: Base.ResourceWriteRequest = {
            resource_type: 'manual_catalog',
            previous_revision: old ? ref(old) : null,
            payload: {
              ...payload,
              evidence: existing ? payload.evidence : [...payload.evidence, uploaded.evidence],
            },
            reason:
              'Izrecno dodajanje izvirnega PV dokumenta kot kandidata za pregled; materialni podatki so ohranjeni.',
          };
          validateContract('base', 'ResourceWriteRequest', body);
          return { body, match: current.content_hash };
        },
      );
      flight.check();
      const response = await api.call('putProjectResource', {
        path: { id: flight.projectId, resource_type: 'manual_catalog' },
        body: command.value.body,
        ifMatch: command.value.match,
        idempotencyKey: command.key,
        signal: flight.signal,
      });
      flight.check();
      if (
        response.data.resource_type !== 'manual_catalog' ||
        !response.data.payload.evidence.some(
          (e) => e.id === uploaded.evidence.id && e.content_hash === uploaded.evidence.content_hash,
        )
      )
        throw new Error('Odgovor ne vsebuje zahtevanega dokaza PV vira.');
      return { value: response.data, flight };
    },
    onSuccess: async ({ flight }) => {
      if (!flight.current()) return;
      setAdopted(true);
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['catalog', project.project_id] }),
      ]);
    },
  });
  const support = useQuery({
    queryKey: ['pv-numeric-support', project.project_id, uploaded?.source.content_hash],
    enabled: !!uploaded,
    retry: false,
    queryFn: async ({ signal }) => {
      if (!uploaded || !profile) throw new Error('Manjka izbrani profil ali izvirni vir.');
      const doc = uploaded.check.document;
      async function resource(type: 'project_context' | 'systems_equipment') {
        const slot = (
          await api.call('getWholeLifeResourceSlot', {
            path: { project_id: project.project_id, resource_type: type },
            signal,
          })
        ).data;
        if (!slot.current_revision)
          throw new Error(
            'Najprej izrecno preglej in shrani emisijski faktor ter PV tehnični sistem v operativnih virih.',
          );
        const value = (
          await api.call('getWholeLifeResourceRevision', {
            path: { id: slot.current_revision.revision.id },
            signal,
          })
        ).data;
        if (
          value.resource_type !== type ||
          value.workspace_id !== project.workspace_id ||
          value.project_id !== project.project_id ||
          value.content_hash !== slot.current_revision.revision.content_hash ||
          (await wholeLifeRecordHash(value)) !== value.content_hash
        )
          throw new Error('Vir nima točnega trenutnega obsega in pečata.');
        return value;
      }
      const context = await resource('project_context'),
        systems = await resource('systems_equipment');
      const factor =
        context.resource_type === 'project_context'
          ? context.payload.factors.find((v) => v.id === doc.factor_revision.id)
          : undefined;
      const system =
        systems.resource_type === 'systems_equipment'
          ? systems.payload.systems.find((v) => v.id === doc.technical_system_revision.id)
          : undefined;
      const policy = (
        await api.call('getWholeLifePolicy', { path: { id: doc.policy_revision.id }, signal })
      ).data;
      if (
        !factor ||
        !system ||
        policy.content_hash !== doc.policy_revision.content_hash ||
        (await wholeLifeRecordHash(policy)) !== policy.content_hash
      )
        throw new Error('Točni pripeti faktor, sistem ali pravilnik niso dosegljivi.');
      return { factor, system, profile, policy };
    },
  });
  const accept = useMutation({
    mutationFn: async () => {
      const flight = capture();
      if (
        !uploaded ||
        !support.data ||
        !adopted ||
        review?.decision !== 'accepted' ||
        !confirmed ||
        !reason.trim()
      )
        throw new Error('Najprej izrecno preglej izvorni dokaz in potrdi obseg PV konteksta.');
      const command = await modelIntent.prepare(
        {
          project: flight.projectId,
          source: uploaded.source,
          evidence: uploaded.evidence,
          review,
          reason,
        },
        async () => {
          const slot = (
            await api.call('getWholeLifeResourceSlot', {
              path: { project_id: flight.projectId, resource_type: 'operational_models' },
              signal: flight.signal,
            })
          ).data;
          flight.check();
          let payload: WholeLife.OperationalModelsPayload = {
            models: [],
            buildings: [],
            zones: [],
            envelope: [],
            use_schedules: [],
            climate: [],
            reviews: [],
          };
          if (slot.current_revision) {
            const old = (
              await api.call('getWholeLifeResourceRevision', {
                path: { id: slot.current_revision.revision.id },
                signal: flight.signal,
              })
            ).data;
            flight.check();
            if (
              old.resource_type !== 'operational_models' ||
              old.content_hash !== slot.current_revision.revision.content_hash ||
              old.project_id !== flight.projectId ||
              (await wholeLifeRecordHash(old)) !== old.content_hash
            )
              throw new Error('Modeli nimajo točne veljavne revizije.');
            payload = old.payload;
          }
          const draft = await buildPvNumericModel(uploaded, session.subject, reason, support.data!);
          flight.check();
          const body: WholeLife.ResourceWriteRequest = {
            expected_slot_etag: slot.slot_etag,
            expected_current_revision: slot.current_revision?.revision ?? null,
            replacement: {
              resource_type: 'operational_models',
              payload: {
                ...payload,
                models: [...payload.models, draft.model],
                reviews: [...payload.reviews, draft.review],
              },
            },
            reason,
          };
          validateContract('whole_life', 'ResourceWriteRequest', body);
          setDelivered(draft.delivered);
          return body;
        },
      );
      flight.check();
      const result = await api.call('putWholeLifeResource', {
        path: { project_id: flight.projectId, resource_type: 'operational_models' },
        body: command.value,
        ifMatch: command.value.expected_slot_etag,
        idempotencyKey: command.key,
        signal: flight.signal,
      });
      flight.check();
      if (
        result.data.resource_type !== 'operational_models' ||
        !result.data.payload.models.some(
          (m) =>
            m.source_artifact_ref.revision.id === uploaded.source.artifact_id &&
            m.source_artifact_ref.revision.content_hash === uploaded.source.content_hash,
        )
      )
        throw new Error('Objavljena revizija ne vsebuje zahtevanega PV modela.');
      return { value: result.data, flight };
    },
    onSuccess: async ({ value, flight }) => {
      if (!flight.current()) return;
      setPublished(value);
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['ext-slot', project.project_id] }),
      ]);
    },
  });
  const output = useMutation({
    mutationFn: async () => {
      const flight = capture();
      if (!delivered || !published || !outputConfirmed || !outputReason.trim())
        throw new Error('Izrecno preglej lastno rabo in navedi razlog.');
      const command = await outputIntent.prepare(
        { project: flight.projectId, delivered, reason: outputReason },
        async () => {
          const slot = (
            await api.call('getWholeLifeResourceSlot', {
              path: { project_id: flight.projectId, resource_type: 'operational_inputs' },
              signal: flight.signal,
            })
          ).data;
          flight.check();
          let payload: WholeLife.OperationalInputsPayload = {
            demands: [],
            delivered: [],
            intensities: [],
            demand_conversions: [],
            energy_balances: [],
            water_inputs: [],
          };
          if (slot.current_revision) {
            const old = (
              await api.call('getWholeLifeResourceRevision', {
                path: { id: slot.current_revision.revision.id },
                signal: flight.signal,
              })
            ).data;
            flight.check();
            if (
              old.resource_type !== 'operational_inputs' ||
              old.project_id !== flight.projectId ||
              old.workspace_id !== project.workspace_id ||
              old.content_hash !== slot.current_revision.revision.content_hash ||
              (await wholeLifeRecordHash(old)) !== old.content_hash
            )
              throw new Error('Operativni vnosi niso točna trenutna revizija.');
            payload = old.payload;
          }
          const body: WholeLife.ResourceWriteRequest = {
            expected_slot_etag: slot.slot_etag,
            expected_current_revision: slot.current_revision?.revision ?? null,
            replacement: {
              resource_type: 'operational_inputs',
              payload: { ...payload, delivered: [...payload.delivered, delivered] },
            },
            reason: outputReason,
          };
          validateContract('whole_life', 'ResourceWriteRequest', body);
          return body;
        },
      );
      flight.check();
      const result = await api.call('putWholeLifeResource', {
        path: { project_id: flight.projectId, resource_type: 'operational_inputs' },
        body: command.value,
        ifMatch: command.value.expected_slot_etag,
        idempotencyKey: command.key,
        signal: flight.signal,
      });
      flight.check();
      if (
        result.data.resource_type !== 'operational_inputs' ||
        !result.data.payload.delivered.some((v) => v.id === delivered.id)
      )
        throw new Error('Pregledani vnos lastne rabe manjka.');
      return flight;
    },
    onSuccess: async (flight) => {
      if (flight.current()) {
        await refresh();
        await cache.invalidateQueries({ queryKey: ['ext-slot', project.project_id] });
      }
    },
  });
  function template() {
    downloadBlob(
      new Blob(
        [
          JSON.stringify(
            {
              contract_version: '0.2.0',
              kind: 'pv_net_delivery_allocation',
              workspace_id: project.workspace_id,
              project_id: project.project_id,
              physical_origin_id: crypto.randomUUID(),
              physical_scope_id: 'VNESI_DEJANSKI_OBSEG_SISTEMA',
              technical_system_revision: {
                id: 'IZBERI_DEJANSKI_SISTEM',
                content_hash: 'TOCNI_HASH',
              },
              factor_revision: { id: 'IZBERI_DEJANSKI_FAKTOR', content_hash: 'TOCNI_HASH' },
              profile_revision: profile ? ref(profile) : null,
              policy_revision: { id: 'IZBERI_DEJANSKI_PRAVILNIK', content_hash: 'TOCNI_HASH' },
              interval: {
                start: `${project.assessment_start_year}-01-01T00:00:00Z`,
                end: `${project.assessment_start_year + 1}-01-01T00:00:00Z`,
                timezone: 'UTC',
                aggregation: 'annual_calendar',
                time_basis: 'calendar_year',
                calendar_year: project.assessment_start_year,
              },
              carrier_id: 'electricity',
              unit_id: 'kWh',
              generation_kwh: 'VNESI_VREDNOST',
              self_consumption_kwh: 'VNESI_VREDNOST',
              export_kwh: 'VNESI_VREDNOST',
              non_storage_losses_kwh: 'VNESI_VREDNOST',
              measurement_boundary:
                'ac_generation_to_net_building_use_export_and_nonstorage_losses',
              factor_basis: 'per_1_kwh_net_delivered_output_losses_included',
              process_scope: 'operational_generation_excluding_equipment_materials',
              storage_scope: 'not_modelled_by_this_source',
              grid_import_scope: 'not_provided_by_this_source',
              export_credit_policy: 'none',
              numeric_output_policy: 'B6_self_consumption_only',
              authority: 'project_assumption',
              normative: false,
            },
            null,
            2,
          ) + '\n',
        ],
        { type: 'application/json' },
      ),
      'PV-neto-vir-predloga.json',
    );
  }
  if (!profile || !pvNumericOptIn(profile)) return null;
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t('PV lastna raba in izvoz')}</h2>
          <p>
            {t(
              'Izvirne letne količine proizvodnje, lastne rabe, izvoza in izgub zunaj hranilnika.',
            )}
          </p>
        </div>
        <Button variant="outline" type="button" onClick={() => setOpen(!open)}>
          {open ? t('Zapri neto PV vir') : t('Dodaj neto PV vir')}
        </Button>
      </div>
      {open && (
        <div className="workflow">
          <Notice>
            {t(
              'Najprej ločeno preglej faktor na neto dobavljeno kWh in tehnični sistem. Izvirnik mora pripeti njune točne revizije ter pravilnik. Nato sledi pregled dokaza, modela in lastne rabe. Izvoz ni kredit.',
            )}
          </Notice>
          <div className="button-row">
            <Button type="button" variant="quiet" onClick={template}>
              {t('Prenesi prazno predlogo')}
            </Button>
            <Button
              type="button"
              variant="quiet"
              disabled={upload.isPending || adopt.isPending || accept.isPending}
              onClick={() => {
                uploadIntent.reset();
                adoptionIntent.reset();
                modelIntent.reset();
                upload.reset();
                adopt.reset();
                accept.reset();
              }}
            >
              {t('Ponastavi pripravljene zahteve')}
            </Button>
          </div>
          <form
            onSubmit={(event) => {
              event.preventDefault();
              upload.mutate();
            }}
          >
            <Field
              label={t('Izvirni PV dokument JSON (0.2.0, do 256 KiB)')}
              name="pv-numeric-source-file"
            >
              <input
                ref={fileControl}
                id="pv-numeric-source-file"
                type="file"
                accept=".json,application/json"
                required
                onChange={(event) => {
                  setFile(event.target.files?.[0] ?? null);
                  resetSource();
                }}
              />
            </Field>
            <Button disabled={upload.isPending || project.status !== 'active'}>
              {t('Naloži in preveri izvirne bajte')}
            </Button>
            <ErrorNotice error={upload.error} />
          </form>
          {uploaded && (
            <>
              <Ports document={uploaded.check.document} />
              <ErrorNotice error={support.error} />
              {support.data && (
                <p>
                  {t('Pripeti faktor:')}{' '}
                  {support.data.factor.value.state === 'known'
                    ? support.data.factor.value.value
                    : t('neznano')}{' '}
                  {t('kgCO2e na')}{' '}
                  {support.data.factor.reference_quantity.state === 'known'
                    ? `${support.data.factor.reference_quantity.value} ${support.data.factor.reference_quantity.unit_id}`
                    : t('neznano referenčno količino')}
                  {t(
                    '. Vir zahteva faktor na neto dobavljeno kWh z vključenimi izgubami; oprema in materiali so zunaj te meje.',
                  )}
                </p>
              )}
              <p>
                <strong>
                  {t('Ostanek bilance: ')}
                  {uploaded.check.residual_kwh}
                  {t(' kWh')}
                </strong>
              </p>
              <p>
                {t('Izvor SHA256: ')}
                <Hash value={uploaded.source.content_hash} />
              </p>
              <JsonDetails
                title={t('Preberi izvirno vsebino in potrdilo')}
                value={{ original: uploaded.evidence.source_text, check: uploaded.check }}
              />
              {uploaded.check.balance_state !== 'balanced' && (
                <Notice tone="warning">
                  {t('Vir ni uravnotežen. Popravi izvorni dokument in objavi nov vir.')}
                </Notice>
              )}
              {!adopted && (
                <Button
                  type="button"
                  variant="outline"
                  disabled={adopt.isPending}
                  onClick={() => adopt.mutate()}
                >
                  {t('Dodaj dokaz PV vira v katalog projekta')}
                </Button>
              )}
              <ErrorNotice error={adopt.error} />
              {adopted && (
                <SubjectReview
                  key={uploaded.evidence.id}
                  subject={uploaded.evidence}
                  type="evidence_anchor"
                  scope="evidence_anchor"
                  fields={['/source_text']}
                  dependencies={{
                    definition: 'Evidence',
                    records: [{ definition: 'Evidence', record: uploaded.evidence }],
                    artifacts: [{ ...uploaded.source, redistribution: 'unknown' }],
                  }}
                  onReviewed={(value) => {
                    if (lifetime.current && shownSource.current === uploaded.evidence.id)
                      setReview(value);
                  }}
                />
              )}
              {review?.decision === 'accepted' &&
                uploaded.check.balance_state === 'balanced' &&
                !published && (
                  <form
                    onSubmit={(event) => {
                      event.preventDefault();
                      accept.mutate();
                    }}
                  >
                    <Field
                      label={t('Ugotovitve pregleda neto PV modela')}
                      name="pv-numeric-model-reason"
                    >
                      <textarea
                        id="pv-numeric-model-reason"
                        required
                        value={reason}
                        onChange={(event) => {
                          setReason(event.target.value);
                          modelIntent.reset();
                        }}
                      />
                    </Field>
                    <label className="check">
                      <input
                        type="checkbox"
                        checked={confirmed}
                        onChange={(event) => setConfirmed(event.target.checked)}
                      />
                      {t(
                        'Pregledal sem štiri izvorne količine, enoletni interval ter točen faktor na neto dobavljeno kWh. Samo lastna raba gre v B6; izvoz ostane pozitivna alokacija zunaj meje stavbe.',
                      )}
                    </label>
                    <Button
                      disabled={!confirmed || !reason.trim() || accept.isPending || !support.data}
                    >
                      {t('Preglej in shrani PV model')}
                    </Button>
                    <ErrorNotice error={accept.error} />
                  </form>
                )}
              {published && (
                <>
                  <Notice>
                    {t(
                      'Pregledani PV model je shranjen. Zdaj ločeno potrdi in shrani lastno rabo.',
                    )}
                  </Notice>
                  <form
                    onSubmit={(event) => {
                      event.preventDefault();
                      output.mutate();
                    }}
                  >
                    <p>
                      {t('Lastna raba:')}{' '}
                      {delivered?.quantity.state === 'known' ? delivered.quantity.value : ''}
                      {t(' kWh v pripetem enoletnem intervalu.')}
                    </p>
                    <Field label={t('Razlog pregleda lastne rabe')} name="pv-numeric-output-reason">
                      <textarea
                        id="pv-numeric-output-reason"
                        required
                        value={outputReason}
                        onChange={(event) => {
                          setOutputReason(event.target.value);
                          outputIntent.reset();
                        }}
                      />
                    </Field>
                    <label className="check">
                      <input
                        type="checkbox"
                        checked={outputConfirmed}
                        onChange={(event) => setOutputConfirmed(event.target.checked)}
                      />
                      {t(
                        'Potrjujem izvorno lastno rabo in njen izrecni faktor. Izvoz ni dodatna stavbna poraba ali dobropis.',
                      )}
                    </label>
                    <Button
                      disabled={
                        !outputConfirmed ||
                        !outputReason.trim() ||
                        output.isPending ||
                        output.isSuccess
                      }
                    >
                      {t('Preglej in shrani lastno rabo')}
                    </Button>
                    <ErrorNotice error={output.error} />
                  </form>
                  {output.isSuccess && (
                    <Notice>
                      {t('Lastna raba je shranjena z dejanskim pregledom.')}{' '}
                      <Link to="../results">{t('Ustvari svež osnovni račun')}</Link>
                      {t(
                        ', nato v razširjenem računu izberi nove operativne revizije in lastno rabo v B6.',
                      )}
                    </Notice>
                  )}
                </>
              )}
            </>
          )}
        </div>
      )}
    </Panel>
  );
}
export function PvNumericChecks({
  snapshotId,
  resultHash,
}: {
  snapshotId: string;
  resultHash: string;
}) {
  useLocale();
  const { project } = useProject(),
    { api } = useApp();
  const sourceRead = useSnapshotSourceRead();
  const query = useQuery({
    queryKey: ['pv-numeric-source-checks', project.project_id, snapshotId, resultHash],
    retry: false,
    queryFn: async ({ signal }) => {
      const value = (
        await sourceRead(signal, () =>
          api.call('getPvNumericSourceChecks', {
            path: { snapshot_id: snapshotId },
            signal,
          }),
        )
      ).data;
      await verifyPvNumericCapture(value, {
        snapshotId,
        resultHash,
        workspaceId: project.workspace_id,
        projectId: project.project_id,
      });
      return value;
    },
  });
  if (query.isError)
    return (
      <Panel>
        <h2>{t('PV izvor')}</h2>
        <ErrorNotice error={query.error} retry={() => void query.refetch()} />
      </Panel>
    );
  if (query.isPending)
    return (
      <Panel>
        <Busy>{t('Preverjam pripeti izvor PV …')}</Busy>
      </Panel>
    );
  const capture = query.data.capture;
  if (!capture) return null;
  return (
    <Panel>
      <h2>{t('PV izvor: neto alokacija')}</h2>
      {capture.checks.map((check) => (
        <div className="workflow" key={check.model_revision?.id}>
          <Ports document={check.document} />
          <p>
            <strong>
              {t('Preverjeni ostanek: ')}
              {check.residual_kwh}
              {t(' kWh')}
            </strong>
          </p>
          <p>
            {t(
              'Izvirni bajti so ponovno preverjeni. Lastna raba prispeva v B6. Pozitivna alokacija izvozu ostane zunaj stavbne vsote, brez dobropisa D/D2.',
            )}
          </p>
          {check.allocation && (
            <dl className="metadata-grid">
              <dt>{t('B6 lastna raba')}</dt>
              <dd>
                {check.allocation.self_consumption_kgco2e}
                {t(' kgCO2e')}
              </dd>
              <dt>{t('Izvoz zunaj meje stavbe, brez prištevanja')}</dt>
              <dd>
                {check.allocation.outside_export_kgco2e}
                {t(' kgCO2e')}
              </dd>
              <dt>{t('Skupna alokacija neto izhoda, ločena kontrola')}</dt>
              <dd>
                {check.allocation.total_net_output_kgco2e}
                {t(' kgCO2e')}
              </dd>
            </dl>
          )}
          <details>
            <summary>{t('Pripeti vir in nespremenljive revizije')}</summary>
            <p>
              {t('Fizični obseg vira: ')}
              <code>{check.document.physical_scope_id}</code>
            </p>
            <p>
              {t('Vir: ')}
              <Hash value={check.source.content_hash} /> · {check.source.byte_length}
              {t(' bajtov')}
            </p>
            {check.model_revision && (
              <p>
                {t('Model: ')}
                <Hash value={check.model_revision.content_hash} />
              </p>
            )}
            <p>
              {t('Preverjanje vira ')}
              {capture.guard_revision}: <Hash value={capture.guard_binary_sha256} />
            </p>
            <p>
              {t('Dokazilo: ')}
              <Hash value={capture.content_hash} />
            </p>
          </details>
        </div>
      ))}
    </Panel>
  );
}
