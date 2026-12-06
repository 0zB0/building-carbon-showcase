import type { Base } from '@building-carbon/contracts';

export const absoluteAreaDefinition = 'Ocena v kg CO₂e; površina za preračun na m² ni določena.';

const propertyLabels: Record<string, string> = {
  application_kind: 'Namembnost materiala',
  declared_concrete_use: 'Deklarirana uporaba betona',
  concrete_strength_class: 'Trdnostni razred betona',
  declared_product_id: 'Točno določen izdelek',
  strength_class: 'Trdnostni razred',
  fire_class: 'Požarni razred',
};

export function requirementChoices(
  products: readonly Base.ProductRevision[],
  sets: readonly Base.ApplicationRequirementSet[],
) {
  const entries = [
    ...products.flatMap((p) => p.properties.filter((v) => typeof v.value === 'string')),
    ...sets.flatMap((s) => s.requirements.filter((v) => typeof v.expected === 'string')),
  ];
  const unique = new Map<
    string,
    { key: string; property: string; namespace: string; revision: string; label: string }
  >();
  for (const entry of entries) {
    const key = JSON.stringify([
      entry.property_namespace,
      entry.property_revision,
      entry.property_id,
    ]);
    unique.set(key, {
      key,
      property: entry.property_id,
      namespace: entry.property_namespace,
      revision: entry.property_revision,
      label: propertyLabels[entry.property_id] ?? entry.property_id.replaceAll('_', ' '),
    });
  }
  const choices = [...unique.values()];
  return choices.map((choice) => ({
    ...choice,
    label:
      choices.filter((c) => c.label === choice.label).length > 1
        ? `${choice.label} · ${choice.namespace} · ${choice.revision}`
        : choice.label,
  }));
}

export const lifecycleGroups = [
  { title: 'Proizvodnja materialov', ids: ['A1-A3', 'A1', 'A2', 'A3'] },
  { title: 'Prevoz in gradnja', ids: ['A4', 'A5'] },
  { title: 'Uporaba stavbe', ids: ['B1', 'B2', 'B3', 'B4', 'B5', 'B6', 'B7'] },
  { title: 'Konec življenjske dobe', ids: ['C1', 'C2', 'C3', 'C4'] },
  { title: 'Učinki zunaj življenjskega cikla', ids: ['D'] },
];

export const lifecycleLabels: Record<string, string> = {
  'A1-A3': 'Proizvodnja materiala skupaj',
  A1: 'Pridobivanje in priprava surovin',
  A2: 'Prevoz surovin do proizvajalca',
  A3: 'Izdelava materiala',
  A4: 'Prevoz na gradbišče',
  A5: 'Vgradnja in gradbena dela',
  B1: 'Uporaba materialov v stavbi',
  B2: 'Vzdrževanje',
  B3: 'Popravila',
  B4: 'Zamenjave materialov in izdelkov',
  B5: 'Prenova',
  B6: 'Energija med uporabo stavbe',
  B7: 'Voda med uporabo stavbe',
  C1: 'Razgradnja in rušenje',
  C2: 'Prevoz odpadnih materialov',
  C3: 'Obdelava odpadnih materialov',
  C4: 'Končno odstranjevanje odpadkov',
  D: 'Potencial ponovne uporabe, predelave in recikliranja',
};

export function selectLifecycleModule(selected: readonly string[], id: string, checked: boolean) {
  if (!checked) return selected.filter((value) => value !== id);
  const conflicting =
    id === 'A1-A3' ? ['A1', 'A2', 'A3'] : ['A1', 'A2', 'A3'].includes(id) ? ['A1-A3'] : [];
  return [...selected.filter((value) => value !== id && !conflicting.includes(value)), id];
}

export function hasProductionOverlap(selected: readonly string[]) {
  return selected.includes('A1-A3') && ['A1', 'A2', 'A3'].some((id) => selected.includes(id));
}
