import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import { Building2, Focus, Scan } from 'lucide-react';
import { useApp } from '../auth';
import { Button, ErrorNotice } from '../components/ui';
import { ModelHelp } from '../components/ModelHelp';
import { convertIfcGeometry } from './ifcConversion';
import { FragmentScene } from './fragmentsScene';
import { GeometryCache } from './geometryCache';
import { IFC_SOURCE_MAX_BYTES } from './ifcArchive';
import type { QuarryStudy } from '../domain/quarryStudy';

export default function StudyModelCanvas({
  variant,
  selected,
  visible,
  colors,
  onPick,
  cache,
  toolbar,
}: {
  variant: QuarryStudy['variants'][number];
  selected: string | null;
  visible: string[] | null;
  colors: { color: number; guids: string[] }[];
  onPick: (guid: string | null) => void;
  cache: GeometryCache;
  toolbar?: ReactNode;
}) {
  useLocale();
  const { api } = useApp();
  const host = useRef<HTMLDivElement>(null),
    scene = useRef<FragmentScene | null>(null);
  const pick = useRef(onPick);
  pick.current = onPick;
  const [phase, setPhase] = useState('Pripravljam 3D-model …'),
    [error, setError] = useState<unknown>(null);
  const [ready, setReady] = useState(false),
    [attempt, setAttempt] = useState(0);
  const queue = useRef(Promise.resolve());
  const enqueue = (work: (s: FragmentScene) => Promise<unknown>) => {
    const current = scene.current;
    queue.current = queue.current
      .then(async () => {
        if (current && current === scene.current) await work(current);
      })
      .catch((e) => {
        if (current === scene.current) setError(e);
      });
  };
  useEffect(() => {
    const abort = new AbortController(),
      timeout = window.setTimeout(
        () =>
          abort.abort(
            new DOMException('3D-priprava je presegla časovno omejitev.', 'TimeoutError'),
          ),
        90_000,
      );
    let owned: FragmentScene | null = null;
    setReady(false);
    setError(null);
    setPhase('Nalagam preverjeni izvirnik IFC …');
    void (async () => {
      let geometry = cache.get(variant.ifc.content_hash);
      if (!geometry) {
        const blob = await api.artifact(variant.ifc.artifact_id, variant.ifc.content_hash, {
          signal: abort.signal,
          maxBytes: IFC_SOURCE_MAX_BYTES,
        });
        geometry = await convertIfcGeometry(
          blob,
          variant.ifc.content_hash,
          variant.model!.schema,
          abort.signal,
          (p) => setPhase(`Pripravljam geometrijo · ${Math.round(p)} %`),
        );
        abort.signal.throwIfAborted();
        cache.set(geometry);
      }
      setPhase('Odpiram geometrijo …');
      abort.signal.throwIfAborted();
      if (!host.current) return;
      owned = new FragmentScene(
        host.current,
        `study-${variant.id}-${crypto.randomUUID()}`,
        (hit) => pick.current(hit?.guid ?? null),
        (e) => {
          if (!abort.signal.aborted) setError(e);
        },
      );
      await owned.load(geometry.blob, abort.signal);
      abort.signal.throwIfAborted();
      scene.current = owned;
      setReady(true);
      setPhase('3D-model je pripravljen');
    })()
      .catch((e) => {
        if (!abort.signal.aborted || abort.signal.reason?.name === 'TimeoutError') setError(e);
        owned?.dispose();
      })
      .finally(() => window.clearTimeout(timeout));
    return () => {
      window.clearTimeout(timeout);
      abort.abort();
      scene.current = null;
      owned?.dispose();
    };
  }, [
    api,
    variant.ifc.artifact_id,
    variant.ifc.content_hash,
    variant.id,
    variant.model?.schema,
    cache,
    attempt,
  ]);
  const visibilityKey = JSON.stringify(visible),
    colorsKey = JSON.stringify(colors);
  useEffect(() => {
    if (ready)
      enqueue(async (s) => {
        await s.visibleGuids(visible);
        await s.paintGuids(colors, selected);
      });
    // Serialized updates avoid racing a new selection against a previous worker reply.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [ready, visibilityKey, colorsKey, selected]);
  return (
    <div className="study-viewport">
      <div className="study-view-tools">
        {toolbar && <div className="study-display-tools">{toolbar}</div>}
        <div className="study-camera-action model-help-control">
          <Button
            variant="outline"
            disabled={!ready}
            onClick={() =>
              enqueue((s) =>
                s
                  .reset()
                  .then(() => s.visibleGuids(visible))
                  .then(() => s.paintGuids(colors, selected)),
              )
            }
          >
            <Building2 size={16} aria-hidden="true" />
            <span className="button-text">{t('Celotna stavba')}</span>
          </Button>
          <ModelHelp kind="reset" label={t('Celotna stavba')} />
        </div>
        <div className="study-camera-action model-help-control">
          <Button
            variant="outline"
            disabled={!ready || !selected}
            onClick={() => enqueue((s) => s.focusGuid(selected!))}
          >
            <Focus size={16} aria-hidden="true" />
            <span className="button-text">{t('Približaj element')}</span>
          </Button>
          <ModelHelp kind="focus" label={t('Približaj element')} />
        </div>
        <div className="study-camera-action model-help-control">
          <Button
            variant="outline"
            disabled={!ready || !selected}
            onClick={() => enqueue((s) => s.visibleGuids([selected!]))}
          >
            <Scan size={16} aria-hidden="true" />
            <span className="button-text">{t('Samo element')}</span>
          </Button>
          <ModelHelp kind="isolate" label={t('Samo element')} />
        </div>
      </div>
      <div className="study-canvas" ref={host} data-testid="study-canvas" aria-busy={!ready} />
      {!ready && !error && (
        <p className="study-canvas-status" role="status">
          {t(phase)}
        </p>
      )}
      {!!error && (
        <div className="study-canvas-error">
          <ErrorNotice error={error} />
          <Button variant="outline" onClick={() => setAttempt((n) => n + 1)}>
            {t('Ponovno odpri 3D')}
          </Button>
        </div>
      )}
      <div className="study-view-caption">
        <span>{t('Vleci za zasuk · kolešček za približanje · desni gumb za premik')}</span>
      </div>
    </div>
  );
}
