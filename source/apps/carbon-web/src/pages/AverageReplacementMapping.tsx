import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useMutation } from '@tanstack/react-query';
import type { Base, WholeLife } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useCoreScenarios } from '../data';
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
import { ref } from '../domain/inventory';
import {
  averageQuantity,
  averageMaterialMappingRule,
  averageScenarioWrite,
  readAverageSources,
} from '../domain/averageReplacements';
import type { AverageSources } from '../domain/averageReplacements';
import { JobPanel } from './Results';

type MappingIntent = {
  body: WholeLife.ResourceWriteRequest;
  request: Base.MappingPreviewRequest;
  previewKey: string;
  projectEtag: string | null;
};

/** The ordinary persisted Scenario → MappingRule → preview → reviewed commit path. */
export function AverageReplacementMapping({
  context,
  material,
  target,
  phase,
  onAccepted,
}: {
  context: AverageSources;
  material: Base.MaterialUseRevision;
  target: Base.ProductRevision;
  phase: 'original' | 'derived';
  onAccepted(mapping: Base.MappingDecision, preview: Base.MappingPreview): void;
}) {
  useLocale();
  const { api, session } = useApp(),
    { refresh } = useProject(),
    scenarios = useCoreScenarios(context.project.project_id);
  const [scenarioId, setScenarioId] = useState(''),
    [reason, setReason] = useState(''),
    [jobId, setJobId] = useState(''),
    [preview, setPreview] = useState<Base.MappingPreview | null>(null),
    [accepted, setAccepted] = useState(false),
    [locked, setLocked] = useState(false),
    [baseline, setBaseline] = useState<Base.ScenarioRevision | null>(null),
    [readError, setReadError] = useState<unknown>(null);
  const createIntent = usePreparedIntent<{ body: Base.ScenarioCreateRequest; etag: string }>(),
    mappingIntent = usePreparedIntent<MappingIntent>(),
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
      setLocked(true);
      const intent = await createIntent.prepare(
        { context: context.project.content_hash, reason, phase },
        async () => {
          const fresh = await readAverageSources(
            api,
            context.project.project_id,
            context.profile,
            active.signal,
          );
          return { body: averageScenarioWrite(fresh, reason), etag: fresh.etag };
        },
      );
      const result = (
        await api.call('createScenarioRevision', {
          path: { id: context.project.project_id },
          body: intent.value.body,
          ifMatch: intent.value.etag,
          idempotencyKey: intent.key,
          signal: active.signal,
        })
      ).data;
      if (
        result.scenario_revision.project_id !== context.project.project_id ||
        (await hashRecord(result.scenario_revision)).content_hash !==
          result.scenario_revision.content_hash
      )
        throw new Error('Izvorni scenarij nima pravilne projektne vsebine.');
      return { result, active };
    },
    onSuccess: async ({ result, active }) => {
      if (!active.current()) return;
      setBaseline(result.scenario_revision);
      setScenarioId(result.scenario_revision.id);
      createIntent.reset();
      setLocked(false);
      await scenarios.refetch();
    },
  });
  const prepare = useMutation({
    mutationFn: async () => {
      const active = flight();
      if (!scenarioId || !reason.trim())
        throw new Error('Izberi dejanski scenarij in razlog povezave.');
      if (
        !scenarios.data?.items.some((s) => s.id === scenarioId && s.current_head) &&
        baseline?.id !== scenarioId
      )
        throw new Error('Izbrani scenarij ni trenutna dejanska revizija.');
      setLocked(true);
      const intent = await mappingIntent.prepare(
        { scenarioId, material: ref(material), product: ref(target), reason, phase },
        async () => {
          const fresh = await readAverageSources(
              api,
              context.project.project_id,
              context.profile,
              active.signal,
            ),
            currentMaterial = fresh.materials.find(
              (m) => m.id === material.id && m.content_hash === material.content_hash,
            ),
            currentTarget = fresh.pool.products.find(
              (p) => p.id === target.id && p.content_hash === target.content_hash,
            ),
            applicationResource = fresh.resources.find(
              (r) => r.resource_type === 'application_requirements',
            ),
            application = applicationResource?.payload.find(
              (a) => a.id === material.application_requirements_revision_id,
            ),
            quantity = currentMaterial ? averageQuantity(fresh, currentMaterial) : undefined;
          if (!currentMaterial || !currentTarget || !application || !quantity)
            throw new Error(
              'Izbrani proizvod, postavka ali njena dejanska zahteva ni več trenutna.',
            );
          const slot = (
            await api.call('getWholeLifeResourceSlot', {
              path: { project_id: context.project.project_id, resource_type: 'mapping_rules' },
              signal: active.signal,
            })
          ).data;
          const current = slot.current_revision
            ? (
                await api.call('getWholeLifeResourceRevision', {
                  path: { id: slot.current_revision.revision.id },
                  signal: active.signal,
                })
              ).data
            : null;
          if (
            current &&
            (current.resource_type !== 'mapping_rules' ||
              current.project_id !== context.project.project_id ||
              current.id !== slot.current_revision?.revision.id ||
              current.content_hash !== slot.current_revision.revision.content_hash)
          )
            throw new Error('Pravila ne ustrezajo točno pripeti trenutni reviziji.');
          const rule = await averageMaterialMappingRule(
            fresh,
            currentMaterial,
            currentTarget,
            session.subject,
          );
          return {
            body: {
              expected_slot_etag: slot.slot_etag,
              expected_current_revision: slot.current_revision?.revision ?? null,
              replacement: {
                resource_type: 'mapping_rules',
                payload: {
                  rules: [
                    ...(current?.resource_type === 'mapping_rules'
                      ? current.payload.rules
                      : []
                    ).filter(
                      (r) => r.scope !== 'material_use_override' || r.scope_id !== material.id,
                    ),
                    rule,
                  ],
                },
              },
              reason,
            },
            request: {
              scenario_revision_id: scenarioId,
              mapping_rule_revision_ids: [rule.id],
              material_use_ids: [material.id],
              reason,
            },
            previewKey: crypto.randomUUID(),
            projectEtag: null,
          };
        },
      );
      const written = (
        await api.call('putWholeLifeResource', {
          path: { project_id: context.project.project_id, resource_type: 'mapping_rules' },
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
        throw new Error('Strežnik ni potrdil točno oddanega pravila povezave.');
      if (!intent.value.projectEtag)
        intent.value.projectEtag = (
          await api.call('getProject', {
            path: { id: context.project.project_id },
            signal: active.signal,
          })
        ).data.content_hash;
      const operation = (
        await api.call('prepareMappingPreview', {
          path: { id: context.project.project_id },
          body: intent.value.request,
          ifMatch: intent.value.projectEtag,
          idempotencyKey: intent.value.previewKey,
          signal: active.signal,
        })
      ).data;
      return { operation, active };
    },
    onSuccess: ({ operation, active }) => {
      if (active.current()) {
        setJobId(operation.job_id);
        setAccepted(false);
        setPreview(null);
      }
    },
  });
  async function receive(job: Base.Job) {
    const active = flight();
    try {
      if (!job.result || job.result.resource_type !== 'mapping_preview')
        throw new Error('Opravilo ne vrača dejanskega predogleda povezave.');
      const value = (
          await api.call('getStoredMappingPreview', {
            path: { id: job.result.resource_id },
            signal: active.signal,
          })
        ).data,
        omit = Object.fromEntries(
          Object.entries(value).filter(
            ([k]) => !['id', 'created_at', 'created_by', 'preview_hash', 'expires_at'].includes(k),
          ),
        );
      if (
        value.id !== job.result.resource_id ||
        value.preview_hash !== job.result.content_hash ||
        value.project_id !== context.project.project_id ||
        value.workspace_id !== context.project.workspace_id ||
        (await sha256(canonicalBase(omit))) !== value.preview_hash ||
        value.decisions.some(
          (d) =>
            d.material_use_id !== material.id ||
            d.product_revision.id !== target.id ||
            d.product_revision.content_hash !== target.content_hash,
        )
      )
        throw new Error('Predogled je zamenjal izbrano postavko, proizvod ali vsebino.');
      if (!active.current()) return;
      setPreview(value);
      setReadError(null);
      if (job.operation === 'mapping_commit') {
        const decision = value.decisions.find((d) => d.decision === 'accepted');
        if (!decision) throw new Error('Sprejem ne vrača sprejete točne povezave.');
        onAccepted(decision, value);
        await refresh();
      }
    } catch (error) {
      if (active.current()) setReadError(error);
    }
  }
  const commit = useMutation({
    mutationFn: async () => {
      const active = flight(),
        decision = preview?.decisions.find((d) => d.decision === 'candidate');
      if (
        !accepted ||
        !preview?.committable ||
        !decision ||
        Date.parse(preview.expires_at) <= Date.now() ||
        decision.condition_results.some((c) => c.status !== 'compatible')
      )
        throw new Error('Izrecno preglej združljive pogoje veljavnega predogleda.');
      const intent = await commitIntent.prepare(
        { preview: preview.preview_hash, reason },
        async () => ({
          preview_hash: preview.preview_hash,
          accepted_decision_ids: [decision.id],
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
      <h3>
        {phase === 'original'
          ? t('Izvorna pregledana povezava')
          : t('Nova povezava izpeljanega proizvoda')}
      </h3>
      <p>
        {target.name} · {target.version} · <Hash value={target.content_hash} />
      </p>
      <Notice>
        {t(
          'Izvorni scenarij je dejanski nespremenljiv zapis. Lahko ostane blokiran zaradi manjkajoče povezave ali vezave. Ta korak ne objavi numeričnega izračuna.',
        )}
      </Notice>
      <Field
        label={t('Razlog izvornega scenarija in povezave')}
        name={`average-mapping-reason-${phase}`}
      >
        <input
          id={`average-mapping-reason-${phase}`}
          value={reason}
          disabled={locked}
          onChange={(e) => setReason(e.target.value)}
        />
      </Field>
      <div className="button-row">
        <Button
          variant="outline"
          disabled={!reason.trim() || pending || locked}
          onClick={() => create.mutate()}
        >
          {t('Ustvari dejanski izvorni scenarij')}
        </Button>
      </div>
      {baseline && (
        <p role="status">
          {t('Scenarij: ')}
          <State value={baseline.state} /> · <Hash value={baseline.content_hash} />
          {t(' · brez objavljenega izračuna')}
        </p>
      )}
      <Field
        label={t('Dejanska scenarijska revizija za povezavo')}
        name={`average-mapping-scenario-${phase}`}
      >
        <select
          id={`average-mapping-scenario-${phase}`}
          disabled={locked || pending}
          value={scenarioId}
          onChange={(e) => setScenarioId(e.target.value)}
        >
          <option value="">{t('Izberi dejanski scenarij')}</option>
          {scenarios.data?.items
            .filter((s) => s.current_head)
            .map((s) => (
              <option key={s.id} value={s.id}>
                {t('Revizija ')}
                {s.version} · {s.state} · {s.content_hash.slice(0, 10)}
              </option>
            ))}
        </select>
      </Field>
      {scenarios.data?.next_cursor && (
        <Button variant="outline" disabled={scenarios.isLoadingMore} onClick={scenarios.loadNext}>
          {t('Naloži naslednje scenarije')}
        </Button>
      )}
      <ErrorNotice
        error={create.error ?? prepare.error ?? commit.error ?? readError ?? scenarios.error}
      />
      <div className="button-row">
        <Button
          disabled={!scenarioId || !reason.trim() || pending || !!prepare.data}
          onClick={() => prepare.mutate()}
        >
          {t('Pripravi običajni predogled povezave')}
        </Button>
        <Button
          variant="quiet"
          disabled={pending}
          onClick={() => {
            createIntent.reset();
            lifetime.current?.abort();
            lifetime.current = new AbortController();
            mappingIntent.reset();
            commitIntent.reset();
            create.reset();
            prepare.reset();
            commit.reset();
            setLocked(false);
            setPreview(null);
            setAccepted(false);
            setJobId('');
          }}
        >
          {t('Izrecno začni novo povezavo')}
        </Button>
      </div>
      {jobId && (
        <JobPanel
          jobId={jobId}
          onResult={(job) => {
            void receive(job);
          }}
        />
      )}
      {preview && (
        <div className="preview-result">
          <h4>{t('Preglej pogoje povezave')}</h4>
          {preview.issues.map((i, n) => (
            <p key={n}>{i.detail}</p>
          ))}
          {preview.decisions.map((d) => (
            <div key={d.id}>
              <State value={d.decision} />
              <p>{t(d.reason)}</p>
              {d.condition_results.map((c) => (
                <Notice
                  key={c.requirement_id}
                  tone={c.status === 'compatible' ? 'info' : 'warning'}
                >
                  {t(c.reason)}
                </Notice>
              ))}
            </div>
          ))}
          <label className="check-label">
            <input
              type="checkbox"
              checked={accepted}
              onChange={(e) => setAccepted(e.target.checked)}
            />
            {t('Pregledal sem dejanske količinske, izvorne in aplikacijske pogoje te povezave.')}
          </label>
          <Button
            disabled={
              !accepted ||
              !preview.committable ||
              pending ||
              !preview.decisions.some((d) => d.decision === 'candidate')
            }
            onClick={() => commit.mutate()}
          >
            {t('Sprejmi pregledano povezavo')}
          </Button>
          <JsonDetails value={preview} title={t('Točno potrdilo povezave')} />
        </div>
      )}
    </div>
  );
}
