import type { OrganizerPackage, OrganizerVariant } from './organizerPackage';
import type { StudyModelElement } from './ifcStudyModel';
import type { ModelScenario } from './modelScenarios';
import { organizerLayerRole, organizerMaterialOptions } from './organizerScenario';
import { sumDecimals } from './quarryStudy';

export type AssemblyLayer = {
  templateRowId: string;
  materialVariantId: string;
  materialRowId: string;
  thicknessM: string | null;
  density: { value: string; evidence: string } | null;
};
export const engineeringFields = ['supports', 'connections', 'loads', 'mechanics'] as const;
export type EngineeringField = (typeof engineeringFields)[number];
export type EngineeringObservation = { value: string; evidence: string };
export type AssemblyProposal = {
  templateVariantId: string;
  templateGlobalId: string;
  layers: AssemblyLayer[];
  engineering: Record<EngineeringField, EngineeringObservation>;
  loadPaths: { fromGlobalId: string; evidence: string }[];
};
export type AssemblyEdit = {
  variantId: string;
  sourceHash: string;
  globalId: string;
  proposal: AssemblyProposal | null;
};
export type AssemblyScenario = { version: 1; studyHash: string; elements: AssemblyEdit[] };
export type SourceUnits = Record<string, string | null>;
const decimal = (v: unknown): v is string =>
  typeof v === 'string' && v.length < 80 && /^(?:0|[1-9]\d*)(?:\.\d+)?$/u.test(v);
const positive = (v: unknown): v is string => decimal(v) && /[1-9]/u.test(v);
const text = (v: unknown): v is string => typeof v === 'string' && v.length > 0 && v.length <= 4000;
const hash = (v: unknown) => typeof v === 'string' && /^[a-f0-9]{64}$/u.test(v);
const only = (v: object, keys: string[]) => Object.keys(v).every((k) => keys.includes(k));

/** Exact decimal rational arithmetic; working quantities are rounded half-up to
 * six decimal places. Source observations are never rounded or overwritten. */
export function assemblyRatio(numerators: string[], denominators: string[] = []): string {
  const fraction = (values: string[]) =>
    values.reduce(
      (a, s) => {
        if (!decimal(s)) throw new Error('Neveljavna količina sestave.');
        const [whole, part = ''] = s.split('.');
        return { n: a.n * BigInt(whole + part), d: a.d * 10n ** BigInt(part.length) };
      },
      { n: 1n, d: 1n },
    );
  const a = fraction(numerators),
    b = fraction(denominators);
  const n = a.n * b.d,
    d = a.d * b.n;
  if (d <= 0n) throw new Error('Osnova za količino mora biti pozitivna.');
  const scaled = (n * 1000000n + d / 2n) / d;
  return `${scaled / 1000000n}.${(scaled % 1000000n).toString().padStart(6, '0')}`.replace(
    /\.?0+$/u,
    '',
  );
}

export function assemblyTemplates(
  data: OrganizerPackage,
  _variant: OrganizerVariant,
  element: StudyModelElement,
) {
  return data.variants.flatMap((v) => {
    const peers = v.model.elements.filter(
      (e) =>
        e.tag === element.tag &&
        e.storey === element.storey &&
        e.kind.toUpperCase() === element.kind.toUpperCase(),
    );
    return peers.length === 1 && peers[0].loadBearing === element.loadBearing
      ? [{ variant: v, element: peers[0] }]
      : [];
  });
}
export function assemblySource(data: OrganizerPackage, variantId: string, rowId: string) {
  const variant = data.variants.find((v) => v.id === variantId);
  const row = variant?.rows.find((r) => r.id === rowId);
  const layer = variant?.model.elements.flatMap((e) => e.layers).find((l) => l.rowId === rowId);
  if (!variant || !row || !layer) throw new Error('Manjka izvor sloja sestave.');
  return { variant, row, layer };
}
export function sourceThickness(
  data: OrganizerPackage,
  variantId: string,
  rowId: string,
  units: SourceUnits,
) {
  const { layer } = assemblySource(data, variantId, rowId);
  return positive(layer.thickness) && positive(units[variantId])
    ? assemblyRatio([layer.thickness, units[variantId]!])
    : null;
}
export function createAssembly(
  data: OrganizerPackage,
  variant: OrganizerVariant,
  element: StudyModelElement,
  templateVariantId: string,
  units: SourceUnits,
  legacy?: ModelScenario,
): AssemblyEdit {
  const template = assemblyTemplates(data, variant, element).find(
    (a) => a.variant.id === templateVariantId,
  );
  if (!template) throw new Error('Sestava ne pripada ustreznemu izvornemu elementu.');
  const layers = template.element.layers.map((l): AssemblyLayer => {
    const { row } = assemblySource(data, template.variant.id, l.rowId);
    const material =
      template.variant.id === variant.id
        ? legacy?.overrides.find((o) => o.variantId === variant.id && o.rowId === row.id)?.material
        : undefined;
    const donor =
      material && material !== row.material
        ? assemblyTemplates(data, template.variant, template.element)
            .flatMap((p) =>
              p.element.layers.map((x) => assemblySource(data, p.variant.id, x.rowId)),
            )
            .find((p) => p.row.layer === row.layer && p.row.material === material)
        : undefined;
    return {
      templateRowId: row.id,
      materialVariantId: donor?.variant.id ?? template.variant.id,
      materialRowId: donor?.row.id ?? row.id,
      thicknessM: sourceThickness(data, template.variant.id, row.id, units),
      density: null,
    };
  });
  return {
    variantId: variant.id,
    sourceHash: variant.ifc.content_hash,
    globalId: element.globalId,
    proposal: {
      templateVariantId: template.variant.id,
      templateGlobalId: template.element.globalId,
      layers,
      engineering: {
        supports: { value: '', evidence: '' },
        connections: { value: '', evidence: '' },
        loads: { value: '', evidence: '' },
        mechanics: { value: '', evidence: '' },
      },
      loadPaths: [],
    },
  };
}

/** Shape validation also applies on restore, before the source manifest loads.
 * No user-controlled result/approval field is accepted in this draft schema. */
export function validateAssemblyScenario(value: unknown): asserts value is AssemblyScenario {
  const s = value as AssemblyScenario;
  const invalid = () => {
    throw new Error('Neveljaven predlog sestave.');
  };
  if (
    !s ||
    !only(s, ['version', 'studyHash', 'elements']) ||
    s.version !== 1 ||
    !hash(s.studyHash) ||
    !Array.isArray(s.elements) ||
    s.elements.length > 500
  )
    invalid();
  const keys = new Set<string>();
  for (const e of s.elements) {
    if (
      !e ||
      !only(e, ['variantId', 'sourceHash', 'globalId', 'proposal']) ||
      !text(e.variantId) ||
      !text(e.globalId) ||
      !hash(e.sourceHash) ||
      keys.has(`${e.variantId}:${e.globalId}`)
    )
      invalid();
    keys.add(`${e.variantId}:${e.globalId}`);
    const p = e.proposal;
    if (p === null) continue;
    if (
      !p ||
      !only(p, ['templateVariantId', 'templateGlobalId', 'layers', 'engineering', 'loadPaths']) ||
      !text(p.templateVariantId) ||
      !text(p.templateGlobalId) ||
      !Array.isArray(p.layers) ||
      p.layers.length < 1 ||
      p.layers.length > 100 ||
      !p.engineering ||
      !only(p.engineering, [...engineeringFields]) ||
      !Array.isArray(p.loadPaths) ||
      p.loadPaths.length > 200
    )
      invalid();
    for (const l of p.layers) {
      if (
        !l ||
        !only(l, [
          'templateRowId',
          'materialVariantId',
          'materialRowId',
          'thicknessM',
          'density',
        ]) ||
        ![l.templateRowId, l.materialVariantId, l.materialRowId].every(text) ||
        (l.thicknessM !== null && !positive(l.thicknessM)) ||
        (l.density !== null &&
          (!l.density ||
            !only(l.density, ['value', 'evidence']) ||
            !positive(l.density.value) ||
            !text(l.density.evidence) ||
            !l.density.evidence.trim()))
      )
        invalid();
    }
    if (new Set(p.layers.map((l) => l.templateRowId)).size !== p.layers.length) invalid();
    for (const field of engineeringFields) {
      const observation = p.engineering[field];
      if (
        !observation ||
        !only(observation, ['value', 'evidence']) ||
        [observation.value, observation.evidence].some(
          (v) => typeof v !== 'string' || v.length > 4000,
        )
      )
        invalid();
    }
    for (const path of p.loadPaths)
      if (
        !path ||
        !only(path, ['fromGlobalId', 'evidence']) ||
        !text(path.fromGlobalId) ||
        !text(path.evidence) ||
        !path.evidence.trim() ||
        path.fromGlobalId === e.globalId
      )
        invalid();
    if (new Set(p.loadPaths.map((p) => p.fromGlobalId)).size !== p.loadPaths.length) invalid();
  }
}
export function validateAssemblies(
  data: OrganizerPackage,
  sourceHash: string,
  scenario: AssemblyScenario,
) {
  validateAssemblyScenario(scenario);
  if (scenario.studyHash !== sourceHash)
    throw new Error('Sestave pripadajo prejšnji različici izvornega paketa.');
  for (const edit of scenario.elements) {
    const v = data.variants.find((v) => v.id === edit.variantId);
    const e = v?.model.elements.find((e) => e.globalId === edit.globalId);
    if (!v || !e || v.ifc.content_hash !== edit.sourceHash)
      throw new Error('Izvor elementa sestave se ne ujema.');
    const p = edit.proposal;
    if (!p) continue;
    const template = assemblyTemplates(data, v, e).find(
      (a) => a.variant.id === p.templateVariantId && a.element.globalId === p.templateGlobalId,
    );
    if (
      !template ||
      template.element.layers.length !== p.layers.length ||
      template.element.layers.some((l, i) => l.rowId !== p.layers[i].templateRowId)
    )
      throw new Error('Predlog mora pokrivati celotno izvorno sestavo.');
    for (const layer of p.layers) {
      const base = assemblySource(data, template.variant.id, layer.templateRowId);
      const donor = assemblySource(data, layer.materialVariantId, layer.materialRowId);
      if (base.layer.thickness === null && layer.thicknessM !== null)
        throw new Error('Sestavina brez debeline ne sme dobiti izmišljene debeline.');
      const peers = assemblyTemplates(data, template.variant, template.element);
      if (
        !peers.some(
          (a) => a.variant.id === donor.variant.id && a.element.globalId === donor.row.globalId,
        ) ||
        donor.row.layer !== base.row.layer ||
        organizerLayerRole(donor.layer.category, donor.row.material) !==
          organizerLayerRole(base.layer.category, base.row.material) ||
        !organizerMaterialOptions(data, template.variant, base.row).includes(donor.row.material)
      )
        throw new Error('Material ne ustreza vlogi sloja sestave.');
    }
    for (const path of p.loadPaths)
      if (!v.model.elements.some((other) => other.globalId === path.fromGlobalId))
        throw new Error('Povezava obtežbe ne pripada izvornemu modelu.');
  }
  // A directed load graph cannot be certified here, but contradictory cycles
  // (including those introduced by another element) are refused at save time.
  const edges = new Map<string, string[]>();
  for (const e of scenario.elements)
    for (const p of e.proposal?.loadPaths ?? []) {
      const from = `${e.variantId}:${p.fromGlobalId}`,
        to = `${e.variantId}:${e.globalId}`;
      edges.set(from, [...(edges.get(from) ?? []), to]);
    }
  const active = new Set<string>(),
    visited = new Set<string>();
  const visit = (id: string) => {
    if (active.has(id)) throw new Error('Predlog prenosa obtežb vsebuje krožno povezavo.');
    if (visited.has(id)) return;
    active.add(id);
    for (const next of edges.get(id) ?? []) visit(next);
    active.delete(id);
    visited.add(id);
  };
  for (const id of edges.keys()) visit(id);
}
export function mergeAssemblies(
  data: OrganizerPackage,
  sourceHash: string,
  saved: AssemblyScenario | undefined,
  edits: AssemblyEdit[],
): AssemblyScenario {
  if (saved) validateAssemblies(data, sourceHash, saved);
  validateAssemblies(data, sourceHash, { version: 1, studyHash: sourceHash, elements: edits });
  const elements = new Map((saved?.elements ?? []).map((e) => [`${e.variantId}:${e.globalId}`, e]));
  for (const edit of edits) {
    const key = `${edit.variantId}:${edit.globalId}`;
    if (edit.proposal) elements.set(key, edit);
    else elements.delete(key);
  }
  const result: AssemblyScenario = {
    version: 1,
    studyHash: sourceHash,
    elements: [...elements.values()],
  };
  validateAssemblies(data, sourceHash, result);
  return result;
}
const commonArea = (variant: OrganizerVariant, globalId: string) => {
  const areas = [
    ...new Set(
      variant.rows
        .filter((r) => r.globalId === globalId && positive(r.area))
        .map((r) => assemblyRatio([r.area!])),
    ),
  ];
  return areas.length === 1 && positive(areas[0]) ? areas[0] : null;
};
export function assemblyQuantities(data: OrganizerPackage, edit: AssemblyEdit, units: SourceUnits) {
  const p = edit.proposal;
  if (!p) return [];
  const target = data.variants.find((v) => v.id === edit.variantId)!;
  const donor = data.variants.find((v) => v.id === p.templateVariantId)!;
  const targetArea = commonArea(target, edit.globalId),
    donorArea = commonArea(donor, p.templateGlobalId);
  return p.layers.map((l) => {
    const base = assemblySource(data, donor.id, l.templateRowId);
    const material = assemblySource(data, l.materialVariantId, l.materialRowId);
    const thickness = sourceThickness(data, donor.id, l.templateRowId, units);
    // Null-thickness constituents (e.g. reinforcement) are carried only for the
    // unchanged source assembly. We never scale reinforcement with core depth.
    const coreChanged = p.layers.some(
      (x) =>
        ['concrete', 'brick'].includes(
          assemblySource(data, donor.id, x.templateRowId).layer.category,
        ) &&
        ((positive(x.thicknessM) ? assemblyRatio([x.thicknessM]) : null) !==
          sourceThickness(data, donor.id, x.templateRowId, units) ||
          assemblySource(data, x.materialVariantId, x.materialRowId).row.material !==
            assemblySource(data, donor.id, x.templateRowId).row.material),
    );
    let volume: string | null = null;
    if (base.row.volume !== null && targetArea && donorArea) {
      if (positive(thickness) && positive(l.thicknessM))
        volume = assemblyRatio([base.row.volume, targetArea, l.thicknessM], [donorArea, thickness]);
      else if (
        base.layer.thickness === null &&
        !coreChanged &&
        l.materialRowId === l.templateRowId &&
        l.materialVariantId === donor.id
      )
        volume = assemblyRatio([base.row.volume, targetArea], [donorArea]);
    }
    const mass =
      volume === null
        ? null
        : l.density
          ? positive(l.density.value)
            ? assemblyRatio([volume, l.density.value])
            : null
          : material.row.mass !== null && positive(material.row.volume)
            ? assemblyRatio([volume, material.row.mass], [material.row.volume])
            : null;
    const density = l.density
      ? positive(l.density.value)
        ? l.density.value
        : null
      : material.row.mass !== null && positive(material.row.volume)
        ? assemblyRatio([material.row.mass], [material.row.volume])
        : null;
    return {
      layer: l,
      base,
      material,
      volume,
      mass,
      density,
      area: targetArea,
      densityOrigin: l.density ? ('manual' as const) : ('schedule' as const),
    };
  });
}
export function assemblyTotals(quantities: ReturnType<typeof assemblyQuantities>) {
  return {
    mass:
      quantities.length > 0 && quantities.every((q) => q.mass !== null)
        ? sumDecimals(quantities.map((q) => q.mass!))
        : null,
  };
}
export function assemblyReadiness(edit: AssemblyEdit) {
  const p = edit.proposal;
  return {
    status: 'missing_data' as const,
    fields: engineeringFields.map((key) => ({
      key,
      state:
        p?.engineering[key].value.trim() && p.engineering[key].evidence.trim()
          ? ('review' as const)
          : ('missing' as const),
    })),
    loadPath: p?.loadPaths.length ? ('review' as const) : ('missing' as const),
    solver: 'not_connected' as const,
  };
}
