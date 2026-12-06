import { t, useLocale } from '../i18n';
import { useState } from 'react';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/client';
import { Button, ErrorNotice, Field, Notice, Panel, usePreparedIntent } from '../components/ui';
import { useDatasetRecords } from '../data';
import { hashRecord } from '../domain/canonical';
import { ref } from '../domain/inventory';
import { Link } from 'react-router';
import {
  absoluteAreaDefinition,
  hasProductionOverlap,
  lifecycleGroups,
  lifecycleLabels,
  requirementChoices,
  selectLifecycleModule,
} from '../domain/projectSetup';

export function ProjectInputSetup() {
  useLocale();
  return (
    <>
      <ApplicationRequirements />
      <AssessmentBoundary />
    </>
  );
}
export function ApplicationRequirements() {
  useLocale();
  const { project, etag, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient(),
    prepared = usePreparedIntent<Base.ResourceWriteRequest>();
  const [fields, setFields] = useState({
      property: '',
      namespace: '',
      revision: '',
      expected: '',
      reason: '',
      severity: 'hard' as Base.ApplicationRequirement['severity'],
      evidence: '',
    }),
    [open, setOpen] = useState(false),
    [technicalOpen, setTechnicalOpen] = useState(false);
  const current = useQuery({
    queryKey: ['applications', project.project_id],
    queryFn: async ({ signal }) => {
      try {
        const result = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'application_requirements' },
            signal,
          })
        ).data;
        return result.resource_type === 'application_requirements' ? result : null;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  const evidencePages = useDatasetRecords(project, 'evidence');
  const productPages = useDatasetRecords(project, 'product');
  const catalog = useQuery({
    queryKey: ['catalog', project.project_id],
    queryFn: async ({ signal }) => {
      try {
        const resource = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            signal,
          })
        ).data;
        return resource.resource_type === 'manual_catalog' ? resource : null;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  const evidence = [
    ...evidencePages.flatMap((p) => (p.data?.kind === 'evidence' ? p.data.items : [])),
    ...(catalog.data?.payload.evidence ?? []),
  ];
  const choices = requirementChoices(
    [
      ...(catalog.data?.payload.products ?? []),
      ...productPages.flatMap((p) => (p.data?.kind === 'product' ? p.data.items : [])),
    ],
    current.data?.payload ?? [],
  );
  const selectedChoice = choices.find(
    (c) =>
      c.property === fields.property &&
      c.namespace === fields.namespace &&
      c.revision === fields.revision,
  );
  const save = useMutation({
    mutationFn: async () => {
      if (!fields.property.trim() || !fields.namespace.trim() || !fields.revision.trim()) {
        setTechnicalOpen(true);
        throw new Error('Izberi lastnost iz proizvodov ali dopolni njeno definicijo pod Napredno.');
      }
      if (!evidence.some((item) => item.id === fields.evidence))
        throw new Error('Izberi dejansko dokazilo za aplikacijsko zahtevo.');
      const command = await prepared.prepare(
        { fields, project: project.content_hash, previous: current.data?.content_hash },
        async () => {
          const record = await hashRecord({
            id: crypto.randomUUID(),
            workspace_id: project.workspace_id,
            created_at: new Date().toISOString(),
            created_by: session.subject,
            version: '1',
            requirements: [
              {
                requirement_id: `requirement.${crypto.randomUUID()}`,
                property_id: fields.property,
                severity: fields.severity,
                comparator: 'eq' as const,
                expected: fields.expected,
                reference_conditions: [],
                evidence_ids: [fields.evidence],
                allowed_scaling: 'forbidden' as const,
                property_namespace: fields.namespace,
                property_revision: fields.revision,
              },
            ],
          });
          return {
            resource_type: 'application_requirements',
            previous_revision: current.data ? ref(current.data) : null,
            payload: [...(current.data?.payload ?? []), record],
            reason:
              fields.reason.trim() || `Projektna zahteva: ${fields.property} = ${fields.expected}.`,
          };
        },
      );
      return api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: 'application_requirements' },
        body: command.value,
        ifMatch: etag,
        idempotencyKey: command.key,
      });
    },
    onSuccess: async () => {
      prepared.reset();
      setOpen(false);
      await Promise.all([
        current.refetch(),
        refresh(),
        cache.invalidateQueries({ queryKey: ['support-context', project.project_id] }),
      ]);
    },
  });
  return (
    <Panel className="project-requirements">
      <div className="panel-heading">
        <div>
          <h2>{t('Zahteve za materiale')}</h2>
          <p>
            {current.data
              ? t('Shranjeni nabori zahtev: {0}.', { 0: current.data.payload.length })
              : t('Določi, kaj morajo materiali izpolnjevati, da jih lahko povežemo s popisom.')}
          </p>
        </div>
        <Button
          variant="outline"
          disabled={project.status !== 'active' || current.isPending || !!current.error || !profile}
          onClick={() => setOpen(!open)}
        >
          {open ? t('Zapri vnos') : t('Dodaj nabor zahtev')}
        </Button>
      </div>
      <ErrorNotice error={current.error} />
      {open && (
        <form
          className="form-grid"
          onSubmit={(e) => {
            e.preventDefault();
            save.mutate();
          }}
        >
          <Field
            label={t('Kaj mora material izpolnjevati?')}
            name="requirement-choice"
            hint={t(
              'Izberi lastnost iz dodanih proizvodov. Zahtevano vrednost prepiši iz projektne dokumentacije.',
            )}
          >
            <select
              id="requirement-choice"
              required
              value={selectedChoice?.key ?? (fields.property || technicalOpen ? 'custom' : '')}
              onChange={(e) => {
                const choice = choices.find((c) => c.key === e.target.value);
                if (choice)
                  setFields({
                    ...fields,
                    property: choice.property,
                    namespace: choice.namespace,
                    revision: choice.revision,
                  });
                else {
                  setFields({ ...fields, property: '', namespace: '', revision: '' });
                  setTechnicalOpen(e.target.value === 'custom');
                }
              }}
            >
              <option value="">{t('Izberi lastnost')}</option>
              {choices.map((c) => (
                <option key={c.key} value={c.key}>
                  {t(c.label)}
                </option>
              ))}
              <option value="custom">{t('Druga lastnost — vnos pod Napredno')}</option>
            </select>
          </Field>
          <Field label={t('Zahtevana vrednost')} name="requirement-expected">
            <input
              id="requirement-expected"
              required
              value={fields.expected}
              onChange={(e) => setFields({ ...fields, expected: e.target.value })}
            />
          </Field>
          <Field label={t('Pomembnost')} name="requirement-severity">
            <select
              id="requirement-severity"
              value={fields.severity}
              onChange={(e) =>
                setFields({ ...fields, severity: e.target.value as typeof fields.severity })
              }
            >
              <option value="hard">{t('Obvezna zahteva')}</option>
              <option value="preferred">{t('Prednostna lastnost')}</option>
            </select>
          </Field>
          <Field label={t('Dokazilo projektne zahteve')} name="requirement-evidence">
            <select
              id="requirement-evidence"
              required
              value={fields.evidence}
              onChange={(e) => setFields({ ...fields, evidence: e.target.value })}
            >
              <option value="">{t('Izberi dokument z zahtevo')}</option>
              {evidence.map((item) => (
                <option key={item.id} value={item.id} title={item.content_hash}>
                  {item.supported_claim}
                </option>
              ))}
            </select>
          </Field>
          {!evidence.length && (
            <div className="full-width">
              <Notice>
                {t('Najprej dodaj dokument z zahtevo v pogledu')}{' '}
                <Link to="../sources">{t('Viri in dokazila')}</Link>.
              </Notice>
            </div>
          )}
          {!choices.length && (
            <p className="muted full-width">
              {t(
                'Lastnosti se pojavijo po dodajanju proizvodov. Lastnost iz drugega dokumenta lahko vneseš pod Napredno.',
              )}
            </p>
          )}
          <ErrorNotice
            error={
              catalog.error ??
              evidencePages.find((p) => p.error)?.error ??
              productPages.find((p) => p.error)?.error
            }
          />
          {productPages.some((p) => p.data?.next_cursor) && (
            <Button
              type="button"
              variant="outline"
              onClick={() => void Promise.allSettled(productPages.map((p) => p.loadNext()))}
            >
              {t('Naloži lastnosti naslednjih proizvodov')}
            </Button>
          )}
          {evidencePages.some((p) => p.data?.next_cursor) && (
            <Button
              type="button"
              variant="outline"
              onClick={() => void Promise.allSettled(evidencePages.map((p) => p.loadNext()))}
            >
              {t('Naloži naslednja dokazila')}
            </Button>
          )}
          <details
            className="technical full-width"
            open={technicalOpen}
            onToggle={(e) => setTechnicalOpen(e.currentTarget.open)}
          >
            <summary>{t('Napredno: definicija lastnosti in sledljivost')}</summary>
            <p className="muted">
              {t(
                'Pri izbiri obstoječe lastnosti se oznake ohranijo iz njenega vira. Spremeni jih le pri ročnem vnosu druge definicije.',
              )}
            </p>
            <div className="form-grid">
              <Field label={t('Lastnost za preverjanje')} name="requirement-property">
                <input
                  id="requirement-property"
                  value={fields.property}
                  onChange={(e) => setFields({ ...fields, property: e.target.value })}
                />
              </Field>
              <Field label={t('Imenski prostor lastnosti')} name="requirement-namespace">
                <input
                  id="requirement-namespace"
                  value={fields.namespace}
                  onChange={(e) => setFields({ ...fields, namespace: e.target.value })}
                />
              </Field>
              <Field label={t('Izdaja definicije lastnosti')} name="requirement-revision">
                <input
                  id="requirement-revision"
                  value={fields.revision}
                  onChange={(e) => setFields({ ...fields, revision: e.target.value })}
                />
              </Field>
              <Field
                label={t('Razlog in izvor projektne zahteve')}
                name="requirement-reason"
                hint={t('Neobvezno. Brez dodatnega pojasnila se zapiše izbrana zahteva.')}
              >
                <input
                  id="requirement-reason"
                  value={fields.reason}
                  onChange={(e) => setFields({ ...fields, reason: e.target.value })}
                />
              </Field>
            </div>
            <p className="muted">
              {t(
                'Številčne zahteve z enotami in pogoji so v razdelku Napredni strukturirani vhodi obsega in zahtev.',
              )}
            </p>
          </details>
          <div className="full-width">
            <ErrorNotice error={save.error} />
            <Button disabled={save.isPending || !evidence.length}>
              {t('Shrani nabor zahtev')}
            </Button>
          </div>
        </form>
      )}
      {save.isSuccess && (
        <p role="status">{t('Nov nabor zahtev je shranjen. Izberi ga pri količinskem uvozu.')}</p>
      )}
    </Panel>
  );
}
export function LifecycleModulePicker({
  modules,
  selected,
  onChange,
}: {
  modules: readonly { module_id: string; label: string }[];
  selected: readonly string[];
  onChange: (ids: string[]) => void;
}) {
  useLocale();
  const known = new Set(lifecycleGroups.flatMap((group) => group.ids));
  const unknown = modules.filter((module) => !known.has(module.module_id));
  function checkbox(module: { module_id: string; label: string }) {
    return (
      <label className="check-label" key={module.module_id}>
        <input
          type="checkbox"
          checked={selected.includes(module.module_id)}
          onChange={(e) =>
            onChange(selectLifecycleModule(selected, module.module_id, e.target.checked))
          }
        />
        <span>
          {t(lifecycleLabels[module.module_id] ?? module.label)}{' '}
          <small className="muted">({module.module_id})</small>
        </span>
      </label>
    );
  }
  return (
    <div className="lifecycle-picker">
      {lifecycleGroups.map((group) => {
        const available = modules.filter((m) => group.ids.includes(m.module_id));
        if (!available.length) return null;
        const detailed = available.filter((m) => ['A1', 'A2', 'A3'].includes(m.module_id));
        const aggregate = available.some((m) => m.module_id === 'A1-A3');
        return (
          <fieldset className="lifecycle-stage" key={group.title}>
            <legend>{t(group.title)}</legend>
            {available
              .filter((m) => !aggregate || !['A1', 'A2', 'A3'].includes(m.module_id))
              .map(checkbox)}
            {aggregate && detailed.length > 0 && (
              <details
                className="technical"
                open={detailed.some((m) => selected.includes(m.module_id)) || undefined}
              >
                <summary>{t('Napredno: posamezne faze proizvodnje')}</summary>
                <p className="muted">
                  {t(
                    'Izberi skupni A1–A3 ali posamezne faze. Izbor ene možnosti odstrani prekrivajočo se možnost.',
                  )}
                </p>
                {detailed.map(checkbox)}
              </details>
            )}
            {group.ids.includes('D') && (
              <p className="muted">{t('Ti učinki se poročajo ločeno.')}</p>
            )}
          </fieldset>
        );
      })}
      {unknown.length > 0 && (
        <details className="technical full-width">
          <summary>{t('Napredno: dodatne faze metodologije')}</summary>
          {unknown.map(checkbox)}
        </details>
      )}
      {hasProductionOverlap(selected) && (
        <Notice tone="warning">
          {t(
            'Izbrani obseg vsebuje skupni A1–A3 in njegove posamezne dele. Pred shranjevanjem izberi eno možnost.',
          )}
        </Notice>
      )}
    </div>
  );
}

export function AssessmentBoundary() {
  useLocale();
  const { project, etag, profile, refresh, initialModuleRefs } = useProject(),
    { api, session } = useApp(),
    prepared = usePreparedIntent<Base.ResourceWriteRequest>(),
    materialPages = useDatasetRecords(project, 'material_use');
  const [open, setOpen] = useState(false),
    [scopeIds, setScopeIds] = useState<string[]>([]),
    [moduleIds, setModuleIds] = useState<string[]>([]),
    [area, setArea] = useState(''),
    [reason, setReason] = useState(''),
    [base, setBase] = useState<{
      etag: string;
      resource: Extract<Base.RevisionedResource, { resource_type: 'assessment_scope' }> | null;
    } | null>(null);
  const current = useQuery({
    queryKey: ['resource-edit', project.project_id, 'assessment_scope'],
    queryFn: async ({ signal }) => {
      try {
        const result = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'assessment_scope' },
            signal,
          })
        ).data;
        return result.resource_type === 'assessment_scope' ? result : null;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  const materials = materialPages.flatMap((p) =>
      p.data?.kind === 'material_use' ? p.data.items : [],
    ),
    scopes = [...new Set(materials.map((m) => m.physical_scope_id))];
  const scopeLabels = new Map(
    scopes.map((id, index) => {
      const paths = [
        ...new Set(
          materials
            .filter((m) => m.physical_scope_id === id)
            .map((m) => m.assembly_path.join(' / '))
            .filter(Boolean),
        ),
      ];
      return [id, paths.join(', ') || `Sklop ${index + 1}`];
    }),
  );
  const save = useMutation({
    mutationFn: async () => {
      if (!base || !profile) throw new Error('Najprej odpri trenutni obseg.');
      if (!scopeIds.length || !moduleIds.length || hasProductionOverlap(moduleIds))
        throw new Error('Izberi dele stavbe in faze brez podvojenega obsega A1–A3.');
      const command = await prepared.prepare(
        {
          scopeIds,
          moduleIds,
          area: area.trim() ? area : absoluteAreaDefinition,
          reason,
          previous: base.resource?.content_hash,
          etag: base.etag,
        },
        async () => {
          const payload = await hashRecord({
            id: crypto.randomUUID(),
            workspace_id: project.workspace_id,
            created_at: new Date().toISOString(),
            created_by: session.subject,
            project_id: project.project_id,
            included_scope_ids: scopeIds,
            excluded_scopes: base.resource?.payload.excluded_scopes ?? [],
            module_refs: moduleIds.map((module_id) => ({
              registry_revision_id: profile.module_registry.id,
              module_id,
            })),
            functional_equivalent: project.functional_equivalent,
            area_definition: area.trim() ? area : absoluteAreaDefinition,
            ...(base.resource?.payload.area_definition === area &&
            base.resource.payload.area_quantity_observation_id
              ? { area_quantity_observation_id: base.resource.payload.area_quantity_observation_id }
              : {}),
          });
          return {
            resource_type: 'assessment_scope',
            previous_revision: base.resource ? ref(base.resource) : null,
            payload,
            reason: reason.trim() || 'Ročno izbran obseg ocene v obrazcu projekta.',
          };
        },
      );
      return api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: 'assessment_scope' },
        body: command.value,
        ifMatch: base.etag,
        idempotencyKey: command.key,
      });
    },
    onSuccess: () => {
      prepared.reset();
      setOpen(false);
      void current.refetch();
      void refresh();
    },
  });
  return (
    <Panel className="project-boundary">
      <div className="panel-heading">
        <div>
          <h2>{t('Kaj vključuje izračun?')}</h2>
          <p>
            {current.data
              ? t('Preglej vključene dele stavbe in faze življenjskega cikla.')
              : t('Izberi dele stavbe in faze, ki jih želiš oceniti.')}
          </p>
        </div>
        <Button
          variant="outline"
          disabled={current.isPending || !!current.error || project.status !== 'active'}
          onClick={() => {
            setBase({ etag, resource: current.data ?? null });
            setScopeIds([...(current.data?.payload.included_scope_ids ?? [])]);
            setModuleIds(
              current.data?.payload.module_refs.map((m) => m.module_id) ??
                initialModuleRefs?.map((m) => m.module_id) ??
                [],
            );
            setArea(current.data?.payload.area_definition ?? '');
            setOpen(!open);
          }}
        >
          {open ? t('Zapri urejanje') : t('Določi obseg')}
        </Button>
      </div>
      <ErrorNotice error={current.error ?? materialPages.find((q) => q.error)?.error} />
      {open && (
        <form
          onSubmit={(e) => {
            e.preventDefault();
            save.mutate();
          }}
        >
          <fieldset className="check-group">
            <legend>{t('Kateri deli stavbe?')}</legend>
            {scopes.map((id) => (
              <label className="check-label" key={id}>
                <input
                  type="checkbox"
                  checked={scopeIds.includes(id)}
                  onChange={(e) =>
                    setScopeIds(
                      e.target.checked ? [...scopeIds, id] : scopeIds.filter((s) => s !== id),
                    )
                  }
                />
                <span>
                  {scopeLabels.get(id)}{' '}
                  <small className="muted">
                    {t('(postavke: ')}
                    {materials.filter((m) => m.physical_scope_id === id).length})
                  </small>
                </span>
              </label>
            ))}
            {!scopes.length && (
              <p className="muted">
                {t('Deli stavbe se pojavijo po sprejemu popisa.')}{' '}
                <Link to="../inventory">{t('Dodaj popis')}</Link>.
              </p>
            )}
            {materialPages.some((q) => q.data?.next_cursor) && (
              <Button
                type="button"
                variant="outline"
                onClick={() => {
                  void Promise.allSettled(materialPages.map((q) => q.loadNext()));
                }}
              >
                {t('Naloži naslednje fizične obsege')}
              </Button>
            )}
          </fieldset>
          <h3>{t('Katere faze življenjskega cikla?')}</h3>
          <p className="muted">
            {t(
              'Označi le faze, ki jih želiš vključiti. Podatke zanje bomo preverili pred izračunom.',
            )}
          </p>
          <LifecycleModulePicker
            modules={profile?.module_registry.modules ?? []}
            selected={moduleIds}
            onChange={setModuleIds}
          />
          <p className="muted">{t('Osnovni rezultat je skupni odtis v kg CO₂e.')}</p>
          <details className="technical">
            <summary>{t('Napredno: površina in zapis odločitve')}</summary>
            <Field
              label={t('Katera površina je osnova za rezultat na m²?')}
              name="boundary-area"
              hint={t(
                'Pusti prazno za skupni rezultat v kg CO₂e. Rezultat na m² potrebuje opredeljeno površino in potrjeno količino.',
              )}
            >
              <textarea id="boundary-area" value={area} onChange={(e) => setArea(e.target.value)} />
            </Field>
            <Field
              label={t('Razlog obsega')}
              name="boundary-reason"
              hint={t('Neobvezno pojasnilo izbire za poznejši pregled.')}
            >
              <input
                id="boundary-reason"
                value={reason}
                onChange={(e) => setReason(e.target.value)}
              />
            </Field>
            {scopes.length > 0 && (
              <>
                <h3>{t('Tehnične oznake sklopov')}</h3>
                <ul className="scope-identifiers">
                  {scopes.map((id) => (
                    <li key={id}>
                      {scopeLabels.get(id)}: <code>{id}</code>
                    </li>
                  ))}
                </ul>
              </>
            )}
          </details>
          <ErrorNotice error={save.error} />
          <Button
            disabled={
              !scopeIds.length ||
              !moduleIds.length ||
              hasProductionOverlap(moduleIds) ||
              save.isPending
            }
          >
            {t('Shrani pregledani obseg')}
          </Button>
        </form>
      )}
    </Panel>
  );
}
