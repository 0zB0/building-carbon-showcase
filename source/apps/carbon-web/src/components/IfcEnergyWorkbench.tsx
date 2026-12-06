import { lazy, Suspense, useEffect, useRef, useState } from 'react';
import { useQueries, useQuery } from '@tanstack/react-query';
import { useParams } from 'react-router';
import {
  BarChart3,
  Box,
  Copy,
  Download,
  Play,
  Save,
  Flame,
  Snowflake,
  Droplets,
  Thermometer,
  Wind,
  RefreshCw,
  Sun,
  Gauge,
  Trees,
  Leaf,
  Zap,
  PlugZap,
  ArrowUpRight,
  BrickWall,
  PanelsTopLeft,
  DoorOpen,
  Layers,
  House,
  Landmark,
  Mountain,
  CircleOff,
  CircleHelp,
  Ruler,
  Euro,
  type LucideIcon,
} from 'lucide-react';
import { useApp } from '../auth';
import { useProject } from '../App';
import { t, useLocale, getLocale } from '../i18n';
import { Button, Busy, ErrorNotice, Field, Notice, Panel } from './ui';
import { useWorkbenchSession } from './WorkbenchSession';
import { buildEnergyModel, readThermalIfc } from '../domain/buildingEnergyModel';
import type { BuildingEnergyModel, EnergyElementSource } from '../domain/buildingEnergyModel';
import {
  ENERGY_ENGINE,
  defaultConductivities,
  elementU,
  energyReadiness,
  heatingKinds,
  heatingNames,
  newEnergyDraft,
  validateEnergyDraft,
} from '../domain/buildingEnergy';
import type {
  BuildingEnergyDraft,
  EnergyParameters,
  EnergyResult,
  EnergySurfaceInput,
  EnergyWeather,
  HeatingKind,
} from '../domain/buildingEnergy';
import {
  MARIBOR_WEATHER_HASH,
  readMariborWeather,
  runBuildingEnergy,
} from '../domain/buildingEnergyRun';
import type { OrganizerPackage, OrganizerVariant } from '../domain/organizerPackage';
import type { AssemblyScenario } from '../domain/organizerAssemblies';
import type { ModelScenario } from '../domain/modelScenarios';
import { readOrganizerPackage } from '../domain/organizerPackage';
import { readWorkbenchState } from '../domain/workbenchPersistence';
import { GeometryCache } from '../viewers/geometryCache';
import { downloadBlob } from '../domain/canonical';
import { hashEnergyRecord } from '../domain/buildingEnergyHash';
import { BuildingEnergyCharts } from './BuildingEnergyCharts';
import { ThermalMaterialCatalogue } from './ThermalMaterialCatalogue';
import { THERMAL_CATALOG_VERSION } from '../domain/materialThermalCatalog';
import { OPENING_THERMAL_VERSION } from '../domain/openingThermalCatalog';
import './IfcEnergyWorkbench.css';

const Canvas = lazy(() => import('../viewers/StudyModelCanvas'));
const monthNames = [
  'Jan',
  'Feb',
  'Mar',
  'Apr',
  'Maj',
  'Jun',
  'Jul',
  'Avg',
  'Sep',
  'Okt',
  'Nov',
  'Dec',
];
const number = (value: number | null, decimals = 1) =>
  value === null
    ? '—'
    : new Intl.NumberFormat(getLocale(), {
        maximumFractionDigits: decimals,
      }).format(value);
type NumericKey = {
  [K in keyof EnergyParameters]: EnergyParameters[K] extends number | null ? K : never;
}[keyof EnergyParameters];

export function IfcEnergyWorkbench({
  data,
  packageHash,
  variantId,
  onVariantChange,
  assemblies,
  legacy,
  readOnly = false,
}: {
  data: OrganizerPackage;
  packageHash: string;
  variantId?: string;
  onVariantChange?: (id: string) => void;
  assemblies?: AssemblyScenario;
  legacy?: ModelScenario;
  readOnly?: boolean;
}) {
  useLocale();
  const { api } = useApp();
  const [localVariant, setLocalVariant] = useState(data.variants[0].id);
  const selected =
    data.variants.find((v) => v.id === (variantId ?? localVariant)) ?? data.variants[0];
  const sources = useQueries({
    queries: data.variants.map((variant) => ({
      queryKey: ['ifc-thermal-source', variant.ifc.content_hash],
      staleTime: Infinity,
      queryFn: async ({ signal }: { signal: AbortSignal }) =>
        readThermalIfc(
          await (
            await api.artifact(variant.ifc.artifact_id, variant.ifc.content_hash, {
              signal,
              maxBytes: 16 * 1024 * 1024,
            })
          ).text(),
          variant,
        ),
    })),
  });
  const model = useQuery({
    queryKey: [
      'ifc-energy-model',
      THERMAL_CATALOG_VERSION,
      OPENING_THERMAL_VERSION,
      packageHash,
      selected.id,
      JSON.stringify(assemblies ?? null),
      JSON.stringify(legacy ?? null),
      sources.map((q) => q.data?.evidence.sourceHash ?? '').join(','),
    ],
    enabled: sources.every((q) => !!q.data),
    queryFn: () =>
      buildEnergyModel(
        data,
        packageHash,
        selected,
        Object.fromEntries(data.variants.map((v, i) => [v.id, sources[i].data])),
        assemblies,
        legacy,
      ),
  });
  const weather = useQuery({
    queryKey: ['maribor-tmy', MARIBOR_WEATHER_HASH],
    queryFn: ({ signal }) => readMariborWeather(signal),
    staleTime: Infinity,
  });
  return (
    <div className="ifc-energy-workbench">
      <Panel>
        <div className="energy-section-heading">
          <h2>
            <BarChart3 size={21} aria-hidden="true" /> {t('Energijska simulacija IFC-stavbe')}
          </h2>
          <Field name="energy-ifc-variant" label={t('Izbrani IFC-model')}>
            <select
              id="energy-ifc-variant"
              value={selected.id}
              disabled={!!variantId && !onVariantChange}
              onChange={(event) =>
                onVariantChange
                  ? onVariantChange(event.target.value)
                  : setLocalVariant(event.target.value)
              }
            >
              {data.variants.map((variant) => (
                <option key={variant.id} value={variant.id}>
                  {variant.name}
                </option>
              ))}
            </select>
          </Field>
        </div>
        <p>
          {t(
            'Maribor · tipično vremensko leto PVGIS · urna orientacijska bilanca. Površine, elementi in materialni sloji so vezani na izbrani IFC; manjkajoče lastnosti dopolni kot projektne predpostavke.',
          )}
        </p>
        <details className="technical">
          <summary>{t('Model, vremenski vir in meje simulacije')}</summary>
          <p>
            IFC SHA-256: <code>{selected.ifc.content_hash}</code>
          </p>
          <p>
            {t('Prostori IfcSpace')}: {selected.model.spaceCount} · {t('Elementi')}:{' '}
            {selected.model.elements.length}
          </p>
          <p>
            {t(
              'Izračun uporablja en temperaturni prostor, stalne izkoristke in urno bilanco brez toplotne akumulacije stavbe. Toplotni mostovi, vlaga, lokalna senca in podroben prenos skozi zemljino niso modelirani. Barvni prikaz ni termografija. Rezultat ni energetska izkaznica ali izračun EnergyPlus.',
            )}
          </p>
          <a
            href="https://joint-research-centre.ec.europa.eu/photovoltaic-geographical-information-system-pvgis/using-pvgis-5/pvgis-5-tools/pvgis-typical-meteorological-year-tmy-generator_en"
            target="_blank"
            rel="noreferrer"
          >
            {t('Vir: PVGIS, Evropska komisija')}
          </a>
        </details>
        <ErrorNotice error={sources.find((q) => q.error)?.error ?? model.error ?? weather.error} />
      </Panel>
      <ThermalMaterialCatalogue data={data} />
      {model.data ? (
        <EnergyEditor
          key={model.data.modelHash}
          model={model.data}
          variant={selected}
          weather={weather.data}
          readOnly={readOnly}
        />
      ) : (
        !model.error &&
        !sources.some((q) => q.error) && (
          <Busy>{t('Berem toplotni ovoj iz pripetega IFC-modela …')}</Busy>
        )
      )}
    </div>
  );
}

/** Connected native assessments retain the source model identity rather than
 * silently switching to an OSM archetype or a different project. */
export function ConnectedIfcEnergy() {
  const { project } = useProject();
  const session = useWorkbenchSession();
  const { api } = useApp();
  const origin = session.journey.assessmentOrigin;
  const source = useQuery({
    queryKey: ['connected-energy-source', origin?.sourceProjectId, origin?.sourceHash],
    enabled: !!origin,
    queryFn: async ({ signal }) => {
      const head = await api.getWorkbenchState(origin!.sourceProjectId, signal);
      if (!head.state_artifact) throw new Error('Izvorni pregled IFC ni dostopen.');
      const state = readWorkbenchState(
        await (
          await api.artifact(head.state_artifact.artifact_id, head.state_artifact.content_hash, {
            signal,
          })
        ).text(),
        origin!.sourceProjectId,
      );
      const pin = state.journey?.organizerPackage?.source;
      if (!pin || pin.content_hash !== origin!.sourceHash)
        throw new Error('Izvorni paket se je spremenil. Ponovno poveži računski kontekst.');
      const data = readOrganizerPackage(
        await (await api.artifact(pin.artifact_id, pin.content_hash, { signal })).text(),
        origin!.sourceProjectId,
      );
      return {
        data,
        assemblies: state.journey?.organizerAssemblies,
        legacy: state.journey?.organizerScenario,
      };
    },
  });
  if (!origin) return null;
  if (source.error) return <ErrorNotice error={source.error} />;
  if (!source.data) return <Busy>{t('Odpiram izvorni IFC-model …')}</Busy>;
  return (
    <IfcEnergyWorkbench
      {...source.data}
      packageHash={origin.sourceHash}
      variantId={origin.variantId}
      readOnly={project.status !== 'active'}
    />
  );
}

const numericVisuals: Record<string, [LucideIcon, string]> = {
  'energy-param-volumeM3': [Box, 'volume'],
  'energy-param-heatingC': [Thermometer, 'heat'],
  'energy-param-coolingC': [Snowflake, 'cool'],
  'energy-param-airChanges': [Wind, 'water'],
  'energy-param-heatRecovery': [RefreshCw, 'green'],
  'energy-param-internalGainsW': [Sun, 'heat'],
  'energy-param-coolingSeer': [Gauge, 'cool'],
  'energy-efficiency-gas': [Flame, 'heat'],
  'energy-efficiency-wood': [Trees, 'green'],
  'energy-efficiency-pellets': [Leaf, 'green'],
  'energy-efficiency-heatpump': [RefreshCw, 'cool'],
  'energy-efficiency-electric': [Zap, 'solar'],
  'energy-param-electricityPrice': [PlugZap, 'solar'],
  'energy-param-exportPrice': [ArrowUpRight, 'solar'],
  'energy-fuel-price-gas': [Flame, 'heat'],
  'energy-fuel-price-wood': [Trees, 'green'],
  'energy-fuel-price-pellets': [Leaf, 'green'],
};

function elementVisual(
  element?: Pick<EnergyElementSource, 'kind' | 'predefinedType'>,
): [LucideIcon, string] {
  if (element?.kind === 'IFCWINDOW') return [PanelsTopLeft, 'cool'];
  if (element?.kind === 'IFCDOOR') return [DoorOpen, 'hot-water'];
  if (element?.kind === 'IFCWALL') return [BrickWall, 'heat'];
  if (element?.kind === 'IFCFOOTING') return [Landmark, 'volume'];
  if (element?.kind === 'IFCROOF' || element?.predefinedType === '.ROOF.') return [House, 'solar'];
  if (element?.kind === 'IFCSLAB') return [Layers, 'green'];
  return [Box, 'volume'];
}

const boundaryIcons: Record<EnergySurfaceInput['boundary'], LucideIcon> = {
  outside: Wind,
  ground: Mountain,
  excluded: CircleOff,
  unresolved: CircleHelp,
};

function Numeric({
  name,
  label,
  value,
  onChange,
  min = 0,
  max = 1e8,
  step = 'any',
  help,
}: {
  name: string;
  label: string;
  value: number | null;
  onChange: (n: number | null) => void;
  min?: number;
  max?: number;
  step?: string;
  help?: string;
}) {
  const visual = numericVisuals[name];
  const Icon = visual?.[0];
  const field = (
    <Field
      name={name}
      label={t(label)}
      help={help ? t(help) : undefined}
      icon={Icon ? <Icon size={16} aria-hidden="true" /> : undefined}
    >
      <input
        id={name}
        type="number"
        min={min}
        max={max}
        step={step}
        value={value ?? ''}
        onChange={(event) =>
          onChange(event.target.value === '' ? null : Number(event.target.value))
        }
      />
    </Field>
  );
  return visual ? (
    <div className={`energy-input-card energy-tone-${visual[1]}`}>{field}</div>
  ) : (
    field
  );
}
function MonthlyInputs({
  id,
  title,
  values,
  onChange,
}: {
  id: string;
  title: string;
  values: (number | null)[];
  onChange: (values: (number | null)[]) => void;
}) {
  const [annual, setAnnual] = useState<number | null>(null);
  return (
    <div className="energy-monthly-inputs">
      <h3>{t(title)}</h3>
      <div className="energy-annual-fill">
        <Numeric
          name={`${id}-annual`}
          label="Letna količina za razporeditev"
          value={annual}
          onChange={setAnnual}
        />
        <Button
          type="button"
          variant="outline"
          disabled={annual === null || annual < 0}
          onClick={() =>
            onChange(
              [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31].map(
                (days) => (annual! * days) / 365,
              ),
            )
          }
        >
          {t('Razporedi enakomerno po dnevih')}
        </Button>
      </div>
      <p className="muted">
        {t(
          'Razporeditev letne količine je predpostavka. Mesečne vrednosti lahko popraviš po računih ali meritvah; znotraj meseca je poraba enakomerno razdeljena po urah.',
        )}
      </p>
      <div className="energy-month-input-grid">
        {values.map((value, i) => (
          <Numeric
            key={i}
            name={`${id}-${i}`}
            label={monthNames[i]}
            value={value}
            onChange={(n) => onChange(values.map((v, j) => (j === i ? n : v)))}
          />
        ))}
      </div>
    </div>
  );
}

function EnergyEditor({
  model,
  variant,
  weather,
  readOnly,
}: {
  model: BuildingEnergyModel;
  variant: OrganizerVariant;
  weather?: EnergyWeather;
  readOnly: boolean;
}) {
  const session = useWorkbenchSession();
  const { projectId } = useParams();
  const stored = session.journey.buildingEnergy;
  const index = stored?.drafts.findIndex((d) => d.modelHash === model.modelHash) ?? -1;
  const [slot, setSlot] = useState(index);
  const [draft, setDraft] = useState<BuildingEnergyDraft>(() =>
    structuredClone(index >= 0 ? stored!.drafts[index] : newEnergyDraft(model)),
  );
  const [selected, setSelected] = useState<string | null>(null);
  const [show3d, setShow3d] = useState(false);
  const [cache] = useState(() => new GeometryCache());
  const [query, setQuery] = useState('');
  const [kind, setKind] = useState<HeatingKind>('heatpump');
  const [running, setRunning] = useState(false),
    [saving, setSaving] = useState(false);
  const [error, setError] = useState<unknown>(null);
  const [result, setResult] = useState<{
    data: EnergyResult;
    inputHash: string;
    input: BuildingEnergyDraft;
  } | null>(null);
  const [reference, setReference] = useState<EnergyResult | null>(null);
  const [saved, setSaved] = useState(false);
  const flight = useRef<AbortController | null>(null);
  useEffect(
    () => () => {
      flight.current?.abort();
      cache.clear();
    },
    [cache],
  );
  const dirty =
    JSON.stringify(draft) !==
    JSON.stringify(slot >= 0 ? stored?.drafts[slot] : newEnergyDraft(model));
  useEffect(() => {
    if (!dirty) return;
    const warn = (event: BeforeUnloadEvent) => {
      event.preventDefault();
      event.returnValue = '';
    };
    window.addEventListener('beforeunload', warn);
    return () => window.removeEventListener('beforeunload', warn);
  }, [dirty]);
  function change(update: (d: BuildingEnergyDraft) => BuildingEnergyDraft) {
    setDraft(update);
    setResult(null);
    setError(null);
    setSaved(false);
  }
  function parameter<K extends keyof EnergyParameters>(key: K, value: EnergyParameters[K]) {
    change((d) => ({ ...d, parameters: { ...d.parameters, [key]: value } }));
  }
  function surface(
    id: string,
    key: keyof EnergySurfaceInput,
    value: EnergySurfaceInput[keyof EnergySurfaceInput],
  ) {
    change((d) => ({
      ...d,
      surfaces: { ...d.surfaces, [id]: { ...d.surfaces[id], [key]: value } },
    }));
  }
  const disabled = readOnly || running || saving || session.persistence === 'error';
  const p = draft.parameters;
  let issues: string[] = [];
  try {
    issues = energyReadiness(model, draft);
  } catch (failure) {
    issues = [
      failure instanceof Error ? failure.message : 'Neveljavni vhodi energijske simulacije.',
    ];
  }
  const selectedElement = model.elements.find((e) => e.globalId === selected);
  const selectedInput = selectedElement ? draft.surfaces[selectedElement.globalId] : null;
  const materials = [
    ...new Map(model.elements.flatMap((e) => e.layers.map((l) => [l.key, l] as const))).values(),
  ];
  const materialDefaults = defaultConductivities(model);
  const visibleElements = model.elements.filter((e) =>
    `${e.tag} ${e.name} ${e.storey} ${e.layers.map((l) => l.material).join(' ')}`
      .toLocaleLowerCase()
      .includes(query.toLocaleLowerCase()),
  );
  const conduction = model.elements.map((e) => {
    const s = draft.surfaces[e.globalId],
      u = elementU(e, draft);
    return {
      id: e.globalId,
      value:
        s &&
        s.boundary !== 'excluded' &&
        s.boundary !== 'unresolved' &&
        s.areaM2 !== null &&
        u !== null
          ? s.areaM2 * u * (s.boundary === 'ground' ? s.groundFactor : 1)
          : null,
    };
  });
  const maxH = Math.max(1, ...conduction.map((e) => e.value ?? 0));
  const palette = [0xf5db82, 0xeeb15a, 0xe78a4d, 0xd65a43, 0xa63435];
  const colors = [0x92999c, ...palette].map((color, i) => ({
    color,
    guids: conduction
      .filter((e) =>
        i === 0
          ? e.value === null
          : e.value !== null && Math.min(4, Math.floor((e.value / maxH) * 5)) === i - 1,
      )
      .map((e) => e.id),
  }));
  const numeric = (key: NumericKey, label: string, min = 0, max = 1e8, help?: string) => (
    <Numeric
      key={key}
      name={`energy-param-${key}`}
      label={label}
      value={p[key] as number | null}
      min={min}
      max={max}
      help={help}
      onChange={(n) => parameter(key, n as EnergyParameters[typeof key])}
    />
  );
  async function save() {
    if (disabled) return;
    setSaving(true);
    setError(null);
    try {
      validateEnergyDraft(draft);
      const drafts = [...(stored?.drafts ?? [])];
      if (slot >= 0) drafts[slot] = structuredClone(draft);
      else drafts.push(structuredClone(draft));
      if (drafts.length > 20) throw new Error('Največ 20 shranjenih energijskih scenarijev.');
      await session.saveJourney({
        ...session.journey,
        buildingEnergy: { version: 1, packageHash: model.packageHash, drafts },
      });
      if (slot < 0) setSlot(drafts.length - 1);
      setSaved(true);
    } catch (failure) {
      setError(failure);
    } finally {
      setSaving(false);
    }
  }
  async function run() {
    if (running || issues.length || !weather) return;
    const abort = new AbortController();
    flight.current = abort;
    setRunning(true);
    setError(null);
    try {
      const input = structuredClone(draft);
      const inputHash = (
        await hashEnergyRecord({
          engine: ENERGY_ENGINE,
          modelHash: model.modelHash,
          weatherHash: MARIBOR_WEATHER_HASH,
          input,
        })
      ).content_hash;
      const value = await runBuildingEnergy(model, input, weather, abort.signal);
      if (value.modelHash !== model.modelHash || value.ifcHash !== model.ifcHash)
        throw new Error('Rezultat ne pripada trenutnemu IFC-modelu.');
      setResult({ data: value, inputHash, input });
    } catch (failure) {
      if (!abort.signal.aborted) setError(failure);
    } finally {
      setRunning(false);
      flight.current = null;
    }
  }
  async function exportResult() {
    if (!result || !weather) return;
    try {
      const report = await hashEnergyRecord({
        version: 1,
        projectId,
        model,
        input: result.input,
        inputHash: result.inputHash,
        weather: {
          id: weather.id,
          sourceUrl: weather.sourceUrl,
          sourceSha256: weather.sourceSha256,
          contentHash: MARIBOR_WEATHER_HASH,
        },
        result: result.data,
      });
      downloadBlob(
        new Blob([JSON.stringify(report, null, 2)], { type: 'application/json' }),
        'ifc-energy-simulation.json',
      );
    } catch (failure) {
      setError(failure);
    }
  }
  return (
    <>
      <Panel>
        <div className="energy-section-heading">
          <h2>{t('Scenariji istega IFC-modela')}</h2>
          <div className="actions">
            <Button
              variant="outline"
              disabled={running || saving}
              onClick={() => {
                const next =
                  draft.modelHash === model.modelHash
                    ? structuredClone(draft)
                    : newEnergyDraft(model);
                next.label = t('Nov energijski scenarij');
                next.acknowledged = false;
                setDraft(next);
                setSlot(-1);
                setResult(null);
                setSaved(false);
              }}
            >
              <Copy size={16} />
              {t('Nov scenarij')}
            </Button>
          </div>
        </div>
        <div className="form-grid">
          <Field name="energy-draft-label" label={t('Ime energijskega scenarija')}>
            <input
              id="energy-draft-label"
              maxLength={200}
              disabled={disabled}
              value={draft.label}
              onChange={(event) => change((d) => ({ ...d, label: event.target.value }))}
            />
          </Field>
          <Field name="energy-saved-scenario" label={t('Shranjeni energijski scenariji')}>
            <select
              id="energy-saved-scenario"
              value={slot}
              disabled={running || saving}
              onChange={(event) => {
                const at = Number(event.target.value);
                setSlot(at);
                setDraft(structuredClone(at >= 0 ? stored!.drafts[at] : newEnergyDraft(model)));
                setResult(null);
                setSaved(false);
              }}
            >
              <option value={-1}>{t('Neshranjeni scenarij')}</option>
              {stored?.drafts.map((d, i) =>
                d.variantId === model.variantId ? (
                  <option key={i} value={i}>
                    {d.label}
                    {d.modelHash !== model.modelHash ? ' · ' + t('Model je spremenjen') : ''}
                  </option>
                ) : null,
              )}
            </select>
          </Field>
        </div>
        <p className="muted">
          {t(
            'Sprememba IFC-ja ali shranjene materialne sestave zahteva nov energijski scenarij. Stari vhodi ostanejo shranjeni; rezultat se po spremembi vhodov odstrani.',
          )}
        </p>
      </Panel>
      <Panel>
        <div className="energy-section-heading">
          <h2>{t('Toplotni ovoj in dejanski elementi IFC')}</h2>
          <Button variant="outline" onClick={() => setShow3d((v) => !v)}>
            <Box size={16} />
            {show3d ? t('Skrij 3D-pregled izgub') : t('Prikaži 3D-pregled izgub')}
          </Button>
        </div>
        {show3d && (
          <div className="energy-model-stage">
            <Suspense fallback={<Busy>{t('Pripravljam 3D-model …')}</Busy>}>
              <Canvas
                variant={variant}
                selected={selected}
                visible={null}
                colors={colors}
                onPick={(id) =>
                  setSelected(id && model.elements.some((e) => e.globalId === id) ? id : null)
                }
                cache={cache}
              />
            </Suspense>
            <p>
              {t(
                'Barve prikazujejo U × A po elementih [W/K]: rumeno manj, rdeče več, sivo neopredeljeno ali izločeno, modro izbrani element. Geometrija ostaja izvirna; to ni prikaz površinskih temperatur.',
              )}
            </p>
          </div>
        )}
        <p>
          {t(
            'Površine se berejo iz količin IFC in se ne seštevajo po materialnih slojih. Mejo proti zraku ali zemljini preveri za vsak element; notranje elemente izloči. U lahko vneseš neposredno ali ga izračunaš iz debelin in λ slojev.',
          )}
        </p>
        <fieldset disabled={disabled}>
          <div className="energy-section-heading">
            <Field name="energy-element-search" label={t('Poišči element ovoja')}>
              <input
                id="energy-element-search"
                value={query}
                onChange={(e) => setQuery(e.target.value)}
              />
            </Field>
            <Button
              type="button"
              variant="outline"
              onClick={() =>
                change((d) => ({
                  ...d,
                  acknowledged: false,
                  assumptionNote:
                    d.assumptionNote +
                    ' ' +
                    t(
                      'Elementi brez opredeljene toplotne meje so izločeni iz tega izbranega ovoja.',
                    ),
                  surfaces: Object.fromEntries(
                    Object.entries(d.surfaces).map(([id, s]) => [
                      id,
                      s.boundary === 'unresolved' ? { ...s, boundary: 'excluded' } : s,
                    ]),
                  ),
                }))
              }
            >
              {t('Izloči neopredeljene elemente')}
            </Button>
          </div>
          <div className="energy-table-scroll energy-envelope-table">
            <table className="energy-elements-table">
              <caption>{t('Elementi izbranega IFC-modela in vhodni podatki ovoja')}</caption>
              <thead>
                <tr>
                  {[
                    { label: t('Element'), Icon: Box },
                    { label: t('Meja'), Icon: Wind },
                    { label: t('Površina [m²]'), Icon: Ruler },
                    { label: t('Vneseni U [W/m²K]'), Icon: Thermometer },
                    { label: t('Uporabljeni U'), Icon: Gauge },
                    { label: t('U × A [W/K]'), Icon: Flame },
                  ].map(({ label, Icon }) => (
                    <th key={label}>
                      <span className="energy-table-label">
                        <Icon size={14} aria-hidden="true" />
                        {label}
                      </span>
                    </th>
                  ))}
                </tr>
              </thead>
              <tbody>
                {visibleElements.map((e) => {
                  const s = draft.surfaces[e.globalId],
                    u = elementU(e, draft);
                  if (!s) return null;
                  const [ElementIcon, tone] = elementVisual(e);
                  const BoundaryIcon = boundaryIcons[s.boundary];
                  return (
                    <tr
                      key={e.globalId}
                      className={`energy-element-row energy-tone-${tone} ${selected === e.globalId ? 'energy-selected-row' : ''}`}
                    >
                      <th>
                        <button
                          type="button"
                          className="energy-element-link"
                          onClick={() => setSelected(e.globalId)}
                          aria-pressed={selected === e.globalId}
                        >
                          <ElementIcon size={17} aria-hidden="true" />
                          <span>
                            {e.tag} · {e.name}
                          </span>
                        </button>
                        <small>
                          {e.storey} ·{' '}
                          {e.isExternal === null
                            ? t('IsExternal ni določen')
                            : e.isExternal
                              ? t('IFC: zunanji element')
                              : t('IFC: notranji element')}
                        </small>
                      </th>
                      <td>
                        <div className={`energy-boundary energy-boundary-${s.boundary}`}>
                          <BoundaryIcon size={16} aria-hidden="true" />
                          <select
                            aria-label={t('Toplotna meja: {0}', { 0: e.tag })}
                            value={s.boundary}
                            onChange={(event) =>
                              surface(
                                e.globalId,
                                'boundary',
                                event.target.value as EnergySurfaceInput['boundary'],
                              )
                            }
                          >
                            <option value="unresolved">{t('Neopredeljeno')}</option>
                            <option value="outside">{t('Zunanji zrak')}</option>
                            <option value="ground">{t('Zemljina')}</option>
                            <option value="excluded">{t('Izločeno')}</option>
                          </select>
                        </div>
                      </td>
                      <td>
                        <input
                          type="number"
                          min={0.000001}
                          step="any"
                          aria-label={t('Površina: {0}', { 0: e.tag })}
                          disabled={s.boundary === 'excluded'}
                          value={s.areaM2 ?? ''}
                          onChange={(event) =>
                            surface(
                              e.globalId,
                              'areaM2',
                              event.target.value === '' ? null : Number(event.target.value),
                            )
                          }
                        />
                        <small>
                          {s.areaM2 === e.areaM2 && e.areaRef
                            ? `IFC ${e.areaRef}`
                            : t('Ročni vnos')}
                        </small>
                      </td>
                      <td>
                        <input
                          type="number"
                          min={0.0001}
                          step="any"
                          aria-label={t('U-vrednost: {0}', { 0: e.tag })}
                          disabled={s.boundary === 'excluded'}
                          value={s.uValue ?? ''}
                          placeholder={u === null ? '—' : number(u, 3)}
                          onChange={(event) =>
                            surface(
                              e.globalId,
                              'uValue',
                              event.target.value === '' ? null : Number(event.target.value),
                            )
                          }
                        />
                        {e.openingReference && (
                          <small>
                            {s.uValue === e.openingReference.uValue
                              ? `${t('Referenčna predpostavka')} · ${e.openingReference.symbol}`
                              : s.uValue === e.sourceU && e.uRef
                                ? t('Podatek iz IFC-ja')
                                : t('Ročni vnos')}
                          </small>
                        )}
                      </td>
                      <td>{s.boundary === 'excluded' ? '—' : number(u, 3)}</td>
                      <td>
                        {number(conduction.find((c) => c.id === e.globalId)?.value ?? null, 2)}
                      </td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
          {selectedElement && selectedInput && (
            <div className="energy-element-inspector">
              <h3>
                {selectedElement.tag} · {selectedElement.name}
              </h3>
              <code>{selectedElement.globalId}</code>
              <p>
                {selectedElement.layers
                  .map(
                    (l) =>
                      `${l.material}${l.thicknessM !== null ? ' · ' + number(l.thicknessM * 1000) + ' mm' : ''}`,
                  )
                  .join(' → ')}
              </p>
              {selectedElement.openingReference && (
                <Notice>
                  {t('Referenčna vrednost celotnega izdelka')}:{' '}
                  {selectedElement.openingReference.symbol} ={' '}
                  {number(selectedElement.openingReference.uValue, 3)} W/(m²K).{' '}
                  <a
                    href={selectedElement.openingReference.sourceUrl}
                    target="_blank"
                    rel="noreferrer"
                  >
                    {selectedElement.openingReference.sourceTitle}
                  </a>
                  <p>{t(selectedElement.openingReference.note)}</p>
                  <small>{selectedElement.openingReference.sourceLocator}</small>
                </Notice>
              )}
              {selectedElement.hostGlobalId && (
                <p className="muted">
                  {t('Gostiteljski element iz IFC-ja')}: <code>{selectedElement.hostGlobalId}</code>
                </p>
              )}
              {selectedElement.changedAssembly && (
                <Notice>
                  {t(
                    'Uporabljena je shranjena predlagana sestava. Izvorni U se pri spremenjenih slojih ne prevzame.',
                  )}
                </Notice>
              )}
              <div className="form-grid">
                <Numeric
                  name="energy-element-azimuth"
                  label="Orientacija elementa [° od severa]"
                  value={selectedInput.azimuthDeg}
                  min={0}
                  max={360}
                  onChange={(n) => surface(selectedElement.globalId, 'azimuthDeg', n)}
                />
                <Numeric
                  name="energy-element-g"
                  label="g-vrednost zasteklitve"
                  value={selectedInput.gValue}
                  min={0}
                  max={1}
                  onChange={(n) => surface(selectedElement.globalId, 'gValue', n)}
                />
                <Numeric
                  name="energy-element-shade"
                  label="Faktor prepustnosti senčenja [0–1]"
                  value={selectedInput.shading}
                  min={0}
                  max={1}
                  onChange={(n) => surface(selectedElement.globalId, 'shading', n ?? 0)}
                />
                <Numeric
                  name="energy-element-ground"
                  label="Redukcijski faktor za zemljino [0–1]"
                  value={selectedInput.groundFactor}
                  min={0}
                  max={1}
                  onChange={(n) => surface(selectedElement.globalId, 'groundFactor', n ?? 0)}
                />
              </div>
            </div>
          )}
          <details className="technical">
            <summary>{t('Toplotna prevodnost materialov λ in sestave ovoja')}</summary>
            <p>
              {t(
                'λ je v W/(m·K). Neposredno vneseni U ima prednost. Pri izračunu iz slojev se uporabi R površin + vsota d/λ; armatura brez lastne debeline se ne obravnava kot dodaten zaporedni sloj. Tak model ne zajame njenih toplotnih mostov.',
              )}
            </p>
            <Button
              type="button"
              variant="outline"
              disabled={
                !materials.some(
                  (l) => draft.conductivity[l.key] === null && materialDefaults[l.key] !== null,
                )
              }
              onClick={() =>
                change((d) => ({
                  ...d,
                  conductivity: Object.fromEntries(
                    Object.entries(d.conductivity).map(([key, value]) => [
                      key,
                      value ?? materialDefaults[key] ?? null,
                    ]),
                  ),
                }))
              }
            >
              {t('Dopolni manjkajoče λ iz kataloga')}
            </Button>
            <div className="form-grid">
              {materials
                .filter((l) => !l.embedded)
                .map((l, i) => (
                  <div key={l.key} className="energy-material-property">
                    <Numeric
                      key={l.key}
                      name={`energy-material-${i}`}
                      label={`${l.material} · ${l.key.split(':')[0]} [W/(m·K)]`}
                      value={draft.conductivity[l.key] ?? null}
                      min={0.0001}
                      max={10000}
                      onChange={(n) =>
                        change((d) => ({ ...d, conductivity: { ...d.conductivity, [l.key]: n } }))
                      }
                    />
                    <small>
                      {draft.conductivity[l.key] !== materialDefaults[l.key]
                        ? t('Ročni vnos')
                        : l.conductivityWmK !== null
                          ? t('Podatek iz IFC-ja')
                          : l.thermalReference
                            ? t('Referenčna predpostavka')
                            : t('Manjkajoči podatek')}
                      {l.conductivityRef && (
                        <>
                          {' '}
                          · <code>{l.conductivityRef}</code>
                        </>
                      )}
                      {l.thermalReference && (
                        <>
                          {' '}
                          ·{' '}
                          <a href={l.thermalReference.sourceUrl} target="_blank" rel="noreferrer">
                            {l.thermalReference.sourceTitle}
                          </a>
                        </>
                      )}
                    </small>
                    {l.thermalReference && <p className="muted">{t(l.thermalReference.note)}</p>}
                  </div>
                ))}
              {numeric('surfaceResistance', 'Skupni površinski upor Rsi + Rse [m²K/W]', 0.001, 5)}
            </div>
          </details>
        </fieldset>
      </Panel>
      <Panel>
        <h2>{t('Uporaba, sistemi in cene')}</h2>
        <fieldset disabled={disabled}>
          <div className="energy-parameter-grid">
            {numeric('volumeM3', 'Prostornina ogrevanega dela [m³]', 0.001)}
            {numeric('heatingC', 'Temperatura ogrevanja [°C]', 5, 35)}
            {numeric('coolingC', 'Temperatura hlajenja [°C]', 10, 45)}
            {numeric('airChanges', 'Izmenjava zraka [1/h]', 0, 20)}
            {numeric('heatRecovery', 'Izkoristek rekuperacije [0–1]', 0, 1)}
            {numeric('internalGainsW', 'Stalni notranji dobitki [W]', 0, 1e7)}
            {numeric('coolingSeer', 'Izkoristek hlajenja SEER', 0.1, 20)}
          </div>
          <label className="check-label">
            <input
              type="checkbox"
              checked={p.includeWindowSolar}
              onChange={(e) => parameter('includeWindowSolar', e.target.checked)}
            />
            {t(
              'Vključi sončne dobitke skozi okna z vneseno orientacijo, g-vrednostjo in senčenjem',
            )}
          </label>
          <details className="technical energy-systems" open>
            <summary>
              <Zap size={16} aria-hidden="true" />{' '}
              {t('Plin, drva, peleti, toplotna črpalka in elektrika')}
            </summary>
            <p>
              {t(
                'Izkoristki in cene so projektne predpostavke. Cena goriva je na kWh dovedenega goriva; toplotna črpalka in hlajenje uporabljata ceno elektrike. Prazna cena pomeni neizračunan strošek.',
              )}
            </p>
            <div className="energy-system-grid">
              {heatingKinds.map((type) => (
                <Numeric
                  key={type}
                  name={`energy-efficiency-${type}`}
                  label={`${t(heatingNames[type])} · ${type === 'heatpump' ? 'COP' : t('Izkoristek [0–1]')}`}
                  value={p.efficiencies[type]}
                  min={0.01}
                  max={type === 'heatpump' ? 10 : 1}
                  onChange={(n) => parameter('efficiencies', { ...p.efficiencies, [type]: n ?? 0 })}
                />
              ))}
              {numeric('electricityPrice', 'Cena prevzete elektrike [EUR/kWh]', 0, 100)}
              {numeric('exportPrice', 'Odkupna cena oddane elektrike [EUR/kWh]', 0, 100)}
              {(['gas', 'wood', 'pellets'] as const).map((type) => (
                <Numeric
                  key={type}
                  name={`energy-fuel-price-${type}`}
                  label={`${t(heatingNames[type])} [${t('EUR/kWh goriva')}]`}
                  value={p.fuelPrices[type]}
                  onChange={(n) => parameter('fuelPrices', { ...p.fuelPrices, [type]: n })}
                />
              ))}
            </div>
          </details>
          <details className="technical">
            <summary>{t('Mesečna poraba drugih električnih naprav in vode')}</summary>
            <label className="check-label">
              <input
                type="checkbox"
                checked={p.includeBaseElectricity}
                onChange={(e) => parameter('includeBaseElectricity', e.target.checked)}
              />
              {t('Vključi druge električne naprave poleg ogrevanja in hlajenja')}
            </label>
            {p.includeBaseElectricity && (
              <MonthlyInputs
                id="energy-base-electric"
                title="Druge električne naprave [kWh/mesec]"
                values={p.baseElectricityKwh}
                onChange={(values) => parameter('baseElectricityKwh', values)}
              />
            )}
            <label className="check-label">
              <input
                type="checkbox"
                checked={p.includeWater}
                onChange={(e) => parameter('includeWater', e.target.checked)}
              />
              {t('Vključi porabo vode in pripravo sanitarne tople vode')}
            </label>
            {p.includeWater && (
              <>
                <MonthlyInputs
                  id="energy-water"
                  title="Poraba vode [m³/mesec]"
                  values={p.waterM3}
                  onChange={(values) => parameter('waterM3', values)}
                />
                <div className="form-grid">
                  {numeric('hotWaterFraction', 'Delež vode za pripravo tople vode [0–1]', 0, 1)}
                  {numeric('coldWaterC', 'Temperatura hladne vode [°C]', 0, 40)}
                  {numeric('hotWaterC', 'Temperatura tople vode [°C]', 1, 90)}
                  {numeric('waterPrice', 'Oskrba s pitno vodo [EUR/m³]', 0, 1000)}
                  {numeric('sewagePrice', 'Odvajanje in čiščenje [EUR/m³]', 0, 1000)}
                  {numeric('waterFixedMonthly', 'Fiksni mesečni strošek vode [EUR]', 0, 1e5)}
                </div>
              </>
            )}
          </details>
          <details className="technical">
            <summary>{t('Sončne celice in sončni kolektorji')}</summary>
            <p>
              {t(
                'PV uporablja referenčne kristalne silicijeve module s prezračevano montažo: Huld, temperatura modulov po Faimanu z urnim vetrom PVGIS ter izgube zaradi vpadnega kota. Vneseni delež sistemskih izgub se upošteva dodatno. Lokalno senčenje, spektralni popravki in omejevanje moči razsmernika niso modelirani.',
              )}{' '}
              <a
                href="https://joint-research-centre.ec.europa.eu/photovoltaic-geographical-information-system-pvgis/general-information/data-sources-calculation-methods_en"
                target="_blank"
                rel="noreferrer"
              >
                {t('Vir: PVGIS, Evropska komisija')}
              </a>
            </p>
            <p>
              {t(
                'Sončne celice proizvajajo elektriko; kolektorji toploto za sanitarno vodo. Orientacija in naklon sta projektna vnosa. Elektrika se obračuna po urah brez baterije; presežki ne pokrivajo nočne porabe.',
              )}
            </p>
            <div className="form-grid">
              {numeric('pvKwp', 'Moč sončne elektrarne [kWp]', 0, 1e5)}
              {numeric('pvTilt', 'Naklon sončnih celic [°]', 0, 90)}
              {numeric('pvAzimuth', 'Azimut sončnih celic [° od severa]', 0, 360)}
              {numeric('pvLoss', 'Delež izgub sončne elektrarne [0–1]', 0, 1)}
              {numeric('collectorM2', 'Površina sončnih kolektorjev [m²]', 0, 1e6)}
              {numeric('collectorTilt', 'Naklon kolektorjev [°]', 0, 90)}
              {numeric('collectorAzimuth', 'Azimut kolektorjev [° od severa]', 0, 360)}
              {numeric('collectorEta', 'Optični izkoristek kolektorjev [0–1]', 0, 1)}
              {numeric('collectorLossWm2K', 'Izgubni koeficient kolektorjev [W/(m²K)]', 0, 100)}
              {numeric('collectorFluidC', 'Srednja temperatura tekočine v kolektorju [°C]', 1, 100)}
              {numeric('tankCapacityKwh', 'Uporabna kapaciteta hranilnika toplote [kWh]', 0, 1e7)}
              {numeric('tankLossPerHour', 'Urni delež izgub hranilnika [0–1]', 0, 1)}
            </div>
          </details>
          <Field name="energy-assumption-note" label={t('Meja ovoja in uporabljene predpostavke')}>
            <textarea
              id="energy-assumption-note"
              maxLength={4000}
              rows={3}
              value={draft.assumptionNote}
              onChange={(e) => change((d) => ({ ...d, assumptionNote: e.target.value }))}
            />
          </Field>
          <label className="check-label">
            <input
              type="checkbox"
              checked={draft.acknowledged}
              onChange={(e) => change((d) => ({ ...d, acknowledged: e.target.checked }))}
            />
            {t('Pregledal sem izbor ovoja in predpostavke orientacijske simulacije.')}
          </label>
        </fieldset>
        <ErrorNotice error={error ?? session.persistenceError} />
        {issues.length > 0 && (
          <details className="energy-readiness">
            <summary>
              {t('Manjkajoči vhodi')}: {issues.length}
            </summary>
            <ul>
              {issues.map((issue, i) => (
                <li key={i}>
                  {issue.includes(': ')
                    ? `${issue.split(': ')[0]}: ${t(issue.slice(issue.indexOf(': ') + 2))}`
                    : t(issue)}
                </li>
              ))}
            </ul>
          </details>
        )}
        <div className="energy-run-actions">
          <Button variant="outline" disabled={disabled || !dirty} onClick={() => void save()}>
            <Save size={16} />
            {saving ? t('Shranjujem …') : t('Shrani energijski scenarij')}
          </Button>
          <Button disabled={running || issues.length > 0 || !weather} onClick={() => void run()}>
            <Play size={16} />
            {running ? t('Simuliram …') : t('Simuliraj izbrani IFC-model')}
          </Button>
          {running && (
            <Button variant="outline" onClick={() => flight.current?.abort()}>
              {t('Prekini simulacijo')}
            </Button>
          )}
        </div>
        {saved && <p role="status">{t('Energijski scenarij je shranjen na projektu.')}</p>}
      </Panel>
      {result && (
        <>
          <Panel>
            <div className="energy-section-heading">
              <h2>{t('Rezultat za izbrani IFC-model')}</h2>
              <div className="actions">
                <Button variant="outline" onClick={() => setReference(result.data)}>
                  {t('Ohrani kot primerjalni scenarij')}
                </Button>
                <Button variant="outline" onClick={() => void exportResult()}>
                  <Download size={16} />
                  {t('Prenesi simulacijo JSON')}
                </Button>
              </div>
            </div>
            <div className="energy-result-metrics">
              {[
                {
                  label: t('Ogrevanje'),
                  value: result.data.heatingKwh,
                  unit: 'kWh',
                  Icon: Flame,
                  tone: 'heat',
                },
                {
                  label: t('Hlajenje'),
                  value: result.data.coolingKwh,
                  unit: 'kWh',
                  Icon: Snowflake,
                  tone: 'cool',
                },
                {
                  label: t('Sanitarna topla voda'),
                  value: result.data.hotWaterKwh,
                  unit: 'kWh',
                  Icon: Thermometer,
                  tone: 'hot-water',
                },
                {
                  label: t('Voda'),
                  value: result.data.waterM3,
                  unit: 'm³',
                  Icon: Droplets,
                  tone: 'water',
                },
              ].map(({ label, value, unit, Icon, tone }) => (
                <div key={label} className={`energy-metric energy-tone-${tone}`}>
                  <span className="energy-metric-label">
                    <Icon size={20} aria-hidden="true" />
                    {label}
                  </span>
                  <strong>
                    {number(value)} <small>{unit}</small>
                  </strong>
                </div>
              ))}
            </div>
            <p>
              {t('Vključenih elementov ovoja')}: {result.data.selectedIds.length} · {t('Izločenih')}
              : {result.data.excludedCount} · {t('Vrh ogrevanja')}:{' '}
              {number(result.data.heatingPeakKw, 2)} kW · {t('Vrh hlajenja')}:{' '}
              {number(result.data.coolingPeakKw, 2)} kW
            </p>
            <p>
              {!p.includeWindowSolar ? t('Sončni dobitki skozi okna niso vključeni.') : ''}{' '}
              {!p.includeBaseElectricity ? t('Poraba drugih električnih naprav ni vključena.') : ''}{' '}
              {!p.includeWater ? t('Poraba vode ni vključena.') : ''}
            </p>
            <div className="energy-table-scroll">
              <table className="energy-systems-table">
                <caption>
                  {t('Primerjava ogrevalnih sistemov za isti IFC-model in iste pogoje')}
                </caption>
                <thead>
                  <tr>
                    {[
                      { label: t('Sistem'), Icon: Gauge },
                      { label: t('Prevzem elektrike [kWh]'), Icon: PlugZap },
                      { label: t('Dovedeno gorivo [kWh]'), Icon: Flame },
                      { label: t('Lastna poraba PV [kWh]'), Icon: Sun },
                      { label: t('Oddaja [kWh]'), Icon: ArrowUpRight },
                      { label: t('Strošek energije [EUR/leto]'), Icon: Euro },
                    ].map(({ label, Icon }) => (
                      <th key={label}>
                        <span className="energy-table-label">
                          <Icon size={14} aria-hidden="true" />
                          {label}
                        </span>
                      </th>
                    ))}
                  </tr>
                </thead>
                <tbody>
                  {heatingKinds.map((type) => {
                    const s = result.data.systems[type];
                    const [SystemIcon, tone] = numericVisuals[`energy-efficiency-${type}`];
                    return (
                      <tr
                        key={type}
                        className={`energy-system-row energy-tone-${tone} ${type === kind ? 'energy-selected-row' : ''}`}
                      >
                        <th>
                          <button
                            className="energy-element-link"
                            onClick={() => setKind(type)}
                            aria-pressed={type === kind}
                          >
                            <SystemIcon size={18} aria-hidden="true" />
                            <span>{t(heatingNames[type])}</span>
                          </button>
                        </th>
                        {[s.gridImportKwh, s.fuelKwh, s.pvSelfKwh, s.exportKwh, s.costEur].map(
                          (n, i) => (
                            <td key={i}>{number(n)}</td>
                          ),
                        )}
                      </tr>
                    );
                  })}
                </tbody>
              </table>
            </div>
            <p>
              {t('Strošek vode')}: {number(result.data.waterCostEur)} EUR/{t('leto')} ·{' '}
              {t('Podrobni grafi za sistem')}: {t(heatingNames[kind])}
            </p>
            {p.pvKwp > 0 && (
              <p className="energy-pv-summary">
                <Sun size={18} aria-hidden="true" />
                <strong>
                  {t('Sončne celice')}: {number(result.data.pvKwh)} kWh/{t('leto')}
                </strong>
              </p>
            )}
          </Panel>
          <BuildingEnergyCharts result={result.data} kind={kind} reference={reference} />
          <Panel>
            <h2 className="energy-loss-heading">
              <Flame size={20} aria-hidden="true" />
              {t('Kje model izgublja toploto?')}
            </h2>
            <p>
              {t(
                'Prikaz je bruto potencial prenosa skozi izbrane elemente pri temperaturi ogrevanja, pred notranjimi in sončnimi dobitki. Ne sešteva se neposredno z neto potrebo po ogrevanju.',
              )}
            </p>
            {result.data.elements
              .toSorted((a, b) => b.grossLossKwh - a.grossLossKwh)
              .slice(0, 15)
              .map((e) => {
                const [ElementIcon, tone] = elementVisual(
                  model.elements.find((source) => source.globalId === e.globalId),
                );
                return (
                  <button
                    className={`energy-loss-row energy-tone-${tone} ${selected === e.globalId ? 'energy-loss-selected' : ''}`}
                    key={e.globalId}
                    aria-pressed={selected === e.globalId}
                    onClick={() => {
                      setSelected(e.globalId);
                      setShow3d(true);
                    }}
                  >
                    <span className="energy-loss-label">
                      <ElementIcon size={18} aria-hidden="true" />
                      {e.tag}
                    </span>
                    <i style={{ width: `${Math.max(1, (e.heatLossWK / maxH) * 100)}%` }} />
                    <strong>{number(e.grossLossKwh)} kWh</strong>
                  </button>
                );
              })}
            <p>
              {t('Prezračevanje')}: {number(result.data.ventilationWK, 2)} W/K ·{' '}
              {t('Preostala toplota v hranilniku ob koncu leta')}:{' '}
              {number(result.data.tankFinalKwh, 2)} kWh
            </p>
          </Panel>
        </>
      )}
    </>
  );
}
