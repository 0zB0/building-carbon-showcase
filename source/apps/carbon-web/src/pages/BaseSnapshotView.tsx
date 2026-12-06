import { t, useLocale, getLocale } from '../i18n';
import { useEffect, useRef } from 'react';
import { Link } from 'react-router';
import { useMutation } from '@tanstack/react-query';
import type { Ui } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useCalculationCoverage, useCalculationLines } from '../data';
import { DataTable } from '../components/DataTable';
import { AveragePeriodDisclosure } from '../components/AveragePeriodDisclosure';
import {
  Busy,
  Button,
  ErrorNotice,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  State,
} from '../components/ui';
import { downloadBlob } from '../domain/canonical';

export function BaseSnapshotView({ snapshot }: { snapshot: Ui.CalculationSummary }) {
  useLocale();
  const { project } = useProject();
  if (snapshot.project_id !== project.project_id)
    return (
      <Notice tone="warning">
        {t('Izbrani posnetek pripada drugemu projektu. Odpri ga v njegovem projektnem kontekstu.')}
      </Notice>
    );
  return <SummaryContents key={`${snapshot.id}:${snapshot.result_hash}`} snapshot={snapshot} />;
}
function SummaryContents({ snapshot }: { snapshot: Ui.CalculationSummary }) {
  useLocale();
  const { api } = useApp();
  const lines = useCalculationLines(snapshot);
  const cells = useCalculationCoverage(snapshot, 'cells');
  const limitations = useCalculationCoverage(snapshot, 'limitations');
  const excluded = useCalculationCoverage(snapshot, 'excluded_scope_ids');
  const controller = useRef<AbortController | null>(null);
  useEffect(() => () => controller.current?.abort(), []);
  const download = useMutation({
    mutationFn: async () => {
      controller.current?.abort();
      const abort = new AbortController();
      controller.current = abort;
      try {
        return await api.calculationFile(snapshot.id, snapshot.result_hash, abort.signal);
      } finally {
        if (controller.current === abort) controller.current = null;
      }
    },
    onSuccess: (blob) => downloadBlob(blob, `calculation-${snapshot.id}.json`),
  });
  const rows = lines.data?.pages.flatMap((p) => p.items) ?? [];
  const coverage = cells.data?.pages.flatMap((p) => (p.kind === 'cells' ? p.items : [])) ?? [];
  const notes =
    limitations.data?.pages.flatMap((p) => (p.kind === 'limitations' ? p.items : [])) ?? [];
  const excludedIds =
    excluded.data?.pages.flatMap((p) => (p.kind === 'excluded_scope_ids' ? p.items : [])) ?? [];
  return (
    <>
      <Panel>
        <div className="panel-heading">
          <div>
            <h2>{t('Objavljeni rezultat')}</h2>
            <p>
              {new Date(snapshot.created_at).toLocaleString(getLocale())}
              {t(' · Osnovni izračun')}
            </p>
          </div>
          <State value={snapshot.state} />
        </div>
        {snapshot.newer_changes_available && (
          <Notice tone="warning">
            {t('Na voljo so novejši vhodi. Ta rezultat ostaja pripet na prikazani posnetek.')}
          </Notice>
        )}
        <div className="result-grid">
          {snapshot.report_totals.map((total) => (
            <div className="result-card" key={total.report_set_id}>
              <p>{t(total.label)}</p>
              <strong>
                {total.known_total_kgco2e}
                <small>{t('kg CO₂e')}</small>
              </strong>
              <span>
                {total.complete
                  ? t('Celoten zahtevani sklop')
                  : t('Znani del · nepopolna pokritost')}
              </span>
            </div>
          ))}
        </div>
        <p className="muted">
          {t(
            'Manjkajoče vrednosti niso ničle. Modul D se prikazuje ločeno v svojem poročilnem sklopu.',
          )}
        </p>
        <div className="inline-meta">
          {t('Rezultat ')}
          <Hash value={snapshot.result_hash} />
          {t(' · Vhod ')}
          <Hash value={snapshot.input_hash} />
        </div>
        <div className="button-row">
          <Button asChild variant="outline">
            <Link to={`../reports?snapshot=${snapshot.id}&namespace=base`}>
              {t('Pripravi osnutek poročila')}
            </Link>
          </Button>
          <Button variant="outline" disabled={download.isPending} onClick={() => download.mutate()}>
            {t('Prenesi polni posnetek JSON')}
          </Button>
          {download.isPending && (
            <Button variant="outline" onClick={() => controller.current?.abort()}>
              {t('Prekliči prenos')}
            </Button>
          )}
        </div>
        <ErrorNotice
          error={
            download.error instanceof DOMException && download.error.name === 'AbortError'
              ? null
              : download.error
          }
        />
      </Panel>
      <AveragePeriodDisclosure
        key={`${snapshot.id}/${snapshot.result_hash}`}
        snapshotId={snapshot.id}
        resultHash={snapshot.result_hash}
      />
      <Panel className="flush">
        <div className="panel-padding">
          <h2>{t('Sledljive računske vrstice')}</h2>
          <p>
            {t('Naloženo ')}
            {rows.length}
            {t(' od ')}
            {snapshot.line_count}
            {t(' vrstic.')}
          </p>
          <ErrorNotice error={lines.error} />
          {lines.isSuccess && !lines.hasNextPage && rows.length !== snapshot.line_count && (
            <Notice tone="warning">
              {t(
                'Nabor vrstic ni popoln glede na pripeti povzetek. Znova preberi rezultat pred preverjanjem računske knjige.',
              )}
            </Notice>
          )}
          {lines.isPending && <Busy />}
        </div>
        <DataTable
          caption={t('Računska knjiga vplivov')}
          data={rows}
          columns={[
            { key: 'module', title: 'Modul', value: (r) => r.reporting_module_id },
            {
              key: 'activity',
              title: 'Aktivnost',
              value: (r) => `${r.activity.value} ${r.activity.unit.unit_id}`,
            },
            { key: 'result', title: 'kg CO₂e', value: (r) => r.result_kgco2e },
            { key: 'factor', title: 'Faktor', value: (r) => r.factor_observation_id },
            {
              key: 'proof',
              title: 'Dokazila',
              value: (r) => r.evidence_ids.join(', '),
              render: (r) => (
                <details>
                  <summary>
                    {r.evidence_ids.length}
                    {t(' dokazil')}
                  </summary>
                  {r.evidence_ids.map((e) => (
                    <p key={e}>
                      <code>{e}</code>
                    </p>
                  ))}
                </details>
              ),
            },
          ]}
        />
        {lines.hasNextPage && (
          <Button
            variant="outline"
            disabled={lines.isFetchingNextPage}
            onClick={() => void lines.fetchNextPage()}
          >
            {t('Naloži naslednje računske vrstice')}
          </Button>
        )}
      </Panel>
      <Panel>
        <h2>{t('Pokritost in omejitve')}</h2>
        <State
          value={
            snapshot.coverage.completeness === 'complete'
              ? 'current'
              : snapshot.coverage.completeness
          }
        />
        <p>
          {snapshot.coverage.material_use_count}
          {t(' materialnih postavk ·')} {snapshot.coverage.unknown_mass_count}
          {t(' postavk z neznano maso')}
        </p>
        <ErrorNotice error={cells.error ?? limitations.error ?? excluded.error} />
        {(cells.isPending || limitations.isPending || excluded.isPending) && <Busy />}
        {notes.map((note, i) => (
          <Notice key={i} tone="warning">
            {t(note)}
          </Notice>
        ))}
        {limitations.hasNextPage && (
          <Button
            variant="outline"
            disabled={limitations.isFetchingNextPage}
            onClick={() => void limitations.fetchNextPage()}
          >
            {t('Naloži naslednje omejitve')}
          </Button>
        )}
        <DataTable
          caption={t('Pokritost po obsegu in modulu')}
          data={coverage}
          columns={[
            { key: 'scope', title: 'Obseg', value: (r) => r.scope_id },
            { key: 'module', title: 'Modul', value: (r) => r.module.module_id },
            { key: 'state', title: 'Pokritost', value: (r) => r.state },
            { key: 'reason', title: 'Razlog', value: (r) => r.reason ?? '—' },
          ]}
        />
        <p>
          {t('Naloženih ')}
          {coverage.length}
          {t(' od ')}
          {snapshot.coverage.coverage_cell_count}
          {t(' celic pokritosti.')}
        </p>
        {cells.hasNextPage && (
          <Button
            variant="outline"
            disabled={cells.isFetchingNextPage}
            onClick={() => void cells.fetchNextPage()}
          >
            {t('Naloži naslednjo pokritost')}
          </Button>
        )}
        {!!snapshot.coverage.excluded_scope_count && (
          <>
            <h3>{t('Izključeni obsegi')}</h3>
            <ul>
              {excludedIds.map((id) => (
                <li key={id}>
                  <code>{id}</code>
                </li>
              ))}
            </ul>
            {excluded.hasNextPage && (
              <Button
                variant="outline"
                disabled={excluded.isFetchingNextPage}
                onClick={() => void excluded.fetchNextPage()}
              >
                {t('Naloži naslednje izključene obsege')}
              </Button>
            )}
          </>
        )}
        <JsonDetails title={t('Povzetek pripetega posnetka')} value={snapshot} />
      </Panel>
    </>
  );
}
