import { t, useLocale } from '../i18n';
import { useId } from 'react';
import schemas from '../api/form-schemas.json';
import { Button, Field } from './ui';

export type Family = 'base' | 'whole_life' | 'quantity';
export type Schema = {
  $ref?: string;
  type?: string | string[];
  properties?: Record<string, Schema>;
  required?: string[];
  items?: Schema;
  oneOf?: Schema[];
  anyOf?: Schema[];
  allOf?: Schema[];
  enum?: unknown[];
  const?: unknown;
  minItems?: number;
  minLength?: number;
  maxLength?: number;
  minimum?: number;
  maximum?: number;
  pattern?: string;
  description?: string;
  title?: string;
  format?: string;
  additionalProperties?: boolean | Schema;
};
type Scoped = { schema: Schema; family: Family };
const definitions = schemas as unknown as Record<Family, { $defs: Record<string, Schema> }>;
export function resolveSchema(schema: Schema, family: Family): Scoped {
  if (!schema.$ref) return { schema, family };
  const resolvedFamily = schema.$ref.includes('../../schemas/domain.schema.json') ? 'base' : family;
  const definition = schema.$ref.split('/').at(-1)!;
  return resolveSchema(definitions[resolvedFamily].$defs[definition] ?? {}, resolvedFamily);
}
export function definitionSchema(family: Family, definition: string): Schema {
  return definitions[family].$defs[definition] ?? {};
}
const labels: Record<string, string> = {
  assessment_scope: 'Obseg ocene',
  application_requirements: 'Aplikacijske zahteve',
  quantity_selections: 'Izbira količin',
  manual_catalog: 'Katalog',
  name: 'Ime',
  value: 'Vrednost',
  unit: 'Enota',
  unit_id: 'Enota',
  quantity: 'Količina',
  reason: 'Razlog',
  description: 'Opis',
  products: 'Proizvodi',
  declarations: 'Deklaracije',
  impacts: 'Vplivi',
  evidence: 'Dokazila',
  source_text: 'Besedilo vira',
  supported_claim: 'Podprta trditev',
  events: 'Dogodki',
  service_lives: 'Življenjske dobe',
  end_of_life_routes: 'Poti po koncu uporabe',
  transport_plan: 'Prevoz',
  legs: 'Etape',
  included_scope_ids: 'Vključeni fizični obsegi',
  excluded_scopes: 'Izključitve',
  module_refs: 'Vključeni moduli',
  functional_equivalent: 'Funkcionalni ekvivalent',
  area_definition: 'Definicija površine',
  contexts: 'Konteksti stavbe',
  areas: 'Površine',
  factors: 'Faktorji',
  conversions: 'Fizične pretvorbe',
  construction_activities: 'Gradbene aktivnosti',
  models: 'Operativni modeli',
  buildings: 'Stavbe',
  zones: 'Cone',
  envelope: 'Ovoj',
  use_schedules: 'Urniki uporabe',
  climate: 'Podnebni podatki',
  systems: 'Sistemi',
  equipment: 'Oprema',
  refrigerant_inventories: 'Zaloge hladiv',
  refrigerant_movements: 'Premiki hladiv',
  demands: 'Koristna potreba',
  delivered: 'Končna energija',
  intensities: 'Intenzivnosti',
  energy_balances: 'Energetske bilance',
  demand_conversions: 'Pretvorbe potrebe',
  water_inputs: 'Voda',
  treatment_flows: 'Tokovi obdelave',
  shipments: 'Pošiljke',
  rules: 'Pravila povezav',
  requirements: 'Zahteve',
  property_id: 'Lastnost',
  property_namespace: 'Imenski prostor lastnosti',
  property_revision: 'Izdaja lastnosti',
  comparator: 'Primerjava',
  expected: 'Zahtevana vrednost',
  severity: 'Pomembnost',
  observations: 'Opazovanja količin',
  selections: 'Pregledane izbire',
  raw_value: 'Izvorna vrednost',
  raw_unit: 'Izvorna enota',
  measurement_basis: 'Količinska osnova',
};
export function fieldLabel(key: string): string {
  return t(labels[key] ?? key.replaceAll('_', ' '));
}
export interface SeedContext {
  workspaceId: string;
  projectId: string;
  actor: string;
}
export function seed(schema: Schema, family: Family, context?: SeedContext, depth = 0): unknown {
  const scoped = resolveSchema(schema, family);
  schema = scoped.schema;
  family = scoped.family;
  if (schema.const !== undefined) return schema.const;
  if (depth > 12) return undefined;
  if (schema.oneOf || schema.anyOf)
    return seed((schema.oneOf ?? schema.anyOf)![0], family, context, depth + 1);
  if (schema.type === 'array') return [];
  if (schema.type === 'object' || schema.properties) {
    const record: Record<string, unknown> = {};
    for (const key of schema.required ?? []) {
      const s = schema.properties?.[key];
      if (!s) continue;
      if (key === 'id')
        record[key] =
          schema.properties?.workspace_id || Object.keys(schema.properties ?? {}).length > 2
            ? crypto.randomUUID()
            : '';
      else if (key === 'workspace_id' && context) record[key] = context.workspaceId;
      else if (key === 'project_id' && context) record[key] = context.projectId;
      else if (key === 'created_at') record[key] = new Date().toISOString();
      else if (key === 'created_by' && context) record[key] = context.actor;
      else record[key] = seed(s, family, context, depth + 1);
    }
    return record;
  }
  if (schema.type === 'null') return null;
  if (schema.type === 'boolean') return false;
  if (schema.type === 'integer') return schema.minimum ?? 0;
  return '';
}
function variantIndex(options: Schema[], value: unknown, family: Family): number {
  const found = options.findIndex((option) => {
    const { schema } = resolveSchema(option, family);
    if (schema.const !== undefined) return schema.const === value;
    if (schema.type === 'null') return value === null;
    if (schema.type === 'string') return typeof value === 'string';
    if (schema.type === 'boolean') return typeof value === 'boolean';
    if (schema.type === 'array') return Array.isArray(value);
    if (schema.properties && value && typeof value === 'object') {
      return Object.entries(schema.properties).every(
        ([k, s]) => s.const === undefined || (value as Record<string, unknown>)[k] === s.const,
      );
    }
    return false;
  });
  return Math.max(0, found);
}
export function SchemaFields({
  schema: original,
  family: originalFamily,
  value,
  onChange,
  label,
  context,
  depth = 0,
}: {
  schema: Schema;
  family: Family;
  value: unknown;
  onChange(value: unknown): void;
  label: string;
  context?: SeedContext;
  depth?: number;
}) {
  useLocale();
  const id = useId(),
    { schema, family } = resolveSchema(original, originalFamily);
  if (depth > 14) return <p>{t('Vhod je preglobok za obrazec. Uporabi preverjen uvoz.')}</p>;
  if (schema.const !== undefined)
    return (
      <div className="fixed-value">
        <span>{t(label)}</span>
        <code>{String(schema.const)}</code>
      </div>
    );
  const variants = schema.oneOf ?? schema.anyOf;
  if (variants) {
    const selected = variantIndex(variants, value, family);
    const variantLabel = (s: Schema, i: number) => {
      const resolved = resolveSchema(s, family).schema;
      return (
        resolved.title ??
        (Object.values(resolved.properties ?? {}).find((p) => typeof p.const === 'string')
          ?.const as string) ??
        (resolved.type === 'null' ? 'Ni podatka / ni relevantno' : `${label} · ${i + 1}`)
      );
    };
    return (
      <fieldset className="schema-group">
        <legend>{t(label)}</legend>
        <label htmlFor={`${id}-variant`}>{t('Vrsta vnosa')}</label>
        <select
          id={`${id}-variant`}
          value={selected}
          onChange={(e) => onChange(seed(variants[Number(e.target.value)], family, context))}
        >
          {variants.map((s, i) => (
            <option key={i} value={i}>
              {t(variantLabel(s, i))}
            </option>
          ))}
        </select>
        <SchemaFields
          schema={variants[selected]}
          family={family}
          value={value}
          onChange={onChange}
          label={t(label)}
          context={context}
          depth={depth + 1}
        />
      </fieldset>
    );
  }
  if (schema.type === 'null') return <p className="muted">{t('Ni podatka.')}</p>;
  if (schema.type === 'array') {
    const values = Array.isArray(value) ? value : [];
    return (
      <fieldset className="schema-group">
        <legend>
          {t(label)} <span className="muted">({values.length})</span>
        </legend>
        {values.map((v, i) => (
          <div className="schema-array-item" key={i}>
            <SchemaFields
              schema={schema.items ?? {}}
              family={family}
              value={v}
              onChange={(next) =>
                onChange(values.map((existing, j) => (i === j ? next : existing)))
              }
              label={`${label} ${i + 1}`}
              context={context}
              depth={depth + 1}
            />
            <Button
              type="button"
              variant="quiet"
              onClick={() => onChange(values.filter((_, j) => j !== i))}
            >
              {t('Odstrani ')}
              {label.toLowerCase()} {i + 1}
            </Button>
          </div>
        ))}
        <Button
          type="button"
          variant="outline"
          onClick={() => onChange([...values, seed(schema.items ?? {}, family, context)])}
        >
          {t('Dodaj: ')}
          {label.toLowerCase()}
        </Button>
      </fieldset>
    );
  }
  if (schema.type === 'object' || schema.properties) {
    const record =
      value && typeof value === 'object' && !Array.isArray(value)
        ? (value as Record<string, unknown>)
        : {};
    const metadata =
      schema.properties?.workspace_id || schema.properties?.created_at
        ? ['id', 'workspace_id', 'project_id', 'created_at', 'created_by', 'content_hash']
        : [];
    return (
      <fieldset className="schema-group">
        <legend>{t(label)}</legend>
        {Object.entries(schema.properties ?? {})
          .filter(([k]) => !metadata.includes(k))
          .map(([key, s]) => {
            const required = schema.required?.includes(key),
              enabled = record[key] !== undefined;
            return (
              <div key={key}>
                {!required && (
                  <label className="check-label">
                    <input
                      type="checkbox"
                      checked={enabled}
                      onChange={(e) => {
                        const next = { ...record };
                        if (e.target.checked) next[key] = seed(s, family, context);
                        else delete next[key];
                        onChange(next);
                      }}
                    />
                    {t('Vključi: ')}
                    {fieldLabel(key)}
                  </label>
                )}
                {(required || enabled) && (
                  <SchemaFields
                    schema={s}
                    family={family}
                    value={record[key]}
                    onChange={(next) => onChange({ ...record, [key]: next })}
                    label={fieldLabel(key)}
                    context={context}
                    depth={depth + 1}
                  />
                )}
              </div>
            );
          })}
        <details className="technical">
          <summary>{t('Identiteta zapisa')}</summary>
          {metadata
            .filter((k) => k in record)
            .map((k) => (
              <div key={k}>
                <small>
                  {k}: {k === 'content_hash' ? t('izračun ob oddaji') : String(record[k])}
                </small>
              </div>
            ))}
        </details>
      </fieldset>
    );
  }
  if (schema.enum)
    return (
      <Field label={t(label)} name={id}>
        <select
          id={id}
          value={value === null ? '__null' : String(value ?? '')}
          onChange={(e) => onChange(e.target.value === '__null' ? null : e.target.value)}
        >
          <option value="">{t('Izberi')}</option>
          {schema.enum.map((v, i) => (
            <option value={v === null ? '__null' : String(v)} key={i}>
              {String(v ?? 'Ni podatka')}
            </option>
          ))}
        </select>
      </Field>
    );
  if (schema.type === 'boolean')
    return (
      <label className="check-label">
        <input
          type="checkbox"
          checked={value === true}
          onChange={(e) => onChange(e.target.checked)}
        />
        {t(label)}
      </label>
    );
  return (
    <Field label={t(label)} name={id} hint={schema.description}>
      <input
        id={id}
        type={schema.type === 'integer' ? 'number' : schema.format === 'date' ? 'date' : 'text'}
        value={String(value ?? '')}
        min={schema.minimum}
        max={schema.maximum}
        maxLength={schema.maxLength}
        onChange={(e) =>
          onChange(
            schema.type === 'integer'
              ? e.target.value === ''
                ? ''
                : Number(e.target.value)
              : e.target.value,
          )
        }
      />
    </Field>
  );
}
