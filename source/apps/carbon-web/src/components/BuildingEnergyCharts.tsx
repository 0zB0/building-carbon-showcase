import { useId, useState } from 'react';
import type { EnergyMonth, EnergyResult, HeatingKind } from '../domain/buildingEnergy';
import { t, useLocale, getLocale } from '../i18n';
import { Button, Panel } from './ui';

const monthNames = [
  'Jan',
  'Feb',
  'Mar',
  'Apr',
  'Maj',
  'Jun',
  'Jul',
  'Avg',
  'Sep',
  'Okt',
  'Nov',
  'Dec',
];
const format = (n: number | null, digits = 0) =>
  n === null
    ? '—'
    : new Intl.NumberFormat(getLocale(), {
        maximumFractionDigits: digits,
      }).format(n);
type Series = { name: string; color: string; values: (number | null)[] };
export function LineChart({
  labels,
  series,
  unit,
  title,
}: {
  labels: string[];
  series: Series[];
  unit: string;
  title: string;
}) {
  const tooltipId = useId();
  const [active, setActive] = useState<{ series: number; index: number } | null>(null);
  const activeSeries = active ? series[active.series] : undefined;
  const activeValue = active && activeSeries ? activeSeries.values[active.index] : null;
  const values = series.flatMap((s) => s.values.filter((n): n is number => n !== null));
  if (!values.length) return <p>{t('Za ta graf še ni vnesenih podatkov.')}</p>;
  const low = Math.min(0, ...values),
    high = Math.max(1, ...values),
    w = 680,
    h = 230;
  const x = (index: number) => 64 + (index * (w - 94)) / Math.max(1, labels.length - 1);
  const y = (n: number) => 20 + ((high - n) / (high - low)) * (h - 66);
  return (
    <>
      <div className="energy-chart-container" onPointerLeave={() => setActive(null)}>
        <svg
          className="energy-line-chart"
          viewBox={`0 0 ${w} ${h}`}
          role="group"
          aria-label={`${title} [${unit}]`}
        >
          <title>
            {title} [{unit}]
          </title>
          {[0, 0.5, 1].map((fraction) => {
            const n = low + fraction * (high - low);
            return (
              <g key={fraction}>
                <line x1={64} x2={w - 30} y1={y(n)} y2={y(n)} className="energy-chart-grid" />
                <text x={56} y={y(n) + 4} textAnchor="end">
                  {format(n)}
                </text>
              </g>
            );
          })}
          {labels.map((label, index) => (
            <text key={label} x={x(index)} y={h - 18} textAnchor="middle">
              {label}
            </text>
          ))}
          {series.map((s, seriesIndex) => {
            let pen = false;
            const path = s.values
              .map((value, index) => {
                if (value === null) {
                  pen = false;
                  return '';
                }
                const segment = `${pen ? 'L' : 'M'}${x(index)},${y(value)}`;
                pen = true;
                return segment;
              })
              .join(' ');
            return (
              <g key={s.name} style={{ color: s.color }}>
                <path
                  className="energy-chart-line"
                  d={path}
                  fill="none"
                  stroke="currentColor"
                  strokeWidth={2.5}
                />
                {s.values.map((value, index) =>
                  value === null ? null : (
                    <g
                      key={index}
                      className="energy-chart-point"
                      role="button"
                      tabIndex={0}
                      aria-label={`${labels[index]} · ${s.name}: ${format(value, 1)} ${unit}`}
                      aria-describedby={
                        active?.series === seriesIndex && active.index === index
                          ? tooltipId
                          : undefined
                      }
                      onPointerEnter={() => setActive({ series: seriesIndex, index })}
                      onFocus={() => setActive({ series: seriesIndex, index })}
                      onBlur={() => setActive(null)}
                      onClick={() => setActive({ series: seriesIndex, index })}
                      onKeyDown={(event) => {
                        if (event.key === 'Escape') setActive(null);
                        if (event.key === 'Enter' || event.key === ' ') {
                          event.preventDefault();
                          setActive({ series: seriesIndex, index });
                        }
                      }}
                    >
                      <circle cx={x(index)} cy={y(value)} r={12} fill="transparent" />
                      <circle
                        className="energy-chart-dot"
                        cx={x(index)}
                        cy={y(value)}
                        r={active?.series === seriesIndex && active.index === index ? 6 : 4}
                        fill="currentColor"
                      />
                    </g>
                  ),
                )}
              </g>
            );
          })}
        </svg>
        {active && activeSeries && activeValue !== null && activeValue !== undefined && (
          <div
            id={tooltipId}
            role="tooltip"
            className="energy-chart-tooltip"
            data-edge={
              active.index === 0 ? 'start' : active.index === labels.length - 1 ? 'end' : 'middle'
            }
            style={{
              left: `${(x(active.index) / w) * 100}%`,
              top: `${(y(activeValue) / h) * 100}%`,
              borderColor: activeSeries.color,
            }}
          >
            <span>
              {labels[active.index]} · {activeSeries.name}
            </span>
            <strong>
              {format(activeValue, 1)} <small>{unit}</small>
            </strong>
          </div>
        )}
      </div>
      <ChartLegend series={series} />
    </>
  );
}

function ChartLegend({ series }: { series: Series[] }) {
  return (
    <div className="energy-chart-legend">
      {series.map((s) => (
        <span key={s.name}>
          <i style={{ background: s.color }} />
          {s.name}
        </span>
      ))}
    </div>
  );
}
export function BuildingEnergyCharts({
  result,
  kind,
  reference,
}: {
  result: EnergyResult;
  kind: HeatingKind;
  reference: EnergyResult | null;
}) {
  useLocale();
  const [seasonal, setSeasonal] = useState(false);
  const buckets = seasonal
    ? [
        [11, 0, 1],
        [2, 3, 4],
        [5, 6, 7],
        [8, 9, 10],
      ]
    : result.months.map((_, i) => [i]);
  const labels = seasonal
    ? [t('Zima'), t('Pomlad'), t('Poletje'), t('Jesen')]
    : monthNames.map((s) => t(s));
  const sum = (getter: (m: EnergyMonth) => number | null, data = result) =>
    buckets.map((indices) => {
      const values = indices.map((i) => getter(data.months[i]));
      return values.some((n) => n === null)
        ? null
        : values.reduce<number>((total, n) => total + n!, 0);
    });
  return (
    <Panel>
      <div className="energy-section-heading">
        <h2>{t('Letni časi, poraba in stroški')}</h2>
        <div className="actions">
          <Button
            variant={seasonal ? 'outline' : 'primary'}
            aria-pressed={!seasonal}
            onClick={() => setSeasonal(false)}
          >
            {t('Po mesecih')}
          </Button>
          <Button
            variant={seasonal ? 'primary' : 'outline'}
            aria-pressed={seasonal}
            onClick={() => setSeasonal(true)}
          >
            {t('Po letnih časih')}
          </Button>
        </div>
      </div>
      <div className="energy-chart-grid-layout" key={seasonal ? 'seasonal' : 'monthly'}>
        <section>
          <h3>{t('Potrebna toplota in hlajenje')}</h3>
          <LineChart
            labels={labels}
            unit="kWh"
            title={t('Potrebna toplota in hlajenje')}
            series={[
              { name: t('Ogrevanje'), color: '#e8844c', values: sum((m) => m.heatingKwh) },
              { name: t('Hlajenje'), color: '#58a6e7', values: sum((m) => m.coolingKwh) },
              {
                name: t('Sanitarna topla voda'),
                color: '#a98ce3',
                values: sum((m) => m.hotWaterKwh),
              },
              {
                name: t('Sončni kolektorji: uporabljena toplota'),
                color: '#7aa95a',
                values: sum((m) => m.solarThermalKwh),
              },
              ...(reference
                ? [
                    {
                      name: t('Primerjava: ogrevanje'),
                      color: '#a8b3bf',
                      values: sum((m) => m.heatingKwh, reference),
                    },
                  ]
                : []),
            ]}
          />
        </section>
        <section>
          <h3>{t('Električno omrežje in sončne celice')}</h3>
          <LineChart
            labels={labels}
            unit="kWh"
            title={t('Električno omrežje in sončne celice')}
            series={[
              {
                name: t('Prevzem iz omrežja'),
                color: '#4c9ac9',
                values: sum((m) => m.systems[kind].gridImportKwh),
              },
              { name: t('Sončne celice'), color: '#d9b84a', values: sum((m) => m.pvKwh) },
              {
                name: t('Oddaja v omrežje'),
                color: '#79b68b',
                values: sum((m) => m.systems[kind].exportKwh),
              },
            ]}
          />
        </section>
        <section>
          <h3>{t('Strošek energije')}</h3>
          <LineChart
            labels={labels}
            unit="EUR"
            title={t('Strošek energije')}
            series={[
              { name: result.label, color: '#e8844c', values: sum((m) => m.systems[kind].costEur) },
              ...(reference
                ? [
                    {
                      name: reference.label,
                      color: '#a8b3bf',
                      values: sum((m) => m.systems[kind].costEur, reference),
                    },
                  ]
                : []),
            ]}
          />
        </section>
        <section>
          <h3>{t('Poraba vode')}</h3>
          <LineChart
            labels={labels}
            unit="m³"
            title={t('Poraba vode')}
            series={[{ name: t('Voda'), color: '#58b9c6', values: sum((m) => m.waterM3) }]}
          />
        </section>
      </div>
      <details className="technical">
        <summary>{t('Mesečne vrednosti grafov')}</summary>
        <div className="energy-table-scroll">
          <table>
            <caption>{t('Mesečni rezultati energijske simulacije')}</caption>
            <thead>
              <tr>
                {[
                  t('Mesec'),
                  t('Zunanja temperatura [°C]'),
                  t('Ogrevanje [kWh]'),
                  t('Hlajenje [kWh]'),
                  t('Omrežje [kWh]'),
                  t('Strošek energije [EUR]'),
                  t('Voda [m³]'),
                  t('Strošek vode [EUR]'),
                ].map((s) => (
                  <th key={s}>{s}</th>
                ))}
              </tr>
            </thead>
            <tbody>
              {result.months.map((m, i) => (
                <tr key={m.month}>
                  <th>{t(monthNames[i])}</th>
                  {[
                    m.meanTemperatureC,
                    m.heatingKwh,
                    m.coolingKwh,
                    m.systems[kind].gridImportKwh,
                    m.systems[kind].costEur,
                    m.waterM3,
                    m.waterCostEur,
                  ].map((n, j) => (
                    <td key={j}>{format(n, 1)}</td>
                  ))}
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </details>
    </Panel>
  );
}
