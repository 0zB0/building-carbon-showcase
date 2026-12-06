import type { Base } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import type { ApiClient } from '../api/client';
import { canonicalBase, hashRecord } from './canonical';
import { samePin, verifyEpdPool } from './epdSourceSets';
import { ref } from './inventory';

export const quantityBasisNamespace = 'urn:building-carbon:quantity-basis';
export const quantityBasisPaths = {
  VOLUME_DENSITY: 'Neto volumen × gostota',
  AREA_MASS: 'Neto površina × površinska masa',
  THICKNESS_DENSITY: 'Neto površina × debelina × gostota',
  VOLUME_SOLID_FRACTION_DENSITY: 'Bruto volumen × delež trdnega materiala × gostota',
  MASS_MOISTURE: 'Suha masa → mokra masa z izrecnim imenovalcem vlage',
} as const;
export type QuantityBasisPath = keyof typeof quantityBasisPaths;
export type QuantityBasisFact =
  | 'conversion_path'
  | 'material_density'
  | 'areal_mass'
  | 'thickness'
  | 'solid_volume_fraction'
  | 'moisture_content'
  | 'moisture_basis';
export const quantityBasisFactLabels: Record<QuantityBasisFact, string> = {
  conversion_path: 'Izbrana pot in neto merski pomen',
  material_density: 'Gostota neto trdnega materiala',
  areal_mass: 'Masa na neto površino',
  thickness: 'Enakomerna debelina na neto površini',
  solid_volume_fraction: 'Delež polnega trdnega volumna v bruto ovojnici',
  moisture_content: 'Razmerje mase vode do izbrane mase',
  moisture_basis: 'Izrecni imenovalec vlage',
};
const requirements = {
  material_density: ['kg_per_m3', 'density'],
  areal_mass: ['kg_per_m2', 'other'],
  thickness: ['m', 'length'],
} as const;
export const quantityBasisFacts = (path: QuantityBasisPath): readonly QuantityBasisFact[] =>
  path === 'VOLUME_SOLID_FRACTION_DENSITY'
    ? ['conversion_path', 'solid_volume_fraction', 'material_density']
    : path === 'MASS_MOISTURE'
      ? ['conversion_path', 'moisture_basis', 'moisture_content']
      : path === 'VOLUME_DENSITY'
        ? ['conversion_path', 'material_density']
        : path === 'AREA_MASS'
          ? ['conversion_path', 'areal_mass']
          : ['conversion_path', 'thickness', 'material_density'];
export type QuantityBasisFactDraft = Readonly<{
  value: string;
  evidenceIds: readonly string[];
  methodKind: '' | Base.PropertyTestMethod['kind'];
  methodReason: string;
  methodNamespace: string;
  methodId: string;
  methodRevision: string;
  methodEvidenceIds: readonly string[];
  limitations: string;
}>;
export const emptyQuantityBasisFact = (): QuantityBasisFactDraft => ({
  value: '',
  evidenceIds: [],
  methodKind: '',
  methodReason: '',
  methodNamespace: '',
  methodId: '',
  methodRevision: '',
  methodEvidenceIds: [],
  limitations: '',
});
export type QuantityBasisDraft = Readonly<{
  quantityId: string;
  path: '' | QuantityBasisPath;
  facts: Readonly<Record<QuantityBasisFact, QuantityBasisFactDraft>>;
  version: string;
  reason: string;
  acknowledged: boolean;
}>;
export type QuantityBasisContext = Readonly<{
  project: Base.Project;
  etag: string;
  profile: Base.MethodologyProfileRevision;
  catalog: Extract<Base.RevisionedResource, { resource_type: 'manual_catalog' }>;
  product: Base.ProductRevision;
  quantities: readonly Base.QuantityObservation[];
  evidence: readonly Base.Evidence[];
}>;

/** Presentation derivation only. No floating point, rounding or numeric approval. */
export function quantityBasisMultiply(...values: readonly string[]): string {
  let integer = 1n,
    scale = 0;
  for (const value of values) {
    if (value.length > 80 || !/^(?:0|[1-9]\d*)(?:\.\d+)?$/u.test(value))
      throw new Error('Vnesi pozitivno decimalno število brez eksponenta ali ločil tisočic.');
    const [whole, fraction = ''] = value.split('.');
    const next = BigInt(whole + fraction);
    if (next <= 0n) throw new Error('Vrednost mora biti večja od nič.');
    integer *= next;
    scale += fraction.length;
    if (integer.toString().length > 320) throw new Error('Izpeljava presega omejitev prikaza.');
  }
  let text = integer.toString().padStart(scale + 1, '0');
  if (scale) text = `${text.slice(0, -scale)}.${text.slice(-scale)}`.replace(/\.?0+$/u, '');
  return text;
}
const advanced = (path: QuantityBasisPath) =>
  path === 'MASS_MOISTURE' || path === 'VOLUME_SOLID_FRACTION_DENSITY';
export function quantityBasisV3(profile: Base.MethodologyProfileRevision): boolean {
  const rules = profile.rules.filter((r) => r.strategy_id === 'source_quantity_basis_v2');
  if (rules.length !== 1) return false;
  const r = rules[0],
    p = r.parameters;
  return (
    r.rule_kind === 'other' &&
    r.strategy_revision === '1' &&
    r.verification_status === 'explicit_project_convention' &&
    Object.keys(p).length === 4 &&
    p.quantity_semantics_required === true &&
    p.normative === false &&
    typeof p.arithmetic_recipe === 'object' &&
    !Array.isArray(p.arithmetic_recipe) &&
    p.arithmetic_recipe !== null &&
    'literal' in p.arithmetic_recipe &&
    p.arithmetic_recipe.literal === 'base28_half_even_reciprocal_then_multiply_v1' &&
    Object.keys(p.arithmetic_recipe).length === 1 &&
    Array.isArray(p.paths) &&
    p.paths.length === 5 &&
    new Set(p.paths).size === 5 &&
    p.paths.every((x) => Object.hasOwn(quantityBasisPaths, x))
  );
}
function ratio(value: string, allowZero = true) {
  if (value.length > 80 || !/^(?:0|[1-9]\d*)(?:\.\d*[1-9])?$/u.test(value))
    throw new Error('Vnesi natančen nenegativen decimalni delež, npr. 0.2 za 20 %.');
  const [whole, decimal = ''] = value.split('.'),
    n = BigInt(whole + decimal),
    d = 10n ** BigInt(decimal.length);
  if (!allowZero && n === 0n) throw new Error('Delež mora biti večji od nič.');
  return { n, d };
}
/** Presentation of the explicitly pinned BASE28/HALF_EVEN staged recipe. */
function round28(n: bigint, d: bigint): string {
  if (n === 0n) return '0';
  let exponent = n.toString().length - d.toString().length;
  if (exponent >= 0 ? n < d * 10n ** BigInt(exponent) : n * 10n ** BigInt(-exponent) < d)
    exponent--;
  const places = 27 - exponent,
    numerator = places >= 0 ? n * 10n ** BigInt(places) : n,
    denominator = places >= 0 ? d : d * 10n ** BigInt(-places);
  let q = numerator / denominator;
  const r = numerator % denominator;
  if (r * 2n > denominator || (r * 2n === denominator && q % 2n === 1n)) q++;
  let value = q.toString();
  if (places <= 0) return value + '0'.repeat(-places);
  value = value.padStart(places + 1, '0');
  return (value.slice(0, -places) + '.' + value.slice(-places)).replace(/\.?0+$/u, '');
}
function stagedMultiply(a: string, b: string) {
  const x = ratio(a),
    y = ratio(b);
  return round28(x.n * y.n, x.d * y.d);
}
function moistureMultiplier(value: string, basis: string): string {
  const r = ratio(value);
  if (basis === 'dry_mass') return round28(r.d + r.n, r.d);
  if (basis !== 'wet_mass') throw new Error('Izberi suho ali mokro maso kot imenovalec vlage.');
  if (r.n >= r.d) throw new Error('Razmerje vode do mokre mase mora biti manjše od 1.');
  const difference = ratio(round28(r.d - r.n, r.d));
  return round28(difference.d, difference.n);
}
function exactUnit(
  registry: Base.ModuleRegistryRevision,
  id: string,
  dimension: Base.UnitRef['dimension'],
) {
  const rows = registry.units.filter((u) => u.unit_id === id);
  return rows.length === 1 &&
    rows[0].dimension === dimension &&
    rows[0].scale_to_si === '1' &&
    rows[0].si_unit_id === id
    ? rows[0]
    : undefined;
}
export function quantityBasisMissingUnits(
  profile: Base.MethodologyProfileRevision,
  path: QuantityBasisPath,
): string[] {
  return quantityBasisFacts(path).flatMap((fact) => {
    if (
      fact === 'conversion_path' ||
      fact === 'solid_volume_fraction' ||
      fact === 'moisture_content' ||
      fact === 'moisture_basis'
    )
      return [];
    const [id, dimension] = requirements[fact];
    return exactUnit(profile.module_registry, id, dimension) ? [] : [id];
  });
}
export function quantityBasisProductProblem(
  product: Base.ProductRevision,
  profile: Base.MethodologyProfileRevision,
  path?: QuantityBasisPath,
): string | null {
  const basis = product.reference_basis,
    unit = basis.unit,
    registered = profile.module_registry.units.filter((u) => u.unit_id === unit.unit_id),
    meaning = basis.conditions.filter(
      (c) =>
        c.property_namespace === 'urn:building-carbon:quantity-semantics' &&
        c.property_id === 'quantity_semantics',
    );
  if (
    unit.registry_revision_id !== profile.module_registry.id ||
    unit.dimension !== 'mass' ||
    registered.length !== 1 ||
    registered[0].dimension !== 'mass' ||
    registered[0].si_unit_id !== 'kg'
  )
    return 'Proizvod nima izrecne masne osnove v pripetem registru. Osnovo in faktor najprej ločeno uredi v katalogu.';
  if (
    meaning.length !== 1 ||
    meaning[0].property_revision !== '1' ||
    meaning[0].operator !== 'eq' ||
    (meaning[0].value !==
      (path === 'MASS_MOISTURE' ? 'installed_wet_mass' : 'installed_net_mass') &&
      !(!path && meaning[0].value === 'installed_wet_mass' && quantityBasisV3(profile))) ||
    !meaning[0].evidence_ids.length
  )
    return 'Masna osnova proizvoda mora izrecno pomeniti zahtevano neto oziroma mokro vgrajeno maso in imeti dokazilo. Obrazec je ne prepiše.';
  try {
    quantityBasisMultiply(basis.quantity);
  } catch {
    return 'Referenčna količina proizvoda ni pozitivna znana vrednost.';
  }
  if (
    product.properties.some(
      (p) =>
        p.property_namespace === quantityBasisNamespace &&
        Object.hasOwn(quantityBasisFactLabels, p.property_id) &&
        p.property_revision !== '1',
    )
  )
    return 'Proizvod vsebuje drugo različico pretvorbenega dogovora. Potreben je ločen izrecen pregled.';
  return null;
}
const volumes = new Set([
  'installed_net_volume',
  'layer_net_volume',
  'constituent_net_volume',
  'assembly_net_volume',
]);
const areas = new Set(['installed_net_side_area', 'installed_net_footprint_area']);
export function quantityBasisQuantityProblem(
  q: Base.QuantityObservation,
  profile: Base.MethodologyProfileRevision,
  path?: QuantityBasisPath,
): string | null {
  if (q.value_state !== 'known' || !q.value || !q.unit || !q.evidence_ids.length)
    return 'Pot zahteva znano količino z izrecnim dokazilom.';
  try {
    quantityBasisMultiply(q.value);
  } catch {
    return 'Izvorna količina mora biti pozitivna znana vrednost.';
  }
  const volume = volumes.has(q.quantity_semantics),
    area = areas.has(q.quantity_semantics),
    gross = q.quantity_semantics === 'installed_gross_volume' && q.net_gross === 'gross',
    dry = q.quantity_semantics === 'installed_dry_mass' && q.net_gross === 'net';
  if ((gross || dry || (path && advanced(path))) && !quantityBasisV3(profile))
    return 'Profil nima izrecno izbranega dogovora za bruto delež ali imenovalec vlage. Potreben je združljiv ločen profil.';
  if (!gross && !dry && ((!volume && !area) || q.net_gross !== 'net'))
    return 'Ta merski pomen ni podprt za pretvorbo v maso.';
  if (
    path &&
    (path === 'VOLUME_SOLID_FRACTION_DENSITY'
      ? !gross
      : path === 'MASS_MOISTURE'
        ? !dry
        : gross || dry || (path === 'VOLUME_DENSITY') !== volume)
  )
    return 'Izbrana pot ne ustreza izvirnemu merskemu pomenu količine.';
  const units = profile.module_registry.units.filter((u) => u.unit_id === q.unit!.unit_id);
  if (
    q.unit.registry_revision_id !== profile.module_registry.id ||
    units.length !== 1 ||
    q.unit.dimension !== (volume || gross ? 'volume' : dry ? 'mass' : 'area') ||
    units[0].dimension !== q.unit.dimension ||
    units[0].si_unit_id !== (volume || gross ? 'm3' : dry ? 'kg' : 'm2')
  )
    return 'Izvorna enota ni izrecno združljiva z neto pomenom v pripetem registru.';
  return null;
}
export function quantityBasisPreview(context: QuantityBasisContext, draft: QuantityBasisDraft) {
  const q = context.quantities.find((r) => r.id === draft.quantityId);
  if (!q || !draft.path) throw new Error('Izberi točno izvorno količino in eno pot.');
  const problem = quantityBasisQuantityProblem(q, context.profile, draft.path);
  if (problem) throw new Error(problem);
  const missing = quantityBasisMissingUnits(context.profile, draft.path);
  if (missing.length) throw new Error(`Profil nima zahtevanih enot: ${missing.join(', ')}.`);
  const unit = context.profile.module_registry.units.find((u) => u.unit_id === q.unit!.unit_id)!;
  if (advanced(draft.path)) {
    let mass = stagedMultiply(q.value!, unit.scale_to_si);
    if (draft.path === 'MASS_MOISTURE')
      mass = stagedMultiply(
        mass,
        moistureMultiplier(draft.facts.moisture_content.value, draft.facts.moisture_basis.value),
      );
    else {
      const fraction = ratio(draft.facts.solid_volume_fraction.value, false);
      if (fraction.n > fraction.d) throw new Error('Delež trdnega volumna mora biti največ 1.');
      quantityBasisMultiply(draft.facts.material_density.value);
      mass = stagedMultiply(
        stagedMultiply(mass, draft.facts.solid_volume_fraction.value),
        draft.facts.material_density.value,
      );
    }
    return {
      mass,
      quantity: q,
      path: draft.path,
      meaning: draft.path === 'MASS_MOISTURE' ? 'mokre vgrajene mase' : 'neto vgrajene mase',
    };
  }
  const values = [q.value!, unit.scale_to_si];
  if (draft.path === 'AREA_MASS') values.push(draft.facts.areal_mass.value);
  else {
    if (draft.path === 'THICKNESS_DENSITY') values.push(draft.facts.thickness.value);
    values.push(draft.facts.material_density.value);
  }
  return {
    mass: quantityBasisMultiply(...values),
    quantity: q,
    path: draft.path,
    meaning: 'neto vgrajene mase',
  };
}
function pickedEvidence(ids: readonly string[], context: QuantityBasisContext): string[] {
  if (
    !ids.length ||
    new Set(ids).size !== ids.length ||
    ids.some((id) => !context.evidence.some((e) => e.id === id))
  )
    throw new Error('Izberi dejanska enolična dokazila iz pripetega trenutnega nabora.');
  return [...ids];
}
function conditions(
  ids: readonly string[],
  input: string,
  output: string,
  units?: readonly [string, string, string],
  netGross = 'net',
): Base.ReferenceCondition[] {
  const pairs = [
    ['input_quantity_semantics', input],
    ['output_quantity_semantics', output],
    ['net_gross', netGross],
  ];
  if (units)
    pairs.push(['input_unit_id', units[0]], ['output_unit_id', units[1]], ['basis', units[2]]);
  return pairs.map(([property_id, value]) => ({
    property_namespace: quantityBasisNamespace,
    property_id,
    property_revision: '1',
    operator: 'eq',
    value,
    evidence_ids: [...ids],
  }));
}
export async function buildQuantityBasisWrite(
  context: QuantityBasisContext,
  draft: QuantityBasisDraft,
  actor: string,
  now: string,
): Promise<Extract<Base.ResourceWriteRequest, { resource_type: 'manual_catalog' }>> {
  const preview = quantityBasisPreview(context, draft),
    path = preview.path,
    productProblem = quantityBasisProductProblem(context.product, context.profile, path);
  if (productProblem) throw new Error(productProblem);
  if (
    !draft.acknowledged ||
    !draft.reason.trim() ||
    !draft.version.trim() ||
    draft.version === context.product.version
  )
    throw new Error(
      'Navedi novo različico, razlog in izrecno potrdi novo revizijo izbranega proizvoda.',
    );
  const props: Base.ProductProperty[] = [];
  for (const name of quantityBasisFacts(path)) {
    const f = draft.facts[name],
      ids = pickedEvidence(f.evidenceIds, context),
      limitations = f.limitations
        .split('\n')
        .map((s) => s.trim())
        .filter(Boolean);
    if (!limitations.length)
      throw new Error('Za vsako lastnost navedi dejanske omejitve uporabe iz vira.');
    let test_method: Base.PropertyTestMethod;
    if (f.methodKind === 'not_applicable' && f.methodReason.trim())
      test_method = { kind: 'not_applicable', reason: f.methodReason.trim() };
    else if (
      f.methodKind === 'declared_test_method' &&
      f.methodNamespace.trim() &&
      f.methodId.trim() &&
      f.methodRevision.trim()
    )
      test_method = {
        kind: 'declared_test_method',
        namespace: f.methodNamespace.trim(),
        method_id: f.methodId.trim(),
        revision: f.methodRevision.trim(),
        evidence_ids: pickedEvidence(f.methodEvidenceIds, context),
      };
    else
      throw new Error(
        'Za vsako lastnost izrecno navedi preskusno metodo ali dejanski razlog neuporabe.',
      );
    let value: Base.ProductProperty['value'] = path,
      refs: Base.ReferenceCondition[];
    const input = preview.quantity.quantity_semantics;
    const output = path === 'MASS_MOISTURE' ? 'installed_wet_mass' : 'installed_net_mass';
    if (name === 'conversion_path')
      refs = conditions(
        ids,
        input,
        output,
        undefined,
        path === 'VOLUME_SOLID_FRACTION_DENSITY' ? 'gross' : 'net',
      );
    else if (name === 'solid_volume_fraction') {
      value = f.value;
      refs = conditions(
        ids,
        input,
        'installed_net_volume',
        ['m3', 'm3', 'solid_volume_per_gross_envelope_volume'],
        'gross',
      );
    } else if (name === 'moisture_basis') {
      value = f.value;
      refs = conditions(ids, input, output);
    } else if (name === 'moisture_content') {
      value = f.value;
      refs = conditions(ids, input, output, [
        'kg',
        'kg',
        draft.facts.moisture_basis.value === 'dry_mass'
          ? 'water_mass_per_dry_material_mass'
          : 'water_mass_per_wet_material_mass',
      ]);
    } else {
      const [unit_id, dimension] = requirements[name];
      quantityBasisMultiply(f.value);
      value = {
        value: f.value,
        unit: { registry_revision_id: context.profile.module_registry.id, unit_id, dimension },
      };
      refs =
        name === 'thickness'
          ? conditions(ids, input, 'installed_net_volume', [
              'm2',
              'm3',
              'uniform_thickness_over_net_area',
            ])
          : name === 'areal_mass'
            ? conditions(ids, input, 'installed_net_mass', ['m2', 'kg', 'mass_per_net_area'])
            : conditions(
                ids,
                path === 'THICKNESS_DENSITY' || path === 'VOLUME_SOLID_FRACTION_DENSITY'
                  ? 'installed_net_volume'
                  : input,
                'installed_net_mass',
                ['m3', 'kg', 'mass_per_solid_volume'],
              );
    }
    props.push({
      property_namespace: quantityBasisNamespace,
      property_id: name,
      property_revision: '1',
      value,
      reference_conditions: refs,
      evidence_ids: ids,
      scaling: { mode: 'forbidden', validity_conditions: [] },
      test_method,
      applicability: { conditions: [], limitations },
    });
  }
  const product = await hashRecord({
    ...structuredClone(context.product),
    id: crypto.randomUUID(),
    created_at: now,
    created_by: actor,
    version: draft.version.trim(),
    properties: [
      ...context.product.properties.filter(
        (p) =>
          !(
            p.property_namespace === quantityBasisNamespace &&
            Object.hasOwn(quantityBasisFactLabels, p.property_id)
          ),
      ),
      ...props,
    ],
  });
  validateContract('base', 'ProductRevision', product);
  const body: Extract<Base.ResourceWriteRequest, { resource_type: 'manual_catalog' }> = {
    resource_type: 'manual_catalog',
    previous_revision: ref(context.catalog),
    reason: draft.reason,
    payload: {
      ...structuredClone(context.catalog.payload),
      products: context.catalog.payload.products.map((p) =>
        p.id === context.product.id ? product : structuredClone(p),
      ),
    },
  };
  validateContract('base', 'ResourceWriteRequest', body);
  return body;
}

export async function readQuantityBasisContext(
  api: ApiClient,
  projectId: string,
  profile: Base.MethodologyProfileRevision,
  productId: string,
  signal?: AbortSignal,
): Promise<QuantityBasisContext> {
  const opened = await api.call('getProject', { path: { id: projectId }, signal }),
    project = opened.data;
  if (
    !opened.etag ||
    project.status !== 'active' ||
    project.methodology_profile_revision_id !== profile.id ||
    profile.workspace_id !== project.workspace_id ||
    (await hashRecord(project)).content_hash !== project.content_hash ||
    (await hashRecord(profile)).content_hash !== profile.content_hash ||
    (await hashRecord(profile.module_registry)).content_hash !==
      profile.module_registry.content_hash
  )
    throw new Error('Projekt, profil ali register nima točne trenutne pripete vsebine.');
  const catalog = (
    await api.call('getProjectResource', {
      path: { id: projectId, resource_type: 'manual_catalog' },
      signal,
    })
  ).data;
  if (
    catalog.resource_type !== 'manual_catalog' ||
    catalog.project_id !== projectId ||
    catalog.workspace_id !== project.workspace_id ||
    (await hashRecord(catalog)).content_hash !== catalog.content_hash
  )
    throw new Error('Ročni katalog nima točne pripete vsebine projekta.');
  await verifyEpdPool(project, catalog.payload);
  const products = catalog.payload.products.filter((p) => p.id === productId);
  if (products.length !== 1)
    throw new Error('Izberi en dejanski proizvod iz trenutnega ročnega kataloga.');
  const quantities: Base.QuantityObservation[] = [],
    evidence = [...catalog.payload.evidence];
  let bytes = new TextEncoder().encode(JSON.stringify(catalog)).length;
  for (const pin of project.active_dataset_revision_refs) {
    const manifest = (await api.call('getDatasetManifest', { path: { id: pin.id }, signal })).data;
    if (
      !samePin(ref(manifest), pin) ||
      manifest.workspace_id !== project.workspace_id ||
      (await hashRecord(manifest)).content_hash !== pin.content_hash
    )
      throw new Error('Izvorni manifest se ne ujema s pripeto trenutno zbirko.');
    for (const kind of ['quantity', 'evidence'] as const) {
      const section = manifest.sections.find((s) => s.kind === kind);
      if (!section) continue;
      const pins = new Map(section.record_refs.map((p) => [p.id, p.content_hash]));
      if (pins.size !== section.record_count) throw new Error('Izvorni odsek ni enoličen.');
      let cursor: string | undefined;
      const seen = new Set<string>(),
        cursors = new Set<string>();
      do {
        const page = (
          await api.call('listDatasetRecords', {
            path: { id: pin.id },
            query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
            signal,
          })
        ).data;
        if (
          page.kind !== kind ||
          !samePin(page.dataset_revision_ref, pin) ||
          page.section_hash !== section.section_hash ||
          page.items.length > 200
        )
          throw new Error('Izvorna stran ne pripada točnemu odseku pripete zbirke.');
        for (const row of page.items) {
          if (
            pins.get(row.id) !== row.content_hash ||
            seen.has(row.id) ||
            row.workspace_id !== project.workspace_id ||
            (await hashRecord(row)).content_hash !== row.content_hash
          )
            throw new Error('Izvorni zapis ni točen ali je podvojen.');
          seen.add(row.id);
        }
        if (page.kind === 'quantity') quantities.push(...page.items);
        if (page.kind === 'evidence') evidence.push(...page.items);
        bytes += new TextEncoder().encode(JSON.stringify(page.items)).length;
        if (quantities.length > 10000 || evidence.length > 10000 || bytes > 16 * 1024 * 1024)
          throw new Error('Nabor presega omejitev obrazca. Izberi ožji projektni nabor.');
        cursor = page.next_cursor ?? undefined;
        if (cursor && cursors.has(cursor)) throw new Error('Izvorna stran se ponavlja.');
        if (cursor) cursors.add(cursor);
      } while (cursor);
      if (seen.size !== pins.size) throw new Error('Manjka del pripetih izvornih zapisov.');
    }
  }
  const unique = <T extends { id: string; content_hash: string }>(rows: readonly T[]) => {
    const kept = new Map<string, T>();
    for (const row of rows) {
      if (kept.has(row.id) && !samePin(ref(kept.get(row.id)!), ref(row)))
        throw new Error('Ista izvorna identiteta ima različni vsebini.');
      kept.set(row.id, row);
    }
    return [...kept.values()];
  };
  const after = await api.call('getProject', { path: { id: projectId }, signal });
  if (!samePin(ref(project), ref(after.data)) || opened.etag !== after.etag)
    throw new Error('Projekt se je med odpiranjem spremenil. Izrecno znova odpri trenutno stanje.');
  return structuredClone({
    project,
    etag: opened.etag,
    profile,
    catalog,
    product: products[0],
    quantities: unique(quantities),
    evidence: unique(evidence),
  });
}

export async function verifyQuantityBasisReceipt(
  context: QuantityBasisContext,
  body: Extract<Base.ResourceWriteRequest, { resource_type: 'manual_catalog' }>,
  receipt: Base.RevisionedResource,
) {
  if (
    receipt.resource_type !== 'manual_catalog' ||
    receipt.workspace_id !== context.project.workspace_id ||
    receipt.project_id !== context.project.project_id ||
    !samePin(receipt.previous_revision, ref(context.catalog)) ||
    receipt.version !== context.catalog.version + 1 ||
    canonicalBase(receipt.payload) !== canonicalBase(body.payload) ||
    (await hashRecord(receipt)).content_hash !== receipt.content_hash
  )
    throw new Error('Potrdilo ne vsebuje točno oddane nove revizije ročnega kataloga.');
  return receipt;
}
