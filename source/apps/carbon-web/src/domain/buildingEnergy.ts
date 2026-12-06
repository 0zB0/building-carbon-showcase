import type { BuildingEnergyModel, EnergyElementSource } from './buildingEnergyModel';
import {
  PHOTOVOLTAIC_MODEL,
  diffuseIncidenceModifiers,
  incidenceModifier,
  photovoltaicPowerKw,
} from './buildingPhotovoltaic';

export const ENERGY_ENGINE = 'ifc-hourly-balance-0.2.0';
export const heatingKinds = ['gas', 'wood', 'pellets', 'heatpump', 'electric'] as const;
export type HeatingKind = (typeof heatingKinds)[number];
export const heatingNames: Record<HeatingKind, string> = {
  gas: 'Plin',
  wood: 'Drva',
  pellets: 'Peleti',
  heatpump: 'Toplotna črpalka',
  electric: 'Električno ogrevanje',
};
export type EnergySurfaceInput = {
  boundary: 'outside' | 'ground' | 'excluded' | 'unresolved';
  areaM2: number | null;
  uValue: number | null;
  azimuthDeg: number | null;
  gValue: number | null;
  shading: number;
  groundFactor: number;
};
export type EnergyParameters = {
  heatingC: number;
  coolingC: number;
  volumeM3: number | null;
  airChanges: number;
  heatRecovery: number;
  internalGainsW: number;
  surfaceResistance: number;
  includeWindowSolar: boolean;
  includeBaseElectricity: boolean;
  includeWater: boolean;
  baseElectricityKwh: (number | null)[];
  waterM3: (number | null)[];
  hotWaterFraction: number;
  hotWaterC: number;
  coldWaterC: number;
  electricityPrice: number | null;
  exportPrice: number | null;
  waterPrice: number | null;
  sewagePrice: number | null;
  waterFixedMonthly: number;
  efficiencies: Record<HeatingKind, number>;
  fuelPrices: Record<'gas' | 'wood' | 'pellets', number | null>;
  coolingSeer: number;
  pvKwp: number;
  pvTilt: number;
  pvAzimuth: number;
  pvLoss: number;
  collectorM2: number;
  collectorTilt: number;
  collectorAzimuth: number;
  collectorEta: number;
  collectorLossWm2K: number;
  collectorFluidC: number;
  tankCapacityKwh: number;
  tankLossPerHour: number;
};
export type BuildingEnergyDraft = {
  version: 1;
  packageHash: string;
  variantId: string;
  ifcHash: string;
  modelHash: string;
  label: string;
  assumptionNote: string;
  acknowledged: boolean;
  surfaces: Record<string, EnergySurfaceInput>;
  conductivity: Record<string, number | null>;
  parameters: EnergyParameters;
};
export type BuildingEnergyState = {
  version: 1;
  packageHash: string;
  drafts: BuildingEnergyDraft[];
};
export type EnergyWeather = {
  version: 1;
  id: string;
  location: {
    latitude: number;
    longitude: number;
    elevation: number;
    irradiance_time_offset?: number;
  };
  sourceUrl: string;
  sourceSha256: string;
  retrievedDate: string;
  hours: [string, number, number, number, number][];
  /** PVGIS WS10m in m/s, aligned one-to-one with hours. Legacy thermal-only
   * inputs may omit wind; photovoltaic calculations require the full series. */
  windSpeed10m?: number[];
};
export type EnergySystemMonth = {
  electricityKwh: number;
  gridImportKwh: number;
  exportKwh: number;
  fuelKwh: number;
  pvSelfKwh: number;
  costEur: number | null;
};
export type EnergyMonth = {
  month: number;
  hours: number;
  meanTemperatureC: number;
  heatingKwh: number;
  coolingKwh: number;
  hotWaterKwh: number;
  solarThermalKwh: number;
  collectorProducedKwh: number;
  collectorCurtailedKwh: number;
  storageLossKwh: number;
  pvKwh: number;
  waterM3: number | null;
  waterCostEur: number | null;
  systems: Record<HeatingKind, EnergySystemMonth>;
};
export type EnergyResult = {
  engine: typeof ENERGY_ENGINE;
  photovoltaicModel: typeof PHOTOVOLTAIC_MODEL;
  modelHash: string;
  ifcHash: string;
  variantId: string;
  label: string;
  months: EnergyMonth[];
  systems: Record<HeatingKind, EnergySystemMonth>;
  heatingKwh: number;
  coolingKwh: number;
  hotWaterKwh: number;
  pvKwh: number;
  waterM3: number | null;
  waterCostEur: number | null;
  heatingPeakKw: number;
  coolingPeakKw: number;
  ventilationWK: number;
  elements: {
    globalId: string;
    tag: string;
    areaM2: number;
    uValue: number;
    heatLossWK: number;
    grossLossKwh: number;
  }[];
  selectedIds: string[];
  excludedCount: number;
  tankFinalKwh: number;
};

export function newEnergyDraft(
  model: BuildingEnergyModel,
  label = 'Osnovni scenarij',
): BuildingEnergyDraft {
  return {
    version: 1,
    packageHash: model.packageHash,
    ifcHash: model.ifcHash,
    modelHash: model.modelHash,
    variantId: model.variantId,
    label,
    assumptionNote: '',
    acknowledged: false,
    surfaces: Object.fromEntries(
      model.elements.map((element) => [
        element.globalId,
        {
          boundary:
            element.isExternal === true
              ? 'outside'
              : element.isExternal === false
                ? 'excluded'
                : 'unresolved',
          areaM2: element.areaM2,
          uValue: element.sourceU ?? element.openingReference?.uValue ?? null,
          azimuthDeg: null,
          gValue: null,
          shading: 1,
          groundFactor: 0.5,
        },
      ]),
    ),
    conductivity: defaultConductivities(model),
    parameters: {
      heatingC: 20,
      coolingC: 26,
      volumeM3: null,
      airChanges: 0.5,
      heatRecovery: 0,
      internalGainsW: 0,
      surfaceResistance: 0.17,
      includeWindowSolar: false,
      includeBaseElectricity: false,
      includeWater: false,
      baseElectricityKwh: Array(12).fill(null),
      waterM3: Array(12).fill(null),
      hotWaterFraction: 0,
      hotWaterC: 55,
      coldWaterC: 10,
      electricityPrice: null,
      exportPrice: 0,
      waterPrice: null,
      sewagePrice: null,
      waterFixedMonthly: 0,
      efficiencies: { gas: 0.9, wood: 0.75, pellets: 0.85, heatpump: 3, electric: 1 },
      fuelPrices: { gas: null, wood: null, pellets: null },
      coolingSeer: 3,
      pvKwp: 0,
      pvTilt: 30,
      pvAzimuth: 180,
      pvLoss: 0.14,
      collectorM2: 0,
      collectorTilt: 45,
      collectorAzimuth: 180,
      collectorEta: 0.7,
      collectorLossWm2K: 3.5,
      collectorFluidC: 50,
      tankCapacityKwh: 0,
      tankLossPerHour: 0.01,
    },
  };
}
const bounded = (value: unknown, low: number, high: number) =>
  typeof value === 'number' && Number.isFinite(value) && value >= low && value <= high;

/** A verified IFC value outranks a reference assumption. Conflicting observations
 * for the same shared material key require an explicit project input. */
export function defaultConductivities(model: BuildingEnergyModel): Record<string, number | null> {
  const groups = new Map<string, EnergyElementSource['layers']>();
  for (const element of model.elements)
    for (const layer of element.layers)
      groups.set(layer.key, [...(groups.get(layer.key) ?? []), layer]);
  return Object.fromEntries(
    [...groups].map(([key, layers]) => {
      const source = new Set(
        layers.flatMap((l) => (l.conductivityWmK === null ? [] : [l.conductivityWmK])),
      );
      const reference = new Set(
        layers.flatMap((l) => (l.thermalReference ? [l.thermalReference.conductivityWmK] : [])),
      );
      return [
        key,
        source.size === 1
          ? [...source][0]
          : source.size > 1
            ? null
            : reference.size === 1
              ? [...reference][0]
              : null,
      ];
    }),
  );
}
const optional = (value: unknown, low: number, high: number) =>
  value === null || bounded(value, low, high);
export function validateEnergyDraft(value: unknown): asserts value is BuildingEnergyDraft {
  const d = value as BuildingEnergyDraft;
  const fail = () => {
    throw new Error('Neveljavni vhodi energijske simulacije.');
  };
  if (
    !d ||
    d.version !== 1 ||
    ![d.packageHash, d.ifcHash, d.modelHash].every(
      (h) => typeof h === 'string' && /^[a-f0-9]{64}$/u.test(h),
    ) ||
    typeof d.variantId !== 'string' ||
    !d.variantId ||
    d.variantId.length > 1000 ||
    typeof d.label !== 'string' ||
    d.label.length > 200 ||
    typeof d.assumptionNote !== 'string' ||
    d.assumptionNote.length > 4000 ||
    typeof d.acknowledged !== 'boolean' ||
    !d.surfaces ||
    typeof d.surfaces !== 'object' ||
    Array.isArray(d.surfaces) ||
    Object.keys(d.surfaces).length > 10000 ||
    !d.conductivity ||
    typeof d.conductivity !== 'object' ||
    Array.isArray(d.conductivity) ||
    Object.keys(d.conductivity).length > 10000
  )
    fail();
  for (const s of Object.values(d.surfaces)) {
    if (
      !s ||
      !['outside', 'ground', 'excluded', 'unresolved'].includes(s.boundary) ||
      !optional(s.areaM2, 0.000001, 1e7) ||
      !optional(s.uValue, 0.0001, 1000) ||
      !optional(s.azimuthDeg, 0, 360) ||
      !optional(s.gValue, 0, 1) ||
      !bounded(s.shading, 0, 1) ||
      !bounded(s.groundFactor, 0, 1)
    )
      fail();
  }
  if (Object.values(d.conductivity).some((v) => !optional(v, 0.0001, 10000))) fail();
  const p = d.parameters;
  if (
    !p ||
    !bounded(p.heatingC, 5, 35) ||
    !bounded(p.coolingC, 10, 45) ||
    p.heatingC >= p.coolingC ||
    !optional(p.volumeM3, 0.001, 1e8) ||
    !bounded(p.airChanges, 0, 20) ||
    !bounded(p.heatRecovery, 0, 1) ||
    !bounded(p.internalGainsW, 0, 1e7) ||
    !bounded(p.surfaceResistance, 0.001, 5) ||
    !['includeWindowSolar', 'includeBaseElectricity', 'includeWater'].every(
      (key) => typeof p[key as keyof EnergyParameters] === 'boolean',
    ) ||
    !Array.isArray(p.baseElectricityKwh) ||
    p.baseElectricityKwh.length !== 12 ||
    p.baseElectricityKwh.some((n) => !optional(n, 0, 1e9)) ||
    !Array.isArray(p.waterM3) ||
    p.waterM3.length !== 12 ||
    p.waterM3.some((n) => !optional(n, 0, 1e8)) ||
    !bounded(p.hotWaterFraction, 0, 1) ||
    !bounded(p.coldWaterC, 0, 40) ||
    !bounded(p.hotWaterC, 1, 90) ||
    p.hotWaterC <= p.coldWaterC ||
    !optional(p.electricityPrice, 0, 100) ||
    !optional(p.exportPrice, 0, 100) ||
    !optional(p.waterPrice, 0, 1000) ||
    !optional(p.sewagePrice, 0, 1000) ||
    !bounded(p.waterFixedMonthly, 0, 1e5) ||
    !p.efficiencies ||
    !heatingKinds.every((key) => bounded(p.efficiencies[key], 0.01, key === 'heatpump' ? 10 : 1)) ||
    !p.fuelPrices ||
    !['gas', 'wood', 'pellets'].every((key) =>
      optional(p.fuelPrices[key as keyof typeof p.fuelPrices], 0, 100),
    ) ||
    !bounded(p.coolingSeer, 0.1, 20) ||
    !bounded(p.pvKwp, 0, 1e5) ||
    !bounded(p.pvTilt, 0, 90) ||
    !bounded(p.pvAzimuth, 0, 360) ||
    !bounded(p.pvLoss, 0, 1) ||
    !bounded(p.collectorM2, 0, 1e6) ||
    !bounded(p.collectorTilt, 0, 90) ||
    !bounded(p.collectorAzimuth, 0, 360) ||
    !bounded(p.collectorEta, 0, 1) ||
    !bounded(p.collectorLossWm2K, 0, 100) ||
    !bounded(p.collectorFluidC, 1, 100) ||
    !bounded(p.tankCapacityKwh, 0, 1e7) ||
    !bounded(p.tankLossPerHour, 0, 1)
  )
    fail();
}
export function validateEnergyState(value: unknown): asserts value is BuildingEnergyState {
  const state = value as BuildingEnergyState;
  if (
    !state ||
    state.version !== 1 ||
    !/^[a-f0-9]{64}$/u.test(state.packageHash) ||
    !Array.isArray(state.drafts) ||
    state.drafts.length > 20
  )
    throw new Error('Neveljavno shranjeno stanje energijske simulacije.');
  for (const draft of state.drafts) {
    validateEnergyDraft(draft);
    if (draft.packageHash !== state.packageHash)
      throw new Error('Energijski scenarij ne pripada izvornemu paketu.');
  }
}
export function validateEnergyWeather(value: unknown): asserts value is EnergyWeather {
  const w = value as EnergyWeather;
  if (
    !w ||
    w.version !== 1 ||
    !w.location ||
    !bounded(w.location.latitude, -90, 90) ||
    !bounded(w.location.longitude, -180, 180) ||
    !optional(w.location.irradiance_time_offset ?? 0, -1, 1) ||
    !Array.isArray(w.hours) ||
    w.hours.length !== 8760 ||
    (w.windSpeed10m !== undefined &&
      (!Array.isArray(w.windSpeed10m) ||
        w.windSpeed10m.length !== 8760 ||
        w.windSpeed10m.some((v) => !bounded(v, 0, 75)))) ||
    !/^[a-f0-9]{64}$/u.test(w.sourceSha256)
  )
    throw new Error('Vremenski vir nima celotnega tipičnega leta.');
  const seen = new Set<string>();
  let previous = '';
  const counts = Array(12).fill(0) as number[];
  for (const h of w.hours) {
    if (
      !Array.isArray(h) ||
      h.length !== 5 ||
      !/^\d{8}:\d{2}00$/u.test(h[0]) ||
      !bounded(h[1], -70, 60) ||
      h.slice(2).some((v) => !bounded(v, 0, 1800))
    )
      throw new Error('Vremenski vir vsebuje neveljavno uro.');
    // TMY months come from different years; identity is calendar month/day/hour.
    const key = h[0].slice(4);
    const month = Number(h[0].slice(4, 6)),
      day = Number(h[0].slice(6, 8)),
      hour = Number(h[0].slice(9, 11));
    const date = new Date(Date.UTC(2021, month - 1, day));
    if (
      month < 1 ||
      month > 12 ||
      day < 1 ||
      hour > 23 ||
      date.getUTCMonth() !== month - 1 ||
      date.getUTCDate() !== day
    )
      throw new Error('Vremenski vir vsebuje neveljavno uro.');
    counts[month - 1]++;
    if (seen.has(key)) throw new Error('Vremenski vir ponavlja uro.');
    if (key <= previous) throw new Error('Vremenski vir nima ur v koledarskem zaporedju.');
    previous = key;
    seen.add(key);
  }
  if (counts.some((count, i) => count !== [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][i] * 24))
    throw new Error('Vremenski vir nima celotnega tipičnega leta.');
}

export function elementU(element: EnergyElementSource, draft: BuildingEnergyDraft): number | null {
  const entered = draft.surfaces[element.globalId]?.uValue;
  if (entered !== null && entered !== undefined) return entered;
  // Frames and glazing are parallel heat paths with cavities and edge losses;
  // constituent λ values cannot establish a whole window/door U-value.
  if (/WINDOW|DOOR/u.test(element.kind.toUpperCase())) return null;
  const layers = element.layers.filter((layer) => !layer.embedded);
  if (!layers.length || layers.some((layer) => !layer.thicknessM || !draft.conductivity[layer.key]))
    return null;
  return (
    1 /
    (draft.parameters.surfaceResistance +
      layers.reduce((sum, layer) => sum + layer.thicknessM! / draft.conductivity[layer.key]!, 0))
  );
}
export function energyReadiness(model: BuildingEnergyModel, draft: BuildingEnergyDraft): string[] {
  validateEnergyDraft(draft);
  if (
    model.modelHash !== draft.modelHash ||
    model.ifcHash !== draft.ifcHash ||
    model.packageHash !== draft.packageHash ||
    model.variantId !== draft.variantId
  )
    return [
      'Model ali materialna sestava sta spremenjena. Pripravi nov scenarij iz trenutnega IFC-modela.',
    ];
  const errors: string[] = [];
  const p = draft.parameters;
  if (!draft.acknowledged || !draft.assumptionNote.trim())
    errors.push('Potrdi mejo ovoja in zapiši uporabljene projektne predpostavke.');
  if (p.airChanges > 0 && p.volumeM3 === null)
    errors.push('Vnesi prostornino ogrevanega dela za prezračevanje.');
  if (p.includeBaseElectricity && p.baseElectricityKwh.some((v) => v === null))
    errors.push('Dopolni porabo drugih električnih naprav za vseh 12 mesecev.');
  if (p.includeWater && p.waterM3.some((v) => v === null))
    errors.push('Dopolni porabo vode za vseh 12 mesecev.');
  if (p.collectorM2 > 0 && (!p.includeWater || p.hotWaterFraction === 0))
    errors.push('Sončni kolektorji potrebujejo določeno porabo sanitarne tople vode.');
  let included = 0;
  for (const e of model.elements) {
    const s = draft.surfaces[e.globalId];
    if (!s || s.boundary === 'unresolved') {
      errors.push(`${e.tag}: določi toplotno mejo elementa.`);
      continue;
    }
    if (s.boundary === 'excluded') continue;
    included++;
    if (s.areaM2 === null) errors.push(`${e.tag}: manjka površina ovoja.`);
    if (elementU(e, draft) === null)
      errors.push(
        `${e.tag}: ${
          /WINDOW|DOOR/u.test(e.kind.toUpperCase())
            ? 'manjka U-vrednost celotnega okna oziroma vrat.'
            : 'manjka U-vrednost ali prevodnost in debelina sloja.'
        }`,
      );
    if (
      p.includeWindowSolar &&
      e.kind.toUpperCase().includes('WINDOW') &&
      (s.azimuthDeg === null || s.gValue === null)
    )
      errors.push(`${e.tag}: za sončne dobitke vnesi orientacijo in g-vrednost okna.`);
  }
  if (!included) errors.push('Izberi vsaj en element toplotnega ovoja.');
  return errors;
}

const rad = (value: number) => (value * Math.PI) / 180;
/** NOAA fractional-year approximation; isotropic diffuse sky, ground albedo 0.2.
 * Radiation time offset comes from PVGIS TMY metadata. No local obstacle shading. */
export function planeIrradiance(
  w: EnergyWeather,
  hour: EnergyWeather['hours'][number],
  tilt: number,
  azimuth: number,
): number {
  const { beam, sky, ground } = planeIrradianceComponents(w, hour, tilt, azimuth);
  return beam + sky + ground;
}

function planeIrradianceComponents(
  w: EnergyWeather,
  hour: EnergyWeather['hours'][number],
  tilt: number,
  azimuth: number,
) {
  const text = hour[0],
    year = Number(text.slice(0, 4)),
    month = Number(text.slice(4, 6)),
    day = Number(text.slice(6, 8));
  const dayOfYear = 1 + (Date.UTC(year, month - 1, day) - Date.UTC(year, 0, 1)) / 86400000;
  const days = new Date(Date.UTC(year, 1, 29)).getUTCMonth() === 1 ? 366 : 365;
  const utcHour = Number(text.slice(9, 11)) + (w.location.irradiance_time_offset ?? 0);
  const gamma = ((2 * Math.PI) / days) * (dayOfYear - 1 + (utcHour - 12) / 24);
  const eq =
    229.18 *
    (0.000075 +
      0.001868 * Math.cos(gamma) -
      0.032077 * Math.sin(gamma) -
      0.014615 * Math.cos(2 * gamma) -
      0.040849 * Math.sin(2 * gamma));
  const decl =
    0.006918 -
    0.399912 * Math.cos(gamma) +
    0.070257 * Math.sin(gamma) -
    0.006758 * Math.cos(2 * gamma) +
    0.000907 * Math.sin(2 * gamma) -
    0.002697 * Math.cos(3 * gamma) +
    0.00148 * Math.sin(3 * gamma);
  const ha = rad((utcHour * 60 + eq + 4 * w.location.longitude) / 4 - 180),
    lat = rad(w.location.latitude);
  const east = -Math.cos(decl) * Math.sin(ha);
  const north = Math.cos(lat) * Math.sin(decl) - Math.sin(lat) * Math.cos(decl) * Math.cos(ha);
  const up = Math.sin(lat) * Math.sin(decl) + Math.cos(lat) * Math.cos(decl) * Math.cos(ha);
  const slope = rad(tilt),
    bearing = rad(azimuth);
  const incidence =
    east * Math.sin(slope) * Math.sin(bearing) +
    north * Math.sin(slope) * Math.cos(bearing) +
    up * Math.cos(slope);
  return {
    beam: up > 0 ? hour[3] * Math.max(0, incidence) : 0,
    sky: (hour[4] * (1 + Math.cos(slope))) / 2,
    ground: (hour[2] * 0.2 * (1 - Math.cos(slope))) / 2,
    incidence,
  };
}
const emptySystem = (): EnergySystemMonth => ({
  electricityKwh: 0,
  gridImportKwh: 0,
  exportKwh: 0,
  fuelKwh: 0,
  pvSelfKwh: 0,
  costEur: 0,
});
const systemRows = () =>
  Object.fromEntries(heatingKinds.map((kind) => [kind, emptySystem()])) as Record<
    HeatingKind,
    EnergySystemMonth
  >;

export function simulateBuildingEnergy(
  model: BuildingEnergyModel,
  draft: BuildingEnergyDraft,
  weather: EnergyWeather,
): EnergyResult {
  validateEnergyWeather(weather);
  if (draft.parameters.pvKwp > 0 && !weather.windSpeed10m)
    throw new Error('Za izračun sončne elektrarne manjka urna hitrost vetra.');
  const errors = energyReadiness(model, draft);
  if (errors.length) throw new Error(errors.slice(0, 8).join('\n'));
  const p = draft.parameters;
  const elements = model.elements
    .filter((e) => draft.surfaces[e.globalId].boundary !== 'excluded')
    .map((e) => {
      const s = draft.surfaces[e.globalId],
        uValue = elementU(e, draft)!;
      return {
        globalId: e.globalId,
        tag: e.tag,
        areaM2: s.areaM2!,
        uValue,
        heatLossWK: s.areaM2! * uValue * (s.boundary === 'ground' ? s.groundFactor : 1),
        grossLossKwh: 0,
      };
    });
  const ventilationWK = 0.33 * (p.volumeM3 ?? 0) * p.airChanges * (1 - p.heatRecovery);
  const coefficient = elements.reduce((sum, e) => sum + e.heatLossWK, ventilationWK);
  const monthHours = Array(12).fill(0) as number[];
  for (const row of weather.hours) monthHours[Number(row[0].slice(4, 6)) - 1]++;
  const months: EnergyMonth[] = Array.from({ length: 12 }, (_, i) => ({
    month: i + 1,
    hours: 0,
    meanTemperatureC: 0,
    heatingKwh: 0,
    coolingKwh: 0,
    hotWaterKwh: 0,
    solarThermalKwh: 0,
    collectorProducedKwh: 0,
    collectorCurtailedKwh: 0,
    storageLossKwh: 0,
    pvKwh: 0,
    waterM3: p.includeWater ? p.waterM3[i]! : null,
    waterCostEur:
      p.includeWater && p.waterPrice !== null && p.sewagePrice !== null
        ? p.waterM3[i]! * (p.waterPrice + p.sewagePrice) + p.waterFixedMonthly
        : null,
    systems: systemRows(),
  }));
  let stored = 0,
    heatingPeakKw = 0,
    coolingPeakKw = 0;
  const windows = model.elements.filter(
    (e) =>
      e.kind.toUpperCase().includes('WINDOW') && draft.surfaces[e.globalId].boundary === 'outside',
  );
  const diffuseIam = p.pvKwp > 0 ? diffuseIncidenceModifiers(p.pvTilt) : { sky: 0, ground: 0 };
  for (const [hourIndex, hour] of weather.hours.entries()) {
    const index = Number(hour[0].slice(4, 6)) - 1,
      m = months[index],
      t = hour[1];
    m.hours++;
    m.meanTemperatureC += t;
    let solar = 0;
    if (p.includeWindowSolar)
      for (const e of windows) {
        const s = draft.surfaces[e.globalId];
        solar +=
          (planeIrradiance(weather, hour, 90, s.azimuthDeg!) * s.areaM2! * s.gValue! * s.shading) /
          1000;
      }
    const gains = p.internalGainsW / 1000 + solar;
    const heating = Math.max(0, (coefficient * (p.heatingC - t)) / 1000 - gains);
    const cooling = Math.max(0, (coefficient * (t - p.coolingC)) / 1000 + gains);
    heatingPeakKw = Math.max(heatingPeakKw, heating);
    coolingPeakKw = Math.max(coolingPeakKw, cooling);
    const dhw = p.includeWater
      ? (p.waterM3[index]! / monthHours[index]) *
        p.hotWaterFraction *
        1.163 *
        (p.hotWaterC - p.coldWaterC)
      : 0;
    const collector =
      p.collectorM2 > 0
        ? Math.max(
            0,
            (p.collectorM2 *
              (p.collectorEta *
                planeIrradiance(weather, hour, p.collectorTilt, p.collectorAzimuth) -
                p.collectorLossWm2K * (p.collectorFluidC - t))) /
              1000,
          )
        : 0;
    const tankLoss = stored * p.tankLossPerHour;
    const available = stored - tankLoss + collector;
    const solarUsed = Math.min(dhw, available);
    const remaining = available - solarUsed;
    stored = Math.min(p.tankCapacityKwh, remaining);
    const curtailed = Math.max(0, remaining - stored);
    let pv = 0;
    if (p.pvKwp > 0) {
      const poa = planeIrradianceComponents(weather, hour, p.pvTilt, p.pvAzimuth);
      const effective =
        poa.beam * incidenceModifier(poa.incidence) +
        poa.sky * diffuseIam.sky +
        poa.ground * diffuseIam.ground;
      pv = photovoltaicPowerKw(p.pvKwp, effective, t, weather.windSpeed10m![hourIndex], p.pvLoss);
    }
    const base = p.includeBaseElectricity ? p.baseElectricityKwh[index]! / monthHours[index] : 0;
    m.heatingKwh += heating;
    m.coolingKwh += cooling;
    m.hotWaterKwh += dhw;
    m.solarThermalKwh += solarUsed;
    m.collectorProducedKwh += collector;
    m.collectorCurtailedKwh += curtailed;
    m.storageLossKwh += tankLoss;
    m.pvKwh += pv;
    for (const e of elements) e.grossLossKwh += (e.heatLossWK * Math.max(0, p.heatingC - t)) / 1000;
    for (const kind of heatingKinds) {
      const useful = heating + dhw - solarUsed;
      const delivered = useful / p.efficiencies[kind];
      const electricHeat = kind === 'heatpump' || kind === 'electric';
      const electricity = base + cooling / p.coolingSeer + (electricHeat ? delivered : 0);
      const fuel = electricHeat ? 0 : delivered;
      const self = Math.min(pv, electricity),
        grid = Math.max(0, electricity - self),
        exported = pv - self;
      const row = m.systems[kind];
      row.electricityKwh += electricity;
      row.gridImportKwh += grid;
      row.exportKwh += exported;
      row.fuelKwh += fuel;
      row.pvSelfKwh += self;
      const fuelPrice = electricHeat ? 0 : p.fuelPrices[kind];
      if (
        (grid > 0 && p.electricityPrice === null) ||
        (exported > 0 && p.exportPrice === null) ||
        (fuel > 0 && fuelPrice === null)
      )
        row.costEur = null;
      else if (row.costEur !== null)
        row.costEur +=
          grid * (p.electricityPrice ?? 0) +
          fuel * (fuelPrice ?? 0) -
          exported * (p.exportPrice ?? 0);
    }
  }
  for (const m of months) m.meanTemperatureC /= m.hours;
  const systems = systemRows();
  for (const kind of heatingKinds)
    for (const m of months) {
      const sum = systems[kind],
        row = m.systems[kind];
      for (const key of [
        'electricityKwh',
        'gridImportKwh',
        'exportKwh',
        'fuelKwh',
        'pvSelfKwh',
      ] as const)
        sum[key] += row[key];
      sum.costEur = sum.costEur === null || row.costEur === null ? null : sum.costEur + row.costEur;
    }
  const total = (key: 'heatingKwh' | 'coolingKwh' | 'hotWaterKwh' | 'pvKwh') =>
    months.reduce((sum, m) => sum + m[key], 0);
  return {
    engine: ENERGY_ENGINE,
    photovoltaicModel: PHOTOVOLTAIC_MODEL,
    modelHash: model.modelHash,
    ifcHash: model.ifcHash,
    variantId: model.variantId,
    label: draft.label,
    months,
    systems,
    heatingKwh: total('heatingKwh'),
    coolingKwh: total('coolingKwh'),
    hotWaterKwh: total('hotWaterKwh'),
    pvKwh: total('pvKwh'),
    waterM3: p.includeWater ? p.waterM3.reduce<number>((sum, v) => sum + v!, 0) : null,
    waterCostEur: months.some((m) => m.waterCostEur === null)
      ? null
      : months.reduce((sum, m) => sum + m.waterCostEur!, 0),
    heatingPeakKw,
    coolingPeakKw,
    ventilationWK,
    elements,
    selectedIds: elements.map((e) => e.globalId),
    excludedCount: model.elements.length - elements.length,
    tankFinalKwh: stored,
  };
}
