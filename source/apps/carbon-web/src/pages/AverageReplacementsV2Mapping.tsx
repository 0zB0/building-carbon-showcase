import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useMutation } from '@tanstack/react-query';
import type { AverageV2Rt, Base, Ui, WholeLife } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  State,
  usePreparedIntent,
} from '../components/ui';
import { canonicalBase, canonicalWholeLife, hashRecord, sha256 } from '../domain/canonical';
import { samePin } from '../domain/epdSourceSets';
import { ref } from '../domain/inventory';
import {
  averageV2MappingRule,
  averageV2ScenarioWrite,
  readAverageV2Context,
  readAverageV2MappingRows,
} from '../domain/averageReplacementsV2';
import { JobPanel } from './Results';

type MappingIntent = {
  body: WholeLife.ResourceWriteRequest;
  request: Base.MappingPreviewRequest;
  previewKey: string;
  projectEtag: string | null;
};

export function AverageReplacementsV2Mapping({
  plan,
  candidate,
  rows,
  basis,
  reason: offeredReason,
  onAccepted,
}: {
  plan: AverageV2Rt.SourcePlanSummary;
  candidate: AverageV2Rt.Candidate;
  rows: readonly AverageV2Rt.SourceMaterialRow[];
  basis: Ui.ScenarioSummary;
  reason: string;
  onAccepted(mappings: readonly Base.MappingDecision[], source: Base.ScenarioRevision): void;
}) {
  useLocale();
  const { api, session } = useApp(),
    { profile } = useProject();
  const [reason, setReason] = useState(offeredReason),
    [source, setSource] = useState<Base.ScenarioRevision | null>(null),
    [jobId, setJobId] = useState(''),
    [preview, setPreview] = useState<Base.MappingPreview | null>(null),
    [acknowledged, setAcknowledged] = useState(false),
    [locked, setLocked] = useState(false),
    [readError, setReadError] = useState<unknown>(null);
  const createIntent = usePreparedIntent<{ body: Base.ScenarioCreateRequest; etag: string }>(),
    prepareIntent = usePreparedIntent<MappingIntent>(),
    commitIntent = usePreparedIntent<Base.MappingCommitRequest>();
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
  function flight() {
    const controller = lifetime.current;
    if (!controller || controller.signal.aborted)
      throw new DOMException('Obrazec je zaprt.', 'AbortError');
    return {
      signal: controller.signal,
      current: () => lifetime.current === controller && !controller.signal.aborted,
    };
  }
  const create = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!profile || !reason.trim() || !rows.length)
        throw new Error('Izberi postavke in vnesi razlog.');
      setLocked(true);
      const intent = await createIntent.prepare(
        { plan: plan.source_plan_revision, basis: ref(basis), reason },
        async () => {
          const context = await readAverageV2Context(api, plan.project_id, profile, active.signal);
          return { body: averageV2ScenarioWrite(context, basis, reason), etag: context.etag };
        },
      );
      const result = (
        await api.call('createScenarioRevision', {
          path: { id: plan.project_id },
          body: intent.value.body,
          ifMatch: intent.value.etag,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      if (
        result.scenario_revision.project_id !== plan.project_id ||
        result.scenario_revision.workspace_id !== plan.workspace_id ||
        (await hashRecord(result.scenario_revision)).content_hash !==
          result.scenario_revision.content_hash
      )
        throw new Error('Novi izvorni scenarij ne pripada zahtevanemu projektu.');
      return { result, active };
    },
    onSuccess: ({ result, active }) => {
      if (active.current()) setSource(result.scenario_revision);
    },
  });
  const prepare = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!profile || !source || !reason.trim())
        throw new Error('Najprej ustvari dejanski izvorni scenarij.');
      const intent = await prepareIntent.prepare(
        {
          source: ref(source),
          rows: rows.map((r) => r.material_use_revision),
          candidate: ref(candidate),
          reason,
        },
        async () => {
          const context = await readAverageV2Context(api, plan.project_id, profile, active.signal);
          if (
            !context.catalog?.payload.products.some((p) =>
              samePin(ref(p), ref(candidate.product_revision)),
            )
          )
            throw new Error('Izpeljani proizvod še ni objavljen v trenutnem katalogu.');
          const selected = await readAverageV2MappingRows(
            api,
            context.project,
            ref(source),
            rows,
            active.signal,
          );
          const rules = await Promise.all(
            selected.map((r) =>
              averageV2MappingRule(r, candidate.product_revision, session.subject),
            ),
          );
          const slot = (
            await api.call('getWholeLifeResourceSlot', {
              path: { project_id: plan.project_id, resource_type: 'mapping_rules' },
              signal: active.signal,
            })
          ).data;
          const old = slot.current_revision
            ? (
                await api.call('getWholeLifeResourceRevision', {
                  path: { id: slot.current_revision.revision.id },
                  signal: active.signal,
                })
              ).data
            : null;
          if (
            old &&
            (old.resource_type !== 'mapping_rules' ||
              old.project_id !== plan.project_id ||
              !samePin(ref(old), slot.current_revision!.revision))
          )
            throw new Error('Pravila niso točno pripeta trenutnemu viru.');
          const ids = new Set(rows.map((r) => r.material_use_revision.id));
          return {
            body: {
              expected_slot_etag: slot.slot_etag,
              expected_current_revision: slot.current_revision?.revision ?? null,
              replacement: {
                resource_type: 'mapping_rules',
                payload: {
                  rules: [
                    ...(old?.resource_type === 'mapping_rules' ? old.payload.rules : []).filter(
                      (r) => r.scope !== 'material_use_override' || !ids.has(r.scope_id),
                    ),
                    ...rules,
                  ],
                },
              },
              reason,
            },
            request: {
              scenario_revision_id: source.id,
              mapping_rule_revision_ids: rules.map((r) => r.id),
              material_use_ids: [...ids],
              reason,
            },
            previewKey: crypto.randomUUID(),
            projectEtag: null,
          };
        },
      );
      const written = (
        await api.call('putWholeLifeResource', {
          path: { project_id: plan.project_id, resource_type: 'mapping_rules' },
          body: intent.value.body,
          ifMatch: intent.value.body.expected_slot_etag,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      if (
        written.resource_type !== 'mapping_rules' ||
        canonicalWholeLife(written.payload) !==
          canonicalWholeLife(intent.value.body.replacement.payload)
      )
        throw new Error('Objavljena pravila ne ustrezajo natančno oddani seriji.');
      if (!intent.value.projectEtag)
        intent.value.projectEtag = (
          await api.call('getProject', { path: { id: plan.project_id }, signal: active.signal })
        ).data.content_hash;
      const operation = (
        await api.call('prepareMappingPreview', {
          path: { id: plan.project_id },
          body: intent.value.request,
          ifMatch: intent.value.projectEtag,
          idempotencyKey: intent.value.previewKey,
          signal: active.signal,
        })
      ).data;
      return { operation, active };
    },
    onSuccess: ({ operation, active }) => {
      if (active.current()) setJobId(operation.job_id);
    },
  });
  async function receive(job: Base.Job) {
    const active = flight();
    try {
      if (!source || !job.result || job.result.resource_type !== 'mapping_preview')
        throw new Error('Opravilo ne vrača dejanskega predogleda povezave.');
      const value = (
        await api.call('getStoredMappingPreview', {
          path: { id: job.result.resource_id },
          signal: active.signal,
        })
      ).data;
      const { id, created_at, created_by, preview_hash, expires_at, ...sealed } = value;
      void id;
      void created_at;
      void created_by;
      void expires_at;
      const selected = new Set(rows.map((r) => r.material_use_revision.id));
      if (
        value.id !== job.result.resource_id ||
        value.preview_hash !== job.result.content_hash ||
        value.project_id !== plan.project_id ||
        value.workspace_id !== plan.workspace_id ||
        (await sha256(canonicalBase(sealed))) !== preview_hash ||
        value.decisions.length !== rows.length ||
        new Set(value.decisions.map((d) => d.material_use_id)).size !== rows.length ||
        value.decisions.some(
          (d) =>
            !selected.has(d.material_use_id) ||
            !samePin(d.product_revision, ref(candidate.product_revision)),
        )
      )
        throw new Error('Predogled ne pokriva točno izbrane serije in izpeljanega proizvoda.');
      if (!active.current()) return;
      setPreview(value);
      setReadError(null);
      setAcknowledged(false);
      if (job.operation === 'mapping_commit') {
        if (value.decisions.some((d) => d.decision !== 'accepted'))
          throw new Error('Niso sprejete vse točne povezave serije.');
        onAccepted(value.decisions, source);
      }
    } catch (error) {
      if (active.current()) setReadError(error);
    }
  }
  const commit = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (
        !acknowledged ||
        !preview?.committable ||
        Date.parse(preview.expires_at) <= Date.now() ||
        preview.decisions.length !== rows.length ||
        preview.decisions.some(
          (d) =>
            d.decision !== 'candidate' ||
            d.condition_results.some((c) => c.status !== 'compatible'),
        )
      )
        throw new Error('Izrecno preglej vse združljive pogoje celotne serije.');
      const intent = await commitIntent.prepare(
        { preview: preview.preview_hash, reason },
        async () => ({
          preview_hash: preview.preview_hash,
          accepted_decision_ids: preview.decisions.map((d) => d.id),
          reason,
        }),
      );
      const operation = (
        await api.call('commitMappingPreview', {
          path: { id: preview.id },
          body: intent.value,
          ifMatch: preview.project_revision.content_hash,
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
  const pending = create.isPending || prepare.isPending || commit.isPending;
  return (
    <div className="workflow">
      <h3>{t('Običajni pregled povezav za izbrane postavke')}</h3>
      <p>
        {rows.length}
        {t(' postavk · ')}
        {candidate.product_revision.name}
      </p>
      <p>
        {t('Pripeti namen povezav: ')}
        {t(reason)}
      </p>
      <Notice>
        {t(
          'Ustvari dejanski blokiran izvorni scenarij, nato preglej običajni predogled povezav. Ta korak še ne odobri povprečne vezave ali objavi numeričnega izračuna.',
        )}
      </Notice>
      <div className="button-row">
        <Button
          variant="outline"
          disabled={pending || !!source || !reason.trim()}
          onClick={() => create.mutate()}
        >
          {t('Ustvari izvorni scenarij za povezave')}
        </Button>
        <Button disabled={!source || pending || !!preview} onClick={() => prepare.mutate()}>
          {t('Pripravi običajni predogled povezav')}
        </Button>
      </div>
      {source && (
        <p>
          {t('Izvorni scenarij: ')}
          <State value={source.state} /> · <Hash value={source.content_hash} />
        </p>
      )}
      {jobId && <JobPanel key={jobId} jobId={jobId} onResult={receive} />}
      {preview && (
        <>
          <p>
            {preview.decisions.filter((d) => d.decision === 'candidate').length}
            {t(' predlogov za pregled · ')}
            <State value={preview.committable ? 'ready' : 'blocked'} />
          </p>
          <JsonDetails value={preview.decisions} title={t('Točni pogoji in odločitve povezav')} />
          <Field label={t('Izrecni pregled celotne serije povezav')} name="average-v2-mapping-ack">
            <label>
              <input
                id="average-v2-mapping-ack"
                type="checkbox"
                checked={acknowledged}
                onChange={(e) => setAcknowledged(e.target.checked)}
              />
              {t('Pregledal sem vse postavke in njihove združljive pogoje.')}
            </label>
          </Field>
          <Button
            disabled={
              !acknowledged ||
              !preview.committable ||
              pending ||
              preview.decisions.some((d) => d.decision !== 'candidate')
            }
            onClick={() => commit.mutate()}
          >
            {t('Sprejmi pregledane povezave')}
          </Button>
        </>
      )}
      <ErrorNotice error={create.error ?? prepare.error ?? commit.error ?? readError} />
      {locked && (
        <Button
          variant="quiet"
          disabled={pending}
          onClick={() => {
            lifetime.current?.abort();
            lifetime.current = new AbortController();
            createIntent.reset();
            prepareIntent.reset();
            commitIntent.reset();
            create.reset();
            prepare.reset();
            commit.reset();
            setLocked(false);
            setSource(null);
            setPreview(null);
            setJobId('');
            setReadError(null);
            setAcknowledged(false);
            setReason(offeredReason);
          }}
        >
          {t('Izrecno znova odpri namen povezav')}
        </Button>
      )}
    </div>
  );
}
