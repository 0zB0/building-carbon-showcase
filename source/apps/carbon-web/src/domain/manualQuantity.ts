import type { Base } from '@building-carbon/contracts';
import { hashRecord } from './canonical';
import { epdDecimal } from './epdProposal';
import { validateContract } from '../api/client';

/** An additional sourced assumption, never a rewrite or automatic acceptance
 * of the imported quantity. Review and explicit selection remain separate. */
export async function manualQuantityProposal(
  base: Base.QuantityObservation,
  evidence: Base.Evidence,
  raw: string,
  quote: string,
  reason: string,
  actor: string,
  timestamp: string,
): Promise<Base.QuantityObservation> {
  if (
    base.value_state !== 'known' ||
    !base.unit ||
    !base.value ||
    (await hashRecord(base)).content_hash !== base.content_hash ||
    evidence.workspace_id !== base.workspace_id ||
    (await hashRecord(evidence)).content_hash !== evidence.content_hash
  )
    throw new Error('Najprej izberi točno znano količino in njeno izvirno dokazilo.');
  const value = epdDecimal(raw.trim());
  const sourceNumbers = [...quote.matchAll(/-?\d+(?:[.,]\d+)?(?:E[+-]?\d{1,2})?/giu)].flatMap(
    (m) => {
      try {
        return [epdDecimal(m[0])];
      } catch {
        return [];
      }
    },
  );
  if (
    value.startsWith('-') ||
    value === base.value ||
    reason.trim().length < 24 ||
    quote.trim().length < 24 ||
    !evidence.source_text.includes(quote.trim()) ||
    !sourceNumbers.includes(value) ||
    !quote.includes(base.unit.unit_id)
  )
    throw new Error(
      'Navedi drugo nenegativno količino, točen navedek z vrednostjo in enoto ter utemeljitev scenarija.',
    );
  const q = await hashRecord({
    ...base,
    id: crypto.randomUUID(),
    created_at: timestamp,
    created_by: actor,
    raw_value: raw.trim(),
    raw_unit: base.unit.unit_id,
    value,
    method: 'manual_override' as const,
    measurement_basis: 'Explicit manually reviewed quantity scenario; ' + reason.trim(),
    source_path: 'Evidence ' + evidence.id + ': ' + quote.trim(),
    evidence_ids: [evidence.id],
    geometry_quality: 'not_applicable' as const,
    algorithm_revision: 'manual-quantity-scenario-1',
    status: { ...base.status, acquisition: 'manual' as const, review: 'candidate' as const },
  });
  validateContract('base', 'QuantityObservation', q);
  return q;
}
