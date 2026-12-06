import type { ApiClient } from '../api/client';
import type { OrganizerPackage } from './organizerPackage';
import { readQuarryStudy, sumDecimals } from './quarryStudy';
import type { QuarryChoice, QuarryStudy, VariantLayer } from './quarryStudy';
import { readWorkbenchState, WORKBENCH_STATE_LIMIT } from './workbenchPersistence';

export function quantitySummary(rows: VariantLayer[], field: 'volume' | 'mass' | 'area') {
  const known = rows.flatMap((row) => (row[field] === null ? [] : [row[field]]));
  return {
    total: known.length ? sumDecimals(known) : null,
    known: known.length,
    missing: rows.length - known.length,
  };
}

export function sameStudySources(source: OrganizerPackage, study: QuarryStudy) {
  return (
    source.variants.length === study.variants.length &&
    source.variants.every((variant) =>
      study.variants.some(
        (other) =>
          variant.id === other.id &&
          variant.ifc.content_hash === other.ifc.content_hash &&
          variant.workbook.content_hash === other.workbook.content_hash,
      ),
    )
  );
}

export type RelatedQuarryStudy = {
  name: string;
  study: QuarryStudy;
  choices: Record<string, QuarryChoice>;
};

/** Read-only discovery. A name or an IFC alone never establishes a matching study. */
export async function relatedQuarryStudies(
  api: ApiClient,
  source: OrganizerPackage,
  workspaceId: string,
  signal: AbortSignal,
) {
  const projects = [];
  const cursors = new Set<string>();
  let cursor: string | undefined;
  do {
    const page = (
      await api.call('listProjects', {
        query: { limit: 200, ...(cursor ? { cursor } : {}) },
        signal,
      })
    ).data;
    projects.push(
      ...page.items.filter(
        (project) =>
          project.workspace_id === workspaceId && project.project_id !== source.projectId,
      ),
    );
    cursor = page.next_cursor ?? undefined;
    if (cursor && (cursors.has(cursor) || cursors.size >= 20))
      throw new Error('Pregled povezanih projektov ni popoln.');
    if (cursor) cursors.add(cursor);
  } while (cursor);
  const studies: RelatedQuarryStudy[] = [];
  let unavailable = 0;
  for (let start = 0; start < projects.length; start += 4) {
    const results = await Promise.allSettled(
      projects.slice(start, start + 4).map(async (project) => {
        const head = await api.getWorkbenchState(project.project_id, signal);
        if (!head.state_artifact) return null;
        const raw = await (
          await api.artifact(head.state_artifact.artifact_id, head.state_artifact.content_hash, {
            signal,
            maxBytes: WORKBENCH_STATE_LIMIT,
          })
        ).text();
        const envelope = JSON.parse(raw);
        if (!envelope || envelope.version !== 1 || envelope.projectId !== project.project_id)
          throw new Error('Shranjeni pregled ne pripada projektu.');
        // Unrelated legacy workbenches need no migration to answer this lookup.
        if (!envelope.journey?.quarryStudy) return null;
        const state = readWorkbenchState(raw, project.project_id);
        const draft = state.journey?.quarryStudy;
        if (!draft) return null;
        const study = readQuarryStudy(
          await (
            await api.artifact(draft.source.artifact_id, draft.source.content_hash, {
              signal,
              maxBytes: WORKBENCH_STATE_LIMIT,
            })
          ).text(),
          project.project_id,
        );
        return sameStudySources(source, study)
          ? { name: project.name, study, choices: draft.choices }
          : null;
      }),
    );
    signal.throwIfAborted();
    for (const result of results) {
      if (result.status === 'rejected') unavailable++;
      else if (result.value) studies.push(result.value);
    }
  }
  return { studies, unavailable };
}
