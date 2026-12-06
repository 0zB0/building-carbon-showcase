export type StudyModelElement = {
  globalId: string;
  expressId: number;
  name: string;
  tag: string;
  kind: string;
  storey: string;
  loadBearing: boolean | null;
  bearingSource: string | null;
  layers: { rowId: string; category: string; thickness: string | null }[];
};
export type StudyModelMetadata = {
  sourceHash: string;
  schema: 'IFC2X3' | 'IFC4';
  spaceCount: number;
  elements: StudyModelElement[];
};

export function validateStudyModel(
  model: StudyModelMetadata,
  sourceHash: string,
  rows: { id: string; globalId: string; storey: string; tag: string }[],
) {
  const text = (v: unknown): v is string => typeof v === 'string' && v.length < 1000;
  if (
    !model ||
    model.sourceHash !== sourceHash ||
    !['IFC2X3', 'IFC4'].includes(model.schema) ||
    !Number.isSafeInteger(model.spaceCount) ||
    model.spaceCount < 0 ||
    !Array.isArray(model.elements) ||
    model.elements.length > 10000 ||
    new Set(model.elements.map((e) => e.globalId)).size !== model.elements.length
  )
    throw new Error('Metapodatki 3D-modela se ne ujemajo z izvirnikom.');
  const seen = new Set<string>();
  const rowIndex = new Map(rows.map((r) => [r.id, r]));
  for (const e of model.elements) {
    if (
      ![e.globalId, e.name, e.tag, e.kind, e.storey].every(text) ||
      !Number.isSafeInteger(e.expressId) ||
      e.expressId < 1 ||
      (e.loadBearing !== null && typeof e.loadBearing !== 'boolean') ||
      (e.bearingSource !== null && !text(e.bearingSource)) ||
      (e.loadBearing !== null && !e.bearingSource) ||
      !Array.isArray(e.layers)
    )
      throw new Error('Neveljavna identiteta ali nosilnost elementa IFC.');
    for (const layer of e.layers) {
      const row = rowIndex.get(layer.rowId);
      if (
        !row ||
        row.globalId !== e.globalId ||
        row.storey !== e.storey ||
        row.tag !== e.tag ||
        seen.has(layer.rowId) ||
        !text(layer.category) ||
        (layer.thickness !== null &&
          (typeof layer.thickness !== 'string' || !/^\d+(?:\.\d+)?$/u.test(layer.thickness)))
      )
        throw new Error('Sloj modela ni enolično povezan s popisom.');
      seen.add(layer.rowId);
    }
  }
  if (seen.size !== rows.length) throw new Error('Metapodatki ne pokrivajo vseh slojev popisa.');
}
