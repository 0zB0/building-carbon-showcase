import { t, useLocale, getLocale } from '../i18n';
import { useState } from 'react';
import { Link } from 'react-router';
import { useMutation, useQueryClient } from '@tanstack/react-query';
import type { Base, PhysicalRt, Ui } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useCoreScenarios, useHistory } from '../data';
import { DataTable } from '../components/DataTable';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  usePreparedIntent,
} from '../components/ui';
import { canonicalBase, hashRecord } from '../domain/canonical';
import { ref } from '../domain/inventory';
import {
  physicalFactorLabel,
  physicalMaterialLabel,
  readPhysicalInputContext,
} from '../domain/physicalInputs';
import type { PhysicalInputContext } from '../domain/physicalInputs';
import {
  physicalBinding,
  physicalEventLabels,
  physicalOverrideWrite,
  physicalPreviewRequest,
  physicalPurposeLabels,
  physicalResource,
  physicalSourceKey,
  readPhysicalChoices,
  samePhysicalPin,
  verifyPhysicalPreview,
} from '../domain/physicalChanges';
import type { PhysicalResourceType } from '../domain/physicalChanges';
import { PhysicalEvidenceSelect } from './PhysicalInputs';

type Opened = {
  context: PhysicalInputContext;
  parent: Ui.ScenarioSummary;
  previousResources: Base.RevisionedResource[];
};
type Inspected = {
  index: PhysicalRt.PhysicalPreviewIndex;
  flows: PhysicalRt.PhysicalFlowChoice[];
  lines: PhysicalRt.PhysicalSourceLineChoice[];
};
const sourceDescription = (line: Base.CalculationLine) =>
  `${line.reporting_module_id} · ${line.activity.value} ${line.activity.unit.unit_id} · leto ${line.event_time_years} · ${line.result_kgco2e} kgCO₂e`;
const names: Record<PhysicalResourceType, string> = {
  transport_plan: 'Prevoz',
  lifecycle_plan: 'Življenjski načrt in poti',
  energy_inputs: 'Letna energija BASE',
};
export function PhysicalChanges() {
  useLocale();
  const { project, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient();
  const scenarios = useCoreScenarios(project.project_id),
    history = useHistory(project.project_id, 'calculations');
  const [parentId, setParentId] = useState(''),
    [snapshotId, setSnapshotId] = useState(''),
    [opened, setOpened] = useState<Opened | null>(null),
    [selectedTypes, setSelectedTypes] = useState<PhysicalResourceType[]>([]),
    [materialId, setMaterialId] = useState(''),
    [reason, setReason] = useState(''),
    [sourceKey, setSourceKey] = useState(''),
    [flowIds, setFlowIds] = useState<string[]>([]),
    [evidenceIds, setEvidenceIds] = useState<string[]>([]),
    [overrideReason, setOverrideReason] = useState(''),
    [mode, setMode] = useState<'' | Base.ProcessOverride['mode']>(''),
    [ack, setAck] = useState(false),
    [witnesses, setWitnesses] = useState<Record<string, string>>({});
  const previewIntent = usePreparedIntent<Base.ChangePreviewRequest>(),
    overrideIntent = usePreparedIntent<PhysicalRt.PhysicalLifecycleResourceWrite>(),
    commitIntent = usePreparedIntent<Base.ScenarioCreateRequest>();
  const open = useMutation({
    mutationFn: async (): Promise<Opened> => {
      const parent = scenarios.data?.items.find((s) => s.id === parentId),
        snapshot = history.data?.items.find((s) => s.id === snapshotId && s.namespace === 'base');
      if (
        !parent?.current_head ||
        !snapshot ||
        !profile ||
        !snapshot.related_scenario_revision_ref ||
        !samePhysicalPin(snapshot.related_scenario_revision_ref, ref(parent))
      )
        throw new Error(
          'Izberi trenutno izhodiščno revizijo in njen dejanski objavljeni osnovni izračun.',
        );
      const [{ context }, previousResources] = await Promise.all([
        readPhysicalInputContext(api, project.project_id, profile, snapshot, session.subject),
        Promise.all(
          parent.resource_revision_refs.map(async (pin) => {
            const resource = (
              await api.call('getProjectResource', {
                path: { id: project.project_id, resource_type: pin.resource_type },
                query: { revision_id: pin.revision.id },
              })
            ).data;
            if (
              resource.resource_type !== pin.resource_type ||
              resource.project_id !== project.project_id ||
              !samePhysicalPin(ref(resource), pin.revision) ||
              (await hashRecord(resource)).content_hash !== resource.content_hash
            )
              throw new Error('Prejšnji fizični vir se ne ujema s točno scenarijsko revizijo.');
            return resource;
          }),
        ),
      ]);
      if (!samePhysicalPin(context.source.snapshot.scenario_revision, ref(parent)))
        throw new Error('Izvorni izračun ne pripada izbranemu scenariju.');
      return { context, parent: structuredClone(parent), previousResources };
    },
    onSuccess: (value) => {
      setOpened(value);
      preview.reset();
      inspect.reset();
      override.reset();
      commit.reset();
      previewIntent.reset();
      overrideIntent.reset();
      commitIntent.reset();
      setSourceKey('');
      setFlowIds([]);
      setEvidenceIds([]);
      setMode('');
      setAck(false);
      setWitnesses({});
    },
  });
  const preview = useMutation({
    mutationFn: async () => {
      if (!opened) throw new Error('Odpri pripete fizične vhode alternative.');
      const { context, parent, previousResources } = opened;
      const command = await previewIntent.prepare(
        {
          types: selectedTypes,
          materialId,
          reason,
          parent: parent.content_hash,
          project: context.project.content_hash,
        },
        async () =>
          physicalPreviewRequest(
            {
              project: context.project,
              profile: context.profile,
              parent,
              resources: context.resources,
              previousResources,
            },
            selectedTypes,
            context.source.materials.find((m) => m.id === materialId) ?? null,
            reason,
          ),
      );
      return verifyPhysicalPreview(
        (
          await api.call('previewScenarioChange', {
            path: { id: parent.scenario_id },
            body: command.value,
            ifMatch: parent.content_hash,
            idempotencyKey: command.key,
          })
        ).data,
        command.value,
        context.project,
      );
    },
    onSuccess: () => {
      inspect.reset();
      override.reset();
      commit.reset();
      setSourceKey('');
      setFlowIds([]);
      setMode('');
      setAck(false);
      setWitnesses({});
    },
  });
  const inspect = useMutation({
    mutationFn: async (): Promise<Inspected> => {
      if (!preview.data || !opened) throw new Error('Najprej pripravi točen fizični predogled.');
      const [flows, lines] = await Promise.all([
        readPhysicalChoices(api, 'flow', preview.data, opened.context.profile),
        readPhysicalChoices(api, 'source_line', preview.data, opened.context.profile),
      ]);
      if (!samePhysicalPin(ref(flows.index), ref(lines.index)))
        throw new Error('Tokovi in izvorne vrstice ne pripadajo istemu indeksu.');
      return { index: flows.index, flows: flows.items, lines: lines.items };
    },
  });
  const source = inspect.data?.lines.find((s) => physicalSourceKey(s) === sourceKey);
  const override = useMutation({
    mutationFn: async () => {
      if (
        !opened ||
        !preview.data ||
        !inspect.data ||
        !source ||
        !ack ||
        mode !== 'replace_whole_aggregate'
      )
        throw new Error(
          'Izrecno preglej točno izvorno vrstico, cele nadomestne tokove in dokazila.',
        );
      const { context } = opened,
        physical = inspect.data;
      const command = await overrideIntent.prepare(
        {
          sourceKey,
          flowIds,
          evidenceIds,
          overrideReason,
          witnesses,
          mode,
          project: context.project.content_hash,
          preview: preview.data.preview_hash,
        },
        async () =>
          physicalOverrideWrite(
            context,
            preview.data!,
            source,
            physical.flows.filter((f) => flowIds.includes(f.flow.id)),
            context.pool.evidence,
            evidenceIds,
            overrideReason,
            physical.lines.filter((l) => witnesses[l.line.id] === physicalSourceKey(l)),
            mode,
          ),
      );
      const resource = (
        await api.call('writePhysicalLifecycleResource', {
          path: { project_id: context.project.project_id },
          body: command.value,
          ifMatch: context.etag,
          idempotencyKey: command.key,
        })
      ).data;
      if (
        resource.resource_type !== 'lifecycle_plan' ||
        resource.project_id !== context.project.project_id ||
        (await hashRecord(resource)).content_hash !== resource.content_hash ||
        canonicalBase(resource.payload) !== canonicalBase(command.value.resource_write.payload)
      )
        throw new Error(
          'Shranjena nadomestitev ne vsebuje točnega celotnega življenjskega načrta.',
        );
      return resource;
    },
    onSuccess: async () => {
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['resources', project.project_id] }),
        cache.invalidateQueries({ queryKey: ['resource-edit', project.project_id] }),
      ]);
    },
  });
  const commit = useMutation({
    mutationFn: async () => {
      if (
        !opened ||
        !preview.data?.committable ||
        override.isSuccess ||
        Date.parse(preview.data.expires_at) <= Date.now()
      )
        throw new Error(
          'Potrebna sta nov nepretečen, popolnoma razrešen predogled in izrecen sprejem.',
        );
      const p = preview.data,
        parent = opened.parent;
      const command = await commitIntent.prepare({ preview: p.preview_hash }, async () => ({
        parent_revision_id: parent.id,
        baseline_revision_id: parent.baseline_revision?.id ?? parent.id,
        changes: p.changes,
        expected_preview_hash: p.preview_hash,
        reason: reason.trim(),
        base_project_revision: p.proposed_input_state.base_project_revision,
        resource_revision_refs: p.proposed_input_state.resource_revision_refs,
        dataset_revision_refs: p.proposed_input_state.dataset_revision_refs,
      }));
      const result = (
        await api.call('createScenarioRevision', {
          path: { id: opened.context.project.project_id },
          body: command.value,
          ifMatch: p.project_revision.content_hash,
          idempotencyKey: command.key,
        })
      ).data;
      if (
        result.scenario_revision.project_id !== project.project_id ||
        result.scenario_revision.committed_preview_hash !== p.preview_hash ||
        result.scenario_revision.parent_revision?.id !== parent.id ||
        (await hashRecord(result.scenario_revision)).content_hash !==
          result.scenario_revision.content_hash
      )
        throw new Error('Scenarijska revizija ni vezana na izrecno sprejeti fizični predogled.');
      return result;
    },
    onSuccess: () => {
      void scenarios.refetch();
    },
  });
  const editPreview = () => {
    preview.reset();
    inspect.reset();
    override.reset();
    commit.reset();
    setAck(false);
  };
  const lineLabel = (line: Base.CalculationLine) =>
    `${line.material_use_id && opened ? physicalMaterialLabel(opened.context, line.material_use_id) : 'Projektni proces'} · ${sourceDescription(line)}`;
  return (
    <Panel>
      <h2>{t('Fizična alternativa in nadomestitev procesa')}</h2>
      <p>
        {t('Najprej shrani fizične vhode na strani')}{' '}
        <Link to="../lifecycle">{t('Prevoz in življenjski scenarij')}</Link>
        {t(
          '. Nato primerjaj njihov dejanski novi obseg z izhodiščem; predogled ohrani točne izvorne in nadomestne tokove.',
        )}
      </p>
      {!opened && (
        <>
          <Field name="physical-change-parent" label={t('Izhodišče fizične alternative')}>
            <select
              id="physical-change-parent"
              value={parentId}
              disabled={open.isPending}
              onChange={(e) => {
                setParentId(e.target.value);
                setSnapshotId('');
              }}
            >
              <option value="">{t('Izberi trenutno scenarijsko revizijo')}</option>
              {scenarios.data?.items
                .filter((s) => s.current_head)
                .map((s) => (
                  <option key={s.id} value={s.id}>
                    {t('Revizija ')}
                    {s.version} · {s.content_hash.slice(0, 12)}
                  </option>
                ))}
            </select>
          </Field>
          {scenarios.data?.next_cursor && (
            <Button
              variant="outline"
              onClick={scenarios.loadNext}
              disabled={scenarios.isLoadingMore}
            >
              {t('Naloži naslednja izhodišča')}
            </Button>
          )}
          <Field name="physical-change-snapshot" label={t('Objavljeni izračun izhodišča')}>
            <select
              id="physical-change-snapshot"
              value={snapshotId}
              disabled={open.isPending}
              onChange={(e) => setSnapshotId(e.target.value)}
            >
              <option value="">{t('Izberi dejanski osnovni izračun')}</option>
              {history.data?.items
                .filter(
                  (s) =>
                    s.namespace === 'base' &&
                    s.kind === 'calculation' &&
                    s.related_scenario_revision_ref?.id === parentId,
                )
                .map((s) => (
                  <option key={s.id} value={s.id}>
                    {new Date(s.created_at).toLocaleString(getLocale())} ·{' '}
                    {s.content_hash.slice(0, 12)}
                  </option>
                ))}
            </select>
          </Field>
          {history.data?.next_cursor && (
            <Button variant="outline" onClick={history.loadNext} disabled={history.isLoadingMore}>
              {t('Naloži starejše izvorne izračune')}
            </Button>
          )}
          <Button
            disabled={
              !parentId || !snapshotId || !profile || open.isPending || project.status !== 'active'
            }
            onClick={() => open.mutate()}
          >
            {t('Odpri fizično alternativo s pripetimi vhodi')}
          </Button>
          <ErrorNotice error={open.error ?? scenarios.error ?? history.error} />
        </>
      )}
      {opened && (
        <section
          aria-label={t('Pripeta fizična alternativa')}
          aria-busy={
            open.isPending ||
            preview.isPending ||
            inspect.isPending ||
            override.isPending ||
            commit.isPending
          }
        >
          <fieldset
            disabled={
              open.isPending ||
              preview.isPending ||
              inspect.isPending ||
              override.isPending ||
              commit.isPending
            }
            style={{ border: 0, padding: 0, minWidth: 0 }}
          >
            <p>
              {t('Projekt ')}
              <Hash value={opened.context.project.content_hash} />
              {t(' · izhodišče')} <Hash value={opened.parent.content_hash} />
              {t(' · izračun')} <Hash value={opened.context.source.snapshot.result_hash} />
            </p>
            <Field name="physical-change-material" label={t('Prizadeta materialna uporaba')}>
              <select
                id="physical-change-material"
                value={materialId}
                onChange={(e) => {
                  setMaterialId(e.target.value);
                  editPreview();
                }}
              >
                <option value="">{t('Izberi fizično postavko')}</option>
                {opened.context.source.materials
                  .filter((m) => m.inclusion === 'included')
                  .map((m) => (
                    <option key={m.id} value={m.id}>
                      {physicalMaterialLabel(opened.context, m.id)}
                    </option>
                  ))}
              </select>
            </Field>
            <fieldset>
              <legend>{t('Izrecno prevzeti novi fizični vhodi')}</legend>
              {(['transport_plan', 'lifecycle_plan', 'energy_inputs'] as const).map((type) => {
                const before = physicalBinding(opened.previousResources, type),
                  after = physicalBinding(opened.context.resources, type),
                  changed = !!after && canonicalBase(before) !== canonicalBase(after);
                return (
                  <label key={type} className="check-label">
                    <input
                      type="checkbox"
                      checked={selectedTypes.includes(type)}
                      disabled={!changed}
                      onChange={(e) => {
                        setSelectedTypes(
                          e.target.checked
                            ? [...selectedTypes, type]
                            : selectedTypes.filter((t) => t !== type),
                        );
                        editPreview();
                      }}
                    />
                    {names[type]} ·{' '}
                    {changed
                      ? t('nova točna vsebina je na voljo')
                      : t('ni novega vezanega fizičnega stanja')}
                  </label>
                );
              })}
            </fieldset>
            <Field name="physical-change-reason" label={t('Razlog fizične alternative')}>
              <input
                id="physical-change-reason"
                value={reason}
                onChange={(e) => {
                  setReason(e.target.value);
                  editPreview();
                }}
              />
            </Field>
            <Button
              disabled={
                !selectedTypes.length || !reason.trim() || preview.isPending || override.isSuccess
              }
              onClick={() => preview.mutate()}
            >
              {t('Pripravi predogled fizične alternative')}
            </Button>
            <ErrorNotice error={preview.error} />
            {preview.data && (
              <>
                <h3>{t('Posledice fizične alternative')}</h3>
                {preview.data.required_reviews.map((r, i) => (
                  <Notice key={`r${i}`} tone="warning">
                    {t('Zahtevan pregled: ')}
                    {t(r.reason)}
                  </Notice>
                ))}
                {preview.data.unresolved_conditions.map((r, i) => (
                  <Notice key={`c${i}`} tone="warning">
                    {t(r.reason)}
                  </Notice>
                ))}
                <p>
                  {t('Predogled je')}{' '}
                  {preview.data.committable
                    ? t('pripravljen za ločen izrecni sprejem')
                    : t(
                        'blokiran; izvorni in izpeljani tokovi so lahko na voljo za pregled nadomestitve',
                      )}
                  . <Hash value={preview.data.preview_hash} />
                </p>
                <Button
                  variant="outline"
                  disabled={inspect.isPending || override.isSuccess}
                  onClick={() => inspect.mutate()}
                >
                  {t('Preveri vse izvorne vrstice in izpeljane tokove')}
                </Button>
                <ErrorNotice error={inspect.error} />
                {inspect.data && (
                  <section aria-label={t('Pregled cele nadomestitve procesa')}>
                    <h3>{t('Nadomestitev točnega celotnega prispevka')}</h3>
                    <Notice>
                      {t(
                        'Izvorna vrstica ostane zgodovinska. Nadomestitev zahteva dejanske nove tokove istega dogodka in obsega. Nerazčlenjenega agregata ni dovoljeno delno razdeliti ali pretvoriti v ničlo.',
                      )}
                    </Notice>
                    <DataTable
                      caption={t('Točne izvorne računske vrstice')}
                      data={inspect.data.lines}
                      minTableWidth={920}
                      columns={[
                        {
                          key: 'source',
                          title: 'Postavka in izvorni prispevek',
                          value: (s) => lineLabel(s.line),
                        },
                        {
                          key: 'report',
                          title: 'Poročevalski obseg',
                          value: (s) =>
                            opened.context.profile.report_sets.find(
                              (r) => r.report_set_id === s.line.report_set_id,
                            )?.label ?? s.line.report_set_id,
                        },
                        {
                          key: 'snapshot',
                          title: 'Pripeta priča',
                          value: (s) => s.snapshot_index_revision.content_hash,
                          render: (s) => <Hash value={s.snapshot_index_revision.content_hash} />,
                        },
                        {
                          key: 'select',
                          title: 'Izbor',
                          value: (s) => physicalSourceKey(s),
                          render: (s) => (
                            <label className="check-label">
                              <input
                                type="radio"
                                name="physical-old-line"
                                aria-label={t('Izberi izvor {0} · {1}', {
                                  0: sourceDescription(s.line),
                                  1: s.snapshot_index_revision.content_hash.slice(0, 8),
                                })}
                                checked={sourceKey === physicalSourceKey(s)}
                                onChange={() => {
                                  setSourceKey(physicalSourceKey(s));
                                  setFlowIds([]);
                                  setAck(false);
                                }}
                              />
                              {t('Izberi točno vrstico')}
                            </label>
                          ),
                        },
                      ]}
                    />
                    {source && (
                      <>
                        <p>
                          {t('Izbrani zgodovinski prispevek: ')}
                          <strong>{lineLabel(source.line)}</strong>
                          {t('. SHA vrstice ')}
                          <Hash value={source.line_revision.content_hash} />.
                        </p>
                        <Field name="physical-override-mode" label={t('Obseg nadomestitve')}>
                          <select
                            id="physical-override-mode"
                            value={mode}
                            onChange={(e) => {
                              setMode(e.target.value as typeof mode);
                              setAck(false);
                            }}
                          >
                            <option value="">{t('Izrecno izberi način')}</option>
                            <option value="replace_whole_aggregate">
                              {t('Zamenjaj celotni točni agregat')}
                            </option>
                            <option value="replace_explicit_components" disabled>
                              {t('Delna zamenjava – vir nima dokazane razčlenitve komponent')}
                            </option>
                          </select>
                        </Field>
                        <DataTable
                          caption={t('Dejanski nadomestni fizični tokovi')}
                          data={inspect.data.flows}
                          minTableWidth={900}
                          columns={[
                            {
                              key: 'activity',
                              title: 'Aktivnost',
                              value: (f) =>
                                `${physicalPurposeLabels[f.flow.purpose]} · ${f.flow.activity.value} ${f.flow.activity.unit.unit_id}`,
                            },
                            {
                              key: 'event',
                              title: 'Dogodek',
                              value: (f) =>
                                `${physicalEventLabels[f.event.event_type]} · leto ${f.event.time_years} · delež ${f.event.affected_fraction}`,
                            },
                            {
                              key: 'report',
                              title: 'Poročanje',
                              value: (f) =>
                                f.report_set_ids
                                  .map(
                                    (id) =>
                                      opened.context.profile.report_sets.find(
                                        (r) => r.report_set_id === id,
                                      )?.label ?? id,
                                  )
                                  .join(', '),
                            },
                            {
                              key: 'factors',
                              title: 'Pripeti faktorji in izvorni moduli',
                              value: (f) =>
                                f.factor_observation_refs
                                  .map((pin) => {
                                    const factor = opened.context.pool.impacts.find((item) =>
                                      samePhysicalPin(ref(item), pin),
                                    );
                                    return factor
                                      ? physicalFactorLabel(opened.context.pool, factor)
                                      : `Nerazrešen pripeti faktor ${pin.content_hash.slice(0, 12)}`;
                                  })
                                  .join('; '),
                            },
                            {
                              key: 'select',
                              title: 'Izbor',
                              value: (f) => f.flow.id,
                              render: (f) => {
                                const allowed =
                                  f.flow.id !== source.flow.id &&
                                  f.flow.scope_id === source.flow.scope_id &&
                                  f.flow.event_id === source.flow.event_id &&
                                  f.report_set_ids.includes(source.line.report_set_id) &&
                                  f.factor_observation_refs.length > 0 &&
                                  f.factor_observation_refs.every((pin) =>
                                    opened.context.pool.impacts.some((item) =>
                                      samePhysicalPin(ref(item), pin),
                                    ),
                                  );
                                return (
                                  <label className="check-label">
                                    <input
                                      type="checkbox"
                                      aria-label={t('Nadomesti z {0} {1} {2} · {3}', {
                                        0: physicalPurposeLabels[f.flow.purpose],
                                        1: f.flow.activity.value,
                                        2: f.flow.activity.unit.unit_id,
                                        3: f.flow.content_hash.slice(0, 8),
                                      })}
                                      checked={flowIds.includes(f.flow.id)}
                                      disabled={!allowed}
                                      onChange={(e) => {
                                        setFlowIds(
                                          e.target.checked
                                            ? [...flowIds, f.flow.id]
                                            : flowIds.filter((id) => id !== f.flow.id),
                                        );
                                        setAck(false);
                                      }}
                                    />
                                    {allowed
                                      ? t('Izberi dejanski tok')
                                      : t('Drug dogodek, obseg ali izvorni tok')}
                                  </label>
                                );
                              },
                            },
                          ]}
                        />
                        {physicalResource(
                          opened.context,
                          'lifecycle_plan',
                        )?.payload.process_overrides.map((old) => (
                          <Field
                            key={old.source_contribution_id}
                            name={`physical-witness-${old.source_contribution_id}`}
                            label={t('Točna priča ohranjene prejšnje nadomestitve')}
                          >
                            <select
                              id={`physical-witness-${old.source_contribution_id}`}
                              value={witnesses[old.source_contribution_id] ?? ''}
                              onChange={(e) =>
                                setWitnesses({
                                  ...witnesses,
                                  [old.source_contribution_id]: e.target.value,
                                })
                              }
                            >
                              <option value="">
                                {t('Izrecno izberi izvorno pričo ohranjene nadomestitve')}
                              </option>
                              {inspect
                                .data!.lines.filter((l) => l.line.id === old.source_contribution_id)
                                .map((l) => (
                                  <option key={physicalSourceKey(l)} value={physicalSourceKey(l)}>
                                    {sourceDescription(l.line)} ·{' '}
                                    {l.snapshot_index_revision.content_hash.slice(0, 12)}
                                  </option>
                                ))}
                            </select>
                          </Field>
                        ))}
                        <PhysicalEvidenceSelect
                          id="physical-override-evidence"
                          evidence={opened.context.pool.evidence}
                          value={evidenceIds}
                          onChange={(ids) => {
                            setEvidenceIds(ids);
                            setAck(false);
                          }}
                        />
                        <Field
                          name="physical-override-reason"
                          label={t('Razlog celotne nadomestitve')}
                        >
                          <input
                            id="physical-override-reason"
                            value={overrideReason}
                            onChange={(e) => {
                              setOverrideReason(e.target.value);
                              setAck(false);
                            }}
                          />
                        </Field>
                        <label className="check-label">
                          <input
                            type="checkbox"
                            checked={ack}
                            onChange={(e) => setAck(e.target.checked)}
                          />
                          {t(
                            'Pregledal sem točno izvorno vrstico, nadomestne tokove in dokazila za celotno zamenjavo.',
                          )}
                        </label>
                        <ErrorNotice error={override.error} />
                        <Button
                          disabled={
                            !ack ||
                            mode !== 'replace_whole_aggregate' ||
                            !flowIds.length ||
                            !evidenceIds.length ||
                            !overrideReason.trim() ||
                            override.isPending ||
                            override.isSuccess ||
                            Date.parse(preview.data.expires_at) <= Date.now()
                          }
                          onClick={() => override.mutate()}
                        >
                          {t('Shrani celotno nadomestitev z izrecno izvorno pričo')}
                        </Button>
                      </>
                    )}
                  </section>
                )}
                {override.isSuccess && (
                  <Notice>
                    {t(
                      'Nova revizija življenjskega načrta je shranjena. Predogled je pripadal prejšnjemu projektu. Izrecno odpri novo stanje, označi tudi novi življenjski načrt in pripravi nov predogled; odobritev se ne prenese samodejno.',
                    )}
                  </Notice>
                )}
                <details className="technical">
                  <summary>{t('Tehnični pregled pripetih odvisnosti')}</summary>
                  <JsonDetails value={preview.data} />
                </details>
                <ErrorNotice error={commit.error} />
                <Button
                  disabled={
                    !preview.data.committable ||
                    override.isSuccess ||
                    Date.parse(preview.data.expires_at) <= Date.now() ||
                    commit.isPending ||
                    commit.isSuccess
                  }
                  onClick={() => commit.mutate()}
                >
                  {t('Sprejmi pregledano fizično alternativno vejo')}
                </Button>
                {commit.isSuccess && (
                  <p role="status">
                    {t('Fizična alternativa je shranjena.')}{' '}
                    <Link to="../results">{t('Izrecno zaženi njen izračun.')}</Link>
                  </p>
                )}
              </>
            )}
            <div className="button-row">
              <Button variant="outline" onClick={() => open.mutate()} disabled={open.isPending}>
                {t('Odpri novo trenutno stanje fizične alternative')}
              </Button>
              <Button
                variant="quiet"
                onClick={() => {
                  setOpened(null);
                  preview.reset();
                  inspect.reset();
                  override.reset();
                  commit.reset();
                }}
              >
                {t('Zapri fizično alternativo')}
              </Button>
            </div>
            <ErrorNotice error={open.error} />
          </fieldset>
        </section>
      )}
    </Panel>
  );
}
