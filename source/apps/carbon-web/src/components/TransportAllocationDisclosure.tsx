import { t, useLocale } from '../i18n';
import { useEffect, useMemo, useRef, useState } from 'react';
import { Link } from 'react-router';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { Button, Busy, ErrorNotice, Hash, Notice } from './ui';
import { DataTable } from './DataTable';
import {
  appendTransportAllocationPage,
  transportAllocationKey,
} from '../domain/transportAllocation';
import type {
  TransportAllocationTarget,
  TransportAllocationView,
} from '../domain/transportAllocation';

export function TransportAllocationDisclosure({
  target,
  products = [],
}: {
  target: TransportAllocationTarget;
  products?: readonly Base.ProductRevision[];
}) {
  useLocale();
  const { api } = useApp();
  const key = transportAllocationKey(target);
  const [opened, setOpened] = useState(false);
  const [state, setState] = useState<{ key: string; view: TransportAllocationView }>();
  const [error, setError] = useState<unknown>();
  const [loading, setLoading] = useState(false);
  const request = useRef<{ key: string; generation: number; controller?: AbortController }>({
    key,
    generation: 0,
  });
  const labels = useMemo(() => new Map(products.map((p) => [p.id, p])), [products]);
  const visible = state?.key === key ? state.view : undefined;
  if (request.current.key !== key) {
    request.current.controller?.abort();
    request.current = { key, generation: request.current.generation + 1 };
  }
  useEffect(() => {
    setOpened(false);
    setState(undefined);
    setError(undefined);
    setLoading(false);
    return () => {
      request.current.controller?.abort();
      request.current.generation++;
    };
  }, [key]);
  async function load(previous?: TransportAllocationView) {
    request.current.controller?.abort();
    const controller = new AbortController();
    const generation = ++request.current.generation;
    request.current.controller = controller;
    setLoading(true);
    setError(undefined);
    try {
      const result = await api.call('getTransportAllocationPage', {
        path: { snapshot_id: target.snapshotId, stable_line_key: target.line.stable_line_key },
        query: {
          result_hash: target.resultHash,
          limit: 200,
          ...(previous?.nextCursor ? { cursor: previous.nextCursor } : {}),
        },
        ...(previous ? { ifMatch: `"${previous.index.content_hash}"` } : {}),
        signal: controller.signal,
      });
      const view = await appendTransportAllocationPage(target, result.data, previous);
      if (
        !controller.signal.aborted &&
        request.current.key === key &&
        request.current.generation === generation
      )
        setState({ key, view });
    } catch (cause) {
      if (
        !controller.signal.aborted &&
        request.current.key === key &&
        request.current.generation === generation
      ) {
        setState(undefined);
        setError(cause);
      }
    } finally {
      if (request.current.key === key && request.current.generation === generation)
        setLoading(false);
    }
  }
  function toggle() {
    if (opened) {
      request.current.controller?.abort();
      request.current.generation++;
      setOpened(false);
      setState(undefined);
      setError(undefined);
      setLoading(false);
    } else {
      setOpened(true);
      void load();
    }
  }
  return (
    <div className="transport-allocation-view">
      <Button type="button" variant="outline" aria-expanded={opened} onClick={toggle}>
        {t('Razrez pošiljke')}
      </Button>
      {opened && (
        <section aria-label={t('Razrez obstoječe transportne postavke')}>
          <Notice>
            {t('Transportna postavka ostane ')}
            {target.line.result_kgco2e}
            {t(' kg CO₂e. Razrez se v seštevek ne prišteje.')}
          </Notice>
          {loading && <Busy>{t('Preverjam vir in preglede razreza …')}</Busy>}
          <ErrorNotice error={error} />
          {visible && (
            <>
              <p>
                {t('Celotna vožnja: ')}
                <strong>
                  {visible.index.source_result_kgco2e}
                  {t(' kg CO₂e')}
                </strong>
                {t('. Izrecno pregledani deleži pošiljke (')}
                {visible.index.allocation_basis === 'mass'
                  ? t('masna osnova')
                  : visible.index.allocation_basis === 'volume'
                    ? t('prostorninska osnova')
                    : t('namenska pošiljka')}
                ).
              </p>
              <DataTable
                caption={t('Deleži obstoječe vožnje')}
                data={visible.rows}
                columns={[
                  {
                    key: 'scope',
                    title: 'Produkt ali fizični obseg',
                    value: (row) => {
                      const binding = row.scope_binding;
                      if (binding.kind === 'exact_product') {
                        const p = labels.get(binding.product_revision.id);
                        return p?.content_hash === binding.product_revision.content_hash
                          ? p.name
                          : `Produkt ${binding.product_revision.id}`;
                      }
                      return row.physical_scope_id;
                    },
                  },
                  { key: 'share', title: 'Pregledani delež', value: (row) => row.share },
                  { key: 'result', title: 'kg CO₂e', value: (row) => row.allocated_kgco2e },
                ]}
              />
              <p>
                {t('Prikazanih ')}
                {visible.rows.length}
                {t(' od ')}
                {visible.index.row_count}
                {t(' deležev.')}
              </p>
              {visible.nextCursor && (
                <Button
                  type="button"
                  variant="outline"
                  disabled={loading}
                  onClick={() => void load(visible)}
                >
                  {t('Naloži naslednje deleže')}
                </Button>
              )}
              <details>
                <summary>{t('Vir in dokazila razreza')}</summary>
                <p>
                  {t('Vir: ')}
                  <Hash value={visible.index.snapshot.result_hash} />
                  {t('. Razrez:')} <Hash value={visible.index.content_hash} />.
                </p>
                <p>
                  {t('Pregledane revizije pošiljke in odseka:')}{' '}
                  <Hash value={visible.index.shipment_revision.content_hash} />,{' '}
                  <Hash value={visible.index.leg_revision.content_hash} />.
                </p>
                <ul>
                  {visible.index.evidence_refs.map((e) => (
                    <li key={e.id}>
                      <Link to={`../sources?evidence=${encodeURIComponent(e.id)}`}>
                        {t('Dokazilo ')}
                        {e.id}
                      </Link>
                    </li>
                  ))}
                </ul>
                <ul>
                  {visible.index.review_refs.map((r) => (
                    <li key={`${r.namespace}/${r.kind}/${r.revision.id}`}>
                      {t('Pregled ')}
                      {r.revision.id}: <Hash value={r.revision.content_hash} />
                    </li>
                  ))}
                </ul>
                <p>
                  <Link
                    to={`../reports?snapshot=${encodeURIComponent(target.snapshotId)}&namespace=whole_life_inputs_0_3`}
                  >
                    {t('Odpri preglede in razloge uporabljenih vhodov')}
                  </Link>
                </p>
              </details>
            </>
          )}
        </section>
      )}
    </div>
  );
}
