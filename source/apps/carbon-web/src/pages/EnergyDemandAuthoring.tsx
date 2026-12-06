import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, WholeLife } from '@building-carbon/contracts';
import { Link } from 'react-router';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useDatasets } from '../data';
import { ApiError, validateContract } from '../api/client';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  useIntentKey,
} from '../components/ui';
import { hashRecord, wholeLifeRecordHash } from '../domain/canonical';
import { energyPurposeLabels } from '../domain/energy';
import {
  buildEnergyDemandDraft,
  demandCarriers,
  efficiencyLabels,
  emptyDemandFinal,
  emptyDemandSupply,
  emptyEnergyDemand,
} from '../domain/energyDemand';
import type {
  DemandFactorInput,
  DemandFinalInput,
  DemandSupplyInput,
  EnergyDemandInput,
} from '../domain/energyDemand';
import { SubjectReview } from './Sources';

export function EnergyDemandAuthoring() {
  useLocale();
  const { project } = useProject(),
    { session } = useApp();
  return (
    <EnergyDemandFlow key={`${project.workspace_id}/${project.project_id}/${session.subject}`} />
  );
}

function EnergyDemandFlow() {
  useLocale();
  const { project, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient();
  const [open, setOpen] = useState(false),
    [input, setInput] = useState<EnergyDemandInput>(emptyEnergyDemand),
    [ack, setAck] = useState(false),
    [stage, setStage] = useState('');
  const intent = useIntentKey(),
    datasets = useDatasets(project);
  const commands = useRef(new Map<string, { body: WholeLife.ResourceWriteRequest; key: string }>());
  const policyCommand = useRef<{ body: WholeLife.PolicyWriteRequest; key: string } | null>(null);
  const scope = `${project.workspace_id}/${project.project_id}/${session.subject}`;
  const active = useRef(scope),
    running = useRef<AbortController | null>(null);
  active.current = scope;
  useEffect(() => () => running.current?.abort(), []);
  const catalog = useQuery({
    queryKey: ['demand-catalog', scope, project.id, project.content_hash],
    enabled: open,
    staleTime: 0,
    refetchOnMount: 'always',
    retry: false,
    queryFn: async ({ signal }) => {
      let value: Base.RevisionedResource;
      try {
        value = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            signal,
          })
        ).data;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
      if (
        value.resource_type !== 'manual_catalog' ||
        value.workspace_id !== project.workspace_id ||
        value.project_id !== project.project_id ||
        (await hashRecord(value)).content_hash !== value.content_hash
      )
        throw new Error('Dokazila ne ustrezajo točnemu katalogu in projektnemu obsegu.');
      const current = (await api.call('getProject', { path: { id: project.project_id }, signal }))
        .data;
      if (current.id !== project.id || current.content_hash !== project.content_hash)
        throw new Error('Projekt se je med branjem dokazil spremenil. Osveži projekt.');
      return value;
    },
  });
  const evidence = catalog.data?.payload.evidence ?? [],
    artifacts = datasets.flatMap((q) => q.data?.artifacts ?? []);
  const signature = JSON.stringify({
    scope,
    project: { id: project.id, hash: project.content_hash },
    profile: profile?.content_hash,
    catalog: catalog.data && { id: catalog.data.id, hash: catalog.data.content_hash },
    input,
  });
  const preview = useMutation({
    mutationFn: async () => {
      if (project.status !== 'active')
        throw new Error('Arhiviran projekt ne sprejema novih energetskih vhodov.');
      if (!profile || catalog.isFetching || catalog.error || !catalog.data)
        throw new Error('Najprej preberi točen katalog z dokazili in profil.');
      const draft = await buildEnergyDemandDraft(
        input,
        profile,
        project,
        evidence,
        session.subject,
      );
      if (
        draft.evidence.some(
          (e) =>
            !artifacts.some(
              (a) =>
                a.artifact_id === e.source_document_id && a.content_hash === e.source_content_hash,
            ),
        )
      )
        throw new Error(
          'Vsako izbrano dokazilo potrebuje dejanski pripeti izvirnik z istim hashom.',
        );
      return { draft, signature, submitted: structuredClone(input) };
    },
    onSuccess: () => {
      publish.reset();
      setAck(false);
      setStage('');
      commands.current.clear();
      policyCommand.current = null;
      intent.reset();
    },
  });
  const publish = useMutation({
    mutationFn: async () => {
      if (!preview.data || signature !== preview.data.signature || !ack)
        throw new Error('Preglej sveži predogled in izrecno potrdi vse vire in interpretacijo.');
      const d = preview.data.draft,
        projectId = project.project_id,
        submittedScope = scope,
        controller = new AbortController();
      running.current?.abort();
      running.current = controller;
      const guard = () => {
        controller.signal.throwIfAborted();
        if (active.current !== submittedScope)
          throw new Error(
            'Uporabnik ali projektni obseg se je zamenjal; nadaljnji koraki so preklicani.',
          );
      };
      const append = async (
        type: WholeLife.ExtensionResourceType,
        additions: Record<string, readonly unknown[]>,
        label: string,
      ) => {
        guard();
        setStage(label);
        let command = commands.current.get(type);
        if (!command) {
          const slot = (
            await api.call('getWholeLifeResourceSlot', {
              path: { project_id: projectId, resource_type: type },
              signal: controller.signal,
            })
          ).data;
          guard();
          const current = slot.current_revision
            ? (
                await api.call('getWholeLifeResourceRevision', {
                  path: { id: slot.current_revision.revision.id },
                  signal: controller.signal,
                })
              ).data
            : null;
          guard();
          if (
            current &&
            (current.resource_type !== type ||
              current.project_id !== projectId ||
              current.workspace_id !== project.workspace_id ||
              current.content_hash !== slot.current_revision?.revision.content_hash ||
              (await wholeLifeRecordHash(current)) !== current.content_hash)
          )
            throw new Error('Trenutni vir ne ustreza točnemu slotu in projektnemu obsegu.');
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
                  : type === 'systems_equipment'
                    ? {
                        systems: [],
                        equipment: [],
                        refrigerant_inventories: [],
                        refrigerant_movements: [],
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
          for (const [key, values] of Object.entries(additions)) {
            const previous = payload[key];
            if (!Array.isArray(previous)) throw new Error('Pripeti vir nima pričakovane zbirke.');
            payload[key] = [...previous, ...values];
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
        guard();
        return (
          await api.call('putWholeLifeResource', {
            path: { project_id: projectId, resource_type: type },
            body: command.body,
            ifMatch: command.body.expected_slot_etag,
            idempotencyKey: command.key,
            signal: controller.signal,
          })
        ).data;
      };
      await append(
        'project_context',
        { contexts: [d.context], factors: d.factors },
        'Shranjujem točni projektni kontekst in izrecne faktorje.',
      );
      await append(
        'systems_equipment',
        { systems: d.systems },
        'Shranjujem izrecno navedene sisteme in pogoje.',
      );
      await append(
        'operational_models',
        { models: [d.model], reviews: [d.modelReview] },
        'Shranjujem pregledano interpretacijo izvornega rezultata.',
      );
      await append(
        'operational_inputs',
        { demands: [d.demand], demand_conversions: [d.conversion], delivered: d.delivered },
        'Shranjujem nespremenjeno koristno potrebo in ločene končne tokove.',
      );
      guard();
      setStage('Shranjujem pravilnik obstoječega računskega postopka.');
      if (!policyCommand.current)
        policyCommand.current = { body: d.policy, key: intent.key(d.policy) };
      const command = policyCommand.current;
      const value = (
        await api.call('createWholeLifePolicy', {
          path: { project_id: projectId },
          body: command.body,
          idempotencyKey: command.key,
          signal: controller.signal,
        })
      ).data;
      guard();
      return value;
    },
    onSuccess: async () => {
      setStage('Koristna potreba, sistemi, končni tokovi in pravilnik so shranjeni.');
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['ext-slot', project.project_id] }),
        cache.invalidateQueries({ queryKey: ['policies', project.project_id] }),
      ]);
    },
  });
  const change = <K extends keyof EnergyDemandInput>(key: K, value: EnergyDemandInput[K]) => {
    setInput({ ...input, [key]: value });
    setAck(false);
  };
  const supply = <K extends keyof DemandSupplyInput>(
    i: number,
    key: K,
    value: DemandSupplyInput[K],
  ) =>
    change(
      'supplies',
      input.supplies.map((v, n) => (n === i ? { ...v, [key]: value } : v)),
    );
  const final = <K extends keyof DemandFinalInput>(i: number, key: K, value: DemandFinalInput[K]) =>
    change(
      'finals',
      input.finals.map((v, n) => (n === i ? { ...v, [key]: value } : v)),
    );
  const text = (
    name: string,
    label: string,
    value: string,
    onChange: (v: string) => void,
    type = 'text',
  ) => (
    <Field name={name} label={t(label)}>
      <input
        id={name}
        type={type}
        value={value}
        onChange={(e) => onChange(e.target.value)}
        required
      />
    </Field>
  );
  const choose = (
    name: string,
    label: string,
    value: string,
    onChange: (v: string) => void,
    options: readonly { id: string; label: string }[],
  ) => (
    <Field name={name} label={t(label)}>
      <select id={name} value={value} onChange={(e) => onChange(e.target.value)} required>
        <option value="">{t('Izrecno izberi')}</option>
        {options.map((v) => (
          <option key={v.id} value={v.id}>
            {t(v.label)}
          </option>
        ))}
      </select>
    </Field>
  );
  const evidenceOptions = evidence.map((e) => ({ id: e.id, label: e.supported_claim }));
  const natureOptions = [
    { id: 'declared', label: 'Naveden v dokumentu' },
    { id: 'measured_document', label: 'Dokumentirana meritev' },
    { id: 'modeled', label: 'Izračunan rezultat' },
    { id: 'assumed', label: 'Izrecna predpostavka' },
  ];
  const factorFields = (
    prefix: string,
    label: string,
    data: DemandFactorInput,
    update: (value: DemandFactorInput) => void,
  ) => (
    <fieldset>
      <legend>
        {t(label)}
        {t(' · faktor za 1 kWh končne energije')}
      </legend>
      {choose(
        prefix + '-nature',
        label + ' · narava faktorja',
        data.dataNature,
        (v) => update({ ...data, dataNature: v as DemandFactorInput['dataNature'] }),
        natureOptions,
      )}
      {text(
        prefix + '-start',
        label + ' · začetek obdobja faktorja',
        data.startDate,
        (v) => update({ ...data, startDate: v }),
        'date',
      )}
      {text(
        prefix + '-end',
        label + ' · konec obdobja faktorja (izključen)',
        data.endDate,
        (v) => update({ ...data, endDate: v }),
        'date',
      )}
      {choose(
        prefix + '-temporal',
        label + ' · časovna uporaba faktorja',
        data.temporalUse,
        (v) => update({ ...data, temporalUse: v as DemandFactorInput['temporalUse'] }),
        [
          {
            id: 'static_explicit',
            label: 'Vir izrecno dovoljuje statično uporabo v vnesenem energijskem intervalu',
          },
        ],
      )}
      {text(prefix + '-value', label + ' · faktor (kg CO₂e/kWh)', data.value, (v) =>
        update({ ...data, value: v }),
      )}
      {choose(
        prefix + '-evidence',
        label + ' · dokazilo za faktor',
        data.evidenceId,
        (v) => update({ ...data, evidenceId: v }),
        evidenceOptions,
      )}
      {text(prefix + '-geography', label + ' · geografija faktorja', data.geography, (v) =>
        update({ ...data, geography: v }),
      )}
      {text(prefix + '-technology', label + ' · tehnologija faktorja', data.technology, (v) =>
        update({ ...data, technology: v }),
      )}
      {text(
        prefix + '-processes',
        label + ' · meja procesov faktorja (ločeno z vejico)',
        data.processes,
        (v) => update({ ...data, processes: v }),
      )}
      {text(prefix + '-limitations', label + ' · omejitve faktorja', data.limitations, (v) =>
        update({ ...data, limitations: v }),
      )}
    </fieldset>
  );
  const carrierFields = (
    prefix: string,
    label: string,
    data: Pick<DemandSupplyInput, 'carrier' | 'basis'>,
    update: (carrier: DemandSupplyInput['carrier'], basis: DemandSupplyInput['basis']) => void,
  ) => (
    <>
      {choose(
        prefix + '-carrier',
        label + ' · nosilec končne energije',
        data.carrier,
        (v) => update(v as DemandSupplyInput['carrier'], ''),
        Object.values(demandCarriers).map((c) => ({ id: c.carrier_id, label: c.label })),
      )}
      {choose(
        prefix + '-basis',
        label + ' · energijska osnova',
        data.basis,
        (v) => update(data.carrier, v as DemandSupplyInput['basis']),
        (data.carrier ? demandCarriers[data.carrier].permitted_energy_bases : []).map((id) => ({
          id,
          label:
            id === 'electricity_delivered'
              ? 'Dobavljena elektrika'
              : id === 'LHV'
                ? 'Spodnja kurilnost (LHV)'
                : 'Zgornja kurilnost (HHV)',
        })),
      )}
    </>
  );
  const pending = preview.isPending || publish.isPending,
    prepared = preview.data?.signature === signature;
  const usedIds = new Set([
    input.evidenceId,
    ...input.supplies.flatMap((s) => [s.efficiencyEvidenceId, s.factor.evidenceId]),
    ...input.finals.flatMap((s) => [s.evidenceId, s.factor.evidenceId]),
  ]);
  return (
    <Panel>
      <details open={open} onToggle={(e) => setOpen(e.currentTarget.open)}>
        <summary>{t('Koristna potreba in ločena končna energija')}</summary>
        <h2>{t('Izvorna koristna potreba')}</h2>
        <p>
          {t(
            'Vnesi koristno potrebo za izrecni interval. Datumi so v UTC, konec intervala je izključen. Delež se deli s pregledanim sezonskim izkoristkom samo enkrat. Že končno energijo, na primer razsvetljavo, vnesi ločeno; izkoristek se nanjo ne uporabi.',
          )}
        </p>
        <ErrorNotice error={catalog.error ?? datasets.find((q) => q.error)?.error} />
        <form
          onSubmit={(e) => {
            e.preventDefault();
            preview.mutate();
          }}
        >
          <fieldset disabled={pending || project.status !== 'active'}>
            <legend>{t('Vir, pomen in fizični obseg')}</legend>
            {text('demand-name', 'Potreba · ime vira', input.name, (v) => change('name', v))}
            {choose(
              'demand-purpose',
              'Potreba · namen vira',
              input.purpose,
              (v) => change('purpose', v as EnergyDemandInput['purpose']),
              Object.entries(energyPurposeLabels).map(([id, label]) => ({ id, label })),
            )}
            {choose(
              'demand-nature',
              'Potreba · narava izvornega podatka',
              input.dataNature,
              (v) => change('dataNature', v as EnergyDemandInput['dataNature']),
              natureOptions,
            )}
            {choose(
              'demand-source',
              'Potreba · izvirno dokazilo',
              input.evidenceId,
              (v) => change('evidenceId', v),
              evidenceOptions,
            )}
            {text('demand-service', 'Potreba · fizična storitev', input.service, (v) =>
              change('service', v),
            )}
            {text(
              'demand-quantity',
              'Potreba · koristna energija v intervalu (kWh)',
              input.quantity,
              (v) => change('quantity', v),
            )}
            {text(
              'demand-start',
              'Potreba · začetek intervala',
              input.startDate,
              (v) => change('startDate', v),
              'date',
            )}
            {text(
              'demand-end',
              'Potreba · konec intervala (izključen)',
              input.endDate,
              (v) => change('endDate', v),
              'date',
            )}
            {choose(
              'demand-boundary',
              'Potreba · meja končne energije',
              input.boundary,
              (v) => change('boundary', v as EnergyDemandInput['boundary']),
              [
                { id: 'building_consumption', label: 'Poraba v stavbi' },
                { id: 'delivered_to_system', label: 'Dobavljeno sistemu' },
                { id: 'grid_import', label: 'Prevzem iz omrežja' },
              ],
            )}
            {choose(
              'demand-intervention',
              'Potreba · vrsta posega',
              input.intervention,
              (v) => change('intervention', v as EnergyDemandInput['intervention']),
              ['new', 'existing', 'extension', 'refurbishment'].map((id) => ({
                id,
                label:
                  id === 'new'
                    ? 'Novogradnja'
                    : id === 'existing'
                      ? 'Obstoječe stanje'
                      : id === 'extension'
                        ? 'Prizidava'
                        : 'Prenova',
              })),
            )}
            {text(
              'demand-physical-boundary',
              'Potreba · izrecni fizični obseg',
              input.physicalBoundary,
              (v) => change('physicalBoundary', v),
            )}
            {choose(
              'demand-scope-rule',
              'Potreba · pravilo obsega iz profila',
              input.contextRule,
              (v) => change('contextRule', v),
              profile?.element_scope_rule_ids.map((id) => ({ id, label: id })) ?? [],
            )}
            {choose(
              'demand-report',
              'Potreba · poročevalski obseg B6',
              input.reportSetId,
              (v) => change('reportSetId', v),
              profile?.report_sets
                .filter((r) => r.module_refs.some((m) => m.module_id === 'B6'))
                .map((r) => ({ id: r.report_set_id, label: r.label })) ?? [],
            )}
            {choose(
              'demand-method',
              'Potreba · metoda vpliva',
              input.methodId,
              (v) => change('methodId', v),
              profile?.allowed_methods.map((m) => ({
                id: m.method_revision_id,
                label: `${m.family} · ${m.edition}`,
              })) ?? [],
            )}
            {text(
              'demand-limitations',
              'Potreba · omejitve in nepokriti procesi',
              input.limitations,
              (v) => change('limitations', v),
            )}
            {text(
              'demand-reason',
              'Potreba · razlog in obseg izrecnega pregleda',
              input.reason,
              (v) => change('reason', v),
            )}
          </fieldset>
          {input.supplies.map((s, i) => {
            const prefix = `demand-supply-${i}`,
              label = `Oskrba ${i + 1}`;
            return (
              <fieldset key={i} disabled={pending || project.status !== 'active'}>
                <legend>
                  {t(label)}
                  {t(' · pretvorba koristne potrebe')}
                </legend>
                {choose(
                  prefix + '-nature',
                  label + ' · narava sistemskih podatkov',
                  s.dataNature,
                  (v) => supply(i, 'dataNature', v as DemandSupplyInput['dataNature']),
                  natureOptions,
                )}
                {text(prefix + '-name', label + ' · ime sistema iz vira', s.name, (v) =>
                  supply(i, 'name', v),
                )}
                {text(prefix + '-share', label + ' · delež koristne potrebe (0–1)', s.share, (v) =>
                  supply(i, 'share', v),
                )}
                {carrierFields(prefix, label, s, (carrier, basis) =>
                  change(
                    'supplies',
                    input.supplies.map((row, n) => (n === i ? { ...row, carrier, basis } : row)),
                  ),
                )}
                {choose(
                  prefix + '-efficiency-kind',
                  label + ' · pomen sezonske učinkovitosti',
                  s.efficiencyKind,
                  (v) => supply(i, 'efficiencyKind', v as DemandSupplyInput['efficiencyKind']),
                  Object.entries(efficiencyLabels).map(([id, label]) => ({ id, label })),
                )}
                {text(
                  prefix + '-efficiency',
                  label + ' · sezonska učinkovitost (brez enote)',
                  s.efficiency,
                  (v) => supply(i, 'efficiency', v),
                )}
                {choose(
                  prefix + '-efficiency-evidence',
                  label + ' · dokazilo za učinkovitost',
                  s.efficiencyEvidenceId,
                  (v) => supply(i, 'efficiencyEvidenceId', v),
                  evidenceOptions,
                )}
                {text(
                  prefix + '-test',
                  label + ' · metoda določitve učinkovitosti',
                  s.testMethod,
                  (v) => supply(i, 'testMethod', v),
                )}
                {text(
                  prefix + '-conditions',
                  label + ' · referenčni pogoji učinkovitosti',
                  s.conditions,
                  (v) => supply(i, 'conditions', v),
                )}
                {choose(
                  prefix + '-included',
                  label + ' · že vključene izgube in pomožni procesi',
                  s.included,
                  (v) => supply(i, 'included', v as DemandSupplyInput['included']),
                  [
                    { id: 'none', label: 'Vir izrecno ne vključuje dodatnih procesov' },
                    { id: 'listed', label: 'Vir navaja vključene procese' },
                  ],
                )}
                {s.included === 'listed' &&
                  text(
                    prefix + '-included-processes',
                    label + ' · vključeni procesi (ločeno z vejico)',
                    s.includedProcesses,
                    (v) => supply(i, 'includedProcesses', v),
                  )}
                {text(
                  prefix + '-control',
                  label + ' · krmiljenje in meje sistema',
                  s.control,
                  (v) => supply(i, 'control', v),
                )}
                {factorFields(prefix + '-factor', label, s.factor, (factor) =>
                  supply(i, 'factor', factor),
                )}
                {input.supplies.length > 1 && (
                  <Button
                    type="button"
                    variant="outline"
                    onClick={() => {
                      change(
                        'supplies',
                        input.supplies.filter((_, n) => n !== i),
                      );
                      setInput((v) => ({
                        ...v,
                        finals: v.finals.map((f) => ({ ...f, system: '' })),
                      }));
                    }}
                  >
                    {t('Odstrani oskrbo ')}
                    {i + 1}
                  </Button>
                )}
              </fieldset>
            );
          })}
          <Button
            type="button"
            variant="outline"
            disabled={pending || input.supplies.length >= 8}
            onClick={() => change('supplies', [...input.supplies, emptyDemandSupply()])}
          >
            {t('Dodaj oskrbni sistem')}
          </Button>
          {input.finals.map((s, i) => {
            const prefix = `demand-final-${i}`,
              label = `Končna poraba ${i + 1}`;
            return (
              <fieldset key={i} disabled={pending || project.status !== 'active'}>
                <legend>
                  {t(label)}
                  {t(' · brez pretvorbe iz koristne potrebe')}
                </legend>
                {choose(
                  prefix + '-nature',
                  label + ' · narava končne porabe',
                  s.dataNature,
                  (v) => final(i, 'dataNature', v as DemandFinalInput['dataNature']),
                  natureOptions,
                )}
                {text(prefix + '-name', label + ' · ime vira', s.name, (v) => final(i, 'name', v))}
                {text(prefix + '-service', label + ' · fizična storitev', s.service, (v) =>
                  final(i, 'service', v),
                )}
                {text(
                  prefix + '-quantity',
                  label + ' · končna energija v intervalu (kWh)',
                  s.quantity,
                  (v) => final(i, 'quantity', v),
                )}
                {text(
                  prefix + '-start',
                  label + ' · začetek intervala',
                  s.startDate,
                  (v) => final(i, 'startDate', v),
                  'date',
                )}
                {text(
                  prefix + '-end',
                  label + ' · konec intervala (izključen)',
                  s.endDate,
                  (v) => final(i, 'endDate', v),
                  'date',
                )}
                {choose(
                  prefix + '-source',
                  label + ' · izvirno dokazilo',
                  s.evidenceId,
                  (v) => final(i, 'evidenceId', v),
                  evidenceOptions,
                )}
                {choose(
                  prefix + '-system',
                  label + ' · dejanski sistem iz vira',
                  s.system,
                  (v) => final(i, 'system', v),
                  [
                    { id: 'own', label: 'Ločen samostojni sistem' },
                    ...input.supplies.map((v, n) => ({
                      id: `supply:${n}`,
                      label: `Isti sistem kot oskrba ${n + 1}: ${v.name || 'ime še ni navedeno'}`,
                    })),
                  ],
                )}
                {s.system === 'own' &&
                  text(prefix + '-control', label + ' · opis ločenega sistema', s.control, (v) =>
                    final(i, 'control', v),
                  )}
                {carrierFields(prefix, label, s, (carrier, basis) =>
                  change(
                    'finals',
                    input.finals.map((row, n) => (n === i ? { ...row, carrier, basis } : row)),
                  ),
                )}
                {factorFields(prefix + '-factor', label, s.factor, (factor) =>
                  final(i, 'factor', factor),
                )}
                <Button
                  type="button"
                  variant="outline"
                  onClick={() =>
                    change(
                      'finals',
                      input.finals.filter((_, n) => n !== i),
                    )
                  }
                >
                  {t('Odstrani končno porabo ')}
                  {i + 1}
                </Button>
              </fieldset>
            );
          })}
          <Button
            type="button"
            variant="outline"
            disabled={pending || input.finals.length >= 8}
            onClick={() => change('finals', [...input.finals, emptyDemandFinal()])}
          >
            {t('Dodaj ločeno končno porabo')}
          </Button>
          <p>
            {t(
              'Vsako izvorno dokazilo preglej spodaj. Točkovni COP se ne preimenuje v SCOP. Nazivna moč ne postane letna poraba. Dodatni tok z isto storitvijo, sistemom in prekrivajočim intervalom mora zavrniti račun.',
            )}
          </p>
          <ErrorNotice error={preview.error} />
          <Button
            disabled={
              pending ||
              !profile ||
              catalog.isFetching ||
              !!catalog.error ||
              !catalog.data ||
              project.status !== 'active'
            }
          >
            {t('Pripravi predogled koristne potrebe')}
          </Button>
        </form>
        {evidence
          .filter((e) => usedIds.has(e.id))
          .map((e) => {
            const artifact = artifacts.find(
              (a) =>
                a.artifact_id === e.source_document_id && a.content_hash === e.source_content_hash,
            );
            return artifact ? (
              <div key={e.id}>
                <h3>{e.supported_claim}</h3>
                <p>{e.source_text}</p>
                <Hash value={e.source_content_hash} />
                <SubjectReview
                  subject={e}
                  type="evidence_anchor"
                  scope="evidence_anchor"
                  fields={['/locator', '/source_text', '/supported_claim']}
                  dependencies={{ definition: 'Evidence', records: [], artifacts: [artifact] }}
                />
              </div>
            ) : (
              <Notice key={e.id}>{t('Izvirnik dokazila ni pripet ali nima istega hasha.')}</Notice>
            );
          })}
        {preview.data && (
          <>
            {!prepared && (
              <Notice>
                {t('Predogled je zastarel; pripravi nov predogled trenutnih podatkov.')}
              </Notice>
            )}
            <h3>
              {t('Predogled · izvirna potreba ostane')}{' '}
              {preview.data.draft.demand.quantity.state === 'known'
                ? preview.data.draft.demand.quantity.value
                : '?'}{' '}
              {t('kWh')}
            </h3>
            <p>
              {preview.data.submitted.startDate}–{preview.data.submitted.endDate}
              {t(', izključen konec. Vrednosti niso pomnožene z referenčno dobo projekta.')}
            </p>
            <ul>
              {preview.data.draft.supplyResults.map((v, n) => (
                <li key={v.systemId}>
                  {v.name}: {preview.data.submitted.quantity} × {v.share} ÷ {v.efficiency} ={' '}
                  {v.quantity}
                  {t(' kWh · ')}
                  {preview.data.submitted.supplies[n].carrier} ·{' '}
                  {preview.data.submitted.supplies[n].basis}
                </li>
              ))}
              {preview.data.draft.delivered
                .filter((v) => v.source_kind === 'imported_delivered')
                .map((v) => (
                  <li key={v.id}>
                    {v.coverage.service_id}: {v.quantity.state === 'known' ? v.quantity.value : '?'}{' '}
                    {t('kWh končne energije brez sezonske pretvorbe.')}
                  </li>
                ))}
            </ul>
            <Notice>
              {t(
                'To je predogled vhodov. Shranjevanje potrebuje tvoj izrecni pregled; strežnik preveri izvirnike, preglede, vezave in aritmetiko. Rezultat ostane omejen na izbrane procese B6.',
              )}
            </Notice>
            <label className="check-label">
              <input
                type="checkbox"
                checked={ack}
                disabled={!prepared || pending}
                onChange={(e) => setAck(e.target.checked)}
              />
              {t(
                'Pregledal sem izvirnike, koristno potrebo, sezonske pogoje, deleže, ločeno končno porabo in vsak faktor; izrecno sprejemam to interpretacijo.',
              )}
            </label>
            <ErrorNotice error={publish.error} />
            {publish.error && (
              <Notice>
                {t(
                  'Posamezni že shranjeni koraki ostanejo shranjeni. Ročna ponovitev uporabi iste ukaze in ključe; konflikt se ne popravi s tihim združevanjem.',
                )}
              </Notice>
            )}
            <Button
              disabled={
                !prepared || !ack || pending || publish.isSuccess || project.status !== 'active'
              }
              onClick={() => publish.mutate()}
            >
              {t('Shrani pregledano koristno potrebo in končne tokove')}
            </Button>
            {stage && <p role="status">{t(stage)}</p>}
            {publish.data && (
              <p>
                {t('Pravilnik je shranjen.')}{' '}
                <Link to={`/projects/${project.project_id}/results`}>{t('Odpri izračun')}</Link>
                {t(' in izrecno izberi končne energijske tokove za B6.')}
              </p>
            )}
            <JsonDetails
              value={preview.data.draft}
              title={t('Podrobna dokazila in pripravljeni zapisi')}
            />
          </>
        )}
      </details>
    </Panel>
  );
}
