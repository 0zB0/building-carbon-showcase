import { readOrganizerStep, sourceLengthUnit } from './organizerStep';

/** Read only the project's assigned SI length unit. Unsupported, ambiguous or
 * conversion-based units remain unknown; no metre default is invented. */
export function organizerIfcLengthUnit(raw: string): { factorM: string; reference: string } | null {
  const records = readOrganizerStep(raw);
  return records ? sourceLengthUnit(records) : null;
}
