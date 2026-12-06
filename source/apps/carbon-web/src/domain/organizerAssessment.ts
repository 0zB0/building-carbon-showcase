export type OrganizerAssessmentFields = {
  location: string;
  startYear: string;
  referencePeriod: string;
  functionalEquivalence: string;
  methodology: string;
  environmentalSources: string;
};

/** User-authored context, separate from source files and accepted calculation inputs. */
export type OrganizerAssessment = {
  version: 1;
  sourceHash: string;
  fields: OrganizerAssessmentFields;
};

export const emptyAssessmentFields: OrganizerAssessmentFields = {
  location: '',
  startYear: '',
  referencePeriod: '',
  functionalEquivalence: '',
  methodology: '',
  environmentalSources: '',
};

export function validateOrganizerAssessment(value: unknown): asserts value is OrganizerAssessment {
  const error = () => new Error('Neveljavni ročno vneseni podatki za LCA.');
  if (!value || typeof value !== 'object' || Array.isArray(value)) throw error();
  const record = value as Record<string, unknown>;
  if (
    Object.keys(record).sort().join(',') !== 'fields,sourceHash,version' ||
    record.version !== 1 ||
    typeof record.sourceHash !== 'string' ||
    !/^[a-f0-9]{64}$/u.test(record.sourceHash) ||
    !record.fields ||
    typeof record.fields !== 'object' ||
    Array.isArray(record.fields)
  )
    throw error();
  const fields = record.fields as Record<string, unknown>;
  if (
    Object.keys(fields).sort().join(',') !== Object.keys(emptyAssessmentFields).sort().join(',') ||
    Object.values(fields).some((v) => typeof v !== 'string' || v.length > 4000) ||
    (fields.location as string).length > 500 ||
    (fields.startYear !== '' && !/^[1-9][0-9]{0,3}$/u.test(fields.startYear as string)) ||
    (fields.referencePeriod !== '' &&
      (!/^(?:0|[1-9][0-9]{0,3})(?:\.[0-9]{1,3})?$/u.test(fields.referencePeriod as string) ||
        Number(fields.referencePeriod) <= 0 ||
        Number(fields.referencePeriod) > 1000))
  )
    throw error();
}

export function prepareOrganizerAssessment(
  sourceHash: string,
  fields: OrganizerAssessmentFields,
): OrganizerAssessment {
  const draft: OrganizerAssessment = {
    version: 1,
    sourceHash,
    fields: Object.fromEntries(
      Object.entries(fields).map(([key, value]) => [
        key,
        key === 'referencePeriod' ? value.trim().replace(',', '.') : value.trim(),
      ]),
    ) as OrganizerAssessmentFields,
  };
  validateOrganizerAssessment(draft);
  return draft;
}
