import type { OrganizerPackage, OrganizerVariant } from './organizerPackage';
import type { VariantLayer } from './quarryStudy';
import { validateModelScenario } from './modelScenarios';
import type { ModelOverride, ModelScenario } from './modelScenarios';

export function organizerLayerRole(category: string, material: string) {
  // CLT is structural timber; other source wood includes doors and finishes.
  if (category === 'wood' && material === 'Križno lepljen les (CLT)') return 'structure';
  if (category === 'concrete' || category === 'brick') return 'structure';
  return category;
}

/** Alternatives must occur in the corresponding source element and layer role.
 * A source observation is a screening criterion, never construction approval. */
export function organizerMaterialOptions(
  data: OrganizerPackage,
  variant: OrganizerVariant,
  row: VariantLayer,
) {
  const element = variant.model.elements.find((e) => e.globalId === row.globalId);
  const layer = element?.layers.find((l) => l.rowId === row.id);
  if (!element || !layer) return [row.material];
  const options = new Set([row.material]);
  if (
    ![
      'concrete',
      'brick',
      'wood',
      'steel',
      'gypsum',
      'insulation',
      'plaster',
      'glass',
      'plastic',
      'bitumen',
      'gravel',
      'screed',
    ].includes(layer.category)
  )
    return [...options];
  for (const other of data.variants) {
    const peers = other.model.elements.filter(
      (e) =>
        e.tag === element.tag &&
        e.storey === element.storey &&
        e.kind.toUpperCase() === element.kind.toUpperCase(),
    );
    const peer = peers[0];
    if (peers.length !== 1 || peer.loadBearing !== element.loadBearing) continue;
    for (const candidateLayer of peer.layers) {
      const candidate = other.rows.find((r) => r.id === candidateLayer.rowId);
      if (
        candidate &&
        candidate.layer === row.layer &&
        organizerLayerRole(candidateLayer.category, candidate.material) ===
          organizerLayerRole(layer.category, row.material)
      )
        options.add(candidate.material);
    }
  }
  return [...options];
}

export type MaterialLockReason =
  'bearing_nonstructural' | 'wrong_layer_role' | 'unverified_source_match' | 'unknown_layer';
export type OrganizerMaterialChoice = {
  material: string;
  locked: boolean;
  reason: MaterialLockReason | null;
};

/** Showing the full source catalogue never broadens the validated write set. */
export function organizerMaterialChoices(
  data: OrganizerPackage,
  variant: OrganizerVariant,
  row: VariantLayer,
): OrganizerMaterialChoice[] {
  const allowed = new Set(organizerMaterialOptions(data, variant, row));
  const element = variant.model.elements.find((e) => e.globalId === row.globalId);
  const layer = element?.layers.find((l) => l.rowId === row.id);
  const roles = new Map<string, Set<string>>();
  for (const v of data.variants) {
    const rows = new Map(v.rows.map((r) => [r.id, r]));
    for (const e of v.model.elements)
      for (const l of e.layers) {
        const source = rows.get(l.rowId);
        if (!source) continue;
        const set = roles.get(source.material) ?? new Set<string>();
        set.add(organizerLayerRole(l.category, source.material));
        roles.set(source.material, set);
      }
  }
  const names = [
    ...new Set([row.material, ...data.variants.flatMap((v) => v.rows.map((r) => r.material))]),
  ];
  return names
    .map((material): OrganizerMaterialChoice => {
      if (allowed.has(material)) return { material, locked: false, reason: null };
      if (!element || !layer) return { material, locked: true, reason: 'unknown_layer' };
      const from = organizerLayerRole(layer.category, row.material),
        target = roles.get(material);
      const structural = (family: string) => family === 'structure' || family === 'steel';
      const knownNonstructural = new Set([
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
      if (!structural(from) && !knownNonstructural.has(from))
        return { material, locked: true, reason: 'unknown_layer' };
      if (
        element.loadBearing === true &&
        structural(from) &&
        target?.size === 1 &&
        knownNonstructural.has([...target][0])
      )
        return { material, locked: true, reason: 'bearing_nonstructural' };
      return {
        material,
        locked: true,
        reason:
          target?.size === 1 && !target.has(from) ? 'wrong_layer_role' : 'unverified_source_match',
      };
    })
    .sort(
      (a, b) =>
        Number(a.locked) - Number(b.locked) ||
        Number(b.material === row.material) - Number(a.material === row.material) ||
        a.material.localeCompare(b.material, 'sl'),
    );
}

export function validateOrganizerScenario(
  data: OrganizerPackage,
  sourceHash: string,
  scenario: ModelScenario,
) {
  validateModelScenario(scenario);
  if (scenario.studyHash !== sourceHash)
    throw new Error('Scenarij pripada prejšnji različici izvornega paketa.');
  for (const override of scenario.overrides) {
    const variant = data.variants.find((v) => v.id === override.variantId);
    const row = variant?.rows.find((r) => r.id === override.rowId);
    if (
      !variant ||
      !row ||
      variant.ifc.content_hash !== override.sourceHash ||
      override.candidateId !== null ||
      !organizerMaterialOptions(data, variant, row).includes(override.material)
    )
      throw new Error('Zamenjava ne ustreza izvornemu elementu in vlogi sloja.');
  }
}

/** Edits include reversions to the original. Only explicitly selected rows are
 * replaced; saving one element preserves every other persisted element. */
export function mergeOrganizerEdits(
  data: OrganizerPackage,
  sourceHash: string,
  saved: ModelScenario | undefined,
  edits: ModelOverride[],
): ModelScenario {
  if (saved) validateOrganizerScenario(data, sourceHash, saved);
  validateOrganizerScenario(data, sourceHash, {
    version: 1,
    studyHash: sourceHash,
    overrides: edits,
  });
  const overrides = new Map((saved?.overrides ?? []).map((o) => [`${o.variantId}:${o.rowId}`, o]));
  for (const edit of edits) {
    const row = data.variants
      .find((v) => v.id === edit.variantId)!
      .rows.find((r) => r.id === edit.rowId)!;
    const key = `${edit.variantId}:${edit.rowId}`;
    if (edit.material === row.material) overrides.delete(key);
    else overrides.set(key, edit);
  }
  const scenario = {
    version: 1 as const,
    studyHash: sourceHash,
    overrides: [...overrides.values()],
  };
  validateOrganizerScenario(data, sourceHash, scenario);
  return scenario;
}

export function organizerChanges(
  data: OrganizerPackage,
  saved: ModelScenario | undefined,
  edits: ModelOverride[],
) {
  const changes = new Map(
    (saved?.overrides ?? []).map((o) => [
      `${o.variantId}:${o.rowId}`,
      { override: o, unsaved: false },
    ]),
  );
  for (const edit of edits)
    changes.set(`${edit.variantId}:${edit.rowId}`, { override: edit, unsaved: true });
  return [...changes.values()].map(({ override, unsaved }) => {
    const variant = data.variants.find((v) => v.id === override.variantId)!;
    const row = variant.rows.find((r) => r.id === override.rowId)!;
    const element = variant.model.elements.find((e) => e.globalId === row.globalId)!;
    const previous = saved?.overrides.find(
      (o) => o.variantId === override.variantId && o.rowId === override.rowId,
    );
    return {
      variant,
      row,
      element,
      override,
      unsaved,
      from:
        override.material === row.material ? (previous?.material ?? row.material) : row.material,
    };
  });
}
