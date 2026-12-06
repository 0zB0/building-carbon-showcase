import type { EpdProposal } from './epdProposal';
import { workbenchArtifact } from './workbenchPersistence';
import type { WorkbenchArtifact } from './workbenchPersistence';
export type WorkbenchJob = {
  id: string;
  state: 'queued' | 'running' | 'succeeded' | 'failed' | 'cancelled';
  artifact: WorkbenchArtifact;
  result_artifact?: WorkbenchArtifact;
  stage: string;
  completed: number;
  total: number;
  error_code: string;
};
export type WorkbenchJobs = { project_id: string; available: boolean; jobs: WorkbenchJob[] };
const object = (x: unknown) => {
  if (!x || typeof x !== 'object' || Array.isArray(x))
    throw new Error('Neveljaven odgovor obdelave.');
  return x as Record<string, unknown>;
};
export function workbenchJobs(value: unknown, project: string): WorkbenchJobs {
  const v = object(value);
  if (
    v.project_id !== project ||
    typeof v.available !== 'boolean' ||
    !Array.isArray(v.jobs) ||
    v.jobs.length > 100
  )
    throw new Error('Obdelava ne pripada projektu.');
  const jobs = v.jobs.map((x) => {
    const j = object(x);
    if (
      typeof j.id !== 'string' ||
      !/^[a-f0-9-]{36}$/u.test(j.id) ||
      !['queued', 'running', 'succeeded', 'failed', 'cancelled'].includes(String(j.state)) ||
      typeof j.stage !== 'string' ||
      typeof j.error_code !== 'string' ||
      !Number.isSafeInteger(j.completed) ||
      !Number.isSafeInteger(j.total) ||
      Number(j.completed) < 0 ||
      Number(j.total) < Number(j.completed)
    )
      throw new Error('Neveljavno opravilo obdelave.');
    const artifact = workbenchArtifact(j.artifact),
      result_artifact = j.result_artifact ? workbenchArtifact(j.result_artifact) : undefined;
    if (
      artifact.media_type !== 'application/pdf' ||
      (j.state === 'succeeded' &&
        result_artifact?.media_type !== 'application/vnd.building-carbon.workbench-result+json')
    )
      throw new Error('Neveljaven izvirnik ali rezultat opravila.');
    return { ...j, artifact, result_artifact } as WorkbenchJob;
  });
  return { project_id: project, available: v.available, jobs };
}
export function workbenchJobResult(raw: string, job: WorkbenchJob) {
  const v = object(JSON.parse(raw));
  if (
    v.version !== 1 ||
    v.job_id !== job.id ||
    v.source_hash !== job.artifact.content_hash ||
    v.source_artifact_id !== job.artifact.artifact_id ||
    v.candidate_only !== true ||
    v.cloud_calls !== 0 ||
    !Array.isArray(v.proposals) ||
    v.proposals.length > 1000 ||
    !Array.isArray(v.issues) ||
    !v.issues.every((x) => typeof x === 'string') ||
    !Number.isSafeInteger(v.pageCount) ||
    Number(v.pageCount) < 1 ||
    Number(v.pageCount) > 40 ||
    !Number.isSafeInteger(v.tableCount) ||
    Number(v.tableCount) < 0 ||
    Number(v.tableCount) > 80
  )
    throw new Error('Rezultat ne ustreza izvirniku in opravilu.');
  for (const value of v.proposals) {
    const p = object(value),
      fields = object(p.fields),
      locator = object(p.locator);
    if (
      !Object.values(fields).every((x) => typeof x === 'string') ||
      typeof p.rawValue !== 'string' ||
      typeof p.methodLabel !== 'string' ||
      !Array.isArray(p.warnings) ||
      !p.warnings.every((x) => typeof x === 'string') ||
      locator.kind !== 'pdf' ||
      !Number.isSafeInteger(locator.page_index) ||
      Number(locator.page_index) < 0 ||
      Number(locator.page_index) >= Number(v.pageCount)
    )
      throw new Error('Neveljaven predlog obdelave.');
  }
  return v as unknown as {
    proposals: EpdProposal[];
    issues: string[];
    pageCount: number;
    tableCount: number;
  };
}
export function jobProgress(job: WorkbenchJob) {
  if (job.state === 'queued') return 'Dokument čaka na lokalno obdelavo.';
  const stage =
    job.stage === 'layout'
      ? 'Zaznavam tabele'
      : job.stage === 'ocr'
        ? 'Berem tabele'
        : job.stage === 'checking'
          ? 'Preverjam izvorne celice'
          : 'Obdelujem dokument';
  return `${stage}${job.total ? `: stran ${Math.min(job.completed + 1, job.total)}/${job.total}` : ''}. Obdelava se nadaljuje tudi po zaprtju zavihka.`;
}
