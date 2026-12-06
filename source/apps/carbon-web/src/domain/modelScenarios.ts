import { candidateBlockers, factorContribution, sumDecimals } from './quarryStudy';
import type { QuarryStudy, QuarryChoice, QuarryCandidate, VariantLayer } from './quarryStudy';
import type { StudyModelElement } from './ifcStudyModel';

export type ModelOverride = {
  variantId: string;
  sourceHash: string;
  rowId: string;
  material: string;
  candidateId: string | null;
  status: 'pending';
};
export type ModelScenario = { version: 1; studyHash: string; overrides: ModelOverride[] };
export function validateModelScenario(value: unknown): asserts value is ModelScenario {
  const s = value as ModelScenario;
  const hash = (v: unknown) => typeof v === 'string' && /^[a-f0-9]{64}$/u.test(v);
  const text = (v: unknown) => typeof v === 'string' && v.length > 0 && v.length < 1000;
  if (
    !s ||
    s.version !== 1 ||
    !hash(s.studyHash) ||
    !Array.isArray(s.overrides) ||
    s.overrides.length > 1000 ||
    s.overrides.some(
      (o) =>
        !o ||
        ![o.variantId, o.rowId, o.material].every(text) ||
        !hash(o.sourceHash) ||
        (o.candidateId !== null && !text(o.candidateId)) ||
        o.status !== 'pending',
    ) ||
    new Set(s.overrides.map((o) => `${o.variantId}:${o.rowId}`)).size !== s.overrides.length
  )
    throw new Error('Neveljaven delovni scenarij modela.');
}
const familyIndexes = new WeakMap<QuarryStudy, Map<string, string>>();
export function materialFamily(study: QuarryStudy, material: string): string {
  if (material === 'Križno lepljen les (CLT)') return 'structural-timber';
  if (material.startsWith('Armaturno jeklo')) return 'reinforcement';
  let index = familyIndexes.get(study);
  if (!index) {
    index = new Map();
    for (const v of study.variants) {
      const rows = new Map(v.rows.map((r) => [r.id, r]));
      for (const e of v.model?.elements ?? [])
        for (const layer of e.layers) {
          const row = rows.get(layer.rowId);
          if (!row) continue;
          const prior = index.get(row.material);
          index.set(row.material, prior && prior !== layer.category ? 'unknown' : layer.category);
        }
    }
    familyIndexes.set(study, index);
  }
  return index.get(material) ?? 'unknown';
}
const structural = new Set(['concrete', 'brick', 'structural-timber', 'reinforcement', 'steel']);
const nonStructural = new Set([
  'gypsum',
  'insulation',
  'plaster',
  'glass',
  'plastic',
  'bitumen',
  'gravel',
  'screed',
  'wood',
]);
export function replacementGuard(
  study: QuarryStudy,
  element: StudyModelElement | undefined,
  row: VariantLayer,
  target: string,
) {
  const from = materialFamily(study, row.material),
    to = materialFamily(study, target);
  const blocked: string[] = [],
    review: string[] = [];
  if (!study.materials.some((m) => m.name === target))
    blocked.push('Ciljni material ni v preverjenem naboru.');
  if (row.material !== target) {
    if (
      structural.has(from) &&
      nonStructural.has(to) &&
      (element?.loadBearing === true ||
        ['IFCFOOTING', 'IFCCOLUMN', 'IFCBEAM'].includes(element?.kind ?? ''))
    )
      blocked.push(
        'Nosilnega sloja ni mogoče nadomestiti z nenosilnim materialom. Potrebna je druga projektna rešitev.',
      );
    else if (structural.has(from) || structural.has(to))
      review.push(
        'Sprememba konstrukcijskega materiala: statika, požarna in toplotna ustreznost niso potrjene.',
      );
    if (element?.loadBearing == null)
      review.push('Nosilnost ni navedena v IFC; potreben je pregled projektanta.');
    review.push(
      'Geometrija in prostornina izvirnega sloja ostaneta enaki. Nova debelina in gostota nista določeni.',
    );
    review.push(
      'Ostali sloji in morebitna armatura se ne prilagodijo samodejno; pregledati je treba celotno sestavo.',
    );
  }
  review.push('Izbira izdelka ostaja predlog za ročni pregled.');
  return { blocked, review };
}
export type ModelLine = {
  row: VariantLayer;
  material: string;
  candidate: QuarryCandidate | undefined;
  quantity: string | null;
  total: string | null;
  method: string | null;
  blockers: string[];
  warnings: string[];
  changed: boolean;
  reviewed: boolean;
};
export function modelLines(
  study: QuarryStudy,
  variantId: string,
  choices: Record<string, QuarryChoice>,
  overrides: ModelOverride[] = [],
  today = new Date().toISOString().slice(0, 10),
): ModelLine[] {
  const variant = study.variants.find((v) => v.id === variantId);
  if (!variant) throw new Error('Neznana varianta modela.');
  const active = overrides.filter((o) => o.variantId === variantId);
  const rowIndex = new Map(variant.rows.map((r) => [r.id, r]));
  const elementIndex = new Map(variant.model?.elements.map((e) => [e.globalId, e]));
  const materialIndex = new Map(study.materials.map((m) => [m.name, m]));
  const overrideIndex = new Map(active.map((o) => [o.rowId, o]));
  if (active.some((o) => o.sourceHash !== variant.ifc.content_hash || !rowIndex.has(o.rowId)))
    throw new Error(
      'Scenarij pripada drugemu izvirniku IFC. Najprej preglej ali odstrani stare zamenjave.',
    );
  return variant.rows.map((row) => {
    const override = overrideIndex.get(row.id),
      material = override?.material ?? row.material;
    const entry = materialIndex.get(material),
      choice = choices[material];
    const candidate = entry?.candidates.find(
      (c) =>
        c.id === (override ? override.candidateId : (choice?.candidateId ?? entry.suggestedId)),
    );
    const element = elementIndex.get(row.globalId);
    const guard = override
      ? replacementGuard(study, element, row, material)
      : { blocked: [], review: [] };
    const blockers = [
      ...guard.blocked,
      ...(candidate ? candidateBlockers(candidate, today) : ['Ni preverjenega EPD-faktorja.']),
    ];
    if (!override && choice?.decision === 'rejected') blockers.push('Povezava z EPD je zavrnjena.');
    const crossMaterial = material !== row.material;
    let quantity: string | null = null;
    if (candidate?.declaredUnit === 'm3') quantity = row.volume;
    else if (!crossMaterial && candidate?.declaredUnit === 'm2') quantity = row.area;
    else if (!crossMaterial && candidate?.declaredUnit === 'kg') quantity = row.mass;
    else if (!crossMaterial && candidate?.declaredUnit === 't' && row.mass !== null)
      quantity = factorContribution(row.mass, '1', '1000');
    if (quantity === null)
      blockers.push(
        crossMaterial
          ? 'Za drug material ni dokazane količine v deklarirani enoti; masa izvirnika se ne prenese.'
          : 'Manjka količina v deklarirani enoti.',
      );
    return {
      row,
      material,
      candidate,
      quantity,
      total:
        !blockers.length &&
        quantity !== null &&
        candidate?.factor !== null &&
        candidate?.factor !== undefined &&
        candidate.declaredAmount
          ? factorContribution(quantity, candidate.factor, candidate.declaredAmount)
          : null,
      method: candidate?.method ?? null,
      blockers,
      warnings: [...guard.review, ...(candidate?.warnings ?? [])],
      changed: !!override,
      reviewed: !override && choice?.decision === 'accepted',
    };
  });
}
export function modelSummary(lines: ModelLine[], method: string) {
  const included = lines.filter((l) => l.method === method && l.total !== null);
  return {
    total: included.length ? sumDecimals(included.map((l) => l.total!)) : null,
    included: included.length,
    unresolved: lines.filter((l) => l.total === null).length,
    otherMethods: lines.filter((l) => l.total !== null && l.method !== method).length,
    reviewed: included.filter((l) => l.reviewed).length,
  };
}
export function comparableDelta(
  before: ModelLine[],
  after: ModelLine[],
  method: string,
): string | null {
  // No apparent saving by dropping an unresolved row or moving it to another method.
  const a = before.filter((l) => l.method === method && l.total !== null),
    b = after.filter((l) => l.method === method && l.total !== null);
  if (!a.length || a.length !== b.length || a.some((l) => !b.some((r) => r.row.id === l.row.id)))
    return null;
  const negate = (n: string) => (n.startsWith('-') ? n.slice(1) : `-${n}`);
  return sumDecimals([...b.map((l) => l.total!), ...a.map((l) => negate(l.total!))]);
}
