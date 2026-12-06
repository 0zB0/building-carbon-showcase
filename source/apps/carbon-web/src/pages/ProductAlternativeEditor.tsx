import { t, useLocale } from '../i18n';
import { useState } from 'react';
import { useInfiniteQuery } from '@tanstack/react-query';
import type { Base, Ui } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/errors';
import { Button, ErrorNotice, Field, Hash, Notice } from '../components/ui';
import {
  productSubstitution,
  quantityScenarioChanges,
  verifySubjectPage,
} from '../domain/scenarioSubjects';
import type {
  ProductBinding,
  QuantityBinding,
  SubjectFilters,
  SubjectItem,
  SubjectKind,
} from '../domain/scenarioSubjects';

function useQuantityBinding(scenario: Ui.ScenarioSummary | undefined, materialId: string) {
  const material = useSubjects(scenario, 'material_use', { record_id: materialId }, !!materialId);
  const selections = useSubjects(
    scenario,
    'quantity_selection',
    { material_use_id: materialId },
    !!materialId,
  );
  const selection =
    selections.complete && selections.rows.length === 1 ? selections.rows[0] : undefined;
  const quantities = useSubjects(
    scenario,
    'quantity',
    { record_id: selection?.record.quantity_observation_id },
    !!selection,
  );
  const quantity =
    quantities.complete && quantities.rows.length === 1 ? quantities.rows[0] : undefined;
  const binding: QuantityBinding | undefined =
    material.complete && material.rows.length === 1 && selection && quantity
      ? { material: material.rows[0], selection, quantity }
      : undefined;
  return {
    binding,
    pending: [material, selections, quantities].some((q) => q.isFetching),
    error: material.error ?? selections.error ?? quantities.error,
  };
}

export function QuantityAlternativeEditor({
  parent,
  scenarios,
  reason,
  onPrepared,
  onInvalidated,
}: {
  parent: Ui.ScenarioSummary;
  scenarios: readonly Ui.ScenarioSummary[];
  reason: string;
  onPrepared(changes: Base.ScenarioChange[]): void;
  onInvalidated(): void;
}) {
  useLocale();
  const [materialId, setMaterialId] = useState(''),
    [sourceId, setSourceId] = useState(''),
    [error, setError] = useState<unknown>();
  const materials = useSubjects(parent, 'material_use');
  const source = scenarios.find((s) => s.id === sourceId);
  const previous = useQuantityBinding(parent, materialId),
    next = useQuantityBinding(source, materialId);
  const previousProduct = useBinding(parent, materialId),
    nextProduct = useBinding(source, materialId);
  return (
    <section aria-label={t('Količinski scenarij')}>
      <h3>{t('Količinski scenarij istega materiala')}</h3>
      <p>
        {t(
          'Izberi dve že pregledani količini iste materialne uporabe. Izdelek, metoda, enota in referenčni pogoji ostanejo pripeti. Sprememba količine sama ne dokazuje tehnične enakovrednosti zasnove. Nova revizija mora vsebovati tudi znova pregledano povezavo istega proizvoda.',
        )}
      </p>
      <Field label={t('Material za količinski scenarij')} name="quantity-change-material">
        <select
          id="quantity-change-material"
          value={materialId}
          onChange={(e) => {
            setMaterialId(e.target.value);
            setSourceId('');
            onInvalidated();
            setError(undefined);
          }}
        >
          <option value="">{t('Izberi material')}</option>
          {materials.rows.map((m) => (
            <option key={m.revision.id} value={m.revision.id}>
              {t('Materialna uporaba ')}
              {m.revision.id.slice(0, 12)}
            </option>
          ))}
        </select>
      </Field>
      <Field label={t('Scenarij s pregledano novo količino')} name="quantity-change-source">
        <select
          id="quantity-change-source"
          value={sourceId}
          onChange={(e) => {
            setSourceId(e.target.value);
            onInvalidated();
            setError(undefined);
          }}
        >
          <option value="">{t('Izberi pripeto revizijo')}</option>
          {scenarios
            .filter((s) => s.id !== parent.id)
            .map((s) => (
              <option key={s.id} value={s.id}>
                {t('Revizija ')}
                {s.version} · {s.content_hash.slice(0, 12)}
              </option>
            ))}
        </select>
      </Field>
      {previous.binding && next.binding && (
        <p>
          {t('Pregledani količini: ')}
          {previous.binding.quantity.record.value} → {next.binding.quantity.record.value}{' '}
          {next.binding.quantity.record.unit?.unit_id}
        </p>
      )}
      <ErrorNotice
        error={
          error ??
          materials.error ??
          previous.error ??
          next.error ??
          previousProduct.error ??
          nextProduct.error
        }
      />
      <Button
        variant="outline"
        disabled={
          !previous.binding ||
          !next.binding ||
          !previousProduct.binding ||
          !nextProduct.binding ||
          previous.pending ||
          next.pending ||
          previousProduct.pending ||
          nextProduct.pending ||
          !reason.trim()
        }
        onClick={() => {
          try {
            setError(undefined);
            onPrepared(
              quantityScenarioChanges(
                previous.binding!,
                next.binding!,
                previousProduct.binding!,
                nextProduct.binding!,
                reason,
                crypto.randomUUID(),
                crypto.randomUUID(),
              ),
            );
          } catch (e) {
            setError(e);
          }
        }}
      >
        {t('Uporabi količinski scenarij')}
      </Button>
    </section>
  );
}

function useSubjects<K extends SubjectKind>(
  scenario: Ui.ScenarioSummary | undefined,
  kind: K,
  filters: SubjectFilters = {},
  enabled = true,
) {
  const { api } = useApp(),
    { project } = useProject();
  const query = useInfiniteQuery({
    queryKey: ['scenario-subjects', scenario?.id, scenario?.content_hash, kind, filters],
    enabled: !!scenario && enabled,
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ signal, pageParam }) => {
      if (!scenario) throw new Error('Izberi scenarijsko revizijo.');
      const page = (
        await api.call('getScenarioSubjectPage', {
          path: { id: scenario.id, kind },
          query: { limit: 200, ...filters, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data;
      return verifySubjectPage(
        page,
        kind,
        scenario,
        project.project_id,
        project.workspace_id,
        filters,
        pageParam,
      );
    },
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
  const pages = query.data?.pages ?? [],
    rows: SubjectItem<K>[] = [];
  for (const page of pages) rows.push(...(page.items as readonly SubjectItem<K>[]));
  const consistent =
    pages.every(
      (page) =>
        page.list_snapshot_token === pages[0]?.list_snapshot_token &&
        page.total_items === pages[0]?.total_items,
    ) && new Set(rows.map((item) => item.revision.id)).size === rows.length;
  return {
    ...query,
    rows: consistent ? rows : [],
    complete:
      consistent && !!pages.length && !query.hasNextPage && rows.length === pages[0].total_items,
    error:
      query.error ??
      (!consistent
        ? new ApiError(
            409,
            'SCENARIO_SUBJECT_LIST_CHANGED',
            'Zgodovinske strani se ne ujemajo. Osveži izbor.',
          )
        : null),
  };
}

function useBinding(scenario: Ui.ScenarioSummary | undefined, materialId: string) {
  const materials = useSubjects(scenario, 'material_use', { record_id: materialId }, !!materialId);
  const mappings = useSubjects(
    scenario,
    'mapping_decision',
    { material_use_id: materialId },
    !!materialId,
  );
  const material =
    materials.complete && materials.rows.length === 1 ? materials.rows[0] : undefined;
  const mapping = mappings.complete && mappings.rows.length === 1 ? mappings.rows[0] : undefined;
  const products = useSubjects(
    scenario,
    'product',
    { record_id: mapping?.record.product_revision.id },
    !!mapping,
  );
  const requirements = useSubjects(
    scenario,
    'application_requirements',
    { record_id: material?.record.application_requirements_revision_id },
    !!material,
  );
  const product = products.complete && products.rows.length === 1 ? products.rows[0] : undefined;
  const requirement =
    requirements.complete && requirements.rows.length === 1 ? requirements.rows[0] : undefined;
  const binding: ProductBinding | undefined =
    material && mapping && product && requirement
      ? { material, mapping, product, requirements: requirement }
      : undefined;
  return {
    binding,
    pending:
      !!scenario &&
      !!materialId &&
      [materials, mappings, products, requirements].some((query) => query.isFetching),
    error: materials.error ?? mappings.error ?? products.error ?? requirements.error,
    empty:
      !!scenario &&
      !!materialId &&
      materials.complete &&
      mappings.complete &&
      (!material || !mapping),
  };
}

export function ProductAlternativeEditor({
  parent,
  scenarios,
  reason,
  onPrepared,
  onInvalidated,
}: {
  parent: Ui.ScenarioSummary;
  scenarios: readonly Ui.ScenarioSummary[];
  reason: string;
  onPrepared(change: Base.ProductSubstitutionChange): void;
  onInvalidated(): void;
}) {
  useLocale();
  const [materialId, setMaterialId] = useState(''),
    [sourceId, setSourceId] = useState(''),
    [error, setError] = useState<unknown>();
  const materials = useSubjects(parent, 'material_use');
  const source = scenarios.find((scenario) => scenario.id === sourceId);
  const previous = useBinding(parent, materialId),
    next = useBinding(source, materialId);
  return (
    <section aria-label={t('Zamenjava proizvoda')}>
      <h3>{t('Zamenjava proizvoda')}</h3>
      <p>
        {t(
          'Izberi materialno uporabo in že pregledano povezavo iz druge shranjene scenarijske revizije. Predogled znova preveri njene točne vhode in veljavnost pregledov.',
        )}
      </p>
      <Field label={t('Materialna uporaba iz izhodišča')} name="substitution-material">
        <select
          id="substitution-material"
          value={materialId}
          onChange={(event) => {
            setMaterialId(event.target.value);
            setSourceId('');
            setError(undefined);
            onInvalidated();
          }}
        >
          <option value="">{t('Izberi materialno uporabo')}</option>
          {materials.rows.map((item) => (
            <option key={item.revision.id} value={item.revision.id}>
              {t('Obseg ')}
              {item.record.physical_scope_id.slice(0, 8)}
              {t(' · uporaba')} {item.record.id.slice(0, 8)}
            </option>
          ))}
        </select>
      </Field>
      {materials.hasNextPage && (
        <Button
          type="button"
          variant="outline"
          disabled={materials.isFetchingNextPage}
          onClick={() => void materials.fetchNextPage()}
        >
          {t('Naloži naslednje materialne uporabe')}
        </Button>
      )}
      <Field label={t('Scenarij s pregledanim novim proizvodom')} name="substitution-source">
        <select
          id="substitution-source"
          value={sourceId}
          disabled={!materialId}
          onChange={(event) => {
            setSourceId(event.target.value);
            setError(undefined);
            onInvalidated();
          }}
        >
          <option value="">{t('Izberi izvor nove povezave')}</option>
          {scenarios
            .filter((scenario) => scenario.id !== parent.id && scenario.change_count === 0)
            .map((scenario) => (
              <option key={scenario.id} value={scenario.id}>
                {t('Revizija ')}
                {scenario.version} · {scenario.content_hash.slice(0, 12)}
              </option>
            ))}
        </select>
      </Field>
      {!scenarios.some((scenario) => scenario.id !== parent.id && scenario.change_count === 0) && (
        <Notice>
          {t(
            'Najprej poveži drug proizvod, sprejmi njegov pregled in shrani nov osnovni scenarij. Nato ga izberi kot izvor zamenjave.',
          )}
        </Notice>
      )}
      {previous.binding && (
        <p>
          {t('Izhodiščni proizvod: ')}
          <strong>{previous.binding.product.record.name}</strong> ·{' '}
          <Hash value={previous.binding.product.revision.content_hash} />
        </p>
      )}
      {next.binding && (
        <p>
          {t('Novi proizvod: ')}
          <strong>{next.binding.product.record.name}</strong> ·{' '}
          <Hash value={next.binding.product.revision.content_hash} />
        </p>
      )}
      {(previous.empty || next.empty) && (
        <Notice tone="warning">
          {t(
            'Izbrani scenarij nima ene točne povezave za to materialno uporabo. Izberi scenarij, ki vsebuje isti fizični obseg.',
          )}
        </Notice>
      )}
      {(previous.pending || next.pending) && (
        <p role="status">{t('Preverjam pripete proizvode, zahteve in preglede.')}</p>
      )}
      <ErrorNotice error={materials.error ?? previous.error ?? next.error ?? error} />
      <Button
        type="button"
        variant="outline"
        disabled={
          !previous.binding || !next.binding || !reason.trim() || previous.pending || next.pending
        }
        onClick={() => {
          try {
            onPrepared(
              productSubstitution(previous.binding!, next.binding!, reason, crypto.randomUUID()),
            );
            setError(undefined);
          } catch (failure) {
            setError(failure);
          }
        }}
      >
        {t('Uporabi izbrano zamenjavo')}
      </Button>
    </section>
  );
}
