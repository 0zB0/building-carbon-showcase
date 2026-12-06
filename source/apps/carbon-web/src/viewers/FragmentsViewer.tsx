import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import type { Base } from '@building-carbon/contracts';
import { Busy, Button, ErrorNotice, Notice } from '../components/ui';
import {
  FRAGMENTS_MAX_BYTES,
  transferLabel,
  useArtifact,
  VIEWER_TIMEOUT_MS,
  cancelled,
} from './artifact';
import { FragmentScene } from './fragmentsScene';
import type { FragmentPick } from './fragmentsScene';
import { elementFromGuid } from './ifcIdentity';

export default function FragmentsViewer({
  artifact,
  revision,
  elements,
  selectedElementId,
  onSelectElement,
  onClose,
  preparedGeometry,
}: {
  artifact: Base.DatasetArtifactRef;
  revision: Base.ModelRevision;
  elements: readonly Base.ElementRevision[];
  selectedElementId: string | null;
  onSelectElement: (id: string | null) => void;
  onClose: () => void;
  preparedGeometry?: { blob: Blob; label: string };
}) {
  useLocale();
  const transferred = useArtifact(artifact, FRAGMENTS_MAX_BYTES, !preparedGeometry);
  const source = preparedGeometry
    ? {
        blob: preparedGeometry.blob,
        loading: false,
        error: null,
        loaded: preparedGeometry.blob.size,
        total: preparedGeometry.blob.size,
        retry: () => {},
      }
    : transferred;
  const container = useRef<HTMLDivElement>(null),
    runtime = useRef<FragmentScene | null>(null);
  const [error, setError] = useState<unknown>(null),
    [ready, setReady] = useState(false),
    [localId, setLocalId] = useState<number | null>(null),
    [unresolved, setUnresolved] = useState<string | null>(null),
    [operating, setOperating] = useState(false);
  const latest = useRef({ elements, revision, onSelectElement });
  latest.current = { elements, revision, onSelectElement };
  useEffect(() => {
    if (!source.blob || !container.current) return;
    const controller = new AbortController();
    const timeout = window.setTimeout(
      () =>
        controller.abort(
          new DOMException(
            'Čas za pripravo modela je potekel. Preveri lokalni worker in CSP.',
            'TimeoutError',
          ),
        ),
      VIEWER_TIMEOUT_MS,
    );
    let scene: FragmentScene | undefined;
    setError(null);
    setReady(false);
    setUnresolved(null);
    setLocalId(null);
    const pick = (value: FragmentPick | null) => {
      if (controller.signal.aborted) return;
      const { elements, revision, onSelectElement } = latest.current;
      const element = value ? elementFromGuid(elements, revision, value.guid) : null;
      setLocalId(value?.localId ?? null);
      onSelectElement(element?.id ?? null);
      setUnresolved(
        value && !element
          ? `Geometrija ${value.localId} nima enolične povezave GlobalId z naloženimi elementi pripete revizije. Količina ni bila pripisana.`
          : null,
      );
      void scene?.showGuid(value?.guid ?? null).catch((failure) => {
        if (!controller.signal.aborted) setError(failure);
      });
    };
    try {
      scene = new FragmentScene(container.current, revision.id, pick, (failure) => {
        if (!controller.signal.aborted) {
          setError(failure);
          setReady(false);
          scene?.dispose();
        }
      });
      runtime.current = scene;
      void scene
        .load(source.blob, controller.signal)
        .then(
          () => {
            if (!controller.signal.aborted) setReady(true);
          },
          (failure) => {
            if (!cancelled(failure)) setError(failure);
            scene?.dispose();
          },
        )
        .finally(() => window.clearTimeout(timeout));
    } catch (failure) {
      setError(failure);
      window.clearTimeout(timeout);
      scene?.dispose();
    }
    return () => {
      window.clearTimeout(timeout);
      controller.abort();
      runtime.current = null;
      scene?.dispose();
    };
  }, [source.blob, revision.id]);
  useEffect(() => {
    if (!ready || !runtime.current) return;
    let active = true;
    const selected = latest.current.elements.find((element) => element.id === selectedElementId);
    if (!selectedElementId) return;
    if (
      !selected ||
      !elementFromGuid(latest.current.elements, latest.current.revision, selected.global_id)
    ) {
      setLocalId(null);
      setUnresolved('Za izbor manjka enoličen GlobalId in točna modelna revizija.');
      return;
    }
    setOperating(true);
    void runtime.current
      .showGuid(selected.global_id)
      .then(
        (value) => {
          if (!active) return;
          setLocalId(value);
          setUnresolved(
            value === null
              ? 'Izbrani element nima geometrije s tem GlobalId v pripetem artefaktu.'
              : null,
          );
        },
        (failure) => {
          if (active && !cancelled(failure)) setError(failure);
        },
      )
      .finally(() => {
        if (active) setOperating(false);
      });
    return () => {
      active = false;
    };
  }, [selectedElementId, ready]);
  async function act(operation: (scene: FragmentScene) => Promise<void>) {
    if (!runtime.current) return;
    setOperating(true);
    setError(null);
    try {
      await operation(runtime.current);
    } catch (failure) {
      if (!cancelled(failure)) setError(failure);
    } finally {
      setOperating(false);
    }
  }
  return (
    <div className="source-viewer" aria-label={t('Pregledovalnik IFC Fragments')}>
      <div className="viewer-toolbar">
        <strong>
          {t('IFC · ')}
          {revision.schema_id} ·{' '}
          {preparedGeometry?.label ??
            (source.blob ? t('preverjen SHA-256') : t('preverjanje vira'))}
        </strong>
        <Button variant="outline" onClick={onClose}>
          {!ready && !error && !source.error ? t('Prekliči odpiranje modela') : t('Zapri model')}
        </Button>
      </div>
      {source.loading && (
        <Busy>
          {t('Prenašam geometrijo · ')}
          {transferLabel(source.loaded, source.total)}
        </Busy>
      )}
      {!source.loading && !ready && !error && !source.error && (
        <Busy>{t('Pripravljam model …')}</Busy>
      )}
      <ErrorNotice error={source.error ?? error} retry={source.error ? source.retry : undefined} />
      {unresolved && <Notice tone="warning">{unresolved}</Notice>}
      <div className="ifc-canvas" ref={container} aria-busy={!ready && !error && !source.error} />
      <div className="viewer-toolbar">
        <Button
          variant="outline"
          disabled={!ready || localId === null || operating}
          onClick={() => {
            void act((scene) => scene.fitSelection(localId!));
          }}
        >
          {t('Približaj izbranemu')}
        </Button>
        <Button
          variant="outline"
          disabled={!ready || localId === null || operating}
          onClick={() => {
            void act((scene) => scene.isolate(localId!));
          }}
        >
          {t('Izoliraj')}
        </Button>
        <Button
          variant="outline"
          disabled={!ready || operating}
          onClick={() => {
            void act(async (scene) => {
              await scene.reset();
              setLocalId(null);
              setUnresolved(null);
              onSelectElement(null);
            });
          }}
        >
          {t('Ponastavi model')}
        </Button>
      </div>
      <p className="muted">
        {t(
          'Vrtenje: levi gumb miške. Premik: desni gumb ali smerne tipke na platnu. Povečava: kolešček. Enake elemente izbereš v besedilnem seznamu pod modelom.',
        )}
      </p>
      <p role="status">
        {ready
          ? localId === null
            ? t('Model je pripravljen. Izberi element.')
            : t('Izbrana geometrija: {0}.', { 0: localId })
          : t('Model še ni pripravljen.')}
      </p>
    </div>
  );
}
