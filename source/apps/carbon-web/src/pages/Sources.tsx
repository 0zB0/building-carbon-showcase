import { t, useLocale } from '../i18n';
import { FileText, Link2 } from 'lucide-react';
import { PvNumericAuthoring } from './PvNumeric';
import { lazy, Suspense, useEffect, useRef, useState } from 'react';
import { Link, useSearchParams } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, InventoryRt, WholeLife } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useCoreScenarios, useDatasetRecords, useDatasets } from '../data';
import { DataTable } from '../components/DataTable';
import { ReviewBatch } from '../components/ReviewBatch';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  PageTitle,
  Panel,
  State,
  useIntentKey,
  usePreparedIntent,
} from '../components/ui';
import { buildCatalogEntry } from '../domain/catalog';
import { EpdProposals } from './EpdProposals';
import { EpdMatching } from './EpdMatching';
import type { MatchingDraft } from '../domain/workbenchJourney';
import type { EpdProposalDraft } from './EpdProposals';
import { epdProgrammeEvidenceMatches } from '../domain/epdProposal';
import { hubProgrammeValidity } from '../domain/epdProgramme';
import {
  proposalMethodMatches,
  validateProposalReview,
  reviewedReferenceConditions,
} from '../domain/epdReview';
import type { CatalogEntry } from '../domain/catalog';
import { quantityMeaningOptions } from '../domain/ifcQuantities';
import { downloadBlob, hashRecord, sha256 } from '../domain/canonical';
import { ref } from '../domain/inventory';
import { buildMaterialMappingRule } from '../domain/mapping';
import { reviewDependencyHashes } from '../domain/review';
import type { ReviewArtifact, ReviewSource, ReviewSubjects } from '../domain/review';
import {
  acceptedObservation,
  confirmsProposal,
  impactReviewProposal,
} from '../domain/reviewProposal';
import type { ImpactCatalogRevision } from '../domain/reviewProposal';
import { ImportIssues } from './Inventory';
import { JobPanel } from './Results';
import { ResourceEditor } from './Resources';
import { EpdContexts } from './EpdContexts';
import { EpdSourceSets } from './EpdSourceSets';
import { QuantityBasisAuthoring } from './QuantityBasisAuthoring';
import { PvSourceAuthoring } from './PvSources';
import { IfcReplacement } from './IfcReplacement';
import { UrlSources, SourceRetrievalLookup } from './UrlSources';
import { InventoryCompleteness, isInventoryEvidence } from './InventoryCompleteness';
import {
  inventoryFromEvidence,
  inventoryLimit,
  inventoryMedia,
  inventoryStates,
  categoryLabels,
} from '../domain/inventoryCompleteness';
import type { PdfRegionDraft } from '../viewers/PdfEvidenceViewer';
const PdfEvidenceViewer = lazy(() => import('../viewers/PdfEvidenceViewer'));
type InventoryArtifact = ReviewArtifact & {
  origin: 'inventory';
  byte_length: number;
  declaration: InventoryRt.Declaration;
};
type RecoveredEvidenceArtifact = ReviewArtifact & {
  origin: 'evidence';
  byte_length: number;
  text: string | null;
  truncated: boolean;
};
type SourceArtifact = Base.DatasetArtifactRef | InventoryArtifact | RecoveredEvidenceArtifact;

export function Sources() {
  useLocale();
  const { project } = useProject(),
    { api } = useApp(),
    datasets = useDatasets(project),
    evidencePages = useDatasetRecords(project, 'evidence'),
    impactPages = useDatasetRecords(project, 'impact');
  const [selectedImpact, setSelectedImpact] = useState<Base.ImpactObservation | null>(null),
    [openedArtifact, setOpenedArtifact] = useState<Base.DatasetArtifactRef | null>(null),
    [regionDraft, setRegionDraft] = useState<PdfRegionDraft | null>(null);
  const [epdDraft, setEpdDraft] = useState<EpdProposalDraft | null>(null);
  const [inspectedEpd, setInspectedEpd] = useState<EpdProposalDraft | null>(null);
  const [search, setSearch] = useSearchParams();
  const evidenceTrigger = useRef<HTMLElement | null>(null);
  function showEvidence(id: string) {
    evidenceTrigger.current =
      document.activeElement instanceof HTMLElement ? document.activeElement : null;
    setOpenedArtifact(null);
    setSearch((old) => {
      const next = new URLSearchParams(old);
      next.set('evidence', id);
      return next;
    });
  }
  function closeEvidence(restoreFocus = true) {
    setSearch((old) => {
      const next = new URLSearchParams(old);
      next.delete('evidence');
      return next;
    });
    if (restoreFocus)
      requestAnimationFrame(() => {
        if (evidenceTrigger.current?.isConnected) {
          evidenceTrigger.current.focus({ preventScroll: true });
          evidenceTrigger.current.scrollIntoView({ block: 'center' });
        }
      });
  }
  const { profile } = useProject();
  const catalog = useQuery({
    queryKey: ['catalog', project.project_id],
    queryFn: async ({ signal }) => {
      try {
        const r = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            signal,
          })
        ).data;
        return r.resource_type === 'manual_catalog' ? r : null;
      } catch (error) {
        if (error instanceof Error && 'status' in error && error.status === 404) return null;
        throw error;
      }
    },
  });
  const declarationPages = useDatasetRecords(project, 'declaration');
  const evidence = [
    ...evidencePages.flatMap((q) => (q.data?.kind === 'evidence' ? q.data.items : [])),
    ...(catalog.data?.payload.evidence ?? []),
  ];
  const evidenceId = search.get('evidence');
  const selected = evidence.find((item) => item.id === evidenceId) ?? null;
  const artifacts = datasets.flatMap((query) => query.data?.artifacts ?? []);
  const batchArtifactPins = new Set(artifacts.map((a) => `${a.artifact_id}/${a.content_hash}`));
  const batchEvidence = [
    ...new Map(
      evidence
        .filter((e) => batchArtifactPins.has(`${e.source_document_id}/${e.source_content_hash}`))
        .map((e) => [`${e.id}/${e.content_hash}`, e]),
    ).values(),
  ];
  const datasetEvidenceArtifact = selected
    ? artifacts.find(
        (artifact) =>
          artifact.artifact_id === selected.source_document_id &&
          artifact.content_hash === selected.source_content_hash,
      )
    : null;
  const inventoryCandidates = [
    ...new Map(evidence.filter(isInventoryEvidence).map((e) => [e.source_document_id, e])).values(),
  ];
  const inventoryOriginal = useQuery({
    queryKey: ['inventory-original-evidence', selected?.id, selected?.content_hash],
    enabled: !!selected && isInventoryEvidence(selected),
    retry: false,
    queryFn: async ({ signal }) => {
      const source = selected!;
      const blob = await api.artifact(source.source_document_id, source.source_content_hash, {
        signal,
        maxBytes: inventoryLimit,
      });
      const declaration = await inventoryFromEvidence(source, blob);
      const artifact: InventoryArtifact = {
        origin: 'inventory',
        artifact_id: source.source_document_id,
        content_hash: source.source_content_hash,
        media_type: inventoryMedia,
        redistribution: 'unknown',
        byte_length: blob.size,
        declaration,
      };
      return { artifact, blob };
    },
  });
  const recoveredOriginal = useQuery({
    queryKey: ['source-original-evidence', selected?.id, selected?.content_hash],
    enabled: !!selected && !datasetEvidenceArtifact && !isInventoryEvidence(selected),
    retry: false,
    queryFn: async ({ signal }): Promise<RecoveredEvidenceArtifact> => {
      const source = selected!;
      if ((await hashRecord(source)).content_hash !== source.content_hash)
        throw new Error('Dokazilo nima svoje točne nespremenljive vsebine.');
      const blob = await api.artifact(source.source_document_id, source.source_content_hash, {
        signal,
        maxBytes: 16 * 1024 * 1024,
      });
      const media = blob.type.split(';')[0].trim().toLowerCase();
      const textual =
        media.startsWith('text/') ||
        ['application/json', 'application/xml'].includes(media) ||
        media.endsWith('+json') ||
        media.endsWith('+xml');
      return {
        origin: 'evidence',
        artifact_id: source.source_document_id,
        content_hash: source.source_content_hash,
        media_type: media,
        redistribution: 'unknown',
        byte_length: blob.size,
        text: textual ? await blob.slice(0, 1024 * 1024).text() : null,
        truncated: textual && blob.size > 1024 * 1024,
      };
    },
  });
  const evidenceArtifact: SourceArtifact | null =
    datasetEvidenceArtifact ?? inventoryOriginal.data?.artifact ?? recoveredOriginal.data ?? null;
  useEffect(() => {
    if (!selected?.id) return;
    const panel = document.getElementById('source-evidence-review');
    panel?.focus({ preventScroll: true });
    panel?.scrollIntoView({ block: 'start' });
  }, [selected?.id]);
  useEffect(() => {
    if (!selectedImpact?.id) return;
    const panel = document.getElementById('source-impact-review');
    panel?.focus({ preventScroll: true });
    panel?.scrollIntoView({ block: 'start' });
  }, [selectedImpact?.id]);
  const impacts = [
    ...impactPages.flatMap((q) => (q.data?.kind === 'impact' ? q.data.items : [])),
    ...(catalog.data?.payload.impacts ?? []),
  ];
  const declarations = [
    ...declarationPages.flatMap((q) => (q.data?.kind === 'declaration' ? q.data.items : [])),
    ...(catalog.data?.payload.declarations ?? []),
  ];
  const download = useMutation({
    mutationFn: async (artifact: Base.DatasetArtifactRef) =>
      downloadBlob(
        await api.artifact(artifact.artifact_id, artifact.content_hash),
        `vir-${artifact.artifact_id}`,
      ),
  });
  return (
    <>
      <PageTitle
        eyebrow="04 / Viri in dokazila"
        title={t('Pokaži, od kod podatek izvira')}
        icon={FileText}
        tone="blue"
        description={t('Izvirnik, mesto v viru in pregledana interpretacija ostanejo povezani.')}
      />
      {selected && (
        <Panel id="source-evidence-review" tabIndex={-1} style={{ scrollMarginTop: 96 }}>
          <div className="evidence-columns">
            <div>
              <h2>{selected.supported_claim}</h2>
              <details className="technical">
                <summary>{t('Izluščeno besedilo in zapis pregleda')}</summary>
                <blockquote>{selected.source_text}</blockquote>
              </details>
              <JsonDetails value={selected.locator} title={t('Mesto v viru')} />
              {isInventoryEvidence(selected) && inventoryOriginal.isPending && (
                <Busy>{t('Preverjam dejanske bajte izvirnega popisa in SHA-256 …')}</Busy>
              )}
              <ErrorNotice
                error={inventoryOriginal.error ?? recoveredOriginal.error}
                retry={() => {
                  if (isInventoryEvidence(selected)) void inventoryOriginal.refetch();
                  else void recoveredOriginal.refetch();
                }}
              />
              {!evidenceArtifact && (
                <Notice tone="warning">
                  {t(
                    'Pooblaščena referenca izvirnika z enakim ID in SHA-256 ni razrešena v naloženih virih. Besedilo in lokator sta ohranjena.',
                  )}
                </Notice>
              )}
              {evidenceArtifact && (
                <SubjectReview
                  key={selected.id}
                  subject={selected}
                  type="evidence_anchor"
                  scope="evidence_anchor"
                  fields={['/locator', '/source_text', '/supported_claim']}
                  dependencies={{
                    definition: 'Evidence',
                    records: [],
                    artifacts: evidenceArtifact ? [evidenceArtifact] : [],
                  }}
                />
              )}
              <Button variant="quiet" onClick={() => closeEvidence()}>
                {t('Zapri dokazilo')}
              </Button>
            </div>
            <div>
              {evidenceArtifact && (
                <SourcePreview
                  key={selected.id}
                  artifact={evidenceArtifact}
                  locator={selected.locator}
                  onClose={() => closeEvidence()}
                  onRegionSelected={setRegionDraft}
                />
              )}
            </div>
          </div>
        </Panel>
      )}
      <SourceImport />
      <UrlSources />
      <PvSourceAuthoring />
      <PvNumericAuthoring />
      <IfcReplacement />
      <InventoryCompleteness evidence={evidence} openEvidence={showEvidence} />
      <EpdContexts artifacts={artifacts} evidence={evidence} />
      <EpdSourceSets
        artifacts={artifacts}
        evidence={evidence}
        openImpact={setSelectedImpact}
        openEvidence={showEvidence}
      />
      <Panel>
        <h2>{t('Izvirni artefakti')}</h2>
        <ErrorNotice error={datasets.find((q) => q.error)?.error ?? download.error} />
        {datasets.some((q) => q.isPending) && <Busy />}
        {datasets
          .flatMap((q) => q.data?.artifacts ?? [])
          .map((artifact) => (
            <div className="artifact-row" key={artifact.artifact_id}>
              <div>
                <strong>{t('vir-{0}', { 0: artifact.artifact_id })}</strong>
                <small>
                  {artifact.media_type} · <Hash value={artifact.content_hash} />
                </small>
              </div>
              <div className="button-row">
                <Button
                  variant="outline"
                  onClick={() => {
                    setOpenedArtifact(artifact);
                    if (evidenceId) closeEvidence(false);
                  }}
                >
                  {t('Odpri vir')}
                </Button>
                <Button
                  variant="outline"
                  disabled={download.isPending}
                  onClick={() => download.mutate(artifact)}
                >
                  {t('Prenesi vir')}
                </Button>
              </div>
            </div>
          ))}
        {inventoryCandidates.map((e) => (
          <div className="artifact-row" key={e.source_document_id}>
            <div>
              <strong>{t('Izvirni popis inventarja')}</strong>
              <small>
                <Hash value={e.source_content_hash} />
                {t(' · lastna izjava projekta')}
              </small>
            </div>
            <Button variant="outline" onClick={() => showEvidence(e.id)}>
              {t('Odpri izvirni popis')}
            </Button>
          </div>
        ))}
        {!project.active_dataset_revision_refs.length && !evidence.length && (
          <p>{t('Projekt še nima pripetih virov.')}</p>
        )}
        {!project.active_dataset_revision_refs.length && evidence.length > 0 && (
          <p>
            {t(
              'Izvirniki iz katalogov se odprejo iz njihovih dokazil po preverjanju dejanskih bajtov in SHA-256.',
            )}
          </p>
        )}
        {openedArtifact && !selected && (
          <SourcePreview
            artifact={openedArtifact}
            onClose={() => setOpenedArtifact(null)}
            onRegionSelected={setRegionDraft}
          />
        )}
      </Panel>
      <EpdProposals artifacts={artifacts} onSelect={setEpdDraft} onInspect={setInspectedEpd} />
      {inspectedEpd && (
        <SourcePreview
          artifact={inspectedEpd.artifact}
          locator={inspectedEpd.proposal.locator}
          onClose={() => setInspectedEpd(null)}
          onRegionSelected={setRegionDraft}
        />
      )}
      <CatalogForm regionDraft={regionDraft} epdDraft={epdDraft} />
      <QuantityBasisAuthoring openEvidence={showEvidence} />
      <Panel className="flush">
        <div className="panel-padding">
          <h2>{t('Dokazila iz pripetih virov')}</h2>
          <ErrorNotice error={evidencePages.find((q) => q.error)?.error} />
        </div>
        <DataTable
          caption={t('Dokazila')}
          data={evidence}
          columns={[
            {
              key: 'claim',
              title: 'Podprta trditev',
              value: (e) => e.supported_claim,
              render: (e) => (
                <button
                  className="text-link"
                  data-evidence-id={e.id}
                  onClick={() => {
                    showEvidence(e.id);
                  }}
                >
                  {e.supported_claim}
                </button>
              ),
            },
            {
              key: 'locator',
              title: 'Vir',
              value: (e) => (e.locator.kind === 'web_excerpt' ? e.locator.url : e.locator.kind),
            },
            { key: 'author', title: 'Zapisal', value: (e) => e.created_by },
          ]}
        />
        {evidencePages.some((q) => q.data?.next_cursor) && (
          <div className="panel-padding">
            <Button
              variant="outline"
              disabled={evidencePages.some((q) => q.isLoadingMore)}
              onClick={() => {
                void Promise.allSettled(evidencePages.map((q) => q.loadNext()));
              }}
            >
              {t('Naloži naslednja dokazila')}
            </Button>
          </div>
        )}
      </Panel>
      {evidence.length > 0 && (
        <Panel>
          <details>
            <summary>{t('Paketni prvi pregled dokazil')}</summary>
            <ReviewBatch
              subjects={batchEvidence.map((record) => ({ definition: 'Evidence', record }))}
              records={[]}
              artifacts={artifacts}
            />
          </details>
        </Panel>
      )}
      <Panel>
        <h2>{t('Faktorji vpliva')}</h2>
        <ErrorNotice
          error={
            impactPages.find((query) => query.error)?.error ??
            declarationPages.find((query) => query.error)?.error
          }
        />
        {impactPages.some((query) => query.isPending) && <Busy>{t('Nalagam faktorje …')}</Busy>}
        <DataTable
          caption={t('Faktorji iz virov')}
          data={impacts}
          columns={[
            {
              key: 'value',
              title: 'Vpliv / referenčna količina',
              value: (i) => i.value ?? i.declaration_state,
              render: (i) => (
                <button className="text-link" onClick={() => setSelectedImpact(i)}>
                  {i.value ?? i.declaration_state} / {i.reference_basis.quantity}{' '}
                  {i.reference_basis.unit.unit_id}
                </button>
              ),
            },
            { key: 'modules', title: 'Moduli', value: (i) => i.covered_module_ids.join(', ') },
            {
              key: 'state',
              title: 'Stanje zapisa',
              value: (i) => i.status.review,
              render: (i) =>
                i.status.review === 'accepted' ? (
                  <span>{t('Revizija za sprejem')}</span>
                ) : (
                  <State value={i.status.review} />
                ),
            },
            {
              key: 'method',
              title: 'Metoda',
              value: (i) => `${i.method.family} ${i.method.edition}`,
            },
          ]}
        />
        <div className="button-row">
          {impactPages.some((query) => query.data?.next_cursor) && (
            <Button
              variant="outline"
              disabled={impactPages.some((query) => query.isLoadingMore)}
              onClick={() => {
                void Promise.allSettled(impactPages.map((query) => query.loadNext()));
              }}
            >
              {t('Naloži naslednje faktorje')}
            </Button>
          )}
          {declarationPages.some((query) => query.data?.next_cursor) && (
            <Button
              variant="outline"
              disabled={declarationPages.some((query) => query.isLoadingMore)}
              onClick={() => {
                void Promise.allSettled(declarationPages.map((query) => query.loadNext()));
              }}
            >
              {t('Naloži naslednje deklaracije za pregled')}
            </Button>
          )}
        </div>
      </Panel>
      {selectedImpact && (
        <Panel id="source-impact-review" tabIndex={-1} style={{ scrollMarginTop: 96 }}>
          <h2>{t('Pregled faktorja')}</h2>
          <JsonDetails value={selectedImpact} title={t('Preberi faktor in količinsko osnovo')} />
          {selectedImpact.evidence_ids?.map((id) => (
            <blockquote key={id}>
              {evidence.find((e) => e.id === id)?.source_text ??
                t('Dokazilo v naloženem obsegu ni razrešeno.')}
            </blockquote>
          ))}
          {catalog.isPending ? (
            <Busy>{t('Nalagam katalog za pregled …')}</Busy>
          ) : catalog.error ? (
            <ErrorNotice error={catalog.error} />
          ) : (
            <ImpactReview
              key={selectedImpact.id}
              impact={selectedImpact}
              previous={catalog.data ?? null}
              records={[
                ...evidence.map((record) => ({ definition: 'Evidence' as const, record })),
                ...declarations.map((record) => ({
                  definition: 'DeclarationRevision' as const,
                  record,
                })),
                ...(profile
                  ? [{ definition: 'MethodologyProfileRevision' as const, record: profile }]
                  : []),
              ]}
            />
          )}
          <Button variant="quiet" onClick={() => setSelectedImpact(null)}>
            {t('Zapri faktor')}
          </Button>
        </Panel>
      )}
      <ResourceEditor type="manual_catalog" />
    </>
  );
}
type SourcePreviewProps = {
  artifact: SourceArtifact;
  locator?: Base.SourceLocator;
  onClose: () => void;
  onRegionSelected?: (draft: PdfRegionDraft) => void;
};
export function SourcePreview(props: SourcePreviewProps) {
  useLocale();
  return (
    <>
      <SourceRetrievalLookup artifact={props.artifact} />
      <SourceContentPreview {...props} />
    </>
  );
}
function SourceContentPreview({
  artifact,
  locator,
  onClose,
  onRegionSelected,
}: SourcePreviewProps) {
  useLocale();
  const { api } = useApp();
  const download = useMutation({
    mutationFn: async () =>
      downloadBlob(
        await api.artifact(artifact.artifact_id, artifact.content_hash),
        `vir-${artifact.artifact_id}`,
      ),
  });
  if (artifact.media_type.split(';')[0].trim().toLowerCase() === 'application/pdf')
    return (
      <Suspense fallback={<Busy>{t('Nalagam pregledovalnik PDF …')}</Busy>}>
        <PdfEvidenceViewer
          artifact={artifact}
          locator={locator?.kind === 'pdf' ? locator : undefined}
          onClose={onClose}
          onRegionSelected={onRegionSelected}
        />
      </Suspense>
    );
  if ('origin' in artifact && artifact.origin === 'inventory')
    return (
      <div className="source-viewer">
        <Notice>
          {t(
            'Kanoničen izvirni popis je preverjen z dejanskimi bajti in SHA-256. Pregled izvirnika ostane ločen od interpretacije inventarja.',
          )}
        </Notice>
        <DataTable
          caption={t('Preverjeni izvirni popis')}
          minTableWidth={560}
          data={artifact.declaration.categories}
          columns={[
            {
              key: 'category',
              title: 'Skupina',
              value: (c) => categoryLabels[c.category_id] ?? c.category_id,
            },
            { key: 'state', title: 'Stanje', value: (c) => inventoryStates[c.state] },
            { key: 'members', title: 'Obsegi', value: (c) => c.members.length },
          ]}
        />
        <JsonDetails
          value={artifact.declaration}
          title={t('Preberi kanonično vsebino izvirnika')}
        />
        <Button variant="quiet" onClick={onClose}>
          {t('Zapri prikaz vira')}
        </Button>
      </div>
    );
  if ('origin' in artifact && artifact.origin === 'evidence')
    return (
      <div className="source-viewer">
        <Notice>
          {t(
            'Izvirnik je razrešen z dejanskimi pooblaščenimi bajti in SHA-256, brez ustvarjanja podatkovne zbirke. ',
          )}
          {artifact.byte_length}
          {t(' bajtov · ')}
          {artifact.media_type}
        </Notice>
        {artifact.text !== null && (
          <details>
            <summary>{t('Preberi izvirno besedilo vira')}</summary>
            <pre>{artifact.text}</pre>
            {artifact.truncated && (
              <Notice>
                {t('Prikazan je prvi MiB. Prenos vsebuje celoten nespremenjeni izvirnik.')}
              </Notice>
            )}
          </details>
        )}
        <ErrorNotice error={download.error} />
        <Button variant="outline" disabled={download.isPending} onClick={() => download.mutate()}>
          {t('Prenesi preverjeni izvirnik')}
        </Button>
        <Button variant="quiet" onClick={onClose}>
          {t('Zapri prikaz vira')}
        </Button>
      </div>
    );
  return (
    <div className="source-viewer">
      <Notice>
        {'role' in artifact &&
        (artifact.role === 'geometry_fragments' || artifact.role === 'source_model')
          ? t(
              'Model IFC je dosegljiv v pogledu Popis in model. Prikaz iz podprtega izvirnika se pripravi lokalno.',
            )
          : t(
              'Vdelani prikaz vrste {0} ni podprt. Lokator, besedilo in pooblaščeni prenos ostanejo dostopni.',
              { 0: artifact.media_type },
            )}
      </Notice>
      <Button variant="quiet" onClick={onClose}>
        {t('Zapri prikaz vira')}
      </Button>
    </div>
  );
}
function SourceImport() {
  useLocale();
  const { project, etag, refresh } = useProject(),
    { api } = useApp(),
    [search, setSearch] = useSearchParams(),
    intent = useIntentKey();
  const [kind, setKind] =
      useState<Exclude<Base.ImportMultipartRequest['import_kind'], 'quantity_csv'>>('epd_pdf'),
    [files, setFiles] = useState<File[]>([]),
    [reason, setReason] = useState(''),
    [ack, setAck] = useState(false);
  const capability = useQuery({
    queryKey: ['capabilities'],
    queryFn: async ({ signal }) => (await api.call('getCapabilities', { signal })).data,
  });
  const prepare = useMutation({
    mutationFn: async () => {
      if (!files.length) throw new Error('Izberi izvirno datoteko.');
      if (files.some((f) => f.size > (capability.data?.limits.max_upload_bytes ?? 0)))
        throw new Error('Datoteka presega strežniško omejitev.');
      const body = new FormData();
      body.set('import_kind', kind);
      files.forEach((f) => body.append('files', f));
      body.set('external_processing', 'forbidden');
      body.set('reason', reason);
      return (
        await api.call('prepareImport', {
          path: { id: project.project_id },
          body,
          ifMatch: etag,
          idempotencyKey: intent.key({
            kind,
            reason,
            source_hashes: await Promise.all(files.map(async (f) => sha256(await f.arrayBuffer()))),
          }),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setSearch({ sourceJob: operation.job_id });
    },
  });
  const previewId = search.get('sourcePreview');
  const preview = useQuery({
    queryKey: ['core-import-preview', previewId],
    enabled: !!previewId,
    queryFn: async ({ signal }) =>
      (await api.call('getImportPreview', { path: { id: previewId! }, signal })).data,
  });
  const commit = useMutation({
    mutationFn: async () => {
      if (!preview.data) throw new Error('Predogled ni na voljo.');
      const body: Base.CommitRequest = {
        preview_hash: preview.data.preview_hash,
        source_hashes: preview.data.source_hashes,
        acknowledged_issue_codes: [
          ...new Set(
            preview.data.issues.filter((i) => i.severity !== 'blocking').map((i) => i.code),
          ),
        ],
      };
      return (
        await api.call('commitImport', {
          path: { id: preview.data.id },
          body,
          ifMatch: preview.data.project_revision.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setSearch({ sourceJob: operation.job_id });
    },
  });
  const job = search.get('sourceJob');
  return (
    <>
      <Panel>
        <h2>{t('Dodaj IFC ali EPD vir')}</h2>
        <form
          className="form-grid"
          onSubmit={(e) => {
            e.preventDefault();
            prepare.mutate();
          }}
        >
          <Field label={t('Vrsta vira')} name="source-kind">
            <select
              id="source-kind"
              value={kind}
              onChange={(e) => setKind(e.target.value as typeof kind)}
            >
              <option value="epd_pdf">{t('EPD PDF')}</option>
              <option value="openepd">{t('openEPD JSON')}</option>
              <option value="ilcd_epd">{t('ILCD EPD XML')}</option>
              <option value="ifc">{t('IFC')}</option>
            </select>
          </Field>
          <Field label={t('Datoteka')} name="source-file">
            <input
              id="source-file"
              type="file"
              multiple
              required
              accept={
                kind === 'epd_pdf'
                  ? '.pdf,application/pdf'
                  : kind === 'ifc'
                    ? '.ifc,.ifczip,application/zip'
                    : kind === 'openepd'
                      ? '.json,application/json'
                      : '.xml,application/xml'
              }
              onChange={(e) => setFiles(Array.from(e.target.files ?? []))}
            />
          </Field>
          <div className="full-width">
            <Field label={t('Razlog in namen vira')} name="source-reason">
              <input
                id="source-reason"
                required
                value={reason}
                onChange={(e) => setReason(e.target.value)}
              />
            </Field>
            <p className="muted">
              {t('Zunanja obdelava je prepovedana. Parser in njegove omejitve potrdi strežnik.')}
            </p>
            <ErrorNotice error={prepare.error} />
            <Button disabled={prepare.isPending || !capability.data || project.status !== 'active'}>
              {t('Pripravi predogled vira')}
            </Button>
          </div>
        </form>
      </Panel>
      {job && (
        <JobPanel
          jobId={job}
          onResult={(completed) => {
            if (completed.operation === 'import_prepare' && completed.result)
              setSearch({ sourcePreview: completed.result.resource_id });
            else if (completed.operation === 'import_commit') {
              void refresh();
              setSearch({});
            }
          }}
        />
      )}
      <ErrorNotice error={preview.error} />
      {preview.data && (
        <Panel>
          <h2>{t('Pregled pripravljenega vira')}</h2>
          <p>
            {t('Dodano ')}
            {preview.data.added_count}
            {t(' · spremenjeno ')}
            {preview.data.changed_count}
            {t(' · odstranjeno ')}
            {preview.data.removed_count}
          </p>
          <ImportIssues issues={preview.data.issues} />
          <label className="check-label">
            <input type="checkbox" checked={ack} onChange={(e) => setAck(e.target.checked)} />
            {t('Pregledal sem prikazana opozorila.')}
          </label>
          <ErrorNotice error={commit.error} />
          <Button
            disabled={
              !preview.data.committable ||
              !ack ||
              commit.isPending ||
              Date.parse(preview.data.expires_at) <= Date.now()
            }
            onClick={() => commit.mutate()}
          >
            {t('Sprejmi vir')}
          </Button>
          <JsonDetails value={preview.data} />
        </Panel>
      )}
    </>
  );
}
export function CatalogForm({
  regionDraft,
  epdDraft,
}: {
  regionDraft: PdfRegionDraft | null;
  epdDraft: EpdProposalDraft | null;
}) {
  useLocale();
  const { project, profile, etag, refresh } = useProject(),
    { api, session } = useApp(),
    datasets = useDatasets(project),
    prepared = usePreparedIntent<Base.ResourceWriteRequest>();
  const evidencePages = useDatasetRecords(project, 'evidence');
  const statusEvidence = evidencePages.flatMap((q) =>
    q.data?.kind === 'evidence' ? q.data.items : [],
  );
  const catalog = useQuery({
    queryKey: ['catalog', project.project_id],
    queryFn: async ({ signal }) => {
      try {
        const result = await api.call('getProjectResource', {
          path: { id: project.project_id, resource_type: 'manual_catalog' },
          signal,
        });
        return result.data.resource_type === 'manual_catalog' ? result.data : null;
      } catch (error) {
        if (error instanceof Error && 'status' in error && error.status === 404) return null;
        throw error;
      }
    },
  });
  const [open, setOpen] = useState(false),
    [fields, setFields] = useState<Record<string, string>>({
      verification: 'unknown',
      representativeness: 'product_specific',
    }),
    [modules, setModules] = useState<string[]>([]),
    [locator, setLocator] = useState<Base.SourceLocator | undefined>(undefined),
    [editBase, setEditBase] = useState<{
      project: Base.Project;
      etag: string;
      catalog: Extract<Base.RevisionedResource, { resource_type: 'manual_catalog' }> | null;
    } | null>(null);
  const appliedProposal = useRef<EpdProposalDraft | null>(null);
  useEffect(() => {
    if (!epdDraft || appliedProposal.current === epdDraft || catalog.isPending || catalog.error)
      return;
    appliedProposal.current = epdDraft;
    const method = profile?.allowed_methods.filter((m) =>
      proposalMethodMatches(m, epdDraft.proposal),
    );
    setFields({
      ...epdDraft.proposal.fields,
      artifact: epdDraft.artifact.artifact_id,
      method: method?.length === 1 ? method[0].method_revision_id : '',
      declarationStatus: 'unknown',
      statusEvidence: '',
    });
    setModules(['A1-A3']);
    setLocator(epdDraft.proposal.locator);
    setEditBase({ project, etag, catalog: catalog.data ?? null });
    setOpen(true);
  }, [epdDraft, catalog.isPending, catalog.error, profile]);
  useEffect(() => {
    if (regionDraft && !catalog.isPending && !catalog.error) {
      setOpen(true);
      setFields((old) => ({ ...old, artifact: regionDraft.artifact.artifact_id }));
      setLocator(regionDraft.locator);
      setEditBase((old) => old ?? { project, etag, catalog: catalog.data ?? null });
    }
  }, [regionDraft, catalog.isPending, catalog.error]);
  const artifacts = [
    ...new Map(
      [
        ...datasets.flatMap((q) => q.data?.artifacts ?? []),
        ...(regionDraft ? [regionDraft.artifact] : []),
      ].map((a) => [`${a.artifact_id}:${a.content_hash}`, a]),
    ).values(),
  ];
  const save = useMutation({
    mutationFn: async () => {
      if (!profile) throw new Error('Profil ni prebran.');
      if (!editBase || editBase.project.project_id !== project.project_id)
        throw new Error('Najprej odpri obrazec na pripeti projektni reviziji.');
      const artifact = artifacts.find((a) => a.artifact_id === fields.artifact),
        method = profile.allowed_methods.find((m) => m.method_revision_id === fields.method);
      const denominator = profile.module_registry.units.find((u) => u.unit_id === fields.basisUnit),
        numerator = profile.module_registry.units.find((u) => u.unit_id === fields.numeratorUnit);
      if (!artifact || !method || !denominator || !numerator)
        throw new Error('Izberi dejanski vir, metodo in enoti.');
      const proposal = appliedProposal.current;
      if (
        proposal &&
        (artifact.artifact_id !== proposal.artifact.artifact_id ||
          artifact.content_hash !== proposal.artifact.content_hash)
      )
        throw new Error('Predlog EPD mora ostati vezan na isti izvirni PDF.');
      if (proposal) validateProposalReview(proposal.proposal, fields, method);
      const programmeEvidence = statusEvidence.find((e) => e.id === fields.statusEvidence);
      if (
        proposal &&
        fields.declarationStatus === 'active' &&
        (!programmeEvidence ||
          !epdProgrammeEvidenceMatches(programmeEvidence, fields.documentId, fields))
      )
        throw new Error(
          'Za aktivni status izberi ločeno pregledano dokazilo iz registra programa.',
        );
      const programmeValidity =
        fields.declarationStatus === 'active' && programmeEvidence
          ? hubProgrammeValidity(programmeEvidence, fields, new Date().toISOString().slice(0, 10))
          : null;
      if (programmeValidity?.expiryDiffers && (fields.registryDateReview ?? '').trim().length < 24)
        throw new Error(
          'Razliko datumov veljavnosti preglej izrecno. Uporabljen bo zgodnejši datum; izvirni datumi ostanejo v dokazilu.',
        );
      const entry: CatalogEntry = {
        name: fields.name ?? '',
        operator: fields.operator ?? '',
        documentId: fields.documentId ?? '',
        standard: fields.standard ?? '',
        pcr: fields.pcr ?? '',
        validFrom: fields.validFrom ?? '',
        validUntil: programmeValidity?.effectiveExpiry ?? fields.validUntil ?? '',
        verification: fields.verification as CatalogEntry['verification'],
        artifact: { id: artifact.artifact_id, content_hash: artifact.content_hash },
        sourceText:
          (fields.sourceText ?? '') +
          (proposal?.proposal.review
            ? '\n' +
              JSON.stringify({
                manual_source_review: fields.reviewResolution,
                method_review_evidence: fields.methodReviewEvidence ?? '',
                reference_conditions_review: fields.referenceConditionsReview ?? '',
                reviewed_by: session.subject,
                source_numeric_state: proposal.proposal.review.numeric,
                selected_gwp_value_variant: fields.sourceValueVariant ?? '',
                programme_validity_review: programmeValidity,
                programme_validity_reason: fields.registryDateReview ?? '',
                source_context: proposal.proposal.review.context,
              })
            : ''),
        locator,
        claim: fields.claim ?? '',
        value: fields.value ?? '',
        ...(proposal
          ? {
              acquisition:
                fields.value === proposal.proposal.fields.value && !proposal.proposal.review
                  ? (proposal.proposal.acquisition ?? ('parsed' as const))
                  : ('manual' as const),
              rawValue:
                fields.value === proposal.proposal.fields.value && !proposal.proposal.review
                  ? proposal.proposal.rawValue
                  : fields.value,
              declarationStatus: (fields.declarationStatus ||
                'unknown') as Base.DeclarationRevision['declaration_status'],
              declarationVersion: fields.declarationVersion,
              statusEvidence: programmeEvidence,
            }
          : {}),
        referenceConditions: proposal
          ? reviewedReferenceConditions(proposal.proposal, fields)
          : undefined,
        basisQuantity: fields.basisQuantity ?? '',
        quantitySemantics: fields.quantitySemantics || undefined,
        basisUnit: {
          registry_revision_id: profile.module_registry.id,
          unit_id: denominator.unit_id,
          dimension: denominator.dimension,
        },
        numeratorUnit: {
          registry_revision_id: profile.module_registry.id,
          unit_id: numerator.unit_id,
          dimension: numerator.dimension,
        },
        method,
        indicator: fields.indicator ?? '',
        coveredModuleIds: modules,
        sourceScenario: fields.sourceScenario ?? '',
        representativeness: fields.representativeness as CatalogEntry['representativeness'],
        ...(fields.propertyId
          ? {
              property: {
                id: fields.propertyId,
                namespace: fields.propertyNamespace ?? '',
                revision: fields.propertyRevision ?? '',
                value: fields.propertyValue ?? '',
                testNotApplicableReason: fields.propertyTestReason ?? '',
              },
            }
          : {}),
      };
      const command = await prepared.prepare(
        {
          fields,
          modules,
          locator,
          previous: editBase.catalog?.content_hash,
          project: editBase.project.content_hash,
        },
        async () => {
          const addition = await buildCatalogEntry(
            entry,
            editBase.project.workspace_id,
            session.subject,
            new Date().toISOString(),
          );
          const old: Base.ManualCatalog = editBase.catalog?.payload ?? {
            products: [],
            declarations: [],
            impacts: [],
            evidence: [],
          };
          const body: Base.ResourceWriteRequest = {
            resource_type: 'manual_catalog',
            previous_revision: editBase.catalog ? ref(editBase.catalog) : null,
            reason: fields.reason ?? '',
            payload: {
              products: [...old.products, ...addition.products],
              declarations: [...old.declarations, ...addition.declarations],
              impacts: [...old.impacts, ...addition.impacts],
              evidence: [...old.evidence, ...addition.evidence],
            },
          };
          return body;
        },
      );
      return api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: 'manual_catalog' },
        body: command.value,
        ifMatch: editBase.etag,
        idempotencyKey: command.key,
      });
    },
    onSuccess: async () => {
      prepared.reset();
      setOpen(false);
      setEditBase(null);
      appliedProposal.current = null;
      await Promise.all([catalog.refetch(), refresh()]);
    },
  });
  const text = (name: string, label: string, type = 'text') => (
    <Field key={name} label={t(label)} name={`catalog-${name}`}>
      <input
        id={`catalog-${name}`}
        type={type}
        required
        value={fields[name] ?? ''}
        onChange={(e) => setFields({ ...fields, [name]: e.target.value })}
      />
    </Field>
  );
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t('Ročni proizvod in faktor EPD')}</h2>
          <p>{t('Vnos ostane kandidat, dokler ni izrecno pregledan.')}</p>
        </div>
        <Button
          variant="outline"
          disabled={project.status !== 'active' || catalog.isPending || !!catalog.error}
          onClick={() => {
            if (!open) setEditBase({ project, etag, catalog: catalog.data ?? null });
            setOpen(!open);
          }}
        >
          {open ? t('Zapri obrazec') : t('Dodaj proizvod in faktor')}
        </Button>
      </div>
      {open && (
        <form
          className="form-grid"
          onSubmit={(e) => {
            e.preventDefault();
            save.mutate();
          }}
        >
          {text('name', 'Ime proizvoda')}
          {text('operator', 'Programski operater / imenski prostor', 'url')}
          {text('documentId', 'Oznaka deklaracije')}
          {text('standard', 'Standard in izdaja')}
          {text('pcr', 'PCR in izdaja')}
          {text('validFrom', 'Velja od', 'date')}
          {text('validUntil', 'Velja do', 'date')}
          {appliedProposal.current && (
            <>
              {text('declarationVersion', 'Izdaja deklaracije / datum revizije')}
              <Notice>
                {t(
                  'Predlog iz PDF potrebuje pregled. Izberi izrecno potrjeno metodo in izdajo; datum izteka ne potrdi statusa v registru.',
                )}
              </Notice>
              {appliedProposal.current.proposal.review && (
                <div className="full-width" data-testid="epd-manual-review">
                  <Notice>
                    {appliedProposal.current.proposal.review.issues.map((i) => i.message).join(' ')}
                  </Notice>
                  {appliedProposal.current.proposal.review.conditions.map((c) => (
                    <p key={c.id}>
                      <strong>{c.id}:</strong> {c.value}
                    </p>
                  ))}
                  {appliedProposal.current.proposal.review.qualifiedInterpretation && (
                    <Field
                      label={t('Obravnava sežiga sekundarnih goriv')}
                      name="catalog-sourceValueVariant"
                    >
                      <p>
                        {t(
                          'Obe vrednosti in razlaga sta preverjeni v izvirniku; obravnavo izberi ročno in vnesi pripadajočo vrednost.',
                        )}
                      </p>
                      <select
                        id="catalog-sourceValueVariant"
                        required
                        value={fields.sourceValueVariant ?? ''}
                        onChange={(e) =>
                          setFields({ ...fields, sourceValueVariant: e.target.value })
                        }
                      >
                        <option value="">{t('Izberi po pregledu izvirnika')}</option>
                        <option value="gross">
                          {t('Bruto:')}{' '}
                          {appliedProposal.current.proposal.review.qualifiedInterpretation.gross}
                          {t(' · vpliv vključen')}
                        </option>
                        <option value="net">
                          {t('Neto:')}{' '}
                          {appliedProposal.current.proposal.review.qualifiedInterpretation.net}
                          {t(' · vpliv izključen')}
                        </option>
                      </select>
                    </Field>
                  )}
                  <label className="check-label">
                    <input
                      type="checkbox"
                      required
                      checked={fields.reviewAcknowledged === 'yes'}
                      onChange={(e) =>
                        setFields({ ...fields, reviewAcknowledged: e.target.checked ? 'yes' : '' })
                      }
                    />
                    {t(
                      'Pregledal sem izvirnik, številčno celico, deklarirano osnovo, metodo, pogoje in scenarij.',
                    )}
                  </label>
                  {text('reviewResolution', 'Utemeljitev ročnega pregleda nerešenih podatkov')}
                  {appliedProposal.current.proposal.review.issues.some(
                    (i) => i.code === 'METHOD_UNRESOLVED',
                  ) &&
                    text(
                      'methodReviewEvidence',
                      'Navedek in stran za ročno potrjeno izdajo metode',
                    )}
                  {(!!appliedProposal.current.proposal.review.conditions.length ||
                    !!appliedProposal.current.proposal.review.qualifiedInterpretation) &&
                    text(
                      'referenceConditionsReview',
                      'Potrjeni pogoji referenčnega proizvoda in morebitna neskladja',
                    )}
                </div>
              )}
              <Field
                label={t('Status deklaracije po pregledu registra')}
                name="catalog-declaration-status"
              >
                <select
                  id="catalog-declaration-status"
                  value={fields.declarationStatus}
                  onChange={(e) => setFields({ ...fields, declarationStatus: e.target.value })}
                >
                  <option value="unknown">{t('Neznan')}</option>
                  <option value="active">{t('Aktivna – preverjeno v registru')}</option>
                  <option value="expired">{t('Potekla')}</option>
                  <option value="withdrawn">{t('Umaknjena')}</option>
                </select>
              </Field>
              <Field label={t('Dokazilo statusa iz registra')} name="catalog-status-evidence">
                <select
                  id="catalog-status-evidence"
                  value={fields.statusEvidence}
                  onChange={(e) => setFields({ ...fields, statusEvidence: e.target.value })}
                >
                  <option value="">{t('Izberi ločeno dokazilo')}</option>
                  {statusEvidence
                    .filter(
                      (e) =>
                        e.source_document_id !== fields.artifact &&
                        epdProgrammeEvidenceMatches(e, fields.documentId ?? '', fields),
                    )
                    .map((e) => (
                      <option key={e.id} value={e.id}>
                        {e.supported_claim}
                      </option>
                    ))}
                </select>
              </Field>
              {fields.declarationStatus === 'active' && /^HUB-/u.test(fields.documentId ?? '') && (
                <div className="full-width">
                  <Notice>
                    {t(
                      'Register in PDF morata navajati isto objavo. Če se izteka razlikujeta, po izrecnem pregledu velja zgodnejši datum. Izvirna datuma ostaneta shranjena.',
                    )}
                  </Notice>
                  {text('registryDateReview', 'Pregled izdaje PDF in datumov registra')}
                </div>
              )}
            </>
          )}
          <Field label={t('Neodvisno preverjanje')} name="catalog-verification">
            <select
              id="catalog-verification"
              value={fields.verification}
              onChange={(e) => setFields({ ...fields, verification: e.target.value })}
            >
              <option value="unknown">{t('Ni preverjeno v tem pregledu')}</option>
              <option value="verified">{t('Vir izrecno potrjuje neodvisno preverjanje')}</option>
              <option value="not_verified">{t('Brez neodvisnega preverjanja')}</option>
            </select>
          </Field>
          <Field label={t('Izvirni artefakt')} name="catalog-artifact">
            <select
              id="catalog-artifact"
              required
              value={fields.artifact ?? ''}
              onChange={(e) => {
                setFields({ ...fields, artifact: e.target.value });
                setLocator(undefined);
              }}
            >
              <option value="">{t('Izberi sprejeti vir')}</option>
              {artifacts.map((a) => (
                <option
                  key={a.artifact_id}
                  value={a.artifact_id}
                >{`${'role' in a ? a.role : a.media_type} · ${a.artifact_id.slice(0, 8)}`}</option>
              ))}
            </select>
          </Field>
          {locator && (
            <div className="full-width">
              <Notice>{t('Izbrano PDF območje bo shranjeno v novem kandidatu dokazila.')}</Notice>
              <JsonDetails value={locator} title={t('Pripeti PDF lokator')} />
              <Button type="button" variant="quiet" onClick={() => setLocator(undefined)}>
                {t('Odstrani PDF območje')}
              </Button>
            </div>
          )}
          {text('sourceText', 'Izsek iz vira')}
          {text('claim', 'Trditev, ki jo vir podpira')}
          <fieldset className="form-grid full-width">
            <legend>{t('Deklarirana besedilna lastnost za aplikacijsko zahtevo')}</legend>
            <Notice>
              {t(
                'Prepiši dejansko lastnost iz vira. Imenski prostor in izdaja se morata ujemati s projektno zahtevo. Za številčne lastnosti in preizkusne metode uporabi napredni katalog.',
              )}
            </Notice>
            <Field label={t('Oznaka deklarirane lastnosti (neobvezno)')} name="catalog-property-id">
              <input
                id="catalog-property-id"
                value={fields.propertyId ?? ''}
                onChange={(e) => setFields({ ...fields, propertyId: e.target.value })}
              />
            </Field>
            {fields.propertyId && (
              <>
                {text('propertyNamespace', 'Imenski prostor deklarirane lastnosti', 'url')}
                {text('propertyRevision', 'Izdaja deklarirane lastnosti')}
                {text('propertyValue', 'Deklarirana besedilna vrednost')}
                {text(
                  'propertyTestReason',
                  'Razlog, zakaj preizkusna metoda za to besedilno lastnost ni uporabna',
                )}
              </>
            )}
          </fieldset>
          {text('basisQuantity', 'Deklarirana referenčna količina')}
          <Field label={t('Referenčna enota')} name="catalog-basis">
            <select
              id="catalog-basis"
              required
              value={fields.basisUnit ?? ''}
              onChange={(e) =>
                setFields({ ...fields, basisUnit: e.target.value, quantitySemantics: '' })
              }
            >
              <option value="">{t('Izberi enoto')}</option>
              {profile?.module_registry.units
                .filter((u) => ['mass', 'area', 'volume', 'count', 'length'].includes(u.dimension))
                .map((u) => (
                  <option key={u.unit_id}>{u.unit_id}</option>
                ))}
            </select>
          </Field>
          {text('value', 'Vpliv na referenčno količino (decimalni niz)')}
          <Field
            label={t('Pomen referenčne količine IFC (neobvezno)')}
            name="catalog-quantity-meaning"
          >
            <select
              id="catalog-quantity-meaning"
              disabled={!fields.basisUnit}
              value={fields.quantitySemantics ?? ''}
              onChange={(e) => setFields({ ...fields, quantitySemantics: e.target.value })}
            >
              <option value="">{t('Brez izrecno določenega pomena')}</option>
              {quantityMeaningOptions
                .filter(
                  (option) =>
                    option.dimension ===
                    profile?.module_registry.units.find((unit) => unit.unit_id === fields.basisUnit)
                      ?.dimension,
                )
                .map((option) => (
                  <option key={option.value} value={option.value}>
                    {t(option.label)}
                  </option>
                ))}
            </select>
            <small>
              {t(
                'Izberi pomen, ki ga podpira vir. Stranska, tlorisna in skupna površina so različne količine.',
              )}
            </small>
          </Field>
          <Field label={t('Enota vpliva')} name="catalog-numerator">
            <select
              id="catalog-numerator"
              required
              value={fields.numeratorUnit ?? ''}
              onChange={(e) => setFields({ ...fields, numeratorUnit: e.target.value })}
            >
              <option value="">{t('Izberi enoto')}</option>
              {profile?.module_registry.units
                .filter((u) => u.dimension === 'climate_impact')
                .map((u) => (
                  <option key={u.unit_id}>{u.unit_id}</option>
                ))}
            </select>
          </Field>
          <Field label={t('Metoda in izdaja')} name="catalog-method">
            <select
              id="catalog-method"
              required
              value={fields.method ?? ''}
              onChange={(e) => setFields({ ...fields, method: e.target.value })}
            >
              <option value="">{t('Izberi metodo')}</option>
              {profile?.allowed_methods.map((m) => (
                <option key={m.method_revision_id} value={m.method_revision_id}>
                  {m.family} · {m.edition} · {m.characterization_revision}
                </option>
              ))}
            </select>
          </Field>
          <Field label={t('Kazalnik')} name="catalog-indicator">
            <select
              id="catalog-indicator"
              required
              value={fields.indicator ?? ''}
              onChange={(e) => setFields({ ...fields, indicator: e.target.value })}
            >
              <option value="">{t('Izberi kazalnik')}</option>
              {profile?.allowed_indicators.map((i) => (
                <option key={i}>{i}</option>
              ))}
            </select>
          </Field>
          <Field label={t('Reprezentativnost')} name="catalog-representation">
            <select
              id="catalog-representation"
              required
              value={fields.representativeness}
              onChange={(e) => setFields({ ...fields, representativeness: e.target.value })}
            >
              <option value="">{t('Izberi po pregledu vira')}</option>
              {['product_specific', 'group_specific', 'industry_average', 'generic', 'proxy'].map(
                (v) => (
                  <option key={v}>{v}</option>
                ),
              )}
            </select>
          </Field>
          {text('sourceScenario', 'Scenarij v deklaraciji')}
          {text('reason', 'Razlog vnosa')}
          <fieldset className="check-group full-width">
            <legend>{t('Moduli, ki jih ta faktor dejansko pokriva')}</legend>
            {profile?.module_registry.modules.map((m) => (
              <label className="check-label" key={m.module_id}>
                <input
                  type="checkbox"
                  checked={modules.includes(m.module_id)}
                  onChange={(e) =>
                    setModules(
                      e.target.checked
                        ? [...modules, m.module_id]
                        : modules.filter((v) => v !== m.module_id),
                    )
                  }
                />
                {m.module_id} · {t(m.label)}
              </label>
            ))}
          </fieldset>
          <div className="full-width">
            <ErrorNotice error={catalog.error ?? save.error} />
            <Button
              disabled={
                save.isPending ||
                !modules.length ||
                (!!appliedProposal.current?.proposal.review &&
                  (appliedProposal.current.proposal.review.issues.some((i) => i.permanent) ||
                    fields.reviewAcknowledged !== 'yes' ||
                    (fields.reviewResolution ?? '').trim().length < 24 ||
                    !fields.value ||
                    !fields.method ||
                    !fields.sourceScenario ||
                    (!!appliedProposal.current.proposal.review.qualifiedInterpretation &&
                      !fields.sourceValueVariant) ||
                    ((!!appliedProposal.current.proposal.review.conditions.length ||
                      !!appliedProposal.current.proposal.review.qualifiedInterpretation) &&
                      (fields.referenceConditionsReview ?? '').trim().length < 24)))
              }
            >
              {t('Shrani kandidatni proizvod in faktor')}
            </Button>
          </div>
        </form>
      )}
      {save.isSuccess && (
        <p role="status">
          {t('Kandidat je shranjen v novi reviziji kataloga. Za uporabo je potreben pregled.')}
        </p>
      )}
    </Panel>
  );
}
export function SubjectReview({
  subject,
  type,
  scope,
  fields,
  dependencies,
  prepareAccepted,
  onReviewed,
}: {
  onReviewed?(review: Base.ReviewDecision): void;
  subject: ReviewSubjects[keyof ReviewSubjects];
  type: Base.ReviewRequest['subject_type'];
  scope: Base.ReviewRequest['approval_scope'];
  fields: readonly string[];
  dependencies: {
    definition: keyof ReviewSubjects;
    records: readonly ReviewSource[];
    artifacts: readonly ReviewArtifact[];
  };
  prepareAccepted?(reason: string): Promise<ReviewSubjects[keyof ReviewSubjects]>;
}) {
  useLocale();
  const { api } = useApp(),
    intent = useIntentKey(),
    [reason, setReason] = useState(''),
    [proposed, setProposed] = useState<ReviewSubjects[keyof ReviewSubjects] | null>(null);
  const dependency = useQuery({
    queryKey: [
      'review-dependencies',
      dependencies.definition,
      subject,
      dependencies.records,
      dependencies.artifacts,
    ],
    queryFn: () =>
      reviewDependencyHashes(
        dependencies.definition,
        subject,
        dependencies.records,
        dependencies.artifacts,
      ),
    retry: false,
  });
  const dependencyHashes = dependency.data;
  const target = proposed ?? subject;
  const review = useMutation({
    mutationFn: async (decision: Base.ReviewRequest['decision']) => {
      if (!dependencyHashes?.length) throw new Error('Najprej razreši celotno dokazno odvisnost.');
      const exact =
        decision === 'accepted' && !proposed && prepareAccepted
          ? await prepareAccepted(reason)
          : target;
      if (exact.id !== subject.id || exact.content_hash !== subject.content_hash)
        setProposed(exact);
      const exactHashes = await reviewDependencyHashes(
        dependencies.definition,
        exact,
        dependencies.records,
        dependencies.artifacts,
      );
      const body: Base.ReviewRequest = {
        decision,
        reason,
        field_paths: fields,
        reviewed_content_hash: exact.content_hash,
        subject_revision: ref(exact),
        interpreted_value_hash: exact.content_hash,
        dependency_hashes: exactHashes,
        approval_scope: scope,
        subject_type: type,
      };
      const result = await api.call('reviewEvidence', {
        path: { id: exact.id },
        body,
        ifMatch: exact.content_hash,
        idempotencyKey: intent.key(body),
      });
      const receipt = result.data;
      if (
        receipt.decision !== decision ||
        receipt.subject_id !== exact.id ||
        receipt.subject_content_hash !== exact.content_hash ||
        receipt.subject_revision.id !== exact.id ||
        receipt.subject_revision.content_hash !== exact.content_hash ||
        receipt.interpreted_value_hash !== exact.content_hash ||
        receipt.subject_type !== type ||
        receipt.approval_scope !== scope ||
        receipt.dependency_hashes.length !== exactHashes.length ||
        !exactHashes.every((hash) => receipt.dependency_hashes.includes(hash))
      )
        throw new Error('Potrdilo pregleda ne veže točno zahtevanega podatka in njegovih dokazov.');
      return result;
    },
    onSuccess: (result) => {
      intent.reset();
      onReviewed?.(result.data);
    },
  });
  return (
    <div className="workflow">
      <h3>{t('Izrecni pregled')}</h3>
      <p className="muted">
        {t(
          'Pregled veže celotno nespremenljivo revizijo in njene dejanske dokaze. Sprememba vira zahteva nov pregled.',
        )}
      </p>
      {prepareAccepted && (
        <p className="muted">
          {t(
            'Sprejem podatka pripravi novo revizijo in zahteva dovoljenji za urejanje ter pregled. Zapis s sprejetim stanjem postane uporaben šele s potrjenim pregledom te iste revizije.',
          )}
        </p>
      )}
      {proposed && !review.data && (
        <Notice tone="warning">
          {t(
            'Nova revizija podatka je shranjena. Pregled še ni potrjen; ponovitev pregleda uporabi isto revizijo.',
          )}
        </Notice>
      )}
      {dependency.isPending && <Busy>{t('Preverjam točno dokazno odvisnost …')}</Busy>}
      {!dependency.isPending && !dependencyHashes && (
        <Notice tone="warning">
          {t(
            'Pregled je onemogočen: niso razrešena vsa dokazila, deklaracija ali metodološki register. Najprej naloži pripete vire.',
          )}
        </Notice>
      )}
      <ErrorNotice error={dependency.error} />
      <Field name={`review-reason-${subject.id}`} label={t('Razlog pregleda')}>
        <input
          id={`review-reason-${subject.id}`}
          value={reason}
          onChange={(e) => setReason(e.target.value)}
        />
      </Field>
      <ErrorNotice error={review.error} />
      {review.error instanceof Error &&
        'code' in review.error &&
        review.error.code === 'WORKSPACE_HEAVY_OPERATION_BUSY' && (
          <Notice>
            {t(
              'Po zaključku opravila znova izberi isto odločitev pregleda. Ponovitev ohrani isto zahtevo in pripeto revizijo.',
            )}
          </Notice>
        )}
      <div className="button-row">
        <Button
          disabled={!reason || !dependencyHashes?.length || review.isPending}
          onClick={() => review.mutate('accepted')}
        >
          {t('Sprejmi pregledani podatek')}
        </Button>
        <Button
          variant="outline"
          disabled={!reason || !dependencyHashes?.length || review.isPending}
          onClick={() => review.mutate('rejected')}
        >
          {t('Zavrni podatek')}
        </Button>
      </div>
      {review.data && (
        <>
          <p role="status">
            {t('Pregled je zabeležen: ')}
            <State value={review.data.data.decision} />
          </p>
          <JsonDetails value={review.data.data} title={t('Potrdilo pregleda')} />
        </>
      )}
      <details className="technical">
        <summary>{t('Vezava pregleda')}</summary>
        <p>
          {t('base_review_exact_record_v1 · ')}
          {target.content_hash}
        </p>
        <p>
          {t('Odvisnosti: ')}
          {dependencyHashes?.join(', ') ?? t('nerazrešeno')}
        </p>
      </details>
    </div>
  );
}
export function ImpactReview({
  impact,
  previous,
  records,
}: {
  impact: Base.ImpactObservation;
  previous: ImpactCatalogRevision | null;
  records: readonly ReviewSource[];
}) {
  useLocale();
  const { project, etag, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient();
  const [base] = useState({ previous, etag });
  const prepared = usePreparedIntent<{
    subject: Base.ImpactObservation;
    body: Base.ResourceWriteRequest;
  }>();
  async function prepare(reason: string): Promise<Base.ImpactObservation> {
    if (impact.status.review === 'accepted') return impact;
    const command = await prepared.prepare(
      { impact: impact.content_hash, previous: base.previous?.content_hash, reason },
      async () => {
        const subject = await acceptedObservation(
          'ImpactObservation',
          impact,
          session.subject,
          new Date().toISOString(),
        );
        return { subject, body: impactReviewProposal(impact, subject, base.previous, reason) };
      },
    );
    const result = await api.call('putProjectResource', {
      path: { id: project.project_id, resource_type: 'manual_catalog' },
      body: command.value.body,
      ifMatch: base.etag,
      idempotencyKey: command.key,
    });
    if (!confirmsProposal(result.data, command.value.subject, command.value.body))
      throw new Error('Strežnik ni potrdil predlagane točne revizije faktorja.');
    cache.setQueryData(['catalog', project.project_id], result.data);
    await refresh();
    return command.value.subject;
  }
  return (
    <SubjectReview
      subject={impact}
      type="impact_observation"
      scope="impact_value"
      fields={['/value', '/reference_basis', '/covered_module_ids', '/method']}
      dependencies={{ definition: 'ImpactObservation', records, artifacts: [] }}
      prepareAccepted={prepare}
    />
  );
}
export function Matching({
  workbench,
}: {
  workbench?: {
    scenarioId: string;
    draft?: MatchingDraft | null;
    onDraft: (value: MatchingDraft | null) => void;
  };
} = {}) {
  useLocale();
  const { project, refresh } = useProject(),
    { api, session } = useApp(),
    scenarios = useCoreScenarios(project.project_id),
    materialPages = useDatasetRecords(project, 'material_use'),
    quantityPages = useDatasetRecords(project, 'quantity'),
    productPages = useDatasetRecords(project, 'product'),
    intent = useIntentKey(),
    cache = useQueryClient(),
    preparedRule = usePreparedIntent<{
      body: WholeLife.ResourceWriteRequest;
      request: Base.MappingPreviewRequest;
      previewKey: string;
      projectEtag: string | null;
    }>();
  const [scenarioId, setScenarioId] = useState(''),
    [materialId, setMaterialId] = useState(''),
    [productId, setProductId] = useState(''),
    [reason, setReason] = useState(''),
    [ack, setAck] = useState(false),
    [jobId, setJobId] = useState(''),
    [previewId, setPreviewId] = useState(''),
    [decisions, setDecisions] = useState<string[]>([]);
  useEffect(() => {
    if (workbench?.scenarioId) setScenarioId(workbench.scenarioId);
  }, [workbench?.scenarioId]);
  useEffect(() => {
    if (!workbench) return;
    const pages = [...materialPages, ...quantityPages, ...productPages];
    if (pages.some((p) => p.isPending || p.isLoadingMore || p.error)) return;
    const next = pages.find((p) => p.data?.next_cursor);
    if (next) void next.loadNext().catch(() => undefined);
  }, [workbench, materialPages, quantityPages, productPages]);
  const catalog = useQuery({
    queryKey: ['catalog', project.project_id],
    queryFn: async ({ signal }) => {
      try {
        const result = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            signal,
          })
        ).data;
        return result.resource_type === 'manual_catalog' ? result : null;
      } catch (error) {
        if (error instanceof Error && 'status' in error && error.status === 404) return null;
        throw error;
      }
    },
  });
  const apps = useQuery({
    queryKey: ['applications', project.project_id],
    queryFn: async ({ signal }) => {
      const result = (
        await api.call('getProjectResource', {
          path: { id: project.project_id, resource_type: 'application_requirements' },
          signal,
        })
      ).data;
      return result.resource_type === 'application_requirements' ? result : null;
    },
  });
  const slot = useQuery({
    queryKey: ['ext-slot', project.project_id, 'mapping_rules'],
    queryFn: async ({ signal }) =>
      (
        await api.call('getWholeLifeResourceSlot', {
          path: { project_id: project.project_id, resource_type: 'mapping_rules' },
          signal,
        })
      ).data,
  });
  const rulesId = slot.data?.current_revision?.revision.id;
  const rules = useQuery({
    queryKey: ['ext-resource', rulesId],
    enabled: !!rulesId,
    queryFn: async ({ signal }) => {
      const result = (
        await api.call('getWholeLifeResourceRevision', { path: { id: rulesId! }, signal })
      ).data;
      return result.resource_type === 'mapping_rules' ? result : null;
    },
  });
  const materials = materialPages.flatMap((q) =>
      q.data?.kind === 'material_use' ? q.data.items : [],
    ),
    products = [
      ...productPages.flatMap((q) => (q.data?.kind === 'product' ? q.data.items : [])),
      ...(catalog.data?.payload.products ?? []),
    ],
    quantitiesPending = quantityPages.some((query) => query.isPending),
    quantitiesError = quantityPages.find((query) => query.error)?.error;
  function clearReview() {
    setReason('');
    setAck(false);
    setJobId('');
    setPreviewId('');
    setDecisions([]);
    preparedRule.reset();
    intent.reset();
  }
  const prepare = useMutation({
    mutationFn: async () => {
      if (quantitiesPending) throw new Error('Počakaj, da se naložijo pripete količine.');
      if (quantitiesError) throw quantitiesError;
      const material = materials.find((m) => m.id === materialId),
        product = products.find((p) => p.id === productId),
        application = apps.data?.payload.find(
          (a) => a.id === material?.application_requirements_revision_id,
        );
      if (!material || !product || !application || !slot.data)
        throw new Error('Izberi material, proizvod in veljavno aplikacijsko zahtevo.');
      const command = await preparedRule.prepare(
        {
          materialId,
          productId,
          scenarioId,
          reason,
        },
        async () => {
          const quantity = quantityPages
            .flatMap((q) => (q.data?.kind === 'quantity' ? q.data.items : []))
            .find((q) => q.id === material.quantity_observation_id);
          if (!quantity)
            throw new Error('Najprej naloži pripeto količino izbrane materialne postavke.');
          const rule = await buildMaterialMappingRule(
            material,
            quantity,
            product,
            application,
            session.subject,
          );
          const body: WholeLife.ResourceWriteRequest = {
            expected_slot_etag: slot.data.slot_etag,
            expected_current_revision: slot.data.current_revision?.revision ?? null,
            replacement: {
              resource_type: 'mapping_rules',
              payload: {
                rules: [
                  ...(rules.data?.payload.rules ?? []).filter(
                    (old) => old.scope !== 'material_use_override' || old.scope_id !== material.id,
                  ),
                  rule,
                ],
              },
            },
            reason,
          };
          const request: Base.MappingPreviewRequest = {
            scenario_revision_id: scenarioId,
            mapping_rule_revision_ids: [rule.id],
            material_use_ids: [material.id],
            reason,
          };
          return {
            body,
            request,
            previewKey: crypto.randomUUID(),
            projectEtag: null,
          };
        },
      );
      await api.call('putWholeLifeResource', {
        path: { project_id: project.project_id, resource_type: 'mapping_rules' },
        body: command.value.body,
        ifMatch: command.value.body.expected_slot_etag,
        idempotencyKey: command.key,
      });
      // Slot publication advances the project. Pin the actual resulting project
      // once; a retry retains both immutable commands and their preconditions.
      if (!command.value.projectEtag)
        command.value.projectEtag = (
          await api.call('getProject', { path: { id: project.project_id } })
        ).data.content_hash;
      return (
        await api.call('prepareMappingPreview', {
          path: { id: project.project_id },
          body: command.value.request,
          ifMatch: command.value.projectEtag,
          idempotencyKey: command.value.previewKey,
        })
      ).data;
    },
    onSuccess: (operation) => {
      preparedRule.reset();
      setJobId(operation.job_id);
      void slot.refetch();
      void refresh();
    },
  });
  const preview = useQuery({
    queryKey: ['mapping-preview', previewId],
    enabled: !!previewId,
    queryFn: async ({ signal }) =>
      (await api.call('getStoredMappingPreview', { path: { id: previewId }, signal })).data,
  });
  const commit = useMutation({
    mutationFn: async () => {
      if (!preview.data) throw new Error('Najprej preberi predogled.');
      const body: Base.MappingCommitRequest = {
        preview_hash: preview.data.preview_hash,
        accepted_decision_ids: decisions,
        reason,
      };
      return (
        await api.call('commitMappingPreview', {
          path: { id: previewId },
          body,
          ifMatch: preview.data.project_revision.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setJobId(operation.job_id);
      void cache.invalidateQueries({ queryKey: ['scenarios', project.project_id] });
    },
  });
  return (
    <>
      <PageTitle
        eyebrow="05 / Povezave materialov"
        title={t('Poveži postavko s preverjenim proizvodom')}
        icon={Link2}
        tone="violet"
        description={t(
          'Ime samo ni dokaz združljivosti. Preglej količinsko osnovo, pogoje uporabe, metodo in EPD.',
        )}
      />
      <Panel>
        <form
          className="form-grid"
          onSubmit={(e) => {
            e.preventDefault();
            prepare.mutate();
          }}
        >
          <Field label={t('Scenarijska revizija')} name="mapping-scenario">
            <select
              id="mapping-scenario"
              required
              value={scenarioId}
              onChange={(e) => {
                clearReview();
                setScenarioId(e.target.value);
              }}
            >
              <option value="">{t('Izberi scenarij')}</option>
              {scenarios.data?.items.map((s) => (
                <option key={s.id} value={s.id}>
                  {t('Revizija ')}
                  {s.version} · {s.content_hash.slice(0, 10)}
                </option>
              ))}
            </select>
          </Field>
          {scenarios.data?.next_cursor && (
            <Button
              type="button"
              variant="outline"
              disabled={scenarios.isLoadingMore}
              onClick={scenarios.loadNext}
            >
              {t('Naloži naslednje scenarije')}
            </Button>
          )}
          <Field label={t('Materialna postavka')} name="mapping-material">
            <select
              id="mapping-material"
              required
              value={materialId}
              onChange={(e) => {
                clearReview();
                setMaterialId(e.target.value);
              }}
            >
              <option value="">{t('Izberi postavko')}</option>
              {materials.map((m) => (
                <option key={m.id} value={m.id}>
                  {m.id} · {m.inclusion}
                </option>
              ))}
            </select>
          </Field>
          <Field label={t('Predlagani proizvod')} name="mapping-product">
            <select
              id="mapping-product"
              required
              value={productId}
              onChange={(e) => {
                clearReview();
                setProductId(e.target.value);
              }}
            >
              <option value="">{t('Izberi proizvod')}</option>
              {products.map((p) => (
                <option key={p.id} value={p.id}>
                  {p.name} · {p.reference_basis.quantity} {p.reference_basis.unit.unit_id}
                </option>
              ))}
            </select>
          </Field>
          <Field label={t('Razlog in pregled pogojev')} name="mapping-reason">
            <input
              id="mapping-reason"
              required
              value={reason}
              onChange={(e) => setReason(e.target.value)}
            />
          </Field>
          <div className="full-width">
            <label className="check-label">
              <input
                type="checkbox"
                required
                checked={ack}
                onChange={(e) => setAck(e.target.checked)}
              />
              {t(
                'Pregledal sem predlagano povezavo in aplikacijske zahteve. To ne nadomesti pregleda faktorja EPD.',
              )}
            </label>
            <ErrorNotice
              error={
                quantitiesError ??
                scenarios.error ??
                apps.error ??
                slot.error ??
                rules.error ??
                prepare.error
              }
            />
            <Button
              disabled={
                !ack ||
                quantitiesPending ||
                !!quantitiesError ||
                prepare.isPending ||
                !slot.data ||
                (!!rulesId && rules.isPending) ||
                project.status !== 'active'
              }
            >
              {t('Pripravi povezavo in predogled')}
            </Button>
          </div>
        </form>
        {prepare.error && (
          <Button
            variant="outline"
            onClick={() => {
              preparedRule.reset();
              prepare.reset();
              void slot.refetch();
              void refresh();
            }}
          >
            {t('Začni nov predogled s trenutnimi viri')}
          </Button>
        )}
      </Panel>
      <EpdMatching
        automatic={!!workbench}
        draft={workbench?.draft}
        onDraft={workbench?.onDraft}
        scenarioId={scenarioId}
        materials={materials}
        products={products}
        quantities={quantityPages.flatMap((q) => (q.data?.kind === 'quantity' ? q.data.items : []))}
        applications={apps.data?.payload ?? []}
        inputsReady={
          ![...materialPages, ...quantityPages, ...productPages, catalog, apps].some(
            (q) => q.isPending || !!q.error,
          ) &&
          ![...materialPages, ...quantityPages, ...productPages].some((q) => q.data?.next_cursor)
        }
        inputError={
          [...materialPages, ...quantityPages, ...productPages, catalog, apps].find((q) => q.error)
            ?.error
        }
        onChoose={(material, product, explanation) => {
          clearReview();
          setMaterialId(material);
          setProductId(product);
          setReason(explanation.slice(0, 1900));
          document.getElementById('mapping-material')?.focus();
        }}
      />
      {jobId && (
        <JobPanel
          jobId={jobId}
          onResult={(job) => {
            if (['mapping_preview', 'mapping_commit'].includes(job.operation) && job.result) {
              setPreviewId(job.result.resource_id);
              if (job.operation === 'mapping_commit') {
                setDecisions([]);
                void refresh();
                void scenarios.refetch();
              }
            }
          }}
        />
      )}
      <ErrorNotice error={preview.error} />
      {preview.data && (
        <Panel>
          <h2>{t('Preglej odločitve povezave')}</h2>
          <ImportIssues issues={preview.data.issues} />
          {preview.data.decisions.map((d) => (
            <div className="mapping-decision" key={d.id}>
              <label className="check-label">
                <input
                  type="checkbox"
                  checked={decisions.includes(d.id)}
                  disabled={
                    d.decision !== 'candidate' ||
                    d.condition_results.some((c) => c.status !== 'compatible')
                  }
                  onChange={(e) =>
                    setDecisions(
                      e.target.checked
                        ? [...decisions, d.id]
                        : decisions.filter((id) => id !== d.id),
                    )
                  }
                />
                {d.material_use_id} →{' '}
                {products.find((p) => p.id === d.product_revision.id)?.name ??
                  d.product_revision.id}
              </label>
              <p>{t(d.reason)}</p>
              <State value={d.decision} />
              {d.condition_results.map((c) => (
                <Notice
                  key={c.requirement_id}
                  tone={c.status === 'compatible' ? 'info' : 'warning'}
                >
                  {t(c.reason)}
                </Notice>
              ))}
            </div>
          ))}
          <ErrorNotice error={commit.error} />
          <Button
            disabled={
              !preview.data.committable ||
              !decisions.length ||
              commit.isPending ||
              Date.parse(preview.data.expires_at) <= Date.now()
            }
            onClick={() => commit.mutate()}
          >
            {t('Sprejmi izbrane povezave')}
          </Button>
          <JsonDetails value={preview.data} />
        </Panel>
      )}
      {(materialPages.some((q) => q.data?.next_cursor) ||
        productPages.some((q) => q.data?.next_cursor) ||
        quantityPages.some((q) => q.data?.next_cursor)) && (
        <Button
          variant="outline"
          onClick={() => {
            void Promise.allSettled(
              [...materialPages, ...productPages, ...quantityPages].map((q) => q.loadNext()),
            );
          }}
        >
          {t('Naloži naslednje postavke in proizvode')}
        </Button>
      )}
      <Notice>
        {t('Če ustreznega proizvoda še ni, dodaj vir in kandidatni faktor v pogledu')}{' '}
        <Link to="../sources">{t('Viri in dokazila')}</Link>.
      </Notice>
    </>
  );
}
