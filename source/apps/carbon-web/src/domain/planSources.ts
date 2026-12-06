import type { Base, Ui, WholeLife } from '@building-carbon/contracts';
import type { ApiClient } from '../api/client';
import { ApiError } from '../api/errors';
import { hashRecord } from './canonical';
import {
  inventoryFormat,
  inventoryFromEvidence,
  inventoryLimit,
  inventoryMedia,
} from './inventoryCompleteness';
import type { InventoryPlanBase } from './inventoryCompleteness';
import { verifyPhysicalSnapshot } from './physicalChanges';
import { verifySubjectPage } from './scenarioSubjects';
import type { SubjectItem, SubjectKind } from './scenarioSubjects';

const same = (a: Base.RevisionRef, b: Base.RevisionRef) =>
  a.id === b.id && a.content_hash === b.content_hash;
type PlanSources = InventoryPlanBase & Pick<Base.CalculationInputBundle, 'material_uses'>;

/** Exact bounded planning projection. No full snapshot/DAG download or latest
 * resource substitution is allowed. The native freeze retains numeric authority. */
export async function readPlanSources(
  api: ApiClient,
  snapshot: Ui.CalculationSummary,
  project: Base.Project,
  profile: Base.MethodologyProfileRevision,
  resources: readonly WholeLife.ExtensionResourceRevision[],
  signal: AbortSignal,
): Promise<PlanSources> {
  if (
    snapshot.project_id !== project.project_id ||
    snapshot.workspace_id !== project.workspace_id ||
    profile.workspace_id !== project.workspace_id ||
    (await hashRecord(profile)).content_hash !== profile.content_hash
  )
    throw new Error('Osnovni izračun, projekt in profil nimajo istega pripetega obsega.');
  const cursorSet = new Set<string>();
  let scenario: Ui.ScenarioSummary | undefined,
    cursor: string | undefined,
    scanned = 0;
  do {
    signal.throwIfAborted();
    const page = (
      await api.call('listScenarioSummaries', {
        path: { id: project.project_id },
        query: { limit: 200, ...(cursor ? { cursor } : {}) },
        signal,
      })
    ).data;
    if (
      page.items.length > 200 ||
      page.items.some(
        (s) => s.project_id !== project.project_id || s.workspace_id !== project.workspace_id,
      )
    )
      throw new Error('Stran scenarijev ne pripada izbranemu projektu.');
    scanned += page.items.length;
    if (scanned > 10000)
      throw new Error('Iskanje pripetega osnovnega scenarija presega omejitev načrta.');
    scenario = page.items.find((s) => same(s, snapshot.scenario_revision));
    cursor = page.next_cursor ?? undefined;
    if (cursor && cursorSet.has(cursor))
      throw new Error('Strežnik je ponovil stran osnovnih scenarijev.');
    if (cursor) cursorSet.add(cursor);
  } while (!scenario && cursor);
  if (!scenario) throw new Error('Točna zgodovinska scenarijska revizija ni na voljo.');

  let totalBytes = 0;
  async function subjects<K extends SubjectKind>(
    kind: K,
    recordId?: string,
  ): Promise<SubjectItem<K>[]> {
    const items: SubjectItem<K>[] = [],
      cursors = new Set<string>(),
      ids = new Set<string>();
    let after: string | undefined, token: string | undefined, total: number | undefined;
    const filters = recordId ? { record_id: recordId } : {};
    do {
      signal.throwIfAborted();
      const page = await verifySubjectPage(
        (
          await api.call('getScenarioSubjectPage', {
            path: { id: snapshot.scenario_revision.id, kind },
            query: { limit: 200, ...filters, ...(after ? { cursor: after } : {}) },
            signal,
          })
        ).data,
        kind,
        snapshot.scenario_revision,
        project.project_id,
        project.workspace_id,
        filters,
        after,
      );
      if (
        page.items.length > 200 ||
        (token !== undefined && token !== page.list_snapshot_token) ||
        (total !== undefined && total !== page.total_items)
      )
        throw new Error('Pripeti načrt uporablja neujemajoče se strani izvorov.');
      token = page.list_snapshot_token;
      total = page.total_items;
      for (const item of page.items) {
        if (ids.has(item.revision.id)) throw new Error('Izvorni nabor podvaja identiteto zapisa.');
        ids.add(item.revision.id);
      }
      items.push(...(page.items as readonly SubjectItem<K>[]));
      totalBytes += new TextEncoder().encode(JSON.stringify(page.items)).length;
      if (items.length > 10000 || totalBytes > 32 * 1024 * 1024)
        throw new Error('Pripeti podatki načrta presegajo omejitev izvornega nabora.');
      after = page.next_cursor ?? undefined;
      if (after && cursors.has(after))
        throw new Error('Strežnik je ponovil stran izvornih podatkov.');
      if (after) cursors.add(after);
    } while (after);
    if (items.length !== total) throw new Error('Manjka del pripetih izvornih zapisov načrta.');
    return items;
  }
  let materials: SubjectItem<'material_use'>[], profiles: SubjectItem<'methodology_profile'>[];
  try {
    [materials, profiles] = await Promise.all([
      subjects('material_use'),
      subjects('methodology_profile'),
    ]);
  } catch (error) {
    if (!(error instanceof ApiError) || error.code !== 'SCENARIO_SUBJECT_INDEX_UNAVAILABLE')
      throw error;
    // Legacy snapshots predate the immutable subject index. The ordinary
    // operation keeps its strict 16 MiB bound; no other failure can fall back.
    const legacy = await verifyPhysicalSnapshot(
      (
        await api.call('getCalculationSnapshot', {
          path: { id: snapshot.id },
          signal,
        })
      ).data,
      snapshot,
      project,
    );
    const base = legacy.input_bundle;
    if (
      base.input_hash !== snapshot.input_hash ||
      !same(base.scenario_revision, snapshot.scenario_revision) ||
      !same(base.methodology_profile, profile) ||
      legacy.lines.length !== snapshot.line_count
    )
      throw new Error(
        'Stari osnovni račun ne ustreza točnemu profilu, vhodom in pripetemu povzetku.',
      );
    signal.throwIfAborted();
    return base;
  }
  if (profiles.length !== 1 || !same(profiles[0].revision, profile))
    throw new Error('Izbrani osnovni račun uporablja drug točen metodološki profil.');
  const scopePin = scenario.resource_revision_refs.find(
    (r) => r.resource_type === 'assessment_scope',
  );
  if (!scopePin) throw new Error('Osnovni scenarij nima pripetega vira ocenjevanega obsega.');
  const scope = (
    await api.call('getProjectResource', {
      path: { id: project.project_id, resource_type: 'assessment_scope' },
      query: { revision_id: scopePin.revision.id },
      signal,
    })
  ).data;
  if (
    scope.resource_type !== 'assessment_scope' ||
    !same(scope, scopePin.revision) ||
    scope.project_id !== project.project_id ||
    scope.workspace_id !== project.workspace_id ||
    (await hashRecord(scope)).content_hash !== scope.content_hash ||
    scope.payload.project_id !== project.project_id ||
    scope.payload.workspace_id !== project.workspace_id ||
    (await hashRecord(scope.payload)).content_hash !== scope.payload.content_hash
  )
    throw new Error('Ocenjevani obseg ne ustreza točni zgodovinski reviziji osnovnega scenarija.');
  const evidence: Base.Evidence[] = [],
    artifacts: InventoryPlanBase['source_artifacts'][number][] = [];
  const evidencePins = new Map<string, Base.RevisionRef>();
  for (const resource of resources)
    if (resource.resource_type === 'project_context')
      for (const context of resource.payload.contexts)
        for (const pin of context.evidence_refs) {
          const previous = evidencePins.get(pin.revision.id);
          if (previous && !same(previous, pin.revision))
            throw new Error('Context podvaja dokazilo z drugačno vsebino.');
          evidencePins.set(pin.revision.id, pin.revision);
        }
  if (evidencePins.size > 1024)
    throw new Error('Context presega omejitev pripetih dokazil za pripravo načrta.');
  for (const pin of evidencePins.values()) {
    const rows = await subjects('evidence', pin.id);
    if (rows.length === 0) continue;
    if (rows.length !== 1 || !same(rows[0].revision, pin))
      throw new Error('Izbrani osnovni račun nima točnega pripetega dokazila iz Contexta.');
    const item = rows[0].record;
    if (
      item.locator.kind !== 'json' ||
      item.locator.pointer !== '' ||
      !item.source_text.includes(`"format":"${inventoryFormat}"`)
    )
      continue;
    const blob = await api.artifact(item.source_document_id, item.source_content_hash, {
      signal,
      maxBytes: inventoryLimit,
    });
    await inventoryFromEvidence(item, blob);
    evidence.push(item);
    if (!artifacts.some((a) => a.artifact_id === item.source_document_id))
      artifacts.push({
        artifact_id: item.source_document_id,
        content_hash: item.source_content_hash,
        media_type: inventoryMedia,
      });
  }
  signal.throwIfAborted();
  return {
    material_uses: materials.map((m) => m.record),
    assessment_scope: scope.payload,
    evidence,
    source_artifacts: artifacts,
  };
}
