import { t, useLocale, getLocale } from '../i18n';
import { elementColors, otherElementColor } from '../viewers/elementColors';
import { lazy, Suspense, useEffect, useMemo, useState } from 'react';
import { Link, useSearchParams } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import { Box, Download, ShieldCheck } from 'lucide-react';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useWorkbenchSession } from '../components/WorkbenchSession';
import { Button, ErrorNotice, Field, Notice, Panel } from '../components/ui';
import { downloadBlob } from '../domain/canonical';
import { readQuarryStudy } from '../domain/quarryStudy';
import type { QuarryStudy, VariantLayer } from '../domain/quarryStudy';
import {
  comparableDelta,
  modelLines,
  modelSummary,
  replacementGuard,
} from '../domain/modelScenarios';
import type { ModelLine, ModelOverride } from '../domain/modelScenarios';
import { GeometryCache } from '../viewers/geometryCache';
import type { StudyModelElement } from '../domain/ifcStudyModel';

const Canvas = lazy(() => import('../viewers/StudyModelCanvas'));
const noOverrides: ModelOverride[] = [];
const fmt = (s: string | null) =>
  s === null
    ? t('Ni podatka')
    : new Intl.NumberFormat(getLocale(), { maximumFractionDigits: 2 }).format(Number(s));

export function ProjectModel() {
  useLocale();
  const { api } = useApp(),
    { project } = useProject(),
    session = useWorkbenchSession();
  const draft = session.journey.quarryStudy;
  const query = useQuery({
    queryKey: ['quarry-study', project.project_id, draft?.source.content_hash],
    enabled: !!draft,
    queryFn: async ({ signal }) =>
      readQuarryStudy(
        await (
          await api.artifact(draft!.source.artifact_id, draft!.source.content_hash, {
            signal,
            maxBytes: 8 * 1024 * 1024,
          })
        ).text(),
        project.project_id,
      ),
  });
  if (!draft)
    return (
      <Panel>
        <h1>{t('3D model in scenariji')}</h1>
        <p>{t('Projekt še nima povezanih variant IFC in popisa.')}</p>
        <Link to="../workflow">{t('Odpri dokumente in pregled')}</Link>
      </Panel>
    );
  if (query.isPending) return <p role="status">{t('Nalagam izvirnike in povezave elementov …')}</p>;
  if (query.error || !query.data) return <ErrorNotice error={query.error} />;
  if (
    session.journey.modelScenario &&
    session.journey.modelScenario.studyHash !== draft.source.content_hash
  )
    return (
      <Panel>
        <h1>{t('Spremenjen izvorni nabor')}</h1>
        <Notice>
          {t(
            'Scenarij pripada prejšnji različici podatkov. Zamenjav ni mogoče samodejno prenesti na nov model.',
          )}
        </Notice>
        <Button onClick={() => session.setJourney((j) => ({ ...j, modelScenario: undefined }))}>
          {t('Odstrani zastareli delovni scenarij')}
        </Button>
      </Panel>
    );
  if (query.data.variants.some((v) => !v.model))
    return (
      <Panel>
        <h1>{t('3D model še ni povezan s popisom')}</h1>
        <p>
          {t(
            'Za izbiro elementov potrebujemo metapodatke IFC z izvorno identiteto in preverjeno povezavo slojev.',
          )}
        </p>
        <Link to="../workflow">{t('Preglej izvirnike')}</Link>
      </Panel>
    );
  return <StudyExplorer key={draft.source.content_hash} study={query.data} />;
}

function StudyExplorer({ study }: { study: QuarryStudy }) {
  useLocale();
  const session = useWorkbenchSession(),
    source = session.journey.quarryStudy!;
  const [search] = useSearchParams();
  const [variantId, setVariantId] = useState(
      study.variants.find((v) => v.id === search.get('variant'))?.id ?? study.variants[0].id,
    ),
    [selected, setSelected] = useState<string | null>(null);
  const [storey, setStorey] = useState(''),
    [filter, setFilter] = useState(''),
    [methodChoice, setMethod] = useState('');
  const [colorMode, setColorMode] = useState('materials'),
    [enabled, setEnabled] = useState(true);
  const [temporary, setTemporary] = useState<ModelOverride | null>(null),
    [error, setError] = useState<unknown>(null);
  const [cache] = useState(() => new GeometryCache());
  useEffect(() => () => cache.clear(), [cache]);
  const variant = study.variants.find((v) => v.id === variantId)!,
    model = variant.model!;
  const stored = session.journey.modelScenario?.overrides ?? noOverrides;
  const proposed = useMemo(
    () =>
      temporary
        ? [
            ...stored.filter(
              (o) => !(o.variantId === temporary.variantId && o.rowId === temporary.rowId),
            ),
            temporary,
          ]
        : stored,
    [stored, temporary],
  );
  const base = useMemo(
    () => modelLines(study, variantId, source.choices),
    [study, variantId, source.choices],
  );
  const { after, scenarioError } = useMemo(() => {
    try {
      return { after: modelLines(study, variantId, source.choices, proposed), scenarioError: null };
    } catch (e) {
      return { after: [] as ModelLine[], scenarioError: e };
    }
  }, [study, variantId, source.choices, proposed]);
  const byElement = useMemo(() => {
    const index = new Map<string, ModelLine[]>();
    for (const line of after) {
      const list = index.get(line.row.globalId) ?? [];
      list.push(line);
      index.set(line.row.globalId, list);
    }
    return index;
  }, [after]);
  const methods = [
    ...new Set(
      [...base, ...after].filter((l) => l.total !== null && l.method).map((l) => l.method!),
    ),
  ];
  const method = methods.includes(methodChoice) ? methodChoice : (methods[0] ?? '');
  const scoped = (lines: ModelLine[]) => lines.filter((l) => !storey || l.row.storey === storey);
  const beforeSummary = modelSummary(scoped(base), method),
    afterSummary = modelSummary(scoped(after), method);
  const delta = comparableDelta(scoped(base), scoped(after), method);
  const element = model.elements.find((e) => e.globalId === selected);
  const elementLines = byElement.get(selected ?? '') ?? [];
  const visibleElements = model.elements.filter((e) => !storey || e.storey === storey);
  const list = visibleElements.filter((e) =>
    `${e.tag} ${e.name}`.toLocaleLowerCase('sl').includes(filter.toLocaleLowerCase('sl')),
  );
  const groups = new Map<number, string[]>();
  function addColor(color: number, guid: string) {
    const guids = groups.get(color) ?? [];
    guids.push(guid);
    groups.set(color, guids);
  }
  if (colorMode === 'materials') {
    for (const e of model.elements) {
      const color =
        elementColors.find((entry) => entry.kind === e.kind.toUpperCase())?.color ??
        otherElementColor;
      addColor(color, e.globalId);
    }
  }
  const values = model.elements.map((e) => {
    const lines = byElement.get(e.globalId) ?? [];
    const sum = modelSummary(lines, method);
    // Whole-element colors require all layers in the selected method. Partial evidence stays gray.
    return {
      guid: e.globalId,
      value: sum.included === lines.length && lines.length > 0 ? Number(sum.total) : null,
    };
  });
  const maximum = Math.max(
    1,
    ...values.flatMap((v) => (v.value === null || v.value < 0 ? [] : [v.value])),
  );
  if (colorMode === 'carbon')
    for (const item of values) {
      const color =
        item.value === null
          ? 0xa6ada9
          : item.value < 0
            ? 0x8f7cb3
            : item.value / maximum > 0.66
              ? 0xb4583e
              : item.value / maximum > 0.33
                ? 0xca9951
                : 0x7c9c84;
      addColor(color, item.guid);
    }
  const rowGuids = new Map(variant.rows.map((r) => [r.id, r.globalId]));
  const changedGuids = new Set(
    proposed.filter((o) => o.variantId === variantId).map((o) => rowGuids.get(o.rowId)),
  );
  if (colorMode === 'changes')
    for (const e of model.elements) {
      const changed = changedGuids.has(e.globalId);
      const color = changed ? 0xd5973c : 0xbac1b8;
      addColor(color, e.globalId);
    }
  function choose(guid: string | null) {
    setSelected(guid && model.elements.some((e) => e.globalId === guid) ? guid : null);
    setTemporary(null);
  }
  function save(overrides: ModelOverride[]) {
    void session
      .saveJourney({
        ...session.journey,
        modelScenario: { version: 1, studyHash: source.source.content_hash, overrides },
      })
      .catch(setError);
    setTemporary(null);
  }
  const exportScenario = () =>
    downloadBlob(
      new Blob(
        [
          JSON.stringify(
            {
              version: 1,
              projectId: study.projectId,
              generatedAt: new Date().toISOString(),
              studyHash: source.source.content_hash,
              variantId,
              ifc: variant.ifc,
              workbook: variant.workbook,
              scope: 'A1-A3',
              approved: false,
              geometryModified: false,
              status: 'draft_for_manual_review',
              overrides: proposed.filter((o) => o.variantId === variantId),
              lines: after,
              baseline: base,
              method,
              storey: storey || null,
              beforeSummary,
              afterSummary,
              conditionalDelta: delta,
              warnings: study.warnings,
              paidCalls: 0,
            },
            null,
            2,
          ),
        ],
        { type: 'application/json' },
      ),
      `model-${variantId}-delovni-scenarij.json`,
    );
  return (
    <div className="model-workspace">
      <header className="model-heading">
        <div>
          <h1>
            <Box aria-hidden="true" size={25} />
            {t(' Model in materialne odločitve')}
          </h1>
          <p>{t('Izberi element, preveri njegove sloje in primerjaj delovni scenarij.')}</p>
        </div>
        <Link to="../workflow">{t('Dokumenti in ročni pregled')}</Link>
      </header>
      <ErrorNotice error={error ?? scenarioError ?? session.persistenceError} />
      <div className="model-controls">
        <Field name="model-variant" label={t('Izvirna varianta')}>
          <select
            id="model-variant"
            value={variantId}
            onChange={(e) => {
              setVariantId(e.target.value);
              setSelected(null);
              setStorey('');
              setTemporary(null);
            }}
          >
            {study.variants.map((v) => (
              <option key={v.id} value={v.id}>
                {v.name}
              </option>
            ))}
          </select>
        </Field>
        <Field name="model-storey" label={t('Etaža')}>
          <select
            id="model-storey"
            value={storey}
            onChange={(e) => {
              setStorey(e.target.value);
              setSelected(null);
              setTemporary(null);
            }}
          >
            <option value="">{t('Celotna stavba')}</option>
            {[...new Set(model.elements.map((e) => e.storey))].map((s) => (
              <option key={s}>{s}</option>
            ))}
          </select>
        </Field>
        <Field name="model-colors" label={t('Barvni prikaz')}>
          <select
            id="model-colors"
            value={colorMode}
            onChange={(e) => setColorMode(e.target.value)}
          >
            <option value="materials">{t('Vrste elementov')}</option>
            <option value="changes">{t('Predlagane zamenjave')}</option>
            <option value="carbon">{t('Pokritost in GWP elementov')}</option>
          </select>
        </Field>
        <Button variant="outline" onClick={() => setEnabled((v) => !v)}>
          {enabled ? t('Izklopi 3D') : t('Vklopi 3D')}
        </Button>
      </div>
      <div className="model-split">
        <section className="model-stage" aria-label={t('Prostorski model')}>
          {enabled ? (
            <Suspense fallback={<p role="status">{t('Odpiram prikazovalnik …')}</p>}>
              <Canvas
                key={variantId}
                variant={variant}
                selected={selected}
                visible={storey ? visibleElements.map((e) => e.globalId) : null}
                colors={[...groups].map(([color, guids]) => ({ color, guids }))}
                onPick={choose}
                cache={cache}
              />
            </Suspense>
          ) : (
            <div className="model-paused">
              <Box size={48} />
              <h2>{t('3D je izklopljen')}</h2>
              <p>{t('Izbira elementov in izračun sta še vedno na voljo v seznamu.')}</p>
              <Button onClick={() => setEnabled(true)}>{t('Vklopi 3D')}</Button>
            </div>
          )}
          <div className="model-legend">
            <span>
              <i style={{ background: '#256aab' }} />
              {t('Izbran element')}
            </span>
            {colorMode === 'carbon' ? (
              <>
                <span>
                  <i style={{ background: '#a6ada9' }} />
                  {t('Nepopolni podatki')}
                </span>
                <span>
                  <i style={{ background: '#7c9c84' }} />
                  {t('Nižji GWP')}
                </span>
                <span>
                  <i style={{ background: '#b4583e' }} />
                  {t('Višji GWP')}
                </span>
                <span>
                  <i style={{ background: '#8f7cb3' }} />
                  {t('Negativni A1–A3')}
                </span>
              </>
            ) : colorMode === 'changes' ? (
              <span>
                <i style={{ background: '#d5973c' }} />
                {t('Predlog zamenjave')}
              </span>
            ) : (
              <span>{t('Geometrija IFC · barve označujejo vrste elementov')}</span>
            )}
          </div>
          <details className="model-inventory" open={!enabled}>
            <summary>
              {t('Seznam elementov · ')}
              {visibleElements.length}
            </summary>
            <Field name="model-filter" label={t('Poišči element')}>
              <input
                id="model-filter"
                value={filter}
                onChange={(e) => setFilter(e.target.value)}
                placeholder={t('Oznaka ali ime elementa')}
              />
            </Field>
            <div className="model-element-list">
              {list.slice(0, 200).map((e) => (
                <button
                  key={e.globalId}
                  type="button"
                  aria-pressed={selected === e.globalId}
                  onClick={() => choose(e.globalId)}
                >
                  <strong>{e.tag}</strong>
                  <span>{e.name}</span>
                  <small>{e.storey}</small>
                </button>
              ))}
            </div>
            {list.length > 200 && (
              <p>{t('Prikazanih je prvih 200 elementov. Zoži iskanje ali izberi etažo.')}</p>
            )}
          </details>
        </section>
        <aside className="model-inspector" aria-label={t('Izbrani element')}>
          {element ? (
            <>
              <div className="model-element-title">
                <small>
                  {element.storey} · {element.kind}
                </small>
                <h2>
                  {element.tag} · {element.name}
                </h2>
                <span className={`model-bearing ${element.loadBearing === true ? 'bearing' : ''}`}>
                  <ShieldCheck size={16} />
                  {element.loadBearing === true
                    ? t('Nosilni element')
                    : element.loadBearing === false
                      ? t('Nenosilni element')
                      : t('Nosilnost ni navedena')}
                </span>
                {element.bearingSource && (
                  <small>
                    {t('Vir: ')}
                    {element.bearingSource}
                  </small>
                )}
              </div>
              <div className="model-layer-list">
                {elementLines.map((line) => (
                  <div key={line.row.id}>
                    <span>
                      {line.row.layer}. {line.material}
                      {line.changed ? t(' · predlog') : ''}
                    </span>
                    <strong>
                      {fmt(line.total)}
                      {line.total !== null ? t(' kg CO₂e') : ''}
                    </strong>
                    <small>{t((line.total !== null ? line.method : line.blockers[0]) ?? '')}</small>
                  </div>
                ))}
              </div>
              <LayerEditor
                key={variantId + element.globalId}
                study={study}
                variantId={variantId}
                element={element}
                stored={stored}
                onDraft={setTemporary}
                onSave={(o) =>
                  save([
                    ...stored.filter((v) => !(v.variantId === o.variantId && v.rowId === o.rowId)),
                    o,
                  ])
                }
                onRemove={(rowId) =>
                  save(stored.filter((o) => !(o.variantId === variantId && o.rowId === rowId)))
                }
                onError={setError}
              />
            </>
          ) : (
            <div className="model-pick-hint">
              <Box size={42} />
              <h2>{t('Izberi steno ali drug element')}</h2>
              <p>
                {t(
                  'Klikni model ali uporabi seznam. Tukaj se odprejo količine, nosilnost, EPD-ji in predlog zamenjave.',
                )}
              </p>
            </div>
          )}
        </aside>
      </div>
      <section className="model-results panel" aria-label={t('Primerjava scenarija')}>
        <div className="model-results-heading">
          <div>
            <h2>{t('Vpliv na ogljični odtis')}</h2>
            <p>
              {t('A1–A3 · ')}
              {storey || t('celotna stavba')}
              {t(' · delovni predogled, povezave še niso potrjene')}
            </p>
          </div>
          <Button variant="outline" disabled={!!scenarioError} onClick={exportScenario}>
            <Download size={16} />
            {t('Izvozi scenarij')}
          </Button>
        </div>
        <Field name="model-method" label={t('Metoda za prikaz')}>
          <select id="model-method" value={method} onChange={(e) => setMethod(e.target.value)}>
            {methods.map((m) => (
              <option key={m} value={m}>
                {t(m)}
              </option>
            ))}
          </select>
        </Field>
        <div className="model-metrics">
          <div>
            <small>{t('Izhodišče · delni seštevek')}</small>
            <strong>{fmt(beforeSummary.total)}</strong>
            <span>{t('kg CO₂e')}</span>
          </div>
          <div>
            <small>{t('Scenarij · delni seštevek')}</small>
            <strong data-testid="scenario-total">{fmt(afterSummary.total)}</strong>
            <span>{t('kg CO₂e')}</span>
          </div>
          <div>
            <small>{t('Pogojna razlika za iste sloje')}</small>
            <strong data-testid="scenario-delta">
              {delta === null ? t('Ni primerljivo') : (Number(delta) > 0 ? '+' : '') + fmt(delta)}
            </strong>
            <span>
              {delta === null
                ? t('Spremenjen obseg ali metoda')
                : t('kg CO₂e · ustreznost čaka pregled')}
            </span>
          </div>
        </div>
        <p className="model-coverage">
          {t('V izbrani metodi:')}{' '}
          <strong>
            {afterSummary.included} / {scoped(after).length}
            {t(' slojev')}
          </strong>
          {t('. Brez rezultata: ')}
          <strong>{afterSummary.unresolved}</strong>
          {t('. Druga metoda:')} <strong>{afterSummary.otherMethods}</strong>
          {t('. Seštevek ne predstavlja celotnega odtisa stavbe.')}
        </p>
        <p>
          {proposed.filter((o) => o.variantId === variantId).length}
          {t(' predlogov zamenjave ·')}{' '}
          {temporary
            ? t('predogled še ni shranjen')
            : session.persistence === 'saved'
              ? t('shranjeno lokalno')
              : session.persistence === 'saving'
                ? t('shranjujem …')
                : t('delovni scenarij')}{' '}
          {t('· geometrija izvirnika')}
        </p>
        {method.includes('EF 3.1') && (
          <p className="muted">
            {t(
              'Negativen A1–A3 lesa vključuje biogeni ogljik. Konec življenjske dobe ni vključen.',
            )}
          </p>
        )}
        {stored.some((o) => o.variantId === variantId) && (
          <Button
            variant="quiet"
            onClick={() => save(stored.filter((o) => o.variantId !== variantId))}
          >
            {t('Ponastavi zamenjave te variante')}
          </Button>
        )}
      </section>
      <div className="model-lower-grid">
        <Panel>
          <h2>{t('Pregled po etažah')}</h2>
          <p>
            {model.spaceCount === 0
              ? t(
                  'IFC nima definiranih prostorov (IfcSpace). Odtisa posameznih sob zato ne pripisujemo na pamet.',
                )
              : t('Za odtis sob potrebujemo pregledano pravilo delitve skupnih sten in plošč.')}
          </p>
          <div className="model-storeys">
            {[...new Set(model.elements.map((e) => e.storey))].map((s) => {
              const summary = modelSummary(
                after.filter((l) => l.row.storey === s),
                method,
              );
              return (
                <button
                  key={s}
                  onClick={() => {
                    setStorey(s);
                    setSelected(null);
                    setTemporary(null);
                  }}
                >
                  <strong>{s}</strong>
                  <span>
                    {fmt(summary.total)} {summary.total !== null ? t('kg CO₂e') : ''}
                  </span>
                  <small>
                    {summary.included}
                    {t(' slojev v izbrani metodi · ')}
                    {summary.unresolved}
                    {t(' brez rezultata')}
                  </small>
                </button>
              );
            })}
          </div>
        </Panel>
        <Panel>
          <h2>{t('Subvencije in certifikati')}</h2>
          <p>
            {t(
              'Upravičenost še ni ocenjena. Sam rezultat kg CO₂e/m² ne zadošča za dodelitev spodbude ali certifikata.',
            )}
          </p>
          <details>
            <summary>{t('Kateri podatki še manjkajo')}</summary>
            <ul>
              <li>{t('Lokacija, upravičenec, vrsta posega in datum izvedbe.')}</li>
              <li>{t('Dokazana površina, energijska zasnova in izbrani razpis.')}</li>
              <li>{t('Celoten zahtevani obseg LCA in ostala merila certifikacijske sheme.')}</li>
            </ul>
            <p>
              <a
                href="https://www.ekosklad.si/informacije/vsi-pozivi"
                target="_blank"
                rel="noreferrer"
              >
                {t('Eko sklad · uradni pozivi')}
              </a>
            </p>
            <p>
              <a
                href="https://www.dgnb.de/en/certification/important-facts-about-dgnb-certification/assessment-and-award"
                target="_blank"
                rel="noreferrer"
              >
                {t('DGNB · merila ocenjevanja')}
              </a>
            </p>
          </details>
        </Panel>
      </div>
    </div>
  );
}

function LayerEditor({
  study,
  variantId,
  element,
  stored,
  onDraft,
  onSave,
  onRemove,
  onError,
}: {
  study: QuarryStudy;
  variantId: string;
  element: StudyModelElement;
  stored: ModelOverride[];
  onDraft: (o: ModelOverride | null) => void;
  onSave: (o: ModelOverride) => void;
  onRemove: (id: string) => void;
  onError: (e: unknown) => void;
}) {
  useLocale();
  const { api } = useApp();
  const variant = study.variants.find((v) => v.id === variantId)!;
  const rows = variant.rows.filter((r) => r.globalId === element.globalId);
  const [rowId, setRow] = useState(
    rows.find((r) => r.material.startsWith('Armirani beton') || r.material.includes('(CLT)'))?.id ??
      rows[0].id,
  );
  const row = rows.find((r) => r.id === rowId)!;
  return (
    <div className="model-editor">
      <h3>{t('Predlagaj zamenjavo sloja')}</h3>
      <Field name="model-layer" label={t('Sloj elementa')}>
        <select
          id="model-layer"
          value={rowId}
          onChange={(e) => {
            setRow(e.target.value);
            onDraft(null);
          }}
        >
          {rows.map((r) => (
            <option key={r.id} value={r.id}>
              {r.layer}. {r.material}
            </option>
          ))}
        </select>
      </Field>
      <LayerChoice
        key={
          rowId +
          JSON.stringify(stored.find((o) => o.variantId === variantId && o.rowId === rowId) ?? null)
        }
        study={study}
        variantId={variantId}
        element={element}
        row={row}
        stored={stored}
        onDraft={onDraft}
        onSave={onSave}
        onRemove={onRemove}
        download={async (candidate) => {
          if (!candidate.pdf) return;
          try {
            downloadBlob(
              await api.artifact(candidate.pdf.artifact_id, candidate.pdf.content_hash, {
                maxBytes: 16 * 1024 * 1024,
              }),
              `${candidate.documentCode}.pdf`,
            );
          } catch (e) {
            onError(e);
          }
        }}
      />
    </div>
  );
}
function LayerChoice({
  study,
  variantId,
  element,
  row,
  stored,
  onDraft,
  onSave,
  onRemove,
  download,
}: {
  study: QuarryStudy;
  variantId: string;
  element: StudyModelElement;
  row: VariantLayer;
  stored: ModelOverride[];
  onDraft: (o: ModelOverride | null) => void;
  onSave: (o: ModelOverride) => void;
  onRemove: (id: string) => void;
  download: (c: NonNullable<ModelLine['candidate']>) => Promise<void>;
}) {
  useLocale();
  const old = stored.find((o) => o.variantId === variantId && o.rowId === row.id);
  const [target, setTarget] = useState(old?.material ?? row.material);
  const [candidateId, setCandidate] = useState(
    old ? old.candidateId : (study.materials.find((m) => m.name === target)?.suggestedId ?? null),
  );
  const material = study.materials.find((m) => m.name === target)!;
  const variant = study.variants.find((v) => v.id === variantId)!;
  const make = (m = target, c = candidateId): ModelOverride => ({
    variantId,
    sourceHash: variant.ifc.content_hash,
    rowId: row.id,
    material: m,
    candidateId: c,
    status: 'pending',
  });
  const guard = replacementGuard(study, element, row, target);
  const line = modelLines(study, variantId, {}, [make()]).find((l) => l.row.id === row.id)!;
  function change(m: string, c: string | null) {
    setTarget(m);
    setCandidate(c);
    onDraft(replacementGuard(study, element, row, m).blocked.length ? null : make(m, c));
  }
  return (
    <>
      <p className="muted">
        {t('Izvirnik: ')}
        {fmt(row.volume)}
        {t(' m³ · ')}
        {fmt(row.mass)}
        {t(' kg · ')}
        {fmt(row.area)}
        {t(' m²')}
      </p>
      <Field name="model-material" label={t('Predlagani material')}>
        <select
          id="model-material"
          value={target}
          onChange={(e) =>
            change(
              e.target.value,
              study.materials.find((m) => m.name === e.target.value)?.suggestedId ?? null,
            )
          }
        >
          {study.materials.map((m) => (
            <option key={m.name}>{m.name}</option>
          ))}
        </select>
      </Field>
      <Field name="model-epd" label={t('EPD izdelka')}>
        <select
          id="model-epd"
          value={candidateId ?? ''}
          onChange={(e) => change(target, e.target.value || null)}
        >
          <option value="">{t('Brez izbranega EPD')}</option>
          {material.candidates.map((c) => (
            <option key={c.id} value={c.id}>
              {c.name} · {c.manufacturer}
            </option>
          ))}
        </select>
      </Field>
      <div className="model-proposal-number">
        <small>{t('Predlog za ta sloj · A1–A3')}</small>
        <strong>
          {fmt(line.total)}
          {line.total !== null ? t(' kg CO₂e') : ''}
        </strong>
      </div>
      {guard.blocked.map((w) => (
        <p key={w} className="model-blocker" role="alert">
          {t(w)}
        </p>
      ))}
      {!guard.blocked.length && target !== row.material && (
        <p className="model-structural-note" role="status">
          {t(guard.review[0])}
        </p>
      )}
      {!guard.blocked.length && line.blockers.length > 0 && (
        <p className="model-review-note">{t(line.blockers[0])}</p>
      )}
      <details className="model-evidence" open={!!guard.blocked.length}>
        <summary>{t('Razlogi, dokazila in odprta vprašanja')}</summary>
        <ul>
          {[...new Set([...line.blockers, ...line.warnings])].map((w) => (
            <li key={w}>{t(w)}</li>
          ))}
        </ul>
        {line.candidate && (
          <>
            <p>{t(line.candidate.reason)}</p>
            <p>
              {line.candidate.factor}
              {t(' kg CO₂e / ')}
              {line.candidate.declaredAmount} {line.candidate.declaredUnit} ·{' '}
              {t(line.method ?? 'Metoda ni potrjena')}
            </p>
            {line.candidate.pdf && (
              <Button variant="outline" onClick={() => void download(line.candidate!)}>
                {t('Izvirni EPD · stran ')}
                {line.candidate.page ?? '?'}
              </Button>
            )}
          </>
        )}
      </details>
      <Button disabled={!!guard.blocked.length} onClick={() => onSave(make())}>
        {t('Shrani predlog zamenjave')}
      </Button>
      {old && (
        <Button variant="quiet" onClick={() => onRemove(row.id)}>
          {t('Povrni izvirni sloj')}
        </Button>
      )}
      <small className="model-review-note">
        {t('Shranjevanje ne potrdi tehnične ustreznosti ali povezave z EPD.')}
      </small>
    </>
  );
}
