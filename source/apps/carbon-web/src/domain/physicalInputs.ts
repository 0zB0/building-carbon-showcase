import type { Base, Ui } from '@building-carbon/contracts';
import { ApiError, validateContract } from '../api/client';
import type { ApiClient } from '../api/client';
import { canonicalJson, hashRecord, sha256 } from './canonical';
import { verifyEpdPool } from './epdSourceSets';
import type { EpdSourcePool } from './epdSourceSets';
import type { PhysicalAuthoringBase } from './physicalChanges';
import { samePhysicalPin, verifyPhysicalSnapshot } from './physicalChanges';
import { ref } from './inventory';
import { verifySubjectPage } from './scenarioSubjects';
import type { SubjectItem, SubjectKind } from './scenarioSubjects';

const resourceTypes: readonly Base.ResourceType[] = [
  'assessment_scope',
  'application_requirements',
  'quantity_selections',
  'manual_catalog',
  'transport_plan',
  'lifecycle_plan',
  'energy_inputs',
  'water_inputs',
  'biogenic_stocks',
  'recommendation_revisions',
];
export type PhysicalInputContext = PhysicalAuthoringBase & { readonly pool: EpdSourcePool };
const selectionLimit = 10000;
export async function physicalLinePage(
  api: ApiClient,
  snapshot: Ui.CalculationSummary,
  project: Base.Project,
  cursor?: string,
): Promise<Base.CalculationLinePage> {
  const page = (
    await api.call('listCalculationLines', {
      path: { id: snapshot.id },
      query: { limit: 200, ...(cursor ? { cursor } : {}) },
    })
  ).data;
  if (
    page.snapshot_id !== snapshot.id ||
    page.result_hash !== snapshot.result_hash ||
    snapshot.project_id !== project.project_id ||
    snapshot.workspace_id !== project.workspace_id ||
    page.items.length > 200 ||
    (cursor && page.next_cursor === cursor)
  )
    throw new Error('Vrstice ne pripadajo izbranemu izračunu ali ponavljajo stran.');
  for (const line of page.items) {
    const hash = await sha256(
      canonicalJson([
        line.physical_flow_id,
        line.event_id,
        line.scope_id,
        line.material_use_id ?? null,
        line.coverage_key,
        line.report_set_id,
        line.reporting_module_id,
        line.method_revision_id,
        line.indicator_id,
        line.factor_observation_id,
      ]),
    );
    const id = `${hash.slice(0, 8)}-${hash.slice(8, 12)}-8${hash.slice(13, 16)}-a${hash.slice(17, 20)}-${hash.slice(20, 32)}`;
    if (
      line.workspace_id !== project.workspace_id ||
      line.id !== id ||
      line.stable_line_key !== hash
    )
      throw new Error('Izvorna računska vrstica nima pravilne identitete in fizične vezave.');
  }
  return page;
}
async function subjects<K extends SubjectKind>(
  api: ApiClient,
  scenario: Base.RevisionRef,
  project: Base.Project,
  kind: K,
): Promise<SubjectItem<K>[]> {
  const items: SubjectItem<K>[] = [];
  let cursor: string | undefined, token: string | undefined, total: number | undefined;
  const cursors = new Set<string>();
  do {
    const page = await verifySubjectPage(
      (
        await api.call('getScenarioSubjectPage', {
          path: { id: scenario.id, kind },
          query: { limit: 200, ...(cursor ? { cursor } : {}) },
        })
      ).data,
      kind,
      scenario,
      project.project_id,
      project.workspace_id,
      {},
      cursor,
    );
    if (
      (token && page.list_snapshot_token !== token) ||
      (total !== undefined && total !== page.total_items)
    )
      throw new Error('Pripeti scenarijski zapisi se med branjem ne ujemajo.');
    token = page.list_snapshot_token;
    total = page.total_items;
    items.push(...(page.items as readonly SubjectItem<K>[]));
    if (items.length > selectionLimit)
      throw new Error('Izvorni nabor presega omejitev obrazca. Izberi ožji scenarij.');
    cursor = page.next_cursor ?? undefined;
    if (cursor && cursors.has(cursor))
      throw new Error('Strežnik je ponovil stran izvornih zapisov.');
    if (cursor) cursors.add(cursor);
  } while (cursor);
  if (items.length !== total || new Set(items.map((i) => i.revision.id)).size !== items.length)
    throw new Error('Pripeti scenarijski zapisi niso popoln enoličen nabor.');
  return items;
}
async function currentPool(
  api: ApiClient,
  project: Base.Project,
  resources: readonly Base.RevisionedResource[],
) {
  const catalog = resources.find((r) => r.resource_type === 'manual_catalog');
  const pool = {
    products: [...(catalog?.payload.products ?? [])],
    declarations: [...(catalog?.payload.declarations ?? [])],
    impacts: [...(catalog?.payload.impacts ?? [])],
    evidence: [...(catalog?.payload.evidence ?? [])],
  };
  let bytes = new TextEncoder().encode(JSON.stringify(pool)).length;
  for (const revision of project.active_dataset_revision_refs) {
    const manifest = (await api.call('getDatasetManifest', { path: { id: revision.id } })).data;
    if (
      !samePhysicalPin(ref(manifest), revision) ||
      (await hashRecord(manifest)).content_hash !== revision.content_hash
    )
      throw new Error('Trenutni izvorni manifest nima pripete vsebine.');
    for (const kind of ['evidence', 'impact', 'product', 'declaration'] as const) {
      const section = manifest.sections.find((s) => s.kind === kind);
      if (!section) continue;
      const pins = new Map(section.record_refs.map((p) => [p.id, p.content_hash]));
      let cursor: string | undefined;
      const ids = new Set<string>(),
        cursors = new Set<string>();
      do {
        const page = (
          await api.call('listDatasetRecords', {
            path: { id: revision.id },
            query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
          })
        ).data;
        if (page.kind !== kind || !samePhysicalPin(page.dataset_revision_ref, revision))
          throw new Error('Stran izvornih zapisov ne pripada pripetemu manifestu.');
        for (const row of page.items) {
          if (!('content_hash' in row) || pins.get(row.id) !== row.content_hash || ids.has(row.id))
            throw new Error('Izvorni zapis je zamenjan, podvojen ali ni pripet v manifestu.');
          ids.add(row.id);
        }
        if (page.kind === 'evidence') pool.evidence.push(...page.items);
        if (page.kind === 'impact') pool.impacts.push(...page.items);
        if (page.kind === 'product') pool.products.push(...page.items);
        if (page.kind === 'declaration') pool.declarations.push(...page.items);
        bytes += new TextEncoder().encode(JSON.stringify(page.items)).length;
        if (ids.size > selectionLimit || bytes > 16 * 1024 * 1024)
          throw new Error('Izvorni podatki presegajo omejitev obrazca. Izberi ožji nabor.');
        cursor = page.next_cursor ?? undefined;
        if (cursor && cursors.has(cursor))
          throw new Error('Strežnik je ponovil stran izvornih dokazil.');
        if (cursor) cursors.add(cursor);
      } while (cursor);
      if (ids.size !== pins.size) throw new Error('Manjka del pripetih izvornih zapisov.');
    }
  }
  return verifyEpdPool(project, pool);
}
/** Legacy snapshots have no subject sidecar. Only that exact capability refusal
 * permits the existing 16 MiB reader of the same frozen snapshot. */
export async function readPhysicalSourceFacts(
  api: ApiClient,
  summary: Ui.CalculationSummary,
  project: Base.Project,
  expectedProfile?: Base.RevisionRef,
): Promise<
  Pick<PhysicalAuthoringBase['source'], 'materials' | 'mappings' | 'products' | 'quantities'>
> {
  try {
    const [materials, mappings, products, quantities] = await Promise.all([
      subjects(api, summary.scenario_revision, project, 'material_use'),
      subjects(api, summary.scenario_revision, project, 'mapping_decision'),
      subjects(api, summary.scenario_revision, project, 'product'),
      subjects(api, summary.scenario_revision, project, 'quantity'),
    ]);
    return {
      materials: materials.map((x) => x.record),
      mappings: mappings.map((x) => x.record),
      products: products.map((x) => x.record),
      quantities: quantities.map((x) => x.record),
    };
  } catch (error) {
    if (
      !(error instanceof ApiError) ||
      error.status !== 503 ||
      error.code !== 'SCENARIO_SUBJECT_INDEX_UNAVAILABLE'
    )
      throw error;
    const snapshot = await verifyPhysicalSnapshot(
        (await api.call('getCalculationSnapshot', { path: { id: summary.id } })).data,
        summary,
        project,
      ),
      bundle = snapshot.input_bundle;
    if (
      !samePhysicalPin(ref(bundle.scenario_revision), summary.scenario_revision) ||
      bundle.input_hash !== summary.input_hash ||
      snapshot.lines.length !== summary.line_count ||
      (expectedProfile && !samePhysicalPin(ref(bundle.methodology_profile), expectedProfile)) ||
      (await hashRecord(bundle.methodology_profile)).content_hash !==
        bundle.methodology_profile.content_hash
    )
      throw new Error('Zgodovinski izračun nima točnih scenarijskih in vhodnih priponk.');
    if (
      [
        bundle.material_uses,
        bundle.mapping_decisions,
        bundle.product_revisions,
        bundle.quantity_observations,
      ].some((items) => items.length > selectionLimit)
    )
      throw new Error('Zgodovinski nabor presega omejitev obrazca. Izberi ožji scenarij.');
    return {
      materials: bundle.material_uses,
      mappings: bundle.mapping_decisions,
      products: bundle.product_revisions,
      quantities: bundle.quantity_observations,
    };
  }
}
export async function readPhysicalInputContext(
  api: ApiClient,
  projectId: string,
  profile: Base.MethodologyProfileRevision,
  expectedSnapshot: { id: string; content_hash: string },
  actor: string,
): Promise<{ context: PhysicalInputContext; nextCursor: string | null }> {
  const opened = await api.call('getProject', { path: { id: projectId } });
  const project = opened.data;
  if (
    !opened.etag ||
    project.project_id !== projectId ||
    project.status !== 'active' ||
    profile.id !== project.methodology_profile_revision_id ||
    profile.workspace_id !== project.workspace_id ||
    (await hashRecord(project)).content_hash !== project.content_hash ||
    (await hashRecord(profile)).content_hash !== profile.content_hash
  )
    throw new Error('Projekt in profil nimata veljavnega trenutnega pripetega stanja.');
  const [snapshot, results] = await Promise.all([
    api.call('getCalculationSummary', { path: { id: expectedSnapshot.id } }),
    Promise.all(
      resourceTypes.map(async (resource_type) => {
        try {
          const r = (
            await api.call('getProjectResource', { path: { id: projectId, resource_type } })
          ).data;
          if (
            r.resource_type !== resource_type ||
            r.project_id !== projectId ||
            r.workspace_id !== project.workspace_id ||
            (await hashRecord(r)).content_hash !== r.content_hash
          )
            throw new Error('Vrnjena projektna revizija ne ustreza pripetemu viru.');
          return r;
        } catch (error) {
          if (error instanceof ApiError && error.status === 404) return null;
          throw error;
        }
      }),
    ),
  ]);
  const summary = snapshot.data;
  validateContract('ui', 'CalculationSummary', summary);
  if (
    summary.id !== expectedSnapshot.id ||
    summary.result_hash !== expectedSnapshot.content_hash ||
    summary.project_id !== projectId ||
    summary.workspace_id !== project.workspace_id
  )
    throw new Error('Izbrani objavljeni izračun se ne ujema s pripeto zgodovino.');
  const resources = results.flatMap((r) => (r ? [r] : []));
  const [lines, facts, pool] = await Promise.all([
    physicalLinePage(api, summary, project),
    readPhysicalSourceFacts(api, summary, project, ref(profile)),
    currentPool(api, project, resources),
  ]);
  const after = await api.call('getProject', { path: { id: projectId } });
  if (!samePhysicalPin(ref(project), ref(after.data)) || opened.etag !== after.etag)
    throw new Error(
      'Projekt se je med branjem spremenil. Znova odpri obrazec z novim pripetim stanjem.',
    );
  return {
    context: {
      project: structuredClone(project),
      etag: opened.etag,
      profile: structuredClone(profile),
      resources: structuredClone(resources),
      actor,
      pool,
      source: {
        snapshot: summary,
        lines: lines.items,
        ...facts,
      },
    },
    nextCursor: lines.next_cursor,
  };
}
export function physicalMaterialLabel(context: PhysicalAuthoringBase, materialId: string): string {
  const material = context.source.materials.find((m) => m.id === materialId);
  const mapping = context.source.mappings.find((m) => m.material_use_id === materialId);
  const product = context.source.products.find((p) => p.id === mapping?.product_revision.id);
  const line = context.source.lines.find((l) => l.material_use_id === materialId);
  const quantity = context.source.quantities?.find(
    (q) => q.id === material?.quantity_observation_id,
  );
  const amount = quantity
    ? quantity.value_state === 'known'
      ? `${quantity.value} ${quantity.unit?.unit_id}`
      : `Količina: ${quantity.value_state}`
    : line
      ? `${line.activity.value} ${line.activity.unit.unit_id}`
      : '';
  return `${product?.name ?? 'Materialna uporaba'}${amount ? ` · ${amount}` : ''}${quantity ? ` · ${quantity.source_path}` : ''} · ${material?.inclusion === 'included' ? 'vključeno' : material?.inclusion === 'excluded' ? 'izključeno' : 'nerešeno'}`;
}
export function physicalFactorLabel(pool: EpdSourcePool, factor: Base.ImpactObservation): string {
  const product = pool.products.find((p) => p.product_variant_id === factor.product_variant_id);
  return `${product?.name ?? factor.source_scenario_id} · ${factor.covered_module_ids.join(', ')} · ${factor.value ?? factor.declaration_state} ${factor.numerator_unit.unit_id}/${factor.reference_basis.quantity} ${factor.reference_basis.unit.unit_id} · ${factor.status.review}`;
}
