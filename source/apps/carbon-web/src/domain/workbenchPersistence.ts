import type { Base } from '@building-carbon/contracts';
import type { ApiClient } from '../api/client';
import type { WorkbenchDocument, WorkbenchSchedule } from '../components/WorkbenchSession';
import { validateAssemblyScenario } from './organizerAssemblies';
import { validateOrganizerAssessment } from './organizerAssessment';
import { validateAssessmentOrigin, validateOrganizerCalculation } from './organizerCalculation';
import { validateEnergyState } from './buildingEnergy';
import { validateDemoRecord } from './demoStatics';
import { validateModelScenario } from './modelScenarios';
import type { SchedulePublishCheckpoint } from './workbenchImport';
import type { WorkbenchJourney } from './workbenchJourney';
import { workbenchSteps } from './workbenchJourney';
import { aiResult } from './epdAi';
import { validateContract } from '../api/client';

export const WORKBENCH_STATE_MEDIA = 'application/vnd.building-carbon.workbench+json';
export const WORKBENCH_STATE_LIMIT = 8 * 1024 * 1024;
export type WorkbenchArtifact = Pick<
  Base.DatasetArtifactRef,
  'artifact_id' | 'content_hash' | 'media_type'
> & { byte_length?: number };
export type WorkbenchHead = {
  project_id: string;
  id: string | null;
  content_hash: string | null;
  state_artifact: WorkbenchArtifact | null;
  artifacts: WorkbenchArtifact[];
};
export type WorkbenchState = {
  version: 1;
  projectId: string;
  documents: WorkbenchDocument[];
  schedules: WorkbenchSchedule[];
  selectedLines: string[];
  mappingAck: boolean;
  requirementsId: string;
  scope: string;
  scopeAck: boolean;
  publishCheckpoint: SchedulePublishCheckpoint;
  journey?: WorkbenchJourney;
};
const uuid = (v: unknown): v is string =>
  typeof v === 'string' && /^[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}$/u.test(v);
const digest = (v: unknown): v is string => typeof v === 'string' && /^[0-9a-f]{64}$/u.test(v);
function object(v: unknown): Record<string, unknown> {
  if (!v || typeof v !== 'object' || Array.isArray(v))
    throw new Error('Neveljavno shranjeno stanje pregleda.');
  return v as Record<string, unknown>;
}
const strings = (v: unknown, max = 10000): v is string[] =>
  Array.isArray(v) &&
  v.length <= max &&
  v.every((x) => typeof x === 'string' && x.length <= 100000);
export function workbenchArtifact(v: unknown): WorkbenchArtifact {
  const a = object(v);
  if (
    !uuid(a.artifact_id) ||
    !digest(a.content_hash) ||
    typeof a.media_type !== 'string' ||
    (a.byte_length !== undefined &&
      (!Number.isSafeInteger(a.byte_length) ||
        Number(a.byte_length) <= 0 ||
        Number(a.byte_length) > 16 * 1024 * 1024))
  )
    throw new Error('Neveljavna priponka pregleda.');
  return a as WorkbenchArtifact;
}
export function workbenchHead(v: unknown, project: string): WorkbenchHead {
  const h = object(v);
  if (h.project_id !== project || !Array.isArray(h.artifacts) || h.artifacts.length > 256)
    throw new Error('Shranjeni pregled ne pripada projektu.');
  const artifacts = h.artifacts.map(workbenchArtifact);
  if (h.id === null && h.content_hash === null && h.state_artifact === null && !artifacts.length)
    return { project_id: project, id: null, content_hash: null, state_artifact: null, artifacts };
  if (!uuid(h.id) || !digest(h.content_hash)) throw new Error('Neveljavna revizija pregleda.');
  const state = workbenchArtifact(h.state_artifact);
  if (
    state.media_type !== WORKBENCH_STATE_MEDIA ||
    typeof state.byte_length !== 'number' ||
    state.byte_length > WORKBENCH_STATE_LIMIT ||
    !artifacts.some(
      (a) => a.artifact_id === state.artifact_id && a.content_hash === state.content_hash,
    )
  )
    throw new Error('Shranjeno stanje nima ustreznega izvirnika.');
  return {
    project_id: project,
    id: h.id,
    content_hash: h.content_hash,
    state_artifact: state,
    artifacts,
  };
}
export function readWorkbenchState(raw: string, project: string): WorkbenchState {
  if (new TextEncoder().encode(raw).length > WORKBENCH_STATE_LIMIT)
    throw new Error('Shranjeni pregled presega omejitev 8 MiB.');
  const v = object(JSON.parse(raw));
  if (
    v.version !== 1 ||
    v.projectId !== project ||
    !Array.isArray(v.documents) ||
    v.documents.length > 128 ||
    !Array.isArray(v.schedules) ||
    v.schedules.length > 128 ||
    !strings(v.selectedLines) ||
    typeof v.mappingAck !== 'boolean' ||
    typeof v.scopeAck !== 'boolean' ||
    typeof v.scope !== 'string' ||
    typeof v.requirementsId !== 'string'
  )
    throw new Error('Različica ali vsebina shranjenega pregleda ni podprta.');
  const checkpoint = object(v.publishCheckpoint);
  if (![checkpoint.createKey, checkpoint.prepareKey, checkpoint.commitKey].every(uuid))
    throw new Error('Neveljavna sled uvoza.');
  if (v.journey !== undefined) {
    const journey = object(v.journey);
    if (journey.buildingEnergy !== undefined) {
      validateEnergyState(journey.buildingEnergy);
      const expected = journey.organizerPackage
        ? workbenchArtifact(object(journey.organizerPackage).source).content_hash
        : journey.assessmentOrigin
          ? object(journey.assessmentOrigin).sourceHash
          : null;
      if (journey.buildingEnergy.packageHash !== expected)
        throw new Error('Energijski scenarij ne pripada izvornemu paketu.');
    }
    if (journey.assessmentOrigin !== undefined) {
      validateAssessmentOrigin(journey.assessmentOrigin);
      if (journey.organizerPackage || journey.assessmentOrigin.sourceProjectId === project)
        throw new Error('Izračunski projekt mora biti ločen od izvirnikov.');
    }
    if (journey.organizerCalculation !== undefined) {
      validateOrganizerCalculation(journey.organizerCalculation);
      if (
        !journey.organizerPackage ||
        journey.organizerCalculation.sourceHash !==
          workbenchArtifact(object(journey.organizerPackage).source).content_hash ||
        journey.organizerCalculation.project?.project_id === project
      )
        throw new Error('Izračunska povezava ne pripada izvornemu paketu.');
    }
    if (journey.organizerAssessment !== undefined) {
      validateOrganizerAssessment(journey.organizerAssessment);
      if (
        !journey.organizerPackage ||
        journey.organizerAssessment.sourceHash !==
          workbenchArtifact(object(journey.organizerPackage).source).content_hash
      )
        throw new Error('Ročni podatki za LCA ne pripadajo izvornemu paketu.');
    }
    if (journey.organizerStatics !== undefined) {
      const statics = journey.organizerStatics as import('./demoStatics').DemoStaticsRecord;
      validateDemoRecord(statics);
      if (
        !journey.organizerPackage ||
        statics.packageHash !==
          workbenchArtifact(object(journey.organizerPackage).source).content_hash
      )
        throw new Error('Demo statika ne pripada izvornemu paketu.');
      if (statics.result) workbenchArtifact(statics.result);
    }
    if (journey.modelScenario !== undefined) validateModelScenario(journey.modelScenario);
    if (journey.organizerScenario !== undefined) {
      validateModelScenario(journey.organizerScenario);
      const scenario = journey.organizerScenario;
      if (
        !journey.organizerPackage ||
        scenario.studyHash !==
          workbenchArtifact(object(journey.organizerPackage).source).content_hash ||
        scenario.overrides.some((o) => o.candidateId !== null)
      )
        throw new Error('Neveljaven delovni scenarij izvornega paketa.');
    }
    if (journey.organizerAssemblies !== undefined) {
      validateAssemblyScenario(journey.organizerAssemblies);
      if (
        !journey.organizerPackage ||
        journey.organizerAssemblies.studyHash !==
          workbenchArtifact(object(journey.organizerPackage).source).content_hash ||
        journey.organizerAssemblies.elements.some((e) => e.proposal === null)
      )
        throw new Error('Neveljaven predlog sestave izvornega paketa.');
    }
    if (!workbenchSteps.some((step) => step.id === journey.step))
      throw new Error('Neveljaven korak pregleda.');
    if (journey.organizerPackage) {
      const source = workbenchArtifact(object(journey.organizerPackage).source);
      if (
        source.media_type !== WORKBENCH_STATE_MEDIA ||
        journey.quarryStudy ||
        journey.modelScenario ||
        journey.matching ||
        journey.calculation ||
        journey.scenarioId ||
        v.scopeAck ||
        v.mappingAck ||
        (v.selectedLines as string[]).length ||
        v.requirementsId
      )
        throw new Error('Projekt izvirnikov ne sme vsebovati dodanih povezav ali izračunov.');
      if (
        v.documents.some((d) => {
          const document = object(d);
          return (
            !document.original ||
            !Array.isArray(document.drafts) ||
            document.drafts.length ||
            document.artifact ||
            document.processingJobId ||
            ![
              'application/x-step',
              'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet',
            ].includes(workbenchArtifact(document.original).media_type)
          );
        })
      )
        throw new Error('Projekt izvirnikov sme vsebovati le neobdelane izvorne dokumente.');
    }
    if (journey.quarryStudy) {
      const study = object(journey.quarryStudy);
      const source = workbenchArtifact(study.source);
      if (source.media_type !== WORKBENCH_STATE_MEDIA)
        throw new Error('Neveljaven vir primerjave Quarry.');
      const choices = object(study.choices);
      if (Object.keys(choices).length > 100) throw new Error('Preveč izbir EPD.');
      for (const value of Object.values(choices)) {
        const c = object(value);
        if (
          typeof c.candidateId !== 'string' ||
          !['pending', 'accepted', 'rejected'].includes(String(c.decision)) ||
          typeof c.reason !== 'string' ||
          (c.decision === 'accepted' && (!c.reason.trim() || typeof c.reviewedAt !== 'string'))
        )
          throw new Error('Neveljaven ročni pregled povezave Quarry.');
      }
    }
    if (journey.matching) {
      const matching = object(journey.matching);
      if (
        typeof matching.fingerprint !== 'string' ||
        typeof matching.model !== 'string' ||
        !Array.isArray(matching.proposals) ||
        matching.proposals.length > 2000 ||
        (matching.complete !== undefined && typeof matching.complete !== 'boolean')
      )
        throw new Error('Neveljavni shranjeni predlogi povezav.');
      for (const row of matching.proposals) {
        const p = object(row),
          item = object(p.item),
          entry = object(item.entry);
        for (const key of ['material', 'quantity', 'application']) {
          const record = object(item[key]);
          if (!uuid(record.id) || !digest(record.content_hash))
            throw new Error('Predlog nima točnih vhodnih revizij.');
        }
        if (
          !digest(p.contextHash) ||
          typeof p.noMatchReason !== 'string' ||
          typeof entry.source_item_id !== 'string' ||
          typeof object(entry.source_row).description !== 'string' ||
          !Array.isArray(p.candidates) ||
          p.candidates.length > 3
        )
          throw new Error('Neveljavna postavka predloga.');
        const result = aiResult(p.result);
        if (
          result.state !== 'completed_candidate' ||
          result.inference?.provider !== 'ollama' ||
          result.inference.actual_model !== matching.model ||
          !digest(result.source_hash)
        )
          throw new Error('Predlog nima lokalnega modela ali izvirnika.');
        for (const value of p.candidates) {
          const candidate = object(value),
            product = object(candidate.product);
          if (
            !uuid(product.id) ||
            !digest(product.content_hash) ||
            typeof product.name !== 'string' ||
            typeof candidate.reason !== 'string' ||
            typeof candidate.blocked !== 'boolean' ||
            !['llm', 'catalogue_check'].includes(String(candidate.origin)) ||
            !strings(candidate.warnings, 100) ||
            !strings(candidate.modelWarnings, 100)
          )
            throw new Error('Neveljaven kandidat povezave.');
        }
      }
    }
    if (journey.calculation) {
      const calc = object(journey.calculation);
      if (
        !uuid(calc.key) ||
        !uuid(calc.createKey) ||
        !strings(calc.reportSets, 100) ||
        !['prepare', 'calculate'].includes(String(calc.mode)) ||
        typeof calc.allowPartial !== 'boolean' ||
        typeof calc.allowConditional !== 'boolean'
      )
        throw new Error('Neveljavna sled izračuna.');
      const body = object(calc.createBody);
      if (!object(body.base_project_revision).id)
        throw new Error('Manjka projektni vhod izračuna.');
      validateContract('base', 'ScenarioCreateRequest', body);
      if (calc.scenario) {
        validateContract('base', 'ScenarioRevision', calc.scenario);
        if (object(calc.scenario).project_id !== project)
          throw new Error('Scenarij ne pripada projektu.');
      }
      if (calc.request) validateContract('base', 'CalculationRequest', calc.request);
    }
  }
  const hashes = new Set<string>();
  for (const value of v.documents) {
    const d = object(value);
    if (
      !digest(d.hash) ||
      d.id !== d.hash ||
      hashes.has(d.hash) ||
      typeof d.name !== 'string' ||
      typeof d.progress !== 'string' ||
      !['reading', 'ready', 'review', 'error'].includes(String(d.phase)) ||
      !strings(d.issues) ||
      !Array.isArray(d.drafts) ||
      d.drafts.length > 1000
    )
      throw new Error('Neveljaven dokument v shranjenem pregledu.');
    hashes.add(d.hash);
    for (const key of ['artifact', 'original'])
      if (d[key] !== undefined && workbenchArtifact(d[key]).content_hash !== d.hash)
        throw new Error('Izvirnik dokumenta se ne ujema.');
    for (const item of d.drafts) {
      const draft = object(item),
        p = object(draft.proposal),
        fields = object(p.fields),
        locator = object(p.locator);
      if (
        workbenchArtifact(draft.artifact).content_hash !== d.hash ||
        !Object.values(fields).every((x) => typeof x === 'string') ||
        typeof p.rawValue !== 'string' ||
        typeof p.methodLabel !== 'string' ||
        !strings(p.warnings) ||
        locator.kind !== 'pdf' ||
        !Number.isSafeInteger(locator.page_index) ||
        Number(locator.page_index) < 0
      )
        throw new Error('Neveljaven predlog v shranjenem pregledu.');
    }
  }
  let cells = 0;
  for (const value of v.schedules) {
    const s = object(value);
    if (
      !hashes.has(String(s.hash)) ||
      s.id !== s.hash ||
      typeof s.name !== 'string' ||
      !Array.isArray(s.sheets) ||
      s.sheets.length > 50 ||
      !strings(s.enabled, 50)
    )
      throw new Error('Neveljaven shranjeni popis.');
    const names = new Set<string>();
    for (const value of s.sheets) {
      const sheet = object(value);
      if (
        typeof sheet.name !== 'string' ||
        names.has(sheet.name) ||
        !Array.isArray(sheet.rows) ||
        sheet.rows.length > 5000
      )
        throw new Error('Neveljaven list popisa.');
      names.add(sheet.name);
      for (const row of sheet.rows) {
        if (!Array.isArray(row) || row.length > 101 || (cells += row.length) > 500000)
          throw new Error('Popis presega omejitev celic.');
        for (const value of row) {
          const c = object(value);
          if (
            !(
              c.value === null ||
              typeof c.value === 'string' ||
              typeof c.value === 'boolean' ||
              (typeof c.value === 'number' && Number.isFinite(c.value))
            ) ||
            (c.formula !== undefined && typeof c.formula !== 'string')
          )
            throw new Error('Neveljavna celica popisa.');
        }
      }
    }
    if (!s.enabled.every((n) => names.has(n))) throw new Error('Izbrani list ne obstaja.');
    for (const [name, value] of Object.entries(object(s.mappings))) {
      const m = object(value);
      if (
        !names.has(name) ||
        !['header', 'description', 'quantity', 'unit', 'code'].every(
          (k) =>
            Number.isSafeInteger(m[k]) &&
            Number(m[k]) >= 0 &&
            Number(m[k]) <= (k === 'header' ? 99 : 100),
        ) ||
        !Array.isArray(m.quantityColumns) ||
        !m.quantityColumns.every((c) => Number.isSafeInteger(c) && c >= 0 && c <= 100)
      )
        throw new Error('Neveljavna preslikava stolpcev.');
    }
  }
  return v as WorkbenchState;
}
export function stateArtifacts(state: WorkbenchState): WorkbenchArtifact[] {
  return [
    ...new Map(
      [
        ...state.documents.flatMap((d) =>
          [d.original, d.artifact].filter((a): a is WorkbenchArtifact => !!a),
        ),
        ...(state.journey?.quarryStudy ? [state.journey.quarryStudy.source] : []),
        ...(state.journey?.organizerPackage ? [state.journey.organizerPackage.source] : []),
        ...(state.journey?.organizerStatics?.result ? [state.journey.organizerStatics.result] : []),
      ].map((a) => [a.artifact_id, a]),
    ).values(),
  ];
}
/** Sequential CAS writes. Retrying a lost response reuses the exact intent/key;
 * a newer tab's revision is never silently adopted and overwritten. */
export class WorkbenchPersistence {
  head: WorkbenchHead;
  private pending?: {
    raw: string;
    uploadKey: string;
    saveKey: string;
    artifact?: WorkbenchArtifact;
    previous: { id: string; content_hash: string } | null;
  };
  constructor(
    private api: ApiClient,
    private project: string,
    head: WorkbenchHead,
  ) {
    this.head = head;
  }
  async save(raw: string, signal: AbortSignal): Promise<string> {
    const state = readWorkbenchState(raw, this.project);
    this.pending ??= {
      raw,
      uploadKey: crypto.randomUUID(),
      saveKey: crypto.randomUUID(),
      previous:
        this.head.id && this.head.content_hash
          ? { id: this.head.id, content_hash: this.head.content_hash }
          : null,
    };
    const p = this.pending;
    const snapshot = p.raw === raw ? state : readWorkbenchState(p.raw, this.project);
    p.artifact ??= await this.api.uploadWorkbenchSource(
      this.project,
      new Blob([p.raw], { type: WORKBENCH_STATE_MEDIA }),
      p.uploadKey,
      signal,
    );
    this.head = await this.api.saveWorkbenchState(
      this.project,
      {
        previous: p.previous,
        state_artifact: p.artifact,
        artifacts: [...stateArtifacts(snapshot), p.artifact],
      },
      p.saveKey,
      signal,
    );
    this.pending = undefined;
    return p.raw;
  }
}
