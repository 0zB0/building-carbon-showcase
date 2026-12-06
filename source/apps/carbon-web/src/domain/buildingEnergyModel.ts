import type { OrganizerPackage, OrganizerVariant } from './organizerPackage';
import type { OrganizerIfcEvidence } from './organizerIfcEvidence';
import { readOrganizerIfcEvidence } from './organizerIfcEvidence';
import { projectUnitIds, readOrganizerStep, stepReferences, stepString } from './organizerStep';
import type { StepRecord } from './organizerStep';
import { mergeAssemblies, sourceThickness } from './organizerAssemblies';
import type { AssemblyScenario, SourceUnits } from './organizerAssemblies';
import type { ModelScenario } from './modelScenarios';
import { mergeOrganizerEdits } from './organizerScenario';
import { hashEnergyRecord } from './buildingEnergyHash';
import { thermalReference, THERMAL_CATALOG_VERSION } from './materialThermalCatalog';
import type { MaterialThermalReference } from './materialThermalCatalog';
import { openingThermalReference, OPENING_THERMAL_VERSION } from './openingThermalCatalog';
import type { OpeningThermalReference } from './openingThermalCatalog';

export type EnergyLayerSource = {
  key: string;
  material: string;
  category: string;
  thicknessM: number | null;
  conductivityWmK: number | null;
  conductivityRef: string | null;
  embedded: boolean;
  thermalReference?: MaterialThermalReference | null;
};
export type EnergyElementSource = {
  globalId: string;
  expressId: number;
  name: string;
  tag: string;
  storey: string;
  kind: string;
  isExternal: boolean | null;
  externalRef: string | null;
  predefinedType: string | null;
  areaM2: number | null;
  areaRef: string | null;
  sourceU: number | null;
  uRef: string | null;
  changedAssembly: boolean;
  layers: EnergyLayerSource[];
  hostGlobalId?: string | null;
  openingReference?: OpeningThermalReference | null;
};
export type BuildingEnergyModel = {
  packageHash: string;
  ifcHash: string;
  variantId: string;
  variantName: string;
  modelHash: string;
  spaceCount: number;
  elements: EnergyElementSource[];
  thermalCatalogVersion?: string;
  openingThermalVersion?: string;
};
export type ThermalIfcSource = {
  evidence: OrganizerIfcEvidence;
  records: Map<string, StepRecord> | null;
};
export function readThermalIfc(raw: string, variant: OrganizerVariant): ThermalIfcSource {
  return {
    evidence: readOrganizerIfcEvidence(raw, variant.model),
    records: readOrganizerStep(raw),
  };
}
const positive = (raw: string | undefined) => {
  if (!raw || raw.length > 80 || !/^\+?\d+(?:\.\d*)?(?:[Ee][+-]?\d+)?$/u.test(raw)) return null;
  const n = Number(raw);
  return Number.isFinite(n) && n > 0 ? n : null;
};
function thermalUnit(
  records: Map<string, StepRecord>,
  reference: string | null,
  type: string,
): number | null {
  const assigned = projectUnitIds(records) ?? [];
  const candidates = reference
    ? [reference]
    : assigned.filter((id) => records.get(id)?.args[1] === `.${type}.`);
  if (candidates.length !== 1) return null;
  const unit = records.get(candidates[0]);
  if (unit?.type !== 'IFCDERIVEDUNIT' || unit.args[1] !== `.${type}.`) return null;
  const dimensions: Record<string, number> = {};
  let factor = 1;
  for (const id of stepReferences(unit.args[0])) {
    const entry = records.get(id),
      base = entry && records.get(entry.args[0]);
    if (
      entry?.type !== 'IFCDERIVEDUNITELEMENT' ||
      !/^-?\d$/u.test(entry.args[1]) ||
      base?.type !== 'IFCSIUNIT'
    )
      return null;
    const power = Number(entry.args[1]);
    const accepted: Record<string, [string, number]> = {
      '.MASSUNIT.': ['.GRAM.', base.args[2] === '.KILO.' ? 1 : base.args[2] === '$' ? 0.001 : NaN],
      '.LENGTHUNIT.': ['.METRE.', base.args[2] === '$' ? 1 : NaN],
      '.TIMEUNIT.': ['.SECOND.', base.args[2] === '$' ? 1 : NaN],
      '.THERMODYNAMICTEMPERATUREUNIT.': ['.KELVIN.', base.args[2] === '$' ? 1 : NaN],
    };
    const expected = accepted[base.args[1]];
    if (!expected || expected[0] !== base.args[3] || !Number.isFinite(expected[1])) return null;
    dimensions[base.args[1]] = (dimensions[base.args[1]] ?? 0) + power;
    factor *= expected[1] ** power;
  }
  const expected =
    type === 'THERMALCONDUCTIVITYUNIT'
      ? {
          '.MASSUNIT.': 1,
          '.LENGTHUNIT.': 1,
          '.TIMEUNIT.': -3,
          '.THERMODYNAMICTEMPERATUREUNIT.': -1,
        }
      : {
          '.MASSUNIT.': 1,
          '.LENGTHUNIT.': 0,
          '.TIMEUNIT.': -3,
          '.THERMODYNAMICTEMPERATUREUNIT.': -1,
        };
  return Object.entries(expected).every(([key, value]) => (dimensions[key] ?? 0) === value)
    ? factor
    : null;
}

export async function buildEnergyModel(
  data: OrganizerPackage,
  packageHash: string,
  variant: OrganizerVariant,
  sources: Record<string, ThermalIfcSource | undefined>,
  assemblies?: AssemblyScenario,
  legacy?: ModelScenario,
): Promise<BuildingEnergyModel> {
  const source = sources[variant.id];
  if (
    !source?.records ||
    source.evidence.parseState !== 'read' ||
    source.evidence.sourceHash !== variant.ifc.content_hash
  )
    throw new Error('Toplotni pregled nima preverljivega izvora IFC.');
  const records = source.records;
  const units: SourceUnits = Object.fromEntries(
    data.variants.map((v) => [v.id, sources[v.id]?.evidence.lengthUnit?.factorM ?? null]),
  );
  const pending = mergeAssemblies(data, packageHash, assemblies, []);
  const edits = mergeOrganizerEdits(data, packageHash, legacy, []);
  const quantitySets = new Map<string, StepRecord[]>();
  for (const record of records.values()) {
    if (record.type !== 'IFCRELDEFINESBYPROPERTIES') continue;
    const set = records.get(record.args[5]);
    if (set?.type !== 'IFCELEMENTQUANTITY') continue;
    for (const id of stepReferences(record.args[4]))
      quantitySets.set(id, [...(quantitySets.get(id) ?? []), set]);
  }
  const areaUnit = (unitRef: string) => {
    const ids =
      unitRef !== '$'
        ? [unitRef]
        : (projectUnitIds(records) ?? []).filter((id) => records.get(id)?.args[1] === '.AREAUNIT.');
    const unit = ids.length === 1 ? records.get(ids[0]) : null;
    return (
      unit?.type === 'IFCSIUNIT' &&
      unit.args[1] === '.AREAUNIT.' &&
      unit.args[2] === '$' &&
      unit.args[3] === '.SQUARE_METRE.'
    );
  };
  const elements: EnergyElementSource[] = variant.model.elements.map((element) => {
    const evidence = source.evidence.elements.find((e) => e.globalId === element.globalId);
    if (!evidence)
      throw new Error('Element toplotnega modela ni povezan z izvirnim GlobalId v IFC.');
    const external = evidence?.properties.filter(
      (p) => p.name === 'IsExternal' && p.valueType === 'IFCBOOLEAN',
    );
    const outside = external?.length === 1 ? external[0] : null;
    const uValues = evidence?.properties.filter(
      (p) => p.name === 'ThermalTransmittance' && p.valueType === 'IFCTHERMALTRANSMITTANCEMEASURE',
    );
    const u = uValues?.length === 1 ? uValues[0] : null;
    const uFactor = u ? thermalUnit(records, u.unitRef, 'THERMALTRANSMITTANCEUNIT') : null;
    const names = element.kind.toUpperCase().includes('WALL')
      ? ['NetSideArea']
      : ['NetArea', 'Area'];
    const areaCandidates = (quantitySets.get(`#${element.expressId}`) ?? []).flatMap((set) =>
      stepReferences(set.args[5]).flatMap((id) => {
        const q = records.get(id);
        return q?.type === 'IFCQUANTITYAREA' &&
          names.includes(stepString(q.args[0]) ?? '') &&
          areaUnit(q.args[2]) &&
          positive(q.args[3])
          ? [{ value: Number(q.args[3]), ref: `${set.id}/${q.id}` }]
          : [];
      }),
    );
    const area = areaCandidates.length === 1 ? areaCandidates[0] : null;
    const proposal = pending.elements.find(
      (p) => p.variantId === variant.id && p.globalId === element.globalId,
    )?.proposal;
    const changed =
      !!proposal ||
      edits.overrides.some(
        (o) => o.variantId === variant.id && element.layers.some((l) => l.rowId === o.rowId),
      );
    const layers: EnergyLayerSource[] = (
      proposal?.layers ??
      element.layers.map((l) => ({
        materialVariantId: variant.id,
        materialRowId: l.rowId,
        thicknessM: sourceThickness(data, variant.id, l.rowId, units),
      }))
    ).map((layer) => {
      const donor = data.variants.find((v) => v.id === layer.materialVariantId)!;
      const row = donor.rows.find((r) => r.id === layer.materialRowId)!;
      const metadata = donor.model.elements
        .flatMap((e) => e.layers)
        .find((l) => l.rowId === row.id)!;
      const material = !proposal
        ? (edits.overrides.find((o) => o.variantId === variant.id && o.rowId === row.id)
            ?.material ?? row.material)
        : row.material;
      const materialSource = sources[donor.id];
      const donorElement = materialSource?.evidence.elements.find(
        (e) => e.globalId === row.globalId,
      );
      const refs = new Set(donorElement?.materials.map((entry) => entry.materialRef));
      const conductivities =
        materialSource?.evidence.materials
          .filter((m) => refs.has(m.materialRef) && m.name === material)
          .flatMap((m) =>
            m.properties.filter(
              (p) =>
                p.name === 'ThermalConductivity' && p.valueType === 'IFCTHERMALCONDUCTIVITYMEASURE',
            ),
          ) ?? [];
      const property = conductivities.length === 1 ? conductivities[0] : null;
      const factor =
        property && materialSource?.records
          ? thermalUnit(materialSource.records, property.unitRef, 'THERMALCONDUCTIVITYUNIT')
          : null;
      return {
        key: `${donor.id}:${material}`,
        material,
        category: metadata.category,
        thicknessM: layer.thicknessM === null ? null : Number(layer.thicknessM),
        conductivityWmK:
          property && factor !== null && positive(property.value)
            ? Number(property.value) * factor
            : null,
        conductivityRef:
          property && factor !== null ? `${donor.ifc.content_hash}/${property.propertyRef}` : null,
        embedded: metadata.category === 'steel' && layer.thicknessM === null,
        thermalReference: thermalReference(material) ?? null,
      };
    });
    return {
      globalId: element.globalId,
      expressId: element.expressId,
      name: element.name,
      tag: element.tag,
      storey: element.storey,
      kind: element.kind,
      isExternal: outside?.value === '.T.' ? true : outside?.value === '.F.' ? false : null,
      externalRef: outside ? `${outside.setRef}/${outside.propertyRef}` : null,
      predefinedType: records.get(`#${element.expressId}`)?.args.at(-1) ?? null,
      areaM2: area?.value ?? null,
      areaRef: area?.ref ?? null,
      sourceU:
        !changed && u && uFactor !== null && positive(u.value) ? Number(u.value) * uFactor : null,
      uRef: !changed && u && uFactor !== null ? `${u.setRef}/${u.propertyRef}` : null,
      changedAssembly: changed,
      layers,
    };
  });
  // An opening inherits a thermal boundary only through one unambiguous,
  // actual fills/voids relation to a host with an explicit IsExternal property.
  const openings = elements.map((element) => {
    if (!/^(IFCWINDOW|IFCDOOR)$/u.test(element.kind.toUpperCase())) return element;
    const fills = [...records.values()].filter(
      (r) => r.type === 'IFCRELFILLSELEMENT' && r.args[5] === `#${element.expressId}`,
    );
    const voids =
      fills.length === 1
        ? [...records.values()].filter(
            (r) => r.type === 'IFCRELVOIDSELEMENT' && r.args[5] === fills[0].args[4],
          )
        : [];
    const host =
      voids.length === 1 ? elements.find((e) => `#${e.expressId}` === voids[0].args[4]) : undefined;
    const isExternal = element.isExternal ?? host?.isExternal ?? null;
    return {
      ...element,
      isExternal,
      hostGlobalId: host?.globalId ?? null,
      externalRef:
        element.externalRef ??
        (host?.externalRef ? `${fills[0].id}/${voids[0].id}/${host.externalRef}` : null),
      openingReference: openingThermalReference(
        element.kind,
        element.layers.map((l) => l.material),
        isExternal,
      ),
    };
  });
  const identity = {
    thermalCatalogVersion: THERMAL_CATALOG_VERSION,
    openingThermalVersion: OPENING_THERMAL_VERSION,
    packageHash,
    ifcHash: variant.ifc.content_hash,
    variantId: variant.id,
    elements: openings,
  };
  return {
    ...identity,
    variantName: variant.name,
    spaceCount: variant.model.spaceCount,
    modelHash: (await hashEnergyRecord(identity)).content_hash,
  };
}
