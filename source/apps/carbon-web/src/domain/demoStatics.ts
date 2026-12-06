import { canonicalJson, sha256 } from './canonical';
import type { WorkbenchJourney } from './workbenchJourney';
import type { WorkbenchArtifact } from './workbenchPersistence';

// Existing opaque workbench artifact storage; this is deliberately separate
// from accepted canonical calculation results and professional verification.
export const DEMO_STATICS_MEDIA = 'application/vnd.building-carbon.workbench+json';
export const DEMO_SOURCE_A = '5f45aed30452e5466e25e01956ddb64d32052f7be76632c331900475eb6da408';
export type DemoSettings = { meshMm: string; floorKPa: string; roofKPa: string; lateralKN: string };
export const defaultDemoSettings: DemoSettings = {
  meshMm: '650',
  floorKPa: '2',
  roofKPa: '1',
  lateralKN: '50',
};
export type DemoStaticsRecord = {
  version: 1;
  packageHash: string;
  sourceHash: string;
  scenarioHash: string;
  settings: DemoSettings;
  jobId: string;
  inputHash: string;
  result?: WorkbenchArtifact;
};
export type DemoJob = {
  jobId: string;
  inputHash: string;
  sourceHash: string;
  scenarioHash: string;
  status: 'queued' | 'running' | 'completed' | 'failed';
  stage: string;
  error?: string;
};
export type DemoResult = {
  algorithm: 'building-carbon.demo-statics/1';
  mode: 'demonstration_only';
  capacityVerified: false;
  inputHash: string;
  sourceHash: string;
  solver: string;
  nodes: number;
  elements: number;
  components: number;
  maxDisplacementMm: number;
  strainEnergyNmm: number;
  appliedForceKN: number[];
  reactionForceKN: number[];
  appliedMomentKNm: number[];
  reactionMomentKNm: number[];
  forceBalanceRelative: number;
  momentBalanceRelative: number;
  meshMm: number;
  assumptions: string[];
  sectionMethod: string;
  members: {
    guid: string;
    tag: string;
    material: string;
    maxDisplacementMm: number;
    sectionZMm: number;
    sectionAxis?: 0 | 2;
    sectionAreaM2: number;
    sectionForceKN: number[];
    sectionMomentKNm: number[];
  }[];
};
const hash = (v: unknown): v is string => typeof v === 'string' && /^[a-f0-9]{64}$/u.test(v);
export function validateDemoSettings(v: DemoSettings) {
  if (!v || Object.keys(v).sort().join(',') !== 'floorKPa,lateralKN,meshMm,roofKPa')
    throw new Error('Neveljavne demo predpostavke.');
  for (const [key, low, high] of [
    ['meshMm', 250, 1000],
    ['floorKPa', 0, 20],
    ['roofKPa', 0, 20],
    ['lateralKN', 0, 1000],
  ] as const) {
    const value = v[key];
    if (
      typeof value !== 'string' ||
      value.length > 60 ||
      !/^(?:0|[1-9]\d*)(?:\.\d+)?$/u.test(value) ||
      !Number.isFinite(Number(value)) ||
      Number(value) < low ||
      Number(value) > high
    )
      throw new Error('Demo vrednost je zunaj dovoljenega območja.');
  }
}
export function validateDemoRecord(v: DemoStaticsRecord) {
  if (
    !v ||
    v.version !== 1 ||
    ![v.packageHash, v.scenarioHash, v.inputHash, v.jobId].every(hash) ||
    v.sourceHash !== DEMO_SOURCE_A ||
    v.jobId !== v.inputHash ||
    Object.keys(v).some(
      (k) =>
        ![
          'version',
          'packageHash',
          'sourceHash',
          'scenarioHash',
          'settings',
          'jobId',
          'inputHash',
          'result',
        ].includes(k),
    )
  )
    throw new Error('Neveljaven zapis demo statike.');
  validateDemoSettings(v.settings);
  if (v.result && v.result.media_type !== DEMO_STATICS_MEDIA)
    throw new Error('Neveljaven izvor demo rezultata.');
}
export async function demoScenarioHash(
  packageHash: string,
  sourceHash: string,
  journey: WorkbenchJourney,
) {
  return sha256(
    canonicalJson({
      packageHash,
      sourceHash,
      assemblies: journey.organizerAssemblies ?? null,
      legacy: journey.organizerScenario ?? null,
    }),
  );
}
export function readDemoJob(value: unknown): DemoJob {
  const v = value as DemoJob;
  if (
    !v ||
    ![v.jobId, v.inputHash, v.sourceHash, v.scenarioHash].every(hash) ||
    v.inputHash !== v.jobId ||
    v.sourceHash !== DEMO_SOURCE_A ||
    !['queued', 'running', 'completed', 'failed'].includes(v.status) ||
    typeof v.stage !== 'string' ||
    (v.error !== undefined && typeof v.error !== 'string')
  )
    throw new Error('Neveljavno stanje demo računa.');
  return v;
}
export function readDemoResult(raw: string, record: DemoStaticsRecord): DemoResult {
  if (raw.length > 3 * 1024 * 1024) throw new Error('Demo rezultat presega omejitev.');
  const v = JSON.parse(raw) as DemoResult;
  const finite = (x: unknown): x is number => typeof x === 'number' && Number.isFinite(x);
  const vector = (x: unknown) => Array.isArray(x) && x.length === 3 && x.every(finite);
  if (
    !v ||
    v.algorithm !== 'building-carbon.demo-statics/1' ||
    v.mode !== 'demonstration_only' ||
    v.capacityVerified !== false ||
    v.inputHash !== record.inputHash ||
    v.sourceHash !== record.sourceHash ||
    typeof v.solver !== 'string' ||
    typeof v.sectionMethod !== 'string' ||
    !Array.isArray(v.assumptions) ||
    !v.assumptions.every((x) => typeof x === 'string') ||
    ![v.nodes, v.elements].every((x) => Number.isSafeInteger(x) && x > 0) ||
    v.components !== 1 ||
    ![
      v.maxDisplacementMm,
      v.strainEnergyNmm,
      v.forceBalanceRelative,
      v.momentBalanceRelative,
      v.meshMm,
    ].every(finite) ||
    v.maxDisplacementMm < 0 ||
    v.strainEnergyNmm <= 0 ||
    v.forceBalanceRelative < 0 ||
    v.forceBalanceRelative >= 1e-4 ||
    v.momentBalanceRelative < 0 ||
    v.momentBalanceRelative >= 1e-4 ||
    ![v.appliedForceKN, v.reactionForceKN, v.appliedMomentKNm, v.reactionMomentKNm].every(vector) ||
    !Array.isArray(v.members) ||
    v.members.length !== 21 ||
    new Set(v.members.map((m) => m.guid)).size !== 21 ||
    v.members.some(
      (m) =>
        typeof m.guid !== 'string' ||
        typeof m.tag !== 'string' ||
        typeof m.material !== 'string' ||
        ![m.maxDisplacementMm, m.sectionZMm, m.sectionAreaM2].every(finite) ||
        m.maxDisplacementMm < 0 ||
        m.sectionAreaM2 <= 0 ||
        (m.sectionAxis !== undefined && m.sectionAxis !== 0 && m.sectionAxis !== 2) ||
        !vector(m.sectionForceKN) ||
        !vector(m.sectionMomentKNm),
    )
  )
    throw new Error('Demo rezultat nima veljavnih vhodov ali preverjenega ravnotežja.');
  return v;
}
