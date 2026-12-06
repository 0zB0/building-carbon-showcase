import { t, useLocale } from '../i18n';
import { lazy, Suspense, useEffect, useMemo, useState } from 'react';
import { Link } from 'react-router';
import { useQuery, useQueryClient } from '@tanstack/react-query';
import { FileUp, LoaderCircle, Upload } from 'lucide-react';
import type { Base, Quantity } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useCoreScenarios, useDatasetRecords, useDatasets, useResources } from '../data';
import { Button, ErrorNotice, Field, Notice, PageTitle, Panel } from '../components/ui';
import { DataTable } from '../components/DataTable';
import { useWorkbenchSession } from '../components/WorkbenchSession';
import type { WorkbenchDocument } from '../components/WorkbenchSession';
import { sha256 } from '../domain/canonical';
import {
  columnName,
  detectScheduleMapping,
  materialDescriptionIssues,
  scheduleLines,
  sourceLineAlreadyImported,
} from '../domain/workbenchSchedule';
import type { ScheduleLine } from '../domain/workbenchSchedule';
import { documentReviewIssues, readScheduleInWorker } from '../domain/workbenchDocuments';
import { pinWorkbenchPdf, publishWorkbenchSchedule } from '../domain/workbenchImport';
import type { SchedulePublishCheckpoint } from '../domain/workbenchImport';
import type { ReviewSource } from '../domain/review';
import { jobProgress, workbenchJobResult } from '../domain/workbenchJobs';
import { CatalogForm, ImpactReview, SourcePreview, SubjectReview } from './Sources';
import { QuantityReview } from './Inventory';
import { ApplicationRequirements } from './ProjectInputs';
import { ComponentProposals } from '../components/ComponentProposals';
import { workbenchSteps } from '../domain/workbenchJourney';
const WorkbenchFlow = lazy(() => import('./WorkbenchFlow'));
const QuarryStudy = lazy(() =>
  import('../components/QuarryStudy').then((m) => ({ default: m.QuarryStudy })),
);

type BoardRow = {
  id: string;
  title: string;
  quantity: string;
  product: string;
  status: string;
  issues: string[];
  line?: ScheduleLine;
  document?: WorkbenchDocument;
  draft?: number;
  entry?: Quantity.InventoryEntry;
  impact?: Base.ImpactObservation;
  evidence?: Base.Evidence;
};
const newPublishCheckpoint = (): SchedulePublishCheckpoint => ({
  createKey: crypto.randomUUID(),
  prepareKey: crypto.randomUUID(),
  commitKey: crypto.randomUUID(),
});

export function ProjectWorkbench() {
  useLocale();
  const { api } = useApp(),
    { project, refresh, profile } = useProject(),
    cache = useQueryClient();
  const session = useWorkbenchSession();
  const {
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
  } = session;
  const resources = useResources(project.project_id, project.content_hash),
    datasets = useDatasets(project);
  const quantitiesPages = useDatasetRecords(project, 'quantity'),
    evidencePages = useDatasetRecords(project, 'evidence');
  const impactsPages = useDatasetRecords(project, 'impact');
  const declarationPages = useDatasetRecords(project, 'declaration');
  const scenarios = useCoreScenarios(project.project_id);
  const processing = useQuery({
    queryKey: ['workbench-processing', project.project_id],
    queryFn: ({ signal }) => api.getWorkbenchProcessing(project.project_id, signal),
    refetchInterval: (q) =>
      q.state.data?.jobs.some((j) => ['queued', 'running'].includes(j.state)) ? 1500 : false,
  });
  useEffect(() => {
    const abort = new AbortController();
    // Newest job per source wins. Old completed attempts remain auditable but
    // cannot overwrite a newer request's pending or failed state.
    const seen = new Set<string>();
    for (const job of processing.data?.jobs ?? []) {
      const hash = job.artifact.content_hash;
      if (seen.has(hash)) continue;
      seen.add(hash);
      const doc = documents.find((d) => d.hash === hash);
      const artifact: Base.DatasetArtifactRef = doc?.artifact ?? {
        ...job.artifact,
        role: 'source_document',
        redistribution: 'unknown',
        content_url: `/api/v1/artifacts/${job.artifact.artifact_id}/content`,
      };
      const merge = (patch: Partial<WorkbenchDocument>) =>
        setDocuments((old) => {
          const found = old.find((d) => d.hash === hash);
          const next = {
            ...(found ?? {
              id: hash,
              hash,
              name: 'Shranjeni PDF',
              phase: 'reading' as const,
              progress: '',
              issues: [],
              drafts: [],
            }),
            artifact,
            processingJobId: job.id,
            ...patch,
          };
          return found ? old.map((d) => (d.hash === hash ? next : d)) : [...old, next];
        });
      if (['queued', 'running'].includes(job.state)) {
        const progress = jobProgress(job);
        if (doc?.processingJobId !== job.id || doc.progress !== progress || doc.phase !== 'reading')
          merge({ phase: 'reading', progress });
      } else if (
        job.state === 'succeeded' &&
        job.result_artifact &&
        doc?.processingResultHash !== job.result_artifact.content_hash
      ) {
        const result = job.result_artifact;
        void (async () => {
          const blob = await api.artifact(result.artifact_id, result.content_hash, {
            signal: abort.signal,
            maxBytes: 8 * 1024 * 1024,
          });
          const parsed = workbenchJobResult(await blob.text(), job);
          abort.signal.throwIfAborted();
          merge({
            phase: parsed.issues.length ? 'review' : 'ready',
            drafts: parsed.proposals.map((proposal) => ({ proposal, artifact })),
            issues: parsed.issues,
            pageCount: parsed.pageCount,
            tableCount: parsed.tableCount,
            processingResultHash: result.content_hash,
            progress: `${parsed.proposals.length} predlogov; pripravljeno za pregled.`,
          });
        })().catch((e) => {
          if (!abort.signal.aborted) setError(e);
        });
      } else if (
        ['failed', 'cancelled'].includes(job.state) &&
        (doc?.processingJobId !== job.id || doc.phase !== 'error')
      ) {
        merge({
          phase: 'error',
          progress: 'Obdelava ni zaključena. Izvirnik in napredek sta shranjena.',
          issues: [...(doc?.issues ?? []), job.error_code || 'Obdelava je prekinjena.'],
        });
      }
    }
    return () => abort.abort();
  }, [processing.data, api, setDocuments]);
  const inventory = useQuery({
    queryKey: ['workbench-inventories', project.project_id, project.content_hash],
    queryFn: async ({ signal }) => {
      const entries: Quantity.InventoryEntry[] = [];
      let cursor: string | undefined;
      do {
        const page = (
          await api.call('listQuantityInventories', {
            path: { project_id: project.project_id },
            query: { limit: 100, ...(cursor ? { cursor } : {}) },
            signal,
          })
        ).data;
        for (const item of page.items) {
          if (!item.current_inventory_revision_ref) continue;
          const revision = (
            await api.call('getQuantityInventoryRevision', {
              path: { id: item.current_inventory_revision_ref.id },
              signal,
            })
          ).data;
          if (
            revision.project_id !== project.project_id ||
            revision.content_hash !== item.current_inventory_revision_ref.content_hash
          )
            throw new Error('Popis ne ustreza pripeti reviziji.');
          entries.push(...revision.entries);
          if (entries.length > 10000)
            throw new Error('Pregled presega 10.000 postavk; omeji projekt v podrobnem popisu.');
        }
        cursor = page.next_cursor ?? undefined;
      } while (cursor);
      return entries;
    },
  });
  const catalog = resources.resources.find((r) => r.resource_type === 'manual_catalog');
  const applications = resources.resources.find(
    (r) => r.resource_type === 'application_requirements',
  );
  const selections = resources.resources.find((r) => r.resource_type === 'quantity_selections');
  const quantities = [
    ...quantitiesPages.flatMap((p) => (p.data?.kind === 'quantity' ? p.data.items : [])),
    ...(selections?.payload.observations ?? []),
  ];
  const evidence = [
    ...evidencePages.flatMap((p) => (p.data?.kind === 'evidence' ? p.data.items : [])),
    ...(catalog?.payload.evidence ?? []),
  ];
  const impacts = [
    ...impactsPages.flatMap((p) => (p.data?.kind === 'impact' ? p.data.items : [])),
    ...(catalog?.payload.impacts ?? []),
  ];
  const artifacts = [
    ...new Map(
      [
        // Persisted originals can support a source quotation before an inventory
        // is published. They carry no inferred redistribution permission.
        ...documents.flatMap((document): Base.DatasetArtifactRef[] => [
          ...(document.original
            ? [
                {
                  ...document.original,
                  role: 'source_document' as const,
                  redistribution: 'unknown' as const,
                  content_url: `/api/v1/artifacts/${document.original.artifact_id}/content`,
                },
              ]
            : []),
          ...(document.artifact ? [document.artifact] : []),
        ]),
        ...datasets.flatMap((p) => p.data?.artifacts ?? []),
      ].map((a) => [a.artifact_id, a]),
    ).values(),
  ];
  const pdfSignature = artifacts
    .filter((a) => a.media_type === 'application/pdf')
    .map((a) => `${a.artifact_id}:${a.content_hash}`)
    .join(',');
  useEffect(() => {
    setDocuments((old) => {
      const added = artifacts.filter(
        (a) => a.media_type === 'application/pdf' && !old.some((d) => d.hash === a.content_hash),
      );
      return added.length
        ? [
            ...old,
            ...added.map((a, i): WorkbenchDocument => ({
              id: a.content_hash,
              hash: a.content_hash,
              name: `Pripeti PDF ${old.length + i + 1}`,
              phase: 'review',
              progress: 'Izvirnik je pripet. Pripravi predloge za pregled.',
              issues: [],
              drafts: [],
              artifact: a,
            })),
          ]
        : old;
    });
  }, [pdfSignature, setDocuments]);
  const [error, setError] = useState<unknown>(null),
    [selected, setSelected] = useState('');
  const [showAll, setShowAll] = useState(false),
    [published, setPublished] = useState('');

  const readErrors =
    resources.error ??
    datasets.find((p) => p.error)?.error ??
    inventory.error ??
    quantitiesPages.find((p) => p.error)?.error ??
    evidencePages.find((p) => p.error)?.error ??
    impactsPages.find((p) => p.error)?.error ??
    declarationPages.find((p) => p.error)?.error;
  const more = [...quantitiesPages, ...evidencePages, ...impactsPages, ...declarationPages].some(
    (p) => p.data?.next_cursor,
  );
  const update = (id: string, value: Partial<WorkbenchDocument>) =>
    setDocuments((old) => old.map((d) => (d.id === id ? { ...d, ...value } : d)));

  async function preparePdf(
    id: string,
    blob: Blob,
    artifact: Base.DatasetArtifactRef,
    sourceProject: Base.Project,
    signal: AbortSignal,
  ) {
    const service = await api.getWorkbenchProcessing(project.project_id, signal);
    if (service.available) {
      const existing = service.jobs.find(
        (j) =>
          j.artifact.content_hash === artifact.content_hash &&
          ['queued', 'running'].includes(j.state),
      );
      const previous = documents.find((d) => d.id === id);
      const processingKey = previous?.processingJobId
        ? crypto.randomUUID()
        : (previous?.processingKey ?? crypto.randomUUID());
      update(id, {
        artifact,
        phase: 'reading',
        processingKey,
        progress: 'Pošiljam dokument v lokalno obdelavo.',
      });
      const job =
        existing ??
        (await api.startWorkbenchProcessing(project.project_id, artifact, processingKey, signal))
          .jobs[0];
      if (!job) throw new Error('Obdelava ni vrnila opravila.');
      update(id, { processingJobId: job.id, progress: jobProgress(job) });
      await cache.invalidateQueries({ queryKey: ['workbench-processing', project.project_id] });
      return;
    }
    const { readEpdPages, readEpdPdf } = await import('../viewers/readEpdPdf');
    const pages = await readEpdPages(blob, signal);
    const issues = documentReviewIssues(pages, new Date().toISOString().slice(0, 10));
    update(id, { artifact, issues, progress: 'Pripravljam lokalne predloge EPD.' });
    const capability = await api.epdAiCapabilities(signal);
    let drafts: WorkbenchDocument['drafts'],
      pageCount = pages.length,
      tableCount: number | undefined;
    if (capability.ocr?.enabled && capability.ocr.available !== false) {
      const { readEpdOcrPdf } = await import('../viewers/readEpdOcrPdf');
      const result = await readEpdOcrPdf(
        blob,
        artifact,
        capability.ocr.model,
        (request) =>
          api.extractEpdAi(project.project_id, request, signal, sourceProject.content_hash),
        signal,
        (progress) => update(id, { progress }),
      );
      drafts = result.proposals.map((proposal) => ({ proposal, artifact }));
      pageCount = result.pageCount;
      tableCount = result.observations.length;
      if (result.reviewReason) issues.push(result.reviewReason);
    } else {
      drafts = (await readEpdPdf(blob, signal)).map((proposal) => ({ proposal, artifact }));
      if (!drafts.length)
        issues.push('Podprta celica GWP ni prepoznana. Potreben je pregled izvirnika.');
    }
    signal.throwIfAborted();
    update(id, {
      phase: issues.length ? 'review' : 'ready',
      issues,
      drafts,
      pageCount,
      tableCount,
      progress: `${drafts.length} predlogov; ${issues.length ? 'potreben pregled' : 'pripravljeno za pregled'}.`,
    });
  }
  async function addFiles(files: File[]) {
    if (busy || project.status !== 'active' || session.persistence === 'error') return;
    if (files.length > 8) return setError(new Error('Naenkrat dodaj največ 8 dokumentov.'));
    const flight = new AbortController();
    controller.current = flight;
    setBusy(true);
    setError(null);
    try {
      const seen = new Set(documents.map((d) => d.hash));
      const ordered = [...files].sort(
        (a, b) => Number(/\.pdf$/iu.test(a.name)) - Number(/\.pdf$/iu.test(b.name)),
      );
      for (const file of ordered) {
        flight.signal.throwIfAborted();
        if (!file.size || file.size > 16 * 1024 * 1024) {
          setError(new Error(`Datoteka ${file.name} mora biti manjša od 16 MiB.`));
          continue;
        }
        const bytes = await file.arrayBuffer(),
          hash = await sha256(bytes),
          id = hash;
        const existing = documents.find((d) => d.hash === hash);
        if (seen.has(hash) && existing?.phase !== 'error') {
          if (existing?.artifact) {
            update(existing.id, { phase: 'reading', progress: 'Ponovno berem pripeti izvirnik.' });
            try {
              const fresh = (
                await api.call('getProject', {
                  path: { id: project.project_id },
                  signal: flight.signal,
                })
              ).data;
              await preparePdf(existing.id, file, existing.artifact, fresh, flight.signal);
            } catch (failure) {
              update(existing.id, {
                phase: 'error',
                progress: 'Potreben je pregled.',
                issues: [failure instanceof Error ? failure.message : 'Branje ni uspelo.'],
              });
            }
          } else
            setError(
              new Error(`Dokument ${file.name} je že v tej seji. Preveri njegovo stanje spodaj.`),
            );
          continue;
        }
        seen.add(hash);
        if (existing)
          update(id, { phase: 'reading', progress: 'Ponovno prepoznavam dokument.', issues: [] });
        else
          setDocuments((old) => [
            ...old,
            {
              id,
              name: file.name,
              hash,
              phase: 'reading',
              progress: 'Prepoznavam dokument.',
              issues: [],
              drafts: [],
            },
          ]);
        try {
          const media =
            new TextDecoder().decode(bytes.slice(0, 5)) === '%PDF-'
              ? 'application/pdf'
              : /\.xlsx$/iu.test(file.name)
                ? 'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet'
                : /\.xls$/iu.test(file.name)
                  ? 'application/vnd.ms-excel'
                  : /\.csv$/iu.test(file.name)
                    ? 'text/csv'
                    : '';
          if (!media) throw new Error('Podprti izvirniki: PDF, XLS, XLSX in CSV.');
          const original = await api.uploadWorkbenchSource(
            project.project_id,
            new Blob([bytes], { type: media }),
            crypto.randomUUID(),
            flight.signal,
          );
          if (original.content_hash !== hash)
            throw new Error('Shranjeni izvirnik se ne ujema z izbrano datoteko.');
          update(id, { original, progress: 'Izvirnik je shranjen. Berem vsebino.' });
          if (new TextDecoder().decode(bytes.slice(0, 5)) === '%PDF-') {
            const checkpoint = existing?.checkpoint ?? {
              prepareKey: crypto.randomUUID(),
              commitKey: crypto.randomUUID(),
            };
            update(id, { checkpoint });
            const pinned = await pinWorkbenchPdf(
              api,
              project.project_id,
              file,
              flight.signal,
              checkpoint,
              (progress) => update(id, { progress }),
            );
            update(id, { artifact: pinned.artifact });
            await refresh();
            await preparePdf(id, file, pinned.artifact, pinned.project, flight.signal);
          } else if (/\.(xls|xlsx|csv)$/iu.test(file.name)) {
            const sheets = await readScheduleInWorker(bytes, flight.signal);
            const mappings = Object.fromEntries(
              sheets.flatMap((sheet) => {
                const mapping = detectScheduleMapping(sheet);
                return mapping ? [[sheet.name, mapping]] : [];
              }),
            );
            if (!Object.keys(mappings).length)
              throw new Error(
                'Stolpci opis, količina in enota niso prepoznani. Uporabi predlogo CSV v podrobnem popisu.',
              );
            setSchedules((old) => [
              ...old.filter((s) => s.id !== id),
              { id, name: file.name, hash, sheets, mappings, enabled: Object.keys(mappings) },
            ]);
            update(id, {
              phase: 'review',
              progress: 'Popis je prebran. Preveri liste in stolpec količine.',
              issues: [],
            });
          } else
            throw new Error(
              'Skupni uvoz trenutno podpira PDF, XLS, XLSX in CSV. IFC dodaj v podrobnem pogledu Viri in dokazila.',
            );
        } catch (failure) {
          update(id, {
            phase: 'error',
            progress: flight.signal.aborted
              ? 'Obdelava je prekinjena; že pripeti izvirnik ostane v projektu.'
              : 'Obdelava ni zaključena.',
            issues: [failure instanceof Error ? failure.message : 'Dokumenta ni mogoče obdelati.'],
          });
          if (flight.signal.aborted) break;
        }
      }
    } catch (failure) {
      setError(failure);
    } finally {
      if (controller.current === flight) {
        setBusy(false);
        controller.current = null;
      }
    }
  }
  async function rescan(doc: WorkbenchDocument) {
    if (busy) return;
    if (!doc.artifact && doc.original) {
      try {
        const blob = await api.artifact(doc.original.artifact_id, doc.hash, {
          maxBytes: 16 * 1024 * 1024,
        });
        await addFiles([new File([blob], doc.name, { type: doc.original.media_type })]);
      } catch (e) {
        setError(e);
      }
      return;
    }
    if (!doc.artifact) return;
    const flight = new AbortController();
    controller.current = flight;
    setBusy(true);
    setError(null);
    update(doc.id, { phase: 'reading', progress: 'Odpiram pripeti izvirnik.' });
    try {
      const p = (
        await api.call('getProject', { path: { id: project.project_id }, signal: flight.signal })
      ).data;
      const blob = await api.artifact(doc.artifact.artifact_id, doc.artifact.content_hash, {
        signal: flight.signal,
        maxBytes: 16 * 1024 * 1024,
      });
      await preparePdf(doc.id, blob, doc.artifact, p, flight.signal);
    } catch (failure) {
      update(doc.id, {
        phase: 'error',
        issues: [failure instanceof Error ? failure.message : 'Branje ni uspelo.'],
        progress: 'Potreben je pregled.',
      });
    } finally {
      if (controller.current === flight) {
        setBusy(false);
        controller.current = null;
      }
    }
  }
  const staged = useMemo(
    () =>
      schedules.flatMap((source) =>
        source.sheets
          .filter((sheet) => source.enabled.includes(sheet.name))
          .flatMap((sheet) =>
            scheduleLines(sheet, source.mappings[sheet.name], source.name, source.hash)
              .map((line) => ({ ...line, key: `${source.id}:${line.key}` }))
              .filter(
                (line) =>
                  !source.publishedKeys?.includes(line.key) &&
                  !sourceLineAlreadyImported(line, source.hash, inventory.data ?? []),
              ),
          ),
      ),
    [schedules, inventory.data],
  );
  const chosenLines = staged.filter((line) => selectedLines.includes(line.key));
  async function publish() {
    if (busy || inventory.isPending || !mappingAck || more || readErrors) return;
    const flight = new AbortController();
    controller.current = flight;
    setBusy(true);
    setError(null);
    try {
      const receipt = await publishWorkbenchSchedule(
        api,
        project.project_id,
        chosenLines.map((line) => line.item),
        { name: `Popis – ${project.name}`, scope, requirementsId, scopeConfirmed: scopeAck },
        publishCheckpoint.current,
        flight.signal,
      );
      setPublished(
        `V popis je vključenih ${chosenLines.length} postavk. Količine in povezave ostanejo za pregled.`,
      );
      setSchedules((old) =>
        old.map((s) => ({
          ...s,
          publishedKeys: [
            ...(s.publishedKeys ?? []),
            ...chosenLines
              .filter((line) => line.key.startsWith(s.id + ':'))
              .map((line) => line.key),
          ],
        })),
      );
      publishCheckpoint.current = newPublishCheckpoint();
      setSelectedLines([]);
      setMappingAck(false);
      setScopeAck(false);
      setSelected('');
      await refresh();
      await cache.invalidateQueries({ queryKey: ['workbench-inventories', project.project_id] });
      if (!receipt) throw new Error('Manjka potrdilo uvoza.');
    } catch (failure) {
      setError(failure);
    } finally {
      if (controller.current === flight) {
        setBusy(false);
        controller.current = null;
      }
    }
  }
  const rows: BoardRow[] = [
    ...staged.map((line) => ({
      id: `staged:${line.key}`,
      title: `${line.item.source_item_id} · ${line.item.description}`,
      quantity: `${line.rawQuantity || '?'} ${line.rawUnit || '?'}`,
      product: line.item.product_ref || 'Ni izbran',
      status: line.importable ? 'Pred vključitvijo' : 'Ročni pregled',
      issues: line.issues,
      line,
    })),
    ...(inventory.data ?? []).map((entry): BoardRow => {
      const q = [...quantities].reverse().find((q) => q.id === entry.quantity_observation_ref.id);
      const chosen = selections?.payload.selections.find(
        (s) => s.material_use_id === entry.material_use_revision_ref.id,
      );
      const chosenQuantity =
        chosen && quantities.find((q) => q.id === chosen.quantity_observation_id);
      const accepted = chosenQuantity?.status.review === 'accepted';
      return {
        id: `quantity:${entry.source_item_id}:${entry.quantity_observation_ref.id}`,
        title: `${entry.source_item_id} · ${entry.source_row.description}`,
        quantity: `${chosenQuantity?.value ?? q?.value ?? '?'} ${chosenQuantity?.unit?.unit_id ?? q?.unit?.unit_id ?? '?'}`,
        product: entry.source_row.product_ref || 'Povezava ni potrjena s tem pregledom',
        status: accepted ? 'Pregledana količina' : 'Preglej količino',
        issues: accepted
          ? []
          : [
              ...materialDescriptionIssues(entry.source_row.description),
              'Preveri izvorno količino in njeno osnovo pred uporabo v izračunu.',
            ],
        entry,
      };
    }),
    ...documents.flatMap((document): BoardRow[] =>
      document.artifact
        ? document.drafts.length
          ? document.drafts.map((draft, index) => ({
              id: `draft:${document.id}:${index}`,
              title: draft.proposal.fields.name || document.name,
              quantity: `${draft.proposal.fields.basisQuantity || '?'} ${draft.proposal.fields.basisUnit || '?'}`,
              product: draft.proposal.fields.documentId || 'EPD',
              status: document.issues.length ? 'Ročni pregled' : 'Preglej faktor',
              issues: [...document.issues, ...draft.proposal.warnings],
              document,
              draft: index,
            }))
          : [
              {
                id: `document:${document.id}`,
                title: document.name,
                quantity: '—',
                product: 'Ni potrjenega proizvoda',
                status: document.phase === 'reading' ? 'Obdelava' : 'Ročni pregled',
                issues: document.issues.length ? document.issues : [document.progress],
                document,
              },
            ]
        : [],
    ),
    ...impacts
      .filter((impact) => showAll || impact.status.review !== 'accepted')
      .map((impact): BoardRow => ({
        id: `impact:${impact.id}`,
        title: `Faktor ${impact.indicator_id} · ${impact.covered_module_ids.join(', ')}`,
        quantity: `${impact.value ?? impact.raw_value} ${impact.numerator_unit.unit_id}`,
        product:
          catalog?.payload.products.find((p) => p.product_variant_id === impact.product_variant_id)
            ?.name ?? 'Izvorni proizvod',
        status: impact.status.review === 'accepted' ? 'Pregledan zapis' : 'Preglej faktor',
        issues: ['Potrditev faktorja ne potrjuje materialne povezave.'],
        impact,
      })),
    ...evidence
      .filter((item) => /ROČNI PREGLED|potreben.*pregled/iu.test(item.supported_claim))
      .map((item): BoardRow => ({
        id: `evidence:${item.id}`,
        title: item.supported_claim,
        quantity: '—',
        product: 'Dokazilo iz vira',
        status: 'Preglej dokazilo',
        issues: [item.source_text],
        evidence: item,
      })),
  ].filter((row) => showAll || row.status !== 'Pregledana količina');
  useEffect(() => {
    if (selected)
      document
        .getElementById('workbench-inspector')
        ?.scrollIntoView({ block: 'start', behavior: 'instant' });
  }, [selected]);
  const current = rows.find((row) => row.id === selected);
  const sourceArtifact =
    current?.document?.artifact ??
    (current?.evidence
      ? artifacts.find((a) => a.artifact_id === current.evidence?.source_document_id)
      : current?.impact
        ? artifacts.find((a) =>
            evidence.some(
              (e) =>
                current.impact!.evidence_ids?.includes(e.id) &&
                e.source_document_id === a.artifact_id,
            ),
          )
        : undefined);
  const records: ReviewSource[] = [
    ...(profile ? [{ definition: 'MethodologyProfileRevision' as const, record: profile }] : []),
    ...evidence.map((record) => ({ definition: 'Evidence' as const, record })),
    ...quantities.map((record) => ({ definition: 'QuantityObservation' as const, record })),
    ...impacts.map((record) => ({ definition: 'ImpactObservation' as const, record })),
    ...(catalog?.payload.products ?? []).map((record) => ({
      definition: 'ProductRevision' as const,
      record,
    })),
    ...[
      ...declarationPages.flatMap((page) =>
        page.data?.kind === 'declaration' ? page.data.items : [],
      ),
      ...(catalog?.payload.declarations ?? []),
    ].map((record) => ({
      definition: 'DeclarationRevision' as const,
      record,
    })),
    ...(applications?.payload ?? []).map((record) => ({
      definition: 'ApplicationRequirementSet' as const,
      record,
    })),
  ];
  const rowLocked =
    busy ||
    inventory.isPending ||
    session.persistence === 'error' ||
    !!publishCheckpoint.current.signature;
  return (
    <div className="project-workbench">
      <PageTitle
        action={
          <Button
            variant="quiet"
            disabled={busy}
            onClick={() => {
              setError(null);
              void refresh();
            }}
          >
            {t('Osveži projekt')}
          </Button>
        }
        title={t('Projektni postopek')}
        description={t('Dodaj dokumente. Razreši odprta vprašanja. Nato izračunaj odtis.')}
      />
      <ol className="workbench-steps" aria-label={t('Projektni postopek')}>
        {workbenchSteps.map((step, index) => (
          <li key={step.id}>
            <button
              type="button"
              disabled={busy}
              aria-current={session.journey.step === step.id ? 'step' : undefined}
              onClick={() => session.setJourney((old) => ({ ...old, step: step.id }))}
            >
              <strong>{index + 1}</strong> {t(step.label)}
            </button>
          </li>
        ))}
      </ol>
      {session.persistence === 'error' && (
        <Notice tone="warning">
          {t(
            'Pregled ni shranjen. Odpri Dokumente in razreši napako shranjevanja pred nadaljnjimi potrditvami.',
          )}
        </Notice>
      )}
      {session.journey.quarryStudy ? (
        <fieldset className="workbench-stage" disabled={session.persistence === 'error'}>
          <Suspense fallback={<p>{t('Nalagam variante.')}</p>}>
            <QuarryStudy />
          </Suspense>
        </fieldset>
      ) : session.journey.step !== 'documents' ? (
        <fieldset className="workbench-stage" disabled={session.persistence === 'error'}>
          <Suspense fallback={<p>{t('Nalagam projektni korak.')}</p>}>
            <WorkbenchFlow evidence={evidence} records={records} artifacts={artifacts} />
          </Suspense>
        </fieldset>
      ) : (
        <>
          <Panel
            className="workbench-drop"
            onDragOver={(e) => e.preventDefault()}
            onDrop={(e) => {
              e.preventDefault();
              void addFiles(Array.from(e.dataTransfer.files));
            }}
          >
            <FileUp size={28} aria-hidden="true" />
            <div>
              <h2>{t('Dodaj popis in EPD-je skupaj')}</h2>
              <p>{t('XLS, XLSX, CSV in PDF. Do 8 datotek po največ 16 MiB.')}</p>
            </div>
            <label className={`button button-outline ${busy ? 'disabled' : ''}`}>
              {t('Izberi dokumente')}
              <input
                type="file"
                aria-label={t('Dokumenti projekta')}
                multiple
                accept=".xls,.xlsx,.csv,.pdf"
                disabled={busy || project.status !== 'active' || session.persistence === 'error'}
                onChange={(e) => {
                  const files = Array.from(e.target.files ?? []);
                  e.target.value = '';
                  void addFiles(files);
                }}
              />
            </label>
            {busy && (
              <Button
                variant="outline"
                onClick={() =>
                  controller.current?.abort(
                    new DOMException('Uporabnik je prekinil obdelavo.', 'AbortError'),
                  )
                }
              >
                {t('Prekini obdelavo')}
              </Button>
            )}
          </Panel>
          <p className="muted">
            {t('Izvirniki in predlogi se shranjujejo v projekt. Branje in AI ostaneta lokalna.')}
          </p>
          <div className="workbench-save-state" aria-live="polite">
            <span>
              {session.persistence === 'saving'
                ? t('Shranjujem pregled …')
                : session.persistence === 'error'
                  ? t('Pregled ni shranjen.')
                  : t('Pregled je shranjen.')}
            </span>
            {session.persistence === 'error' && (
              <Button variant="outline" onClick={() => void session.flush().catch(() => undefined)}>
                {t('Ponovi shranjevanje')}
              </Button>
            )}
          </div>
          <ErrorNotice error={session.persistenceError ?? error ?? readErrors} />
          {documents.length > 0 && (
            <div className="workbench-documents" aria-label={t('Stanje dokumentov')}>
              {documents.map((doc) => (
                <div key={doc.id} className="workbench-document">
                  <strong>{doc.name}</strong>
                  <span role={doc.phase === 'reading' ? 'status' : undefined}>
                    {doc.phase === 'reading' && <LoaderCircle size={14} className="spin" />}
                    {t(doc.progress)}
                  </span>
                  {doc.pageCount !== undefined && (
                    <small>
                      {doc.pageCount}
                      {t(' strani · ')}
                      {doc.tableCount ?? '—'}
                      {t(' tabel · ')}
                      {doc.drafts.length} {t('predlogov')}
                    </small>
                  )}
                  {(doc.artifact || (doc.original && doc.phase === 'error')) &&
                    doc.phase !== 'reading' && (
                      <Button variant="quiet" disabled={busy} onClick={() => void rescan(doc)}>
                        {doc.phase === 'error'
                          ? t('Nadaljuj branje')
                          : doc.artifact
                            ? t('Ponovno pripravi predloge')
                            : t('Preveri popis')}
                      </Button>
                    )}
                  {(doc.original || doc.artifact) && (
                    <Button
                      variant="quiet"
                      onClick={() =>
                        void (async () => {
                          const source = doc.original ?? doc.artifact!;
                          const blob = await api.artifact(source.artifact_id, doc.hash, {
                            maxBytes: 16 * 1024 * 1024,
                          });
                          const url = URL.createObjectURL(blob),
                            a = document.createElement('a');
                          a.href = url;
                          a.download = doc.name;
                          a.click();
                          setTimeout(() => URL.revokeObjectURL(url), 1000);
                        })().catch(setError)
                      }
                    >
                      {t('Prenesi izvirnik')}
                    </Button>
                  )}
                  {doc.issues.length > 0 && (
                    <p className={doc.phase === 'error' ? 'field-error' : 'muted'}>
                      {doc.issues[0]}
                      {doc.issues.length > 1 &&
                        t(' Še {0} opozoril v pregledu vira.', { 0: doc.issues.length - 1 })}
                    </p>
                  )}
                </div>
              ))}
            </div>
          )}
          {schedules.map((source) => (
            <Panel key={source.id}>
              <h2>
                {t('Izbor količin: ')}
                {source.name}
              </h2>
              <p>
                {t(
                  'Izberi liste in en količinski stolpec na list. Skupnih količin ne prištevaj še enkrat k njihovim razdelitvam.',
                )}
              </p>
              <details className="workbench-columns">
                <summary>
                  {t('Preveri liste in količinske stolpce (')}
                  {source.enabled.length}
                  {t(' od')} {Object.keys(source.mappings).length}
                  {t(' listov)')}
                </summary>
                <div className="workbench-sheet-list">
                  {source.sheets
                    .filter((sheet) => source.mappings[sheet.name])
                    .map((sheet) => (
                      <div key={sheet.name}>
                        <label className="check-label">
                          <input
                            type="checkbox"
                            checked={source.enabled.includes(sheet.name)}
                            disabled={rowLocked}
                            onChange={(e) => {
                              setMappingAck(false);
                              setSelectedLines([]);
                              setSchedules((old) =>
                                old.map((s) =>
                                  s.id === source.id
                                    ? {
                                        ...s,
                                        enabled: e.target.checked
                                          ? [...s.enabled, sheet.name]
                                          : s.enabled.filter((n) => n !== sheet.name),
                                      }
                                    : s,
                                ),
                              );
                            }}
                          />
                          {sheet.name}
                        </label>
                        <Button
                          variant="quiet"
                          disabled={rowLocked}
                          onClick={() => {
                            setMappingAck(false);
                            setSelectedLines([]);
                            setSchedules((old) =>
                              old.map((s) =>
                                s.id === source.id ? { ...s, enabled: [sheet.name] } : s,
                              ),
                            );
                          }}
                        >
                          {t('Samo ta list')}
                        </Button>
                        <Field
                          label={t('Količina – {0}', { 0: sheet.name })}
                          name={`column-${source.id}-${sheet.name}`}
                        >
                          <select
                            disabled={rowLocked}
                            id={`column-${source.id}-${sheet.name}`}
                            value={source.mappings[sheet.name].quantity}
                            onChange={(e) => {
                              setMappingAck(false);
                              setSelectedLines([]);
                              setSchedules((old) =>
                                old.map((s) =>
                                  s.id === source.id
                                    ? {
                                        ...s,
                                        mappings: {
                                          ...s.mappings,
                                          [sheet.name]: {
                                            ...s.mappings[sheet.name],
                                            quantity: Number(e.target.value),
                                          },
                                        },
                                      }
                                    : s,
                                ),
                              );
                            }}
                          >
                            {source.mappings[sheet.name].quantityColumns.map((col) => (
                              <option key={col} value={col}>
                                {columnName(col)} ·{' '}
                                {source.mappings[sheet.name].quantityColumns.length > 1
                                  ? col === source.mappings[sheet.name].quantityColumns[0]
                                    ? t('prvi količinski stolpec')
                                    : t('dodatni količinski sklop')
                                  : t('količina')}
                              </option>
                            ))}
                          </select>
                        </Field>
                      </div>
                    ))}
                </div>
              </details>
              <p className="muted">
                {t(
                  'Excel je prebran na tvoji napravi. Ob vključitvi se pripne CSV izsek z oznako izvirnika, SHA-256, listom in celico. Izvirna Excelova datoteka je shranjena ob popisu.',
                )}
              </p>
            </Panel>
          ))}
          <Panel className="flush workbench-review">
            <div className="panel-padding workbench-review-heading">
              <div>
                <h2>{t('Postavke in odprta vprašanja')}</h2>
                <p>
                  {t(
                    'Razlog in dokazilo odpri ob postavki. Potrditve nejasnih podatkov se ne izvajajo samodejno.',
                  )}
                </p>
              </div>
              <label className="check-label">
                <input
                  type="checkbox"
                  checked={showAll}
                  onChange={(e) => setShowAll(e.target.checked)}
                />
                {t('Pokaži tudi pregledane količine')}
              </label>
            </div>
            {staged.length > 0 && (
              <div className="panel-padding workbench-actions">
                <Button
                  variant="outline"
                  disabled={rowLocked}
                  onClick={() =>
                    setSelectedLines(
                      staged.filter((line) => line.importable).map((line) => line.key),
                    )
                  }
                >
                  {t('Izberi vse podprte postavke iz vključenih listov')}
                </Button>
                <Button
                  variant="quiet"
                  disabled={rowLocked || !selectedLines.length}
                  onClick={() => setSelectedLines([])}
                >
                  {t('Počisti izbor')}
                </Button>
                <span>
                  {t('Izbranih: ')}
                  {chosenLines.length}
                  {t(
                    '. Izbor še ne potrdi količin za izračun. Že vključene izvorne postavke niso znova ponujene.',
                  )}
                </span>
              </div>
            )}
            <DataTable
              data={rows}
              caption={t('Skupni pregled dokumentov in postavk')}
              minTableWidth={850}
              emptyContent="Dodaj dokumente ali odpri že pripeti PDF. Pripravljene postavke in vprašanja se pojavijo tukaj."
              columns={[
                {
                  key: 'select',
                  title: 'V popis',
                  value: () => '',
                  render: (row) =>
                    row.line ? (
                      <input
                        type="checkbox"
                        aria-label={t('Izberi {0}', { 0: row.line.item.source_item_id })}
                        disabled={rowLocked || !row.line.importable}
                        checked={selectedLines.includes(row.line.key)}
                        onChange={(e) =>
                          setSelectedLines((old) =>
                            e.target.checked
                              ? [...old, row.line!.key]
                              : old.filter((k) => k !== row.line!.key),
                          )
                        }
                      />
                    ) : null,
                },
                {
                  key: 'title',
                  title: 'Postavka / vir',
                  value: (row) => row.title,
                  render: (row) => <span className="workbench-row-title">{row.title}</span>,
                },
                { key: 'quantity', title: 'Količina', value: (row) => row.quantity },
                { key: 'product', title: 'Izdelek / EPD', value: (row) => row.product },
                {
                  key: 'status',
                  title: 'Stanje',
                  value: (row) => row.status,
                  render: (row) => t(row.status),
                },
                {
                  key: 'issues',
                  title: 'Razlog / opozorilo',
                  value: (row) => row.issues.join(' '),
                  render: (row) => (
                    <span className="workbench-row-issues">
                      {row.issues[0] || t('Pred uporabo potrebuje pregled.')}
                      {row.issues.length > 1 && (
                        <small>
                          {t('Še ')}
                          {row.issues.length - 1}
                          {t(' opozoril')}
                        </small>
                      )}
                    </span>
                  ),
                },
                {
                  key: 'action',
                  title: 'Pregled',
                  value: () => '',
                  render: (row) => (
                    <Button
                      variant="quiet"
                      aria-label={t('Preglej {0}', {
                        0: row.line?.item.source_item_id ?? row.title,
                      })}
                      onClick={() => setSelected(row.id)}
                    >
                      {t('Odpri pregled')}
                    </Button>
                  ),
                },
              ]}
            />
            {more && (
              <div className="panel-padding">
                <Button
                  variant="outline"
                  onClick={() =>
                    void Promise.allSettled(
                      [
                        ...quantitiesPages,
                        ...evidencePages,
                        ...impactsPages,
                        ...declarationPages,
                      ].map((p) => p.loadNext()),
                    )
                  }
                >
                  {t('Naloži naslednje podatke in dokazila')}
                </Button>
              </div>
            )}
          </Panel>
          {current && (
            <Panel
              id="workbench-inspector"
              className="workbench-inspector"
              aria-label={t('Pregled izbrane postavke')}
            >
              <div className="panel-heading">
                <h2>{t('Pregled izbrane postavke')}</h2>
                <Button variant="quiet" onClick={() => setSelected('')}>
                  {t('Zapri pregled')}
                </Button>
              </div>
              <h3>{current.title}</h3>
              <p>
                {current.quantity} · {t(current.status)}
              </p>
              {current.issues.length > 0 && (
                <ul>
                  {current.issues.map((issue, i) => (
                    <li key={i}>{t(issue)}</li>
                  ))}
                </ul>
              )}
              {current.line && (
                <p>
                  {t('Izvirnik: ')}
                  {current.line.sheet}
                  {t(', vrstica ')}
                  {current.line.row}
                  {t(', celica')} {current.line.quantityCell}
                  {t('. Vrednost in opis ostaneta vezana na isti vir.')}
                </p>
              )}
              {current.line && <ComponentProposals line={current.line} />}
              {sourceArtifact && (
                <SourcePreview
                  artifact={sourceArtifact}
                  locator={
                    current.evidence?.locator ??
                    (current.draft !== undefined
                      ? current.document?.drafts[current.draft]?.proposal.locator
                      : undefined)
                  }
                  onClose={() => setSelected('')}
                />
              )}
              {busy ? (
                <Notice>
                  {t(
                    'Branje dokumentov še teče. Pregleduj izvirnik; s potrditvami počakaj do zaključka obdelave.',
                  )}
                </Notice>
              ) : (
                <>
                  {current.entry && (
                    <QuantityReview
                      key={current.id}
                      entry={current.entry}
                      onClose={() => {
                        setSelected('');
                        void refresh();
                      }}
                    />
                  )}
                  {current.document &&
                    current.draft !== undefined &&
                    !current.document.issues.length && (
                      <CatalogForm
                        key={current.id}
                        regionDraft={null}
                        epdDraft={current.document.drafts[current.draft]}
                      />
                    )}
                  {current.impact && (
                    <ImpactReview
                      key={current.id}
                      impact={current.impact}
                      previous={catalog ?? null}
                      records={records}
                    />
                  )}
                  {current.evidence && (
                    <SubjectReview
                      key={current.id}
                      subject={current.evidence}
                      type="evidence_anchor"
                      scope="evidence_anchor"
                      fields={['/locator', '/source_text', '/supported_claim']}
                      dependencies={{ definition: 'Evidence', records, artifacts }}
                    />
                  )}
                </>
              )}
            </Panel>
          )}
          {staged.length > 0 && (
            <Panel>
              <h2>{t('Vključi pregledani izbor v popis')}</h2>
              <p>
                {t('Izbranih postavk: ')}
                {chosenLines.length}
                {t(
                  '. Uvoz ohrani kandidatne količine. Njihov sprejem za izračun in materialne povezave ostaneta ločena pregleda.',
                )}
              </p>
              <label className="check-label">
                <input
                  type="checkbox"
                  disabled={rowLocked}
                  checked={mappingAck}
                  onChange={(e) => setMappingAck(e.target.checked)}
                />
                {t('Preveril sem izbrane liste, količinske stolpce in postavke.')}
              </label>
              <div className="form-grid">
                <Field
                  label={t('Projektne zahteve za izbrane postavke')}
                  name="workbench-requirements"
                >
                  <select
                    id="workbench-requirements"
                    value={requirementsId}
                    disabled={rowLocked}
                    onChange={(e) => setRequirementsId(e.target.value)}
                  >
                    <option value="">{t('Izberi nabor zahtev')}</option>
                    {applications?.payload.map((a) => (
                      <option key={a.id} value={a.id}>
                        {t('Izdaja ')}
                        {a.version} · {a.requirements.map((r) => r.property_id).join(', ')}
                      </option>
                    ))}
                  </select>
                </Field>
                <Field label={t('Kateri del stavbe vključuje ta popis?')} name="workbench-scope">
                  <input
                    id="workbench-scope"
                    value={scope}
                    disabled={rowLocked}
                    onChange={(e) => setScope(e.target.value)}
                    placeholder={t('Npr. stene in tlak podstrešja prizidka')}
                  />
                </Field>
              </div>
              {!applications?.payload.length && (
                <>
                  <Notice>
                    {t(
                      'Projektne zahteve še niso določene. Določi jih iz dokumentacije; aplikacija jih ne ugiba iz podobnosti imen.',
                    )}
                  </Notice>
                  <ApplicationRequirements />
                </>
              )}
              <label className="check-label">
                <input
                  type="checkbox"
                  disabled={rowLocked}
                  checked={scopeAck}
                  onChange={(e) => setScopeAck(e.target.checked)}
                />
                {t('Izbrane postavke se ne podvajajo z že vključenimi inventarji.')}
              </label>
              <Button
                disabled={
                  busy ||
                  inventory.isPending ||
                  more ||
                  !!readErrors ||
                  !mappingAck ||
                  !scopeAck ||
                  !requirementsId ||
                  !scope.trim() ||
                  !chosenLines.length
                }
                onClick={() => void publish()}
              >
                <Upload size={16} />
                {t(' Vključi izbrane postavke')}
              </Button>
            </Panel>
          )}
          {published && <Notice>{published}</Notice>}
          <Panel>
            <h2>{t('Naslednji korak')}</h2>
            <p>
              {scenarios.data?.items.some((s) => s.state === 'current')
                ? t('Odpri izračun. Strežnik preveri točne vhodne revizije in njihove preglede.')
                : t(
                    'Po pregledu količin in EPD-jev potrdi ustrezne materialne povezave ter obseg ocene. Manjkajoči podatki ne postanejo ničle.',
                  )}
            </p>
            <div className="workbench-actions">
              <Button
                variant="outline"
                onClick={() => session.setJourney((old) => ({ ...old, step: 'matching' }))}
              >
                {t('Preglej povezave')}
              </Button>
              <Button
                variant="outline"
                onClick={() => session.setJourney((old) => ({ ...old, step: 'calculation' }))}
              >
                {t('Izračun in rezultat')}
              </Button>
            </div>
            <details className="technical">
              <summary>{t('Napredno: posamezni koraki')}</summary>
              <div className="workbench-actions">
                <Link to="../scope">{t('Obseg in zahteve')}</Link>
                <Link to="../imports">{t('Predogledi uvozov')}</Link>
                <Link to="../inventory">{t('Popisi in količine')}</Link>
                <Link to="../sources">{t('Viri in faktorji')}</Link>
                <Link to="../jobs">{t('Opravila')}</Link>
              </div>
            </details>
          </Panel>
        </>
      )}
    </div>
  );
}
