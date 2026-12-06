import { useEffect, useRef, useState } from 'react';
import { Calculator, Download, RefreshCw } from 'lucide-react';
import { useApp } from '../auth';
import { useWorkbenchSession } from './WorkbenchSession';
import { Button, ErrorNotice, Panel } from './ui';
import { t, useLocale } from '../i18n';
import { downloadBlob } from '../domain/canonical';
import {
  defaultDemoSettings,
  DEMO_SOURCE_A,
  DEMO_STATICS_MEDIA,
  demoScenarioHash,
  readDemoJob,
  readDemoResult,
  validateDemoSettings,
} from '../domain/demoStatics';
import type { DemoJob, DemoResult, DemoSettings, DemoStaticsRecord } from '../domain/demoStatics';

const pause = (signal: AbortSignal) =>
  new Promise<void>((resolve, reject) => {
    const abort = () => {
      clearTimeout(timer);
      reject(signal.reason);
    };
    const timer = setTimeout(() => {
      signal.removeEventListener('abort', abort);
      resolve();
    }, 2000);
    signal.addEventListener('abort', abort, { once: true });
  });
const stageText: Record<string, string> = {
  queued: 'Čaka na račun',
  geometry: 'Pripravljam demo stike',
  meshing: 'Izdelujem mrežo',
  assigning: 'Dodeljujem materiale in obtežbe',
  solving: 'Računam pomike in sile',
  completed: 'Demo račun je končan',
  failed: 'Demo račun ni uspel',
  interrupted: 'Demo račun je prekinjen',
};
export function OrganizerDemoStatics({
  projectId,
  packageHash,
  sourceHash,
  dirty,
  runSequence,
  onRunning,
  onSelect,
}: {
  projectId: string;
  packageHash: string;
  sourceHash: string;
  dirty: boolean;
  runSequence: number;
  onRunning: (running: boolean) => void;
  onSelect: (guid: string) => void;
}) {
  useLocale();
  const { api } = useApp();
  const session = useWorkbenchSession();
  const record = session.journey.organizerStatics;
  const [settings, setSettings] = useState<DemoSettings>(record?.settings ?? defaultDemoSettings);
  const [currentHash, setCurrentHash] = useState('');
  const [job, setJob] = useState<DemoJob | null>(null);
  const [result, setResult] = useState<DemoResult | null>(null);
  const [error, setError] = useState<unknown>(null);
  const [starting, setStarting] = useState(false);
  const [running, setRunning] = useState(false);
  const [observation, setObservation] = useState(0);
  const latest = useRef({ session, dirty, settings, sourceHash });
  latest.current = { session, dirty, settings, sourceHash };
  const startRef = useRef<() => void>(() => {});
  const seenRun = useRef(0);
  const controller = useRef<AbortController | null>(null);
  useEffect(() => {
    let active = true;
    setCurrentHash('');
    void demoScenarioHash(packageHash, DEMO_SOURCE_A, session.journey).then((hash) => {
      if (active) setCurrentHash(hash);
    });
    return () => {
      active = false;
    };
  }, [packageHash, session.journey.organizerAssemblies, session.journey.organizerScenario]);
  useEffect(() => {
    onRunning(starting || running);
  }, [starting, running, onRunning]);
  useEffect(
    () => () => {
      controller.current?.abort();
      onRunning(false);
    },
    [onRunning],
  );
  const start = async () => {
    if (starting || running || latest.current.dirty || sourceHash !== DEMO_SOURCE_A) return;
    setStarting(true);
    setError(null);
    setResult(null);
    setJob(null);
    controller.current?.abort();
    const c = new AbortController();
    controller.current = c;
    try {
      validateDemoSettings(settings);
      const snapshot = session.journey;
      const scenarioHash = await demoScenarioHash(packageHash, DEMO_SOURCE_A, snapshot);
      // The server independently reads the persisted CAS head and derives
      // member inputs from it. A stale or unsaved browser cannot supply a model.
      await session.saveJourney(snapshot);
      const next = readDemoJob(
        JSON.parse(
          await api.demoStatics(projectId, c.signal, {
            body: { packageHash, scenarioHash, settings },
          }),
        ),
      );
      c.signal.throwIfAborted();
      if (next.scenarioHash !== scenarioHash)
        throw new Error('Račun ne pripada shranjenemu scenariju.');
      const saved: DemoStaticsRecord = {
        version: 1,
        packageHash,
        sourceHash: DEMO_SOURCE_A,
        scenarioHash,
        settings: { ...settings },
        jobId: next.jobId,
        inputHash: next.inputHash,
      };
      if (
        (await demoScenarioHash(packageHash, DEMO_SOURCE_A, latest.current.session.journey)) !==
        scenarioHash
      )
        throw new Error('Scenarij se je med pripravo računa spremenil.');
      await latest.current.session.saveJourney({
        ...latest.current.session.journey,
        organizerStatics: saved,
      });
      setJob(next);
      setObservation((n) => n + 1);
    } catch (failure) {
      if (!c.signal.aborted) setError(failure);
    } finally {
      setStarting(false);
    }
  };
  startRef.current = () => {
    void start();
  };
  useEffect(() => {
    if (runSequence > seenRun.current) {
      seenRun.current = runSequence;
      startRef.current();
    }
  }, [runSequence]);
  useEffect(() => {
    if (!record || record.result) return;
    const c = new AbortController();
    controller.current = c;
    setRunning(true);
    setError(null);
    setResult(null);
    void (async () => {
      try {
        for (;;) {
          const next = readDemoJob(
            JSON.parse(await api.demoStatics(projectId, c.signal, { jobId: record.jobId })),
          );
          if (next.inputHash !== record.inputHash || next.scenarioHash !== record.scenarioHash)
            throw new Error('Račun ne pripada shranjenemu scenariju.');
          setJob(next);
          if (next.status === 'failed') throw new Error(next.error ?? t('Demo račun ni uspel'));
          if (next.status === 'completed') {
            const raw = await api.demoStatics(projectId, c.signal, {
              jobId: record.jobId,
              result: true,
            });
            const calculated = readDemoResult(raw, record);
            c.signal.throwIfAborted();
            setResult(calculated);
            const current = latest.current.session.journey;
            if (current.organizerStatics?.jobId !== record.jobId) return;
            const artifact = await api.uploadWorkbenchSource(
              projectId,
              new Blob([raw], { type: DEMO_STATICS_MEDIA }),
              crypto.randomUUID(),
              c.signal,
            );
            c.signal.throwIfAborted();
            if (latest.current.session.journey.organizerStatics?.jobId !== record.jobId) return;
            await latest.current.session.saveJourney({
              ...latest.current.session.journey,
              organizerStatics: { ...record, result: artifact },
            });
            return;
          }
          await pause(c.signal);
        }
      } catch (failure) {
        if (!c.signal.aborted) setError(failure);
      } finally {
        if (!c.signal.aborted) setRunning(false);
      }
    })();
    return () => {
      c.abort();
      setRunning(false);
    };
  }, [api, projectId, record?.jobId, record?.result?.artifact_id, observation]);
  useEffect(() => {
    if (!record?.result) return;
    const c = new AbortController();
    setResult(null);
    void api
      .artifact(record.result.artifact_id, record.result.content_hash, {
        signal: c.signal,
        maxBytes: 3 * 1024 * 1024,
      })
      .then((blob) => blob.text())
      .then((raw) => {
        if (!c.signal.aborted) setResult(readDemoResult(raw, record));
      })
      .catch((failure) => {
        if (!c.signal.aborted) setError(failure);
      });
    return () => c.abort();
  }, [api, record?.result?.artifact_id, record?.result?.content_hash]);
  const stale =
    !!record &&
    (sourceHash !== DEMO_SOURCE_A ||
      dirty ||
      currentHash !== record.scenarioHash ||
      JSON.stringify(settings) !== JSON.stringify(record.settings));
  const number = (n: number) =>
    n.toLocaleString(undefined, {
      maximumSignificantDigits: 5,
      notation: n !== 0 && Math.abs(n) < 0.0001 ? 'scientific' : 'standard',
    });
  const busy = starting || running;
  const inputs: {
    key: keyof DemoSettings;
    label: string;
    unit: string;
    min: number;
    max: number;
  }[] = [
    { key: 'floorKPa', label: 'Dodatna obtežba medetažne plošče', unit: 'kPa', min: 0, max: 20 },
    { key: 'roofKPa', label: 'Dodatna obtežba strehe', unit: 'kPa', min: 0, max: 20 },
    { key: 'lateralKN', label: 'Vodoravna sila na strehi', unit: 'kN', min: 0, max: 1000 },
    { key: 'meshMm', label: 'Največja velikost elementa mreže', unit: 'mm', min: 250, max: 1000 },
  ];
  return (
    <Panel className="demo-statics" aria-label={t('Demonstracijski statični račun')}>
      <details className="demo-statics-disclosure">
        <summary>
          <h2>
            <Calculator size={18} aria-hidden="true" /> {t('Demonstracijski statični račun')}
          </h2>
        </summary>
        <div className="demo-statics-content">
          <p>
            {t(
              'Demo predpostavke: povezana nosilna jedra, vpeti spodnji robovi temeljev in linearno elastični materiali. Rezultat ni preverjanje nosilnosti za gradnjo.',
            )}
          </p>
          <details>
            <summary>{t('Predpostavke in obtežbe')}</summary>
            <p>
              {t(
                'Beton: E = 30.000 MPa, ν = 0,20, ρ = 2.400 kg/m³. C12/15: E = 25.000 MPa. Opeka in les uporabljata izotropna demo približka; brez preverjanja armature, razpok ali porušitve.',
              )}
            </p>
            <p>
              {t(
                'Lastna teža jeder in dodatna masa iz shranjenih slojev sta vključeni. Masa armature iz predloge je samo demo obtežba. Okna, vrata in nenosilne predelne stene niso samostojni računski elementi.',
              )}
            </p>
            <div className="demo-statics-inputs">
              {inputs.map((input) => (
                <label key={input.key}>
                  {t(input.label)} ({input.unit})
                  <input
                    type="number"
                    min={input.min}
                    max={input.max}
                    step="any"
                    disabled={busy}
                    value={settings[input.key]}
                    onChange={(event) =>
                      setSettings({ ...settings, [input.key]: event.target.value })
                    }
                  />
                </label>
              ))}
            </div>
          </details>
          <div className="actions">
            <Button
              disabled={busy || dirty || sourceHash !== DEMO_SOURCE_A}
              onClick={() => void start()}
            >
              <RefreshCw size={16} />
              {t(busy ? 'Račun poteka …' : 'Izračunaj demo statiko')}
            </Button>
            {result && (
              <Button
                variant="outline"
                onClick={() =>
                  downloadBlob(
                    new Blob([JSON.stringify(result, null, 2)], { type: DEMO_STATICS_MEDIA }),
                    'demo-statics.json',
                  )
                }
              >
                <Download size={16} />
                {t('Prenesi demo rezultat')}
              </Button>
            )}
          </div>
          {sourceHash !== DEMO_SOURCE_A && (
            <p>
              {t(
                'Demo račun podpira geometrijo variante A. Materiale drugih variant lahko uporabite v shranjenih sestavah variante A.',
              )}
            </p>
          )}
          {dirty && <p role="status">{t('Pred računom shranite spremembe elementov.')}</p>}
          {(busy || job) && (
            <p role="status">
              {t(
                starting
                  ? 'Pripravljam shranjeni scenarij …'
                  : (stageText[job?.stage ?? 'queued'] ?? 'Račun poteka …'),
              )}
            </p>
          )}
          <ErrorNotice error={error} />
          {stale && (
            <p role="status" className="demo-statics-stale">
              {t(
                'ZASTAREL REZULTAT: scenarij ali predpostavke so se spremenili. Potreben je nov račun.',
              )}
            </p>
          )}
          {result && (
            <div className={stale ? 'demo-statics-results stale' : 'demo-statics-results'}>
              <div className="demo-statics-metrics">
                <div>
                  <small>{t('Največji pomik')}</small>
                  <strong>{number(result.maxDisplacementMm)} mm</strong>
                </div>
                <div>
                  <small>{t('Navpična reakcija')}</small>
                  <strong>{number(result.reactionForceKN[2])} kN</strong>
                </div>
                <div>
                  <small>{t('Ravnotežje sil / momentov')}</small>
                  <strong>
                    {number(result.forceBalanceRelative * 100)} % /{' '}
                    {number(result.momentBalanceRelative * 100)} %
                  </strong>
                </div>
                <div>
                  <small>{t('Mreža')}</small>
                  <strong>
                    {result.nodes.toLocaleString()} / {result.elements.toLocaleString()}
                  </strong>
                  <small>{t('vozlišča / tetraedri drugega reda')}</small>
                </div>
              </div>
              <p>
                {result.solver} · {t('Demo račun je končan')} · {t('Nosilnost ni potrjena')}
              </p>
              <p>
                {t(
                  'Prerez sten in temeljev je horizontalen, prerez plošč pa vertikalen na sredini razpona. Prikazani so približni rezultanti v globalnih smereh X/Y/Z, ne maksimalne projektne sile ali preverjanje armature.',
                )}
              </p>
              <div className="demo-statics-table">
                <table>
                  <thead>
                    <tr>
                      <th>{t('Element')}</th>
                      <th>{t('Pomik')} (mm)</th>
                      <th>{t('Prerez')}</th>
                      <th>Fˣ / Fʸ / Fᶻ (kN)</th>
                      <th>Mˣ / Mʸ / Mᶻ (kNm)</th>
                    </tr>
                  </thead>
                  <tbody>
                    {result.members.map((m) => (
                      <tr key={m.guid}>
                        <td>
                          <button type="button" onClick={() => onSelect(m.guid)}>
                            {m.tag}
                          </button>
                        </td>
                        <td>{number(m.maxDisplacementMm)}</td>
                        <td>
                          {m.sectionAxis === 0 ? 'X' : 'Z'} = {number(m.sectionZMm / 1000)} m
                        </td>
                        <td>{m.sectionForceKN.map(number).join(' / ')}</td>
                        <td>{m.sectionMomentKNm.map(number).join(' / ')}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            </div>
          )}
        </div>
      </details>
    </Panel>
  );
}
