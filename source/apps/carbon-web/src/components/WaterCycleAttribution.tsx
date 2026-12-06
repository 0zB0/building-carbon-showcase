import { t, useLocale } from '../i18n';
import { useState } from 'react';
import type { WaterCycleRt } from '@building-carbon/contracts';
import { Button, Hash, Notice } from './ui';

const processLabels = {
  internal_pumping: 'Notranje črpanje',
  internal_treatment: 'Notranja obdelava',
  water_infrastructure: 'Vodna infrastruktura',
} as const;

export function WaterCycleAttribution({ view }: { view: WaterCycleRt.AttributionView }) {
  useLocale();
  const [page, setPage] = useState(0);
  const rows = [
    ...view.ports.map((p) => ({
      id: p.port_id,
      path:
        p.role === 'external_supply'
          ? `Zunanji dovod → ${p.node_id}`
          : `${p.node_id} → odpadna voda`,
      quantity: p.quantity_m3,
      result: p.lines.length
        ? p.lines.map((line) => `${line.report_set_id}: ${line.result_kgco2e} kg CO₂e`).join('; ')
        : `${p.expected_kgco2e} kg CO₂e (predogled)`,
      factor: p.factor_revision.content_hash,
      source: true,
    })),
    ...view.internal_transfers.map((p) => ({
      id: p.transfer_id,
      path: `${p.from_node_id} → ${p.to_node_id}`,
      quantity: p.quantity_m3,
      result: '',
      factor: '',
      source: false,
    })),
  ];
  const offset = Math.min(page * 100, Math.max(0, Math.ceil(rows.length / 100) - 1) * 100);
  return (
    <>
      <div className="water-metrics">
        <div>
          <span>{t('Zunanji dovod')}</span>
          <strong>
            {view.external_inflow_m3}
            {t(' m³')}
          </strong>
        </div>
        <div>
          <span>{t('Odpadna voda')}</span>
          <strong>
            {view.wastewater_outflow_m3}
            {t(' m³')}
          </strong>
        </div>
        <div>
          <span>{t('Izgube')}</span>
          <strong>
            {view.loss_m3}
            {t(' m³')}
          </strong>
        </div>
        <div>
          <span>{t('Zaloga na začetku / koncu')}</span>
          <strong>
            {view.opening_stock_m3} / {view.closing_stock_m3}
            {t(' m³')}
          </strong>
        </div>
      </div>
      <p>
        {t('Obseg: ')}
        {view.scope_id}
        {t('. Obdobje: ')}
        {view.interval.start}–{view.interval.end}
        {t('. Preostanek bilance: ')}
        {view.balance_residual_m3}
        {t(' m³.')}
      </p>
      <div className="table-scroll">
        <table>
          <thead>
            <tr>
              <th>{t('Pot vode')}</th>
              <th>{t('Količina')}</th>
              <th>{t('Prispevek po poročilu')}</th>
              <th>{t('Sledljivost')}</th>
            </tr>
          </thead>
          <tbody>
            {rows.slice(offset, offset + 100).map((row, i) => (
              <tr key={`${row.source}/${row.id}`}>
                <td>{row.path}</td>
                <td>
                  {row.quantity}
                  {t(' m³')}
                </td>
                <td>{row.source ? row.result : t('Notranja ponovna uporaba')}</td>
                <td>{row.factor ? <Hash value={row.factor} /> : `Prenos ${offset + i + 1}`}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      {rows.length > 100 && (
        <div className="actions">
          <Button
            variant="outline"
            disabled={offset === 0}
            onClick={() => setPage(Math.max(0, page - 1))}
          >
            {t('Prejšnje poti')}
          </Button>
          <span>
            {offset + 1}–{Math.min(offset + 100, rows.length)}
            {t(' od ')}
            {rows.length}
          </span>
          <Button
            variant="outline"
            disabled={offset + 100 >= rows.length}
            onClick={() => setPage(page + 1)}
          >
            {t('Naslednje poti')}
          </Button>
        </div>
      )}
      <Notice>
        {t(
          'Ta bilanca prikazuje zunanje tokove in notranjo ponovno uporabo. Samostojno ne dodaja vrstic v izračun. Numerični lastniki emisij so pregledani zunanji dovodi in odtoki. Pokritost je delna.',
        )}
      </Notice>
      <ul>
        {view.unmodeled_processes.map((p) => (
          <li key={p.process}>
            <strong>{t(processLabels[p.process])}:</strong> {t(p.reason)}
          </li>
        ))}
      </ul>
    </>
  );
}
