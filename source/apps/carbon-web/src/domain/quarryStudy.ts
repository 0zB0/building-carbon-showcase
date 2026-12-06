import type { WorkbenchArtifact } from './workbenchPersistence';
import { validateStudyModel } from './ifcStudyModel';
import type { StudyModelMetadata } from './ifcStudyModel';

export type QuarryChoice = {
  candidateId: string;
  decision: 'pending' | 'accepted' | 'rejected';
  reason: string;
  reviewedAt?: string;
};
export type QuarryStudyDraft = { source: WorkbenchArtifact; choices: Record<string, QuarryChoice> };
export type VariantLayer = {
  id: string;
  globalId: string;
  tag: string;
  storey: string;
  layer: string;
  material: string;
  sourceRow: number;
  volume: string | null;
  mass: string | null;
  area: string | null;
};
export type QuarryCandidate = {
  id: string;
  productId: number;
  documentId: number;
  name: string;
  manufacturer: string;
  documentCode: string;
  declaredAmount: string | null;
  declaredUnit: string;
  validFrom: string | null;
  validUntil: string | null;
  factor: string | null;
  method: string | null;
  numericChecked: boolean;
  page: number | null;
  reason: string;
  warnings: string[];
  blockers: string[];
  sourceUrl: string;
  pdf?: WorkbenchArtifact;
};
export type QuarryMaterial = {
  name: string;
  query: string;
  suggestedId: string | null;
  candidates: QuarryCandidate[];
  warnings: string[];
};
export type QuarryStudy = {
  version: 1;
  projectId: string;
  createdAt: string;
  title: string;
  assessmentDate: string;
  scope: 'A1-A3';
  source: 'Quarry MCP';
  paidCalls: 0;
  variants: {
    id: string;
    name: string;
    elementCount: number;
    rows: VariantLayer[];
    workbook: WorkbenchArtifact;
    ifc: WorkbenchArtifact;
    model?: StudyModelMetadata;
  }[];
  materials: QuarryMaterial[];
  evidence: WorkbenchArtifact;
  warnings: string[];
};
const decimal = /^-?(?:0|[1-9]\d*)(?:\.\d+)?$/u;
const digest = /^[a-f0-9]{64}$/u;
const uuid = /^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$/u;
const validDecimal = (v: unknown) => typeof v === 'string' && v.length < 80 && decimal.test(v);
const positive = (v: unknown) =>
  validDecimal(v) && !String(v).startsWith('-') && /[1-9]/u.test(String(v));
const text = (v: unknown): v is string => typeof v === 'string' && v.length <= 10000;
const texts = (v: unknown): v is string[] => Array.isArray(v) && v.length <= 100 && v.every(text);
const date = (v: unknown): v is string =>
  typeof v === 'string' &&
  /^\d{4}-\d{2}-\d{2}$/u.test(v) &&
  Number.isFinite(Date.parse(v)) &&
  new Date(v).toISOString().slice(0, 10) === v;
const artifact = (a: WorkbenchArtifact) =>
  a && uuid.test(a.artifact_id) && digest.test(a.content_hash);
export function readQuarryStudy(raw: string, projectId: string): QuarryStudy {
  const s = JSON.parse(raw) as QuarryStudy;
  if (
    !s ||
    s.version !== 1 ||
    s.projectId !== projectId ||
    s.scope !== 'A1-A3' ||
    s.source !== 'Quarry MCP' ||
    s.paidCalls !== 0 ||
    !Array.isArray(s.variants) ||
    s.variants.length < 2 ||
    s.variants.length > 10 ||
    !Array.isArray(s.materials) ||
    s.materials.length > 100 ||
    !text(s.title) ||
    !date(s.assessmentDate) ||
    !texts(s.warnings) ||
    !artifact(s.evidence)
  )
    throw new Error('Neveljaven nabor variant Quarry.');
  if (
    new Set(s.variants.map((v) => v.id)).size !== s.variants.length ||
    new Set(s.materials.map((m) => m.name)).size !== s.materials.length
  )
    throw new Error('Podvojena varianta ali material.');
  const names = new Set(s.materials.map((m) => m.name));
  for (const v of s.variants) {
    if (
      !artifact(v.workbook) ||
      !artifact(v.ifc) ||
      !text(v.id) ||
      !text(v.name) ||
      !Number.isSafeInteger(v.elementCount) ||
      v.elementCount < 0 ||
      !Array.isArray(v.rows) ||
      v.rows.length > 10000 ||
      new Set(v.rows.map((r) => r.id)).size !== v.rows.length
    )
      throw new Error('Neveljavne izvorne postavke.');
    for (const r of v.rows)
      if (
        !names.has(r.material) ||
        ![r.id, r.globalId, r.layer, r.tag, r.storey].every(text) ||
        r.id !== `${r.globalId}:${r.layer}` ||
        !Number.isSafeInteger(r.sourceRow) ||
        r.sourceRow < 2 ||
        [r.volume, r.mass, r.area].some(
          (x) => x !== null && (!validDecimal(x) || x.startsWith('-')),
        )
      )
        throw new Error('Neveljavna izvorna količina.');
    if (v.model) validateStudyModel(v.model, v.ifc.content_hash, v.rows);
  }
  for (const m of s.materials) {
    if (
      !text(m.name) ||
      !text(m.query) ||
      !texts(m.warnings) ||
      !Array.isArray(m.candidates) ||
      m.candidates.length > 20 ||
      (m.suggestedId !== null && !m.candidates.some((c) => c.id === m.suggestedId)) ||
      new Set(m.candidates.map((c) => c.id)).size !== m.candidates.length
    )
      throw new Error('Neveljavni EPD-kandidati.');
    for (const c of m.candidates)
      if (
        ![
          c.id,
          c.name,
          c.manufacturer,
          c.documentCode,
          c.declaredUnit,
          c.reason,
          c.sourceUrl,
        ].every(text) ||
        !Number.isSafeInteger(c.productId) ||
        !Number.isSafeInteger(c.documentId) ||
        typeof c.numericChecked !== 'boolean' ||
        (c.method !== null && !text(c.method)) ||
        (c.page !== null && (!Number.isSafeInteger(c.page) || c.page < 1)) ||
        (c.validFrom !== null && !date(c.validFrom)) ||
        (c.validUntil !== null && !date(c.validUntil)) ||
        (c.factor !== null && !validDecimal(c.factor)) ||
        (c.declaredAmount !== null && !positive(c.declaredAmount)) ||
        !texts(c.blockers) ||
        !texts(c.warnings) ||
        (c.pdf && !artifact(c.pdf))
      )
        throw new Error('Neveljaven faktor ali deklarirana osnova.');
  }
  return s;
}

// Exact base-ten arithmetic for an explicitly unapproved working preview. The
// accepted project engine remains separate; these numbers create no reviews,
// mapping decisions, core calculation snapshots or issued reports.
type D = { n: bigint; scale: number };
function dec(s: string): D {
  if (!validDecimal(s)) throw new Error('Neveljavno decimalno število.');
  const [a, b = ''] = s.split('.');
  return { n: BigInt(a + b), scale: b.length };
}
const power = (n: number) => 10n ** BigInt(n);
function output(d: D): string {
  const sign = d.n < 0n ? '-' : '',
    digits = (d.n < 0n ? -d.n : d.n).toString().padStart(d.scale + 1, '0');
  const value = d.scale
    ? `${digits.slice(0, -d.scale)}.${digits.slice(-d.scale)}`.replace(/\.?0+$/u, '')
    : digits;
  return d.n === 0n ? '0' : sign + value;
}
export function sumDecimals(values: string[]): string {
  const ns = values.map(dec),
    scale = Math.max(0, ...ns.map((d) => d.scale));
  return output({ n: ns.reduce((a, d) => a + d.n * power(scale - d.scale), 0n), scale });
}
export function factorContribution(quantity: string, factor: string, amount: string): string {
  const q = dec(quantity),
    f = dec(factor),
    a = dec(amount);
  if (a.n <= 0n) throw new Error('Deklarirana količina mora biti pozitivna.');
  let numerator = q.n * f.n * power(a.scale),
    denominator = a.n * power(q.scale + f.scale);
  // Factors with a non-terminating quotient are deliberately not rounded into a
  // silently accepted value. Registry inputs here use 1 or 1000 declared units.
  let scale = 0;
  while (numerator % denominator !== 0n && scale < 24) {
    numerator *= 10n;
    scale++;
  }
  if (numerator % denominator !== 0n)
    throw new Error('Pretvorba potrebuje izrecno pravilo zaokroževanja.');
  return output({ n: numerator / denominator, scale });
}
export function candidateBlockers(c: QuarryCandidate, today: string): string[] {
  return [
    ...new Set([
      ...c.blockers,
      ...(!c.numericChecked ? ['Številka še ni preverjena v izvirniku.'] : []),
      ...(!c.pdf || !c.page ? ['Manjka pripeti PDF s stranjo dokazila.'] : []),
      ...(c.factor === null ? ['Manjka nedvoumen GWP-total za A1–A3.'] : []),
      ...(!c.method ? ['Metoda karakterizacije ni razrešena.'] : []),
      ...(!date(today) ||
      !date(c.validFrom) ||
      !date(c.validUntil) ||
      c.validFrom > today ||
      c.validUntil < today ||
      c.validFrom > c.validUntil
        ? ['Veljavnost EPD ni potrjena za datum pregleda.']
        : []),
      ...(!c.declaredAmount || !['kg', 't', 'm3', 'm2'].includes(c.declaredUnit)
        ? ['Deklarirana osnova ni podprta.']
        : []),
    ]),
  ];
}
export type StudyLine = {
  variantId: string;
  material: string;
  candidate?: QuarryCandidate;
  quantity: string | null;
  unit: string;
  total: string | null;
  rowCount: number;
  missingRows: number;
  pending: boolean;
  issues: string[];
};
export function studyLines(
  study: QuarryStudy,
  choices: Record<string, QuarryChoice>,
  reviewedOnly = false,
  today = new Date().toISOString().slice(0, 10),
): StudyLine[] {
  return study.variants.flatMap((v) =>
    study.materials
      .filter((m) => v.rows.some((r) => r.material === m.name))
      .map((m) => {
        const choice = choices[m.name],
          id = choice?.candidateId ?? m.suggestedId;
        const c = m.candidates.find((c) => c.id === id),
          rows = v.rows.filter((r) => r.material === m.name);
        const pending = choice?.decision !== 'accepted';
        const issues = c ? candidateBlockers(c, today) : ['Ni izbranega EPD-kandidata.'];
        if (choice?.decision === 'rejected') issues.push('Predlog je zavrnjen.');
        if (reviewedOnly && pending) issues.push('Povezava še čaka na ročni pregled.');
        const field =
          c?.declaredUnit === 'm3' ? 'volume' : c?.declaredUnit === 'm2' ? 'area' : 'mass';
        const known = rows.map((r) => r[field]).filter((q): q is string => q !== null);
        const missingRows = rows.length - known.length;
        if (missingRows) issues.push(`${missingRows} postavk nima količine v deklarirani enoti.`);
        const quantity = known.length ? sumDecimals(known) : null;
        let total: string | null = null;
        if (!issues.length && c && quantity !== null) {
          try {
            const amount =
              c.declaredUnit === 't'
                ? factorContribution(c.declaredAmount!, '1000', '1')
                : c.declaredAmount!;
            total = factorContribution(quantity, c.factor!, amount);
          } catch (e) {
            issues.push(e instanceof Error ? e.message : 'Pretvorba ni razrešena.');
          }
        }
        return {
          variantId: v.id,
          material: m.name,
          candidate: c,
          quantity,
          unit: c?.declaredUnit === 't' ? 'kg' : (c?.declaredUnit ?? ''),
          total,
          rowCount: rows.length,
          missingRows,
          pending,
          issues,
        };
      }),
  );
}
/** A comparison cut includes only materials present and numeric in EVERY
 * variant, using the same chosen EPD. Never rank unequal partial scopes. */
export function matchedStudyComparison(study: QuarryStudy, lines: StudyLine[]) {
  const common = study.materials.filter((m) =>
    study.variants.every((v) =>
      lines.some((l) => l.variantId === v.id && l.material === m.name && l.total !== null),
    ),
  );
  const groups = [
    ...new Set(common.map((m) => lines.find((l) => l.material === m.name)!.candidate!.method!)),
  ];
  return groups.map((method) => {
    const materials = common
      .filter((m) => lines.find((l) => l.material === m.name)!.candidate!.method === method)
      .map((m) => m.name);
    const totals = study.variants.map((v) => ({
      variantId: v.id,
      total: sumDecimals(
        lines
          .filter((l) => l.variantId === v.id && materials.includes(l.material))
          .map((l) => l.total!),
      ),
    }));
    return { method, materials, totals };
  });
}
