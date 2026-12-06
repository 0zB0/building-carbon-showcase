import { t, useLocale } from '../i18n';
import { useState } from 'react';
import { useSearchParams } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, EpdRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/errors';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  State,
  useIntentKey,
  usePreparedIntent,
} from '../components/ui';
import { buildEpdContextInput, epdNormalizationRequest } from '../domain/epdContext';
import type { EpdMetadataDraft } from '../domain/epdContext';

const emptyBinding = (): EpdRt.ImpactBinding => ({
  source_method: '',
  source_method_version: '',
  source_indicator: '',
  source_unit: '',
  method_revision_id: '',
  indicator_id: '',
  numerator_unit_id: '',
  modules: [{ source_module: '', target_module_id: '' }],
});
type ConditionDraft = {
  property: string;
  namespace: string;
  revision: string;
  operator: 'eq' | 'gte' | 'lte';
  value: string;
  unit: string;
};
type Props = { artifacts: readonly Base.DatasetArtifactRef[]; evidence: readonly Base.Evidence[] };

export function EpdContexts({ artifacts, evidence }: Props) {
  useLocale();
  const { project, profile, etag } = useProject(),
    { api, session } = useApp(),
    client = useQueryClient(),
    [search, setSearch] = useSearchParams(),
    prepared = usePreparedIntent<EpdRt.ContextInput>();
  const selectedId = search.get('epd_context');
  const key = ['epd-contexts', project.project_id];
  const contexts = useQuery({
    queryKey: key,
    queryFn: async ({ signal }) =>
      (
        await api.call('listEpdNormalizationContexts', {
          path: { project_id: project.project_id },
          query: { limit: 20 },
          signal,
        })
      ).data,
  });
  const more = useMutation({
    mutationFn: async () => {
      if (!contexts.data?.next_cursor) throw new Error('Ni naslednje strani.');
      return (
        await api.call('listEpdNormalizationContexts', {
          path: { project_id: project.project_id },
          query: { limit: 20, cursor: contexts.data.next_cursor },
        })
      ).data;
    },
    onSuccess: (page) =>
      client.setQueryData<EpdRt.ContextPage>(key, (old) => ({
        ...page,
        items: [...(old?.items ?? []), ...page.items],
      })),
  });
  const selected = useQuery({
    queryKey: ['epd-context', project.project_id, selectedId],
    enabled: !!selectedId,
    queryFn: async ({ signal }) => {
      const result = (
        await api.call('getEpdNormalizationContext', { path: { id: selectedId! }, signal })
      ).data;
      if (
        result.context.project_id !== project.project_id ||
        result.context.workspace_id !== project.workspace_id
      )
        throw new ApiError(
          403,
          'EPD_CONTEXT_SCOPE_MISMATCH',
          'Povezave pripadajo drugemu projektu.',
        );
      return result;
    },
  });
  const [open, setOpen] = useState(false),
    [editPin, setEditPin] = useState<{
      projectId: string;
      etag: string;
      profile: Base.MethodologyProfileRevision;
    } | null>(null),
    [fields, setFields] = useState<Record<string, string>>({
      kind: 'openepd',
      verification: 'unknown',
      declarationStatus: 'unknown',
      coverage: 'unknown',
      basisKind: 'declared_unit',
    }),
    [bindings, setBindings] = useState<EpdRt.ImpactBinding[]>([emptyBinding()]),
    [conditions, setConditions] = useState<ConditionDraft[]>([]),
    [chosen, setChosen] = useState<string[]>([]),
    [checkedConditions, setCheckedConditions] = useState(false);
  const sources = [...new Map(artifacts.map((item) => [item.artifact_id, item])).values()];
  const selectedSource = sources.find((item) => item.artifact_id === fields.artifact);
  const sourceEvidence = evidence.filter(
    (item) =>
      item.source_document_id === selectedSource?.artifact_id &&
      item.source_content_hash === selectedSource?.content_hash,
  );
  const pinnedProfile = editPin?.profile ?? profile;
  function show(result: EpdRt.ContextDetails) {
    client.setQueryData(['epd-context', project.project_id, result.context.id], result);
    setSearch((previous) => {
      const next = new URLSearchParams(previous);
      next.set('epd_context', result.context.id);
      return next;
    });
  }
  const save = useMutation({
    mutationFn: async () => {
      if (
        !editPin ||
        editPin.projectId !== project.project_id ||
        !selectedSource ||
        !checkedConditions
      )
        throw new Error('Izberi izvirnik, dokazila in preveri referenčne pogoje.');
      const selectedEvidence = sourceEvidence.filter((item) => chosen.includes(item.id));
      const command = await prepared.prepare(
        {
          fields,
          bindings,
          conditions,
          chosen,
          checkedConditions,
          project: editPin.etag,
          profile: editPin.profile.content_hash,
        },
        async () => {
          const blob = await api.artifact(selectedSource.artifact_id, selectedSource.content_hash, {
            maxBytes: 16 * 1024 * 1024,
          });
          const makeConditions: Base.ReferenceCondition[] = conditions.map((condition) => {
            const unit = editPin.profile.module_registry.units.find(
              (item) => item.unit_id === condition.unit,
            );
            if (condition.unit && !unit) throw new Error('Enota pogoja ni v pripetem registru.');
            return {
              property_id: condition.property,
              property_namespace: condition.namespace,
              property_revision: condition.revision,
              operator: condition.operator,
              value: unit
                ? {
                    value: condition.value,
                    unit: {
                      registry_revision_id: editPin.profile.module_registry.id,
                      unit_id: unit.unit_id,
                      dimension: unit.dimension,
                    },
                  }
                : condition.value,
              evidence_ids: selectedEvidence.map((item) => item.id),
            };
          });
          const metadata: EpdMetadataDraft = {
            name: fields.name ?? '',
            operator: fields.operator ?? '',
            documentId: fields.documentId ?? '',
            standards: (fields.standards ?? '')
              .split('\n')
              .map((v) => v.trim())
              .filter(Boolean),
            pcrs: (fields.pcrs ?? '')
              .split('\n')
              .map((v) => v.trim())
              .filter(Boolean),
            validFrom: fields.validFrom ?? '',
            validUntil: fields.validUntil ?? '',
            verification: fields.verification as EpdMetadataDraft['verification'],
            declarationStatus: fields.declarationStatus as EpdMetadataDraft['declarationStatus'],
            basisQuantity: fields.basisQuantity ?? '',
            basisUnitId: fields.basisUnit ?? '',
            basisKind: fields.basisKind as EpdMetadataDraft['basisKind'],
            conditions: makeConditions,
            includedComponentIds: (fields.components ?? '').split(/[\s,]+/u).filter(Boolean),
            coverage: fields.coverage as EpdMetadataDraft['coverage'],
          };
          return buildEpdContextInput(
            {
              import_kind: fields.kind as EpdRt.ContextInput['import_kind'],
              bindings,
              source_identity: fields.sourceIdentity ?? '',
              source_version: fields.sourceVersion ?? '',
              source_reference_unit: fields.sourceReferenceUnit ?? '',
              reference_flow_id: fields.referenceFlowId ?? '',
              reference_flow_version: fields.referenceFlowVersion ?? '',
              representativeness:
                fields.representativeness as EpdRt.ContextInput['representativeness'],
              source_scenario: fields.sourceScenario ?? '',
              reason: fields.reason ?? '',
            },
            metadata,
            {
              artifact_id: selectedSource.artifact_id,
              content_hash: selectedSource.content_hash,
              byte_length: blob.size,
              media_type: selectedSource.media_type,
            },
            selectedEvidence,
            editPin.profile,
            session.subject,
            new Date().toISOString(),
          );
        },
      );
      return (
        await api.call('createEpdNormalizationContext', {
          path: { project_id: project.project_id },
          body: command.value,
          ifMatch: editPin.etag,
          idempotencyKey: command.key,
        })
      ).data;
    },
    onSuccess: async (result) => {
      prepared.reset();
      setOpen(false);
      show(result);
      await contexts.refetch();
    },
  });
  function input(name: string, label: string, type = 'text', required = true) {
    return (
      <Field key={name} label={t(label)} name={`epd-context-${name}`}>
        <input
          id={`epd-context-${name}`}
          type={type}
          required={required}
          value={fields[name] ?? ''}
          onChange={(event) => setFields({ ...fields, [name]: event.target.value })}
        />
      </Field>
    );
  }
  function select(name: string, label: string, options: readonly (readonly [string, string])[]) {
    return (
      <Field key={name} label={t(label)} name={`epd-context-${name}`}>
        <select
          id={`epd-context-${name}`}
          required
          value={fields[name] ?? ''}
          onChange={(event) => setFields({ ...fields, [name]: event.target.value })}
        >
          <option value="">{t('Izberi …')}</option>
          {options.map(([value, title]) => (
            <option key={value} value={value}>
              {t(title)}
            </option>
          ))}
        </select>
      </Field>
    );
  }
  function lines(name: string, label: string) {
    return (
      <Field key={name} label={t(label)} name={`epd-context-${name}`}>
        <textarea
          id={`epd-context-${name}`}
          required
          rows={3}
          value={fields[name] ?? ''}
          onChange={(event) => setFields({ ...fields, [name]: event.target.value })}
        />
      </Field>
    );
  }
  const units = pinnedProfile?.module_registry.units ?? [];
  function setBinding(index: number, value: EpdRt.ImpactBinding) {
    setBindings((old) => old.map((item, n) => (n === index ? value : item)));
  }
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t('Strukturirani EPD: podatki in povezave')}</h2>
          <p>
            {t(
              'Objavi izvirnik in preglej dokazila. Nato določi proizvod, referenčno osnovo ter pomen stolpcev. Po pregledu povezav uvoz ustvari numerične kandidate za ločen pregled.',
            )}
          </p>
        </div>
        <Button
          variant="outline"
          disabled={!profile || project.status !== 'active'}
          onClick={() => {
            if (!profile) return;
            setEditPin({ projectId: project.project_id, etag, profile });
            setOpen(!open);
          }}
        >
          {open ? t('Zapri obrazec povezav') : t('Določi povezave EPD')}
        </Button>
      </div>
      <ErrorNotice error={contexts.error ?? more.error} />
      {contexts.isPending && <Busy />}
      {open && pinnedProfile && (
        <form
          onSubmit={(event) => {
            event.preventDefault();
            save.mutate();
          }}
        >
          <fieldset>
            <legend>{t('1. Izvirnik in pregledana dokazila')}</legend>
            <div className="form-grid">
              {select('kind', 'Strukturirani format', [
                ['openepd', 'openEPD JSON'],
                ['ilcd_epd', 'ILCD+EPD XML'],
              ])}
              {select(
                'artifact',
                'Objavljeni izvirnik',
                sources.map((item) => [
                  item.artifact_id,
                  `${item.media_type} · ${item.artifact_id.slice(0, 8)}`,
                ]),
              )}
              {input('sourceIdentity', 'Identiteta podatkovnega zapisa v izvirniku')}
              {input('sourceVersion', 'Revizija podatkovnega zapisa v izvirniku')}
              {fields.kind === 'openepd' ? (
                input('sourceReferenceUnit', 'Izvorna oznaka declared_unit.unit')
              ) : (
                <>
                  {input('referenceFlowId', 'UUID referenčnega toka ILCD')}
                  {input('referenceFlowVersion', 'Revizija referenčnega toka ILCD')}
                </>
              )}
              {input(
                'sourceScenario',
                'Izvorni scenarij ali pregledana oznaka neoznačenega scenarija',
              )}
            </div>
            <p>
              {t(
                'Izberi dokazila za identiteto, deklaracijo, osnovo in pogoje. V tabeli dokazil morajo imeti veljaven trenutni pregled.',
              )}
            </p>
            {sourceEvidence.map((item) => (
              <label className="check-label" key={item.id}>
                <input
                  type="checkbox"
                  checked={chosen.includes(item.id)}
                  onChange={(event) =>
                    setChosen((old) =>
                      event.target.checked ? [...old, item.id] : old.filter((id) => id !== item.id),
                    )
                  }
                />
                <span>
                  {item.supported_claim}
                  <small>
                    {item.source_text.slice(0, 180)} · {item.id.slice(0, 8)}
                  </small>
                </span>
              </label>
            ))}
            {!sourceEvidence.length && (
              <Notice>{t('Za izbrani vir najprej objavi in preglej dokazila.')}</Notice>
            )}
          </fieldset>
          <fieldset>
            <legend>{t('2. Proizvod in deklaracija')}</legend>
            <div className="form-grid">
              {input('name', 'Proizvod in natančna varianta')}
              {input('operator', 'Programski operater / namespace')}
              {input('documentId', 'Identifikator deklaracije pri programu')}
              {input('validFrom', 'Velja od', 'date')}
              {input('validUntil', 'Velja do', 'date')}
              {select('verification', 'Neodvisno preverjanje', [
                ['unknown', 'Ni razrešeno'],
                ['verified', 'Preverjeno v viru'],
                ['not_verified', 'Ni neodvisno preverjeno'],
              ])}
              {select('declarationStatus', 'Stanje deklaracije', [
                ['unknown', 'Ni razrešeno'],
                ['active', 'Veljavna'],
                ['expired', 'Potekla'],
                ['withdrawn', 'Umaknjena'],
                ['superseded', 'Nadomeščena'],
              ])}
              {select('representativeness', 'Reprezentativnost', [
                ['product_specific', 'Točen proizvod'],
                ['group_specific', 'Skupina proizvodov'],
                ['industry_average', 'Povprečje panoge'],
                ['generic', 'Generično'],
                ['proxy', 'Nadomestni približek'],
              ])}
              {lines('standards', 'Standardne reference (vsaka v svoji vrstici)')}
              {lines('pcrs', 'PCR reference (vsaka v svoji vrstici)')}
            </div>
          </fieldset>
          <fieldset>
            <legend>{t('3. Referenčna osnova in pogoji')}</legend>
            <div className="form-grid">
              {input('basisQuantity', 'Količina deklarirane osnove (decimalni niz)')}
              {select(
                'basisUnit',
                'Registrirana enota osnove',
                units.map((unit) => [unit.unit_id, `${unit.unit_id} · ${unit.dimension}`]),
              )}
              {select('basisKind', 'Pomen osnove', [
                ['declared_unit', 'Deklarirana enota'],
                ['functional_unit', 'Funkcionalna enota'],
              ])}
              {select('coverage', 'Opredeljenost proizvodnega obsega', [
                ['unknown', 'Ni razrešeno'],
                ['partial', 'Delno opredeljeno'],
                ['explicit', 'Izrecno opredeljeno v viru'],
              ])}
              {input(
                'components',
                'Vključeni obstoječi sklopi (identitete, če jih vir določa)',
                'text',
                false,
              )}
            </div>
            <p>
              {t(
                'Ohrani npr. debelino, gostoto, odpornost in pogoje uporabe. Pogoji ne določijo samodejnega dovoljenja za skaliranje.',
              )}
            </p>
            {conditions.map((condition, index) => (
              <div className="form-grid" key={index}>
                {(['property', 'namespace', 'revision', 'value'] as const).map((name) => (
                  <Field
                    key={name}
                    name={`epd-condition-${index}-${name}`}
                    label={
                      {
                        property: 'Lastnost',
                        namespace: 'Register lastnosti (URI)',
                        revision: 'Revizija lastnosti',
                        value: 'Točna vrednost',
                      }[name]
                    }
                  >
                    <input
                      id={`epd-condition-${index}-${name}`}
                      required
                      value={condition[name]}
                      onChange={(event) =>
                        setConditions((old) =>
                          old.map((item, n) =>
                            n === index ? { ...item, [name]: event.target.value } : item,
                          ),
                        )
                      }
                    />
                  </Field>
                ))}
                <Field name={`epd-condition-${index}-operator`} label={t('Pogoj')}>
                  <select
                    id={`epd-condition-${index}-operator`}
                    value={condition.operator}
                    onChange={(event) =>
                      setConditions((old) =>
                        old.map((item, n) =>
                          n === index
                            ? {
                                ...item,
                                operator: event.target.value as ConditionDraft['operator'],
                              }
                            : item,
                        ),
                      )
                    }
                  >
                    <option value="eq">{t('Enako')}</option>
                    <option value="gte">{t('Vsaj')}</option>
                    <option value="lte">{t('Največ')}</option>
                  </select>
                </Field>
                <Field name={`epd-condition-${index}-unit`} label={t('Enota pogoja')}>
                  <select
                    id={`epd-condition-${index}-unit`}
                    value={condition.unit}
                    onChange={(event) =>
                      setConditions((old) =>
                        old.map((item, n) =>
                          n === index ? { ...item, unit: event.target.value } : item,
                        ),
                      )
                    }
                  >
                    <option value="">{t('Besedilna oznaka')}</option>
                    {units.map((unit) => (
                      <option key={unit.unit_id} value={unit.unit_id}>
                        {unit.unit_id}
                      </option>
                    ))}
                  </select>
                </Field>
                <Button
                  type="button"
                  variant="quiet"
                  onClick={() => setConditions((old) => old.filter((_, n) => n !== index))}
                >
                  {t('Odstrani pogoj ')}
                  {index + 1}
                </Button>
              </div>
            ))}
            <Button
              type="button"
              variant="outline"
              disabled={conditions.length >= 32}
              onClick={() =>
                setConditions((old) => [
                  ...old,
                  {
                    property: '',
                    namespace: '',
                    revision: '',
                    value: '',
                    unit: '',
                    operator: 'eq',
                  },
                ])
              }
            >
              {t('Dodaj referenčni pogoj')}
            </Button>
            <label className="check-label">
              <input
                type="checkbox"
                required
                checked={checkedConditions}
                onChange={(event) => setCheckedConditions(event.target.checked)}
              />
              {t('Preveril sem pogoje referenčne osnove in jih vnesel zgoraj.')}
            </label>
          </fieldset>
          <fieldset>
            <legend>{t('4. Izvorni kazalniki, enote in moduli')}</legend>
            <p>
              {t(
                'Leva stran vsebuje točne oznake iz vira. Desna stran je izrecen izbor iz pripetega profila.',
              )}
            </p>
            {bindings.map((binding, index) => (
              <fieldset key={index}>
                <legend>
                  {t('Kazalnik ')}
                  {index + 1}
                </legend>
                <div className="form-grid">
                  {(['source_method', 'source_indicator', 'source_unit'] as const).map((name) => (
                    <Field
                      key={name}
                      name={`epd-binding-${index}-${name}`}
                      label={
                        {
                          source_method: 'Izvorna metoda / LCIA UUID',
                          source_indicator: 'Izvorni kazalnik / LCIA UUID',
                          source_unit: 'Izvorna enota / UnitGroup UUID',
                        }[name]
                      }
                    >
                      <input
                        id={`epd-binding-${index}-${name}`}
                        required
                        value={binding[name]}
                        onChange={(event) =>
                          setBinding(index, { ...binding, [name]: event.target.value })
                        }
                      />
                    </Field>
                  ))}
                  {fields.kind === 'ilcd_epd' && (
                    <Field name={`epd-binding-${index}-version`} label={t('Revizija LCIA metode')}>
                      <input
                        id={`epd-binding-${index}-version`}
                        required
                        value={binding.source_method_version}
                        onChange={(event) =>
                          setBinding(index, {
                            ...binding,
                            source_method_version: event.target.value,
                          })
                        }
                      />
                    </Field>
                  )}
                  <Field name={`epd-binding-${index}-method`} label={t('Metoda v projektu')}>
                    <select
                      id={`epd-binding-${index}-method`}
                      required
                      value={binding.method_revision_id}
                      onChange={(event) =>
                        setBinding(index, { ...binding, method_revision_id: event.target.value })
                      }
                    >
                      <option value="">{t('Izberi …')}</option>
                      {pinnedProfile.allowed_methods.map((method) => (
                        <option key={method.method_revision_id} value={method.method_revision_id}>
                          {method.family} · {method.edition} · {method.characterization_revision}
                        </option>
                      ))}
                    </select>
                  </Field>
                  <Field name={`epd-binding-${index}-indicator`} label={t('Kazalnik v projektu')}>
                    <select
                      id={`epd-binding-${index}-indicator`}
                      required
                      value={binding.indicator_id}
                      onChange={(event) =>
                        setBinding(index, { ...binding, indicator_id: event.target.value })
                      }
                    >
                      <option value="">{t('Izberi …')}</option>
                      {pinnedProfile.allowed_indicators.map((indicator) => (
                        <option key={indicator} value={indicator}>
                          {indicator}
                        </option>
                      ))}
                    </select>
                  </Field>
                  <Field name={`epd-binding-${index}-unit`} label={t('Enota vpliva v projektu')}>
                    <select
                      id={`epd-binding-${index}-unit`}
                      required
                      value={binding.numerator_unit_id}
                      onChange={(event) =>
                        setBinding(index, { ...binding, numerator_unit_id: event.target.value })
                      }
                    >
                      <option value="">{t('Izberi …')}</option>
                      {units
                        .filter((unit) => unit.dimension === 'climate_impact')
                        .map((unit) => (
                          <option key={unit.unit_id} value={unit.unit_id}>
                            {unit.unit_id}
                          </option>
                        ))}
                    </select>
                  </Field>
                </div>
                {binding.modules.map((module, moduleIndex) => (
                  <div className="form-grid" key={moduleIndex}>
                    <Field
                      name={`epd-module-${index}-${moduleIndex}-source`}
                      label={t('Izvorni modul')}
                    >
                      <input
                        id={`epd-module-${index}-${moduleIndex}-source`}
                        required
                        value={module.source_module}
                        onChange={(event) =>
                          setBinding(index, {
                            ...binding,
                            modules: binding.modules.map((item, n) =>
                              n === moduleIndex
                                ? { ...item, source_module: event.target.value }
                                : item,
                            ),
                          })
                        }
                      />
                    </Field>
                    <Field
                      name={`epd-module-${index}-${moduleIndex}-target`}
                      label={t('Modul v projektu')}
                    >
                      <select
                        id={`epd-module-${index}-${moduleIndex}-target`}
                        required
                        value={module.target_module_id}
                        onChange={(event) =>
                          setBinding(index, {
                            ...binding,
                            modules: binding.modules.map((item, n) =>
                              n === moduleIndex
                                ? { ...item, target_module_id: event.target.value }
                                : item,
                            ),
                          })
                        }
                      >
                        <option value="">{t('Izberi …')}</option>
                        {pinnedProfile.module_registry.modules.map((item) => (
                          <option key={item.module_id} value={item.module_id}>
                            {item.module_id}
                          </option>
                        ))}
                      </select>
                    </Field>
                    <Button
                      type="button"
                      variant="quiet"
                      disabled={binding.modules.length === 1}
                      onClick={() =>
                        setBinding(index, {
                          ...binding,
                          modules: binding.modules.filter((_, n) => n !== moduleIndex),
                        })
                      }
                    >
                      {t('Odstrani modul ')}
                      {moduleIndex + 1}
                    </Button>
                  </div>
                ))}
                <div className="button-row">
                  <Button
                    type="button"
                    variant="outline"
                    disabled={binding.modules.length >= 64}
                    onClick={() =>
                      setBinding(index, {
                        ...binding,
                        modules: [...binding.modules, { source_module: '', target_module_id: '' }],
                      })
                    }
                  >
                    {t('Dodaj modul')}
                  </Button>
                  <Button
                    type="button"
                    variant="quiet"
                    disabled={bindings.length === 1}
                    onClick={() => setBindings((old) => old.filter((_, n) => n !== index))}
                  >
                    {t('Odstrani kazalnik ')}
                    {index + 1}
                  </Button>
                </div>
              </fieldset>
            ))}
            <Button
              type="button"
              variant="outline"
              disabled={bindings.length >= 64}
              onClick={() => setBindings((old) => [...old, emptyBinding()])}
            >
              {t('Dodaj kazalnik ali metodo')}
            </Button>
          </fieldset>
          {input('reason', 'Utemeljitev metapodatkov in povezav')}
          <ErrorNotice error={save.error} />
          <Button disabled={save.isPending || !chosen.length || !checkedConditions}>
            {t('Shrani povezave v pregled')}
          </Button>
          <p className="muted">
            {t(
              'Shranjevanje ustvari nespremenljiv predlog. Pregled povezav in pregled številčnih vplivov sta ločeni odločitvi.',
            )}
          </p>
        </form>
      )}
      {!contexts.isPending && !contexts.error && !contexts.data?.items.length && (
        <p>{t('Projekt še nima shranjenih povezav strukturiranega EPD.')}</p>
      )}
      {contexts.data?.items.map((item) => (
        <div className="artifact-row" key={item.context.id}>
          <div>
            <strong>{item.context.product.name}</strong>
            <small>
              {item.context.import_kind} · {item.context.declaration.program_document_id} ·{' '}
              <State value={item.review?.decision ?? 'draft'} />
            </small>
          </div>
          <Button variant="outline" onClick={() => show(item)}>
            {t('Odpri povezave ')}
            {item.context.product.name}
          </Button>
        </div>
      ))}
      {contexts.data?.next_cursor && (
        <Button variant="outline" disabled={more.isPending} onClick={() => more.mutate()}>
          {t('Naloži naslednje povezave')}
        </Button>
      )}
      <ErrorNotice error={selected.error} />
      {selected.isPending && selectedId && <Busy />}
      {selected.data && (
        <ContextDetail
          key={selected.data.context.id}
          details={selected.data}
          onChange={(value) => {
            show(value);
            void contexts.refetch();
          }}
        />
      )}
    </Panel>
  );
}

function ContextDetail({
  details,
  onChange,
}: {
  details: EpdRt.ContextDetails;
  onChange(value: EpdRt.ContextDetails): void;
}) {
  useLocale();
  const { api } = useApp(),
    { project, refresh } = useProject(),
    [reason, setReason] = useState(''),
    [ack, setAck] = useState(false),
    [reviewBase, setReviewBase] = useState(details),
    reviewIntent = useIntentKey(),
    importIntent = useIntentKey(),
    [, setSearch] = useSearchParams();
  const context = details.context;
  const reload = useMutation({
    mutationFn: async () =>
      (await api.call('getEpdNormalizationContext', { path: { id: context.id } })).data,
    onSuccess: (result) => {
      setReviewBase(result);
      setAck(false);
      onChange(result);
    },
  });
  const review = useMutation({
    mutationFn: async (decision: EpdRt.ReviewInput['decision']) => {
      if (!ack || !reason.trim()) throw new Error('Preglej celotne povezave in vnesi razlog.');
      const body: EpdRt.ReviewInput = {
        decision,
        reason,
        expected_active_context_ref: reviewBase.active_context_ref,
      };
      return (
        await api.call('reviewEpdNormalizationContext', {
          path: { id: context.id },
          body,
          ifMatch: reviewBase.review_etag,
          idempotencyKey: reviewIntent.key({ body, etag: reviewBase.review_etag }),
        })
      ).data;
    },
    onSuccess: async (result) => {
      reviewIntent.reset();
      setAck(false);
      setReviewBase(result);
      onChange(result);
      await refresh();
    },
  });
  const normalize = useMutation({
    mutationFn: async () => {
      // Read Project first. A context review advances its head, so a later change
      // makes the frozen ImportRequest's project If-Match fail instead of adopting
      // a different context between this check and enqueue.
      const currentProject = await api.call('getProject', { path: { id: project.project_id } });
      const current = (await api.call('getEpdNormalizationContext', { path: { id: context.id } }))
        .data;
      if (
        !current.normalization_available ||
        current.context.content_hash !== context.content_hash ||
        current.review?.content_hash !== details.review?.content_hash ||
        !currentProject.etag
      )
        throw new Error('Povezave so se spremenile. Ponovno jih preberi in preglej pred pripravo.');
      const body = epdNormalizationRequest(context);
      return (
        await api.call('prepareImport', {
          path: { id: project.project_id },
          body,
          ifMatch: currentProject.etag,
          idempotencyKey: importIntent.key({
            body,
            project: currentProject.etag,
            context: context.content_hash,
            review: current.review?.content_hash,
          }),
        })
      ).data;
    },
    onSuccess: (operation) => {
      importIntent.reset();
      setSearch((old) => {
        const next = new URLSearchParams(old);
        next.set('sourceJob', operation.job_id);
        next.delete('sourcePreview');
        return next;
      });
    },
  });
  return (
    <section aria-label={t('Pregled povezav strukturiranega EPD')}>
      <h3>
        {context.product.name}
        {t(': pregled povezav')}
      </h3>
      <p>
        <State value={details.review?.decision ?? 'draft'} /> ·{' '}
        <Hash value={context.content_hash} />
      </p>
      <dl>
        <dt>{t('Izvirnik')}</dt>
        <dd>
          {context.source_identity}
          {t(' · revizija ')}
          {context.source_version} · <Hash value={context.source.content_hash} />
        </dd>
        <dt>{t('Deklaracija')}</dt>
        <dd>
          {context.declaration.program_operator_namespace} ·{' '}
          {context.declaration.program_document_id}
        </dd>
        <dt>{t('Referenčna osnova')}</dt>
        <dd>
          {context.product.reference_basis.quantity} {context.product.reference_basis.unit.unit_id}{' '}
          · {context.product.reference_basis.coverage_status}
        </dd>
        <dt>{t('Reprezentativnost in scenarij')}</dt>
        <dd>
          {context.representativeness} · {context.source_scenario}
        </dd>
      </dl>
      <div
        className="table-scroll"
        tabIndex={0}
        role="region"
        aria-label={t('Povezave kazalnikov EPD')}
      >
        <table style={{ minWidth: 640 }}>
          <caption>{t('Točne povezave izvornih oznak na pripeti profil')}</caption>
          <thead>
            <tr>
              <th>{t('Izvirnik')}</th>
              <th>{t('Metoda in kazalnik projekta')}</th>
              <th>{t('Moduli')}</th>
            </tr>
          </thead>
          <tbody>
            {context.bindings.map((binding, index) => (
              <tr key={index}>
                <td>
                  {binding.source_method} {binding.source_method_version}
                  <br />
                  {binding.source_indicator} · {binding.source_unit}
                </td>
                <td>
                  {binding.method_revision_id}
                  <br />
                  {binding.indicator_id} · {binding.numerator_unit_id}
                </td>
                <td>
                  {binding.modules.map((module) => (
                    <p key={module.source_module}>
                      {module.source_module} → {module.target_module_id}
                    </p>
                  ))}
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      <JsonDetails value={context} />
      <label className="check-label">
        <input type="checkbox" checked={ack} onChange={(event) => setAck(event.target.checked)} />
        {t('Preveril sem izvirnik, proizvodno varianto, osnovo, pogoje in vse povezave.')}
      </label>
      <Field label={t('Razlog pregleda povezav')} name="epd-context-review-reason">
        <textarea
          id="epd-context-review-reason"
          required
          value={reason}
          onChange={(event) => setReason(event.target.value)}
        />
      </Field>
      <ErrorNotice error={review.error ?? reload.error ?? normalize.error} />
      <div className="button-row">
        <Button
          disabled={!ack || !reason.trim() || review.isPending}
          onClick={() => review.mutate('accepted')}
        >
          {t('Potrdi povezave EPD')}
        </Button>
        <Button
          variant="danger"
          disabled={!ack || !reason.trim() || review.isPending}
          onClick={() => review.mutate('rejected')}
        >
          {t('Zavrni povezave EPD')}
        </Button>
        <Button variant="outline" disabled={reload.isPending} onClick={() => reload.mutate()}>
          {t('Ponovno preberi povezave')}
        </Button>
        <Button
          variant="outline"
          disabled={
            !details.normalization_available || normalize.isPending || project.status !== 'active'
          }
          onClick={() => normalize.mutate()}
        >
          {t('Pripravi številčne kandidate iz EPD')}
        </Button>
      </div>
      <Notice>
        {t(
          'Potrditev teh povezav ne potrdi številčnih vplivov. Po uvozu preglej vsako izbrano vrednost, enoto, modul in dokazilo pred uporabo v računu.',
        )}
      </Notice>
    </section>
  );
}
