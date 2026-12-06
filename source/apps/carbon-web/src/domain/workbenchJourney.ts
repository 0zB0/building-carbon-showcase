import type { Base } from '@building-carbon/contracts';
import type { MatchProposal } from './epdMatching';
import type { QuarryStudyDraft } from './quarryStudy';
import type { AssemblyScenario } from './organizerAssemblies';
import type { OrganizerAssessment } from './organizerAssessment';
import type { AssessmentOrigin, OrganizerCalculationLink } from './organizerCalculation';
import type { BuildingEnergyState } from './buildingEnergy';
import type { ModelScenario } from './modelScenarios';
import type { WorkbenchArtifact } from './workbenchPersistence';
import type { DemoStaticsRecord } from './demoStatics';

export type MatchingDraft = {
  fingerprint: string;
  model: string;
  proposals: MatchProposal[];
  complete?: boolean;
};
export type WorkbenchStep =
  'documents' | 'review' | 'scope' | 'matching' | 'calculation' | 'comparison' | 'report';
export type WorkbenchJourney = {
  step: WorkbenchStep;
  matching?: MatchingDraft | null;
  scenarioId?: string;
  quarryStudy?: QuarryStudyDraft;
  organizerPackage?: { source: WorkbenchArtifact };
  organizerScenario?: ModelScenario;
  organizerAssemblies?: AssemblyScenario;
  organizerAssessment?: OrganizerAssessment;
  organizerCalculation?: OrganizerCalculationLink;
  assessmentOrigin?: AssessmentOrigin;
  buildingEnergy?: BuildingEnergyState;
  organizerStatics?: DemoStaticsRecord;
  modelScenario?: ModelScenario;
  calculation?: {
    mode: 'prepare' | 'calculate';
    key: string;
    createKey: string;
    createBody: Base.ScenarioCreateRequest;
    reportSets: string[];
    allowPartial: boolean;
    allowConditional: boolean;
    scenario?: Base.ScenarioRevision;
    request?: Base.CalculationRequest;
    jobId?: string;
    resultId?: string;
  };
};
export const workbenchSteps: { id: WorkbenchStep; label: string }[] = [
  { id: 'documents', label: 'Dokumenti' },
  { id: 'review', label: 'Skupni pregled' },
  { id: 'scope', label: 'Obseg' },
  { id: 'matching', label: 'Povezave' },
  { id: 'calculation', label: 'Izračun' },
  { id: 'comparison', label: 'Primerjava' },
  { id: 'report', label: 'Poročilo' },
];
