const sets = new Set([
  'evidence_ids',
  'covered_module_ids',
  'atomic_module_ids',
  'factor_observation_ids',
  'allowed_indicators',
  'element_scope_rule_ids',
]);
const entities = new Set([
  'quantity_observations',
  'factor_observations',
  'conversions',
  'mapping_decisions',
  'evidence',
  'product_revisions',
  'material_uses',
  'application_requirements',
  'lifecycle_events',
  'physical_flows',
  'review_decisions',
  'declaration_revisions',
  'transport_plans',
  'energy_inputs',
  'water_inputs',
  'modules',
  'units',
  'rules',
  'report_sets',
  'lines',
  'mapping_rules',
  'quantity_selections',
  'biogenic_stock_records',
  'dataset_manifests',
  'resource_revisions',
]);
const keys = ['stable_line_key', 'id', 'module_id', 'unit_id', 'rule_id', 'report_set_id'];
const encoder = new TextEncoder();
function compare(a: string, b: string): number {
  const x = encoder.encode(a),
    y = encoder.encode(b);
  for (let i = 0; i < Math.min(x.length, y.length); i++) if (x[i] !== y[i]) return x[i] - y[i];
  return x.length - y.length;
}
function object(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}
function plain(value: unknown): string {
  if (Array.isArray(value)) return `[${value.map(plain).join(',')}]`;
  if (object(value))
    return `{${Object.keys(value)
      .sort(compare)
      .map((k) => `${JSON.stringify(k)}:${plain(value[k])}`)
      .join(',')}}`;
  if (typeof value === 'number' && (!Number.isSafeInteger(value) || Object.is(value, -0)))
    throw new Error('CANONICAL_INTEGER_REQUIRED');
  if (value === undefined) throw new Error('CANONICAL_VALUE_REQUIRED');
  return JSON.stringify(value);
}
export function canonicalBase(value: unknown, member = ''): string {
  if (Array.isArray(value)) {
    let rows = value.map((x) => ({ value: x, encoded: canonicalBase(x) }));
    if (sets.has(member)) rows = rows.sort((a, b) => compare(plain(a.value), plain(b.value)));
    else if (entities.has(member))
      rows = rows.sort((a, b) => {
        const key = (x: unknown) =>
          object(x) ? String(x[keys.find((k) => k in x) ?? ''] ?? plain(x)) : plain(x);
        return compare(key(a.value), key(b.value));
      });
    return `[${rows.map((x) => x.encoded).join(',')}]`;
  }
  if (object(value))
    return `{${Object.keys(value)
      .sort(compare)
      .map((k) => `${JSON.stringify(k)}:${canonicalBase(value[k], k)}`)
      .join(',')}}`;
  return plain(value);
}
export async function sha256(input: string | ArrayBuffer): Promise<string> {
  const digest = await crypto.subtle.digest(
    'SHA-256',
    typeof input === 'string' ? encoder.encode(input) : input,
  );
  return Array.from(new Uint8Array(digest), (x) => x.toString(16).padStart(2, '0')).join('');
}
export const canonicalJson = (value: unknown): string => plain(value);
/** Frozen QI v2 preserves every array position and excludes only the named root member. */
export async function quantityHash(value: object, exclude?: string): Promise<string> {
  const body = exclude
    ? Object.fromEntries(Object.entries(value).filter(([key]) => key !== exclude))
    : value;
  return sha256(plain({ canonicalization_version: 'quantity-import-canonical-v2', value: body }));
}
export async function hashRecord<T extends object>(
  value: T,
): Promise<T & { readonly content_hash: string }> {
  const preimage = Object.fromEntries(
    Object.entries(value).filter(([key]) => key !== 'content_hash'),
  );
  return { ...value, content_hash: await sha256(canonicalBase(preimage)) };
}
const wholeLifeSets = new Set([
  'required_resource_types',
  'active_routes',
  'base_line_keys',
  'aligned_coverage_keys',
  'omitted_baseline_keys',
  'omitted_alternative_keys',
  'included_process_ids',
  'covered_epd_processes',
  'report_set_ids',
  'applicable_carrier_ids',
  'permitted_energy_bases',
]);
const wholeLifeEntities = new Set([
  'contexts',
  'areas',
  'factors',
  'conversions',
  'construction_activities',
  'models',
  'buildings',
  'zones',
  'envelope',
  'use_schedules',
  'climate',
  'systems',
  'equipment',
  'refrigerant_inventories',
  'refrigerant_movements',
  'demands',
  'delivered',
  'intensities',
  'demand_conversions',
  'energy_balances',
  'water_inputs',
  'events',
  'declared_aggregations',
  'treatment_flows',
  'shipments',
  'legs',
  'reviews',
  'rules',
  'resource_revision_refs',
  'resource_revisions',
  'units',
  'process_owners',
  'required_coverage',
  'report_sets',
  'carriers',
  'energy_source_allocations',
  'module_mappings',
  'branches',
]);
export function canonicalWholeLife(value: unknown, member = ''): string {
  if (Array.isArray(value)) {
    let rows = value.map((x) => ({ value: x, encoded: canonicalWholeLife(x) }));
    if (wholeLifeSets.has(member))
      rows = rows.sort((a, b) => compare(plain(a.value), plain(b.value)));
    else if (member === 'base_support_refs')
      rows = rows.sort((a, b) => {
        const x = a.value as { definition: string; revision: { id: string } },
          y = b.value as { definition: string; revision: { id: string } };
        return compare(x.definition, y.definition) || compare(x.revision.id, y.revision.id);
      });
    else if (wholeLifeEntities.has(member))
      rows = rows.sort((a, b) => {
        const key = (x: unknown) =>
          object(x)
            ? [
                String(x.resource_type ?? ''),
                String(
                  x.id ?? x.coverage_key ?? x.unit_id ?? x.report_set_id ?? x.carrier_id ?? '',
                ),
              ]
            : ['', ''];
        const x = key(a.value),
          y = key(b.value);
        return compare(x[0], y[0]) || compare(x[1], y[1]);
      });
    return `[${rows.map((x) => x.encoded).join(',')}]`;
  }
  if (object(value))
    return `{${Object.keys(value)
      .sort(compare)
      .map((k) => `${JSON.stringify(k)}:${canonicalWholeLife(value[k], k)}`)
      .join(',')}}`;
  return plain(value);
}
export async function wholeLifeStateHash(value: unknown): Promise<string> {
  if (!object(value)) throw new Error('STATE_OBJECT_REQUIRED');
  return sha256(
    canonicalWholeLife(
      Object.fromEntries(Object.entries(value).filter(([key]) => key !== 'state_hash')),
    ),
  );
}
export async function wholeLifeRecordHash(value: object): Promise<string> {
  if (!object(value)) throw new Error('RECORD_OBJECT_REQUIRED');
  return sha256(
    canonicalWholeLife(
      Object.fromEntries(Object.entries(value).filter(([key]) => key !== 'content_hash')),
    ),
  );
}
export function downloadBlob(blob: Blob, filename: string): void {
  const url = URL.createObjectURL(blob),
    anchor = document.createElement('a');
  anchor.href = url;
  anchor.download = filename;
  anchor.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}
