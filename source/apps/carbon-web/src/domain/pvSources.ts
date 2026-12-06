import type { Base, EnergyRt, WholeLife } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { canonicalBase, hashRecord, sha256 } from './canonical';
import { modelInputHash, modelInterpretationHash } from './energy';
import { ref } from './inventory';

export const pvSourceSchemaSha256 =
  '6877c4c0b4f960be1c9197a2a7bca12464970c82a22e101cbfe0615aa792cf39';
export const pvSourceBytes = 256 * 1024;
export const pvSourceMedia =
  'application/vnd.building-carbon.pv-source-balance+json;version=0.1.0' as const;
const equal = (a: unknown, b: unknown) => canonicalBase(a) === canonicalBase(b);

function coefficient(value: string): bigint {
  if (!/^(?:0|[1-9]\d*)(?:\.\d*[1-9])?$/u.test(value))
    throw new Error('Vir potrebuje kanonične nenegativne decimalne nize.');
  const [whole, fraction = ''] = value.split('.');
  if (fraction.length > 6 || value.length > 64)
    throw new Error('Različica 0.1.0 podpira največ šest decimalnih mest.');
  const scaled = BigInt(whole + fraction.padEnd(6, '0'));
  if (scaled > 1_000_000_000_000_000_000n * 1_000_000n)
    throw new Error('Količina presega območje različice 0.1.0.');
  return scaled;
}
export function pvBalanced(document: EnergyRt.PvSourceDocument): boolean {
  return (
    coefficient(document.generation_kwh) ===
    coefficient(document.self_consumption_kwh) +
      coefficient(document.export_kwh) +
      coefficient(document.non_storage_losses_kwh)
  );
}
function residual(document: EnergyRt.PvSourceDocument): string {
  const difference =
    coefficient(document.generation_kwh) -
    coefficient(document.self_consumption_kwh) -
    coefficient(document.export_kwh) -
    coefficient(document.non_storage_losses_kwh);
  const sign = difference < 0n ? '-' : '';
  const digits = (difference < 0n ? -difference : difference).toString().padStart(7, '0');
  const fraction = digits.slice(-6).replace(/0+$/u, '');
  return sign + digits.slice(0, -6) + (fraction ? `.${fraction}` : '');
}
export async function verifyPvUpload(
  value: EnergyRt.SourceUploadResult,
  raw: Uint8Array<ArrayBuffer>,
  project: Pick<Base.Project, 'workspace_id' | 'project_id'>,
): Promise<void> {
  validateContract('energy_rt', 'SourceUploadResult', value);
  const hash = await sha256(raw.slice().buffer);
  const check = value.check;
  if (
    raw.byteLength > pvSourceBytes ||
    value.source.byte_length !== raw.byteLength ||
    value.source.content_hash !== hash ||
    !equal(value.source, check.source) ||
    check.workspace_id !== project.workspace_id ||
    check.project_id !== project.project_id ||
    check.document.workspace_id !== project.workspace_id ||
    check.document.project_id !== project.project_id ||
    check.source_schema_sha256 !== pvSourceSchemaSha256 ||
    check.calculation_allowed ||
    check.model_revision !== null ||
    check.resource_revision !== null ||
    check.policy_revision !== null ||
    check.model_input_hash !== null ||
    value.evidence.workspace_id !== project.workspace_id ||
    value.evidence.source_document_id !== value.source.artifact_id ||
    value.evidence.source_content_hash !== hash ||
    value.evidence.locator.kind !== 'json' ||
    value.evidence.locator.pointer !== '' ||
    value.evidence.source_text !== new TextDecoder('utf-8', { fatal: true }).decode(raw) ||
    (await hashRecord(value.evidence)).content_hash !== value.evidence.content_hash ||
    value.source_content_url !== `/api/v1/artifacts/${value.source.artifact_id}/content` ||
    pvBalanced(check.document) !== (check.balance_state === 'balanced') ||
    check.residual_kwh !== residual(check.document)
  )
    throw new Error(
      'Potrdilo uvoza ne veže točnih bajtov, obsega, predpisane pogodbe in kandidata.',
    );
}
export async function buildPvContextModel(
  source: EnergyRt.SourceUploadResult,
  actor: string,
  reason: string,
  ids: { model: string; review: string } = {
    model: crypto.randomUUID(),
    review: crypto.randomUUID(),
  },
): Promise<{ model: WholeLife.OperationalModelRevision; review: WholeLife.InputReviewDecision }> {
  if (
    !actor ||
    !reason.trim() ||
    source.check.balance_state !== 'balanced' ||
    !pvBalanced(source.check.document)
  )
    throw new Error('Sprejem PV konteksta zahteva uravnotežen vir in izrecni razlog pregleda.');
  const document = source.check.document;
  const evidence = [{ definition: 'Evidence' as const, revision: ref(source.evidence) }];
  const artifact = {
    definition: 'SourceArtifact' as const,
    revision: { id: source.source.artifact_id, content_hash: source.source.content_hash },
  };
  const model: WholeLife.OperationalModelRevision = {
    id: ids.model,
    evidence_refs: evidence,
    review_state: 'accepted',
    data_nature: 'assumed',
    model_name: `PV kontekst: ${document.physical_scope_id}`,
    model_kind: 'reviewed_manual',
    purpose: 'operational_prediction',
    source_artifact_ref: artifact,
    method_edition: 'pv-source-balance-0.1.0',
    tool: { name: 'carbon.pv-source-balance', engine_version: '1', adapter_version: '0.1.0' },
    building_description_ref: null,
    external_input_manifest: {
      artifact_ref: artifact,
      locator: 'pv-source-document-root-v1',
      content_hash: source.source.content_hash,
    },
    use_assumption_refs: evidence,
    dependency_refs: [],
    model_input_hash: '',
    coverage_manifest: [
      {
        coverage_id: document.physical_scope_id,
        service_id: 'on_site_electricity_balance',
        zone_ids: [],
        system_ids: [],
        interval: document.interval,
        energy_boundary: 'on_site_generation',
        included_process_ids: ['pv_nonstorage_balance_v1'],
        role: 'component',
        parent_coverage_id: null,
        selected_for_calculation: false,
      },
    ],
    time_aggregation: {
      policy: 'annual_constant_factor',
      missing_factor_policy: 'reject',
      timezone: 'UTC',
    },
    diagnostics: {
      state: 'accepted',
      warnings: ['Vir je kontekst brez izračuna emisij ali dobropisa za izvoz.'],
      uncovered_services: [],
      unmet_loads: null,
      unmet_hours: null,
    },
    review_ref: { definition: 'InputReviewDecision', id: ids.review },
  };
  const sealedModel = { ...model, model_input_hash: await modelInputHash(model) };
  const review: WholeLife.InputReviewDecision = {
    id: ids.review,
    reviewed_subject: { definition: 'OperationalModelRevision', id: model.id },
    interpreted_value_hash: await modelInterpretationHash(sealedModel),
    dependency_hashes: [sealedModel.model_input_hash, source.evidence.content_hash].sort(),
    decision: 'accepted',
    actor,
    reason: reason.trim(),
    evidence_refs: evidence,
    review_state: 'accepted',
    data_nature: 'declared',
  };
  validateContract('whole_life', 'OperationalModelRevision', sealedModel);
  validateContract('whole_life', 'InputReviewDecision', review);
  return { model: sealedModel, review };
}
export async function verifyPvCapture(
  value: EnergyRt.SourceChecksView,
  expected: { snapshotId: string; resultHash: string; workspaceId: string; projectId: string },
): Promise<void> {
  validateContract('energy_rt', 'SourceChecksView', value);
  if (value.snapshot_id !== expected.snapshotId || value.result_hash !== expected.resultHash)
    throw new Error('Preverjanje izvora pripada drugemu izračunu.');
  if (!value.capture) return;
  const capture = value.capture;
  if (
    capture.id !== expected.snapshotId ||
    capture.snapshot_id !== expected.snapshotId ||
    capture.result_hash !== expected.resultHash ||
    capture.workspace_id !== expected.workspaceId ||
    capture.project_id !== expected.projectId ||
    capture.source_schema_sha256 !== pvSourceSchemaSha256 ||
    (await hashRecord(capture)).content_hash !== capture.content_hash ||
    !capture.checks.length ||
    new Set(capture.checks.map((c) => c.model_revision?.id)).size !== capture.checks.length
  )
    throw new Error('Dokazilo izvora ne veže tega nespremenljivega posnetka.');
  for (const check of capture.checks) {
    if (
      check.source_schema_sha256 !== pvSourceSchemaSha256 ||
      !check.calculation_allowed ||
      check.balance_state !== 'balanced' ||
      check.residual_kwh !== '0' ||
      !pvBalanced(check.document) ||
      check.workspace_id !== expected.workspaceId ||
      check.project_id !== expected.projectId ||
      check.document.workspace_id !== expected.workspaceId ||
      check.document.project_id !== expected.projectId ||
      !check.model_revision ||
      !check.policy_revision ||
      !check.resource_revision ||
      !check.model_input_hash ||
      !capture.source_pins.some((pin) => equal(pin, check.source)) ||
      !capture.record_pins.some(
        (pin) =>
          pin.definition === 'OperationalModelRevision' &&
          equal(pin.revision, check.model_revision),
      ) ||
      !capture.record_pins.some((pin) => pin.definition === 'InputAcceptanceReview') ||
      !capture.record_pins.some((pin) => pin.definition === 'ReviewDecision')
    )
      throw new Error('Podatki PV vira nimajo točne ohranjene bilance in dokazne verige.');
  }
}
