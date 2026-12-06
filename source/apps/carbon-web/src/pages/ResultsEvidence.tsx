import { useState } from 'react';
import type { ReactNode } from 'react';
import { Link } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import { useApp } from '../auth';
import { useProject } from '../App';
import { Busy, Button, ErrorNotice, Notice, Panel } from '../components/ui';
import { t, useLocale } from '../i18n';
import type { OrganizerPackage, OrganizerVariant } from '../domain/organizerPackage';
import type { WorkbenchArtifact } from '../domain/workbenchPersistence';
import type { QuarryChoice, QuarryStudy } from '../domain/quarryStudy';
import { candidateBlockers, matchedStudyComparison, studyLines } from '../domain/quarryStudy';
import { quantitySummary, relatedQuarryStudies } from '../domain/resultsEvidence';
import { downloadBlob } from '../domain/canonical';
import { columnName } from '../domain/workbenchSchedule';
import {
  GwpComparisonCharts,
  QuarryComparisonCharts,
  SourceComparisonCharts,
} from './ResultsCharts';

function EvidenceDetails({ title, children }: { title: string; children: ReactNode }) {
  const [visited, setVisited] = useState(false);
  return (
    <details
      className="results-evidence-details"
      onToggle={(event) => {
        if (event.currentTarget.open) setVisited(true);
      }}
    >
      <summary>{title}</summary>
      {visited && children}
    </details>
  );
}

function SourceDownload({ source, name }: { source: WorkbenchArtifact; name: string }) {
  const { api } = useApp();
  const [error, setError] = useState<unknown>(null);
  const [busy, setBusy] = useState(false);
  return (
    <>
      <Button
        variant="outline"
        disabled={busy}
        onClick={async () => {
          setBusy(true);
          setError(null);
          try {
            downloadBlob(await api.artifact(source.artifact_id, source.content_hash), name);
          } catch (failure) {
            setError(failure);
          } finally {
            setBusy(false);
          }
        }}
      >
        {name}
      </Button>
      <ErrorNotice error={error} />
    </>
  );
}

export function SourceInventory({ data }: { data: OrganizerPackage }) {
  useLocale();
  return (
    <Panel>
      <h2>{t('Podatki, ki jih že imamo')}</h2>
      <p>
        {t(
          'IFC in Excel sta ohranjena za vsako varianto posebej. Količine so povzete iz vrstic Elementi; povzetka Materiali ne prištevamo še enkrat.',
        )}
      </p>
      <SourceComparisonCharts variants={data.variants} />
      <div
        className="results-evidence-table"
        role="region"
        aria-label={t('Pregled izvornih variant')}
        tabIndex={0}
      >
        <table>
          <thead>
            <tr>
              <th>{t('Varianta')}</th>
              <th>IFC</th>
              <th>{t('Elementi IFC')}</th>
              <th>{t('Materialni sloji')}</th>
              <th>{t('Materiali')}</th>
              <th>{t('Prostornina (m³)')}</th>
              <th>{t('Masa (kg)')}</th>
              <th>{t('Prostori IFC')}</th>
            </tr>
          </thead>
          <tbody>
            {data.variants.map((variant) => (
              <tr key={variant.id}>
                <th scope="row">
                  <a href={`#source-variant-${variant.id}`}>{variant.name}</a>
                </th>
                <td>{variant.model.schema}</td>
                <td>{variant.elementCount}</td>
                <td>{variant.rows.length}</td>
                <td>{new Set(variant.rows.map((row) => row.material)).size}</td>
                <td>
                  <Quantity rows={variant.rows} field="volume" />
                </td>
                <td>
                  <Quantity rows={variant.rows} field="mass" />
                </td>
                <td>{variant.model.spaceCount}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      <p className="muted">
        {t(
          'Vsote zajemajo znane vrednosti slojev. Površine slojev se prekrivajo in niso uporabna tlorisna površina. Prazna masa ali prostornina ni nič; pri EPD na m² je lahko merodajna razpoložljiva površina.',
        )}
      </p>
      {data.variants.map((variant) => (
        <div id={`source-variant-${variant.id}`} key={variant.id}>
          <EvidenceDetails title={`${variant.name} · ${t('Popis, elementi in izvirniki')}`}>
            <VariantInventory variant={variant} />
          </EvidenceDetails>
        </div>
      ))}
    </Panel>
  );
}

function Quantity({
  rows,
  field,
}: {
  rows: OrganizerVariant['rows'];
  field: 'volume' | 'mass' | 'area';
}) {
  const summary = quantitySummary(rows, field);
  return (
    <>
      {summary.total ?? '—'}
      <small className="results-cell-note">
        {t('{0}/{1} vrstic s podatkom', { 0: summary.known, 1: rows.length })}
      </small>
    </>
  );
}

function VariantInventory({ variant }: { variant: OrganizerVariant }) {
  const names = [...new Set(variant.rows.map((row) => row.material))];
  const types = [...new Set(variant.model.elements.map((element) => element.kind))];
  return (
    <div className="results-evidence-body">
      <div className="button-row">
        <SourceDownload source={variant.ifc} name={variant.ifcName} />
        <SourceDownload source={variant.workbook} name={variant.workbookName} />
        <Link to={`../model?variant=${encodeURIComponent(variant.id)}`}>
          {t('Odpri to varianto v 3D-modelu')}
        </Link>
      </div>
      <p>
        <strong>{t('Etaže')}: </strong>
        {[...new Set(variant.rows.map((row) => row.storey))].join(' · ')}
      </p>
      <p>
        {types
          .map(
            (kind) =>
              `${kind}: ${variant.model.elements.filter((element) => element.kind === kind).length}`,
          )
          .join(' · ')}
      </p>
      <div
        className="results-evidence-table"
        role="region"
        aria-label={`${variant.name} · ${t('Količine po materialih')}`}
        tabIndex={0}
      >
        <table>
          <thead>
            <tr>
              <th>{t('Material')}</th>
              <th>{t('Materialni sloji')}</th>
              <th>m³</th>
              <th>kg</th>
              <th>{t('Površina slojev (m²)')}</th>
            </tr>
          </thead>
          <tbody>
            {names.map((name) => {
              const rows = variant.rows.filter((row) => row.material === name);
              return (
                <tr key={name}>
                  <th scope="row">{name}</th>
                  <td>{rows.length}</td>
                  <td>
                    <Quantity rows={rows} field="volume" />
                  </td>
                  <td>
                    <Quantity rows={rows} field="mass" />
                  </td>
                  <td>
                    <Quantity rows={rows} field="area" />
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
      <EvidenceDetails title={t('Vsi elementi IFC in povezani sloji')}>
        <div
          className="results-evidence-table"
          role="region"
          aria-label={`${variant.name} · IFC`}
          tabIndex={0}
        >
          <table>
            <thead>
              <tr>
                <th>GlobalId / #</th>
                <th>{t('Ime')}</th>
                <th>{t('Oznaka')}</th>
                <th>{t('Vrsta IFC')}</th>
                <th>{t('Etaža')}</th>
                <th>{t('Nosilnost iz IFC')}</th>
                <th>{t('Materialni sloji')}</th>
              </tr>
            </thead>
            <tbody>
              {variant.model.elements.map((element) => (
                <tr key={element.globalId}>
                  <td>
                    {element.globalId}
                    <small className="results-cell-note">#{element.expressId}</small>
                  </td>
                  <td>{element.name}</td>
                  <td>{element.tag}</td>
                  <td>{element.kind}</td>
                  <td>{element.storey}</td>
                  <td>
                    {element.loadBearing === null
                      ? t('Ni podatka')
                      : element.loadBearing
                        ? t('Da')
                        : t('Ne')}
                    <small className="results-cell-note">{element.bearingSource}</small>
                  </td>
                  <td>
                    {element.layers.map((layer) => (
                      <div key={layer.rowId}>
                        {variant.rows.find((row) => row.id === layer.rowId)?.material} ·{' '}
                        {layer.category} · {layer.thickness === null ? '—' : `${layer.thickness} m`}
                      </div>
                    ))}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </EvidenceDetails>
      <EvidenceDetails title={t('Celoten Excel: Elementi in Materiali')}>
        <WorkbookSource variant={variant} />
      </EvidenceDetails>
    </div>
  );
}

function WorkbookSource({ variant }: { variant: OrganizerVariant }) {
  const { api } = useApp();
  const query = useQuery({
    queryKey: [
      'results-original-workbook',
      variant.workbook.artifact_id,
      variant.workbook.content_hash,
    ],
    queryFn: async ({ signal }) => {
      const blob = await api.artifact(variant.workbook.artifact_id, variant.workbook.content_hash, {
        signal,
        maxBytes: 16 * 1024 * 1024,
      });
      const { parseSchedule } = await import('../domain/readSchedule');
      return parseSchedule(await blob.arrayBuffer(), { preserveUncachedFormulas: true });
    },
  });
  return (
    <>
      <p>
        {t(
          'Izvirne celice vključujejo gostote, debeline, enote in formule. Formula brez shranjenega rezultata ostane označena kot formula; ni manjkajoča izvorna količina.',
        )}
      </p>
      <ErrorNotice error={query.error} />
      {query.isPending && <Busy />}
      {query.data?.map((sheet) => (
        <section key={sheet.name}>
          <h4>{sheet.name}</h4>
          <div
            className="results-evidence-table results-workbook"
            role="region"
            aria-label={`${variant.name} · ${sheet.name}`}
            tabIndex={0}
          >
            <table>
              <thead>
                <tr>
                  <th>#</th>
                  {sheet.rows[0]?.map((_, index) => (
                    <th key={index}>{columnName(index)}</th>
                  ))}
                </tr>
              </thead>
              <tbody>
                {sheet.rows.map((row, index) => (
                  <tr key={index}>
                    <th scope="row">{index + 1}</th>
                    {row.map((cell, column) => (
                      <td key={column}>
                        {cell.value === null
                          ? cell.formula
                            ? t('Formula brez shranjenega rezultata')
                            : '—'
                          : String(cell.value)}
                        {cell.formula && <code className="results-cell-note">={cell.formula}</code>}
                      </td>
                    ))}
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </section>
      ))}
    </>
  );
}

export function RelatedQuarryEvidence({
  data,
  packageHash,
}: {
  data: OrganizerPackage;
  packageHash: string;
}) {
  const { api } = useApp();
  const { project } = useProject();
  const query = useQuery({
    queryKey: ['results-related-quarry', project.workspace_id, data.projectId, packageHash],
    queryFn: ({ signal }) => relatedQuarryStudies(api, data, project.workspace_id, signal),
    staleTime: 60_000,
  });
  return (
    <>
      {query.isPending && (
        <Panel>
          <h2>{t('Quarry EPD-predlogi')}</h2>
          <Busy>{t('Iščem študije z istimi izvirniki IFC in Excel.')}</Busy>
        </Panel>
      )}
      {query.error && (
        <Panel>
          <h2>{t('Quarry EPD-predlogi')}</h2>
          <ErrorNotice error={query.error} />
          <p>{t('Predlogov ni bilo mogoče preveriti. To ne pomeni, da jih ni.')}</p>
        </Panel>
      )}
      {query.data?.studies.map((related) => (
        <QuarryEvidence key={related.study.projectId} {...related} />
      ))}
      {query.data && !query.data.studies.length && (
        <Panel>
          <h2>{t('Quarry EPD-predlogi')}</h2>
          <p>
            {t(
              'V dostopnih projektih ni najdene študije z ujemanjem vseh izvirnikov IFC in Excel.',
            )}
          </p>
        </Panel>
      )}
      {!!query.data?.unavailable && (
        <Notice tone="warning">
          {t('{0} projektov ni bilo mogoče pregledati. Pregled EPD-predlogov je lahko nepopoln.', {
            0: query.data.unavailable,
          })}
        </Notice>
      )}
    </>
  );
}

export function QuarryEvidence({
  study,
  choices,
  name,
}: {
  study: QuarryStudy;
  choices: Record<string, QuarryChoice>;
  name: string;
}) {
  useLocale();
  const candidates = study.materials.flatMap((material) => material.candidates);
  const accepted = study.materials.filter(
    (material) =>
      choices[material.name]?.decision === 'accepted' &&
      material.candidates.some((candidate) => candidate.id === choices[material.name].candidateId),
  ).length;
  const rejected = study.materials.filter(
    (material) => choices[material.name]?.decision === 'rejected',
  ).length;
  const today = new Date().toISOString().slice(0, 10);
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t('Quarry EPD-predlogi')}</h2>
          <p>
            {name} · {study.scope} · {t('Predlogi za ročni pregled')}
          </p>
        </div>
        <span className="badge">Quarry MCP</span>
      </div>
      <dl className="results-settings">
        <div>
          <dt>{t('Materiali')}</dt>
          <dd>{study.materials.length}</dd>
        </div>
        <div>
          <dt>{t('EPD-kandidati')}</dt>
          <dd>{candidates.length}</dd>
        </div>
        <div>
          <dt>{t('Zapisane vrednosti faktorja')}</dt>
          <dd>{candidates.filter((candidate) => candidate.factor !== null).length}</dd>
        </div>
        <div>
          <dt>{t('Številčno preverjeni kandidati')}</dt>
          <dd>{candidates.filter((candidate) => candidate.numericChecked).length}</dd>
        </div>
        <div>
          <dt>{t('Pripeti PDF-ji')}</dt>
          <dd>
            {
              new Set(
                candidates.flatMap((candidate) =>
                  candidate.pdf ? [candidate.pdf.content_hash] : [],
                ),
              ).size
            }
          </dd>
        </div>
        <div>
          <dt>{t('Potrjene povezave material–EPD')}</dt>
          <dd>
            {accepted} / {study.materials.length}
          </dd>
        </div>
      </dl>
      <Notice>
        {t(
          'Najden EPD ali preverjena številka še ne pomeni potrjene povezave z materialom. Predlogi ne predstavljajo potrjenega GWP stavbe.',
        )}
      </Notice>
      <p>
        {t('Čaka na pregled: {0}. Zavrnjeno: {1}.', {
          0: study.materials.length - accepted - rejected,
          1: rejected,
        })}
      </p>
      <Link to={`/projects/${study.projectId}/workflow`}>
        {t('Odpri ročni pregled EPD-predlogov')}
      </Link>
      <QuarryComparisonCharts study={study} choices={choices} />
      <QuarryPreview study={study} choices={choices} />
      {study.warnings.length > 0 && (
        <ul>
          {study.warnings.map((warning) => (
            <li key={warning}>{warning}</li>
          ))}
        </ul>
      )}
      <EvidenceDetails title={t('Vsi materiali in EPD-kandidati')}>
        {study.materials.map((material) => (
          <section key={material.name} className="results-material-evidence">
            <h3>{material.name}</h3>
            <p className="muted">
              {t('Variante')}:{' '}
              {study.variants
                .filter((variant) => variant.rows.some((row) => row.material === material.name))
                .map((variant) => variant.id)
                .join(', ')}{' '}
              · {t('Iskalna poizvedba')}: {material.query}
            </p>
            {material.warnings.map((warning) => (
              <p key={warning}>{warning}</p>
            ))}
            {!material.candidates.length && <p>{t('Manjka EPD-kandidat za ta material.')}</p>}
            {material.candidates.map((candidate) => {
              const choice = choices[material.name];
              const chosen = choice?.candidateId === candidate.id;
              const issues = candidateBlockers(candidate, today);
              return (
                <article key={candidate.id} className="results-candidate">
                  <h4>{candidate.name}</h4>
                  <p>
                    {candidate.manufacturer} · {candidate.documentCode} · {t('Dokument')}:{' '}
                    {candidate.documentId} · {t('Proizvod')}: {candidate.productId}
                  </p>
                  <p>
                    <strong>
                      {chosen && choice.decision === 'accepted'
                        ? t('Povezava potrjena')
                        : chosen && choice.decision === 'rejected'
                          ? t('Zavrnjeno')
                          : t('Še ni potrjeno')}
                    </strong>
                    {material.suggestedId === candidate.id && ` · ${t('Predlagani kandidat')}`}
                  </p>
                  <dl className="results-variant-facts">
                    <div>
                      <dt>GWP · A1–A3</dt>
                      <dd>
                        {candidate.factor ?? t('Manjka vrednost')} kg CO₂e /{' '}
                        {candidate.declaredAmount ?? '?'} {candidate.declaredUnit}
                      </dd>
                    </div>
                    <div>
                      <dt>{t('Metoda')}</dt>
                      <dd>{candidate.method ?? t('Ni podatka')}</dd>
                    </div>
                    <div>
                      <dt>{t('Veljavnost')}</dt>
                      <dd>
                        {candidate.validFrom ?? '?'} – {candidate.validUntil ?? '?'}
                      </dd>
                    </div>
                    <div>
                      <dt>{t('Številčno preverjeno')}</dt>
                      <dd>
                        {candidate.numericChecked ? t('Da') : t('Še ni preverjeno')} · {t('Stran')}:{' '}
                        {candidate.page ?? '?'}
                      </dd>
                    </div>
                  </dl>
                  <p>{candidate.reason}</p>
                  {chosen && choice.reason && <p>{choice.reason}</p>}
                  {issues.length > 0 && (
                    <>
                      <strong>{t('Zadržki za uporabo v izračunu')}</strong>
                      <ul>
                        {issues.map((issue) => (
                          <li key={issue}>{issue}</li>
                        ))}
                      </ul>
                    </>
                  )}
                  {candidate.warnings.length > 0 && (
                    <ul>
                      {candidate.warnings.map((warning) => (
                        <li key={warning}>{warning}</li>
                      ))}
                    </ul>
                  )}
                  <div className="button-row">
                    {/^https?:\/\//u.test(candidate.sourceUrl) && (
                      <a href={candidate.sourceUrl} target="_blank" rel="noreferrer">
                        {t('Izvorni EPD')}
                      </a>
                    )}
                    {candidate.pdf && (
                      <SourceDownload
                        source={candidate.pdf}
                        name={`${candidate.documentCode || candidate.documentId}.pdf`}
                      />
                    )}
                  </div>
                </article>
              );
            })}
          </section>
        ))}
      </EvidenceDetails>
    </Panel>
  );
}

function QuarryPreview({
  study,
  choices,
}: {
  study: QuarryStudy;
  choices: Record<string, QuarryChoice>;
}) {
  const lines = studyLines(study, choices);
  const groups = matchedStudyComparison(study, lines);
  return (
    <section>
      <h3>{t('Informativni izračun iz predlogov')}</h3>
      <p>
        {t(
          'Delni seštevki niso odtis celotne stavbe. Prikaz vključuje le uporabne, številčno preverjene predloge; ročna potrditev povezav je ločen korak. Različnih metod in variant ne seštevamo.',
        )}
      </p>
      <GwpComparisonCharts study={study} choices={choices} />
      {groups.map((group) => (
        <div key={group.method} className="results-preview-group">
          <h4>{group.method}</h4>
          <p>
            {t('Enak znani obseg v vseh variantah')}: {group.materials.join(', ')}
          </p>
          <dl className="results-settings">
            {group.totals.map((total) => (
              <div key={total.variantId}>
                <dt>{study.variants.find((variant) => variant.id === total.variantId)?.name}</dt>
                <dd>
                  {total.total} <small>kg CO₂e · {t('Osnutek')}</small>
                </dd>
              </div>
            ))}
          </dl>
        </div>
      ))}
      {!groups.length && <p>{t('Za skupno primerjavo še ni enakega znanega obsega.')}</p>}
      <EvidenceDetails title={t('Izračun po materialih')}>
        <div
          className="results-evidence-table"
          role="region"
          aria-label={t('Izračun po materialih')}
          tabIndex={0}
        >
          <table>
            <thead>
              <tr>
                <th>{t('Varianta')}</th>
                <th>{t('Material / EPD')}</th>
                <th>{t('Količina iz popisa')}</th>
                <th>{t('Faktor / osnova')}</th>
                <th>{t('Metoda')}</th>
                <th>{t('Predogled kg CO₂e')}</th>
                <th>{t('Odprto')}</th>
              </tr>
            </thead>
            <tbody>
              {lines.map((line) => (
                <tr key={`${line.variantId}:${line.material}`}>
                  <td>{line.variantId}</td>
                  <th scope="row">
                    {line.material}
                    <small className="results-cell-note">{line.candidate?.documentCode}</small>
                  </th>
                  <td>
                    {line.quantity ?? '—'} {line.unit}
                  </td>
                  <td>
                    {line.candidate?.factor ?? '—'} / {line.candidate?.declaredAmount ?? '?'}{' '}
                    {line.candidate?.declaredUnit}
                  </td>
                  <td>{line.candidate?.method ?? '—'}</td>
                  <td>{line.total ?? '—'}</td>
                  <td>
                    {line.issues.length
                      ? line.issues.join(' ')
                      : line.pending
                        ? t('Ročna potrditev povezave')
                        : t('Pregledano za delovni scenarij')}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </EvidenceDetails>
    </section>
  );
}
