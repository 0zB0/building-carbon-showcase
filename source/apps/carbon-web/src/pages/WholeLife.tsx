import { t, useLocale, getLocale } from '../i18n';
import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import { Link, useSearchParams } from 'react-router';
import { useMutation, useQueries, useQuery } from '@tanstack/react-query';
import type { Base, WholeLife } from '@building-carbon/contracts';
import { ApiError } from '../api/client';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useHistory } from '../data';
import { definitionSchema, fieldLabel, SchemaFields } from '../components/SchemaForm';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  JsonDetails,
  Notice,
  Panel,
  State,
  useIntentKey,
} from '../components/ui';
import { wholeLifeRecordHash, wholeLifeStateHash } from '../domain/canonical';
import { ref } from '../domain/inventory';
import { ImportIssues } from './Inventory';
import { allocationInterpretationHash, energyOnlyPlan, readPolicyBindings } from '../domain/energy';
import {
  baseMaterialPlanOwners,
  inventoryCoveragePlan,
  readInventoryPolicy,
} from '../domain/inventoryCompleteness';
import type { InventoryPolicy } from '../domain/inventoryCompleteness';
import { readPlanSources } from '../domain/planSources';
import { assertWholeLifePlanIntent, WholeLifePlanPreparation } from '../domain/wholeLifePlan';
import { waterCycleOptIn } from '../domain/waterCycles';
import { addPvNumericPlanOwners, pvNumericPlanOptions } from '../domain/pvNumericPlan';
import { pvNumericOptIn } from '../domain/pvNumeric';
import { addWaterPlanOwners, waterPlanOptions } from '../domain/waterPlan';
import {
  addDemandEnergyPlanOwners,
  demandEnergyOnlyPlan,
  demandPlanOptions,
} from '../domain/energyDemandPlan';

const types: readonly WholeLife.ExtensionResourceType[] = [
  'project_context',
  'operational_models',
  'systems_equipment',
  'operational_inputs',
  'lifecycle_inputs',
  'transport_inputs',
  'mapping_rules',
];
export function WholeLifeFlow() {
  useLocale();
  const { project, profile } = useProject(),
    { api } = useApp(),
    history = useHistory(project.project_id, 'calculations'),
    [, setSearch] = useSearchParams(),
    intent = useIntentKey();
  const [open, setOpen] = useState(false),
    [baseId, setBaseId] = useState(''),
    [policyId, setPolicyId] = useState(''),
    [parentId, setParentId] = useState(''),
    [reason, setReason] = useState(''),
    [selectedTypes, setSelectedTypes] = useState<WholeLife.ExtensionResourceType[]>([]),
    [scenarioId, setScenarioId] = useState(''),
    [planDraft, setPlanDraft] = useState<{ sourceKey: string; value: unknown }>(),
    [strictInventory, setStrictInventory] = useState(false),
    [wholeScope, setWholeScope] = useState(false),
    [selectedWaterIds, setSelectedWaterIds] = useState<string[]>([]),
    [selectedPvIds, setSelectedPvIds] = useState<string[]>([]),
    [selectedDemandIds, setSelectedDemandIds] = useState<string[]>([]),
    [demandReportSetId, setDemandReportSetId] = useState('');
  let inventoryPolicy: InventoryPolicy | null = null,
    inventoryPolicyError: unknown;
  try {
    inventoryPolicy = profile ? readInventoryPolicy(profile) : null;
  } catch (error) {
    inventoryPolicyError = error;
  }
  const preparation = useRef(new WholeLifePlanPreparation());
  useEffect(() => () => preparation.current.abort(), []);
  const capabilities = useQuery({
    queryKey: ['ext-capabilities'],
    enabled: open,
    queryFn: async ({ signal }) =>
      (await api.call('getWholeLifeInputCapabilities', { signal })).data,
  });
  const policies = useQuery({
    queryKey: ['policies', project.project_id],
    enabled: open,
    queryFn: async ({ signal }) =>
      (
        await api.call('listWholeLifePolicies', {
          path: { project_id: project.project_id },
          query: { limit: 200 },
          signal,
        })
      ).data,
  });
  const heads = useQuery({
    queryKey: ['ext-scenarios', project.project_id],
    enabled: open,
    queryFn: async ({ signal }) =>
      (
        await api.call('listWholeLifeScenarios', {
          path: { project_id: project.project_id },
          query: { limit: 200 },
          signal,
        })
      ).data,
  });
  const slots = useQueries({
    queries: types.map((resource_type) => ({
      queryKey: ['ext-slot', project.project_id, resource_type],
      enabled: open && !!capabilities.data?.resource_types.includes(resource_type),
      queryFn: async ({ signal }: { signal: AbortSignal }) =>
        (
          await api.call('getWholeLifeResourceSlot', {
            path: { project_id: project.project_id, resource_type },
            signal,
          })
        ).data,
    })),
  });
  const base = useQuery({
    queryKey: ['snapshot', 'base', baseId],
    enabled: !!baseId,
    queryFn: async ({ signal }) =>
      (await api.call('getCalculationSummary', { path: { id: baseId }, signal })).data,
  });
  const parentHead = heads.data?.items.find((h) => h.scenario_id === parentId);
  const preview = useMutation({
    mutationFn: async () => {
      const policy = policies.data?.items.find((p) => p.id === policyId);
      if (!base.data || !policy) throw new Error('Izberi točen osnovni račun in politiko.');
      const selected = slots.flatMap((q) =>
        q.data?.current_revision && selectedTypes.includes(q.data.resource_type)
          ? [q.data.current_revision]
          : [],
      );
      if (selected.length !== selectedTypes.length)
        throw new Error('Izbrani vir še nima shranjene revizije.');
      const state: WholeLife.ExtensionState = {
        base_pin: {
          scenario_revision_ref: base.data.scenario_revision,
          base_input_hash: base.data.input_hash,
          base_contract_version: '0.3.0',
        },
        policy_ref: ref(policy),
        resource_revision_refs: selected,
        state_hash: '',
      };
      const proposed = { ...state, state_hash: await wholeLifeStateHash(state) };
      const body: WholeLife.ExtensionChangePreviewRequest = {
        parent_revision_ref: parentHead?.current_revision ?? null,
        proposed_state: proposed,
        reason,
      };
      return (
        await api.call('previewWholeLifeInputChanges', {
          path: { project_id: project.project_id },
          body,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: () => intent.reset(),
  });
  const commit = useMutation({
    mutationFn: async () => {
      if (!preview.data) throw new Error('Najprej pripravi predogled.');
      const p = preview.data;
      const body: WholeLife.ExtensionCommitRequest = {
        expected_preview_hash: p.preview_hash,
        expected_parent_revision_ref: p.parent_revision_ref,
        expected_state_hash: p.proposed_state.state_hash,
      };
      return (
        await api.call('commitWholeLifeInputChanges', {
          path: { id: p.id },
          body,
          ifMatch: p.preview_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (result) => {
      intent.reset();
      invalidatePlan();
      setScenarioId(result.id);
      void heads.refetch();
    },
  });
  const scenario = useQuery({
    queryKey: ['ext-scenario', scenarioId],
    enabled: !!scenarioId,
    queryFn: async ({ signal }) =>
      (await api.call('getWholeLifeScenarioRevision', { path: { id: scenarioId }, signal })).data,
  });
  const readDemandSources = async (
    selected: WholeLife.ExtensionScenarioRevision,
    signal: AbortSignal,
  ) => {
    const resources: WholeLife.ExtensionResourceRevision[] = [];
    for (const pin of selected.state.resource_revision_refs) {
      if (
        ![
          'project_context',
          'operational_models',
          'operational_inputs',
          'systems_equipment',
        ].includes(pin.resource_type)
      )
        continue;
      const resource = (
        await api.call('getWholeLifeResourceRevision', { path: { id: pin.revision.id }, signal })
      ).data;
      if (
        resource.id !== pin.revision.id ||
        resource.content_hash !== pin.revision.content_hash ||
        resource.resource_type !== pin.resource_type ||
        resource.project_id !== project.project_id ||
        resource.workspace_id !== project.workspace_id ||
        (await wholeLifeRecordHash(resource)) !== resource.content_hash
      )
        throw new Error('Energijski vir ne ustreza točni shranjeni veji in projektnemu obsegu.');
      resources.push(resource);
    }
    return resources;
  };
  const demandSources = useQuery({
    queryKey: ['demand-plan-sources', scenario.data?.id, scenario.data?.content_hash],
    enabled:
      open &&
      !!scenario.data?.state.resource_revision_refs.some(
        (pin) => pin.resource_type === 'operational_inputs',
      ),
    retry: false,
    queryFn: async ({ signal }) => {
      if (!scenario.data) throw new Error('Izberi shranjeno razširjeno vejo.');
      return readDemandSources(scenario.data, signal);
    },
  });
  const waterSources = useQuery({
    queryKey: ['water-plan-sources', scenario.data?.id, scenario.data?.content_hash],
    enabled:
      open &&
      !!profile &&
      waterCycleOptIn(profile) &&
      !!scenario.data?.state.resource_revision_refs.some(
        (pin) => pin.resource_type === 'operational_inputs',
      ),
    queryFn: async ({ signal }) => {
      if (!scenario.data) throw new Error('Izberi shranjeno razširjeno vejo.');
      const resources: WholeLife.ExtensionResourceRevision[] = [];
      for (const pin of scenario.data.state.resource_revision_refs) {
        if (pin.resource_type !== 'operational_inputs' && pin.resource_type !== 'project_context')
          continue;
        const resource = (
          await api.call('getWholeLifeResourceRevision', { path: { id: pin.revision.id }, signal })
        ).data;
        if (
          resource.id !== pin.revision.id ||
          resource.content_hash !== pin.revision.content_hash ||
          resource.resource_type !== pin.resource_type ||
          resource.project_id !== project.project_id ||
          resource.workspace_id !== project.workspace_id ||
          (await wholeLifeRecordHash(resource)) !== resource.content_hash
        )
          throw new Error('Vodni vir ne ustreza točni shranjeni razširjeni veji.');
        resources.push(resource);
      }
      return resources;
    },
  });
  const pvSources = useQuery({
    queryKey: ['pv-numeric-plan-sources', scenario.data?.id, scenario.data?.content_hash],
    enabled: open && !!profile && pvNumericOptIn(profile) && !!scenario.data,
    retry: false,
    queryFn: async ({ signal }) => {
      if (!scenario.data) throw new Error('Izberi shranjeno razširjeno vejo.');
      const resources: WholeLife.ExtensionResourceRevision[] = [];
      for (const pin of scenario.data.state.resource_revision_refs) {
        if (
          ![
            'project_context',
            'operational_models',
            'operational_inputs',
            'systems_equipment',
          ].includes(pin.resource_type)
        )
          continue;
        const resource = (
          await api.call('getWholeLifeResourceRevision', { path: { id: pin.revision.id }, signal })
        ).data;
        if (
          resource.id !== pin.revision.id ||
          resource.content_hash !== pin.revision.content_hash ||
          resource.resource_type !== pin.resource_type ||
          resource.project_id !== project.project_id ||
          resource.workspace_id !== project.workspace_id ||
          (await wholeLifeRecordHash(resource)) !== resource.content_hash
        )
          throw new Error('PV vir ne ustreza točni shranjeni veji.');
        resources.push(resource);
      }
      return resources;
    },
  });
  const freeze = useMutation({
    mutationFn: async () => {
      if (!scenario.data || !base.data) throw new Error('Preberi scenarij in osnovni račun.');
      if (preparationPending()) throw new Error('Najprej dokončaj pripravo plana.');
      assertWholeLifePlanIntent(plan, strictInventory, wholeLifeIntent);
      if (
        scenario.data.state.base_pin.scenario_revision_ref.id !== base.data.scenario_revision.id ||
        scenario.data.state.base_pin.scenario_revision_ref.content_hash !==
          base.data.scenario_revision.content_hash ||
        scenario.data.state.base_pin.base_input_hash !== base.data.input_hash
      )
        throw new Error('Izbrani osnovni račun ne pripada pripetemu stanju razširjene veje.');
      const body: WholeLife.FreezeRequest = {
        expected_scenario_content_hash: scenario.data.content_hash,
        base_calculation_ref: { id: base.data.id, result_hash: base.data.result_hash },
        purpose: 'calculation_input',
        calculation_plan: plan,
      };
      return (
        await api.call('freezeWholeLifeInputs', {
          path: { id: scenario.data.id },
          body,
          ifMatch: scenario.data.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: () => intent.reset(),
  });
  const calculate = useMutation({
    mutationFn: async () => {
      if (!freeze.data || !scenario.data) throw new Error('Najprej zamrzni vhode.');
      const body: WholeLife.ExtendedCalculationRequest = {
        input_bundle_ref: { id: freeze.data.id, input_hash: freeze.data.input_hash },
        expected_scenario_revision: ref(scenario.data),
        engine_capability: 'whole_life_inputs_v0_3',
        report_set_ids: freeze.data.calculation_plan.report_sets.map((s) => s.report_set_id),
      };
      return (
        await api.call('submitWholeLifeCalculation', {
          path: { id: scenario.data.id },
          body,
          ifMatch: scenario.data.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (job) => {
      intent.reset();
      setSearch({ job: job.id, namespace: 'whole_life_inputs_0_3' });
    },
  });
  const planPreparation = useMutation({
    mutationFn: async () => {
      if (!base.data || !profile) throw new Error('Izberi objavljen osnovni račun in profil.');
      if (inventoryPolicyError) throw inventoryPolicyError;
      const summary = base.data;
      const sourceKey = planSourceKey;
      const controller = preparation.current.begin();
      const lines: Base.CalculationLine[] = [];
      const seen = new Set<string>();
      let cursor: string | undefined;
      do {
        const page = (
          await api.call('listCalculationLines', {
            path: { id: summary.id },
            query: { limit: 200, ...(cursor ? { cursor } : {}) },
            signal: controller.signal,
          })
        ).data;
        if (
          page.snapshot_id !== summary.id ||
          page.result_hash !== summary.result_hash ||
          page.items.length > 200
        )
          throw new ApiError(
            502,
            'PLAN_LEDGER_PIN_MISMATCH',
            'Plan ne more uporabiti vrstic drugega posnetka.',
          );
        if (page.next_cursor && seen.has(page.next_cursor))
          throw new Error('Strežnik je ponovil stran računskih vrstic.');
        if (page.next_cursor) seen.add(page.next_cursor);
        lines.push(...page.items);
        if (lines.length > summary.line_count || lines.length > 10000)
          throw new Error('Število računskih vrstic presega pripeti povzetek.');
        cursor = page.next_cursor ?? undefined;
      } while (cursor);
      if (lines.length !== summary.line_count)
        throw new Error('Manjkajo računske vrstice pripetega posnetka.');
      const resources: WholeLife.ExtensionResourceRevision[] = [];
      if (
        inventoryPolicy ||
        selectedWaterIds.length > 0 ||
        selectedPvIds.length > 0 ||
        selectedDemandIds.length > 0
      ) {
        if (!scenario.data)
          throw new Error('Najprej izberi shranjeno razširjeno vejo z njenim Contextom.');
        resources.push(
          ...(await Promise.all(
            scenario.data.state.resource_revision_refs.map(async (pin) => {
              const resource = (
                await api.call('getWholeLifeResourceRevision', {
                  path: { id: pin.revision.id },
                  signal: controller.signal,
                })
              ).data;
              if (
                resource.id !== pin.revision.id ||
                resource.content_hash !== pin.revision.content_hash ||
                resource.resource_type !== pin.resource_type ||
                resource.project_id !== project.project_id ||
                resource.workspace_id !== project.workspace_id ||
                ((selectedWaterIds.length > 0 ||
                  selectedPvIds.length > 0 ||
                  selectedDemandIds.length > 0) &&
                  (await wholeLifeRecordHash(resource)) !== resource.content_hash)
              )
                throw new Error('Vir ne ustreza točni shranjeni razširjeni veji.');
              return resource;
            }),
          )),
        );
      }
      const source = await readPlanSources(
        api,
        summary,
        project,
        profile,
        resources,
        controller.signal,
      );
      controller.signal.throwIfAborted();
      let prepared: WholeLife.CalculationPlan = {
        active_routes:
          wholeScope && inventoryPolicy?.wholeLife ? ['MATERIAL', 'WHOLE_LIFE'] : ['MATERIAL'],
        base_line_keys: lines.map((l) => l.stable_line_key),
        process_owners: baseMaterialPlanOwners(source, lines),
        required_coverage: lines.map((l) => ({
          coverage_key: l.coverage_key,
          scope_id: l.scope_id,
          reporting_module: {
            registry_revision_id: l.module_registry_revision_id,
            module_id: l.reporting_module_id,
          },
          report_set_id: l.report_set_id,
        })),
        report_sets: profile.report_sets
          .filter((s) => base.data?.report_totals.some((t) => t.report_set_id === s.report_set_id))
          .map((s) => ({
            report_set_id: s.report_set_id,
            label: s.label,
            whole_life_scope_allowed: !!wholeScope && !!inventoryPolicy?.wholeLife,
            normalization_area_ref: null,
            profile_report_set_id: s.report_set_id,
            normalization_time_basis: null,
          })),
        allow_partial: !strictInventory,
        allow_conditional: false,
        energy_source_allocations: [],
      };
      if (inventoryPolicy) {
        prepared = await inventoryCoveragePlan(profile, source, resources, prepared);
      }
      prepared = addWaterPlanOwners(profile, resources, selectedWaterIds, prepared);
      prepared = addPvNumericPlanOwners(profile, resources, selectedPvIds, prepared);
      prepared = addDemandEnergyPlanOwners(profile, resources, selectedDemandIds, prepared);
      controller.signal.throwIfAborted();
      preparation.current.complete(controller);
      setPlanDraft({ sourceKey, value: prepared });
    },
  });
  const energyPlan = useMutation({
    mutationFn: async () => {
      if (!scenario.data || !profile)
        throw new Error('Izberi shranjeno razširjeno vejo in profil.');
      if (wholeLifeIntent)
        throw new Error('Plan samo B6 ne izpolni zahteve za celotno življenjsko dobo.');
      const sourceKey = planSourceKey;
      const controller = preparation.current.begin();
      if (
        ['project_context', 'operational_models', 'operational_inputs'].some(
          (type) =>
            !scenario.data.state.resource_revision_refs.some((r) => r.resource_type === type),
        )
      )
        throw new Error(
          'Veja B6 mora pripeti shranjeni projektni kontekst s faktorjem, model in dobavljeno energijo.',
        );
      const selected = scenario.data.state.policy_ref;
      const policy = (
        await api.call('getWholeLifePolicy', {
          path: { id: selected.id },
          signal: controller.signal,
        })
      ).data;
      preparation.current.assertCurrent(controller);
      if (
        policy.content_hash !== selected.content_hash ||
        policy.base_methodology_profile_ref.id !== profile.id ||
        policy.base_methodology_profile_ref.content_hash !== profile.content_hash
      )
        throw new Error('Pravilnik ne pripada točno izbranemu profilu in scenariju.');
      const allocations = await readPolicyBindings(
        api,
        'energy_source_allocation',
        selected,
        project.workspace_id,
        project.project_id,
        controller.signal,
      );
      preparation.current.assertCurrent(controller);
      const reviews = await readPolicyBindings(
        api,
        'input_review_decision',
        selected,
        project.workspace_id,
        project.project_id,
        controller.signal,
      );
      preparation.current.assertCurrent(controller);
      for (const item of allocations) {
        const allocation = item.record;
        const review = reviews.find((r) => r.record.id === allocation.review_ref.id);
        if (
          !review?.current_head ||
          review.record.decision !== 'accepted' ||
          review.record.reviewed_subject.definition !== 'EnergySourceAllocation' ||
          review.record.reviewed_subject.id !== allocation.id ||
          review.record.interpreted_value_hash !== (await allocationInterpretationHash(allocation))
        )
          throw new Error('Pripeta razdelitev nima veljavnega točnega pregleda.');
      }
      const report = profile.report_sets.find(
        (r) => r.report_set_id === allocations[0]?.record.report_set_id,
      );
      if (!report)
        throw new Error('Pravilnik nima razdelitve in ustreznega poročevalskega obsega.');
      const prepared = {
        ...energyOnlyPlan(
          policy,
          allocations.map((a) => a.record),
          report,
        ),
        allow_partial: !strictInventory,
      };
      preparation.current.complete(controller);
      setPlanDraft({ sourceKey, value: prepared });
    },
  });
  const demandPlan = useMutation({
    mutationFn: async () => {
      if (!scenario.data || !profile || wholeLifeIntent)
        throw new Error(
          'Izberi shranjeno vejo; plan B6 ne izpolni zahteve za celotno življenjsko dobo.',
        );
      const sourceKey = planSourceKey,
        controller = preparation.current.begin();
      const policyPin = scenario.data.state.policy_ref;
      const policy = (
        await api.call('getWholeLifePolicy', {
          path: { id: policyPin.id },
          signal: controller.signal,
        })
      ).data;
      preparation.current.assertCurrent(controller);
      if (
        policy.id !== policyPin.id ||
        policy.content_hash !== policyPin.content_hash ||
        (await wholeLifeRecordHash(policy)) !== policy.content_hash
      )
        throw new Error('Pravilnik ne ustreza točni shranjeni veji.');
      const resources = await readDemandSources(scenario.data, controller.signal);
      preparation.current.assertCurrent(controller);
      const prepared = {
        ...demandEnergyOnlyPlan(policy, profile, resources, selectedDemandIds, demandReportSetId),
        allow_partial: !strictInventory,
      };
      preparation.current.complete(controller);
      setPlanDraft({ sourceKey, value: prepared });
    },
  });
  const wholeLifeIntent = wholeScope && !!inventoryPolicy?.wholeLife;
  const planSourceKey = JSON.stringify([
    project.workspace_id,
    project.project_id,
    baseId,
    base.data?.result_hash,
    base.data?.input_hash,
    scenarioId,
    scenario.data?.content_hash,
    profile?.id,
    profile?.content_hash,
    strictInventory,
    wholeLifeIntent,
    [...selectedWaterIds].sort(),
    [...selectedPvIds].sort(),
    [...selectedDemandIds].sort(),
    demandReportSetId,
  ]);
  const plan = planDraft?.sourceKey === planSourceKey ? planDraft.value : undefined;
  const preparationPending = () =>
    planPreparation.isPending || energyPlan.isPending || demandPlan.isPending;
  const invalidatePlan = () => {
    preparation.current.abort();
    planPreparation.reset();
    energyPlan.reset();
    demandPlan.reset();
    freeze.reset();
    calculate.reset();
    setPlanDraft(undefined);
    intent.reset();
  };
  const previousPlanSourceKey = useRef(planSourceKey);
  useLayoutEffect(() => {
    if (previousPlanSourceKey.current !== planSourceKey) {
      previousPlanSourceKey.current = planSourceKey;
      invalidatePlan();
    }
  }, [planSourceKey]);
  const invalidate = () => {
    preview.reset();
    commit.reset();
    invalidatePlan();
  };
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t('Razširjeni življenjski cikel')}</h2>
          <p>{t('Preveri vhode in ustvari nespremenljiv izračun.')}</p>
        </div>
        <Button
          variant="outline"
          onClick={() => {
            invalidatePlan();
            setOpen(!open);
          }}
        >
          {open ? t('Zapri tok') : t('Odpri razširjeni tok')}
        </Button>
      </div>
      {open && (
        <>
          <ErrorNotice
            error={
              capabilities.error ??
              policies.error ??
              heads.error ??
              slots.find((q) => q.error)?.error
            }
          />
          {capabilities.isPending ? (
            <Busy />
          ) : (
            <>
              <div className="form-grid">
                <Field label={t('Objavljeni osnovni račun')} name="ext-base">
                  <select
                    id="ext-base"
                    value={baseId}
                    onChange={(e) => {
                      setBaseId(e.target.value);
                      invalidate();
                    }}
                  >
                    <option value="">{t('Izberi točen osnovni račun')}</option>
                    {history.data?.items
                      .filter((i) => i.namespace === 'base')
                      .map((i) => (
                        <option key={i.id} value={i.id}>
                          {new Date(i.created_at).toLocaleString(getLocale())} ·{' '}
                          {i.content_hash.slice(0, 10)}
                        </option>
                      ))}
                  </select>
                </Field>
                <Field label={t('Pregledana politika')} name="ext-policy">
                  <select
                    id="ext-policy"
                    value={policyId}
                    onChange={(e) => {
                      setPolicyId(e.target.value);
                      invalidate();
                    }}
                  >
                    <option value="">{t('Izberi politiko')}</option>
                    {policies.data?.items.map((p) => (
                      <option key={p.id} value={p.id}>
                        {t('Politika ')}
                        {p.version} · {p.content_hash.slice(0, 10)}
                      </option>
                    ))}
                  </select>
                </Field>
                <Field label={t('Nadaljuj razširjeno vejo')} name="ext-parent">
                  <select
                    id="ext-parent"
                    value={parentId}
                    onChange={(e) => {
                      setParentId(e.target.value);
                      invalidate();
                    }}
                  >
                    <option value="">{t('Nova razširjena veja')}</option>
                    {heads.data?.items.map((h) => (
                      <option key={h.scenario_id} value={h.scenario_id}>
                        {t('Veja ')}
                        {h.scenario_id.slice(0, 8)}
                        {t(' · revizija ')}
                        {h.current_version}
                      </option>
                    ))}
                  </select>
                </Field>
                <Field label={t('Razlog')} name="ext-reason">
                  <input
                    id="ext-reason"
                    value={reason}
                    onChange={(e) => {
                      setReason(e.target.value);
                      invalidate();
                    }}
                  />
                </Field>
              </div>
              <fieldset className="check-group">
                <legend>{t('Viri za predlagano stanje')}</legend>
                {slots.map((q, i) => (
                  <label key={types[i]} className="check-label">
                    <input
                      type="checkbox"
                      checked={selectedTypes.includes(types[i])}
                      disabled={!q.data?.current_revision}
                      onChange={(e) => {
                        setSelectedTypes(
                          e.target.checked
                            ? [...selectedTypes, types[i]]
                            : selectedTypes.filter((x) => x !== types[i]),
                        );
                        invalidate();
                      }}
                    />
                    {fieldLabel(types[i])} ·{' '}
                    {q.data?.current_revision ? t('shranjena revizija') : t('brez revizije')}
                  </label>
                ))}
              </fieldset>
              <ErrorNotice error={base.error ?? preview.error} />
              <Button
                disabled={
                  !base.data ||
                  !policyId ||
                  !reason ||
                  preview.isPending ||
                  project.status !== 'active'
                }
                onClick={() => preview.mutate()}
              >
                {t('Pripravi razširjeni predogled')}
              </Button>
              {preview.data && (
                <div className="preview-result">
                  <h3>{t('Predlagano stanje')}</h3>
                  <ImportIssues issues={preview.data.issues} />
                  <JsonDetails
                    value={preview.data.proposed_state}
                    title={t('Preglej pripete vire')}
                  />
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
                    {t('Sprejmi razširjeno vejo')}
                  </Button>
                </div>
              )}
              <hr />
              <Field label={t('Shranjena revizija za zamrznitev')} name="ext-scenario">
                <select
                  id="ext-scenario"
                  value={scenarioId}
                  onChange={(e) => {
                    setScenarioId(e.target.value);
                    setSelectedPvIds([]);
                    setSelectedDemandIds([]);
                    setDemandReportSetId('');
                    invalidatePlan();
                  }}
                >
                  <option value="">{t('Izberi shranjeno vejo')}</option>
                  {heads.data?.items.map((h) => (
                    <option key={h.current_revision.id} value={h.current_revision.id}>
                      {t('Veja ')}
                      {h.scenario_id.slice(0, 8)}
                      {t(' · revizija ')}
                      {h.current_version}
                    </option>
                  ))}
                </select>
              </Field>
              {scenario.data && (
                <>
                  <State value="current" />
                  <JsonDetails
                    value={scenario.data}
                    title={t('Preglej nespremenljivo razširjeno revizijo')}
                  />
                  <ErrorNotice error={planPreparation.error} />
                  <ErrorNotice error={inventoryPolicyError} />
                  <ErrorNotice error={energyPlan.error} />
                  {inventoryPolicy && (
                    <fieldset className="check-group">
                      <legend>{t('Zahteva za pokritost po pregledanem inventarju')}</legend>
                      <label className="check-label">
                        <input
                          type="checkbox"
                          checked={strictInventory}
                          onChange={(e) => {
                            setStrictInventory(e.target.checked);
                            invalidatePlan();
                          }}
                        />
                        {t('Račun zavrni, če inventar ali pokritost ni popolna')}
                      </label>
                      {inventoryPolicy.wholeLife && (
                        <label className="check-label">
                          <input
                            type="checkbox"
                            checked={wholeScope}
                            onChange={(e) => {
                              setWholeScope(e.target.checked);
                              invalidatePlan();
                            }}
                          />
                          {t('Zahtevaj oceno celotne življenjske dobe')}
                        </label>
                      )}
                      <p>
                        {t(
                          'To sta zahtevi računa. Popolnost določijo dejanski podatki, pregled inventarja in pokritost modulov ter obdobja.',
                        )}
                      </p>
                    </fieldset>
                  )}
                  {profile && waterCycleOptIn(profile) && (
                    <fieldset className="check-group">
                      <legend>{t('Zunanji vodni tokovi v tem izračunu (B7)')}</legend>
                      <p>
                        {t(
                          'Izberi pregledane tokove iz točne shranjene veje. Notranji prenosi in ponovna raba ne ustvarijo dodatne porabe. Strežnik pri zamrznitvi preveri veljavne preglede in vezave.',
                        )}
                      </p>
                      <ErrorNotice error={waterSources.error} />
                      {waterSources.isFetching && <Busy />}
                      {waterPlanOptions(waterSources.data ?? []).map((water) => (
                        <label key={water.id} className="check-label">
                          <input
                            type="checkbox"
                            value={water.id}
                            checked={selectedWaterIds.includes(water.id)}
                            onChange={(e) => {
                              setSelectedWaterIds(
                                e.target.checked
                                  ? [...selectedWaterIds, water.id]
                                  : selectedWaterIds.filter((id) => id !== water.id),
                              );
                              invalidatePlan();
                            }}
                          />
                          {water.service_boundary === 'supply'
                            ? t('Oskrba z vodo')
                            : water.service_boundary === 'wastewater'
                              ? t('Odvajanje odpadne vode')
                              : t('Oskrba in odpadna voda')}{' '}
                          ·{' '}
                          {water.quantity.state === 'known'
                            ? `${water.quantity.value} ${water.quantity.unit_id}`
                            : ''}
                        </label>
                      ))}
                      {!waterSources.isFetching &&
                        !waterSources.error &&
                        waterPlanOptions(waterSources.data ?? []).length === 0 && (
                          <p>{t('V tej veji ni pregledanih zunanjih vodnih tokov za izbiro.')}</p>
                        )}
                    </fieldset>
                  )}
                  {profile && pvNumericOptIn(profile) && (
                    <fieldset className="check-group">
                      <legend>{t('PV lastna raba v tem izračunu (B6)')}</legend>
                      <p>
                        {t(
                          'Izberi pregledano lastno rabo iz točne shranjene veje. Izvoz ostane pozitivna alokacija zunaj meje stavbe in ne ustvari računskega lastnika ali dobropisa.',
                        )}
                      </p>
                      <ErrorNotice error={pvSources.error} />
                      {pvSources.isPending && <Busy>{t('Prebiram pripeto PV lastno rabo …')}</Busy>}
                      {pvNumericPlanOptions(pvSources.data ?? []).map((value) => (
                        <label key={value.id} className="check-label">
                          <input
                            type="checkbox"
                            value={value.id}
                            checked={selectedPvIds.includes(value.id)}
                            onChange={(event) => {
                              setSelectedPvIds(
                                event.target.checked
                                  ? [...selectedPvIds, value.id]
                                  : selectedPvIds.filter((id) => id !== value.id),
                              );
                              invalidatePlan();
                            }}
                          />
                          {t('PV lastna raba ·')}{' '}
                          {value.quantity.state === 'known' ? value.quantity.value : t('neznano')}
                          {t(' kWh · ')}
                          {value.coverage.interval.start.slice(0, 10)}–
                          {value.coverage.interval.end.slice(0, 10)}
                        </label>
                      ))}
                      {!pvSources.isPending &&
                        !pvSources.error &&
                        pvNumericPlanOptions(pvSources.data ?? []).length === 0 && (
                          <p>{t('V tej veji ni pregledane PV lastne rabe za izbiro.')}</p>
                        )}
                    </fieldset>
                  )}
                  <ErrorNotice error={demandSources.error} />
                  {demandSources.isFetching && (
                    <Busy>{t('Prebiram točne končne energijske tokove …')}</Busy>
                  )}
                  {demandPlanOptions(demandSources.data ?? []).length > 0 && (
                    <fieldset className="check-group">
                      <legend>
                        {t('Končni tokovi iz koristne potrebe in ločena poraba (B6)')}
                      </legend>
                      <p>
                        {t(
                          'Izberi končne tokove iz točne veje. Koristna potreba ni dodatni emisijski lastnik. Ločena končna poraba ostane brez sezonske pretvorbe; strežnik preveri prekrivanje fizičnih obsegov.',
                        )}
                      </p>
                      {demandPlanOptions(demandSources.data ?? []).map((output) => (
                        <label key={output.id} className="check-label">
                          <input
                            type="checkbox"
                            value={output.id}
                            checked={selectedDemandIds.includes(output.id)}
                            disabled={demandSources.isFetching}
                            onChange={(e) => {
                              setSelectedDemandIds(
                                e.target.checked
                                  ? [...selectedDemandIds, output.id]
                                  : selectedDemandIds.filter((id) => id !== output.id),
                              );
                              invalidatePlan();
                            }}
                          />
                          {output.coverage.service_id} ·{' '}
                          {output.source_kind === 'derived_from_demand'
                            ? t('iz koristne potrebe')
                            : t('izvorna končna poraba')}{' '}
                          ·{' '}
                          {output.quantity.state === 'known' ? output.quantity.value : t('neznano')}{' '}
                          {t('kWh · ')}
                          {output.coverage.interval.start.slice(0, 10)}–
                          {output.coverage.interval.end.slice(0, 10)}
                        </label>
                      ))}
                      <Field
                        name="demand-plan-report"
                        label={t('Poročevalski obseg koristne in končne energije')}
                      >
                        <select
                          id="demand-plan-report"
                          value={demandReportSetId}
                          onChange={(e) => {
                            setDemandReportSetId(e.target.value);
                            invalidatePlan();
                          }}
                        >
                          <option value="">{t('Izrecno izberi obseg B6')}</option>
                          {profile?.report_sets
                            .filter((r) => r.module_refs.some((m) => m.module_id === 'B6'))
                            .map((r) => (
                              <option key={r.report_set_id} value={r.report_set_id}>
                                {t(r.label)}
                              </option>
                            ))}
                        </select>
                      </Field>
                      <ErrorNotice error={demandPlan.error} />
                      <Button
                        variant="outline"
                        disabled={
                          !selectedDemandIds.length ||
                          !demandReportSetId ||
                          demandSources.isFetching ||
                          demandPlan.isPending
                        }
                        onClick={() => {
                          invalidatePlan();
                          demandPlan.mutate();
                        }}
                      >
                        {t('Pripravi plan B6 iz izbranih končnih tokov')}
                      </Button>
                    </fieldset>
                  )}
                  <Button
                    variant="outline"
                    disabled={energyPlan.isPending}
                    onClick={() => {
                      invalidatePlan();
                      energyPlan.mutate();
                    }}
                  >
                    {t('Pripravi plan samo B6 iz shranjenih vezav pravilnika')}
                  </Button>
                  <Button
                    variant="outline"
                    onClick={() => {
                      invalidatePlan();
                      planPreparation.mutate();
                    }}
                    disabled={!base.data || planPreparation.isPending}
                  >
                    {t('Pripravi plan iz izbranega osnovnega računa')}
                  </Button>
                  {preparationPending() && (
                    <Button variant="outline" onClick={invalidatePlan}>
                      {t('Prekliči pripravo plana')}
                    </Button>
                  )}
                  {plan !== undefined && (
                    <>
                      <Notice>
                        {t('Preglej izbrane tokove.')}{' '}
                        {inventoryPolicy
                          ? t(
                              'Zahtevane celice inventarja izhajajo iz točnega vira in profila. Celice brez numeričnega vira ostanejo manjkajoče; utemeljene obravnave preveri strežnik.',
                            )
                          : t(
                              'Pripravljena plana dopuščata delni rezultat; popolnost profila ostane nedokazana.',
                            )}{' '}
                        {t(
                          'Plan samo B6 zajema dobavljeno energijo v navedenem intervalu in ne prenaša osnovnih materialnih vrstic. Plan iz osnovnega računa prenaša njegove točne materialne postavke.',
                        )}
                      </Notice>
                      <details>
                        <summary>{t('Napredni pregled in urejanje računskega plana')}</summary>
                        <SchemaFields
                          schema={definitionSchema('whole_life', 'CalculationPlan')}
                          family="whole_life"
                          value={plan}
                          onChange={(next) => {
                            preparation.current.abort();
                            planPreparation.reset();
                            energyPlan.reset();
                            demandPlan.reset();
                            setPlanDraft({ sourceKey: planSourceKey, value: next });
                            freeze.reset();
                            calculate.reset();
                            intent.reset();
                          }}
                          label={t('Računski plan')}
                        />
                      </details>
                      <ErrorNotice error={freeze.error} />
                      <Button
                        disabled={
                          freeze.isPending || preparationPending() || project.status !== 'active'
                        }
                        onClick={() => freeze.mutate()}
                      >
                        {t('Zamrzni pregledane vhode')}
                      </Button>
                    </>
                  )}
                </>
              )}
              {freeze.data && (
                <div className="preview-result">
                  <p>
                    {t('Vhodi so zamrznjeni: ')}
                    {freeze.data.input_hash.slice(0, 12)}.{' '}
                    {calculate.data ? (
                      <>
                        {t('Zahteva za račun je oddana.')}{' '}
                        <Link to={`?job=${calculate.data.id}&namespace=whole_life_inputs_0_3`}>
                          {t('Preveri opravilo ')}
                          {calculate.data.id}
                        </Link>{' '}
                        {t('· stanje ob oddaji: ')}
                        <State value={calculate.data.state} />.
                      </>
                    ) : (
                      'Račun še ni izveden.'
                    )}
                  </p>
                  <ErrorNotice error={calculate.error} />
                  <Button
                    disabled={calculate.isPending || calculate.isSuccess}
                    onClick={() => calculate.mutate()}
                  >
                    {t('Zaženi razširjeni izračun')}
                  </Button>
                </div>
              )}
            </>
          )}
        </>
      )}
    </Panel>
  );
}
