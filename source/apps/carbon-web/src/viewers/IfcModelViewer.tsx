import { t, useLocale } from '../i18n';
import { useEffect, useState } from 'react';
import type { Base } from '@building-carbon/contracts';
import { Busy, Button, ErrorNotice, JsonDetails, Notice } from '../components/ui';
import { cancelled, transferLabel, useArtifact } from './artifact';
import { IFC_SOURCE_MAX_BYTES } from './ifcArchive';
import { convertIfcGeometry } from './ifcConversion';
import type { IfcGeometryProvenance } from './ifcConversion';
import FragmentsViewer from './FragmentsViewer';

export default function IfcModelViewer(props: {
  artifact: Base.DatasetArtifactRef;
  revision: Base.ModelRevision;
  elements: readonly Base.ElementRevision[];
  selectedElementId: string | null;
  onSelectElement(id: string | null): void;
  onClose(): void;
}) {
  useLocale();
  const source = useArtifact(props.artifact, IFC_SOURCE_MAX_BYTES);
  const [state, setState] = useState<{
    error: unknown;
    percent: number;
    geometry: { blob: Blob; provenance: IfcGeometryProvenance } | null;
  }>({ error: null, percent: 0, geometry: null });
  const [attempt, setAttempt] = useState(0);
  useEffect(() => {
    if (!source.blob) return;
    const controller = new AbortController();
    setState({ error: null, percent: 0, geometry: null });
    void convertIfcGeometry(
      source.blob,
      props.artifact.content_hash,
      props.revision.schema_id,
      controller.signal,
      (percent) => {
        if (!controller.signal.aborted) setState((old) => ({ ...old, percent }));
      },
    ).then(
      (geometry) => {
        if (!controller.signal.aborted) setState((old) => ({ ...old, geometry }));
      },
      (error) => {
        if (!controller.signal.aborted && !cancelled(error)) setState((old) => ({ ...old, error }));
      },
    );
    return () => controller.abort();
  }, [source.blob, props.artifact.content_hash, props.revision.schema_id, attempt]);
  return (
    <div aria-label={t('Lokalni prikaz izvirnega IFC')}>
      <Notice>
        {t(
          'Prikaz se pripravi lokalno iz preverjenega izvirnika. Izbor se poveže samo z enoličnim GlobalId iste modelne revizije. Količine in njihovi pregledi ostanejo vezani na strežniški popis.',
        )}
      </Notice>
      {!state.geometry && (
        <>
          <div className="viewer-toolbar">
            <strong>
              {t('IFC · ')}
              {props.revision.schema_id}
            </strong>
            <Button variant="outline" onClick={props.onClose}>
              {t('Prekliči odpiranje modela')}
            </Button>
          </div>
          {source.loading ? (
            <Busy>
              {t('Prenašam izvirni IFC · ')}
              {transferLabel(source.loaded, source.total)}
            </Busy>
          ) : !source.error && !state.error ? (
            <Busy>
              {t('Pripravljam lokalni prikaz · ')}
              {state.percent}%
            </Busy>
          ) : null}
          <ErrorNotice
            error={source.error ?? state.error}
            retry={() => {
              if (source.error) source.retry();
              else setAttempt((old) => old + 1);
            }}
          />
        </>
      )}
      {state.geometry && (
        <>
          <FragmentsViewer
            {...props}
            preparedGeometry={{
              blob: state.geometry.blob,
              label: 'preverjen izvirnik · lokalni prikaz',
            }}
          />
          <JsonDetails
            value={state.geometry.provenance}
            title={t('Izvor in nastavitve lokalnega prikaza')}
          />
        </>
      )}
    </div>
  );
}
