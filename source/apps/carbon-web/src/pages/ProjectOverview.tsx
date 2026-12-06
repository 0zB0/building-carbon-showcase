import { t, useLocale, getLocale } from '../i18n';
import { useState } from 'react';
import { Link } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import {
  ArrowUpRight,
  FileSearch,
  ArrowRight,
  Layers3,
  Package,
  FileCheck2,
  FileClock,
  FileText,
  Ruler,
  BadgeCheck,
  Calculator,
  ScanLine,
} from 'lucide-react';
import type { LucideIcon } from 'lucide-react';
import type { ReactNode } from 'react';
import { useProject } from '../App';
import { useApp } from '../auth';
import { useDatasets, useDatasetRecords, useHistory, useResources } from '../data';
import { Busy, Button, ErrorNotice, Hash, Notice, Panel, State } from '../components/ui';
import { DataTable } from '../components/DataTable';

function DepthSymbol({ icon: Icon, className = '' }: { icon: LucideIcon; className?: string }) {
  useLocale();
  return (
    <span className={`depth-symbol ${className}`} aria-hidden="true">
      <span>
        <Icon size={21} strokeWidth={1.6} />
      </span>
    </span>
  );
}
function ColumnLabel({ icon: Icon, children }: { icon: LucideIcon; children: ReactNode }) {
  useLocale();
  return (
    <span className="overview-column-label">
      <Icon size={14} strokeWidth={1.7} aria-hidden="true" />
      {children}
    </span>
  );
}
function OverviewEmpty({
  icon,
  title,
  children,
  action,
}: {
  icon: LucideIcon;
  title: string;
  children: ReactNode;
  action: ReactNode;
}) {
  useLocale();
  return (
    <div className="overview-empty">
      <DepthSymbol icon={icon} className="depth-symbol-large" />
      <h3>{t(title)}</h3>
      <p>{children}</p>
      {action}
    </div>
  );
}

export function ProjectOverview() {
  useLocale();
  const { project } = useProject();
  const { api } = useApp();
  const resources = useResources(project.project_id, project.content_hash);
  const datasets = useDatasets(project);
  const materialPages = useDatasetRecords(project, 'material_use');
  const history = useHistory(project.project_id, 'calculations');
  const [selected, setSelected] = useState('');
  const [chosenSnapshot, setChosenSnapshot] = useState('');
  const catalog = resources.resources.find((r) => r.resource_type === 'manual_catalog')?.payload;
  const scope = resources.resources.find((r) => r.resource_type === 'assessment_scope')?.payload;
  const products = catalog?.products ?? [];
  const product = products.find((p) => p.id === selected) ?? products[0];
  const impacts =
    catalog?.impacts.filter((i) => i.product_variant_id === product?.product_variant_id) ?? [];
  const declaration = catalog?.declarations.find((d) =>
    product?.declaration_revision_ids.includes(d.id),
  );
  const evidence =
    catalog?.evidence.filter((e) => impacts.some((i) => (i.evidence_ids ?? []).includes(e.id))) ??
    [];
  const pdfHashes = new Set(
    datasets.flatMap(
      (d) =>
        d.data?.artifacts
          .filter((a) => a.media_type === 'application/pdf')
          .map((a) => a.content_hash) ?? [],
    ),
  );
  const accepted = catalog?.impacts.filter((i) => i.status.review === 'accepted') ?? [];
  const acceptedHashes = new Set(
    catalog?.evidence
      .filter((e) => accepted.some((i) => (i.evidence_ids ?? []).includes(e.id)))
      .map((e) => e.source_content_hash),
  );
  const pending = [...pdfHashes].filter((hash) => !acceptedHashes.has(hash)).length;
  const materials = materialPages.flatMap((q) =>
    q.data?.kind === 'material_use' ? q.data.items : [],
  );
  const snapshots = history.data?.items.filter((item) => item.namespace === 'base');
  const snapshotId = chosenSnapshot || snapshots?.[0]?.id;
  const snapshot = useQuery({
    queryKey: ['overview-calculation', snapshotId],
    enabled: !!snapshotId,
    queryFn: async ({ signal }) => {
      const result = (
        await api.call('getCalculationSummary', { path: { id: snapshotId! }, signal })
      ).data;
      if (result.project_id !== project.project_id) throw new Error('Izračun ne pripada projektu.');
      return result;
    },
  });
  const error =
    resources.error ??
    datasets.find((d) => d.error)?.error ??
    materialPages.find((d) => d.error)?.error;
  const pendingInputs =
    resources.isPending ||
    datasets.some((d) => d.isPending) ||
    materialPages.some((d) => d.isPending);
  const modules = scope?.module_refs.map((m) => m.module_id).join(', ');
  return (
    <div className="project-overview">
      <h1 className="sr-only">{t('Pregled projekta')}</h1>
      <div className="overview-model-link">
        <Link to="../model">
          <Layers3 size={17} aria-hidden="true" />
          {t('Odpri 3D model in materialne scenarije')}
          <ArrowUpRight size={15} aria-hidden="true" />
        </Link>
      </div>
      <ErrorNotice
        error={error}
        retry={() => {
          void resources.refresh();
          void Promise.all(datasets.map((d) => d.refetch()));
          void Promise.all(materialPages.map((d) => d.refetch()));
        }}
      />
      {pendingInputs ? (
        <Busy>{t('Nalagam pripete vhode in dokazila …')}</Busy>
      ) : error ? null : (
        <>
          <dl className="review-ledger">
            <div>
              <dt>
                <DepthSymbol icon={Layers3} />
                <span>{t('Izbrani moduli')}</span>
              </dt>
              <dd>{modules || t('Obseg še ni določen')}</dd>
              <Link to="../scope">
                {t('Preveri obseg ')}
                <ArrowRight size={13} aria-hidden="true" />
              </Link>
            </div>
            <div>
              <dt>
                <DepthSymbol icon={Package} />
                <span>{t('Materialne postavke')}</span>
              </dt>
              <dd>
                {materials.length}
                {materialPages.some((q) => q.data?.next_cursor) ? '+' : ''}
              </dd>
              <Link to="../inventory">
                {t('Odpri popis ')}
                <ArrowRight size={13} aria-hidden="true" />
              </Link>
            </div>
            <div>
              <dt>
                <DepthSymbol icon={FileCheck2} />
                <span>{t('Potrjeni faktorji / PDF viri')}</span>
              </dt>
              <dd>
                {accepted.length} <span>/ {pdfHashes.size}</span>
              </dd>
              <Link to="../sources">
                {t('Viri in dokazila ')}
                <ArrowRight size={13} aria-hidden="true" />
              </Link>
            </div>
            <div className={pending ? 'ledger-attention' : ''}>
              <dt>
                <DepthSymbol icon={FileClock} />
                <span>{t('PDF brez potrjenega faktorja')}</span>
              </dt>
              <dd>{pending}</dd>
              <Link to="../sources">
                {t('Preglej odprte vire ')}
                <ArrowRight size={13} aria-hidden="true" />
              </Link>
            </div>
          </dl>
          <div className="dossier-layout">
            <Panel className="flush product-dossier">
              <div className="panel-padding">
                <h2>
                  <DepthSymbol icon={Layers3} />
                  {t('Proizvodi in EPD-dokazila')}
                </h2>
                <p className="muted">
                  {t('Izberi proizvod za pregled deklarirane osnove, pogojev in izvirnika.')}
                </p>
              </div>
              <DataTable
                caption={t('Projektni EPD proizvodi')}
                minTableWidth={610}
                emptyContent={
                  <div className="overview-table-empty">
                    <span className="epd-sheet" aria-hidden="true">
                      <FileText size={25} strokeWidth={1.4} />
                      <span>{t('EPD')}</span>
                    </span>
                    <strong>{t('EPD-proizvodi še niso dodani.')}</strong>
                    <span>{t('Dodaj EPD in preglej predlagane podatke.')}</span>
                  </div>
                }
                data={products}
                columns={[
                  {
                    key: 'name',
                    title: 'Proizvod',
                    heading: <ColumnLabel icon={Package}>{t('Proizvod')}</ColumnLabel>,
                    value: (p) => p.name,
                    render: (p) => (
                      <button
                        className="text-link product-selector"
                        aria-pressed={p.id === product?.id}
                        onClick={() => setSelected(p.id)}
                      >
                        {p.name}
                      </button>
                    ),
                  },
                  {
                    key: 'declaration',
                    title: 'EPD',
                    heading: <ColumnLabel icon={FileText}>{t('EPD')}</ColumnLabel>,
                    value: (p) =>
                      catalog?.declarations
                        .filter((d) => p.declaration_revision_ids.includes(d.id))
                        .map((d) => d.program_document_id)
                        .join(', ') ?? '',
                  },
                  {
                    key: 'basis',
                    title: 'Osnova',
                    heading: <ColumnLabel icon={Ruler}>{t('Osnova')}</ColumnLabel>,
                    value: (p) => `${p.reference_basis.quantity} ${p.reference_basis.unit.unit_id}`,
                  },
                  {
                    key: 'review',
                    title: 'Pregled faktorjev',
                    heading: <ColumnLabel icon={BadgeCheck}>{t('Pregled faktorjev')}</ColumnLabel>,
                    value: (p) =>
                      catalog?.impacts
                        .filter((i) => i.product_variant_id === p.product_variant_id)
                        .map((i) => i.status.review)
                        .join(', ') ?? '',
                    render: (p) => (
                      <>
                        {catalog?.impacts
                          .filter((i) => i.product_variant_id === p.product_variant_id)
                          .map((i) => (
                            <State key={i.id} value={i.status.review} />
                          ))}
                      </>
                    ),
                  },
                ]}
              />
            </Panel>
            <Panel className="evidence-inspector" aria-label={t('Izbrani proizvod in dokazila')}>
              <h2>
                <DepthSymbol icon={FileSearch} />
                {t(' Izbrani proizvod')}
              </h2>
              {product ? (
                <>
                  <h3>{product.name}</h3>
                  <dl className="inspection-facts">
                    <div>
                      <dt>{t('Deklaracija')}</dt>
                      <dd>{declaration?.program_document_id ?? t('Ni povezane deklaracije')}</dd>
                    </div>
                    <div>
                      <dt>{t('Deklarirana osnova')}</dt>
                      <dd>
                        {product.reference_basis.quantity} {product.reference_basis.unit.unit_id}
                      </dd>
                    </div>
                    {declaration && (
                      <>
                        <div>
                          <dt>{t('Standard')}</dt>
                          <dd>{declaration.standard_references.join('; ')}</dd>
                        </div>
                        <div>
                          <dt>{t('Veljavnost deklaracije')}</dt>
                          <dd>
                            {declaration.valid_from} — {declaration.valid_until}
                          </dd>
                        </div>
                      </>
                    )}
                  </dl>
                  {impacts.map((impact) => (
                    <div className="inspector-factor" key={impact.id}>
                      <div>
                        <strong>{impact.indicator_id}</strong>
                        <State value={impact.status.review} />
                      </div>
                      <p>
                        <strong>{impact.value ?? impact.raw_value}</strong>{' '}
                        {impact.numerator_unit.unit_id} / {impact.reference_basis.quantity}{' '}
                        {impact.reference_basis.unit.unit_id}
                      </p>
                      <small>
                        {impact.covered_module_ids.join(', ')} · {impact.status.representativeness}
                      </small>
                    </div>
                  ))}
                  <details className="technical">
                    <summary>{t('Pogoji uporabe')}</summary>
                    <ul className="condition-list">
                      {product.reference_basis.conditions.map((c, index) => (
                        <li key={index}>
                          <strong>{c.property_id}</strong>: {String(c.value)}
                        </li>
                      ))}
                      {product.properties.map((c) => (
                        <li key={c.property_id}>
                          <strong>{c.property_id}</strong>: {String(c.value)}
                        </li>
                      ))}
                    </ul>
                    {impacts.map((i) => (
                      <p className="prewrap" key={i.id}>
                        {i.source_scenario_id}
                      </p>
                    ))}
                  </details>
                  <div className="evidence-actions">
                    {evidence.map((e) => (
                      <Button asChild variant="outline" key={e.id}>
                        <Link to={`../sources?evidence=${e.id}`}>
                          {t('Odpri izvirnik')}
                          {e.locator.kind === 'pdf'
                            ? t(' · str. {0}', { 0: e.locator.page_index + 1 })
                            : ''}
                          <ArrowUpRight size={15} aria-hidden="true" />
                        </Link>
                      </Button>
                    ))}
                  </div>
                  {!evidence.length && (
                    <Notice tone="warning">
                      {t('Za izbrani proizvod ni povezave do dokazila faktorja.')}
                    </Notice>
                  )}
                  <p className="muted inspection-revision">
                    {t('Revizija ')}
                    <Hash value={product.content_hash} />
                  </p>
                </>
              ) : (
                <OverviewEmpty
                  icon={ScanLine}
                  title={t('Ni projektnih proizvodov')}
                  action={
                    <Button asChild>
                      <Link to="../sources">{t('Dodaj EPD')}</Link>
                    </Button>
                  }
                >
                  {t('Predloge preveri v izvirniku in potrdi pred uporabo.')}
                </OverviewEmpty>
              )}
            </Panel>
          </div>
        </>
      )}
      <Panel className="snapshot-ledger" aria-label={t('Rezultat projekta')}>
        <ErrorNotice
          error={history.error ?? snapshot.error}
          retry={() => {
            void history.refetch();
            void snapshot.refetch();
          }}
        />
        {history.isPending ? (
          <Busy>{t('Nalagam zgodovino …')}</Busy>
        ) : snapshots?.length ? (
          <>
            <label className="snapshot-picker">
              {t('Posnetek')}
              <select value={snapshotId} onChange={(e) => setChosenSnapshot(e.target.value)}>
                {snapshots.map((item) => (
                  <option key={item.id} value={item.id}>
                    {new Date(item.created_at).toLocaleString(getLocale())} · {item.id.slice(0, 8)}
                  </option>
                ))}
              </select>
            </label>
            {snapshot.isPending ? (
              <Busy>{t('Nalagam rezultat …')}</Busy>
            ) : (
              snapshot.data && (
                <div className="snapshot-values">
                  {snapshot.data.report_totals.map((total) => (
                    <div key={total.report_set_id}>
                      <strong>
                        {total.known_total_kgco2e} <small>{t('kg CO₂e')}</small>
                      </strong>
                      <span>
                        {total.complete
                          ? t('Zahtevani poročilni sklop')
                          : t('Znani del · nepopolna pokritost')}
                      </span>
                    </div>
                  ))}
                  <Button asChild variant="outline">
                    <Link to={`../results?snapshot=${snapshotId}&namespace=base`}>
                      {t('Odpri rezultat ')}
                      <ArrowUpRight size={15} aria-hidden="true" />
                    </Link>
                  </Button>
                </div>
              )
            )}
          </>
        ) : (
          <OverviewEmpty
            icon={Calculator}
            title={t('Izračun še ni shranjen')}
            action={
              <Button asChild>
                <Link to="../matching">{t('Preglej povezave')}</Link>
              </Button>
            }
          >
            {t('Pred izračunom potrdi podatke, količine in povezave.')}
          </OverviewEmpty>
        )}
        {history.data?.next_cursor && (
          <Button variant="outline" onClick={history.loadNext} disabled={history.isLoadingMore}>
            {t('Naloži starejše izračune')}
          </Button>
        )}
      </Panel>
    </div>
  );
}
