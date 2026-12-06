import { t, useLocale, getLocale } from '../i18n';
import { useState } from 'react';
import { Link } from 'react-router';
import { useMutation, useQueryClient } from '@tanstack/react-query';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useHistory } from '../data';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  Notice,
  Panel,
  usePreparedIntent,
} from '../components/ui';
import { canonicalBase, hashRecord } from '../domain/canonical';
import {
  emptyTransportLeg,
  energyResourceWrite,
  lifecycleResourceWrite,
  physicalEventLabels,
  physicalResource,
  samePhysicalPin,
  transportResourceWrite,
} from '../domain/physicalChanges';
import type {
  AnnualEnergyDraft,
  LifecycleDraft,
  TransportLegDraft,
} from '../domain/physicalChanges';
import {
  physicalFactorLabel,
  physicalLinePage,
  physicalMaterialLabel,
  readPhysicalInputContext,
} from '../domain/physicalInputs';
import type { PhysicalInputContext } from '../domain/physicalInputs';
import type { EpdSourcePool } from '../domain/epdSourceSets';

export function PhysicalEvidenceSelect({
  id,
  evidence,
  value,
  onChange,
}: {
  id: string;
  evidence: readonly Base.Evidence[];
  value: readonly string[];
  onChange(ids: string[]): void;
}) {
  useLocale();
  return (
    <Field name={id} label={t('Točna dokazila')}>
      <select
        id={id}
        multiple
        required
        value={[...value]}
        onChange={(e) => onChange(Array.from(e.target.selectedOptions, (o) => o.value))}
      >
        {evidence.map((item) => (
          <option key={item.id} value={item.id}>
            {item.source_text.slice(0, 150)} · {item.content_hash.slice(0, 8)}
          </option>
        ))}
      </select>
      <small>
        {t('Izbor ne ustvari pregleda. Trenutno odobritev dokazila strežnik preveri ločeno.')}
      </small>
    </Field>
  );
}
export function PhysicalFactorSelect({
  id,
  pool,
  module,
  value,
  onChange,
}: {
  id: string;
  pool: EpdSourcePool;
  module: string;
  value: string;
  onChange(id: string): void;
}) {
  useLocale();
  return (
    <Field name={id} label={t('Točno opazovanje faktorja')}>
      <select id={id} required value={value} onChange={(e) => onChange(e.target.value)}>
        <option value="">{t('Izberi navedeni faktor')}</option>
        {pool.impacts
          .filter(
            (f) =>
              f.covered_module_ids.includes(module) &&
              f.declaration_state === 'declared' &&
              f.value !== undefined,
          )
          .map((f) => (
            <option key={f.id} value={f.id}>
              {physicalFactorLabel(pool, f)}
            </option>
          ))}
      </select>
    </Field>
  );
}
function Text({
  id,
  label,
  value,
  onChange,
}: {
  id: string;
  label: string;
  value: string;
  onChange(value: string): void;
}) {
  useLocale();
  return (
    <Field name={id} label={t(label)}>
      <input id={id} required value={value} onChange={(e) => onChange(e.target.value)} />
    </Field>
  );
}
function choice<T extends string>(value: string): T {
  return value as T;
}
function condition(factor: Base.ImpactObservation | undefined, key: string) {
  const matches =
    factor?.reference_basis.conditions.filter(
      (c) =>
        c.property_namespace === 'urn:building-carbon:physical-input' &&
        c.property_id === key &&
        c.property_revision === '1' &&
        c.operator === 'eq',
    ) ?? [];
  return matches.length === 1 ? matches[0].value : undefined;
}
function materialOptions(base: PhysicalInputContext) {
  return base.source.materials.map((m) => (
    <option key={m.id} value={m.id}>
      {physicalMaterialLabel(base, m.id)}
    </option>
  ));
}
type FormKind = '' | 'transport' | 'service_life' | 'event' | 'end_route' | 'energy';
const newEnergy = (): AnnualEnergyDraft => ({
  kind: '',
  service: '',
  carrier: '',
  unitId: '',
  years: [],
  evidenceIds: [],
  modelEvidenceId: '',
  efficiency: '',
});
export function PhysicalInputs({ energyOnly = false }: { energyOnly?: boolean }) {
  useLocale();
  const { project, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient();
  const history = useHistory(project.project_id, 'calculations');
  const [snapshotId, setSnapshotId] = useState(''),
    [base, setBase] = useState<PhysicalInputContext | null>(null),
    [cursor, setCursor] = useState<string | null>(null),
    [kind, setKind] = useState<FormKind>(''),
    [flowId, setFlowId] = useState(''),
    [legs, setLegs] = useState<TransportLegDraft[]>([emptyTransportLeg()]),
    [planChoice, setPlanChoice] = useState(''),
    [energyChoice, setEnergyChoice] = useState(''),
    [life, setLife] = useState<LifecycleDraft>({
      kind: 'service_life',
      materialId: '',
      years: '',
      nature: '',
      evidenceIds: [],
    }),
    [energy, setEnergy] = useState<AnnualEnergyDraft>(newEnergy),
    [reason, setReason] = useState('');
  const prepared = usePreparedIntent<Base.ResourceWriteRequest>();
  const open = useMutation({
    mutationFn: async () => {
      const selected = history.data?.items.find(
        (s) => s.id === snapshotId && s.namespace === 'base',
      );
      if (!selected || !profile)
        throw new Error('Izberi shranjeni osnovni izračun in veljaven profil.');
      return readPhysicalInputContext(api, project.project_id, profile, selected, session.subject);
    },
    onSuccess: ({ context, nextCursor }) => {
      setBase(context);
      setCursor(nextCursor);
      setKind(energyOnly ? 'energy' : '');
      setFlowId('');
      setLegs([emptyTransportLeg()]);
      setPlanChoice('');
      setEnergyChoice('');
      setReason('');
      setEnergy(newEnergy());
      prepared.reset();
      save.reset();
    },
  });
  const more = useMutation({
    mutationFn: async () => {
      if (!base || !cursor) throw new Error('Ni naslednje strani.');
      return physicalLinePage(api, base.source.snapshot, base.project, cursor);
    },
    onSuccess: (page) => {
      if (!base) return;
      const ids = new Set(base.source.lines.map((l) => l.id));
      if (page.items.some((line) => ids.has(line.id)))
        throw new Error('Strežnik je ponovil izvorno vrstico.');
      setBase({
        ...base,
        source: { ...base.source, lines: [...base.source.lines, ...page.items] },
      });
      setCursor(page.next_cursor);
    },
  });
  const save = useMutation({
    mutationFn: async () => {
      if (!base) throw new Error('Najprej odpri pripeti obrazec.');
      const command = await prepared.prepare(
        {
          kind,
          flowId,
          legs,
          planChoice,
          life,
          energy,
          energyChoice,
          reason,
          project: base.project.content_hash,
        },
        async () => {
          if (kind === 'transport') {
            if (!planChoice)
              throw new Error('Izberi nov načrt ali novo revizijo obstoječega načrta.');
            return transportResourceWrite(
              base,
              flowId,
              legs,
              base.pool.impacts,
              base.pool.evidence,
              reason,
              planChoice === 'new' ? undefined : planChoice,
            );
          }
          if (kind === 'energy') {
            if (!energyChoice)
              throw new Error('Izberi nov energetski vir ali novo revizijo obstoječega.');
            return energyResourceWrite(
              base,
              energy,
              base.pool.impacts,
              base.pool.evidence,
              reason,
              energyChoice === 'new' ? undefined : energyChoice,
            );
          }
          if (kind && life.kind === kind)
            return lifecycleResourceWrite(base, life, base.pool.evidence, reason);
          throw new Error('Izberi vrsto fizičnega podatka.');
        },
      );
      const result = (
        await api.call('putProjectResource', {
          path: { id: base.project.project_id, resource_type: command.value.resource_type },
          body: command.value,
          ifMatch: base.etag,
          idempotencyKey: command.key,
        })
      ).data;
      if (
        result.project_id !== base.project.project_id ||
        result.resource_type !== command.value.resource_type ||
        (await hashRecord(result)).content_hash !== result.content_hash ||
        canonicalBase(result.payload) !== canonicalBase(command.value.payload) ||
        (result.previous_revision === null
          ? command.value.previous_revision !== null
          : !command.value.previous_revision ||
            !samePhysicalPin(result.previous_revision, command.value.previous_revision))
      )
        throw new Error('Shranjena fizična revizija ne vsebuje točno oddanega načrta.');
      return result;
    },
    onSuccess: async () => {
      prepared.reset();
      setBase(null);
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['resources', project.project_id] }),
        cache.invalidateQueries({ queryKey: ['resource-edit', project.project_id] }),
      ]);
    },
  });
  const unitOptions = (dimension: Base.UnitRef['dimension']) =>
    base?.profile.module_registry.units
      .filter((u) => u.dimension === dimension)
      .map((u) => (
        <option key={u.unit_id} value={u.unit_id}>
          {u.unit_id}
        </option>
      ));
  const selectKind = (next: FormKind) => {
    setKind(next);
    save.reset();
    if (next === 'service_life')
      setLife({ kind: next, materialId: '', years: '', nature: '', evidenceIds: [] });
    if (next === 'event')
      setLife({
        kind: next,
        eventType: '',
        sourceEventId: '',
        years: '',
        fraction: '',
        ruleId: '',
      });
    if (next === 'end_route')
      setLife({
        kind: next,
        materialId: '',
        factorIds: [],
        routeId: '',
        boundary: '',
        fraction: '',
        evidenceIds: [],
      });
  };
  return (
    <Panel>
      <h2>
        {energyOnly
          ? t('Letna energija v osnovnem izračunu')
          : t('Fizični podatki prevoza in življenjskega cikla')}
      </h2>
      <p>
        {t(
          'Izberi objavljeni izračun kot izvor dejanskih postavk. Obrazec shrani novo projektno revizijo; za njeno uporabo nato pripravi pregledano alternativo.',
        )}
      </p>
      {!base && (
        <>
          <Field name="physical-input-snapshot" label={t('Izvorni osnovni izračun')}>
            <select
              id="physical-input-snapshot"
              value={snapshotId}
              disabled={open.isPending}
              onChange={(e) => setSnapshotId(e.target.value)}
            >
              <option value="">{t('Izberi shranjeni izračun')}</option>
              {history.data?.items
                .filter((s) => s.namespace === 'base' && s.kind === 'calculation')
                .map((s) => (
                  <option key={s.id} value={s.id}>
                    {new Date(s.created_at).toLocaleString(getLocale())} · {s.state} ·{' '}
                    {s.content_hash.slice(0, 12)}
                  </option>
                ))}
            </select>
          </Field>
          {history.data?.next_cursor && (
            <Button variant="outline" disabled={history.isLoadingMore} onClick={history.loadNext}>
              {t('Naloži starejše izračune')}
            </Button>
          )}
          <Button
            disabled={!snapshotId || !profile || open.isPending || project.status !== 'active'}
            onClick={() => open.mutate()}
          >
            {t('Odpri pripete fizične vhode')}
          </Button>
          <ErrorNotice error={history.error ?? open.error} />
        </>
      )}
      {base && (
        <section
          aria-label={t('Pripeti fizični vhodi')}
          aria-busy={save.isPending || more.isPending}
        >
          <fieldset
            disabled={save.isPending || more.isPending}
            style={{ border: 0, padding: 0, minWidth: 0 }}
          >
            <p>
              {t('Projekt ')}
              <Hash value={base.project.content_hash} />
              {t(' · izračun')} <Hash value={base.source.snapshot.result_hash} />
            </p>
            <Notice>
              {t(
                'Obstoječe etape, dogodki, življenjske dobe, poti in procesne nadomestitve se ohranijo. Manjkajoči podatki ne pomenijo ničel. Odobritve dokazil in faktorjev ostanejo ločene.',
              )}
            </Notice>
            {!energyOnly && (
              <Field name="physical-input-kind" label={t('Vrsta novega podatka')}>
                <select
                  id="physical-input-kind"
                  value={kind}
                  onChange={(e) => selectKind(choice<FormKind>(e.target.value))}
                >
                  <option value="">{t('Izberi vrsto vnosa')}</option>
                  <option value="transport">{t('Prevozne etape (tona-kilometer)')}</option>
                  <option value="service_life">{t('Življenjska doba materiala')}</option>
                  <option value="event">{t('Načrtovani poseg')}</option>
                  <option value="end_route">{t('Pot po koncu uporabe')}</option>
                  <option value="energy">{t('Letna energija BASE')}</option>
                </select>
              </Field>
            )}
            <form
              onSubmit={(e) => {
                e.preventDefault();
                save.mutate();
              }}
            >
              {kind === 'transport' && (
                <>
                  <Field name="physical-transport-plan" label={t('Prevozni načrt')}>
                    <select
                      id="physical-transport-plan"
                      required
                      value={planChoice}
                      onChange={(e) => {
                        const id = e.target.value,
                          plan = physicalResource(base, 'transport_plan')?.payload.find(
                            (p) => p.id === id,
                          );
                        setPlanChoice(id);
                        setFlowId(plan?.physical_flow_id ?? '');
                        setLegs(
                          plan
                            ? plan.legs.map((l) => ({
                                origin: l.origin,
                                destination: l.destination,
                                mode: l.mode,
                                distance: l.distance.value,
                                distanceUnit: l.distance.unit.unit_id,
                                distanceBasis: l.distance_basis,
                                mass: l.mass.value,
                                massUnit: l.mass.unit.unit_id,
                                factorId: l.factor_observation_id,
                                vehicleClass: l.vehicle_class,
                                fuel: l.fuel,
                                load: l.load_assumption,
                                emptyReturn: l.empty_return_included ? 'yes' : 'no',
                                fuelBoundary: l.fuel_boundary,
                                evidenceIds: [...l.evidence_ids],
                                ...(l.transport_volume
                                  ? { transportVolume: l.transport_volume }
                                  : {}),
                              }))
                            : [emptyTransportLeg()],
                        );
                      }}
                    >
                      <option value="">{t('Izberi način priprave')}</option>
                      <option value="new">{t('Nov ločen prevozni načrt')}</option>
                      {physicalResource(base, 'transport_plan')?.payload.map((p) => (
                        <option key={p.id} value={p.id}>
                          {t('Nova revizija:')}{' '}
                          {p.legs
                            .map(
                              (l) =>
                                `${l.origin} → ${l.destination} (${l.distance.value} ${l.distance.unit.unit_id})`,
                            )
                            .join('; ')}
                        </option>
                      ))}
                    </select>
                  </Field>
                  <Field
                    name="physical-transport-source"
                    label={t('Fizični tok iz izvorne računske vrstice')}
                  >
                    <select
                      id="physical-transport-source"
                      value={flowId}
                      required
                      onChange={(e) => setFlowId(e.target.value)}
                    >
                      <option value="">{t('Izberi dejanski fizični tok')}</option>
                      {[
                        ...new Map(
                          base.source.lines.map((line) => [line.physical_flow_id, line]),
                        ).values(),
                      ].map((line) => (
                        <option key={line.physical_flow_id} value={line.physical_flow_id}>
                          {line.material_use_id
                            ? physicalMaterialLabel(base, line.material_use_id)
                            : t('Izvorni proces')}{' '}
                          · {line.activity.value} {line.activity.unit.unit_id}
                          {t(' · leto')} {line.event_time_years} · {line.reporting_module_id}
                        </option>
                      ))}
                    </select>
                  </Field>
                  {cursor && (
                    <Button
                      type="button"
                      variant="outline"
                      disabled={more.isPending}
                      onClick={() => more.mutate()}
                    >
                      {t('Naloži naslednje izvorne tokove')}
                    </Button>
                  )}
                  <p>
                    {t(
                      'Strežnik preveri, da izbrani tok predstavlja dejanski vgrajeni ali nadomestni proizvod. Izračun uporablja izrecno razdaljo × maso; vožnje, kapaciteta in poraba goriva zahtevajo drugo podprto podatkovno pot.',
                    )}
                  </p>
                  {legs.map((leg, index) => {
                    const update = (patch: Partial<TransportLegDraft>) =>
                      setLegs(legs.map((l, i) => (i === index ? { ...l, ...patch } : l)));
                    const prefix = `physical-leg-${index}`,
                      selectedFactor = base.pool.impacts.find((f) => f.id === leg.factorId);
                    return (
                      <fieldset key={index}>
                        <legend>
                          {t('Etapa ')}
                          {index + 1}
                        </legend>
                        <div className="form-grid">
                          <Text
                            id={`${prefix}-origin`}
                            label={t('Izvor')}
                            value={leg.origin}
                            onChange={(origin) => update({ origin })}
                          />
                          <Text
                            id={`${prefix}-destination`}
                            label={t('Cilj')}
                            value={leg.destination}
                            onChange={(destination) => update({ destination })}
                          />
                          <Field name={`${prefix}-mode`} label={t('Način prevoza')}>
                            <select
                              id={`${prefix}-mode`}
                              required
                              value={leg.mode}
                              onChange={(e) =>
                                update({ mode: choice<TransportLegDraft['mode']>(e.target.value) })
                              }
                            >
                              <option value="">{t('Izberi način')}</option>
                              {[
                                ['road', 'Cesta'],
                                ['rail', 'Železnica'],
                                ['sea', 'Morje'],
                                ['air', 'Zrak'],
                                ['inland_waterway', 'Celinska plovba'],
                                ['other', 'Drug način'],
                              ].map(([id, label]) => (
                                <option key={id} value={id}>
                                  {t(label)}
                                </option>
                              ))}
                            </select>
                          </Field>
                          <Text
                            id={`${prefix}-distance`}
                            label={t('Razdalja')}
                            value={leg.distance}
                            onChange={(distance) => update({ distance })}
                          />
                          <Field name={`${prefix}-distance-unit`} label={t('Enota razdalje')}>
                            <select
                              id={`${prefix}-distance-unit`}
                              required
                              value={leg.distanceUnit}
                              onChange={(e) => update({ distanceUnit: e.target.value })}
                            >
                              <option value="">{t('Izberi enoto')}</option>
                              {unitOptions('length')}
                            </select>
                          </Field>
                          <Field name={`${prefix}-distance-basis`} label={t('Osnova razdalje')}>
                            <select
                              id={`${prefix}-distance-basis`}
                              required
                              value={leg.distanceBasis}
                              onChange={(e) =>
                                update({
                                  distanceBasis: choice<TransportLegDraft['distanceBasis']>(
                                    e.target.value,
                                  ),
                                })
                              }
                            >
                              <option value="">{t('Izberi osnovo')}</option>
                              <option value="declared">{t('Navedena')}</option>
                              <option value="routed">{t('Izračunana pot')}</option>
                              <option value="straight_line_estimate">
                                {t('Ocena zračne razdalje')}
                              </option>
                              <option value="project_assumption">
                                {t('Projektna predpostavka')}
                              </option>
                            </select>
                          </Field>
                          <Text
                            id={`${prefix}-mass`}
                            label={t('Masa prevožene postavke')}
                            value={leg.mass}
                            onChange={(mass) => update({ mass })}
                          />
                          <Field name={`${prefix}-mass-unit`} label={t('Enota mase')}>
                            <select
                              id={`${prefix}-mass-unit`}
                              required
                              value={leg.massUnit}
                              onChange={(e) => update({ massUnit: e.target.value })}
                            >
                              <option value="">{t('Izberi enoto')}</option>
                              {unitOptions('mass')}
                            </select>
                          </Field>
                        </div>
                        <PhysicalFactorSelect
                          id={`${prefix}-factor`}
                          pool={base.pool}
                          module="A4"
                          value={leg.factorId}
                          onChange={(factorId) => update({ factorId })}
                        />
                        <Button
                          type="button"
                          variant="outline"
                          disabled={!selectedFactor}
                          onClick={() => {
                            const values = Object.fromEntries(
                              [
                                'mode',
                                'vehicle_class',
                                'fuel',
                                'load_assumption',
                                'empty_return_included',
                                'fuel_boundary',
                              ].map((k) => [k, condition(selectedFactor, k)]),
                            );
                            update({
                              mode:
                                typeof values.mode === 'string' &&
                                ['road', 'rail', 'sea', 'air', 'inland_waterway', 'other'].includes(
                                  values.mode,
                                )
                                  ? choice<Base.TransportLeg['mode']>(values.mode)
                                  : '',
                              vehicleClass:
                                typeof values.vehicle_class === 'string'
                                  ? values.vehicle_class
                                  : '',
                              fuel: typeof values.fuel === 'string' ? values.fuel : '',
                              load:
                                typeof values.load_assumption === 'string'
                                  ? values.load_assumption
                                  : '',
                              emptyReturn:
                                values.empty_return_included === true
                                  ? 'yes'
                                  : values.empty_return_included === false
                                    ? 'no'
                                    : '',
                              fuelBoundary:
                                typeof values.fuel_boundary === 'string'
                                  ? values.fuel_boundary
                                  : '',
                            });
                          }}
                        >
                          {t('Prevzemi navedene pogoje faktorja')}
                        </Button>
                        <div className="form-grid">
                          <Text
                            id={`${prefix}-vehicle`}
                            label={t('Razred vozila')}
                            value={leg.vehicleClass}
                            onChange={(vehicleClass) => update({ vehicleClass })}
                          />
                          <Text
                            id={`${prefix}-fuel`}
                            label={t('Gorivo')}
                            value={leg.fuel}
                            onChange={(fuel) => update({ fuel })}
                          />
                          <Text
                            id={`${prefix}-load`}
                            label={t('Predpostavka obremenitve')}
                            value={leg.load}
                            onChange={(load) => update({ load })}
                          />
                          <Field
                            name={`${prefix}-empty-return`}
                            label={t('Prazna povratna pot vključena')}
                          >
                            <select
                              id={`${prefix}-empty-return`}
                              required
                              value={leg.emptyReturn}
                              onChange={(e) =>
                                update({
                                  emptyReturn: choice<TransportLegDraft['emptyReturn']>(
                                    e.target.value,
                                  ),
                                })
                              }
                            >
                              <option value="">{t('Izrecno določi')}</option>
                              <option value="yes">{t('Da')}</option>
                              <option value="no">{t('Ne')}</option>
                            </select>
                          </Field>
                          <Text
                            id={`${prefix}-fuel-boundary`}
                            label={t('Meja goriva')}
                            value={leg.fuelBoundary}
                            onChange={(fuelBoundary) => update({ fuelBoundary })}
                          />
                        </div>
                        <PhysicalEvidenceSelect
                          id={`${prefix}-evidence`}
                          evidence={base.pool.evidence}
                          value={leg.evidenceIds}
                          onChange={(evidenceIds) => update({ evidenceIds })}
                        />
                        {legs.length > 1 && (
                          <Button
                            type="button"
                            variant="quiet"
                            onClick={() => setLegs(legs.filter((_, i) => i !== index))}
                          >
                            {t('Odstrani novo etapo ')}
                            {index + 1}
                          </Button>
                        )}
                      </fieldset>
                    );
                  })}
                  <Button
                    type="button"
                    variant="outline"
                    onClick={() => setLegs([...legs, emptyTransportLeg()])}
                    disabled={legs.length >= 128}
                  >
                    {t('Dodaj naslednjo etapo')}
                  </Button>
                </>
              )}
              {kind === 'service_life' && life.kind === 'service_life' && (
                <>
                  <Field name="physical-rsl-material" label={t('Materialna uporaba')}>
                    <select
                      id="physical-rsl-material"
                      required
                      value={life.materialId}
                      onChange={(e) => setLife({ ...life, materialId: e.target.value })}
                    >
                      <option value="">{t('Izberi material')}</option>
                      {materialOptions(base)}
                    </select>
                  </Field>
                  <Text
                    id="physical-rsl-years"
                    label={t('Življenjska doba v letih')}
                    value={life.years}
                    onChange={(years) => setLife({ ...life, years })}
                  />
                  <Field name="physical-rsl-nature" label={t('Narava življenjske dobe')}>
                    <select
                      id="physical-rsl-nature"
                      required
                      value={life.nature}
                      onChange={(e) =>
                        setLife({ ...life, nature: choice<typeof life.nature>(e.target.value) })
                      }
                    >
                      <option value="">{t('Izberi naravo')}</option>
                      <option value="declared_reference">{t('Navedena referenčna doba')}</option>
                      <option value="estimated_project">{t('Projektna ocena')}</option>
                    </select>
                  </Field>
                  <PhysicalEvidenceSelect
                    id="physical-rsl-evidence"
                    evidence={base.pool.evidence}
                    value={life.evidenceIds}
                    onChange={(evidenceIds) => setLife({ ...life, evidenceIds })}
                  />
                  <p>
                    {t(
                      'Spremeni samo življenjsko dobo izbranega materiala. Obstoječe druge dobe, poti, dogodki in nadomestitve se ohranijo; pogojev uporabe obrazec ne ugiba.',
                    )}
                  </p>
                </>
              )}
              {kind === 'event' && life.kind === 'event' && (
                <>
                  <Notice>
                    {t(
                      'Načrtovani poseg je izrecna projektna odločitev. Razlog, avtor in pripeti načrt ohranijo njeno sled; ta vnos ne trdi, da je dogodek izmerjeno ali odobreno izvorno dejstvo.',
                    )}
                  </Notice>
                  <Field name="physical-event-source" label={t('Obstoječa vgrajena instanca')}>
                    <select
                      id="physical-event-source"
                      required
                      value={life.sourceEventId}
                      onChange={(e) => setLife({ ...life, sourceEventId: e.target.value })}
                    >
                      <option value="">
                        {t('Izberi obstoječi dogodek vgradnje ali zamenjave')}
                      </option>
                      {physicalResource(base, 'lifecycle_plan')
                        ?.payload.events.filter((e) => e.new_instance_id)
                        .map((e) => (
                          <option key={e.id} value={e.id}>
                            {t(physicalEventLabels[e.event_type])}
                            {t(' · leto ')}
                            {e.time_years}
                            {t(' · delež')} {e.affected_fraction}
                          </option>
                        ))}
                    </select>
                  </Field>
                  <Field name="physical-event-type" label={t('Vrsta posega')}>
                    <select
                      id="physical-event-type"
                      required
                      value={life.eventType}
                      onChange={(e) =>
                        setLife({
                          ...life,
                          eventType: choice<typeof life.eventType>(e.target.value),
                        })
                      }
                    >
                      <option value="">{t('Izberi poseg')}</option>
                      <option value="replace">{t('Zamenjava')}</option>
                      <option value="refurbish">{t('Obnova')}</option>
                      <option value="remove">{t('Odstranitev')}</option>
                    </select>
                  </Field>
                  <Text
                    id="physical-event-year"
                    label={t('Čas posega od začetka ocene (leta)')}
                    value={life.years}
                    onChange={(years) => setLife({ ...life, years })}
                  />
                  <Text
                    id="physical-event-fraction"
                    label={t('Delež obstoječe postavke (0–1)')}
                    value={life.fraction}
                    onChange={(fraction) => setLife({ ...life, fraction })}
                  />
                  <Field name="physical-event-rule" label={t('Pravilo pripetega profila')}>
                    <select
                      id="physical-event-rule"
                      required
                      value={life.ruleId}
                      onChange={(e) => setLife({ ...life, ruleId: e.target.value })}
                    >
                      <option value="">{t('Izberi pravilo načrtovanega posega')}</option>
                      {base.profile.rules
                        .filter((r) => r.rule_kind === 'replacement_schedule')
                        .map((r) => (
                          <option key={r.rule_id} value={r.rule_id}>
                            {r.reference}
                          </option>
                        ))}
                    </select>
                  </Field>
                </>
              )}
              {kind === 'end_route' && life.kind === 'end_route' && (
                <>
                  <Field name="physical-end-existing" label={t('Nova ali obstoječa pot')}>
                    <select
                      id="physical-end-existing"
                      value={
                        life.previous
                          ? `${life.previous.materialId}:${life.previous.routeId}`
                          : 'new'
                      }
                      onChange={(e) => {
                        const route = physicalResource(
                          base,
                          'lifecycle_plan',
                        )?.payload.end_of_life_routes.find(
                          (r) => `${r.material_use_id}:${r.route_id}` === e.target.value,
                        );
                        setLife(
                          route
                            ? {
                                kind: 'end_route',
                                materialId: route.material_use_id,
                                routeId: route.route_id,
                                boundary: route.end_of_waste_boundary,
                                fraction: route.fraction,
                                factorIds: [...route.factor_observation_ids],
                                evidenceIds: [...route.evidence_ids],
                                previous: {
                                  materialId: route.material_use_id,
                                  routeId: route.route_id,
                                },
                              }
                            : {
                                kind: 'end_route',
                                materialId: '',
                                routeId: '',
                                boundary: '',
                                fraction: '',
                                factorIds: [],
                                evidenceIds: [],
                              },
                        );
                      }}
                    >
                      <option value="new">{t('Nova ločena pot')}</option>
                      {physicalResource(base, 'lifecycle_plan')?.payload.end_of_life_routes.map(
                        (r) => (
                          <option
                            key={`${r.material_use_id}:${r.route_id}`}
                            value={`${r.material_use_id}:${r.route_id}`}
                          >
                            {t('Nova revizija: ')}
                            {physicalMaterialLabel(base, r.material_use_id)} ·{' '}
                            {r.end_of_waste_boundary}
                            {t(' · delež ')}
                            {r.fraction}
                          </option>
                        ),
                      )}
                    </select>
                  </Field>
                  <Field name="physical-end-material" label={t('Materialna uporaba poti')}>
                    <select
                      id="physical-end-material"
                      required
                      value={life.materialId}
                      onChange={(e) => setLife({ ...life, materialId: e.target.value })}
                    >
                      <option value="">{t('Izberi material')}</option>
                      {materialOptions(base)}
                    </select>
                  </Field>
                  <Field
                    name="physical-end-factor"
                    label={t('Točni faktorji iste dokazane poti po koncu uporabe')}
                  >
                    <select
                      id="physical-end-factor"
                      multiple
                      required
                      value={life.factorIds}
                      onChange={(e) => {
                        const ids = Array.from(e.target.selectedOptions, (o) => o.value),
                          factors = ids.map((id) => base.pool.impacts.find((f) => f.id === id));
                        const routes = factors.map((f) => condition(f, 'route_id')),
                          boundaries = factors.map((f) => condition(f, 'end_of_waste_boundary'));
                        const route =
                          routes.length &&
                          routes.every((r) => typeof r === 'string' && r === routes[0])
                            ? routes[0]
                            : undefined;
                        const boundary =
                          boundaries.length &&
                          boundaries.every((b) => typeof b === 'string' && b === boundaries[0])
                            ? boundaries[0]
                            : undefined;
                        setLife({
                          ...life,
                          factorIds: ids,
                          routeId: typeof route === 'string' ? route : '',
                          boundary: typeof boundary === 'string' ? boundary : '',
                        });
                      }}
                    >
                      {base.pool.impacts
                        .filter(
                          (f) =>
                            f.declaration_state === 'declared' &&
                            f.value !== undefined &&
                            f.covered_module_ids.some((m) => /^C[1-4]$/u.test(m)) &&
                            typeof condition(f, 'route_id') === 'string' &&
                            typeof condition(f, 'end_of_waste_boundary') === 'string',
                        )
                        .map((f) => (
                          <option key={f.id} value={f.id}>
                            {physicalFactorLabel(base.pool, f)} ·{' '}
                            {String(condition(f, 'end_of_waste_boundary'))}
                          </option>
                        ))}
                    </select>
                  </Field>
                  {life.factorIds.length > 0 && (!life.routeId || !life.boundary) && (
                    <Notice tone="warning">
                      {t(
                        'Izbrani faktorji ne opredelijo ene točne poti in iste meje. Različne poti vnesi ločeno z izrecnimi deleži.',
                      )}
                    </Notice>
                  )}
                  <p>
                    {t('Meja konca statusa odpadka: ')}
                    {life.boundary || t('ni izbrana')}
                    {t('. Identiteta poti se pripne iz dokazano opredeljenega faktorja.')}
                  </p>
                  <Text
                    id="physical-end-fraction"
                    label={t('Delež odstranjene postavke za to pot (0–1)')}
                    value={life.fraction}
                    onChange={(fraction) => setLife({ ...life, fraction })}
                  />
                  <PhysicalEvidenceSelect
                    id="physical-end-evidence"
                    evidence={base.pool.evidence}
                    value={life.evidenceIds}
                    onChange={(evidenceIds) => setLife({ ...life, evidenceIds })}
                  />
                </>
              )}
              {kind === 'energy' && (
                <>
                  <Notice>
                    {t(
                      'Ta vnos je ločena BASE letna pot. Ne podvaja vhodov EXT. Izrecno določi vsako leto in njegov faktor; koristna potreba zahteva enkratno pretvorbo z dokazanim izkoristkom ali SCOP.',
                    )}
                  </Notice>
                  <Field name="physical-energy-existing" label={t('Energetski vir')}>
                    <select
                      id="physical-energy-existing"
                      required
                      value={energyChoice}
                      onChange={(e) => {
                        const id = e.target.value,
                          input = physicalResource(base, 'energy_inputs')?.payload.find(
                            (r) => r.id === id,
                          );
                        setEnergyChoice(id);
                        setEnergy(
                          input
                            ? {
                                kind: input.input_kind,
                                service: input.service_id,
                                carrier: input.carrier_id,
                                unitId: '',
                                years: input.year_values.map((r) => ({
                                  year: String(r.calendar_year),
                                  value: r.quantity.value,
                                  factorId: r.factor_observation_id,
                                  unitId: r.quantity.unit.unit_id,
                                })),
                                evidenceIds: [...input.evidence_ids],
                                modelEvidenceId:
                                  base.pool.evidence.find(
                                    (p) =>
                                      input.evidence_ids.includes(p.id) &&
                                      p.source_content_hash === input.model_input_hash,
                                  )?.id ?? '',
                                efficiency: input.conversion?.efficiency_or_scop ?? '',
                              }
                            : newEnergy(),
                        );
                      }}
                    >
                      <option value="">{t('Izberi način priprave')}</option>
                      <option value="new">{t('Nov ločen energetski vir')}</option>
                      {physicalResource(base, 'energy_inputs')?.payload.map((r) => (
                        <option key={r.id} value={r.id}>
                          {t('Nova revizija: ')}
                          {r.service_id} · {r.carrier_id} · {r.year_values.length} {t('let')}
                        </option>
                      ))}
                    </select>
                  </Field>
                  <Field name="physical-energy-kind" label={t('Vrsta energetskega podatka')}>
                    <select
                      id="physical-energy-kind"
                      required
                      value={energy.kind}
                      onChange={(e) =>
                        setEnergy({ ...energy, kind: choice<typeof energy.kind>(e.target.value) })
                      }
                    >
                      <option value="">{t('Izberi osnovo količine')}</option>
                      <option value="service_demand">{t('Koristna potreba')}</option>
                      <option value="delivered_energy">{t('Dobavljena energija')}</option>
                      <option value="metered_energy">{t('Merjena energija')}</option>
                    </select>
                  </Field>
                  <div className="form-grid">
                    <Text
                      id="physical-energy-service"
                      label={t('Storitev iz izvornih pogojev')}
                      value={energy.service}
                      onChange={(service) => setEnergy({ ...energy, service })}
                    />
                    <Text
                      id="physical-energy-carrier"
                      label={t('Energent iz izvornih pogojev')}
                      value={energy.carrier}
                      onChange={(carrier) => setEnergy({ ...energy, carrier })}
                    />
                    <Field
                      name="physical-energy-unit"
                      label={t('Skupna enota novih letnih vnosov')}
                    >
                      <select
                        id="physical-energy-unit"
                        value={energy.unitId}
                        onChange={(e) => setEnergy({ ...energy, unitId: e.target.value })}
                      >
                        <option value="">{t('Enoto določi za posamezno leto')}</option>
                        {unitOptions('energy')}
                      </select>
                    </Field>
                  </div>
                  {energy.kind === 'service_demand' && (
                    <Text
                      id="physical-energy-scop"
                      label={t('Izrecni izkoristek ali SCOP')}
                      value={energy.efficiency}
                      onChange={(efficiency) => setEnergy({ ...energy, efficiency })}
                    />
                  )}
                  <Button
                    type="button"
                    variant="outline"
                    disabled={
                      energy.years.length > 0 ||
                      !/^\d+$/u.test(base.project.reference_period.value) ||
                      Number(base.project.reference_period.value) > 401
                    }
                    onClick={() =>
                      setEnergy({
                        ...energy,
                        years: Array.from(
                          { length: Number(base.project.reference_period.value) },
                          (_, i) => ({
                            year: String(base.project.assessment_start_year + i),
                            value: '',
                            factorId: '',
                          }),
                        ),
                      })
                    }
                  >
                    {t('Pripravi prazne vnose za vsa leta')}
                  </Button>
                  {energy.years.map((row, index) => (
                    <fieldset key={row.year}>
                      <legend>
                        {t('Leto ')}
                        {row.year}
                      </legend>
                      <Text
                        id={`physical-energy-value-${index}`}
                        label={t('Količina energije za {0}', { 0: row.year })}
                        value={row.value}
                        onChange={(value) =>
                          setEnergy({
                            ...energy,
                            years: energy.years.map((r, i) => (i === index ? { ...r, value } : r)),
                          })
                        }
                      />
                      <Field
                        name={`physical-energy-unit-${index}`}
                        label={t('Enota energije za {0}', { 0: row.year })}
                      >
                        <select
                          id={`physical-energy-unit-${index}`}
                          required
                          value={row.unitId ?? energy.unitId}
                          onChange={(e) =>
                            setEnergy({
                              ...energy,
                              years: energy.years.map((r, i) =>
                                i === index ? { ...r, unitId: e.target.value } : r,
                              ),
                            })
                          }
                        >
                          <option value="">{t('Izrecno izberi enoto')}</option>
                          {unitOptions('energy')}
                        </select>
                      </Field>
                      <PhysicalFactorSelect
                        id={`physical-energy-factor-${index}`}
                        pool={base.pool}
                        module="B6"
                        value={row.factorId}
                        onChange={(factorId) =>
                          setEnergy({
                            ...energy,
                            years: energy.years.map((r, i) =>
                              i === index ? { ...r, factorId } : r,
                            ),
                          })
                        }
                      />
                    </fieldset>
                  ))}
                  <PhysicalEvidenceSelect
                    id="physical-energy-evidence"
                    evidence={base.pool.evidence}
                    value={energy.evidenceIds}
                    onChange={(evidenceIds) => setEnergy({ ...energy, evidenceIds })}
                  />
                  <Field
                    name="physical-energy-model"
                    label={t('Dokazilo izvirnika energetskega modela')}
                  >
                    <select
                      id="physical-energy-model"
                      required
                      value={energy.modelEvidenceId}
                      onChange={(e) => setEnergy({ ...energy, modelEvidenceId: e.target.value })}
                    >
                      <option value="">{t('Izberi točno izvorno dokazilo')}</option>
                      {base.pool.evidence
                        .filter((e) => energy.evidenceIds.includes(e.id))
                        .map((e) => (
                          <option key={e.id} value={e.id}>
                            {e.source_text.slice(0, 150)}
                          </option>
                        ))}
                    </select>
                  </Field>
                </>
              )}
              {kind && (
                <>
                  <Text
                    id="physical-input-reason"
                    label={t('Razlog in omejitve nove revizije')}
                    value={reason}
                    onChange={setReason}
                  />
                  <ErrorNotice error={save.error ?? more.error} />
                  <div className="button-row">
                    <Button disabled={save.isPending || !reason.trim()}>
                      {t('Shrani fizične vhode kot novo revizijo')}
                    </Button>
                    <Button
                      type="button"
                      variant="quiet"
                      onClick={() => {
                        setBase(null);
                        prepared.reset();
                      }}
                    >
                      {t('Zapri in ohrani shranjene vire')}
                    </Button>
                  </div>
                </>
              )}
            </form>
            <Button
              type="button"
              variant="outline"
              onClick={() => {
                setBase(null);
                prepared.reset();
                open.reset();
              }}
            >
              {t('Odpri novo trenutno stanje za nov vnos')}
            </Button>
          </fieldset>
        </section>
      )}
      {save.isSuccess && !base && (
        <p role="status">
          {t('Nova revizija je shranjena. Pregledi in obstoječi scenariji ostanejo ločeni.')}{' '}
          <Link to="../alternatives">{t('Pripravi fizično alternativo.')}</Link>
        </p>
      )}
    </Panel>
  );
}
