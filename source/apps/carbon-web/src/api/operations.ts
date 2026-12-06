// Generated from frozen OpenAPI and implemented additive runtime UI routes. Do not edit.
import type { Base, WholeLife, Quantity, Ui, WholeLifeRt, PolicyRt, EpdRt, EpdSetRt, IfcRt, InventoryRt, SourceRt, PhysicalRt, EnergyRt, PvNumericRt, MaintenanceRt, AverageRt, AverageV2Rt, WaterCycleRt, ReviewBatchRt } from '@building-carbon/contracts';
export interface Operations {
  getCapabilities: { body: never; response: Base.Capabilities; path: {  }; query: {  } };
  listProjects: { body: never; response: Base.ProjectPage; path: {  }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "status"?: string | number | boolean } };
  createProject: { body: Base.ProjectCreate; response: Base.Project; path: {  }; query: {  } };
  getProject: { body: never; response: Base.Project; path: { "id": string }; query: {  } };
  patchProject: { body: Base.ProjectPatch; response: Base.Project; path: { "id": string }; query: {  } };
  prepareImport: { body: Base.ImportRequest | Base.ImportMultipartRequest; response: Base.AsyncOperation; path: { "id": string }; query: {  } };
  getImportPreview: { body: never; response: Base.ImportPreview; path: { "id": string }; query: {  } };
  commitImport: { body: Base.CommitRequest; response: Base.AsyncOperation; path: { "id": string }; query: {  } };
  reviewEvidence: { body: Base.ReviewRequest; response: Base.ReviewDecision; path: { "id": string }; query: {  } };
  prepareMappingPreview: { body: Base.MappingPreviewRequest; response: Base.AsyncOperation; path: { "id": string }; query: {  } };
  commitMappingPreview: { body: Base.MappingCommitRequest; response: Base.AsyncOperation; path: { "id": string }; query: {  } };
  listScenarioRevisions: { body: never; response: Base.ScenarioPage; path: { "id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "scenario_id"?: string | number | boolean } };
  createScenarioRevision: { body: Base.ScenarioCreateRequest; response: Base.ScenarioCreationResult; path: { "id": string }; query: {  } };
  enqueueCalculation: { body: Base.CalculationRequest; response: Base.AsyncOperation; path: { "id": string }; query: {  } };
  getCalculationSnapshot: { body: never; response: Base.CalculationSnapshot; path: { "id": string }; query: {  } };
  listCalculationLines: { body: never; response: Base.CalculationLinePage; path: { "id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "report_set_id"?: string | number | boolean; "scope_id"?: string | number | boolean; "module_id"?: string | number | boolean } };
  compareSnapshots: { body: Base.ComparisonRequest; response: Base.Comparison; path: {  }; query: {  } };
  enqueueReport: { body: Base.ReportRequest; response: Base.AsyncOperation; path: { "id": string }; query: {  } };
  getJob: { body: never; response: Base.Job; path: { "id": string }; query: {  } };
  streamJobEvents: { body: never; response: Blob; path: { "id": string }; query: {  } };
  cancelJob: { body: Base.CancelRequest; response: Base.CancellationAccepted; path: { "id": string }; query: {  } };
  listMethodologyProfiles: { body: never; response: Base.ProfilePage; path: {  }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "status"?: string | number | boolean; "jurisdiction"?: string | number | boolean; "purpose"?: string | number | boolean } };
  getProjectResource: { body: never; response: Base.RevisionedResource; path: { "id": string; "resource_type": string }; query: { "revision_id"?: string | number | boolean } };
  putProjectResource: { body: Base.ResourceWriteRequest; response: Base.RevisionedResource; path: { "id": string; "resource_type": string }; query: {  } };
  previewScenarioChange: { body: Base.ChangePreviewRequest; response: Base.ChangePreview; path: { "id": string }; query: {  } };
  getArtifactContent: { body: never; response: Blob; path: { "id": string }; query: {  } };
  transitionAssessmentRevision: { body: Base.AssessmentTransitionRequest; response: Base.AssessmentState; path: { "id": string }; query: {  } };
  transitionReport: { body: Base.ReportTransitionRequest; response: Base.PublishedReport; path: { "id": string }; query: {  } };
  getDatasetManifest: { body: never; response: Base.DatasetManifest; path: { "id": string }; query: {  } };
  listDatasetRecords: { body: never; response: Base.DatasetRecordsPage; path: { "id": string }; query: { "kind": string | number | boolean; "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  getAssessmentRevision: { body: never; response: Base.AssessmentRevisionView; path: { "id": string }; query: {  } };
  getReport: { body: never; response: Base.PublishedReport; path: { "id": string }; query: {  } };
  getWholeLifeInputCapabilities: { body: never; response: WholeLife.Capabilities; path: {  }; query: {  } };
  getWholeLifeResourceSlot: { body: never; response: WholeLife.ResourceSlot; path: { "project_id": string; "resource_type": string }; query: {  } };
  putWholeLifeResource: { body: WholeLife.ResourceWriteRequest; response: WholeLife.ExtensionResourceRevision; path: { "project_id": string; "resource_type": string }; query: {  } };
  getWholeLifeResourceRevision: { body: never; response: WholeLife.ExtensionResourceRevision; path: { "id": string }; query: {  } };
  getWholeLifePolicy: { body: never; response: WholeLife.ExtensionPolicy; path: { "id": string }; query: {  } };
  previewWholeLifeInputChanges: { body: WholeLife.ExtensionChangePreviewRequest; response: WholeLife.ExtensionChangePreview; path: { "project_id": string }; query: {  } };
  getWholeLifeChangePreview: { body: never; response: WholeLife.ExtensionChangePreview; path: { "id": string }; query: {  } };
  commitWholeLifeInputChanges: { body: WholeLife.ExtensionCommitRequest; response: WholeLife.ExtensionScenarioRevision; path: { "id": string }; query: {  } };
  getWholeLifeScenarioRevision: { body: never; response: WholeLife.ExtensionScenarioRevision; path: { "id": string }; query: {  } };
  freezeWholeLifeInputs: { body: WholeLife.FreezeRequest; response: WholeLife.ExtensionInputBundle; path: { "id": string }; query: {  } };
  getWholeLifeInputBundle: { body: never; response: WholeLife.ExtensionInputBundle; path: { "id": string }; query: {  } };
  prepareWholeLifeImport: { body: WholeLife.ExtensionImportMultipart; response: WholeLife.ExtensionJob; path: { "project_id": string }; query: {  } };
  listWholeLifeProjectImports: { body: never; response: WholeLife.HistoryPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "namespace"?: string | number | boolean; "state"?: string | number | boolean; "scenario_revision_id"?: string | number | boolean; "created_since"?: string | number | boolean } };
  getWholeLifeImportPreview: { body: never; response: WholeLife.ExtensionImportPreview; path: { "id": string }; query: {  } };
  commitWholeLifeImport: { body: WholeLife.ImportCommitRequest; response: WholeLife.ExtensionResourceRevision; path: { "id": string }; query: {  } };
  submitWholeLifeCalculation: { body: WholeLife.ExtendedCalculationRequest; response: WholeLife.ExtensionJob; path: { "id": string }; query: {  } };
  getWholeLifeJob: { body: never; response: WholeLife.ExtensionJob; path: { "id": string }; query: {  } };
  cancelWholeLifeJob: { body: never; response: WholeLife.ExtensionJob; path: { "id": string }; query: {  } };
  getWholeLifeCalculation: { body: never; response: WholeLife.ExtendedCalculationSnapshot; path: { "id": string }; query: {  } };
  getWholeLifeCalculationLines: { body: never; response: WholeLife.ExtendedLinePage; path: { "id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "result_hash": string | number | boolean; "report_set_id"?: string | number | boolean } };
  compareWholeLifeCalculations: { body: WholeLife.ExtendedComparisonRequest; response: WholeLife.ExtendedComparison; path: {  }; query: {  } };
  getWholeLifeComparison: { body: never; response: WholeLife.ExtendedComparison; path: { "id": string }; query: {  } };
  getWholeLifeAssessmentRevision: { body: never; response: WholeLife.ExtendedAssessmentView; path: { "id": string }; query: {  } };
  transitionWholeLifeAssessment: { body: WholeLife.ExtendedAssessmentTransitionRequest; response: WholeLife.ExtendedAssessmentView; path: { "id": string }; query: {  } };
  generateWholeLifeReport: { body: WholeLife.ExtendedReportRequest; response: WholeLife.ExtensionJob; path: { "id": string }; query: {  } };
  getWholeLifeReport: { body: never; response: WholeLife.ExtendedPublishedReport; path: { "id": string }; query: {  } };
  transitionWholeLifeReport: { body: WholeLife.ExtendedReportTransitionRequest; response: WholeLife.ExtendedPublishedReport; path: { "id": string }; query: {  } };
  listWholeLifeProjectJobs: { body: never; response: WholeLife.HistoryPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "namespace"?: string | number | boolean; "state"?: string | number | boolean; "scenario_revision_id"?: string | number | boolean; "created_since"?: string | number | boolean } };
  listWholeLifeProjectCalculations: { body: never; response: WholeLife.HistoryPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "namespace"?: string | number | boolean; "state"?: string | number | boolean; "scenario_revision_id"?: string | number | boolean; "created_since"?: string | number | boolean } };
  listWholeLifeProjectReports: { body: never; response: WholeLife.HistoryPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "namespace"?: string | number | boolean; "state"?: string | number | boolean; "scenario_revision_id"?: string | number | boolean; "created_since"?: string | number | boolean } };
  listWholeLifePolicies: { body: never; response: WholeLife.PolicyPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  createWholeLifePolicy: { body: WholeLife.PolicyWriteRequest; response: WholeLife.ExtensionPolicy; path: { "project_id": string }; query: {  } };
  getStoredMappingPreview: { body: never; response: WholeLife.MappingPreviewView; path: { "id": string }; query: {  } };
  listWholeLifeScenarios: { body: never; response: WholeLife.ScenarioPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "include_archived"?: string | number | boolean } };
  getWholeLifeScenarioHead: { body: never; response: WholeLife.ScenarioHead; path: { "project_id": string; "scenario_id": string }; query: {  } };
  getQuantityInventoryCapabilities: { body: never; response: Quantity.Capabilities; path: {  }; query: {  } };
  createQuantityInventory: { body: Quantity.InventoryCreate; response: Quantity.InventorySlot; path: { "project_id": string }; query: {  } };
  listQuantityInventories: { body: never; response: Quantity.InventoryPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  getQuantityInventory: { body: never; response: Quantity.InventorySlot; path: { "source_inventory_id": string }; query: {  } };
  listQuantityInventoryRevisions: { body: never; response: Quantity.InventoryRevisionPage; path: { "source_inventory_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  getQuantityInventoryRevision: { body: never; response: Quantity.InventoryRevision; path: { "id": string }; query: {  } };
  prepareQuantityInventoryImport: { body: Quantity.PrepareMultipart; response: Base.AsyncOperation; path: { "project_id": string }; query: {  } };
  listQuantityInventoryImports: { body: never; response: Quantity.ImportPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "source_inventory_id"?: string | number | boolean } };
  getQuantityInventoryImport: { body: never; response: Quantity.ImportResource; path: { "id": string }; query: {  } };
  getQuantityInventoryImportPreview: { body: never; response: Quantity.ImportPreview; path: { "id": string }; query: {  } };
  commitQuantityInventoryImport: { body: Quantity.CommitCommand; response: Quantity.ImportReceipt; path: { "id": string }; query: {  } };
  getQuantityInventoryCommit: { body: never; response: Quantity.ImportReceipt; path: { "id": string }; query: {  } };
  getQuantitySupportContext: { body: never; response: Quantity.SupportContext; path: { "project_id": string }; query: {  } };
  getQuantitySupportContextRevision: { body: never; response: Quantity.SupportContext; path: { "id": string }; query: {  } };
  getQuantityCoreScenarioHead: { body: never; response: Quantity.CoreScenarioHead; path: { "project_id": string; "scenario_id": string }; query: {  } };
  previewQuantityProvenanceRebase: { body: Quantity.RebasePreviewRequest; response: Quantity.RebasePreview; path: { "project_id": string; "scenario_id": string }; query: {  } };
  getQuantityProvenanceRebasePreview: { body: never; response: Quantity.RebasePreview; path: { "id": string }; query: {  } };
  commitQuantityProvenanceRebase: { body: Quantity.RebaseCommitCommand; response: Quantity.RebaseReceipt; path: { "id": string }; query: {  } };
  listQuantityProvenanceRebases: { body: never; response: Quantity.RebasePage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "scenario_id"?: string | number | boolean } };
  getQuantityProvenanceRebase: { body: never; response: Quantity.RebaseResource; path: { "id": string }; query: {  } };
  getQuantityProvenanceRebaseReceipt: { body: never; response: Quantity.RebaseReceipt; path: { "id": string }; query: {  } };
  uploadPvNumericSource: { body: Uint8Array<ArrayBuffer>; response: PvNumericRt.SourceUploadResult; path: { "project_id": string }; query: {  } };
  getPvNumericSourceChecks: { body: never; response: PvNumericRt.SourceChecksView; path: { "snapshot_id": string }; query: {  } };
  prepareAverageReplacementSourcePlanV2: { body: AverageV2Rt.SourcePlanPrepareRequest; response: AverageV2Rt.SourcePlanSummary; path: { "project_id": string }; query: {  } };
  getAverageReplacementSourcePlanV2: { body: never; response: AverageV2Rt.SourcePlanSummary; path: { "source_plan_id": string }; query: {  } };
  getAverageReplacementSourceMaterialsV2: { body: never; response: AverageV2Rt.SourceMaterialPage; path: { "source_plan_id": string }; query: { "limit"?: string | number | boolean; "cursor"?: string | number | boolean } };
  prepareAverageReplacementModelV2: { body: AverageV2Rt.ModelPrepareRequest; response: AverageV2Rt.Candidate; path: { "source_plan_id": string }; query: {  } };
  getAverageReplacementCandidateV2: { body: never; response: AverageV2Rt.Candidate; path: { "candidate_id": string }; query: {  } };
  bindAverageReplacementsV2: { body: AverageV2Rt.BindBatchRequest; response: AverageV2Rt.BindBatchReceipt; path: { "project_id": string }; query: {  } };
  getAverageReplacementBindingV2: { body: never; response: AverageV2Rt.Binding; path: { "binding_id": string }; query: {  } };
  getAverageReplacementPeriodSummaryV2: { body: never; response: AverageV2Rt.PeriodSummary; path: { "snapshot_id": string }; query: {  } };
  getAverageReplacementPeriodRowsV2: { body: never; response: AverageV2Rt.PeriodRows; path: { "snapshot_id": string }; query: { "limit"?: string | number | boolean; "cursor"?: string | number | boolean } };
  getAverageReplacementBindingProgressV2: { body: never; response: AverageV2Rt.BindingProgressPage; path: { "source_plan_id": string }; query: { "limit"?: string | number | boolean; "cursor"?: string | number | boolean; "candidate_id"?: string | number | boolean; "lifecycle_resource_id"?: string | number | boolean; "lifecycle_resource_hash"?: string | number | boolean } };
  uploadWaterCycleSource: { body: Uint8Array<ArrayBuffer>; response: WaterCycleRt.SourceArtifact; path: { "project_id": string }; query: {  } };
  prepareWaterCycleModel: { body: WaterCycleRt.PrepareInput; response: WaterCycleRt.PreparedModel; path: { "project_id": string }; query: {  } };
  getWaterCycleModel: { body: never; response: WaterCycleRt.PreparedModel; path: { "model_id": string }; query: {  } };
  reviewWaterCycleModel: { body: WaterCycleRt.ReviewInput; response: WholeLifeRt.InputAcceptanceReview; path: { "model_id": string }; query: {  } };
  bindWaterCycleModel: { body: WaterCycleRt.BindInput; response: WaterCycleRt.Binding; path: { "model_id": string }; query: {  } };
  getWaterCycleBinding: { body: never; response: WaterCycleRt.Binding; path: { "binding_id": string }; query: {  } };
  getWaterCycleSourceChecks: { body: never; response: WaterCycleRt.SourceChecksView; path: { "snapshot_id": string }; query: { "result_hash": string | number | boolean } };
  getWaterCycleBindingSources: { body: never; response: WaterCycleRt.BindingSources; path: { "model_id": string }; query: {  } };
  createReviewBatch: { body: ReviewBatchRt.ReviewBatchRequest; response: ReviewBatchRt.ReviewBatchReceipt; path: { "project_id": string }; query: {  } };
  getReviewBatch: { body: never; response: ReviewBatchRt.ReviewBatchReceipt; path: { "batch_id": string }; query: {  } };
  getReportManifest: { body: never; response: Blob; path: { "id": string }; query: {  } };
  getWholeLifeReportManifest: { body: never; response: Blob; path: { "id": string }; query: {  } };
  getReportBundle: { body: never; response: Blob; path: { "id": string }; query: {  } };
  getWholeLifeReportBundle: { body: never; response: Blob; path: { "id": string }; query: {  } };
  getAssessmentInputReviewPage: { body: never; response: Ui.AssessmentInputReviewPage; path: { "id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  listScenarioSummaries: { body: never; response: Ui.ScenarioSummaryPage; path: { "id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "scenario_id"?: string | number | boolean } };
  getCalculationSummary: { body: never; response: Ui.CalculationSummary; path: { "id": string }; query: {  } };
  getCalculationCoveragePage: { body: never; response: Ui.CalculationCoveragePage; path: { "id": string; "kind": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  getFullScenarioRevision: { body: never; response: Base.ScenarioRevision; path: { "id": string }; query: {  } };
  createComparisonSummary: { body: Base.ComparisonRequest; response: Ui.ComparisonSummary; path: {  }; query: {  } };
  getComparisonSummary: { body: never; response: Ui.ComparisonSummary; path: { "id": string }; query: {  } };
  getFullComparison: { body: never; response: Blob; path: { "id": string }; query: {  } };
  getComparisonDiff: { body: never; response: Blob; path: { "id": string }; query: {  } };
  getComparisonItemPage: { body: never; response: Ui.ComparisonItemPage; path: { "id": string; "kind": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  getScenarioSubjectPage: { body: never; response: Ui.ScenarioSubjectPage; path: { "id": string; "kind": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "record_id"?: string | number | boolean; "material_use_id"?: string | number | boolean; "product_variant_id"?: string | number | boolean } };
  getWholeLifePolicyBindingPage: { body: never; response: PolicyRt.PolicyBindingPage; path: { "id": string; "kind": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean } };
  configureWholeLifePolicy: { body: WholeLifeRt.PolicyConfigureRequest; response: WholeLife.ExtensionPolicy; path: { "project_id": string }; query: {  } };
  listEpdNormalizationContexts: { body: never; response: EpdRt.ContextPage; path: { "project_id": string }; query: { "cursor"?: string | number | boolean; "limit"?: string | number | boolean; "source_artifact_id"?: string | number | boolean } };
  createEpdNormalizationContext: { body: EpdRt.ContextInput; response: EpdRt.ContextDetails; path: { "project_id": string }; query: {  } };
  getEpdNormalizationContext: { body: never; response: EpdRt.ContextDetails; path: { "id": string }; query: {  } };
  reviewEpdNormalizationContext: { body: EpdRt.ReviewInput; response: EpdRt.ContextDetails; path: { "id": string }; query: {  } };
  getIfcQuantityDerivation: { body: never; response: IfcRt.QuantityDerivationProof; path: { "quantity_id": string }; query: {} };
  interpretIfcQuantity: { body: IfcRt.QuantityInterpretationInput; response: IfcRt.QuantityInterpretationReceipt; path: { "project_id": string }; query: {} };
  getIfcQuantityInterpretation: { body: never; response: IfcRt.QuantityInterpretationReceipt; path: { "id": string }; query: {} };
  createIfcReplacementPreview: { body: IfcRt.ReplacementPreviewInput; response: IfcRt.ReplacementPreview; path: { "project_id": string }; query: {} };
  getIfcReplacementPreview: { body: never; response: IfcRt.ReplacementPreview; path: { "id": string }; query: {} };
  proposeIfcIdentityMapping: { body: IfcRt.IdentityMappingInput; response: IfcRt.IdentityMappingRevision; path: { "id": string }; query: {} };
  getIfcIdentityMapping: { body: never; response: IfcRt.IdentityMappingRevision; path: { "id": string }; query: {} };
  confirmIfcIdentityMapping: { body: IfcRt.MappingConfirmInput; response: IfcRt.IdentityMappingRevision; path: { "id": string }; query: {} };
  commitIfcReplacement: { body: IfcRt.ReplacementCommitInput; response: Base.AsyncOperation; path: { "id": string }; query: {} };
  getIfcReplacementReceipt: { body: never; response: IfcRt.ReplacementReceipt; path: { "id": string }; query: {} };
  authorInventoryDeclaration: { body: InventoryRt.Input; response: InventoryRt.Receipt; path: { "project_id": string }; query: {} };
  getInventoryDeclaration: { body: never; response: InventoryRt.Receipt; path: { "id": string }; query: {} };
  prepareIfcReplacementImport: { body: IfcRt.ReplacementImportOptions; response: Base.AsyncOperation; path: { "project_id": string }; query: {} };
  listEpdSourceSets: { body: never; response: EpdSetRt.SourceSetPage; path: { project_id: string }; query: { cursor?: string; limit?: number } };
  createEpdSourceSet: { body: EpdSetRt.SourceSetInput; response: EpdSetRt.SourceSetDetails; path: { project_id: string }; query: {} };
  getEpdSourceSet: { body: never; response: EpdSetRt.SourceSetDetails; path: { source_set_id: string }; query: {} };
  reviewEpdSourceSet: { body: EpdSetRt.SourceSetReviewInput; response: EpdSetRt.SourceSetDetails; path: { source_set_id: string }; query: {} };
  recordEpdProgrammeStatus: { body: EpdSetRt.ProgrammeStatusInput; response: EpdSetRt.SourceSetDetails; path: { source_set_id: string }; query: {} };
  getPhysicalPreviewRecords: { body: never; response: PhysicalRt.PhysicalRecordPage; path: { preview_id: string }; query: { kind: "flow" | "source_line"; cursor?: string; limit?: number } };
  writePhysicalLifecycleResource: { body: PhysicalRt.PhysicalLifecycleResourceWrite; response: Base.RevisionedResource; path: { project_id: string }; query: {} };
  getTransportAllocationPage: { body: never; response: PhysicalRt.TransportAllocationPage; path: { snapshot_id: string; stable_line_key: string }; query: { result_hash: string; cursor?: string; limit?: number } };
  uploadOperationalEnergySource: { body: Uint8Array<ArrayBuffer>; response: EnergyRt.SourceUploadResult; path: { project_id: string }; query: {} };
  getOperationalEnergySourceChecks: { body: never; response: EnergyRt.SourceChecksView; path: { snapshot_id: string }; query: {} };
  prepareAverageReplacement: { body: AverageRt.PrepareRequest; response: AverageRt.PreparedCandidate; path: { project_id: string }; query: {} };
  getAverageReplacementProposal: { body: never; response: AverageRt.PreparedCandidate; path: { proposal_id: string }; query: {} };
  bindAverageReplacement: { body: AverageRt.BindRequest; response: AverageRt.Binding; path: { project_id: string }; query: {} };
  getAverageReplacementBinding: { body: never; response: AverageRt.Binding; path: { binding_id: string }; query: {} };
  getAverageReplacementAttributions: { body: never; response: AverageRt.PeriodAttributionView; path: { snapshot_id: string }; query: {} };
  writeDeclaredMaintenanceBinding: { body: MaintenanceRt.BindingWrite; response: MaintenanceRt.BindingDetails; path: { project_id: string }; query: {} };
  getDeclaredMaintenanceBinding: { body: never; response: MaintenanceRt.BindingDetails; path: { id: string }; query: {} };
  listDeclaredMaintenanceSources: { body: never; response: MaintenanceRt.SourceSelectionPage; path: { project_id: string }; query: { kind: "aggregate" | "equipment" | "event" | "factor"; cursor?: string; limit?: number } };
  getSourceRetrievalCapabilities: { body: never; response: SourceRt.Capabilities; path: {}; query: {} };
  getSourceRetrieval: { body: never; response: SourceRt.Receipt; path: { source_id: string }; query: {} };
  interpretIfcMaterial: { body: IfcRt.Input; response: IfcRt.Receipt; path: { "project_id": string }; query: {} };
  getIfcInterpretation: { body: never; response: IfcRt.Receipt; path: { "id": string }; query: {} };
}
export const frozenOperationIds = ["getCapabilities", "listProjects", "createProject", "getProject", "patchProject", "prepareImport", "getImportPreview", "commitImport", "reviewEvidence", "prepareMappingPreview", "commitMappingPreview", "listScenarioRevisions", "createScenarioRevision", "enqueueCalculation", "getCalculationSnapshot", "listCalculationLines", "compareSnapshots", "enqueueReport", "getJob", "streamJobEvents", "cancelJob", "listMethodologyProfiles", "getProjectResource", "putProjectResource", "previewScenarioChange", "getArtifactContent", "transitionAssessmentRevision", "transitionReport", "getDatasetManifest", "listDatasetRecords", "getAssessmentRevision", "getReport", "getWholeLifeInputCapabilities", "getWholeLifeResourceSlot", "putWholeLifeResource", "getWholeLifeResourceRevision", "getWholeLifePolicy", "previewWholeLifeInputChanges", "getWholeLifeChangePreview", "commitWholeLifeInputChanges", "getWholeLifeScenarioRevision", "freezeWholeLifeInputs", "getWholeLifeInputBundle", "prepareWholeLifeImport", "listWholeLifeProjectImports", "getWholeLifeImportPreview", "commitWholeLifeImport", "submitWholeLifeCalculation", "getWholeLifeJob", "cancelWholeLifeJob", "getWholeLifeCalculation", "getWholeLifeCalculationLines", "compareWholeLifeCalculations", "getWholeLifeComparison", "getWholeLifeAssessmentRevision", "transitionWholeLifeAssessment", "generateWholeLifeReport", "getWholeLifeReport", "transitionWholeLifeReport", "listWholeLifeProjectJobs", "listWholeLifeProjectCalculations", "listWholeLifeProjectReports", "listWholeLifePolicies", "createWholeLifePolicy", "getStoredMappingPreview", "listWholeLifeScenarios", "getWholeLifeScenarioHead", "getQuantityInventoryCapabilities", "createQuantityInventory", "listQuantityInventories", "getQuantityInventory", "listQuantityInventoryRevisions", "getQuantityInventoryRevision", "prepareQuantityInventoryImport", "listQuantityInventoryImports", "getQuantityInventoryImport", "getQuantityInventoryImportPreview", "commitQuantityInventoryImport", "getQuantityInventoryCommit", "getQuantitySupportContext", "getQuantitySupportContextRevision", "getQuantityCoreScenarioHead", "previewQuantityProvenanceRebase", "getQuantityProvenanceRebasePreview", "commitQuantityProvenanceRebase", "listQuantityProvenanceRebases", "getQuantityProvenanceRebase", "getQuantityProvenanceRebaseReceipt"] as const;
export const operations = {
  "getCapabilities": {
    "method": "GET",
    "path": "/capabilities",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "Capabilities"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listProjects": {
    "method": "GET",
    "path": "/projects",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "ProjectPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "createProject": {
    "method": "POST",
    "path": "/projects",
    "family": "base",
    "body": [
      [
        "base",
        "ProjectCreate"
      ]
    ],
    "response": [
      "base",
      "Project"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getProject": {
    "method": "GET",
    "path": "/projects/{id}",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "Project"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "patchProject": {
    "method": "PATCH",
    "path": "/projects/{id}",
    "family": "base",
    "body": [
      [
        "base",
        "ProjectPatch"
      ]
    ],
    "response": [
      "base",
      "Project"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "prepareImport": {
    "method": "POST",
    "path": "/projects/{id}/imports",
    "family": "base",
    "body": [
      [
        "base",
        "ImportRequest"
      ],
      [
        "base",
        "ImportMultipartRequest"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": true,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getImportPreview": {
    "method": "GET",
    "path": "/imports/{id}/preview",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "ImportPreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "commitImport": {
    "method": "POST",
    "path": "/imports/{id}/commit",
    "family": "base",
    "body": [
      [
        "base",
        "CommitRequest"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "reviewEvidence": {
    "method": "POST",
    "path": "/evidence/{id}/reviews",
    "family": "base",
    "body": [
      [
        "base",
        "ReviewRequest"
      ]
    ],
    "response": [
      "base",
      "ReviewDecision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "prepareMappingPreview": {
    "method": "POST",
    "path": "/projects/{id}/mapping-previews",
    "family": "base",
    "body": [
      [
        "base",
        "MappingPreviewRequest"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "commitMappingPreview": {
    "method": "POST",
    "path": "/mapping-previews/{id}/commit",
    "family": "base",
    "body": [
      [
        "base",
        "MappingCommitRequest"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "listScenarioRevisions": {
    "method": "GET",
    "path": "/projects/{id}/scenarios",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "ScenarioPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "createScenarioRevision": {
    "method": "POST",
    "path": "/projects/{id}/scenarios",
    "family": "base",
    "body": [
      [
        "base",
        "ScenarioCreateRequest"
      ]
    ],
    "response": [
      "base",
      "ScenarioCreationResult"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 67108864
  },
  "enqueueCalculation": {
    "method": "POST",
    "path": "/scenarios/{id}/calculations",
    "family": "base",
    "body": [
      [
        "base",
        "CalculationRequest"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getCalculationSnapshot": {
    "method": "GET",
    "path": "/calculations/{id}",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "CalculationSnapshot"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listCalculationLines": {
    "method": "GET",
    "path": "/calculations/{id}/lines",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "CalculationLinePage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "compareSnapshots": {
    "method": "POST",
    "path": "/comparisons",
    "family": "base",
    "body": [
      [
        "base",
        "ComparisonRequest"
      ]
    ],
    "response": [
      "base",
      "Comparison"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "enqueueReport": {
    "method": "POST",
    "path": "/calculations/{id}/reports",
    "family": "base",
    "body": [
      [
        "base",
        "ReportRequest"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getJob": {
    "method": "GET",
    "path": "/jobs/{id}",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "Job"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "streamJobEvents": {
    "method": "GET",
    "path": "/jobs/{id}/events",
    "family": "base",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": true,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "cancelJob": {
    "method": "POST",
    "path": "/jobs/{id}/cancel",
    "family": "base",
    "body": [
      [
        "base",
        "CancelRequest"
      ]
    ],
    "response": [
      "base",
      "CancellationAccepted"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "listMethodologyProfiles": {
    "method": "GET",
    "path": "/methodology-profiles",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "ProfilePage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getProjectResource": {
    "method": "GET",
    "path": "/projects/{id}/resources/{resource_type}",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "RevisionedResource"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "putProjectResource": {
    "method": "PUT",
    "path": "/projects/{id}/resources/{resource_type}",
    "family": "base",
    "body": [
      [
        "base",
        "ResourceWriteRequest"
      ]
    ],
    "response": [
      "base",
      "RevisionedResource"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "previewScenarioChange": {
    "method": "POST",
    "path": "/scenarios/{id}/change-previews",
    "family": "base",
    "body": [
      [
        "base",
        "ChangePreviewRequest"
      ]
    ],
    "response": [
      "base",
      "ChangePreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 67108864
  },
  "getArtifactContent": {
    "method": "GET",
    "path": "/artifacts/{id}/content",
    "family": "base",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "transitionAssessmentRevision": {
    "method": "POST",
    "path": "/assessment-revisions/{id}/transitions",
    "family": "base",
    "body": [
      [
        "base",
        "AssessmentTransitionRequest"
      ]
    ],
    "response": [
      "base",
      "AssessmentState"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "transitionReport": {
    "method": "POST",
    "path": "/reports/{id}/transitions",
    "family": "base",
    "body": [
      [
        "base",
        "ReportTransitionRequest"
      ]
    ],
    "response": [
      "base",
      "PublishedReport"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getDatasetManifest": {
    "method": "GET",
    "path": "/datasets/{id}",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "DatasetManifest"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listDatasetRecords": {
    "method": "GET",
    "path": "/datasets/{id}/records",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "DatasetRecordsPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getAssessmentRevision": {
    "method": "GET",
    "path": "/assessment-revisions/{id}",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "AssessmentRevisionView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getReport": {
    "method": "GET",
    "path": "/reports/{id}",
    "family": "base",
    "body": [],
    "response": [
      "base",
      "PublishedReport"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeInputCapabilities": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/capabilities",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "Capabilities"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeResourceSlot": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/resources/{resource_type}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ResourceSlot"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "putWholeLifeResource": {
    "method": "PUT",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/resources/{resource_type}",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ResourceWriteRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionResourceRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeResourceRevision": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/resource-revisions/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionResourceRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWholeLifePolicy": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/policies/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionPolicy"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "previewWholeLifeInputChanges": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/change-previews",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtensionChangePreviewRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionChangePreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeChangePreview": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/change-previews/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionChangePreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "commitWholeLifeInputChanges": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/change-previews/{id}/commit",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtensionCommitRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionScenarioRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeScenarioRevision": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/scenario-revisions/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionScenarioRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "freezeWholeLifeInputs": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/scenario-revisions/{id}/input-bundles",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "FreezeRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionInputBundle"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeInputBundle": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/input-bundles/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionInputBundle"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "prepareWholeLifeImport": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/imports",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtensionImportMultipart"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionJob"
    ],
    "multipart": true,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "listWholeLifeProjectImports": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/imports",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "HistoryPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeImportPreview": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/imports/{id}/preview",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionImportPreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "commitWholeLifeImport": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/imports/{id}/commit",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ImportCommitRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionResourceRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "submitWholeLifeCalculation": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/scenario-revisions/{id}/calculations",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtendedCalculationRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionJob"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeJob": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/jobs/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionJob"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "cancelWholeLifeJob": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/jobs/{id}/cancel",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtensionJob"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeCalculation": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/calculations/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtendedCalculationSnapshot"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeCalculationLines": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/calculations/{id}/lines",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtendedLinePage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "compareWholeLifeCalculations": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/comparisons",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtendedComparisonRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtendedComparison"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeComparison": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/comparisons/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtendedComparison"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeAssessmentRevision": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/assessment-revisions/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtendedAssessmentView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "transitionWholeLifeAssessment": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/assessment-revisions/{id}/transitions",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtendedAssessmentTransitionRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtendedAssessmentView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "generateWholeLifeReport": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/calculations/{id}/reports",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtendedReportRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionJob"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeReport": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/reports/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ExtendedPublishedReport"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "transitionWholeLifeReport": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/reports/{id}/transitions",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "ExtendedReportTransitionRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtendedPublishedReport"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "listWholeLifeProjectJobs": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/jobs",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "HistoryPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listWholeLifeProjectCalculations": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/calculations",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "HistoryPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listWholeLifeProjectReports": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/reports",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "HistoryPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listWholeLifePolicies": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/policies",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "PolicyPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "createWholeLifePolicy": {
    "method": "POST",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/policies",
    "family": "whole_life",
    "body": [
      [
        "whole_life",
        "PolicyWriteRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionPolicy"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getStoredMappingPreview": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/mapping-previews/{id}",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "MappingPreviewView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listWholeLifeScenarios": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/scenarios",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ScenarioPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWholeLifeScenarioHead": {
    "method": "GET",
    "path": "/extensions/whole-life-inputs/0.3.0/projects/{project_id}/scenarios/{scenario_id}/head",
    "family": "whole_life",
    "body": [],
    "response": [
      "whole_life",
      "ScenarioHead"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityInventoryCapabilities": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/capabilities",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "Capabilities"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "createQuantityInventory": {
    "method": "POST",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/inventories",
    "family": "quantity",
    "body": [
      [
        "quantity",
        "InventoryCreate"
      ]
    ],
    "response": [
      "quantity",
      "InventorySlot"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "listQuantityInventories": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/inventories",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "InventoryPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityInventory": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/inventories/{source_inventory_id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "InventorySlot"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "listQuantityInventoryRevisions": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/inventories/{source_inventory_id}/revisions",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "InventoryRevisionPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityInventoryRevision": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/inventory-revisions/{id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "InventoryRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "prepareQuantityInventoryImport": {
    "method": "POST",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/imports",
    "family": "quantity",
    "body": [
      [
        "quantity",
        "PrepareMultipart"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": true,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "listQuantityInventoryImports": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/imports",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "ImportPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityInventoryImport": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/imports/{id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "ImportResource"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityInventoryImportPreview": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/imports/{id}/preview",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "ImportPreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "commitQuantityInventoryImport": {
    "method": "POST",
    "path": "/extensions/quantity-imports/0.2.0/imports/{id}/commit",
    "family": "quantity",
    "body": [
      [
        "quantity",
        "CommitCommand"
      ]
    ],
    "response": [
      "quantity",
      "ImportReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getQuantityInventoryCommit": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/commits/{id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "ImportReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantitySupportContext": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/support-context",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "SupportContext"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantitySupportContextRevision": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/support-contexts/{id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "SupportContext"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityCoreScenarioHead": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/scenarios/{scenario_id}/head",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "CoreScenarioHead"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "previewQuantityProvenanceRebase": {
    "method": "POST",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/scenarios/{scenario_id}/rebase-previews",
    "family": "quantity",
    "body": [
      [
        "quantity",
        "RebasePreviewRequest"
      ]
    ],
    "response": [
      "quantity",
      "RebasePreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "getQuantityProvenanceRebasePreview": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/rebase-previews/{id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "RebasePreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "commitQuantityProvenanceRebase": {
    "method": "POST",
    "path": "/extensions/quantity-imports/0.2.0/rebase-previews/{id}/commit",
    "family": "quantity",
    "body": [
      [
        "quantity",
        "RebaseCommitCommand"
      ]
    ],
    "response": [
      "quantity",
      "RebaseReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key",
      "If-Match"
    ],
    "maxResponseBytes": 16777216
  },
  "listQuantityProvenanceRebases": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/projects/{project_id}/rebases",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "RebasePage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityProvenanceRebase": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/rebases/{id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "RebaseResource"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getQuantityProvenanceRebaseReceipt": {
    "method": "GET",
    "path": "/extensions/quantity-imports/0.2.0/rebase-commits/{id}",
    "family": "quantity",
    "body": [],
    "response": [
      "quantity",
      "RebaseReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "uploadPvNumericSource": {
    "method": "POST",
    "path": "/runtime/energy-models/0.2.0/projects/{project_id}/sources",
    "family": "pv_numeric_rt",
    "body": [],
    "response": [
      "pv_numeric_rt",
      "SourceUploadResult"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getPvNumericSourceChecks": {
    "method": "GET",
    "path": "/runtime/energy-models/0.2.0/snapshots/{snapshot_id}/source-checks",
    "family": "pv_numeric_rt",
    "body": [],
    "response": [
      "pv_numeric_rt",
      "SourceChecksView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "prepareAverageReplacementSourcePlanV2": {
    "method": "POST",
    "path": "/runtime/average-replacements/0.2.0/projects/{project_id}/source-plans",
    "family": "average_v2_rt",
    "body": [
      [
        "average_v2_rt",
        "SourcePlanPrepareRequest"
      ]
    ],
    "response": [
      "average_v2_rt",
      "SourcePlanSummary"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementSourcePlanV2": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.2.0/source-plans/{source_plan_id}",
    "family": "average_v2_rt",
    "body": [],
    "response": [
      "average_v2_rt",
      "SourcePlanSummary"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementSourceMaterialsV2": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.2.0/source-plans/{source_plan_id}/materials",
    "family": "average_v2_rt",
    "body": [],
    "response": [
      "average_v2_rt",
      "SourceMaterialPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "prepareAverageReplacementModelV2": {
    "method": "POST",
    "path": "/runtime/average-replacements/0.2.0/source-plans/{source_plan_id}/models",
    "family": "average_v2_rt",
    "body": [
      [
        "average_v2_rt",
        "ModelPrepareRequest"
      ]
    ],
    "response": [
      "average_v2_rt",
      "Candidate"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementCandidateV2": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.2.0/candidates/{candidate_id}",
    "family": "average_v2_rt",
    "body": [],
    "response": [
      "average_v2_rt",
      "Candidate"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "bindAverageReplacementsV2": {
    "method": "POST",
    "path": "/runtime/average-replacements/0.2.0/projects/{project_id}/bindings",
    "family": "average_v2_rt",
    "body": [
      [
        "average_v2_rt",
        "BindBatchRequest"
      ]
    ],
    "response": [
      "average_v2_rt",
      "BindBatchReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementBindingV2": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.2.0/bindings/{binding_id}",
    "family": "average_v2_rt",
    "body": [],
    "response": [
      "average_v2_rt",
      "Binding"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementPeriodSummaryV2": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.2.0/snapshots/{snapshot_id}/period-attributions",
    "family": "average_v2_rt",
    "body": [],
    "response": [
      "average_v2_rt",
      "PeriodSummary"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementPeriodRowsV2": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.2.0/snapshots/{snapshot_id}/period-attributions/rows",
    "family": "average_v2_rt",
    "body": [],
    "response": [
      "average_v2_rt",
      "PeriodRows"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementBindingProgressV2": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.2.0/source-plans/{source_plan_id}/bindings",
    "family": "average_v2_rt",
    "body": [],
    "response": [
      "average_v2_rt",
      "BindingProgressPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "uploadWaterCycleSource": {
    "method": "POST",
    "path": "/runtime/water-cycles/0.1.0/projects/{project_id}/sources",
    "family": "water_cycle_rt",
    "body": [],
    "response": [
      "water_cycle_rt",
      "SourceArtifact"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "prepareWaterCycleModel": {
    "method": "POST",
    "path": "/runtime/water-cycles/0.1.0/projects/{project_id}/models",
    "family": "water_cycle_rt",
    "body": [
      [
        "water_cycle_rt",
        "PrepareInput"
      ]
    ],
    "response": [
      "water_cycle_rt",
      "PreparedModel"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getWaterCycleModel": {
    "method": "GET",
    "path": "/runtime/water-cycles/0.1.0/models/{model_id}",
    "family": "water_cycle_rt",
    "body": [],
    "response": [
      "water_cycle_rt",
      "PreparedModel"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "reviewWaterCycleModel": {
    "method": "POST",
    "path": "/runtime/water-cycles/0.1.0/models/{model_id}/reviews",
    "family": "water_cycle_rt",
    "body": [
      [
        "water_cycle_rt",
        "ReviewInput"
      ]
    ],
    "response": [
      "whole_life_rt",
      "InputAcceptanceReview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "bindWaterCycleModel": {
    "method": "POST",
    "path": "/runtime/water-cycles/0.1.0/models/{model_id}/bindings",
    "family": "water_cycle_rt",
    "body": [
      [
        "water_cycle_rt",
        "BindInput"
      ]
    ],
    "response": [
      "water_cycle_rt",
      "Binding"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getWaterCycleBinding": {
    "method": "GET",
    "path": "/runtime/water-cycles/0.1.0/bindings/{binding_id}",
    "family": "water_cycle_rt",
    "body": [],
    "response": [
      "water_cycle_rt",
      "Binding"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWaterCycleSourceChecks": {
    "method": "GET",
    "path": "/runtime/water-cycles/0.1.0/snapshots/{snapshot_id}/source-checks",
    "family": "water_cycle_rt",
    "body": [],
    "response": [
      "water_cycle_rt",
      "SourceChecksView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getWaterCycleBindingSources": {
    "method": "GET",
    "path": "/runtime/water-cycles/0.1.0/models/{model_id}/binding-sources",
    "family": "water_cycle_rt",
    "body": [],
    "response": [
      "water_cycle_rt",
      "BindingSources"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "createReviewBatch": {
    "method": "POST",
    "path": "/runtime/review-batches/0.1.0/projects/{project_id}/batches",
    "family": "review_batch_rt",
    "body": [
      [
        "review_batch_rt",
        "ReviewBatchRequest"
      ]
    ],
    "response": [
      "review_batch_rt",
      "ReviewBatchReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getReviewBatch": {
    "method": "GET",
    "path": "/runtime/review-batches/0.1.0/batches/{batch_id}",
    "family": "review_batch_rt",
    "body": [],
    "response": [
      "review_batch_rt",
      "ReviewBatchReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getReportManifest": {
    "method": "GET",
    "path": "/ui/0.1.0/reports/{id}/manifest",
    "family": "ui",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 67108864
  },
  "getWholeLifeReportManifest": {
    "method": "GET",
    "path": "/ui/0.1.0/whole-life/reports/{id}/manifest",
    "family": "ui",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 67108864
  },
  "getReportBundle": {
    "method": "GET",
    "path": "/ui/0.1.0/reports/{id}/bundle",
    "family": "ui",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 268435456
  },
  "getWholeLifeReportBundle": {
    "method": "GET",
    "path": "/ui/0.1.0/whole-life/reports/{id}/bundle",
    "family": "ui",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 268435456
  },
  "getAssessmentInputReviewPage": {
    "method": "GET",
    "path": "/ui/0.1.0/assessment-revisions/{id}/reviews",
    "family": "ui",
    "body": [],
    "response": [
      "ui",
      "AssessmentInputReviewPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "listScenarioSummaries": {
    "method": "GET",
    "path": "/ui/0.1.0/projects/{id}/scenarios",
    "family": "ui",
    "body": [],
    "response": [
      "ui",
      "ScenarioSummaryPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "getCalculationSummary": {
    "method": "GET",
    "path": "/ui/0.1.0/calculations/{id}",
    "family": "ui",
    "body": [],
    "response": [
      "ui",
      "CalculationSummary"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "getCalculationCoveragePage": {
    "method": "GET",
    "path": "/ui/0.1.0/calculations/{id}/coverage/{kind}",
    "family": "ui",
    "body": [],
    "response": [
      "ui",
      "CalculationCoveragePage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "getFullScenarioRevision": {
    "method": "GET",
    "path": "/ui/0.1.0/scenarios/{id}/full",
    "family": "ui",
    "body": [],
    "response": [
      "base",
      "ScenarioRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 67108864
  },
  "createComparisonSummary": {
    "method": "POST",
    "path": "/ui/0.1.0/comparisons",
    "family": "ui",
    "body": [
      [
        "base",
        "ComparisonRequest"
      ]
    ],
    "response": [
      "ui",
      "ComparisonSummary"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "Idempotency-Key"
    ],
    "maxResponseBytes": 4194304
  },
  "getComparisonSummary": {
    "method": "GET",
    "path": "/ui/0.1.0/comparisons/{id}",
    "family": "ui",
    "body": [],
    "response": [
      "ui",
      "ComparisonSummary"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "getFullComparison": {
    "method": "GET",
    "path": "/ui/0.1.0/comparisons/{id}/full",
    "family": "ui",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 268435456
  },
  "getComparisonDiff": {
    "method": "GET",
    "path": "/ui/0.1.0/comparisons/{id}/diff",
    "family": "ui",
    "body": [],
    "response": null,
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 268435456
  },
  "getComparisonItemPage": {
    "method": "GET",
    "path": "/ui/0.1.0/comparisons/{id}/items/{kind}",
    "family": "ui",
    "body": [],
    "response": [
      "ui",
      "ComparisonItemPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "getScenarioSubjectPage": {
    "method": "GET",
    "path": "/ui/0.1.0/scenarios/{id}/subjects/{kind}",
    "family": "ui",
    "body": [],
    "response": [
      "ui",
      "ScenarioSubjectPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "getWholeLifePolicyBindingPage": {
    "method": "GET",
    "path": "/runtime/whole-life/0.1.0/policies/{id}/bindings/{kind}",
    "family": "policy_rt",
    "body": [],
    "response": [
      "policy_rt",
      "PolicyBindingPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "configureWholeLifePolicy": {
    "method": "POST",
    "path": "/runtime/whole-life/0.1.0/projects/{project_id}/policies",
    "family": "whole_life_rt",
    "body": [
      [
        "whole_life_rt",
        "PolicyConfigureRequest"
      ]
    ],
    "response": [
      "whole_life",
      "ExtensionPolicy"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 4194304
  },
  "listEpdNormalizationContexts": {
    "method": "GET",
    "path": "/runtime/epd/0.1.0/projects/{project_id}/contexts",
    "family": "epd_rt",
    "body": [],
    "response": [
      "epd_rt",
      "ContextPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "createEpdNormalizationContext": {
    "method": "POST",
    "path": "/runtime/epd/0.1.0/projects/{project_id}/contexts",
    "family": "epd_rt",
    "body": [
      [
        "epd_rt",
        "ContextInput"
      ]
    ],
    "response": [
      "epd_rt",
      "ContextDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 4194304
  },
  "getEpdNormalizationContext": {
    "method": "GET",
    "path": "/runtime/epd/0.1.0/contexts/{id}",
    "family": "epd_rt",
    "body": [],
    "response": [
      "epd_rt",
      "ContextDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "reviewEpdNormalizationContext": {
    "method": "POST",
    "path": "/runtime/epd/0.1.0/contexts/{id}/reviews",
    "family": "epd_rt",
    "body": [
      [
        "epd_rt",
        "ReviewInput"
      ]
    ],
    "response": [
      "epd_rt",
      "ContextDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 4194304
  },
  "getIfcQuantityDerivation": {
    "method": "GET",
    "path": "/runtime/ifc/0.1.0/quantity-derivations/{quantity_id}",
    "family": "ifc_rt",
    "body": [],
    "response": [
      "ifc_rt",
      "QuantityDerivationProof"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "interpretIfcQuantity": {
    "method": "POST",
    "path": "/runtime/ifc/0.1.0/projects/{project_id}/quantity-interpretations",
    "family": "ifc_rt",
    "body": [
      [
        "ifc_rt",
        "QuantityInterpretationInput"
      ]
    ],
    "response": [
      "ifc_rt",
      "QuantityInterpretationReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getIfcQuantityInterpretation": {
    "method": "GET",
    "path": "/runtime/ifc/0.1.0/quantity-interpretations/{id}",
    "family": "ifc_rt",
    "body": [],
    "response": [
      "ifc_rt",
      "QuantityInterpretationReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "createIfcReplacementPreview": {
    "method": "POST",
    "path": "/runtime/ifc/0.1.0/projects/{project_id}/replacement-previews",
    "family": "ifc_rt",
    "body": [
      [
        "ifc_rt",
        "ReplacementPreviewInput"
      ]
    ],
    "response": [
      "ifc_rt",
      "ReplacementPreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getIfcReplacementPreview": {
    "method": "GET",
    "path": "/runtime/ifc/0.1.0/replacement-previews/{id}",
    "family": "ifc_rt",
    "body": [],
    "response": [
      "ifc_rt",
      "ReplacementPreview"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "proposeIfcIdentityMapping": {
    "method": "POST",
    "path": "/runtime/ifc/0.1.0/replacement-previews/{id}/identity-mappings",
    "family": "ifc_rt",
    "body": [
      [
        "ifc_rt",
        "IdentityMappingInput"
      ]
    ],
    "response": [
      "ifc_rt",
      "IdentityMappingRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getIfcIdentityMapping": {
    "method": "GET",
    "path": "/runtime/ifc/0.1.0/identity-mappings/{id}",
    "family": "ifc_rt",
    "body": [],
    "response": [
      "ifc_rt",
      "IdentityMappingRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "confirmIfcIdentityMapping": {
    "method": "POST",
    "path": "/runtime/ifc/0.1.0/identity-mappings/{id}/confirm",
    "family": "ifc_rt",
    "body": [
      [
        "ifc_rt",
        "MappingConfirmInput"
      ]
    ],
    "response": [
      "ifc_rt",
      "IdentityMappingRevision"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "commitIfcReplacement": {
    "method": "POST",
    "path": "/runtime/ifc/0.1.0/replacement-previews/{id}/commit",
    "family": "ifc_rt",
    "body": [
      [
        "ifc_rt",
        "ReplacementCommitInput"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getIfcReplacementReceipt": {
    "method": "GET",
    "path": "/runtime/ifc/0.1.0/replacement-receipts/{id}",
    "family": "ifc_rt",
    "body": [],
    "response": [
      "ifc_rt",
      "ReplacementReceipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "authorInventoryDeclaration": {
    "method": "POST",
    "path": "/runtime/completeness/0.1.0/projects/{project_id}/declarations",
    "family": "inventory_rt",
    "body": [
      [
        "inventory_rt",
        "Input"
      ]
    ],
    "response": [
      "inventory_rt",
      "Receipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getInventoryDeclaration": {
    "method": "GET",
    "path": "/runtime/completeness/0.1.0/declarations/{id}",
    "family": "inventory_rt",
    "body": [],
    "response": [
      "inventory_rt",
      "Receipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "prepareIfcReplacementImport": {
    "method": "POST",
    "path": "/runtime/ifc/0.1.0/projects/{project_id}/replacement-imports",
    "family": "ifc_rt",
    "body": [
      [
        "ifc_rt",
        "ReplacementImportOptions"
      ]
    ],
    "response": [
      "base",
      "AsyncOperation"
    ],
    "multipart": true,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "listEpdSourceSets": {
    "method": "GET",
    "path": "/runtime/epd-source-sets/0.1.0/projects/{project_id}/source-sets",
    "family": "epd_set_rt",
    "body": [],
    "response": [
      "epd_set_rt",
      "SourceSetPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "createEpdSourceSet": {
    "method": "POST",
    "path": "/runtime/epd-source-sets/0.1.0/projects/{project_id}/source-sets",
    "family": "epd_set_rt",
    "body": [
      [
        "epd_set_rt",
        "SourceSetInput"
      ]
    ],
    "response": [
      "epd_set_rt",
      "SourceSetDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getEpdSourceSet": {
    "method": "GET",
    "path": "/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}",
    "family": "epd_set_rt",
    "body": [],
    "response": [
      "epd_set_rt",
      "SourceSetDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "reviewEpdSourceSet": {
    "method": "POST",
    "path": "/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}/reviews",
    "family": "epd_set_rt",
    "body": [
      [
        "epd_set_rt",
        "SourceSetReviewInput"
      ]
    ],
    "response": [
      "epd_set_rt",
      "SourceSetDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "recordEpdProgrammeStatus": {
    "method": "POST",
    "path": "/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}/programme-status",
    "family": "epd_set_rt",
    "body": [
      [
        "epd_set_rt",
        "ProgrammeStatusInput"
      ]
    ],
    "response": [
      "epd_set_rt",
      "SourceSetDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "prepareAverageReplacement": {
    "method": "POST",
    "path": "/runtime/average-replacements/0.1.0/projects/{project_id}/proposals",
    "family": "average_rt",
    "body": [
      [
        "average_rt",
        "PrepareRequest"
      ]
    ],
    "response": [
      "average_rt",
      "PreparedCandidate"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementProposal": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.1.0/proposals/{proposal_id}",
    "family": "average_rt",
    "body": [],
    "response": [
      "average_rt",
      "PreparedCandidate"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "bindAverageReplacement": {
    "method": "POST",
    "path": "/runtime/average-replacements/0.1.0/projects/{project_id}/bindings",
    "family": "average_rt",
    "body": [
      [
        "average_rt",
        "BindRequest"
      ]
    ],
    "response": [
      "average_rt",
      "Binding"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementBinding": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.1.0/bindings/{binding_id}",
    "family": "average_rt",
    "body": [],
    "response": [
      "average_rt",
      "Binding"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getAverageReplacementAttributions": {
    "method": "GET",
    "path": "/runtime/average-replacements/0.1.0/snapshots/{snapshot_id}/period-attributions",
    "family": "average_rt",
    "body": [],
    "response": [
      "average_rt",
      "PeriodAttributionView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "listDeclaredMaintenanceSources": {
    "method": "GET",
    "path": "/runtime/maintenance/0.1.0/projects/{project_id}/binding-sources",
    "family": "maintenance_rt",
    "body": [],
    "response": [
      "maintenance_rt",
      "SourceSelectionPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "writeDeclaredMaintenanceBinding": {
    "method": "POST",
    "path": "/runtime/maintenance/0.1.0/projects/{project_id}/bindings",
    "family": "maintenance_rt",
    "body": [
      [
        "maintenance_rt",
        "BindingWrite"
      ]
    ],
    "response": [
      "maintenance_rt",
      "BindingDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getDeclaredMaintenanceBinding": {
    "method": "GET",
    "path": "/runtime/maintenance/0.1.0/bindings/{id}",
    "family": "maintenance_rt",
    "body": [],
    "response": [
      "maintenance_rt",
      "BindingDetails"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "getTransportAllocationPage": {
    "method": "GET",
    "path": "/runtime/physical/0.1.0/calculations/{snapshot_id}/transport-allocations/{stable_line_key}",
    "family": "physical_rt",
    "body": [],
    "response": [
      "physical_rt",
      "TransportAllocationPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "uploadOperationalEnergySource": {
    "method": "POST",
    "path": "/runtime/energy-models/0.1.0/projects/{project_id}/sources",
    "family": "energy_rt",
    "body": [],
    "response": [
      "energy_rt",
      "SourceUploadResult"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 4194304
  },
  "getOperationalEnergySourceChecks": {
    "method": "GET",
    "path": "/runtime/energy-models/0.1.0/snapshots/{snapshot_id}/source-checks",
    "family": "energy_rt",
    "body": [],
    "response": [
      "energy_rt",
      "SourceChecksView"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  },
  "getPhysicalPreviewRecords": {
    "method": "GET",
    "path": "/runtime/physical/0.1.0/change-previews/{preview_id}/physical-records",
    "family": "physical_rt",
    "body": [],
    "response": [
      "physical_rt",
      "PhysicalRecordPage"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 16777216
  },
  "writePhysicalLifecycleResource": {
    "method": "POST",
    "path": "/runtime/physical/0.1.0/projects/{project_id}/lifecycle-resources",
    "family": "physical_rt",
    "body": [
      [
        "physical_rt",
        "PhysicalLifecycleResourceWrite"
      ]
    ],
    "response": [
      "base",
      "RevisionedResource"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 16777216
  },
  "getSourceRetrievalCapabilities": {
    "method": "GET",
    "path": "/runtime/sources/0.1.0/capabilities",
    "family": "source_rt",
    "body": [],
    "response": [
      "source_rt",
      "Capabilities"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 32768
  },
  "getSourceRetrieval": {
    "method": "GET",
    "path": "/runtime/sources/0.1.0/retrievals/{source_id}",
    "family": "source_rt",
    "body": [],
    "response": [
      "source_rt",
      "Receipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 32768
  },
  "interpretIfcMaterial": {
    "method": "POST",
    "path": "/runtime/ifc/0.1.0/projects/{project_id}/interpretations",
    "family": "ifc_rt",
    "body": [
      [
        "ifc_rt",
        "Input"
      ]
    ],
    "response": [
      "ifc_rt",
      "Receipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [
      "If-Match",
      "Idempotency-Key"
    ],
    "maxResponseBytes": 4194304
  },
  "getIfcInterpretation": {
    "method": "GET",
    "path": "/runtime/ifc/0.1.0/interpretations/{id}",
    "family": "ifc_rt",
    "body": [],
    "response": [
      "ifc_rt",
      "Receipt"
    ],
    "multipart": false,
    "stream": false,
    "requiredHeaders": [],
    "maxResponseBytes": 4194304
  }
} as const;
export type OperationId = keyof Operations;
