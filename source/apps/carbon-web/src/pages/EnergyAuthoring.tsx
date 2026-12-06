import { t, useLocale } from '../i18n';
import { useRef, useState } from 'react';
import { Link } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, WholeLife, WholeLifeRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError, validateContract } from '../api/client';
import { useDatasets } from '../data';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  useIntentKey,
  usePreparedIntent,
} from '../components/ui';
import { hashRecord, wholeLifeRecordHash } from '../domain/canonical';
import { buildEnergyDraft, energyProjectContext, energyPurposeLabels } from '../domain/energy';
import type { EnergyInput } from '../domain/energy';
import { ref } from '../domain/inventory';
import { SubjectReview } from './Sources';
import { EnergyDemandAuthoring } from './EnergyDemandAuthoring';

export function EnergyAuthoring() {
  useLocale();
  const { project, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient(),
    datasets = useDatasets(project);
  const catalog = useQuery({
    queryKey: ['catalog', project.project_id],
    queryFn: async ({ signal }) => {
      try {
        const r = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            signal,
          })
        ).data;
        return r.resource_type === 'manual_catalog' ? r : null;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  const [evidenceId, setEvidenceId] = useState('');
  const evidence = catalog.data?.payload.evidence.find((e) => e.id === evidenceId),
    artifacts = datasets.flatMap((q) => q.data?.artifacts ?? []),
    artifact = evidence
      ? artifacts.find(
          (a) =>
            a.artifact_id === evidence.source_document_id &&
            a.content_hash === evidence.source_content_hash,
        )
      : undefined;
  const [input, setInput] = useState<EnergyInput>({
    name: '',
    purpose: '',
    year: project.assessment_start_year,
    splitDate: `${project.assessment_start_year}-07-01`,
    total: '',
    first: '',
    second: '',
    factor: '',
    service: '',
    boundary: 'building_consumption',
    dataNature: 'declared',
    geography: '',
    technology: '',
    limitations: '',
    reportSetId: '',
    reason: '',
  });
  const [ack, setAck] = useState(false),
    [stage, setStage] = useState(''),
    [policy, setPolicy] = useState<WholeLife.ExtensionPolicy | null>(null);
  const [contextInput, setContextInput] = useState({
    intervention: '' as '' | WholeLife.ProjectContext['intervention_type'],
    boundary: '',
    rule: '',
  });
  const commands = useRef(new Map<string, { body: WholeLife.ResourceWriteRequest; key: string }>());
  const configureCommand = useRef<{ body: WholeLifeRt.PolicyConfigureRequest; key: string } | null>(
    null,
  );
  const intent = useIntentKey();
  const signature = JSON.stringify({
    input,
    contextInput,
    evidenceId,
    profile: profile?.content_hash,
  });
  const preview = useMutation({
    mutationFn: async () => {
      if (!profile || !evidence || !artifact)
        throw new Error('Izberi dejansko dokazilo s pripetim izvirnikom in profil.');
      if (
        !contextInput.intervention ||
        !contextInput.boundary ||
        !profile.element_scope_rule_ids.includes(contextInput.rule)
      )
        throw new Error('Izrecno določi poseg, fizično mejo in pravilo obsega.');
      return {
        draft: await buildEnergyDraft(input, profile, evidence, session.subject),
        context: energyProjectContext(project, evidence, {
          ...contextInput,
          intervention: contextInput.intervention,
        }),
        signature,
        evidence,
      };
    },
    onSuccess: () => {
      commands.current.clear();
      configureCommand.current = null;
      setStage('');
      setPolicy(null);
      setAck(false);
      intent.reset();
    },
  });
  const publish = useMutation({
    mutationFn: async () => {
      if (!preview.data || preview.data.signature !== signature || !ack)
        throw new Error('Preglej trenutne podatke in izrecno potrdi sprejem.');
      const d = preview.data.draft;
      const append = async (
        type: WholeLife.ExtensionResourceType,
        additions: Record<string, readonly unknown[]>,
        label: string,
      ) => {
        setStage(label);
        let command = commands.current.get(type);
        if (!command) {
          const slot = (
            await api.call('getWholeLifeResourceSlot', {
              path: { project_id: project.project_id, resource_type: type },
            })
          ).data;
          const current = slot.current_revision
            ? (
                await api.call('getWholeLifeResourceRevision', {
                  path: { id: slot.current_revision.revision.id },
                })
              ).data
            : null;
          if (
            current &&
            (current.resource_type !== type ||
              current.content_hash !== slot.current_revision?.revision.content_hash ||
              (await wholeLifeRecordHash(current)) !== current.content_hash)
          )
            throw new Error('Trenutna revizija vira se ne ujema s pripetim slotom.');
          const payload = {
            ...(current?.payload ??
              (type === 'project_context'
                ? {
                    contexts: [],
                    areas: [],
                    factors: [],
                    conversions: [],
                    construction_activities: [],
                  }
                : type === 'operational_models'
                  ? {
                      models: [],
                      buildings: [],
                      zones: [],
                      envelope: [],
                      use_schedules: [],
                      climate: [],
                      reviews: [],
                    }
                  : {
                      demands: [],
                      delivered: [],
                      intensities: [],
                      demand_conversions: [],
                      energy_balances: [],
                      water_inputs: [],
                    })),
          } as Record<string, unknown>;
          for (const [key, rows] of Object.entries(additions)) {
            const existing = payload[key];
            if (!Array.isArray(existing)) throw new Error('Vir nima pričakovane zbirke zapisov.');
            payload[key] = [...existing, ...rows];
          }
          const body = {
            expected_slot_etag: slot.slot_etag,
            expected_current_revision: slot.current_revision?.revision ?? null,
            replacement: { resource_type: type, payload },
            reason: input.reason,
          } as WholeLife.ResourceWriteRequest;
          validateContract('whole_life', 'ResourceWriteRequest', body);
          command = { body, key: crypto.randomUUID() };
          commands.current.set(type, command);
        }
        return (
          await api.call('putWholeLifeResource', {
            path: { project_id: project.project_id, resource_type: type },
            body: command.body,
            ifMatch: command.body.expected_slot_etag,
            idempotencyKey: command.key,
          })
        ).data;
      };
      await append(
        'project_context',
        { contexts: [preview.data.context], factors: [d.factor] },
        'Shranjujem pregledani faktor elektrike.',
      );
      await append(
        'operational_models',
        { models: [d.model], reviews: [d.modelReview] },
        'Shranjujem pregledano interpretacijo uvoženega vira.',
      );
      await append(
        'operational_inputs',
        { delivered: [d.delivered] },
        'Shranjujem dobavljeno energijo.',
      );
      setStage('Shranjujem pravilnik in izrecni pregled razdelitve.');
      if (!configureCommand.current) {
        const slot = (
          await api.call('getWholeLifeResourceSlot', {
            path: { project_id: project.project_id, resource_type: 'operational_models' },
          })
        ).data;
        if (!slot.current_revision) throw new Error('Manjka shranjeni model.');
        const current = (
          await api.call('getWholeLifeResourceRevision', {
            path: { id: slot.current_revision.revision.id },
          })
        ).data;
        if (
          current.resource_type !== 'operational_models' ||
          current.content_hash !== slot.current_revision.revision.content_hash ||
          (await wholeLifeRecordHash(current)) !== current.content_hash ||
          !current.payload.models.some((m) => m.id === d.model.id)
        )
          throw new Error('Trenutna revizija ne vsebuje pravkar shranjenega točnega modela.');
        const body: WholeLifeRt.PolicyConfigureRequest = {
          policy: d.policy,
          module_mappings: [],
          energy_source_allocations: [d.allocation],
          review_resource: {
            expected_slot_etag: slot.slot_etag,
            expected_current_revision: slot.current_revision.revision,
            replacement: {
              resource_type: 'operational_models',
              payload: {
                ...current.payload,
                reviews: [...current.payload.reviews, d.allocationReview],
              },
            },
            reason: input.reason,
          },
          reason: input.reason,
        };
        validateContract('whole_life_rt', 'PolicyConfigureRequest', body);
        configureCommand.current = { body, key: intent.key(body) };
      }
      const c = configureCommand.current;
      return (
        await api.call('configureWholeLifePolicy', {
          path: { project_id: project.project_id },
          body: c.body,
          ifMatch: c.body.review_resource.expected_slot_etag,
          idempotencyKey: c.key,
        })
      ).data;
    },
    onSuccess: async (value) => {
      setPolicy(value);
      setStage('Faktor, model, dobavljena energija in pravilnik so shranjeni.');
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['ext-slot', project.project_id] }),
        cache.invalidateQueries({ queryKey: ['policies', project.project_id] }),
      ]);
    },
  });
  const change = <K extends keyof EnergyInput>(key: K, value: EnergyInput[K]) => {
    setInput({ ...input, [key]: value });
    setAck(false);
  };
  const field = (key: keyof EnergyInput, label: string, type = 'text') => (
    <Field key={key} name={`energy-${key}`} label={t(label)}>
      <input
        id={`energy-${key}`}
        type={type}
        required
        value={input[key]}
        onChange={(e) =>
          change(key, (type === 'number' ? Number(e.target.value) : e.target.value) as never)
        }
      />
    </Field>
  );
  return (
    <>
      <EnergyEvidence
        artifacts={artifacts}
        catalog={catalog.data ?? null}
        onSaved={async (e) => {
          setEvidenceId(e.id);
          await Promise.all([catalog.refetch(), refresh()]);
        }}
      />
      <Panel>
        <h2>{t('Pregledani vir energije')}</h2>
        <ErrorNotice error={catalog.error ?? datasets.find((q) => q.error)?.error} />
        <Field name="energy-evidence" label={t('Dokazilo za energijo in faktor')}>
          <select
            id="energy-evidence"
            value={evidenceId}
            onChange={(e) => {
              setEvidenceId(e.target.value);
              setAck(false);
            }}
          >
            <option value="">{t('Izberi shranjeno dokazilo')}</option>
            {catalog.data?.payload.evidence.map((e) => (
              <option key={e.id} value={e.id}>
                {e.supported_claim}
              </option>
            ))}
          </select>
        </Field>
        {evidence && artifact && (
          <>
            <p>{evidence.source_text}</p>
            <Hash value={evidence.source_content_hash} />
            <SubjectReview
              key={evidence.id}
              subject={evidence}
              type="evidence_anchor"
              scope="evidence_anchor"
              fields={['/locator', '/source_text', '/supported_claim']}
              dependencies={{ definition: 'Evidence', records: [], artifacts: [artifact] }}
            />
          </>
        )}
      </Panel>
      <Panel>
        <h2>{t('Dobavljena elektrika in pravilnik B6')}</h2>
        <p>
          {t(
            'Vnesi absolutno dobavljeno elektriko za eno koledarsko leto. Obseg zajema navedeno storitev za celoten projekt; cone in sistemi s tem niso dodatno opredeljeni.',
          )}
        </p>
        <Notice>
          {t(
            'Faktor velja izrecno kot konstanten za izbrani interval. Kakovost in pravice vira ostanejo neopredeljene. Navedeni vplivi ne pomenijo celotnega življenjskega cikla ali normativne skladnosti. Simulator se ne izvede. Namen izvornega rezultata izberi ločeno od narave podatka. Izmerjen podatek, regulativni izkaz ali primerjalna referenca se ne spremeni samodejno v projektno napoved.',
          )}
        </Notice>
        <form
          onSubmit={(e) => {
            e.preventDefault();
            preview.mutate();
          }}
        >
          <fieldset disabled={publish.isPending}>
            <div className="form-grid">
              <Field name="energy-intervention" label={t('Vrsta posega energetskega konteksta')}>
                <select
                  id="energy-intervention"
                  required
                  value={contextInput.intervention}
                  onChange={(e) => {
                    setContextInput({
                      ...contextInput,
                      intervention: e.target.value as typeof contextInput.intervention,
                    });
                    setAck(false);
                  }}
                >
                  <option value="">{t('Izberi vrsto posega')}</option>
                  <option value="new">{t('Nova stavba')}</option>
                  <option value="existing">{t('Obstoječa stavba')}</option>
                  <option value="extension">{t('Prizidava')}</option>
                  <option value="refurbishment">{t('Prenova')}</option>
                </select>
              </Field>
              <Field
                name="energy-physical-boundary"
                label={t('Fizična meja energetskega konteksta')}
              >
                <input
                  id="energy-physical-boundary"
                  required
                  value={contextInput.boundary}
                  onChange={(e) => {
                    setContextInput({ ...contextInput, boundary: e.target.value });
                    setAck(false);
                  }}
                />
              </Field>
              <Field name="energy-context-rule" label={t('Pravilo obsega energetskega konteksta')}>
                <select
                  id="energy-context-rule"
                  required
                  value={contextInput.rule}
                  onChange={(e) => {
                    setContextInput({ ...contextInput, rule: e.target.value });
                    setAck(false);
                  }}
                >
                  <option value="">{t('Izberi pravilo iz profila')}</option>
                  {profile?.element_scope_rule_ids.map((rule) => (
                    <option key={rule} value={rule}>
                      {rule}
                    </option>
                  ))}
                </select>
              </Field>
              <Field name="energy-purpose" label={t('Namen izvornega energetskega rezultata')}>
                <select
                  id="energy-purpose"
                  required
                  value={input.purpose}
                  onChange={(e) => change('purpose', e.target.value as EnergyInput['purpose'])}
                >
                  <option value="">{t('Izberi namen iz vira')}</option>
                  {Object.entries(energyPurposeLabels).map(([value, label]) => (
                    <option key={value} value={value}>
                      {t(label)}
                    </option>
                  ))}
                </select>
              </Field>
              {field('name', 'Ime uvoženega energetskega modela')}
              {field('year', 'Koledarsko leto', 'number')}
              {field('total', 'Dobavljena elektrika [kWh]')}
              {field('factor', 'Faktor elektrike [kgCO₂e/kWh]')}
              {field('service', 'Storitev in fizični proces')}
              <Field name="energy-boundary" label={t('Energetska meja')}>
                <select
                  id="energy-boundary"
                  value={input.boundary}
                  onChange={(e) => change('boundary', e.target.value as EnergyInput['boundary'])}
                >
                  <option value="building_consumption">{t('Poraba stavbe')}</option>
                  <option value="delivered_to_system">{t('Dobavljeno sistemu')}</option>
                  <option value="grid_import">{t('Uvoz iz omrežja')}</option>
                </select>
              </Field>
              <Field name="energy-nature" label={t('Narava podatka')}>
                <select
                  id="energy-nature"
                  value={input.dataNature}
                  onChange={(e) =>
                    change('dataNature', e.target.value as EnergyInput['dataNature'])
                  }
                >
                  <option value="declared">{t('Deklarirano')}</option>
                  <option value="measured_document">{t('Izmerjeno v dokumentu')}</option>
                  <option value="modeled">{t('Modelirano')}</option>
                  <option value="assumed">{t('Predpostavljeno')}</option>
                </select>
              </Field>
              {field('geography', 'Geografsko območje faktorja')}
              {field('technology', 'Tehnologija faktorja')}
              {field('limitations', 'Omejitve, negotovosti in nepokriti vplivi')}
              <Field name="energy-report" label={t('Poročevalski obseg B6')}>
                <select
                  id="energy-report"
                  required
                  value={input.reportSetId}
                  onChange={(e) => change('reportSetId', e.target.value)}
                >
                  <option value="">{t('Izberi obseg iz profila')}</option>
                  {profile?.report_sets
                    .filter((r) => r.module_refs.some((m) => m.module_id === 'B6'))
                    .map((r) => (
                      <option key={r.report_set_id} value={r.report_set_id}>
                        {t(r.label)}
                      </option>
                    ))}
                </select>
              </Field>
            </div>
            <h3>{t('Izrecna razdelitev iste letne energije')}</h3>
            <p>
              {t(
                'Količini vpiši iz dokazila. Program preveri ohranitev vsote; ne deli porabe po trajanju intervalov.',
              )}
            </p>
            <div className="form-grid">
              {field('splitDate', 'Meja dveh intervalov [UTC]', 'date')}
              {field('first', 'Elektrika v prvem intervalu [kWh]')}
              {field('second', 'Elektrika v drugem intervalu [kWh]')}
              {field('reason', 'Razlog sprejema energije, modela in razdelitve')}
            </div>
            <p>
              {t('Metoda: ')}
              {profile?.allowed_methods[0]?.family} · {profile?.allowed_methods[0]?.edition}
              {t(
                '; enoti: kWh in kgCO₂e; izvoz energije brez kredita; manjkajoči faktor blokira račun.',
              )}
            </p>
            <Button disabled={!evidence || !artifact || !profile || preview.isPending}>
              {t('Preglej energetski vnos')}
            </Button>
          </fieldset>
        </form>
        <ErrorNotice error={preview.error} />
        {preview.data && (
          <div className="preview-result">
            <h3>{t('Podatki za izrecni sprejem')}</h3>
            <p>
              {preview.data.draft.delivered.quantity.state === 'known' &&
                preview.data.draft.delivered.quantity.value}{' '}
              {t('kWh; faktor')}{' '}
              {preview.data.draft.factor.value.state === 'known' &&
                preview.data.draft.factor.value.value}{' '}
              {t('kgCO₂e/kWh; razdelitev')}{' '}
              {preview.data.draft.allocation.branches
                .map((b) => (b.quantity.state === 'known' ? b.quantity.value : '?'))
                .join(' + ')}{' '}
              {t('kWh.')}
            </p>
            <p>
              {t('Namen vira: ')}
              {t(energyPurposeLabels[preview.data.draft.model.purpose])}
            </p>
            <p>
              {t('Dokazilo: ')}
              {preview.data.evidence.supported_claim}
            </p>
            <p>
              {t('Kontekst: ')}
              {t(project.location.label)}, {project.location.country};{' '}
              {project.functional_equivalent}; {contextInput.boundary}; {contextInput.intervention}
              {t('; pravilo ')}
              {contextInput.rule}
              {t('. Površina, zmogljivost, čas gradnje in oprema niso navedeni.')}
            </p>
            <label className="check-label">
              <input
                type="checkbox"
                checked={ack}
                disabled={publish.isPending || preview.data.signature !== signature}
                onChange={(e) => setAck(e.target.checked)}
              />
              {t(
                'Sprejemam navedeni faktor, model, interval, količine in točno razdelitev. Imam dovoljenji za urejanje in pregled.',
              )}
            </label>
            <JsonDetails
              value={preview.data.draft}
              title={t('Preberi točne revizije in dokazne vezave')}
            />
            <Button
              disabled={
                !ack ||
                publish.isPending ||
                !!policy ||
                preview.data.signature !== signature ||
                project.status !== 'active'
              }
              onClick={() => publish.mutate()}
            >
              {t('Sprejmi in shrani energetske vhode')}
            </Button>
          </div>
        )}
        {stage && <p role="status">{t(stage)}</p>}
        <ErrorNotice error={publish.error} />
        {publish.error && (
          <Notice tone="warning">
            {t(
              'Posamezni že shranjeni viri ostanejo shranjeni. Ponovitev istega sprejema uporabi iste revizije in potrdila; pravilnik je dokončan šele po uspešnem zadnjem koraku.',
            )}
          </Notice>
        )}
        {policy && (
          <>
            <p>
              {t('Pravilnik ')}
              {policy.id}
              {t(' je shranjen. Izračun še ni izveden.')}
            </p>
            <Link to={`/projects/${project.project_id}/results`}>
              {t('Nadaljuj na razširjeni izračun')}
            </Link>
          </>
        )}
      </Panel>
      <EnergyDemandAuthoring key={project.project_id} />
    </>
  );
}

function EnergyEvidence({
  artifacts,
  catalog,
  onSaved,
}: {
  artifacts: readonly Base.DatasetArtifactRef[];
  catalog: Extract<Base.RevisionedResource, { resource_type: 'manual_catalog' }> | null;
  onSaved(evidence: Base.Evidence): Promise<void>;
}) {
  useLocale();
  const { project, etag } = useProject(),
    { api, session } = useApp(),
    prepared = usePreparedIntent<{
      body: Base.ResourceWriteRequest;
      evidence: Base.Evidence;
      etag: string;
    }>();
  const [source, setSource] = useState(''),
    [text, setText] = useState(''),
    [claim, setClaim] = useState(''),
    [reason, setReason] = useState('');
  const save = useMutation({
    mutationFn: async () => {
      const artifact = artifacts.find((a) => a.artifact_id === source);
      if (!artifact) throw new Error('Izberi že sprejet izvirnik projekta.');
      const command = await prepared.prepare(
        { source, text, claim, reason, catalog: catalog?.content_hash, etag },
        async () => {
          const evidence: Base.Evidence = await hashRecord({
            id: crypto.randomUUID(),
            workspace_id: project.workspace_id,
            created_at: new Date().toISOString(),
            created_by: session.subject,
            source_document_id: artifact.artifact_id,
            source_content_hash: artifact.content_hash,
            locator: { kind: 'manual', author: session.subject, reason: claim },
            source_text: text,
            supported_claim: claim,
          });
          const body: Base.ResourceWriteRequest = {
            resource_type: 'manual_catalog',
            previous_revision: catalog ? ref(catalog) : null,
            payload: {
              ...(catalog?.payload ?? {
                products: [],
                declarations: [],
                impacts: [],
                evidence: [],
              }),
              evidence: [...(catalog?.payload.evidence ?? []), evidence],
            },
            reason,
          };
          validateContract('base', 'ResourceWriteRequest', body);
          return { body, evidence, etag };
        },
      );
      await api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: 'manual_catalog' },
        body: command.value.body,
        ifMatch: command.value.etag,
        idempotencyKey: command.key,
      });
      return command.value.evidence;
    },
    onSuccess: async (e) => {
      await onSaved(e);
      prepared.reset();
    },
  });
  return (
    <Panel>
      <h2>{t('Dokazilo o energiji')}</h2>
      <p>
        {t(
          'Izvirnik najprej naloži v pogledu Viri in dokazila. Za uporabo v razširjenem računu mora biti ta isti izvirnik že pripet osnovnemu računskemu posnetku.',
        )}
      </p>
      <form
        onSubmit={(e) => {
          e.preventDefault();
          save.mutate();
        }}
      >
        <Field name="energy-source" label={t('Sprejeti izvirnik energetskega podatka')}>
          <select
            id="energy-source"
            required
            value={source}
            onChange={(e) => setSource(e.target.value)}
          >
            <option value="">{t('Izberi izvirnik')}</option>
            {artifacts.map((a) => (
              <option key={a.artifact_id} value={a.artifact_id}>
                {a.artifact_id.slice(0, 8)} · {a.content_hash.slice(0, 12)}
              </option>
            ))}
          </select>
        </Field>
        <Field name="energy-source-text" label={t('Dobesedno besedilo o energiji in faktorju')}>
          <textarea
            id="energy-source-text"
            required
            value={text}
            onChange={(e) => setText(e.target.value)}
          />
        </Field>
        <Field name="energy-claim" label={t('Trditev, podprta z energetskim virom')}>
          <input
            id="energy-claim"
            required
            value={claim}
            onChange={(e) => setClaim(e.target.value)}
          />
        </Field>
        <Field name="energy-evidence-reason" label={t('Razlog zapisa energetskega dokazila')}>
          <input
            id="energy-evidence-reason"
            required
            value={reason}
            onChange={(e) => setReason(e.target.value)}
          />
        </Field>
        <ErrorNotice error={save.error} />
        <Button disabled={save.isPending || save.isSuccess || project.status !== 'active'}>
          {t('Shrani energetsko dokazilo')}
        </Button>
      </form>
      {save.isSuccess && (
        <p role="status">
          {t('Dokazilo je shranjeno. Spodaj izrecno preglej njegovo točno interpretacijo.')}
        </p>
      )}
    </Panel>
  );
}
