import { t, useLocale } from '../i18n';
import { useSnapshotSourceRead } from '../components/SnapshotSourceLane';
import { useEffect, useRef, useState } from 'react';
import { Link } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, EnergyRt, WholeLife } from '@building-carbon/contracts';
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
  buildPvContextModel,
  pvSourceBytes,
  verifyPvCapture,
  verifyPvUpload,
} from '../domain/pvSources';
import { SubjectReview } from './Sources';

function Ports({ document }: { document: EnergyRt.PvSourceDocument }) {
  useLocale();
  return (
    <>
      <p>
        <strong>{document.physical_scope_id}</strong> · {document.interval.start.slice(0, 10)}–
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
        {t('Kontekst vira brez emisijskega faktorja ali dobropisa za izvoz.')}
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
export function PvSourceAuthoring() {
  useLocale();
  const { project } = useProject();
  return <PvProjectSource key={project.project_id} />;
}
function PvProjectSource() {
  useLocale();
  const { project, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient();
  const [open, setOpen] = useState(false),
    [file, setFile] = useState<File | null>(null),
    [uploaded, setUploaded] = useState<EnergyRt.SourceUploadResult | null>(null),
    [adopted, setAdopted] = useState(false),
    [review, setReview] = useState<Base.ReviewDecision | null>(null),
    [reason, setReason] = useState(''),
    [confirmed, setConfirmed] = useState(false),
    [published, setPublished] = useState<WholeLife.ExtensionResourceRevision | null>(null);
  const uploadIntent = usePreparedIntent<{ raw: Uint8Array<ArrayBuffer>; match: string }>(),
    adoptionIntent = usePreparedIntent<{ body: Base.ResourceWriteRequest; match: string }>(),
    modelIntent = usePreparedIntent<WholeLife.ResourceWriteRequest>();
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
    setConfirmed(false);
  }
  const upload = useMutation({
    mutationFn: async () => {
      const flight = capture();
      if (!file || file.size < 1 || file.size > pvSourceBytes)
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
      const result = await api.call('uploadOperationalEnergySource', {
        path: { project_id: flight.projectId },
        body: command.value.raw,
        ifMatch: command.value.match,
        idempotencyKey: command.key,
        signal: flight.signal,
      });
      flight.check();
      await verifyPvUpload(result.data, command.value.raw, project);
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
  const accept = useMutation({
    mutationFn: async () => {
      const flight = capture();
      if (!uploaded || !adopted || review?.decision !== 'accepted' || !confirmed || !reason.trim())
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
          const draft = await buildPvContextModel(uploaded, session.subject, reason);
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
  function template() {
    const year = project.assessment_start_year;
    const value = {
      contract_version: '0.1.0',
      kind: 'pv_nonstorage_balance',
      workspace_id: project.workspace_id,
      project_id: project.project_id,
      physical_scope_id: 'VNESI_OBSEG',
      interval: {
        start: `${year}-01-01T00:00:00Z`,
        end: `${year + 1}-01-01T00:00:00Z`,
        timezone: 'UTC',
        aggregation: 'annual_calendar',
        time_basis: 'calendar_year',
        calendar_year: year,
      },
      carrier_id: 'electricity',
      unit_id: 'kWh',
      generation_kwh: 'VNESI_VREDNOST',
      self_consumption_kwh: 'VNESI_VREDNOST',
      export_kwh: 'VNESI_VREDNOST',
      non_storage_losses_kwh: 'VNESI_VREDNOST',
      measurement_boundary: 'generation_to_self_use_export_and_nonstorage_losses',
      storage_scope: 'not_modelled_by_this_source',
      export_credit_policy: 'none',
      numeric_output_policy: 'context_only',
      authority: 'project_assumption',
      normative: false,
    };
    downloadBlob(
      new Blob([JSON.stringify(value, null, 2) + '\n'], { type: 'application/json' }),
      'PV-vir-predloga.json',
    );
  }
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t('PV vir in bilanca')}</h2>
          <p>
            {t(
              'Izvirne letne količine proizvodnje, lastne rabe, izvoza in izgub zunaj hranilnika.',
            )}
          </p>
        </div>
        <Button variant="outline" type="button" onClick={() => setOpen(!open)}>
          {open ? t('Zapri PV vir') : t('Dodaj PV vir')}
        </Button>
      </div>
      {open && (
        <div className="workflow">
          <Notice>
            {t(
              'Preverjeni vir ostane kontekst. Sprejem in izračun zahtevata dejanska pregleda dokaza in modela.',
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
            <Field label={t('Izvirni PV dokument JSON (0.1.0, do 256 KiB)')} name="pv-source-file">
              <input
                ref={fileControl}
                id="pv-source-file"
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
                    <Field label={t('Ugotovitve pregleda PV modela')} name="pv-model-reason">
                      <textarea
                        id="pv-model-reason"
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
                        'Pregledal sem štiri izvorne količine in njihov obseg. Model hranim kot kontekst brez emisijskega izračuna in izvoznega dobropisa.',
                      )}
                    </label>
                    <Button disabled={!confirmed || !reason.trim() || accept.isPending}>
                      {t('Sprejmi PV kontekst')}
                    </Button>
                    <ErrorNotice error={accept.error} />
                  </form>
                )}
              {published && (
                <Notice>
                  {t('PV model in dejanski pregled sta shranjena.')}{' '}
                  <Link to="../results">{t('Ustvari svež BASE rezultat')}</Link>
                  {t(
                    ', nato v razširjenem izračunu izberi novo revizijo operativnih modelov. Dokazilo izvora bo vezano na objavljeni EXT rezultat.',
                  )}
                </Notice>
              )}
            </>
          )}
        </div>
      )}
    </Panel>
  );
}
export function PvSourceChecks({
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
    queryKey: ['pv-source-checks', project.project_id, snapshotId, resultHash],
    retry: false,
    queryFn: async ({ signal }) => {
      const value = (
        await sourceRead(signal, () =>
          api.call('getOperationalEnergySourceChecks', {
            path: { snapshot_id: snapshotId },
            signal,
          }),
        )
      ).data;
      await verifyPvCapture(value, {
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
      <h2>{t('PV izvor: preverjena bilanca')}</h2>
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
              'Izvirni bajti so ponovno preverjeni. Ta vir rezultatu ne dodaja emisij ali dobropisa.',
            )}
          </p>
          <details>
            <summary>{t('Pripeti vir in nespremenljive revizije')}</summary>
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
