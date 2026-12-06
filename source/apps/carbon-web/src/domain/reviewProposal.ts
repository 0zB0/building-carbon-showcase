import type { Base } from '@building-carbon/contracts';
import { BrowserContractRegistry } from '../api/registry';
import { canonicalBase, hashRecord } from './canonical';
import { ref } from './inventory';

export type ImpactCatalogRevision = Extract<
  Base.RevisionedResource,
  { resource_type: 'manual_catalog' }
>;
export type QuantitySelectionRevision = Extract<
  Base.RevisionedResource,
  { resource_type: 'quantity_selections' }
>;
type ObservationKinds = {
  ImpactObservation: Base.ImpactObservation;
  QuantityObservation: Base.QuantityObservation;
};
const registry = new BrowserContractRegistry();
function validate(definition: string, value: unknown): void {
  if (!registry.validate('base', definition, value).ok)
    throw new Error(`Nova revizija ${definition} ne ustreza pogodbi.`);
}
/** A proposed accepted-status revision still requires its own server ReviewDecision. */
export async function acceptedObservation<D extends keyof ObservationKinds>(
  definition: D,
  subject: ObservationKinds[D],
  actor: string,
  timestamp: string,
): Promise<ObservationKinds[D]> {
  validate(definition, subject);
  if ((await hashRecord(subject)).content_hash !== subject.content_hash)
    throw new Error('Izvirna revizija nima potrjenega vsebinskega SHA-256.');
  if (subject.status.review === 'accepted') return subject;
  const proposed = await hashRecord({
    ...subject,
    id: crypto.randomUUID(),
    created_at: timestamp,
    created_by: actor,
    status: { ...subject.status, review: 'accepted' as const },
  });
  validate(definition, proposed);
  return proposed;
}
export function impactReviewProposal(
  original: Base.ImpactObservation,
  accepted: Base.ImpactObservation,
  previous: ImpactCatalogRevision | null,
  reason: string,
): Base.ResourceWriteRequest {
  const payload = previous?.payload ?? {
    products: [],
    declarations: [],
    impacts: [],
    evidence: [],
  };
  const request: Base.ResourceWriteRequest = {
    resource_type: 'manual_catalog',
    previous_revision: previous ? ref(previous) : null,
    payload: {
      ...payload,
      impacts: [
        ...payload.impacts.filter((item) => item.id !== original.id && item.id !== accepted.id),
        accepted,
      ],
    },
    reason,
  };
  validate('ResourceWriteRequest', request);
  return request;
}
export async function quantityReviewProposal(
  original: Base.QuantityObservation,
  accepted: Base.QuantityObservation,
  previous: QuantitySelectionRevision | null,
  reason: string,
  actor: string,
  timestamp: string,
): Promise<Base.ResourceWriteRequest> {
  const payload = previous?.payload ?? { observations: [], selections: [] };
  const selections = await Promise.all(
    payload.selections.map(async (selection) =>
      selection.quantity_observation_id === original.id
        ? hashRecord({
            ...selection,
            id: crypto.randomUUID(),
            created_at: timestamp,
            created_by: actor,
            quantity_observation_id: accepted.id,
            reason,
          })
        : selection,
    ),
  );
  const request: Base.ResourceWriteRequest = {
    resource_type: 'quantity_selections',
    previous_revision: previous ? ref(previous) : null,
    payload: {
      observations: [
        ...payload.observations.filter(
          (item) => item.id !== original.id && item.id !== accepted.id,
        ),
        accepted,
      ],
      selections,
    },
    reason,
  };
  validate('ResourceWriteRequest', request);
  return request;
}

/** Response schema validity alone does not prove the requested exact revision was persisted. */
export function confirmsResourceWrite(
  resource: Base.RevisionedResource,
  command: Base.ResourceWriteRequest,
): boolean {
  return (
    resource.resource_type === command.resource_type &&
    canonicalBase(resource.previous_revision) === canonicalBase(command.previous_revision) &&
    canonicalBase(resource.payload) === canonicalBase(command.payload)
  );
}
export function confirmsProposal(
  resource: Base.RevisionedResource,
  subject: { id: string; content_hash: string },
  command: Base.ResourceWriteRequest,
): boolean {
  const records =
    resource.resource_type === 'manual_catalog'
      ? resource.payload.impacts
      : resource.resource_type === 'quantity_selections'
        ? resource.payload.observations
        : [];
  return (
    confirmsResourceWrite(resource, command) &&
    records.some((item) => item.id === subject.id && item.content_hash === subject.content_hash)
  );
}
