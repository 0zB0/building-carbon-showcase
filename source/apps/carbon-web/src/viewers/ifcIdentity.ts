import type { Base } from '@building-carbon/contracts';

/** A Fragments numeric localId alone is not a domain revision identity. */
export function elementFromGuid(
  elements: readonly Base.ElementRevision[],
  revision: Base.ModelRevision,
  guid: string | null,
) {
  if (!guid) return null;
  const matches = elements.filter(
    (element) =>
      element.model_revision.id === revision.id &&
      element.model_revision.content_hash === revision.content_hash &&
      element.global_id === guid,
  );
  return matches.length === 1 ? matches[0] : null;
}

export function modelArtifacts(
  manifest: Base.DatasetManifest,
  models: readonly Base.ModelRevision[],
  complete: boolean,
) {
  if (!complete || models.length !== 1) return null;
  const revision = models[0];
  const source = manifest.artifacts.find(
    (artifact) =>
      artifact.role === 'source_model' &&
      artifact.artifact_id === revision.source_artifact_id &&
      artifact.content_hash === revision.source_hash,
  );
  const geometry = manifest.artifacts.filter((artifact) => artifact.role === 'geometry_fragments');
  // The manifest has no per-artifact model revision field: require an unambiguous single-model dataset.
  return source && geometry.length === 1 ? { revision, source, geometry: geometry[0] } : null;
}

export function modelSource(
  manifest: Base.DatasetManifest,
  models: readonly Base.ModelRevision[],
  complete: boolean,
) {
  if (!complete || models.length !== 1) return null;
  const revision = models[0];
  const sources = manifest.artifacts.filter(
    (artifact) =>
      artifact.role === 'source_model' &&
      artifact.artifact_id === revision.source_artifact_id &&
      artifact.content_hash === revision.source_hash,
  );
  return sources.length === 1 ? { revision, source: sources[0] } : null;
}
