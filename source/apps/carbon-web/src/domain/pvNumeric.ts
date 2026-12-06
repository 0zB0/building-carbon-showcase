import type { Base, PvNumericRt, WholeLife } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { canonicalBase, hashRecord, sha256, wholeLifeRecordHash } from './canonical';
import { modelInputHash, modelInterpretationHash } from './energy';
import { ref } from './inventory';

export const pvNumericSchemaSha256 =
  'd131662efbbb484311eef68fdc1096d2bac9448c4607255eb42fac365157c880';
export const pvNumericBytes = 256 * 1024;
export const pvNumericMedia =
  'application/vnd.building-carbon.pv-net-delivery+json;version=0.2.0' as const;
const equal = (a: unknown, b: unknown) => canonicalBase(a) === canonicalBase(b);

function coefficient(value: string): bigint {
  if (!/^(?:0|[1-9]\d*)(?:\.\d*[1-9])?$/u.test(value))
    throw new Error('Vir potrebuje kanonične nenegativne decimalne nize.');
  const [whole, fraction = ''] = value.split('.');
  if (fraction.length > 6 || value.length > 64)
    throw new Error('Različica 0.2.0 podpira največ šest decimalnih mest.');
  const scaled = BigInt(whole + fraction.padEnd(6, '0'));
  if (scaled > 1_000_000_000_000_000_000n * 1_000_000n)
    throw new Error('Količina presega območje različice 0.2.0.');
  return scaled;
}
export function pvNumericBalanced(document: PvNumericRt.PvSourceDocument): boolean {
  return (
    coefficient(document.generation_kwh) ===
    coefficient(document.self_consumption_kwh) +
      coefficient(document.export_kwh) +
      coefficient(document.non_storage_losses_kwh)
  );
}
function residual(document: PvNumericRt.PvSourceDocument): string {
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
export async function verifyPvNumericUpload(
  value: PvNumericRt.SourceUploadResult,
  raw: Uint8Array<ArrayBuffer>,
  project: Pick<Base.Project, 'workspace_id' | 'project_id'>,
): Promise<void> {
  validateContract('pv_numeric_rt', 'SourceUploadResult', value);
  const hash = await sha256(raw.slice().buffer);
  const check = value.check;
  if (
    raw.byteLength > pvNumericBytes ||
    value.source.byte_length !== raw.byteLength ||
    value.source.content_hash !== hash ||
    !equal(value.source, check.source) ||
    check.workspace_id !== project.workspace_id ||
    check.project_id !== project.project_id ||
    check.document.workspace_id !== project.workspace_id ||
    check.document.project_id !== project.project_id ||
    check.source_schema_sha256 !== pvNumericSchemaSha256 ||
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
    pvNumericBalanced(check.document) !== (check.balance_state === 'balanced') ||
    check.residual_kwh !== residual(check.document)
  )
    throw new Error(
      'Potrdilo uvoza ne veže točnih bajtov, obsega, predpisane pogodbe in kandidata.',
    );
}
export async function buildPvNumericModel(
  source: PvNumericRt.SourceUploadResult,
  actor: string,
  reason: string,
  support: {
    factor: WholeLife.FactorRevision;
    system: WholeLife.TechnicalSystem;
    profile: Base.MethodologyProfileRevision;
    policy: WholeLife.ExtensionPolicy;
  },
  ids: { model: string; review: string } = {
    model: crypto.randomUUID(),
    review: crypto.randomUUID(),
  },
): Promise<{
  model: WholeLife.OperationalModelRevision;
  review: WholeLife.InputReviewDecision;
  delivered: WholeLife.DeliveredEnergy;
}> {
  if (
    !actor ||
    !reason.trim() ||
    source.check.balance_state !== 'balanced' ||
    !pvNumericBalanced(source.check.document)
  )
    throw new Error('Sprejem PV konteksta zahteva uravnotežen vir in izrecni razlog pregleda.');
  const document = source.check.document;
  const factorHash = await wholeLifeRecordHash(support.factor),
    systemHash = await wholeLifeRecordHash(support.system);
  if (
    !equal(document.factor_revision, { id: support.factor.id, content_hash: factorHash }) ||
    !equal(document.technical_system_revision, {
      id: support.system.id,
      content_hash: systemHash,
    }) ||
    !equal(document.profile_revision, ref(support.profile)) ||
    (await hashRecord(support.profile)).content_hash !== support.profile.content_hash ||
    (await wholeLifeRecordHash(support.policy)) !== support.policy.content_hash ||
    !equal(document.policy_revision, ref(support.policy)) ||
    support.factor.review_state !== 'accepted' ||
    support.system.review_state !== 'accepted' ||
    !pvNumericOptIn(support.profile)
  )
    throw new Error('Vir ne kaže točnega faktorja, sistema, pravilnika in izbranega PV profila.');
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
    model_name: `PV lastna raba: ${document.physical_scope_id}`,
    model_kind: 'reviewed_manual',
    purpose: 'operational_prediction',
    source_artifact_ref: artifact,
    method_edition: 'pv-net-delivery-allocation-0.2.0',
    tool: {
      name: 'carbon.pv-net-delivery-allocation',
      engine_version: '1',
      adapter_version: '0.2.0',
    },
    building_description_ref: null,
    external_input_manifest: {
      artifact_ref: artifact,
      locator: 'pv-net-delivery-document-root-v1',
      content_hash: source.source.content_hash,
    },
    use_assumption_refs: evidence,
    dependency_refs: [
      { namespace: 'extension', target: { definition: 'FactorRevision', id: support.factor.id } },
      { namespace: 'extension', target: { definition: 'TechnicalSystem', id: support.system.id } },
    ],
    model_input_hash: '',
    coverage_manifest: [
      {
        coverage_id: document.physical_scope_id,
        service_id: 'pv_net_self_consumption',
        zone_ids: [],
        system_ids: [support.system.id],
        interval: document.interval,
        energy_boundary: 'building_consumption',
        included_process_ids: ['pv_net_delivery_operational_generation_v1'],
        role: 'component',
        parent_coverage_id: null,
        selected_for_calculation: true,
      },
    ],
    time_aggregation: {
      policy: 'annual_constant_factor',
      missing_factor_policy: 'reject',
      timezone: 'UTC',
    },
    diagnostics: {
      state: 'accepted',
      warnings: [
        'Samo lastna raba je B6. Izvoz ima ločeno pozitivno alokacijo brez dobropisa D/D2.',
      ],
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
    dependency_hashes: [
      sealedModel.model_input_hash,
      source.evidence.content_hash,
      factorHash,
      systemHash,
      support.profile.content_hash,
    ].sort(),
    decision: 'accepted',
    actor,
    reason: reason.trim(),
    evidence_refs: evidence,
    review_state: 'accepted',
    data_nature: 'declared',
  };
  validateContract('whole_life', 'OperationalModelRevision', sealedModel);
  validateContract('whole_life', 'InputReviewDecision', review);
  const delivered: WholeLife.DeliveredEnergy = {
    id: crypto.randomUUID(),
    evidence_refs: evidence,
    review_state: 'accepted',
    data_nature: 'assumed',
    coverage: sealedModel.coverage_manifest[0],
    model_ref: { definition: 'OperationalModelRevision', id: sealedModel.id },
    model_input_hash: sealedModel.model_input_hash,
    carrier_id: 'electricity',
    quantity: {
      state: 'known',
      value: document.self_consumption_kwh,
      raw_value: document.self_consumption_kwh,
      quantity_kind: 'energy',
      unit_id: 'kWh',
      evidence_refs: evidence,
    },
    quantity_scope: 'absolute_interval_energy',
    factor_ref: { definition: 'FactorRevision', id: support.factor.id },
    source_kind: 'imported_delivered',
    conversion_ref: null,
    source_intensity_ref: null,
    dependency_refs: [],
    uncounted_auxiliaries: [],
    energy_basis: 'electricity_delivered',
  };
  validateContract('whole_life', 'DeliveredEnergy', delivered);
  return { model: sealedModel, review, delivered };
}
export async function verifyPvNumericCapture(
  value: PvNumericRt.SourceChecksView,
  expected: { snapshotId: string; resultHash: string; workspaceId: string; projectId: string },
): Promise<void> {
  validateContract('pv_numeric_rt', 'SourceChecksView', value);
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
    capture.source_schema_sha256 !== pvNumericSchemaSha256 ||
    (await hashRecord(capture)).content_hash !== capture.content_hash ||
    !capture.checks.length ||
    new Set(capture.checks.map((c) => c.model_revision?.id)).size !== capture.checks.length
  )
    throw new Error('Dokazilo izvora ne veže tega nespremenljivega posnetka.');
  for (const check of capture.checks) {
    if (
      check.source_schema_sha256 !== pvNumericSchemaSha256 ||
      !check.calculation_allowed ||
      check.balance_state !== 'balanced' ||
      check.residual_kwh !== '0' ||
      !pvNumericBalanced(check.document) ||
      check.workspace_id !== expected.workspaceId ||
      check.project_id !== expected.projectId ||
      check.document.workspace_id !== expected.workspaceId ||
      check.document.project_id !== expected.projectId ||
      !check.allocation ||
      !equal(check.allocation.factor_revision, check.document.factor_revision) ||
      !equal(
        check.allocation.technical_system_revision,
        check.document.technical_system_revision,
      ) ||
      !equal(check.allocation.interval, check.document.interval) ||
      coefficient(check.allocation.net_output_kwh) !==
        coefficient(check.document.self_consumption_kwh) + coefficient(check.document.export_kwh) ||
      check.allocation.physical_origin_id !== check.document.physical_origin_id ||
      check.allocation.self_consumption_kwh !== check.document.self_consumption_kwh ||
      check.allocation.export_kwh !== check.document.export_kwh ||
      check.allocation.non_storage_losses_kwh !== check.document.non_storage_losses_kwh ||
      check.allocation.self_consumption_kgco2e !==
        pvProduct(
          check.document.self_consumption_kwh,
          check.allocation.factor_kgco2e_per_net_kwh,
        ) ||
      check.allocation.outside_export_kgco2e !==
        pvProduct(check.document.export_kwh, check.allocation.factor_kgco2e_per_net_kwh) ||
      check.allocation.total_net_output_kgco2e !==
        pvProduct(check.allocation.net_output_kwh, check.allocation.factor_kgco2e_per_net_kwh) ||
      check.allocation.contributes_to_ledger !== false ||
      check.document.factor_basis !== 'per_1_kwh_net_delivered_output_losses_included' ||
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

export function pvNumericOptIn(profile: Base.MethodologyProfileRevision): boolean {
  const relevant = profile.rules.filter(
    (r) =>
      r.rule_id === 'project.pv_net_delivery' || r.strategy_id === 'pv_net_delivery_allocation_v1',
  );
  const r = relevant[0];
  return (
    profile.normative_compliance_claim === false &&
    relevant.length === 1 &&
    r.rule_id === 'project.pv_net_delivery' &&
    r.rule_kind === 'other' &&
    r.strategy_id === 'pv_net_delivery_allocation_v1' &&
    r.strategy_revision === '1' &&
    r.choice_status === 'project_choice' &&
    r.verification_status === 'explicit_project_convention' &&
    equal(r.parameters, {
      source_version: { literal: '0.2.0' },
      factor_basis: { literal: 'per_1_kwh_net_delivered_output_losses_included' },
      process_scope: { literal: 'operational_generation_excluding_equipment_materials' },
      arithmetic_recipe: { literal: 'BASE28_HALF_EVEN_activity_divide_reference_then_multiply_v1' },
      numeric_owner: { literal: 'B6_self_consumption_only' },
      export_credit: false,
      grid_displacement: false,
    })
  );
}

function pvProduct(left: string, right: string): string {
  const read = (v: string) => {
    if (v.length > 256 || !/^\d+(?:\.\d+)?$/u.test(v))
      throw new Error('Neveljavna pripeta decimalna vrednost.');
    const [w, f = ''] = v.split('.');
    return { n: BigInt(w + f), scale: f.length };
  };
  const a = read(left),
    b = read(right);
  let n = a.n * b.n,
    scale = a.scale + b.scale;
  const digits = n.toString().length;
  if (digits > 28) {
    const factor = 10n ** BigInt(digits - 28),
      q = n / factor,
      r = n % factor;
    n = q + (2n * r > factor || (2n * r === factor && q % 2n === 1n) ? 1n : 0n);
    scale -= digits - 28;
  }
  if (n === 0n) return '0';
  let text = n.toString();
  if (scale <= 0) return text + '0'.repeat(-scale);
  text = text.padStart(scale + 1, '0');
  return (text.slice(0, -scale) + '.' + text.slice(-scale)).replace(/0+$/u, '').replace(/\.$/u, '');
}
