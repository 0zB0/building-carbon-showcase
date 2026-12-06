import { t, useLocale } from '../i18n';
import { createContext, useCallback, useContext, useEffect, useRef, useState } from 'react';
import type { Dispatch, MutableRefObject, ReactNode, SetStateAction } from 'react';
import type { Base } from '@building-carbon/contracts';
import type { EpdProposalDraft } from '../pages/EpdProposals';
import type { ScheduleMapping, ScheduleSheet } from '../domain/workbenchSchedule';
import type { SchedulePublishCheckpoint, SourceCheckpoint } from '../domain/workbenchImport';
import type { ApiClient } from '../api/client';
import {
  readWorkbenchState,
  WorkbenchPersistence,
  WORKBENCH_STATE_LIMIT,
} from '../domain/workbenchPersistence';
import type { WorkbenchArtifact, WorkbenchState } from '../domain/workbenchPersistence';
import type { WorkbenchJourney } from '../domain/workbenchJourney';

export type WorkbenchDocument = {
  id: string;
  name: string;
  hash: string;
  phase: 'reading' | 'ready' | 'review' | 'error';
  progress: string;
  issues: string[];
  artifact?: Base.DatasetArtifactRef;
  original?: WorkbenchArtifact;
  drafts: EpdProposalDraft[];
  pageCount?: number;
  tableCount?: number;
  checkpoint?: SourceCheckpoint;
  processingJobId?: string;
  processingKey?: string;
  processingResultHash?: string;
};
export type WorkbenchSchedule = {
  id: string;
  name: string;
  hash: string;
  sheets: ScheduleSheet[];
  mappings: Record<string, ScheduleMapping>;
  enabled: string[];
  publishedKeys?: string[];
};
type Session = {
  documents: WorkbenchDocument[];
  setDocuments: Dispatch<SetStateAction<WorkbenchDocument[]>>;
  schedules: WorkbenchSchedule[];
  setSchedules: Dispatch<SetStateAction<WorkbenchSchedule[]>>;
  busy: boolean;
  setBusy: Dispatch<SetStateAction<boolean>>;
  controller: MutableRefObject<AbortController | null>;
  publishCheckpoint: MutableRefObject<SchedulePublishCheckpoint>;
  selectedLines: string[];
  setSelectedLines: Dispatch<SetStateAction<string[]>>;
  mappingAck: boolean;
  setMappingAck: Dispatch<SetStateAction<boolean>>;
  requirementsId: string;
  setRequirementsId: Dispatch<SetStateAction<string>>;
  scope: string;
  setScope: Dispatch<SetStateAction<string>>;
  scopeAck: boolean;
  setScopeAck: Dispatch<SetStateAction<boolean>>;
  persistence: 'loading' | 'saved' | 'saving' | 'error' | 'local';
  persistenceError: unknown;
  flush: () => Promise<void>;
  journey: WorkbenchJourney;
  setJourney: Dispatch<SetStateAction<WorkbenchJourney>>;
  saveJourney: (value: WorkbenchJourney) => Promise<void>;
};
const Context = createContext<Session | null>(null);
export function WorkbenchSessionProvider({
  children,
  api,
  projectId = '',
  enabled = true,
}: {
  children: ReactNode;
  api?: ApiClient;
  projectId?: string;
  enabled?: boolean;
}) {
  useLocale();
  const [documents, setDocuments] = useState<WorkbenchDocument[]>([]),
    [schedules, setSchedules] = useState<WorkbenchSchedule[]>([]),
    [busy, setBusy] = useState(false);
  const [journey, setJourney] = useState<WorkbenchJourney>({ step: 'documents' });
  const controller = useRef<AbortController | null>(null);
  const publishCheckpoint = useRef<SchedulePublishCheckpoint>({
    createKey: crypto.randomUUID(),
    prepareKey: crypto.randomUUID(),
    commitKey: crypto.randomUUID(),
  });
  const [selectedLines, setSelectedLines] = useState<string[]>([]),
    [mappingAck, setMappingAck] = useState(false);
  const [requirementsId, setRequirementsId] = useState(''),
    [scope, setScope] = useState(''),
    [scopeAck, setScopeAck] = useState(false);
  const [loaded, setLoaded] = useState(!api),
    [persistence, setPersistence] = useState<Session['persistence']>(api ? 'loading' : 'local'),
    [persistenceError, setPersistenceError] = useState<unknown>(null);
  const store = useRef<WorkbenchPersistence | null>(null),
    saved = useRef(''),
    latest = useRef(''),
    flight = useRef<Promise<void> | null>(null);
  const raw = JSON.stringify({
    version: 1,
    projectId,
    documents: documents.map((d) =>
      d.processingJobId && d.phase === 'reading'
        ? { ...d, progress: 'Obdelava poteka v ozadju.' }
        : d,
    ),
    schedules,
    selectedLines,
    mappingAck,
    requirementsId,
    scope,
    scopeAck,
    publishCheckpoint: publishCheckpoint.current,
    journey,
  } satisfies WorkbenchState);
  latest.current = raw;
  useEffect(() => {
    if (!api || !enabled || loaded) return;
    const abort = new AbortController();
    void (async () => {
      const head = await api.getWorkbenchState(projectId, abort.signal);
      store.current = new WorkbenchPersistence(api, projectId, head);
      if (head.state_artifact) {
        const a = head.state_artifact;
        const blob = await api.artifact(a.artifact_id, a.content_hash, {
          signal: abort.signal,
          maxBytes: WORKBENCH_STATE_LIMIT,
        });
        const state = readWorkbenchState(await blob.text(), projectId);
        abort.signal.throwIfAborted();
        // A browser-owned reader cannot still be running after reopening. The
        // persisted source allows explicit resumption without uploading again.
        state.documents = state.documents.map((d) =>
          d.phase === 'reading' && !d.processingJobId
            ? {
                ...d,
                phase: 'error',
                progress: 'Branje je bilo prekinjeno. Nadaljuj iz shranjenega izvirnika.',
              }
            : d,
        );
        setDocuments(state.documents);
        setSchedules(state.schedules);
        setSelectedLines(state.selectedLines);
        setMappingAck(state.mappingAck);
        setRequirementsId(state.requirementsId);
        setScope(state.scope);
        setScopeAck(state.scopeAck);
        publishCheckpoint.current = state.publishCheckpoint;
        setJourney(state.journey ?? { step: 'documents' });
        saved.current = JSON.stringify(state);
      } else saved.current = latest.current;
      setPersistence('saved');
      setLoaded(true);
    })().catch((e) => {
      if (!abort.signal.aborted) {
        setPersistenceError(e);
        setPersistence('error');
      }
    });
    return () => abort.abort();
  }, [api, projectId, enabled, loaded]);
  const flush = useCallback(async () => {
    if (!api || !store.current) return;
    if (flight.current) return flight.current;
    const saving = (async () => {
      setPersistence('saving');
      setPersistenceError(null);
      try {
        while (saved.current !== latest.current)
          saved.current = await store.current!.save(latest.current, new AbortController().signal);
        setPersistence('saved');
      } catch (e) {
        setPersistence('error');
        setPersistenceError(e);
        throw e;
      }
    })();
    flight.current = saving;
    try {
      await saving;
    } finally {
      if (flight.current === saving) flight.current = null;
    }
  }, [api]);
  const saveJourney = useCallback(
    async (value: WorkbenchJourney) => {
      // Store the exact write intent before making a side-effecting API request.
      // Updating the ref synchronously makes flush safe in this same event turn.
      latest.current = JSON.stringify({ ...JSON.parse(latest.current), journey: value });
      setJourney(value);
      await flush();
    },
    [flush],
  );
  useEffect(() => {
    if (!api || !loaded || saved.current === raw || persistence === 'error') return;
    const timer = setTimeout(() => {
      void flush().catch(() => undefined);
    }, 500);
    return () => clearTimeout(timer);
  }, [api, loaded, raw, flush, persistence]);
  useEffect(() => {
    if (!api || !loaded) return;
    const warn = (event: BeforeUnloadEvent) => {
      if (saved.current !== latest.current || flight.current) {
        event.preventDefault();
        event.returnValue = '';
      }
    };
    window.addEventListener('beforeunload', warn);
    return () => window.removeEventListener('beforeunload', warn);
  }, [api, loaded]);
  useEffect(
    () => () => controller.current?.abort(new DOMException('Projekt je zaprt.', 'AbortError')),
    [],
  );
  if (!loaded && enabled)
    return (
      <section className="panel" aria-live="polite">
        <p>
          {persistence === 'error'
            ? t(
                'Shranjeni pregled ni dostopen. Ponovno odpri projekt, da ne prepišeš obstoječih podatkov.',
              )
            : t('Odpiram shranjeni pregled projekta.')}
        </p>
        {persistenceError instanceof Error && (
          <p className="field-error">{t(persistenceError.message)}</p>
        )}
      </section>
    );
  return (
    <Context.Provider
      value={{
        documents,
        setDocuments,
        schedules,
        setSchedules,
        busy,
        setBusy,
        controller,
        publishCheckpoint,
        selectedLines,
        setSelectedLines,
        mappingAck,
        setMappingAck,
        requirementsId,
        setRequirementsId,
        scope,
        setScope,
        scopeAck,
        setScopeAck,
        persistence,
        journey,
        setJourney,
        saveJourney,
        persistenceError,
        flush,
      }}
    >
      {children}
    </Context.Provider>
  );
}
export function useWorkbenchSession() {
  const value = useContext(Context);
  if (!value) throw new Error('WORKBENCH_SESSION_REQUIRED');
  return value;
}
