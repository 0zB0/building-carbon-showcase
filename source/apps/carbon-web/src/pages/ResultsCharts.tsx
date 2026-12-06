import { useId, useState } from 'react';
import type { ReactNode } from 'react';
import {
  BarChart3,
  Blocks,
  Box,
  CheckCheck,
  CircleHelp,
  FileCheck2,
  Layers3,
  Leaf,
  Ruler,
  Scale,
  ShieldCheck,
  Workflow,
} from 'lucide-react';
import type { LucideIcon } from 'lucide-react';
import { t, useLocale, getLocale } from '../i18n';
import type { OrganizerVariant } from '../domain/organizerPackage';
import type { QuarryChoice, QuarryStudy } from '../domain/quarryStudy';
import { candidateBlockers, matchedStudyComparison, studyLines } from '../domain/quarryStudy';
import { quantitySummary } from '../domain/resultsEvidence';
import './ResultsCharts.css';

type ChartVariant = Pick<OrganizerVariant, 'id' | 'name' | 'rows' | 'elementCount'> &
  Partial<Pick<OrganizerVariant, 'model'>>;
type Bar = { label: string; value: string | number | null; color?: string; note?: string };
const palette = ['#609dff', '#eea65c', '#4bc8a2', '#b394ee', '#e080a6', '#80bfc9', '#b5bc6e'];
const variantColor = (id: string, index: number) =>
  palette[({ A: 0, B: 1, C: 2 } as Record<string, number>)[id] ?? index % palette.length];
const number = (value: number | string) =>
  new Intl.NumberFormat(getLocale(), { maximumFractionDigits: 2 }).format(Number(value));

function ChartCard({
  title,
  subtitle,
  icon: Icon,
  children,
  wide = false,
}: {
  title: string;
  subtitle?: string;
  icon: LucideIcon;
  children: ReactNode;
  wide?: boolean;
}) {
  return (
    <section className={`results-chart-card${wide ? ' results-chart-wide' : ''}`}>
      <header>
        <span className="results-chart-icon">
          <Icon size={19} aria-hidden="true" />
        </span>
        <div>
          <h3>{title}</h3>
          {subtitle && <p>{subtitle}</p>}
        </div>
      </header>
      {children}
    </section>
  );
}

export function ComparisonBars({
  title,
  rows,
  unit = '',
  maximum = 0,
}: {
  title: string;
  rows: Bar[];
  unit?: string;
  maximum?: number;
}) {
  const numeric = rows.flatMap((row) => (row.value === null ? [] : [Number(row.value)]));
  const min = Math.min(0, ...numeric),
    max = Math.max(maximum, 0, ...numeric);
  const span = max - min || 1;
  const zero = (-min / span) * 100;
  return (
    <figure className="results-bars" aria-label={title}>
      <figcaption className="sr-only">
        {title}
        {unit && ` · ${unit}`}
      </figcaption>
      <ul>
        {rows.map((row, index) => {
          const value = row.value === null ? null : Number(row.value);
          return (
            <li key={`${row.label}:${index}`}>
              <div className="results-bar-caption">
                <span>
                  <i
                    style={{ background: row.color ?? palette[index % palette.length] }}
                    aria-hidden="true"
                  />
                  {row.label}
                </span>
                <strong title={row.value === null ? undefined : String(row.value)}>
                  {value === null
                    ? t('Ni podatka')
                    : `${number(row.value!)}${unit ? ` ${unit}` : ''}`}
                </strong>
              </div>
              <div
                className={`results-bar-track${value === null ? ' results-bar-missing' : ''}`}
                aria-hidden="true"
              >
                {min < 0 && <span className="results-bar-zero" style={{ left: `${zero}%` }} />}
                {value !== null && (
                  <span
                    className="results-bar-fill"
                    style={{
                      left: `${value < 0 ? ((value - min) / span) * 100 : zero}%`,
                      width: `${(Math.abs(value) / span) * 100}%`,
                      background: row.color ?? palette[index % palette.length],
                    }}
                  />
                )}
              </div>
              {row.note && <small>{row.note}</small>}
            </li>
          );
        })}
      </ul>
      <div className="results-bar-axis" aria-hidden="true">
        <span>{number(min)}</span>
        <span>
          {number(max)}
          {unit && ` ${unit}`}
        </span>
      </div>
    </figure>
  );
}

function Donut({
  title,
  segments,
  center,
  note,
}: {
  title: string;
  segments: { label: string; value: number; color: string }[];
  center: string;
  note: string;
}) {
  const id = useId();
  const total = segments.reduce((sum, item) => sum + item.value, 0);
  let offset = 0;
  return (
    <figure className="results-donut" aria-label={title}>
      <div className="results-donut-drawing">
        <svg viewBox="0 0 140 140" role="img" aria-labelledby={id}>
          <title id={id}>
            {title}: {segments.map((item) => `${item.label} ${item.value}`).join(', ')}
          </title>
          <circle cx="70" cy="70" r="54" className="results-donut-base" />
          {segments.map((item) => {
            const length = total ? (item.value / total) * 100 : 0;
            const start = offset;
            offset += length;
            return (
              <circle
                key={item.label}
                cx="70"
                cy="70"
                r="54"
                pathLength="100"
                fill="none"
                stroke={item.color}
                strokeWidth="13"
                strokeDasharray={`${length} ${100 - length}`}
                strokeDashoffset={-start}
                transform="rotate(-90 70 70)"
              />
            );
          })}
          <text x="70" y="70" textAnchor="middle" className="results-donut-number">
            {center}
          </text>
          <text x="70" y="88" textAnchor="middle" className="results-donut-note">
            {note}
          </text>
        </svg>
      </div>
      <figcaption>
        <strong>{title}</strong>
        <ul>
          {segments.map((item) => (
            <li key={item.label}>
              <i style={{ background: item.color }} aria-hidden="true" />
              <span>{item.label}</span>
              <b>{item.value}</b>
            </li>
          ))}
        </ul>
      </figcaption>
    </figure>
  );
}

function VariantLegend({ variants }: { variants: ChartVariant[] }) {
  return (
    <div className="results-chart-legend">
      {variants.map((variant, index) => (
        <span key={variant.id}>
          <i style={{ background: variantColor(variant.id, index) }} aria-hidden="true" />
          {variant.name}
        </span>
      ))}
    </div>
  );
}

export function SourceComparisonCharts({ variants }: { variants: ChartVariant[] }) {
  useLocale();
  const hasModels = variants.every((variant) => variant.model);
  const quantities = (field: 'volume' | 'mass') =>
    variants.map((variant, index) => {
      const summary = quantitySummary(variant.rows, field);
      return {
        label: variant.name,
        value: summary.total,
        color: variantColor(variant.id, index),
        note: t('{0}/{1} vrstic s podatkom', { 0: summary.known, 1: variant.rows.length }),
      };
    });
  const counts = (get: (variant: ChartVariant) => number) =>
    variants.map((variant, index) => ({
      label: variant.name,
      value: get(variant),
      color: variantColor(variant.id, index),
    }));
  const kinds = [
    ...new Set(
      variants.flatMap((variant) => variant.model?.elements.map((element) => element.kind) ?? []),
    ),
  ];
  return (
    <section className="results-visual-section" aria-labelledby="results-source-charts">
      <div className="results-visual-heading">
        <BarChart3 size={24} aria-hidden="true" />
        <div>
          <h2 id="results-source-charts">{t('Variante na enem mestu')}</h2>
          <p>
            {t(
              'Primerjava izvornih količin in sestav. Znane količine niso potrjen ogljični odtis.',
            )}
          </p>
        </div>
        <span className="badge">IFC + Excel</span>
      </div>
      <VariantLegend variants={variants} />
      <div className="results-chart-grid">
        <ChartCard title={t('Primerjava mase')} subtitle={t('Znani del popisa · kg')} icon={Scale}>
          <ComparisonBars title={t('Primerjava mase')} rows={quantities('mass')} unit="kg" />
        </ChartCard>
        <ChartCard
          title={t('Primerjava prostornine')}
          subtitle={t('Znani del popisa · m³')}
          icon={Box}
        >
          <ComparisonBars
            title={t('Primerjava prostornine')}
            rows={quantities('volume')}
            unit="m³"
          />
        </ChartCard>
        <ChartCard
          title={t('Materialni sloji')}
          subtitle={t('Število vrstic izvornega popisa')}
          icon={Layers3}
        >
          <ComparisonBars
            title={t('Materialni sloji')}
            rows={counts((variant) => variant.rows.length)}
          />
        </ChartCard>
        <ChartCard
          title={t('Raznolikost materialov')}
          subtitle={t('Različni materiali v posamezni varianti')}
          icon={Blocks}
        >
          <ComparisonBars
            title={t('Raznolikost materialov')}
            rows={counts((variant) => new Set(variant.rows.map((row) => row.material)).size)}
          />
        </ChartCard>
        <ChartCard
          title={t('Pokritost izvornih količin')}
          subtitle={t('Delež vrstic z zapisano količino; prazne vrednosti ostanejo neznane.')}
          icon={FileCheck2}
          wide
        >
          <div className="results-coverage-grid">
            {variants.map((variant, index) => (
              <div key={variant.id} className="results-coverage-variant">
                <h4>
                  <i style={{ background: variantColor(variant.id, index) }} aria-hidden="true" />
                  {variant.name}
                </h4>
                {(['mass', 'volume', 'area'] as const).map((field) => {
                  const summary = quantitySummary(variant.rows, field),
                    percentage = variant.rows.length
                      ? (summary.known / variant.rows.length) * 100
                      : 0;
                  return (
                    <div className="results-coverage-row" key={field}>
                      <span>
                        {field === 'mass'
                          ? t('Masa (kg)')
                          : field === 'volume'
                            ? t('Prostornina (m³)')
                            : t('Površina slojev (m²)')}
                      </span>
                      <strong>
                        {summary.known}/{variant.rows.length}
                      </strong>
                      <div className="results-bar-track" aria-hidden="true">
                        <span
                          className="results-bar-fill"
                          style={{
                            width: `${percentage}%`,
                            background: variantColor(variant.id, index),
                          }}
                        />
                      </div>
                    </div>
                  );
                })}
              </div>
            ))}
          </div>
        </ChartCard>
        <ChartCard
          title={t('Elementi IFC')}
          subtitle={t('Število elementov v posameznem modelu')}
          icon={Workflow}
        >
          <ComparisonBars
            title={t('Elementi IFC')}
            rows={counts((variant) => variant.elementCount)}
          />
        </ChartCard>
        {hasModels && (
          <ChartCard
            title={t('Vrste elementov IFC')}
            subtitle={t('Porazdelitev elementov v izvornih modelih')}
            icon={Blocks}
          >
            <div className="results-stacked-rows">
              {variants.map((variant) => (
                <div key={variant.id}>
                  <div className="results-bar-caption">
                    <span>{variant.name}</span>
                    <strong>{variant.elementCount}</strong>
                  </div>
                  <div className="results-stacked-track">
                    {kinds.map((kind, index) => {
                      const count = variant.model!.elements.filter(
                        (element) => element.kind === kind,
                      ).length;
                      return count ? (
                        <span
                          key={kind}
                          style={{
                            width: `${(count / Math.max(variant.elementCount, 1)) * 100}%`,
                            background: palette[index % palette.length],
                          }}
                          title={`${kind}: ${count}`}
                        >
                          <span>{count}</span>
                        </span>
                      ) : null;
                    })}
                  </div>
                </div>
              ))}
            </div>
            <div className="results-chart-legend">
              {kinds.map((kind, index) => (
                <span key={kind}>
                  <i style={{ background: palette[index % palette.length] }} />
                  {kind}
                </span>
              ))}
            </div>
          </ChartCard>
        )}
        <MaterialMatrix variants={variants} />
      </div>
    </section>
  );
}

function MaterialMatrix({ variants }: { variants: ChartVariant[] }) {
  const [field, setField] = useState<'mass' | 'volume' | 'area'>('mass');
  const [expanded, setExpanded] = useState(false);
  const names = [
    ...new Set(variants.flatMap((variant) => variant.rows.map((row) => row.material))),
  ];
  const totals = names.map((name) => ({
    name,
    cells: variants.map((variant) => {
      const rows = variant.rows.filter((row) => row.material === name);
      return { present: rows.length > 0, ...quantitySummary(rows, field) };
    }),
  }));
  totals.sort(
    (a, b) =>
      Math.max(...b.cells.map((cell) => Number(cell.total ?? 0))) -
      Math.max(...a.cells.map((cell) => Number(cell.total ?? 0))),
  );
  const max = Math.max(
    1,
    ...totals.flatMap((row) => row.cells.map((cell) => Number(cell.total ?? 0))),
  );
  return (
    <ChartCard
      title={t('Materialna slika variant')}
      subtitle={t(
        'Intenzivnost barve kaže količino v izbrani enoti. Odsotnost materiala in manjkajoča količina sta ločeni.',
      )}
      icon={Layers3}
      wide
    >
      <div
        className="results-chart-controls"
        role="group"
        aria-label={t('Enota materialne primerjave')}
      >
        {(['mass', 'volume', 'area'] as const).map((option) => (
          <button
            type="button"
            key={option}
            aria-pressed={field === option}
            onClick={() => setField(option)}
          >
            {option === 'mass' ? 'kg' : option === 'volume' ? 'm³' : 'm²'}
          </button>
        ))}
      </div>
      <div className="results-matrix-scroll">
        <table className="results-matrix">
          <caption className="sr-only">{t('Materialna slika variant')}</caption>
          <thead>
            <tr>
              <th>{t('Material')}</th>
              {variants.map((variant) => (
                <th key={variant.id}>{variant.name}</th>
              ))}
            </tr>
          </thead>
          <tbody>
            {(expanded ? totals : totals.slice(0, 8)).map((row) => (
              <tr key={row.name}>
                <th scope="row">{row.name}</th>
                {row.cells.map((cell, index) => (
                  <td
                    key={variants[index].id}
                    style={
                      cell.total === null
                        ? undefined
                        : {
                            background: `color-mix(in srgb, ${variantColor(variants[index].id, index)} ${10 + (Number(cell.total) / max) * 40}%, transparent)`,
                          }
                    }
                    title={cell.total ?? undefined}
                  >
                    {!cell.present ? (
                      <span className="muted">{t('Ni v varianti')}</span>
                    ) : cell.total === null ? (
                      <span className="results-chart-unknown">
                        <CircleHelp size={14} aria-hidden="true" />
                        {t('Ni podatka')}
                      </span>
                    ) : (
                      <>
                        <strong>{number(cell.total)}</strong>
                        <small>
                          {cell.known}/{cell.known + cell.missing}
                        </small>
                      </>
                    )}
                  </td>
                ))}
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      {names.length > 8 && (
        <button
          type="button"
          className="results-chart-expand"
          aria-expanded={expanded}
          onClick={() => setExpanded(!expanded)}
        >
          {expanded
            ? t('Pokaži manj materialov')
            : t('Prikaži vseh {0} materialov', { 0: names.length })}
        </button>
      )}
      {field === 'area' && (
        <p className="muted">
          {t('Površine slojev se prekrivajo; niso tlorisna površina stavbe.')}
        </p>
      )}
    </ChartCard>
  );
}

export function QuarryComparisonCharts({
  study,
  choices,
}: {
  study: QuarryStudy;
  choices: Record<string, QuarryChoice>;
}) {
  useLocale();
  const [allMaterials, setAllMaterials] = useState(false);
  const candidates = study.materials.flatMap((material) => material.candidates);
  const accepted = study.materials.filter(
    (material) =>
      choices[material.name]?.decision === 'accepted' &&
      material.candidates.some((candidate) => candidate.id === choices[material.name].candidateId),
  ).length;
  const rejected = study.materials.filter(
    (material) =>
      choices[material.name]?.decision === 'rejected' &&
      material.candidates.some((candidate) => candidate.id === choices[material.name].candidateId),
  ).length;
  const lines = studyLines(study, choices);
  const totals = candidates.length;
  const checked = candidates.filter((candidate) => candidate.numericChecked).length;
  const factors = candidates.filter((candidate) => candidate.factor !== null).length;
  const pdfs = candidates.filter((candidate) => candidate.pdf).length;
  const usable = candidates.filter(
    (candidate) => !candidateBlockers(candidate, new Date().toISOString().slice(0, 10)).length,
  ).length;
  const materials = [...study.materials].sort((a, b) => b.candidates.length - a.candidates.length);
  return (
    <section className="results-visual-section" aria-label={t('Vizualni pregled EPD-predlogov')}>
      <div className="results-visual-heading">
        <ShieldCheck size={24} aria-hidden="true" />
        <div>
          <h3>{t('Od predloga do potrditve')}</h3>
          <p>{t('Razpoložljiva dokazila in ročni pregled so prikazani ločeno.')}</p>
        </div>
      </div>
      <div className="results-chart-grid">
        <ChartCard
          title={t('Stanje povezav material–EPD')}
          subtitle={t('Ročne odločitve za materiale')}
          icon={CheckCheck}
        >
          <Donut
            title={t('Stanje povezav material–EPD')}
            center={`${accepted}/${study.materials.length}`}
            note={t('Potrjeno')}
            segments={[
              { label: t('Potrjeno'), value: accepted, color: '#4bc8a2' },
              {
                label: t('Čaka na pregled'),
                value: study.materials.length - accepted - rejected,
                color: '#eea65c',
              },
              { label: t('Zavrnjeno'), value: rejected, color: '#e080a6' },
            ]}
          />
        </ChartCard>
        <ChartCard
          title={t('Številčna preverjenost EPD')}
          subtitle={t('Kandidati, preverjeni v izvirnem dokumentu')}
          icon={FileCheck2}
        >
          <Donut
            title={t('Številčna preverjenost EPD')}
            center={String(checked)}
            note={`/ ${totals} EPD`}
            segments={[
              { label: t('Številčno preverjeno'), value: checked, color: '#609dff' },
              { label: t('Še ni preverjeno'), value: totals - checked, color: '#eea65c' },
            ]}
          />
        </ChartCard>
        <ChartCard
          title={t('Pokritost dokazil EPD')}
          subtitle={t('Kategorije se prekrivajo; ne seštevamo jih.')}
          icon={ShieldCheck}
        >
          <ComparisonBars
            title={t('Pokritost dokazil EPD')}
            rows={[
              { label: t('Zapisane vrednosti faktorja'), value: factors, color: palette[0] },
              { label: t('Kandidati s pripetim PDF-jem'), value: pdfs, color: palette[3] },
              { label: t('Številčno preverjeni kandidati'), value: checked, color: palette[2] },
              { label: t('Brez tehničnih zadržkov'), value: usable, color: palette[1] },
            ]}
          />
          <p className="muted">
            {t('Brez tehničnih zadržkov še ne pomeni potrjene izbire izdelka.')}
          </p>
        </ChartCard>
        <ChartCard
          title={t('Številčna pokritost variant')}
          subtitle={t('Materiali z uporabnim izbranim predlogom / vsi materiali variante')}
          icon={Ruler}
        >
          <ComparisonBars
            title={t('Številčna pokritost variant')}
            maximum={100}
            rows={study.variants.map((variant, index) => {
              const subset = lines.filter((line) => line.variantId === variant.id),
                known = subset.filter((line) => line.total !== null).length;
              return {
                label: variant.name,
                value: subset.length ? (known / subset.length) * 100 : null,
                color: variantColor(variant.id, index),
                note: t('{0}/{1} materialov · informativni predogled', {
                  0: known,
                  1: subset.length,
                }),
              };
            })}
            unit="%"
          />
        </ChartCard>
        <ChartCard
          title={t('EPD-kandidati po materialih')}
          subtitle={t('Število predlogov ne pomeni kakovosti ali potrditve povezave.')}
          icon={Blocks}
          wide
        >
          <ComparisonBars
            title={t('EPD-kandidati po materialih')}
            rows={(allMaterials ? materials : materials.slice(0, 8)).map((material) => ({
              label: material.name,
              value: material.candidates.length,
              color: palette[0],
            }))}
          />
          {materials.length > 8 && (
            <button
              className="results-chart-expand"
              type="button"
              aria-expanded={allMaterials}
              onClick={() => setAllMaterials(!allMaterials)}
            >
              {allMaterials
                ? t('Pokaži manj materialov')
                : t('Prikaži vseh {0} materialov', { 0: materials.length })}
            </button>
          )}
        </ChartCard>
      </div>
    </section>
  );
}

export function GwpComparisonCharts({
  study,
  choices,
}: {
  study: QuarryStudy;
  choices: Record<string, QuarryChoice>;
}) {
  useLocale();
  const groups = matchedStudyComparison(study, studyLines(study, choices));
  if (!groups.length) return null;
  return (
    <div className="results-chart-grid results-gwp-charts">
      {groups.map((group) => (
        <ChartCard
          key={group.method}
          title={t('Primerjava GWP · enak znani obseg')}
          subtitle={group.method}
          icon={Leaf}
        >
          <span className="results-chart-draft">
            <CircleHelp size={14} aria-hidden="true" />
            {t('Osnutek · A1–A3')}
          </span>
          <ComparisonBars
            title={`${t('Primerjava GWP · enak znani obseg')} · ${group.method}`}
            unit="kg CO₂e"
            rows={group.totals.map((total, index) => ({
              label:
                study.variants.find((variant) => variant.id === total.variantId)?.name ??
                total.variantId,
              value: total.total,
              color: variantColor(total.variantId, index),
            }))}
          />
          <p className="results-chart-scope">
            <strong>{t('Vključeni materiali')}: </strong>
            {group.materials.join(', ')}
          </p>
          <p className="muted">
            {t(
              'Delni obseg; graf ne razvršča variant po odtisu celotne stavbe. Negativen A1–A3 za les ni dokaz negativnega odtisa celotnega življenjskega cikla.',
            )}
          </p>
        </ChartCard>
      ))}
    </div>
  );
}
