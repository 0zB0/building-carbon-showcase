import type { Base, Quantity, TemplateMaterialSchedule } from '@building-carbon/contracts';
import type { ApiClient } from '../api/client';
import { materialCsv, quantityCommit, quantityPrepareOptions } from './inventory';
import { sha256 } from './canonical';

export type SourceCheckpoint = {
  prepareKey: string;
  commitKey: string;
  prepareJob?: string;
  previewId?: string;
  commitJob?: string;
};
export async function waitWorkbenchJob(
  api: ApiClient,
  jobId: string,
  signal: AbortSignal,
  timeout = 60000,
): Promise<Base.Job> {
  const deadline = Date.now() + timeout;
  while (Date.now() < deadline) {
    signal.throwIfAborted();
    const job = (await api.call('getJob', { path: { id: jobId }, signal })).data;
    if (job.state === 'succeeded') return job;
    if (['failed', 'cancelled', 'superseded'].includes(job.state))
      throw new Error(job.failure?.detail || job.failure?.code || `Opravilo je ${job.state}.`);
    await new Promise<void>((resolve, reject) => {
      const stop = () => {
        clearTimeout(timer);
        reject(signal.reason ?? new DOMException('Prekinjeno', 'AbortError'));
      };
      const timer = setTimeout(() => {
        signal.removeEventListener('abort', stop);
        resolve();
      }, 500);
      signal.addEventListener('abort', stop, { once: true });
    });
  }
  throw new Error(`Opravilo še teče. Stanje preveri v Opravilih (${jobId}).`);
}
export async function projectPdfArtifacts(
  api: ApiClient,
  project: Base.Project,
  signal: AbortSignal,
) {
  const artifacts: Base.DatasetArtifactRef[] = [];
  for (const pin of project.active_dataset_revision_refs) {
    const manifest = (await api.call('getDatasetManifest', { path: { id: pin.id }, signal })).data;
    if (manifest.id !== pin.id || manifest.content_hash !== pin.content_hash)
      throw new Error('Podatkovna zbirka se ne ujema s projektno revizijo.');
    artifacts.push(...manifest.artifacts.filter((a) => a.media_type === 'application/pdf'));
  }
  return [...new Map(artifacts.map((a) => [a.artifact_id, a])).values()];
}
/** Automatic acknowledgement is limited to preserving an opaque PDF with zero interpreted records. */
export function canPinSourceAutomatically(preview: Base.ImportPreview) {
  return (
    preview.committable &&
    preview.state === 'ready' &&
    preview.added_count === 0 &&
    preview.changed_count === 0 &&
    preview.removed_count === 0 &&
    preview.issues.every(
      (i) => i.severity !== 'blocking' && i.code === 'PDF_MANUAL_REVIEW_REQUIRED',
    )
  );
}
export async function pinWorkbenchPdf(
  api: ApiClient,
  projectId: string,
  file: File,
  signal: AbortSignal,
  checkpoint: SourceCheckpoint,
  progress: (s: string) => void,
) {
  const sourceHash = await sha256(await file.arrayBuffer());
  const initial = (await api.call('getProject', { path: { id: projectId }, signal })).data;
  if (initial.status !== 'active') throw new Error('Projekt ni aktiven.');
  const existing = (await projectPdfArtifacts(api, initial, signal)).find(
    (a) => a.content_hash === sourceHash,
  );
  if (existing) return { artifact: existing, project: initial };
  if (!checkpoint.prepareJob) {
    const body = new FormData();
    body.set('import_kind', 'epd_pdf');
    body.append('files', file);
    body.set('external_processing', 'forbidden');
    body.set(
      'reason',
      `Skupni uvoz: izvirni PDF ${file.name}. Pripenjanje vira ne potrjuje njegovih podatkov.`,
    );
    checkpoint.prepareJob = (
      await api.call('prepareImport', {
        path: { id: projectId },
        body,
        ifMatch: initial.content_hash,
        idempotencyKey: checkpoint.prepareKey,
        signal,
      })
    ).data.job_id;
  }
  progress('Pripravljam izvirnik PDF.');
  const prepared = await waitWorkbenchJob(api, checkpoint.prepareJob, signal);
  checkpoint.previewId ??= prepared.result?.resource_id;
  if (!checkpoint.previewId) throw new Error('Uvoz ni vrnil predogleda.');
  const preview = (
    await api.call('getImportPreview', { path: { id: checkpoint.previewId }, signal })
  ).data;
  if (preview.project_id !== projectId || !preview.source_hashes.includes(sourceHash))
    throw new Error('Predogled ne pripada izbranemu viru.');
  if (!canPinSourceAutomatically(preview))
    throw new Error(
      'Ta vir potrebuje izrecni pregled uvoza. Odpri podrobni Uvoz; nobena razlaga podatkov ni bila samodejno sprejeta.',
    );
  if (!checkpoint.commitJob)
    checkpoint.commitJob = (
      await api.call('commitImport', {
        path: { id: preview.id },
        body: {
          preview_hash: preview.preview_hash,
          source_hashes: preview.source_hashes,
          acknowledged_issue_codes: [...new Set(preview.issues.map((i) => i.code))],
        },
        ifMatch: preview.project_revision.content_hash,
        idempotencyKey: checkpoint.commitKey,
        signal,
      })
    ).data.job_id;
  progress('Pripenjam izvirnik; nato pripravim predloge.');
  await waitWorkbenchJob(api, checkpoint.commitJob, signal);
  const project = (await api.call('getProject', { path: { id: projectId }, signal })).data;
  const artifact = (await projectPdfArtifacts(api, project, signal)).find(
    (a) => a.content_hash === sourceHash,
  );
  if (!artifact) throw new Error('Pripeti izvirnik se ne ujema z dodano datoteko.');
  return { artifact, project };
}

export type SchedulePublishCheckpoint = {
  createKey: string;
  prepareKey: string;
  commitKey: string;
  signature?: string;
  slot?: Quantity.InventorySlot;
  operation?: Base.AsyncOperation;
  preview?: Quantity.ImportPreview;
  receipt?: Quantity.ImportReceipt;
};
/** Publishes source rows as candidates. No quantity, factor, mapping or environmental review is accepted. */
export async function publishWorkbenchSchedule(
  api: ApiClient,
  projectId: string,
  rows: readonly TemplateMaterialSchedule.Root[],
  options: { name: string; scope: string; requirementsId: string; scopeConfirmed: boolean },
  checkpoint: SchedulePublishCheckpoint,
  signal: AbortSignal,
) {
  if (
    !rows.length ||
    !options.scopeConfirmed ||
    !options.name.trim() ||
    !options.scope.trim() ||
    !options.requirementsId
  )
    throw new Error('Izberi postavke, projektne zahteve in potrdi nepodvojen obseg popisa.');
  if (new Set(rows.map((row) => row.source_item_id)).size !== rows.length)
    throw new Error('Izbor vsebuje podvojene izvorne oznake. Razreši jih pred uvozom.');
  const signature = JSON.stringify({ rows, options });
  if (checkpoint.signature && checkpoint.signature !== signature)
    throw new Error(
      'Po začetku sprejema se je izbor spremenil. Odpri nov pregled; stara zahteva se ne prepiše.',
    );
  checkpoint.signature = signature;
  if (checkpoint.receipt) return checkpoint.receipt;
  const file = new File([materialCsv(rows)], 'pregledani-popis.csv', { type: 'text/csv' });
  const initial = (await api.call('getProject', { path: { id: projectId }, signal })).data;
  if (initial.status !== 'active') throw new Error('Projekt ni aktiven.');
  if (!checkpoint.slot)
    checkpoint.slot = (
      await api.call('createQuantityInventory', {
        path: { project_id: projectId },
        body: {
          display_name: options.name,
          physical_scope_description: options.scope,
          acknowledged_scope_disjoint: true,
          reason: 'Izrecno pregledan izbor iz skupnega uvoza dokumentov.',
        },
        ifMatch: initial.content_hash,
        idempotencyKey: checkpoint.createKey,
        signal,
      })
    ).data;
  if (!checkpoint.operation) {
    const context = (
      await api.call('getQuantitySupportContext', { path: { project_id: projectId }, signal })
    ).data;
    const requirement = context.application_requirements_resource.payload.find(
      (r) => r.id === options.requirementsId,
    );
    if (!requirement) throw new Error('Izbrani nabor zahtev ni več v trenutnem projektu.');
    const preparedOptions = await quantityPrepareOptions(
      file,
      checkpoint.slot,
      context,
      'create_new',
      'Pregledan izvorni popis; količine, faktorji in povezave potrebujejo ločene preglede.',
      { id: requirement.id, content_hash: requirement.content_hash },
    );
    const body = new FormData();
    body.set('file', file);
    body.set('options', new Blob([JSON.stringify(preparedOptions)], { type: 'application/json' }));
    checkpoint.operation = (
      await api.call('prepareQuantityInventoryImport', {
        path: { project_id: projectId },
        body,
        ifMatch: checkpoint.slot.slot_etag,
        idempotencyKey: checkpoint.prepareKey,
        signal,
      })
    ).data;
  }
  if (!checkpoint.preview) {
    const job = await waitWorkbenchJob(api, checkpoint.operation.job_id, signal);
    if (!job.result?.resource_id) throw new Error('Manjka pripravljen predogled popisa.');
    checkpoint.preview = (
      await api.call('getQuantityInventoryImportPreview', {
        path: { id: job.result.resource_id },
        signal,
      })
    ).data;
  }
  const preview = checkpoint.preview;
  if (
    !preview.committable ||
    preview.project_id !== projectId ||
    preview.removed_source_item_ids.length ||
    preview.issues.length ||
    preview.options.source_hash !== (await sha256(await file.arrayBuffer())) ||
    preview.candidate_inventory.entries.length !== rows.length
  )
    throw new Error(
      'Predogled popisa zahteva dodatni pregled. Odpri podrobni Uvoz; samodejni sprejem ni izveden.',
    );
  const receipt = (
    await api.call('commitQuantityInventoryImport', {
      path: { id: preview.import_id },
      body: quantityCommit(
        preview,
        'Pregledan izbor iz skupne preglednice. Sprejem popisa ne odobri podatkov za izračun.',
      ),
      ifMatch: preview.options.expected_inventory_slot_etag,
      idempotencyKey: checkpoint.commitKey,
      signal,
    })
  ).data;
  if (
    receipt.project_id !== projectId ||
    receipt.inventory_revision_ref.content_hash !== preview.candidate_inventory.content_hash
  )
    throw new Error('Potrdilo se ne ujema s pregledanim popisom.');
  checkpoint.receipt = receipt;
  return receipt;
}
