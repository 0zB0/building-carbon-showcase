import type { StudyModelMetadata } from './ifcStudyModel';
import {
  projectUnitIds,
  readOrganizerStep,
  sourceLengthUnit,
  stepReferences,
  stepString,
} from './organizerStep';
import type { StepRecord } from './organizerStep';

export type IfcSourceProperty = {
  propertyRef: string;
  setRef: string;
  setName: string;
  name: string;
  value: string;
  valueType: string;
  unitRef: string | null;
  densityKgM3: string | null;
  resolvedUnitRefs: string[];
};
export type IfcMaterialEvidence = {
  materialRef: string;
  name: string;
  category: string | null;
  properties: IfcSourceProperty[];
};
export type IfcElementEvidence = {
  globalId: string;
  expressId: number;
  properties: IfcSourceProperty[];
  materials: { materialRef: string; path: string[] }[];
};
export type OrganizerIfcEvidence = {
  sourceHash: string;
  parseState: 'read' | 'unsupported';
  lengthUnit: { factorM: string; reference: string } | null;
  elements: IfcElementEvidence[];
  materials: IfcMaterialEvidence[];
  analysisModelRefs: string[];
};
const properties = new Set([
  'IsExternal',
  'ThermalTransmittance',
  'ThermalConductivity',
  'MassDensity',
  'StrengthClass',
  'ReinforcementStrengthClass',
  'ReinforcementVolumeRatio',
  'YoungModulus',
  'ShearModulus',
  'PoissonRatio',
  'CompressiveStrength',
  'YieldStress',
  'LoadBearing',
]);
const siLength: Record<string, number> = {
  $: 0,
  '.MILLI.': -3,
  '.CENTI.': -2,
  '.DECI.': -1,
  '.KILO.': 3,
};
const siMass: Record<string, number> = { $: -3, '.MILLI.': -6, '.KILO.': 0 };
function positiveStepDecimal(raw: string, unitPower = 0): string | null {
  const m = /^\+?(\d+)(?:\.(\d*))?(?:[Ee]([+-]?\d+))?$/u.exec(raw);
  if (!m || raw.length > 80 || !/[1-9]/u.test(m[1] + (m[2] ?? ''))) return null;
  const exponent = Number(m[3] ?? 0) + unitPower,
    part = m[2] ?? '';
  if (!Number.isInteger(exponent) || Math.abs(exponent) > 24) return null;
  const digits = (m[1] + part).replace(/^0+(?=\d)/u, ''),
    scale = part.length - exponent;
  const padded = digits.padStart(scale + 1, '0');
  const plain =
    scale <= 0 ? digits + '0'.repeat(-scale) : `${padded.slice(0, -scale)}.${padded.slice(-scale)}`;
  const normalized = plain.includes('.') ? plain.replace(/\.?0+$/u, '') : plain;
  return normalized.length < 80 ? normalized : null;
}
function densityUnit(records: Map<string, StepRecord>, id: string | undefined) {
  const unit = id ? records.get(id) : undefined;
  if (unit?.type !== 'IFCDERIVEDUNIT' || unit.args[1] !== '.MASSDENSITYUNIT.') return null;
  const elements = stepReferences(unit.args[0]).map((r) => records.get(r));
  if (elements.length !== 2 || elements.some((e) => e?.type !== 'IFCDERIVEDUNITELEMENT'))
    return null;
  const mass = elements.find((e) => e!.args[1] === '1'),
    length = elements.find((e) => e!.args[1] === '-3');
  const massUnit = mass && records.get(mass.args[0]),
    lengthUnit = length && records.get(length.args[0]);
  if (
    massUnit?.type !== 'IFCSIUNIT' ||
    lengthUnit?.type !== 'IFCSIUNIT' ||
    massUnit.args[1] !== '.MASSUNIT.' ||
    massUnit.args[3] !== '.GRAM.' ||
    lengthUnit.args[1] !== '.LENGTHUNIT.' ||
    lengthUnit.args[3] !== '.METRE.' ||
    massUnit.args[0] !== '*' ||
    lengthUnit.args[0] !== '*' ||
    !(massUnit.args[2] in siMass) ||
    !(lengthUnit.args[2] in siLength)
  )
    return null;
  return {
    power: siMass[massUnit.args[2]] - 3 * siLength[lengthUnit.args[2]],
    refs: [unit.id, mass!.id, massUnit.id, length!.id, lengthUnit.id],
  };
}
export function readOrganizerIfcEvidence(
  raw: string,
  model: StudyModelMetadata,
): OrganizerIfcEvidence {
  const result: OrganizerIfcEvidence = {
    sourceHash: model.sourceHash,
    parseState: 'unsupported',
    lengthUnit: null,
    elements: [],
    materials: [],
    analysisModelRefs: [],
  };
  const records = readOrganizerStep(raw);
  if (!records) return result;
  result.parseState = 'read';
  result.lengthUnit = sourceLengthUnit(records);
  result.analysisModelRefs = [...records.values()]
    .filter((r) => r.type === 'IFCSTRUCTURALANALYSISMODEL')
    .map((r) => r.id);
  const densityIds = (projectUnitIds(records) ?? []).filter(
    (id) =>
      records.get(id)?.type === 'IFCDERIVEDUNIT' &&
      records.get(id)?.args[1] === '.MASSDENSITYUNIT.',
  );
  const globalDensityUnit = densityIds.length === 1 ? densityIds[0] : undefined;
  const readProperty = (id: string, set: StepRecord): IfcSourceProperty | null => {
    const property = records.get(id);
    if (property?.type !== 'IFCPROPERTYSINGLEVALUE') return null;
    const name = stepString(property.args[0]);
    if (!name || !properties.has(name)) return null;
    const nominal = /^([A-Z0-9_]+)\(([\s\S]*)\)$/iu.exec(property.args[2]);
    if (!nominal || nominal[2].length > 4000) return null;
    const valueType = nominal[1].toUpperCase(),
      value = nominal[2].startsWith("'") ? stepString(nominal[2]) : nominal[2];
    if (value === null) return null;
    const unitRef = /^#\d+$/u.test(property.args[3]) ? property.args[3] : null;
    // A missing globally assigned MASSDENSITYUNIT is not repaired by assuming
    // kg/m³ from the usual convention or from the length/mass unit names.
    const unit = densityUnit(
      records,
      property.args[3] === '$' ? globalDensityUnit : (unitRef ?? undefined),
    );
    const decimal =
      name === 'MassDensity' && valueType === 'IFCMASSDENSITYMEASURE'
        ? positiveStepDecimal(value, unit?.power ?? 0)
        : null;
    return {
      propertyRef: property.id,
      setRef: set.id,
      setName: stepString(set.args[set.type === 'IFCPROPERTYSET' ? 2 : 0]) ?? set.type,
      name,
      value,
      valueType,
      unitRef,
      densityKgM3: decimal && unit ? decimal : null,
      resolvedUnitRefs: unit?.refs ?? [],
    };
  };
  const materialIndex = new Map<string, IfcMaterialEvidence>();
  for (const record of records.values()) {
    if (record.type !== 'IFCMATERIAL') continue;
    const name = stepString(record.args[0]);
    if (name === null) continue;
    const material = {
      materialRef: record.id,
      name,
      category: stepString(record.args[2]),
      properties: [],
    };
    materialIndex.set(record.id, material);
    result.materials.push(material);
  }
  const elementIndex = new Map<string, IfcElementEvidence>();
  for (const element of model.elements) {
    const record = records.get(`#${element.expressId}`);
    if (
      !record ||
      record.type !== element.kind.toUpperCase() ||
      stepString(record.args[0]) !== element.globalId
    )
      continue;
    const evidence = {
      globalId: element.globalId,
      expressId: element.expressId,
      properties: [],
      materials: [],
    };
    elementIndex.set(record.id, evidence);
    result.elements.push(evidence);
  }
  const materialPaths = (
    id: string,
    path: string[] = [],
  ): { materialRef: string; path: string[] }[] => {
    if (path.includes(id) || path.length > 8) return [];
    if (materialIndex.has(id)) return [{ materialRef: id, path: [...path, id] }];
    const record = records.get(id);
    if (!record) return [];
    const refs = [
      'IFCMATERIALLAYERSETUSAGE',
      'IFCMATERIALLAYER',
      'IFCMATERIALCONSTITUENT',
      'IFCMATERIALPROFILESETUSAGE',
    ].includes(record.type)
      ? [record.args[record.type === 'IFCMATERIALCONSTITUENT' ? 2 : 0]]
      : record.type === 'IFCMATERIALLAYERSET'
        ? stepReferences(record.args[0])
        : record.type === 'IFCMATERIALCONSTITUENTSET'
          ? stepReferences(record.args[2])
          : [];
    return refs.flatMap((ref) => materialPaths(ref, [...path, id]));
  };
  for (const record of records.values()) {
    if (record.type === 'IFCMATERIALPROPERTIES') {
      const material = materialIndex.get(record.args[3]);
      if (material)
        material.properties.push(
          ...stepReferences(record.args[2]).flatMap((id) => readProperty(id, record) ?? []),
        );
    }
    if (record.type === 'IFCRELDEFINESBYPROPERTIES') {
      const set = records.get(record.args[5]);
      if (set?.type !== 'IFCPROPERTYSET') continue;
      const observations = stepReferences(set.args[4]).flatMap((id) => readProperty(id, set) ?? []);
      for (const id of stepReferences(record.args[4]))
        elementIndex.get(id)?.properties.push(...observations);
    }
    if (record.type === 'IFCRELASSOCIATESMATERIAL') {
      const paths = materialPaths(record.args[5], [record.id]);
      for (const id of stepReferences(record.args[4]))
        elementIndex.get(id)?.materials.push(...paths);
    }
  }
  return result;
}
export function materialSourceEvidence(
  evidence: OrganizerIfcEvidence | undefined,
  globalId: string,
  material: string,
) {
  const element = evidence?.elements.find((e) => e.globalId === globalId);
  const refs = new Set(element?.materials.map((m) => m.materialRef));
  return evidence?.materials.filter((m) => refs.has(m.materialRef) && m.name === material) ?? [];
}
