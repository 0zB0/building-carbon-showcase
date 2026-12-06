import type { Base } from '@building-carbon/contracts';
import type { ApiClient } from '../api/client';
import { validateContract } from '../api/client';
import { canonicalJson, hashRecord } from './canonical';
import { ref } from './inventory';
import { prepareOrganizerAssessment, validateOrganizerAssessment } from './organizerAssessment';
import type { OrganizerAssessment } from './organizerAssessment';
import type { OrganizerPackage } from './organizerPackage';
import type { WorkbenchState } from './workbenchPersistence';
import { readWorkbenchState, WorkbenchPersistence } from './workbenchPersistence';
import { detectScheduleMapping } from './workbenchSchedule';
import type { ScheduleSheet } from './workbenchSchedule';

export type AssessmentOrigin = {
  sourceProjectId: string;
  sourceHash: string;
  variantId: string;
  signature: string;
  assessment: OrganizerAssessment;
  modules: Base.ModuleRef[];
};
export type OrganizerCalculationLink = {
  version: 1;
  signature: string;
  sourceHash: string;
  variantId: string;
  assessment: OrganizerAssessment;
  body: Base.ProjectCreate;
  modules: Base.ModuleRef[];
  createKey: string;
  uploadKeys: [string, string];
  project?: Base.Project;
  initialized?: boolean;
};
const uuid = (value: unknown) =>
  typeof value === 'string' && /^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$/u.test(value);
const hash = (value: unknown) => typeof value === 'string' && /^[a-f0-9]{64}$/u.test(value);

export function validateAssessmentOrigin(value: unknown): asserts value is AssessmentOrigin {
  const origin = value as AssessmentOrigin;
  if (
    !origin ||
    !uuid(origin.sourceProjectId) ||
    !hash(origin.sourceHash) ||
    !hash(origin.signature) ||
    typeof origin.variantId !== 'string' ||
    !origin.variantId ||
    !Array.isArray(origin.modules) ||
    !origin.modules.length
  )
    throw new Error('Neveljaven izvor izračunskega projekta.');
  validateOrganizerAssessment(origin.assessment);
  if (origin.assessment.sourceHash !== origin.sourceHash)
    throw new Error('Izračunski kontekst nima istega izvora.');
  for (const module of origin.modules) validateContract('base', 'ModuleRef', module);
}

export function validateOrganizerCalculation(
  value: unknown,
): asserts value is OrganizerCalculationLink {
  const link = value as OrganizerCalculationLink;
  if (
    !link ||
    link.version !== 1 ||
    !hash(link.signature) ||
    !hash(link.sourceHash) ||
    typeof link.variantId !== 'string' ||
    !link.variantId ||
    !uuid(link.createKey) ||
    !Array.isArray(link.uploadKeys) ||
    link.uploadKeys.length !== 2 ||
    !link.uploadKeys.every(uuid) ||
    !Array.isArray(link.modules) ||
    !link.modules.length ||
    (link.initialized !== undefined && typeof link.initialized !== 'boolean') ||
    (link.initialized && !link.project)
  )
    throw new Error('Neveljavna povezava z izračunskim projektom.');
  validateContract('base', 'ProjectCreate', link.body);
  validateOrganizerAssessment(link.assessment);
  if (link.assessment.sourceHash !== link.sourceHash)
    throw new Error('Izračunski kontekst nima istega izvora.');
  for (const module of link.modules) validateContract('base', 'ModuleRef', module);
  if (link.project) {
    validateContract('base', 'Project', link.project);
    if (
      Object.entries(link.body).some(
        ([key, entry]) =>
          canonicalJson(entry) !== canonicalJson(link.project![key as keyof Base.Project]),
      )
    )
      throw new Error('Izračunski projekt ne uporablja shranjenega konteksta.');
  }
}

export async function prepareOrganizerCalculation(
  data: OrganizerPackage,
  assessment: OrganizerAssessment,
  sourceProject: Base.Project,
  profile: Base.MethodologyProfileRevision,
  variantId: string,
  country: string,
): Promise<OrganizerCalculationLink> {
  validateContract('base', 'MethodologyProfileRevision', profile);
  const draft = prepareOrganizerAssessment(assessment.sourceHash, assessment.fields);
  const variant = data.variants.find((candidate) => candidate.id === variantId);
  if (
    !variant ||
    data.projectId !== sourceProject.project_id ||
    profile.workspace_id !== sourceProject.workspace_id ||
    Object.values(draft.fields).some((value) => !value) ||
    !/^[A-Z]{2}$/u.test(country)
  )
    throw new Error('Izpolni kontekst, državo, metodološki profil in izberi eno izvorno varianto.');
  const available = [...profile.required_modules, ...profile.optional_modules];
  const wanted = [
    'A1-A3',
    'A4',
    'A5',
    'B1',
    'B2',
    'B3',
    'B4',
    'B5',
    'B6',
    'B7',
    'C1',
    'C2',
    'C3',
    'C4',
  ];
  const modules = wanted.flatMap((id) => {
    if (id === 'A1-A3' && !available.some((module) => module.module_id === id))
      return available.filter((module) => ['A1', 'A2', 'A3'].includes(module.module_id));
    return available.filter((module) => module.module_id === id);
  });
  if (
    wanted.slice(1).some((id) => !modules.some((module) => module.module_id === id)) ||
    (!modules.some((module) => module.module_id === 'A1-A3') &&
      !['A1', 'A2', 'A3'].every((id) => modules.some((module) => module.module_id === id)))
  )
    throw new Error('Izbrani profil ne podpira celotnega obsega A–C z energijo in vodo.');
  const body: Base.ProjectCreate = {
    name: `${sourceProject.name} · ${variant.name} · življenjski cikel`.slice(0, 200),
    assessment_purpose: draft.fields.methodology,
    location: { country, label: draft.fields.location },
    functional_equivalent: draft.fields.functionalEquivalence,
    assessment_start_year: Number(draft.fields.startYear),
    assessment_stage: sourceProject.assessment_stage,
    reference_period: {
      value: draft.fields.referencePeriod.replace(/(\.[0-9]*?)0+$/u, '$1').replace(/\.$/u, ''),
      unit: profile.reference_period.unit,
    },
    methodology_profile_revision_id: profile.id,
  };
  validateContract('base', 'ProjectCreate', body);
  const signature = (
    await hashRecord({ assessment: draft, variantId, body, modules, profile: ref(profile) })
  ).content_hash;
  return {
    version: 1,
    signature,
    sourceHash: draft.sourceHash,
    variantId,
    assessment: draft,
    body,
    modules,
    createKey: crypto.randomUUID(),
    uploadKeys: [crypto.randomUUID(), crypto.randomUUID()],
  };
}

/** Uses existing native project/import/calculation workflows. No factor, quantity,
 * review or numeric result is inferred from prose or copied from another variant. */
export async function connectOrganizerCalculation(
  api: ApiClient,
  data: OrganizerPackage,
  assessment: OrganizerAssessment,
  initial: OrganizerCalculationLink,
  persist: (checkpoint: OrganizerCalculationLink) => Promise<void>,
  readSchedule: (bytes: ArrayBuffer, signal: AbortSignal) => Promise<ScheduleSheet[]>,
  signal: AbortSignal,
): Promise<OrganizerCalculationLink> {
  validateOrganizerCalculation(initial);
  if (canonicalJson(assessment) !== canonicalJson(initial.assessment))
    throw new Error('Izračunski kontekst nima istega izvora.');
  const variant = data.variants.find((candidate) => candidate.id === initial.variantId);
  if (!variant) throw new Error('Izvorna varianta ni več dostopna.');
  let link = structuredClone(initial);
  if (!link.project) {
    const created = (
      await api.call('createProject', { body: link.body, idempotencyKey: link.createKey, signal })
    ).data;
    if ((await hashRecord(created)).content_hash !== created.content_hash)
      throw new Error('Izračunski projekt nima pravilne vsebine.');
    link.project = created;
    validateOrganizerCalculation(link);
    await persist(link);
  }
  const project = link.project!;
  if (project.project_id === data.projectId)
    throw new Error('Izračunski projekt mora biti ločen od izvirnikov.');
  const head = await api.getWorkbenchState(project.project_id, signal);
  if (head.state_artifact) {
    const raw = await (
      await api.artifact(head.state_artifact.artifact_id, head.state_artifact.content_hash, {
        signal,
      })
    ).text();
    const stored = readWorkbenchState(raw, project.project_id);
    if (
      stored.journey?.assessmentOrigin?.signature !== link.signature ||
      stored.journey.assessmentOrigin.sourceProjectId !== data.projectId
    )
      throw new Error('Ciljni projekt že vsebuje drug pregled. Obstoječi podatki so ohranjeni.');
  } else {
    const documents: WorkbenchState['documents'] = [];
    let sheets: ScheduleSheet[] = [];
    for (const [index, entry] of [
      { name: variant.ifcName, source: variant.ifc },
      { name: variant.workbookName, source: variant.workbook },
    ].entries()) {
      const blob = await api.artifact(entry.source.artifact_id, entry.source.content_hash, {
        signal,
        maxBytes: 16 * 1024 * 1024,
      });
      const original = await api.uploadWorkbenchSource(
        project.project_id,
        new Blob([blob], { type: entry.source.media_type }),
        link.uploadKeys[index],
        signal,
      );
      if (original.content_hash !== entry.source.content_hash)
        throw new Error('Preneseni izvirnik nima iste vsebine.');
      documents.push({
        id: original.content_hash,
        hash: original.content_hash,
        name: entry.name,
        original,
        phase: 'review',
        progress: 'Izvirnik je prenesen. Preglej pred uporabo v izračunu.',
        issues: [],
        drafts: [],
      });
      if (index === 1) sheets = await readSchedule(await blob.arrayBuffer(), signal);
    }
    const workbook = documents[1];
    const mappings = Object.fromEntries(
      sheets.flatMap((sheet) => {
        const mapping = detectScheduleMapping(sheet);
        return mapping ? [[sheet.name, mapping]] : [];
      }),
    );
    if (!Object.keys(mappings).length) throw new Error('Stolpci izvornega popisa niso prepoznani.');
    const state: WorkbenchState = {
      version: 1,
      projectId: project.project_id,
      documents,
      schedules: [
        {
          id: workbook.id,
          hash: workbook.hash,
          name: workbook.name,
          sheets,
          mappings,
          enabled: Object.keys(mappings),
        },
      ],
      selectedLines: [],
      mappingAck: false,
      requirementsId: '',
      scope: '',
      scopeAck: false,
      publishCheckpoint: {
        createKey: crypto.randomUUID(),
        prepareKey: crypto.randomUUID(),
        commitKey: crypto.randomUUID(),
      },
      journey: {
        step: 'documents',
        assessmentOrigin: {
          sourceProjectId: data.projectId,
          sourceHash: assessment.sourceHash,
          variantId: link.variantId,
          signature: link.signature,
          assessment,
          modules: link.modules,
        },
      },
    };
    await new WorkbenchPersistence(api, project.project_id, head).save(
      JSON.stringify(state),
      signal,
    );
  }
  link = { ...link, initialized: true };
  await persist(link);
  return link;
}
