import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { Link } from 'react-router';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/client';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  Notice,
  Panel,
  usePreparedIntent,
} from '../components/ui';
import { ifcQuantityMeaning } from '../domain/ifcQuantities';
import { ref } from '../domain/inventory';
import {
  buildQuantityBasisWrite,
  emptyQuantityBasisFact,
  quantityBasisFactLabels,
  quantityBasisFacts,
  quantityBasisMissingUnits,
  quantityBasisPaths,
  quantityBasisPreview,
  quantityBasisProductProblem,
  quantityBasisQuantityProblem,
  readQuantityBasisContext,
  verifyQuantityBasisReceipt,
} from '../domain/quantityBasis';
import type {
  QuantityBasisContext,
  QuantityBasisDraft,
  QuantityBasisFact,
  QuantityBasisFactDraft,
  QuantityBasisPath,
} from '../domain/quantityBasis';

type CatalogWrite = Extract<Base.ResourceWriteRequest, { resource_type: 'manual_catalog' }>;
const blankDraft = (): QuantityBasisDraft => ({
  quantityId: '',
  path: '',
  version: '',
  reason: '',
  acknowledged: false,
  facts: {
    conversion_path: emptyQuantityBasisFact(),
    material_density: emptyQuantityBasisFact(),
    areal_mass: emptyQuantityBasisFact(),
    thickness: emptyQuantityBasisFact(),
    solid_volume_fraction: emptyQuantityBasisFact(),
    moisture_content: emptyQuantityBasisFact(),
    moisture_basis: emptyQuantityBasisFact(),
  },
});
const evidenceLabel = (e: Base.Evidence) => `${e.supported_claim} · ${e.source_text.slice(0, 80)}`;
const quantityMeaning = (q: Base.QuantityObservation) =>
  q.quantity_semantics === 'installed_dry_mass'
    ? 'Suha vgrajena masa'
    : q.quantity_semantics === 'installed_wet_mass'
      ? 'Mokra vgrajena masa'
      : ifcQuantityMeaning(q);

function EvidenceChoices({
  id,
  label,
  value,
  evidence,
  change,
}: {
  id: string;
  label: string;
  value: readonly string[];
  evidence: readonly Base.Evidence[];
  change(ids: string[]): void;
}) {
  useLocale();
  return (
    <Field name={id} label={t(label)}>
      <select
        id={id}
        multiple
        required
        value={[...value]}
        onChange={(e) => change(Array.from(e.target.selectedOptions, (o) => o.value))}
      >
        {evidence.map((item) => (
          <option key={item.id} value={item.id}>
            {evidenceLabel(item)}
          </option>
        ))}
      </select>
    </Field>
  );
}
function FactFields({
  name,
  value,
  evidence,
  change,
  openEvidence,
}: {
  name: QuantityBasisFact;
  value: QuantityBasisFactDraft;
  evidence: readonly Base.Evidence[];
  change(value: QuantityBasisFactDraft): void;
  openEvidence(id: string): void;
}) {
  useLocale();
  const id = `quantity-basis-${name}`,
    field = (key: keyof QuantityBasisFactDraft, next: string) => change({ ...value, [key]: next });
  return (
    <fieldset className="form-grid">
      <legend>{t(quantityBasisFactLabels[name])}</legend>
      {name === 'moisture_basis' && (
        <Field name={`${id}-value`} label={t('Imenovalec navedenega razmerja vode')}>
          <select
            id={`${id}-value`}
            required
            value={value.value}
            onChange={(e) => field('value', e.target.value)}
          >
            <option value="">{t('Izberi imenovalec iz vira')}</option>
            <option value="dry_mass">{t('Suha masa: masa vode / masa suhega materiala')}</option>
            <option value="wet_mass">{t('Mokra masa: masa vode / skupna mokra masa')}</option>
          </select>
        </Field>
      )}
      {name !== 'conversion_path' && name !== 'moisture_basis' && (
        <Field
          name={`${id}-value`}
          label={
            name === 'solid_volume_fraction'
              ? t('Delež trdnega volumna [0–1; 0.4 = 40 %]')
              : name === 'moisture_content'
                ? t('Razmerje vode [kg/kg; 0.2 = 20 % izbrane mase]')
                : name === 'material_density'
                  ? t('Gostota [kg/m³]')
                  : name === 'areal_mass'
                    ? t('Površinska masa [kg/m²]')
                    : t('Debelina [m]')
          }
        >
          <input
            id={`${id}-value`}
            required
            inputMode="decimal"
            value={value.value}
            onChange={(e) => field('value', e.target.value)}
          />
        </Field>
      )}
      <EvidenceChoices
        id={`${id}-evidence`}
        label={t('Dokazila za navedeno lastnost in pogoje')}
        value={value.evidenceIds}
        evidence={evidence}
        change={(evidenceIds) => change({ ...value, evidenceIds })}
      />
      {value.evidenceIds.map((key) => (
        <Button key={key} type="button" variant="quiet" onClick={() => openEvidence(key)}>
          {t('Odpri izbrano dokazilo · ')}
          <Hash value={evidence.find((e) => e.id === key)!.content_hash} />
        </Button>
      ))}
      <Field name={`${id}-method`} label={t('Preskusna metoda vira')}>
        <select
          id={`${id}-method`}
          required
          value={value.methodKind}
          onChange={(e) =>
            change({ ...value, methodKind: e.target.value as QuantityBasisFactDraft['methodKind'] })
          }
        >
          <option value="">{t('Izberi dejansko stanje')}</option>
          <option value="declared_test_method">
            {t('Izvirnik navaja točno preskusno metodo')}
          </option>
          <option value="not_applicable">
            {t('Preskusna metoda ni uporabljena; navedem razlog')}
          </option>
        </select>
      </Field>
      {value.methodKind === 'not_applicable' && (
        <Field name={`${id}-method-reason`} label={t('Dejanski razlog neuporabe preskusne metode')}>
          <textarea
            id={`${id}-method-reason`}
            required
            value={value.methodReason}
            onChange={(e) => field('methodReason', e.target.value)}
          />
        </Field>
      )}
      {value.methodKind === 'declared_test_method' && (
        <>
          {(
            [
              ['methodNamespace', 'Imenski prostor metode'],
              ['methodId', 'Oznaka preskusne metode'],
              ['methodRevision', 'Različica preskusne metode'],
            ] as const
          ).map(([key, label]) => (
            <Field key={key} name={`${id}-${key}`} label={t(label)}>
              <input
                id={`${id}-${key}`}
                required
                value={value[key]}
                onChange={(e) => field(key, e.target.value)}
              />
            </Field>
          ))}
          <EvidenceChoices
            id={`${id}-method-evidence`}
            label={t('Dokazila za točno preskusno metodo')}
            value={value.methodEvidenceIds}
            evidence={evidence}
            change={(methodEvidenceIds) => change({ ...value, methodEvidenceIds })}
          />
        </>
      )}
      <Field
        name={`${id}-limitations`}
        label={t('Omejitve uporabe iz vira · vsaka v svoji vrstici')}
      >
        <textarea
          id={`${id}-limitations`}
          required
          value={value.limitations}
          onChange={(e) => field('limitations', e.target.value)}
        />
      </Field>
    </fieldset>
  );
}

export function QuantityBasisAuthoring({ openEvidence }: { openEvidence(id: string): void }) {
  useLocale();
  const { project, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient(),
    prepared = usePreparedIntent<CatalogWrite>();
  const [productId, setProductId] = useState(''),
    [context, setContext] = useState<QuantityBasisContext | null>(null),
    [draft, setDraft] = useState<QuantityBasisDraft>(blankDraft),
    [receipt, setReceipt] = useState<Base.RevisionedResource | null>(null);
  const generation = useRef(0),
    abort = useRef<AbortController | null>(null);
  const catalog = useQuery({
    queryKey: ['catalog', project.project_id],
    retry: false,
    queryFn: async ({ signal }) => {
      try {
        const value = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            signal,
          })
        ).data;
        if (value.resource_type !== 'manual_catalog')
          throw new Error('Vrnjeni vir ni ročni katalog.');
        return value;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  useEffect(() => {
    generation.current++;
    abort.current?.abort();
    setContext(null);
    setProductId('');
    setDraft(blankDraft());
    setReceipt(null);
    prepared.reset();
    return () => {
      generation.current++;
      abort.current?.abort();
    };
  }, [project.project_id, profile?.content_hash]);
  const open = useMutation({
    mutationFn: async () => {
      if (!profile || !productId)
        throw new Error('Izberi dejanski obstoječi proizvod in prebran profil.');
      abort.current?.abort();
      abort.current = new AbortController();
      const ticket = ++generation.current,
        value = await readQuantityBasisContext(
          api,
          project.project_id,
          profile,
          productId,
          abort.current.signal,
        );
      return { ticket, value };
    },
    onSuccess: ({ ticket, value }) => {
      if (ticket !== generation.current) return;
      prepared.reset();
      setContext(value);
      setReceipt(null);
      setDraft(blankDraft());
      save.reset();
    },
  });
  const save = useMutation({
    mutationFn: async () => {
      if (!context || context.project.project_id !== project.project_id)
        throw new Error('Najprej odpri pripeti proizvod.');
      const command = await prepared.prepare(
        {
          project: ref(context.project),
          catalog: ref(context.catalog),
          product: ref(context.product),
          profile: ref(context.profile),
          quantities: context.quantities.map(ref),
          evidence: context.evidence.map(ref),
          draft,
        },
        () => buildQuantityBasisWrite(context, draft, session.subject, new Date().toISOString()),
      );
      const result = (
        await api.call('putProjectResource', {
          path: { id: context.project.project_id, resource_type: 'manual_catalog' },
          body: command.value,
          ifMatch: context.etag,
          idempotencyKey: command.key,
        })
      ).data;
      return verifyQuantityBasisReceipt(context, command.value, result);
    },
    onSuccess: async (result) => {
      setReceipt(result);
      setProductId('');
      await Promise.all([
        cache.invalidateQueries({ queryKey: ['catalog', project.project_id] }),
        refresh(),
      ]);
    },
  });
  const busy = open.isPending || save.isPending,
    productProblem = context ? quantityBasisProductProblem(context.product, context.profile) : null,
    quantity = context?.quantities.find((q) => q.id === draft.quantityId);
  let preview: ReturnType<typeof quantityBasisPreview> | null = null;
  if (context && draft.path && quantity) {
    try {
      preview = quantityBasisPreview(context, draft);
    } catch {
      /* Incomplete facts stay unknown. */
    }
  }
  const productAfter =
    receipt?.resource_type === 'manual_catalog'
      ? receipt.payload.products.find(
          (p) =>
            p.product_variant_id === context?.product.product_variant_id &&
            p.id !== context.product.id,
        )
      : undefined;
  return (
    <Panel aria-label={t('Pretvorba količine z lastnostmi proizvoda')}>
      <h2>{t('Pretvori količino v maso')}</h2>
      <p>
        {t(
          'Izberi obstoječi proizvod iz ročnega kataloga in njegovo izrecno izvorno pot. Izvirna količina, masna osnova in faktor ostanejo pripeti svojim vsebinam.',
        )}
      </p>
      <ErrorNotice error={catalog.error ?? open.error ?? save.error} />
      <fieldset disabled={busy}>
        <Field
          name="quantity-basis-product"
          label={t('Obstoječi proizvod v trenutnem ročnem katalogu')}
        >
          <select
            id="quantity-basis-product"
            value={productId}
            onChange={(e) => {
              setProductId(e.target.value);
              setContext(null);
              setReceipt(null);
              prepared.reset();
            }}
          >
            <option value="">{t('Izberi proizvod')}</option>
            {catalog.data?.payload.products.map((p) => (
              <option key={p.id} value={p.id}>
                {p.name}
                {t(' · različica ')}
                {p.version} · {p.reference_basis.quantity} {p.reference_basis.unit.unit_id}
              </option>
            ))}
          </select>
        </Field>
        <Button
          type="button"
          variant="outline"
          disabled={
            !productId ||
            !profile ||
            catalog.isPending ||
            !!catalog.error ||
            project.status !== 'active'
          }
          onClick={() => open.mutate()}
        >
          {context
            ? t('Odpri novo trenutno stanje za nov vnos')
            : t('Odpri pripeti proizvod in izvorne količine')}
        </Button>
      </fieldset>
      {!catalog.isPending && !catalog.data?.payload.products.length && (
        <Notice>
          {t(
            'Za začetek izrecno dodaj proizvod z masno osnovo v ročni katalog. Uvoženega kandidata ta obrazec ne prevzame samodejno.',
          )}
        </Notice>
      )}
      {context && (
        <div role="region" aria-label={t('Pripeta pretvorba količine')}>
          <p>
            <strong>{context.product.name}</strong>
            {t(' · proizvod')} <Hash value={context.product.content_hash} />
            {t(' · katalog')} <Hash value={context.catalog.content_hash} />
            {t(' · projekt')} <Hash value={context.project.content_hash} />
            {t(' · profil ')}
            {context.profile.version} <Hash value={context.profile.content_hash} />
          </p>
          {productProblem && <Notice>{productProblem}</Notice>}
          <Notice>
            {t(
              'Vsaka uporabljena lastnost in njen merski pomen potrebujeta ločen pregled točnih dokazil. Shranjevanje lastnosti ne odobri dokazila, faktorja ali preslikave. Stanje pregledov ponovno preveri strežnik ob sprejemu preslikave in izračunu.',
            )}
          </Notice>
          <form
            onSubmit={(e) => {
              e.preventDefault();
              save.mutate();
            }}
          >
            <fieldset disabled={busy || !!receipt || !!productProblem}>
              <Field name="quantity-basis-quantity" label={t('Točna izvorna količina')}>
                <select
                  id="quantity-basis-quantity"
                  required
                  value={draft.quantityId}
                  onChange={(e) =>
                    setDraft({
                      ...blankDraft(),
                      quantityId: e.target.value,
                      version: draft.version,
                      reason: draft.reason,
                    })
                  }
                >
                  <option value="">{t('Izberi izvorno količino')}</option>
                  {context.quantities.map((q) => (
                    <option
                      key={q.id}
                      value={q.id}
                      disabled={!!quantityBasisQuantityProblem(q, context.profile)}
                    >
                      {q.source_path} ·{' '}
                      {q.value_state === 'known' ? `${q.value} ${q.unit?.unit_id}` : q.value_state}{' '}
                      · {quantityMeaning(q)}
                      {quantityBasisQuantityProblem(q, context.profile)
                        ? t(' · pot ni podprta')
                        : ''}
                    </option>
                  ))}
                </select>
              </Field>
              {quantity && (
                <p>
                  {t('Izvirnik: ')}
                  {quantity.raw_value} {quantity.raw_unit} · {quantityMeaning(quantity)} ·{' '}
                  <Hash value={quantity.content_hash} />
                  {t('. Obrazec ne spreminja izvirnega opažanja.')}
                </p>
              )}
              <Field name="quantity-basis-path" label={t('Ena izrecna pretvorbena pot')}>
                <select
                  id="quantity-basis-path"
                  required
                  value={draft.path}
                  onChange={(e) =>
                    setDraft({
                      ...draft,
                      path: e.target.value as '' | QuantityBasisPath,
                      facts: blankDraft().facts,
                      acknowledged: false,
                    })
                  }
                >
                  <option value="">{t('Izberi eno pot')}</option>
                  {(Object.keys(quantityBasisPaths) as QuantityBasisPath[]).map((path) => {
                    const missing = quantityBasisMissingUnits(context.profile, path),
                      problem = quantity
                        ? quantityBasisQuantityProblem(quantity, context.profile, path)
                        : 'Najprej izberi količino';
                    return (
                      <option key={path} value={path} disabled={!!problem || !!missing.length}>
                        {quantityBasisPaths[path]}
                        {missing.length
                          ? t(' · profil nima {0}', { 0: missing.join(', ') })
                          : problem
                            ? t(' · ne ustreza izbrani količini')
                            : ''}
                      </option>
                    );
                  })}
                </select>
              </Field>
              {Object.values(quantityBasisPaths).length > 0 &&
                (Object.keys(quantityBasisPaths) as QuantityBasisPath[]).some(
                  (p) => quantityBasisMissingUnits(context.profile, p).length,
                ) && (
                  <Notice>
                    {t(
                      'Profil dovoljuje samo dejansko registrirane enote. Manjkajoče poti zahtevajo izrecno izbiro združljivega objavljenega profila ob ustvarjanju projekta; obrazec ne prepiše obstoječega registra ali izvornih priponk.',
                    )}
                  </Notice>
                )}
              {draft.path &&
                quantityBasisFacts(draft.path).map((name) => (
                  <FactFields
                    key={`${draft.quantityId}:${draft.path}:${name}`}
                    name={name}
                    value={draft.facts[name]}
                    evidence={context.evidence}
                    openEvidence={openEvidence}
                    change={(value) =>
                      setDraft({ ...draft, facts: { ...draft.facts, [name]: value } })
                    }
                  />
                ))}
              <div role="status">
                {preview
                  ? t(
                      'Izpeljava iz izbrane količine: {0} kg {1}. Prikaz ni numerična odobritev ali nov izračun.',
                      { 0: preview.mass, 1: preview.meaning },
                    )
                  : t(
                      'Izpeljana masa je neznana, dokler ni izbrana ena pot z vsemi pozitivnimi znanimi vrednostmi.',
                    )}
              </div>
              <div className="form-grid">
                <Field name="quantity-basis-version" label={t('Nova izrecna različica proizvoda')}>
                  <input
                    id="quantity-basis-version"
                    required
                    value={draft.version}
                    onChange={(e) => setDraft({ ...draft, version: e.target.value })}
                  />
                </Field>
                <Field
                  name="quantity-basis-reason"
                  label={t('Razlog nove revizije in projektnega prevzema lastnosti')}
                >
                  <textarea
                    id="quantity-basis-reason"
                    required
                    value={draft.reason}
                    onChange={(e) => setDraft({ ...draft, reason: e.target.value })}
                  />
                </Field>
              </div>
              <label className="checkbox-row">
                <input
                  type="checkbox"
                  required
                  checked={draft.acknowledged}
                  onChange={(e) => setDraft({ ...draft, acknowledged: e.target.checked })}
                />
                {t(
                  'Izrecno sprejemam novo revizijo tega proizvoda z eno izbrano potjo; prejšnje lastnosti te pretvorbene poti nadomestim, masno osnovo in faktor ohranim.',
                )}
              </label>
              <Button type="submit" disabled={!draft.path || !preview}>
                {t('Shrani lastnosti kot novo revizijo proizvoda')}
              </Button>
            </fieldset>
          </form>
          {save.error instanceof ApiError && save.error.status === 412 && (
            <Notice>
              {t(
                'Vnos in razlog sta ohranjena na odprtih priponkah. Ponovitev pošlje isto telo in isti ključ. Novo trenutno stanje odpri izrecno za nov vnos.',
              )}
            </Notice>
          )}
          {receipt && (
            <Notice>
              {t('Nova revizija proizvoda je shranjena')}
              {productAfter && (
                <>
                  {' '}
                  · <Hash value={productAfter.content_hash} />
                </>
              )}
              {t(
                '. Faktor in pregledi niso bili spremenjeni. Nadaljuj z ločenim pregledom dokazil in novo izrecno preslikavo na ta proizvod.',
              )}{' '}
              <Link to={`/projects/${project.project_id}/matching`}>
                {t('Odpri povezave materialov')}
              </Link>
            </Notice>
          )}
        </div>
      )}
    </Panel>
  );
}
