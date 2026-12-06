import { t as translate, useLocale, getLocale } from '../i18n';
import { useState } from 'react';
import { useQuery } from '@tanstack/react-query';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useWorkbenchSession } from './WorkbenchSession';
import { Button, ErrorNotice, Field, Notice, Panel } from './ui';
import { downloadBlob } from '../domain/canonical';
import {
  candidateBlockers,
  matchedStudyComparison,
  readQuarryStudy,
  studyLines,
  sumDecimals,
} from '../domain/quarryStudy';
import type { QuarryChoice, QuarryStudy as Study } from '../domain/quarryStudy';
import type { WorkbenchArtifact } from '../domain/workbenchPersistence';

const number = (s: string | null) =>
  s === null
    ? '—'
    : new Intl.NumberFormat(getLocale(), { maximumFractionDigits: 3 }).format(Number(s));
export function QuarryStudy() {
  useLocale();
  const { api } = useApp(),
    { project } = useProject(),
    session = useWorkbenchSession();
  const draft = session.journey.quarryStudy!;
  const [selected, setSelected] = useState(''),
    [reason, setReason] = useState(''),
    [ack, setAck] = useState(false);
  const [error, setError] = useState<unknown>(null),
    [saving, setSaving] = useState(false);
  const query = useQuery({
    queryKey: ['quarry-study', project.project_id, draft.source.content_hash],
    queryFn: async ({ signal }) =>
      readQuarryStudy(
        await (
          await api.artifact(draft.source.artifact_id, draft.source.content_hash, {
            signal,
            maxBytes: 8 * 1024 * 1024,
          })
        ).text(),
        project.project_id,
      ),
  });
  async function download(a: WorkbenchArtifact, name: string) {
    try {
      downloadBlob(
        await api.artifact(a.artifact_id, a.content_hash, { maxBytes: 16 * 1024 * 1024 }),
        name,
      );
    } catch (e) {
      setError(e);
    }
  }
  async function choose(material: string, choice: QuarryChoice) {
    setSaving(true);
    setError(null);
    try {
      await session.saveJourney({
        ...session.journey,
        quarryStudy: { ...draft, choices: { ...draft.choices, [material]: choice } },
      });
      setReason('');
      setAck(false);
    } catch (e) {
      setError(e);
    } finally {
      setSaving(false);
    }
  }
  if (query.isPending) return <p>{translate('Nalagam variante in izvorne predloge EPD.')}</p>;
  if (query.error || !query.data) return <ErrorNotice error={query.error} />;
  const study = query.data,
    today = new Date().toISOString().slice(0, 10);
  const lines = studyLines(study, draft.choices, false, today);
  const reviewed = studyLines(study, draft.choices, true, today);
  const comparison = matchedStudyComparison(study, lines);
  const current = study.materials.find((m) => m.name === selected);
  const candidate = current?.candidates.find(
    (c) => c.id === (draft.choices[current.name]?.candidateId ?? current.suggestedId),
  );
  const blockers = candidate ? candidateBlockers(candidate, today) : [];
  const accepted = study.materials.filter(
    (m) => draft.choices[m.name]?.decision === 'accepted',
  ).length;
  const eligible = study.materials.filter((m) =>
    lines.some((l) => l.material === m.name && l.total !== null),
  ).length;
  const step = session.journey.step;
  const reviewView = step === 'review' || step === 'matching';
  function exportReport(study: Study) {
    const report = {
      title: study.title,
      status: 'draft_candidate_preview',
      generatedAt: new Date().toISOString(),
      projectId: study.projectId,
      sourceHash: draft.source.content_hash,
      scope: 'A1-A3',
      approvedProjectCalculation: false,
      paidCalls: 0,
      choices: draft.choices,
      proposals: study.materials,
      lines,
      matchedComparison: comparison,
      reviewedLines: reviewed,
      warnings: study.warnings,
      variants: study.variants,
    };
    downloadBlob(
      new Blob([JSON.stringify(report, null, 2)], { type: 'application/json' }),
      'stavba-m-primerjava-osnutek.json',
    );
  }
  return (
    <div className="quarry-study">
      <Panel>
        <div className="quarry-study-heading">
          <div>
            <h2>{study.title}</h2>
            <p>
              {translate('Predogled A1–A3 · Quarry MCP · ')}
              {study.materials.length}
              {translate(' materialov · ')}
              {accepted}
              {translate(' ročno pregledanih povezav')}
            </p>
          </div>
          <span className="badge">{translate('Osnutek')}</span>
        </div>
        <p>
          {translate(
            'Predlogi še niso potrjeni za projektni izračun. Predogled uporablja samo številčno preverjene podatke; odprte postavke ostajajo brez rezultata.',
          )}
        </p>
        <div className="quarry-variant-cards">
          {study.variants.map((v) => (
            <div key={v.id}>
              <strong>{v.name}</strong>
              <p>
                {v.elementCount}
                {translate(' elementov · ')}
                {v.rows.length}
                {translate(' materialnih slojev')}
              </p>
              <small>
                {new Set(v.rows.map((r) => r.material)).size}
                {translate(' materialov')}
              </small>
            </div>
          ))}
        </div>
        {!!error && <ErrorNotice error={error} />}
      </Panel>
      {step === 'documents' && (
        <>
          <Panel>
            <h3>{translate('Uvoženi izvirniki')}</h3>
            <p>
              {translate(
                'Vsaka varianta ima ločen popis. V izračun ne seštevamo variant ali lista Materiali z listom Elementi.',
              )}
            </p>
            <div className="quarry-variant-cards">
              {study.variants.map((v) => (
                <div key={v.id}>
                  <h4>{v.name}</h4>
                  <Button
                    variant="outline"
                    onClick={() => void download(v.workbook, `${v.name}.xlsx`)}
                  >
                    {translate('Prenesi popis ')}
                    {v.id}
                  </Button>{' '}
                  <Button variant="quiet" onClick={() => void download(v.ifc, `${v.name}.ifc`)}>
                    {translate('Prenesi IFC ')}
                    {v.id}
                  </Button>
                </div>
              ))}
            </div>
            <p>
              {translate(
                'Identiteta sloja: GlobalId + Sloj. Oznaka elementa povezuje variante; količine ostanejo iz njihovega izvirnika.',
              )}
            </p>
            <Button onClick={() => session.setJourney((j) => ({ ...j, step: 'review' }))}>
              {translate('Preglej predloge EPD')}
            </Button>
          </Panel>
          <details>
            <summary>
              {translate('Izvorne postavke (')}
              {study.variants.reduce((n, v) => n + v.rows.length, 0)})
            </summary>
            <div className="table-scroll">
              <table>
                <thead>
                  <tr>
                    <th>{translate('Varianta')}</th>
                    <th>{translate('Element / sloj')}</th>
                    <th>{translate('Material')}</th>
                    <th>{translate('m³')}</th>
                    <th>{translate('kg')}</th>
                    <th>{translate('m²')}</th>
                    <th>{translate('Izvorna vrstica')}</th>
                  </tr>
                </thead>
                <tbody>
                  {study.variants.flatMap((v) =>
                    v.rows.map((r) => (
                      <tr key={`${v.id}:${r.id}`}>
                        <td>{v.id}</td>
                        <td>
                          {r.tag} / {r.layer}
                        </td>
                        <td>{r.material}</td>
                        <td>{number(r.volume)}</td>
                        <td>{number(r.mass)}</td>
                        <td>{number(r.area)}</td>
                        <td>
                          {translate('Elementi!')}
                          {r.sourceRow}
                        </td>
                      </tr>
                    )),
                  )}
                </tbody>
              </table>
            </div>
          </details>
        </>
      )}
      {reviewView && (
        <div className="dossier-layout">
          <Panel>
            <h3>
              {translate('Predlogi povezav (')}
              {study.materials.length})
            </h3>
            <p>
              {translate('Izberi material. Sprememba izdelka razveljavi njegov prejšnji pregled.')}
            </p>
            <div className="table-scroll">
              <table>
                <thead>
                  <tr>
                    <th>{translate('Material')}</th>
                    <th>{translate('Predlagani izdelek')}</th>
                    <th>{translate('Stanje')}</th>
                  </tr>
                </thead>
                <tbody>
                  {study.materials.map((m) => {
                    const c = m.candidates.find(
                      (c) => c.id === (draft.choices[m.name]?.candidateId ?? m.suggestedId),
                    );
                    return (
                      <tr key={m.name}>
                        <td>
                          <button
                            className="link-button"
                            onClick={() => {
                              setSelected(m.name);
                              setReason('');
                              setAck(false);
                            }}
                          >
                            {m.name}
                          </button>
                        </td>
                        <td>{c?.name ?? translate('Ni ustreznega predloga')}</td>
                        <td>
                          {draft.choices[m.name]?.decision === 'accepted'
                            ? translate('Pregledano za delovni scenarij')
                            : draft.choices[m.name]?.decision === 'rejected'
                              ? translate('Zavrnjeno')
                              : translate('Ročni pregled')}
                        </td>
                      </tr>
                    );
                  })}
                </tbody>
              </table>
            </div>
          </Panel>
          <Panel className="evidence-inspector">
            <h3>{current?.name ?? translate('Izberi material za pregled')}</h3>
            {current && (
              <>
                <p>
                  {translate('Poizvedba Quarry: ')}
                  {current.query}
                </p>
                <Field label={translate('EPD-kandidat')} name="quarry-candidate">
                  <select
                    id="quarry-candidate"
                    value={candidate?.id ?? ''}
                    disabled={saving}
                    onChange={(e) =>
                      void choose(current.name, {
                        candidateId: e.target.value,
                        decision: 'pending',
                        reason: '',
                      })
                    }
                  >
                    <option value="">{translate('Brez izbire')}</option>
                    {current.candidates.map((c) => (
                      <option key={c.id} value={c.id}>
                        {c.name} · {c.documentCode}
                      </option>
                    ))}
                  </select>
                </Field>
                {candidate && (
                  <>
                    <dl>
                      <dt>{translate('Proizvajalec')}</dt>
                      <dd>{candidate.manufacturer}</dd>
                      <dt>{translate('EPD')}</dt>
                      <dd>{candidate.documentCode}</dd>
                      <dt>{translate('Deklarirana enota')}</dt>
                      <dd>
                        {candidate.declaredAmount ?? '?'} {candidate.declaredUnit || '?'}
                      </dd>
                      <dt>{translate('GWP-total, A1–A3')}</dt>
                      <dd>
                        {candidate.factor ?? translate('Nerazrešeno')}
                        {translate(' kg CO₂e / deklarirano enoto')}
                      </dd>
                      <dt>{translate('Metoda')}</dt>
                      <dd>{candidate.method ?? translate('Nerazrešena')}</dd>
                      <dt>{translate('Veljavnost do')}</dt>
                      <dd>{candidate.validUntil ?? translate('Neznano')}</dd>
                    </dl>
                    <p>{translate(candidate.reason)}</p>
                    {candidate.pdf && (
                      <Button
                        variant="outline"
                        onClick={() =>
                          void download(
                            candidate.pdf!,
                            `${candidate.documentCode.replace(/[^a-zA-Z0-9-]/gu, '_')}.pdf`,
                          )
                        }
                      >
                        {translate('Prenesi izvirni EPD')}
                        {candidate.page ? translate(' · stran {0}', { 0: candidate.page }) : ''}
                      </Button>
                    )}
                    {candidate.sourceUrl.startsWith('https://') && (
                      <p>
                        <a href={candidate.sourceUrl} target="_blank" rel="noreferrer">
                          {translate('Zapis izvornega registra')}
                        </a>
                      </p>
                    )}
                    {[...blockers, ...candidate.warnings, ...current.warnings].length > 0 && (
                      <ul>
                        {[
                          ...new Set([...blockers, ...candidate.warnings, ...current.warnings]),
                        ].map((s) => (
                          <li key={s}>{translate(s)}</li>
                        ))}
                      </ul>
                    )}
                    <Field label={translate('Utemeljitev pregleda')} name="quarry-review-reason">
                      <textarea
                        id="quarry-review-reason"
                        value={reason}
                        onChange={(e) => setReason(e.target.value)}
                      />
                    </Field>
                    <label className="check-label">
                      <input
                        type="checkbox"
                        checked={ack}
                        onChange={(e) => setAck(e.target.checked)}
                      />
                      {translate(
                        'Preveril sem izvirnik, uporabo izdelka in deklarirano enoto za ta delovni scenarij.',
                      )}
                    </label>
                    <div className="actions">
                      <Button
                        disabled={saving || !ack || !reason.trim() || !!blockers.length}
                        onClick={() =>
                          void choose(current.name, {
                            candidateId: candidate.id,
                            decision: 'accepted',
                            reason: reason.trim(),
                            reviewedAt: new Date().toISOString(),
                          })
                        }
                      >
                        {translate('Potrdi za delovni scenarij')}
                      </Button>
                      <Button
                        variant="quiet"
                        disabled={saving || !reason.trim()}
                        onClick={() =>
                          void choose(current.name, {
                            candidateId: candidate.id,
                            decision: 'rejected',
                            reason: reason.trim(),
                            reviewedAt: new Date().toISOString(),
                          })
                        }
                      >
                        {translate('Zavrni predlog')}
                      </Button>
                    </div>
                    {!!blockers.length && (
                      <p>
                        {translate(
                          'Potrditev čaka na razrešitev podatkov v izvirniku. Ta predlog ni vključen v številčni predogled.',
                        )}
                      </p>
                    )}
                  </>
                )}
                {!current.candidates.length && (
                  <p>
                    {current.warnings.map((message) => translate(message)).join(' ') ||
                      translate('Quarry ni vrnil ustreznega kandidata.')}
                  </p>
                )}
              </>
            )}
          </Panel>
        </div>
      )}
      {step === 'scope' && (
        <Panel>
          <h3>{translate('Obseg delovne primerjave')}</h3>
          <p>
            {translate(
              'Proizvodnja materialov, A1–A3. Rezultat je absoluten, v kg CO₂e. Manjkajoče faze niso vključene. Modul D se ne odšteva.',
            )}
          </p>
          <ul>
            {study.warnings.map((w) => (
              <li key={w}>{translate(w)}</li>
            ))}
          </ul>
          <p>
            {translate(
              'Ohranjene so dejanske različne sestave in količine variant A, B in C. Konstrukcijska in toplotna enakovrednost ostajata za strokovni pregled.',
            )}
          </p>
        </Panel>
      )}
      {(step === 'calculation' || step === 'comparison' || step === 'report') && (
        <>
          <Panel>
            <h3>
              {step === 'comparison'
                ? translate('Primerjava enakega znanega obsega')
                : translate('Informativni izračun iz predlogov')}
            </h3>
            <p>
              {eligible}
              {translate(' od ')}
              {study.materials.length}
              {translate(' materialov ima vsaj eno številčno uporabno povezavo v predogledu. ')}
              {accepted}
              {translate(
                ' povezav je ročno pregledanih. Delni seštevki niso odtis celotne stavbe.',
              )}
            </p>
            {comparison.length ? (
              comparison.map((group) => (
                <div key={translate(group.method)} className="quarry-comparison">
                  <h4>{group.materials.join(', ')}</h4>
                  <p>
                    {translate(group.method)}
                    {translate(' · enaki materiali in EPD-ji v vseh treh variantah')}
                  </p>
                  <div className="quarry-variant-cards">
                    {group.totals.map((t) => (
                      <div key={t.variantId}>
                        <strong>{study.variants.find((v) => v.id === t.variantId)?.name}</strong>
                        <p className="quarry-total">
                          {number(t.total)} <small>{translate('kg CO₂e')}</small>
                        </p>
                        <small>
                          {translate('Razlika proti A:')}{' '}
                          {number(
                            sumDecimals([
                              t.total,
                              group.totals[0].total === '0'
                                ? '0'
                                : group.totals[0].total.startsWith('-')
                                  ? group.totals[0].total.slice(1)
                                  : '-' + group.totals[0].total,
                            ]),
                          )}{' '}
                          {translate('kg CO₂e')}
                        </small>
                      </div>
                    ))}
                  </div>
                </div>
              ))
            ) : (
              <Notice>{translate('Za skupno primerjavo še ni enakega znanega obsega.')}</Notice>
            )}
            <p>
              {translate(
                'Variant ne razvrščamo po skupnem odtisu, dokler obseg in metode niso primerljivi. Negativen rezultat lesa za A1–A3 vključuje biogeni ogljik; ni dokaz negativnega odtisa celotnega življenjskega cikla.',
              )}
            </p>
          </Panel>
          <Panel>
            <h3>{translate('Izračun po materialih')}</h3>
            <div className="table-scroll">
              <table>
                <thead>
                  <tr>
                    <th>{translate('Varianta')}</th>
                    <th>{translate('Material / EPD')}</th>
                    <th>{translate('Količina iz popisa')}</th>
                    <th>{translate('Faktor / osnova')}</th>
                    <th>{translate('Predogled kg CO₂e')}</th>
                    <th>{translate('Odprto')}</th>
                  </tr>
                </thead>
                <tbody>
                  {lines.map((l) => (
                    <tr key={`${l.variantId}:${l.material}`}>
                      <td>{l.variantId}</td>
                      <td>
                        {l.material}
                        <small className="quarry-cell-note">{l.candidate?.documentCode}</small>
                      </td>
                      <td>
                        {number(l.quantity)} {l.unit}
                      </td>
                      <td>
                        {l.candidate?.factor ?? '—'} / {l.candidate?.declaredAmount ?? '?'}{' '}
                        {l.candidate?.declaredUnit}
                      </td>
                      <td>{number(l.total)}</td>
                      <td>
                        {l.issues.length
                          ? l.issues.map((message) => translate(message)).join(' ')
                          : l.pending
                            ? translate('Ročna potrditev povezave')
                            : translate('Pregledano za delovni scenarij')}
                      </td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </Panel>
          {step === 'report' && (
            <Panel>
              <h3>{translate('Izvoz delovnega poročila')}</h3>
              <p>
                {translate(
                  'Izvoz vsebuje izvorne količine, izbrane EPD-je, razloge, odprte podatke, predogled in odločitve pregleda. Status ostane osnutek.',
                )}
              </p>
              <Button onClick={() => exportReport(study)}>
                {translate('Prenesi poročilo JSON')}
              </Button>{' '}
              <Button
                variant="outline"
                onClick={() => void download(study.evidence, 'quarry-izvorni-odgovori.json')}
              >
                {translate('Prenesi dokazila Quarry')}
              </Button>
            </Panel>
          )}
        </>
      )}
    </div>
  );
}
