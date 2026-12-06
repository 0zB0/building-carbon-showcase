import type { AssemblyEdit } from './organizerAssemblies';
import type { OrganizerVariant } from './organizerPackage';

/** Scope of a manually proposed directed load graph. Reachability is not a
 * structural solution: no tributary area, sharing coefficient or force exists. */
export function organizerLoadPathScope(
  variant: OrganizerVariant,
  selected: string,
  assemblies: AssemblyEdit[],
) {
  const known = new Map(variant.model.elements.map((e) => [e.globalId, e]));
  const edges = assemblies
    .filter((a) => a.variantId === variant.id)
    .flatMap((a) =>
      (a.proposal?.loadPaths ?? []).map((p) => ({
        from: p.fromGlobalId,
        to: a.globalId,
        evidence: p.evidence,
      })),
    );
  if (!known.has(selected) || edges.some((e) => !known.has(e.from) || !known.has(e.to)))
    throw new Error('Povezava obtežbe ne pripada izvornemu modelu.');
  const incoming = new Map<string, typeof edges>(),
    outgoing = new Map<string, typeof edges>();
  for (const edge of edges) {
    incoming.set(edge.to, [...(incoming.get(edge.to) ?? []), edge]);
    outgoing.set(edge.from, [...(outgoing.get(edge.from) ?? []), edge]);
  }
  const distance = new Map([[selected, 0]]),
    queue = [selected];
  for (let i = 0; i < queue.length; i++) {
    const id = queue[i];
    for (const edge of incoming.get(id) ?? [])
      if (!distance.has(edge.from)) {
        distance.set(edge.from, distance.get(id)! + 1);
        queue.push(edge.from);
      }
  }
  const scopedEdges = edges.filter((e) => distance.has(e.to) && distance.has(e.from));
  return {
    status: 'unverified' as const,
    selected,
    nodes: [...distance].map(([id, depth]) => ({
      element: known.get(id)!,
      depth,
      shared: (outgoing.get(id)?.length ?? 0) > 1,
      upstreamNotDefined: !incoming.has(id),
    })),
    edges: scopedEdges,
    // Do not hide another proposed support for a shared ancestor. Omitting it
    // would make a local view look as though all load went to the selection.
    otherSupportEdges: edges.filter((e) => distance.has(e.from) && !distance.has(e.to)),
    tributaryAreaM2: null,
    forceKN: null,
  };
}
