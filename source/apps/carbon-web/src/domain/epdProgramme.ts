import type { Base } from '@building-carbon/contracts';

const months = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
function date(raw: string) {
  const m = raw.match(/^(\d{2}) ([A-Z][a-z]{2}) (\d{4})$/u);
  if (!m || !months.includes(m[2])) return '';
  const value = `${m[3]}-${String(months.indexOf(m[2]) + 1).padStart(2, '0')}-${m[1]}`;
  const d = new Date(value + 'T00:00:00Z');
  return Number.isFinite(d.getTime()) && d.toISOString().slice(0, 10) === value ? value : '';
}

/** Eligibility for an explicit reviewer choice from an exact official Hub
 * detail page. A shared HUB number alone does not establish the PDF edition. */
export function hubProgrammeValidity(
  evidence: Base.Evidence,
  fields: Record<string, string>,
  today: string,
) {
  if (evidence.locator.kind !== 'web_excerpt' || !/^HUB-\d+$/u.test(fields.documentId ?? ''))
    return null;
  let url: URL;
  try {
    url = new URL(evidence.locator.url);
  } catch {
    return null;
  }
  if (
    url.protocol !== 'https:' ||
    url.hostname !== 'manage.epdhub.com' ||
    url.port ||
    url.username ||
    url.password ||
    url.search ||
    url.hash ||
    !/^\/declarations\/[^/]+\/[^/]+\/\d+\/[^/]+\/?$/u.test(url.pathname)
  )
    return null;
  const text = evidence.source_text.replace(/\s+/gu, ' ');
  const ids = [...text.matchAll(/EPD number\s+(HUB-\d+)\b/gu)].map((m) => m[1]);
  const published = [...text.matchAll(/Published date\s+(\d{2} [A-Z][a-z]{2} \d{4})/gu)].map((m) =>
    date(m[1]),
  );
  const expiry = [...text.matchAll(/Expiry date\s+(\d{2} [A-Z][a-z]{2} \d{4})/gu)].map((m) =>
    date(m[1]),
  );
  if (
    ids.length !== 1 ||
    ids[0] !== fields.documentId ||
    published.length !== 1 ||
    expiry.length !== 1 ||
    !published[0] ||
    !expiry[0] ||
    published[0] !== fields.validFrom ||
    published[0] > today ||
    expiry[0] < today ||
    !/Declaration status\s+Verified\b/u.test(text) ||
    !/^\d{4}-\d{2}-\d{2}$/u.test(fields.validUntil ?? '') ||
    fields.validUntil < today
  )
    return null;
  return {
    published: published[0],
    registryExpiry: expiry[0],
    pdfExpiry: fields.validUntil,
    effectiveExpiry: expiry[0] < fields.validUntil ? expiry[0] : fields.validUntil,
    expiryDiffers: expiry[0] !== fields.validUntil,
    evidenceId: evidence.id,
  };
}
