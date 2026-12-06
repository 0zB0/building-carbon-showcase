"""Generate browser endpoint metadata from frozen and additive OpenAPI contracts."""
import json
from pathlib import Path
import yaml

APP = Path(__file__).resolve().parents[1]
ROOT = APP.parents[1]
SPECS = [
    ("base", "Base", ROOT / "specification/openapi.yaml"),
    ("whole_life", "WholeLife", ROOT / "specification/extensions/whole-life-inputs-0.3.0/openapi.yaml"),
    ("quantity", "Quantity", ROOT / "specification/extensions/quantity-imports-0.2.0/openapi.yaml"),
]
ADDITIVE_SPECS = [
    ("pv_numeric_rt", "PvNumericRt", ROOT / "implementation/openapi/operational-energy-source-0.2.0.openapi.json"),
    ("average_v2_rt", "AverageV2Rt", ROOT / "implementation/openapi/average-replacements-0.2.0.openapi.json"),
    ("water_cycle_rt", "WaterCycleRt", ROOT / "implementation/openapi/water-cycles-0.1.0.openapi.json"),
    ("review_batch_rt", "ReviewBatchRt", ROOT / "implementation/openapi/review-batches-0.1.0.openapi.json"),
]

def target(schema, family):
    if "$ref" in schema:
        ref = schema["$ref"]
        name = ref.rsplit("/", 1)[1]
        if "../../schemas/domain.schema.json" in ref:
            return "base", "Base", name
        if "whole-life-runtime-0.1.0.schema.json" in ref:
            return "whole_life_rt", "WholeLifeRt", name
        return family[0], family[1], name
    if "allOf" in schema:
        return target(schema["allOf"][0], family)
    return None

lines = ["// Generated from frozen OpenAPI and implemented additive runtime UI routes. Do not edit.",
         "import type { Base, WholeLife, Quantity, Ui, WholeLifeRt, PolicyRt, EpdRt, EpdSetRt, IfcRt, InventoryRt, SourceRt, PhysicalRt, EnergyRt, PvNumericRt, MaintenanceRt, AverageRt, AverageV2Rt, WaterCycleRt, ReviewBatchRt } from '@building-carbon/contracts';", "export interface Operations {"]
metadata = {}
frozen_ids = []
for family, namespace, path in SPECS + ADDITIVE_SPECS:
    spec = yaml.safe_load(path.read_text())
    prefix = spec["servers"][0]["url"].removeprefix("/api/v1")
    for route, methods in spec["paths"].items():
        for method, operation in methods.items():
            if method not in {"get", "post", "patch", "put", "delete"}:
                continue
            oid = operation["operationId"]
            if (family, namespace, path) in SPECS:
                frozen_ids.append(oid)
            params = []
            query = []
            required_query = set()
            required_headers = []
            for p in operation.get("parameters", []):
                if "$ref" in p:
                    p = spec["components"]["parameters"][p["$ref"].rsplit("/", 1)[1]]
                if p["in"] == "path":
                    params.append(p["name"])
                elif p["in"] == "query":
                    query.append(p["name"])
                    if p.get("required"):
                        required_query.add(p["name"])
                elif p["in"] == "header" and p.get("required"):
                    required_headers.append(p["name"])
            content = operation.get("requestBody", {}).get("content", {})
            body_schemas = [target(v["schema"], (family, namespace)) for v in content.values()]
            body_schemas = [x for x in body_schemas if x]
            body_type = " | ".join(f"{ns}.{name}" for _, ns, name in body_schemas) or "never"
            if oid in {"uploadWaterCycleSource", "uploadPvNumericSource"}:
                media = "application/vnd.building-carbon.water-cycle+json;version=0.1.0" if oid == "uploadWaterCycleSource" else "application/vnd.building-carbon.pv-net-delivery+json;version=0.2.0"
                assert content == {media: {"schema": {"type": "string", "format": "binary"}}}
                body_type = "Uint8Array<ArrayBuffer>"
            success = next(v for k, v in operation["responses"].items() if str(k).startswith("2"))
            resp = success.get("content", {})
            response = target(next(iter(resp.values()))["schema"], (family, namespace)) if resp else None
            response_type = f"{response[1]}.{response[2]}" if response else "Blob"
            paths_type = "{ " + "; ".join(f"{json.dumps(p)}: string" for p in params) + " }"
            query_type = "{ " + "; ".join(f"{json.dumps(p)}{'' if p in required_query else '?'}: string | number | boolean" for p in query) + " }"
            lines.append(f"  {oid}: {{ body: {body_type}; response: {response_type}; path: {paths_type}; query: {query_type} }};")
            metadata[oid] = {"method": method.upper(), "path": prefix + route, "family": family,
                             "body": [[f, n] for f, _, n in body_schemas],
                             "response": [response[0], response[2]] if response else None,
                             "multipart": "multipart/form-data" in content,
                             "stream": "text/event-stream" in resp,
                             "requiredHeaders": required_headers,
                             "maxResponseBytes": 64 * 1024 * 1024 if oid in {"createScenarioRevision", "previewScenarioChange"} else 16 * 1024 * 1024}
# Separate runtime representations, implemented by carbon-api/api.c ui_routes.
# Their full-record hashes pin the immutable source, not a digest of the summary.
ui_routes = [
    ("getReportManifest", "GET", "/ui/0.1.0/reports/{id}/manifest", "Blob", None, ["id"], [], None),
    ("getWholeLifeReportManifest", "GET", "/ui/0.1.0/whole-life/reports/{id}/manifest", "Blob", None, ["id"], [], None),
    ("getReportBundle", "GET", "/ui/0.1.0/reports/{id}/bundle", "Blob", None, ["id"], [], None),
    ("getWholeLifeReportBundle", "GET", "/ui/0.1.0/whole-life/reports/{id}/bundle", "Blob", None, ["id"], [], None),
    ("getAssessmentInputReviewPage", "GET", "/ui/0.1.0/assessment-revisions/{id}/reviews", "Ui.AssessmentInputReviewPage", ["ui", "AssessmentInputReviewPage"], ["id"], ["cursor", "limit"], None),
    ("listScenarioSummaries", "GET", "/ui/0.1.0/projects/{id}/scenarios", "Ui.ScenarioSummaryPage", ["ui", "ScenarioSummaryPage"], ["id"], ["cursor", "limit", "scenario_id"], None),
    ("getCalculationSummary", "GET", "/ui/0.1.0/calculations/{id}", "Ui.CalculationSummary", ["ui", "CalculationSummary"], ["id"], [], None),
    ("getCalculationCoveragePage", "GET", "/ui/0.1.0/calculations/{id}/coverage/{kind}", "Ui.CalculationCoveragePage", ["ui", "CalculationCoveragePage"], ["id", "kind"], ["cursor", "limit"], None),
    ("getFullScenarioRevision", "GET", "/ui/0.1.0/scenarios/{id}/full", "Base.ScenarioRevision", ["base", "ScenarioRevision"], ["id"], [], None),
    ("createComparisonSummary", "POST", "/ui/0.1.0/comparisons", "Ui.ComparisonSummary", ["ui", "ComparisonSummary"], [], [], ["base", "Base", "ComparisonRequest"]),
    ("getComparisonSummary", "GET", "/ui/0.1.0/comparisons/{id}", "Ui.ComparisonSummary", ["ui", "ComparisonSummary"], ["id"], [], None),
    # Verified immutable downloads stay bytes; no unbounded parse of the full diff.
    ("getFullComparison", "GET", "/ui/0.1.0/comparisons/{id}/full", "Blob", None, ["id"], [], None),
    ("getComparisonDiff", "GET", "/ui/0.1.0/comparisons/{id}/diff", "Blob", None, ["id"], [], None),
    ("getComparisonItemPage", "GET", "/ui/0.1.0/comparisons/{id}/items/{kind}", "Ui.ComparisonItemPage", ["ui", "ComparisonItemPage"], ["id", "kind"], ["cursor", "limit"], None),
    ("getScenarioSubjectPage", "GET", "/ui/0.1.0/scenarios/{id}/subjects/{kind}", "Ui.ScenarioSubjectPage", ["ui", "ScenarioSubjectPage"], ["id", "kind"], ["cursor", "limit", "record_id", "material_use_id", "product_variant_id"], None),
]
for oid, method, route, response_type, response, params, query, body in ui_routes:
    paths_type = "{ " + "; ".join(f"{json.dumps(p)}: string" for p in params) + " }"
    query_type = "{ " + "; ".join(f"{json.dumps(p)}?: string | number | boolean" for p in query) + " }"
    body_type = f"{body[1]}.{body[2]}" if body else "never"
    lines.append(f"  {oid}: {{ body: {body_type}; response: {response_type}; path: {paths_type}; query: {query_type} }};")
    metadata[oid] = {"method": method, "path": route, "family": "ui", "body": [[body[0], body[2]]] if body else [], "response": response,
                     "multipart": False, "stream": False, "requiredHeaders": ["Idempotency-Key"] if method == "POST" else [],
                     "maxResponseBytes": (256 if oid in {"getFullComparison", "getComparisonDiff", "getReportBundle", "getWholeLifeReportBundle"} else 64 if oid in {"getFullScenarioRevision", "getReportManifest", "getWholeLifeReportManifest"} else 4) * 1024 * 1024}
runtime_routes = [
    ("getWholeLifePolicyBindingPage", "GET", "/runtime/whole-life/0.1.0/policies/{id}/bindings/{kind}", "PolicyRt.PolicyBindingPage", ["policy_rt", "PolicyBindingPage"], ["id", "kind"], ["cursor", "limit"], None),
    ("configureWholeLifePolicy", "POST", "/runtime/whole-life/0.1.0/projects/{project_id}/policies", "WholeLife.ExtensionPolicy", ["whole_life", "ExtensionPolicy"], ["project_id"], [], ["whole_life_rt", "WholeLifeRt", "PolicyConfigureRequest"]),
]
for oid, method, route, response_type, response, params, query, body in runtime_routes:
    paths_type = "{ " + "; ".join(f"{json.dumps(p)}: string" for p in params) + " }"
    query_type = "{ " + "; ".join(f"{json.dumps(p)}?: string | number | boolean" for p in query) + " }"
    body_type = f"{body[1]}.{body[2]}" if body else "never"
    lines.append(f"  {oid}: {{ body: {body_type}; response: {response_type}; path: {paths_type}; query: {query_type} }};")
    metadata[oid] = {"method": method, "path": route, "family": "whole_life_rt" if body else "policy_rt", "body": [[body[0], body[2]]] if body else [], "response": response,
                     "multipart": False, "stream": False, "requiredHeaders": ["If-Match", "Idempotency-Key"] if method == "POST" else [], "maxResponseBytes": 4 * 1024 * 1024}
epd_routes = [
    ("listEpdNormalizationContexts", "GET", "/runtime/epd/0.1.0/projects/{project_id}/contexts", "ContextPage", ["project_id"], ["cursor", "limit", "source_artifact_id"], None),
    ("createEpdNormalizationContext", "POST", "/runtime/epd/0.1.0/projects/{project_id}/contexts", "ContextDetails", ["project_id"], [], "ContextInput"),
    ("getEpdNormalizationContext", "GET", "/runtime/epd/0.1.0/contexts/{id}", "ContextDetails", ["id"], [], None),
    ("reviewEpdNormalizationContext", "POST", "/runtime/epd/0.1.0/contexts/{id}/reviews", "ContextDetails", ["id"], [], "ReviewInput"),
]
for oid, method, route, response, params, query, body in epd_routes:
    paths_type = "{ " + "; ".join(f"{json.dumps(p)}: string" for p in params) + " }"
    query_type = "{ " + "; ".join(f"{json.dumps(p)}?: string | number | boolean" for p in query) + " }"
    lines.append(f"  {oid}: {{ body: {'EpdRt.' + body if body else 'never'}; response: EpdRt.{response}; path: {paths_type}; query: {query_type} }};")
    metadata[oid] = {"method": method, "path": route, "family": "epd_rt", "body": [["epd_rt", body]] if body else [], "response": ["epd_rt", response],
                     "multipart": False, "stream": False, "requiredHeaders": ["If-Match", "Idempotency-Key"] if method == "POST" else [], "maxResponseBytes": 4 * 1024 * 1024}
extra_runtime_routes = [
    ("getIfcQuantityDerivation", "GET", "/runtime/ifc/0.1.0/quantity-derivations/{quantity_id}", ["quantity_id"], "ifc_rt", "IfcRt", None, "IfcRt.QuantityDerivationProof", ["ifc_rt", "QuantityDerivationProof"], False),
    ("interpretIfcQuantity", "POST", "/runtime/ifc/0.1.0/projects/{project_id}/quantity-interpretations", ["project_id"], "ifc_rt", "IfcRt", "QuantityInterpretationInput", "IfcRt.QuantityInterpretationReceipt", ["ifc_rt", "QuantityInterpretationReceipt"], False),
    ("getIfcQuantityInterpretation", "GET", "/runtime/ifc/0.1.0/quantity-interpretations/{id}", ["id"], "ifc_rt", "IfcRt", None, "IfcRt.QuantityInterpretationReceipt", ["ifc_rt", "QuantityInterpretationReceipt"], False),
    ("createIfcReplacementPreview", "POST", "/runtime/ifc/0.1.0/projects/{project_id}/replacement-previews", ["project_id"], "ifc_rt", "IfcRt", "ReplacementPreviewInput", "IfcRt.ReplacementPreview", ["ifc_rt", "ReplacementPreview"], False),
    ("getIfcReplacementPreview", "GET", "/runtime/ifc/0.1.0/replacement-previews/{id}", ["id"], "ifc_rt", "IfcRt", None, "IfcRt.ReplacementPreview", ["ifc_rt", "ReplacementPreview"], False),
    ("proposeIfcIdentityMapping", "POST", "/runtime/ifc/0.1.0/replacement-previews/{id}/identity-mappings", ["id"], "ifc_rt", "IfcRt", "IdentityMappingInput", "IfcRt.IdentityMappingRevision", ["ifc_rt", "IdentityMappingRevision"], False),
    ("getIfcIdentityMapping", "GET", "/runtime/ifc/0.1.0/identity-mappings/{id}", ["id"], "ifc_rt", "IfcRt", None, "IfcRt.IdentityMappingRevision", ["ifc_rt", "IdentityMappingRevision"], False),
    ("confirmIfcIdentityMapping", "POST", "/runtime/ifc/0.1.0/identity-mappings/{id}/confirm", ["id"], "ifc_rt", "IfcRt", "MappingConfirmInput", "IfcRt.IdentityMappingRevision", ["ifc_rt", "IdentityMappingRevision"], False),
    ("commitIfcReplacement", "POST", "/runtime/ifc/0.1.0/replacement-previews/{id}/commit", ["id"], "ifc_rt", "IfcRt", "ReplacementCommitInput", "Base.AsyncOperation", ["base", "AsyncOperation"], False),
    ("getIfcReplacementReceipt", "GET", "/runtime/ifc/0.1.0/replacement-receipts/{id}", ["id"], "ifc_rt", "IfcRt", None, "IfcRt.ReplacementReceipt", ["ifc_rt", "ReplacementReceipt"], False),
    ("authorInventoryDeclaration", "POST", "/runtime/completeness/0.1.0/projects/{project_id}/declarations", ["project_id"], "inventory_rt", "InventoryRt", "Input", "InventoryRt.Receipt", ["inventory_rt", "Receipt"], False),
    ("getInventoryDeclaration", "GET", "/runtime/completeness/0.1.0/declarations/{id}", ["id"], "inventory_rt", "InventoryRt", None, "InventoryRt.Receipt", ["inventory_rt", "Receipt"], False),
    ("prepareIfcReplacementImport", "POST", "/runtime/ifc/0.1.0/projects/{project_id}/replacement-imports", ["project_id"], "ifc_rt", "IfcRt", "ReplacementImportOptions", "Base.AsyncOperation", ["base", "AsyncOperation"], True),
]
for oid, method, route, params, family, namespace, body, response_type, response, multipart in extra_runtime_routes:
    paths_type = "{ " + "; ".join(f"{json.dumps(p)}: string" for p in params) + " }"
    body_type = f"{namespace}.{body}" if body else "never"
    lines.append(f"  {oid}: {{ body: {body_type}; response: {response_type}; path: {paths_type}; query: {{}} }};")
    metadata[oid] = {"method": method, "path": route, "family": family, "body": [[family, body]] if body else [], "response": response,
                     "multipart": multipart, "stream": False, "requiredHeaders": ["If-Match", "Idempotency-Key"] if method == "POST" else [], "maxResponseBytes": 16 * 1024 * 1024}
epd_set_routes = [
    ('listEpdSourceSets', 'GET', '/runtime/epd-source-sets/0.1.0/projects/{project_id}/source-sets', 'project_id', None, 'SourceSetPage'),
    ('createEpdSourceSet', 'POST', '/runtime/epd-source-sets/0.1.0/projects/{project_id}/source-sets', 'project_id', 'SourceSetInput', 'SourceSetDetails'),
    ('getEpdSourceSet', 'GET', '/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}', 'source_set_id', None, 'SourceSetDetails'),
    ('reviewEpdSourceSet', 'POST', '/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}/reviews', 'source_set_id', 'SourceSetReviewInput', 'SourceSetDetails'),
    ('recordEpdProgrammeStatus', 'POST', '/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}/programme-status', 'source_set_id', 'ProgrammeStatusInput', 'SourceSetDetails'),
]
for oid, method, route, param, body, response in epd_set_routes:
    query = '{ cursor?: string; limit?: number }' if oid == 'listEpdSourceSets' else '{}'
    lines.append(f'  {oid}: {{ body: {"EpdSetRt." + body if body else "never"}; response: EpdSetRt.{response}; path: {{ {param}: string }}; query: {query} }};')
    metadata[oid] = {'method': method, 'path': route, 'family': 'epd_set_rt', 'body': [['epd_set_rt', body]] if body else [],
                     'response': ['epd_set_rt', response], 'multipart': False, 'stream': False,
                     'requiredHeaders': ['If-Match', 'Idempotency-Key'] if method == 'POST' else [], 'maxResponseBytes': 16 * 1024 * 1024}
lines.append('  getPhysicalPreviewRecords: { body: never; response: PhysicalRt.PhysicalRecordPage; path: { preview_id: string }; query: { kind: "flow" | "source_line"; cursor?: string; limit?: number } };')
lines.append('  writePhysicalLifecycleResource: { body: PhysicalRt.PhysicalLifecycleResourceWrite; response: Base.RevisionedResource; path: { project_id: string }; query: {} };')
lines.append('  getTransportAllocationPage: { body: never; response: PhysicalRt.TransportAllocationPage; path: { snapshot_id: string; stable_line_key: string }; query: { result_hash: string; cursor?: string; limit?: number } };')
lines.append('  uploadOperationalEnergySource: { body: Uint8Array<ArrayBuffer>; response: EnergyRt.SourceUploadResult; path: { project_id: string }; query: {} };')
lines.append('  getOperationalEnergySourceChecks: { body: never; response: EnergyRt.SourceChecksView; path: { snapshot_id: string }; query: {} };')
for oid, method, route, key, request, response in [
    ('prepareAverageReplacement', 'POST', '/runtime/average-replacements/0.1.0/projects/{project_id}/proposals', 'project_id', 'PrepareRequest', 'PreparedCandidate'),
    ('getAverageReplacementProposal', 'GET', '/runtime/average-replacements/0.1.0/proposals/{proposal_id}', 'proposal_id', None, 'PreparedCandidate'),
    ('bindAverageReplacement', 'POST', '/runtime/average-replacements/0.1.0/projects/{project_id}/bindings', 'project_id', 'BindRequest', 'Binding'),
    ('getAverageReplacementBinding', 'GET', '/runtime/average-replacements/0.1.0/bindings/{binding_id}', 'binding_id', None, 'Binding'),
    ('getAverageReplacementAttributions', 'GET', '/runtime/average-replacements/0.1.0/snapshots/{snapshot_id}/period-attributions', 'snapshot_id', None, 'PeriodAttributionView'),
]:
    body = 'AverageRt.' + request if request else 'never'
    lines.append(f'  {oid}: {{ body: {body}; response: AverageRt.{response}; path: {{ {key}: string }}; query: {{}} }};')
    metadata[oid] = {'method': method, 'path': route, 'family': 'average_rt',
        'body': [['average_rt', request]] if request else [], 'response': ['average_rt', response],
        'multipart': False, 'stream': False,
        'requiredHeaders': ['If-Match', 'Idempotency-Key'] if request else [],
        'maxResponseBytes': (4 if response == 'PeriodAttributionView' else 16) * 1024 * 1024}
lines.append('  writeDeclaredMaintenanceBinding: { body: MaintenanceRt.BindingWrite; response: MaintenanceRt.BindingDetails; path: { project_id: string }; query: {} };')
lines.append('  getDeclaredMaintenanceBinding: { body: never; response: MaintenanceRt.BindingDetails; path: { id: string }; query: {} };')
lines.append('  listDeclaredMaintenanceSources: { body: never; response: MaintenanceRt.SourceSelectionPage; path: { project_id: string }; query: { kind: "aggregate" | "equipment" | "event" | "factor"; cursor?: string; limit?: number } };')
metadata['listDeclaredMaintenanceSources'] = {'method': 'GET', 'path': '/runtime/maintenance/0.1.0/projects/{project_id}/binding-sources',
    'family': 'maintenance_rt', 'body': [], 'response': ['maintenance_rt', 'SourceSelectionPage'], 'multipart': False, 'stream': False, 'requiredHeaders': [], 'maxResponseBytes': 4*1024*1024}
metadata['writeDeclaredMaintenanceBinding'] = {'method': 'POST', 'path': '/runtime/maintenance/0.1.0/projects/{project_id}/bindings',
    'family': 'maintenance_rt', 'body': [['maintenance_rt', 'BindingWrite']], 'response': ['maintenance_rt', 'BindingDetails'], 'multipart': False, 'stream': False, 'requiredHeaders': ['If-Match', 'Idempotency-Key'], 'maxResponseBytes': 16*1024*1024}
metadata['getDeclaredMaintenanceBinding'] = {'method': 'GET', 'path': '/runtime/maintenance/0.1.0/bindings/{id}',
    'family': 'maintenance_rt', 'body': [], 'response': ['maintenance_rt', 'BindingDetails'], 'multipart': False, 'stream': False, 'requiredHeaders': [], 'maxResponseBytes': 16*1024*1024}
metadata['getTransportAllocationPage'] = {'method': 'GET', 'path': '/runtime/physical/0.1.0/calculations/{snapshot_id}/transport-allocations/{stable_line_key}',
    'family': 'physical_rt', 'body': [], 'response': ['physical_rt', 'TransportAllocationPage'], 'multipart': False, 'stream': False, 'requiredHeaders': [], 'maxResponseBytes': 4*1024*1024}
metadata['uploadOperationalEnergySource'] = {'method': 'POST', 'path': '/runtime/energy-models/0.1.0/projects/{project_id}/sources',
    'family': 'energy_rt', 'body': [], 'response': ['energy_rt', 'SourceUploadResult'], 'multipart': False, 'stream': False, 'requiredHeaders': ['If-Match', 'Idempotency-Key'], 'maxResponseBytes': 4*1024*1024}
metadata['getOperationalEnergySourceChecks'] = {'method': 'GET', 'path': '/runtime/energy-models/0.1.0/snapshots/{snapshot_id}/source-checks',
    'family': 'energy_rt', 'body': [], 'response': ['energy_rt', 'SourceChecksView'], 'multipart': False, 'stream': False, 'requiredHeaders': [], 'maxResponseBytes': 4*1024*1024}
metadata['getPhysicalPreviewRecords'] = {'method': 'GET', 'path': '/runtime/physical/0.1.0/change-previews/{preview_id}/physical-records',
    'family': 'physical_rt', 'body': [], 'response': ['physical_rt', 'PhysicalRecordPage'], 'multipart': False, 'stream': False, 'requiredHeaders': [], 'maxResponseBytes': 16*1024*1024}
metadata['writePhysicalLifecycleResource'] = {'method': 'POST', 'path': '/runtime/physical/0.1.0/projects/{project_id}/lifecycle-resources',
    'family': 'physical_rt', 'body': [['physical_rt', 'PhysicalLifecycleResourceWrite']], 'response': ['base', 'RevisionedResource'], 'multipart': False, 'stream': False, 'requiredHeaders': ['If-Match', 'Idempotency-Key'], 'maxResponseBytes': 16*1024*1024}
source_routes = [
    ('getSourceRetrievalCapabilities', '/runtime/sources/0.1.0/capabilities', None, 'Capabilities'),
    ('getSourceRetrieval', '/runtime/sources/0.1.0/retrievals/{source_id}', 'source_id', 'Receipt'),
]
for oid, route, param, response in source_routes:
    path_type = '{ ' + param + ': string }' if param else '{}'
    lines.append(f'  {oid}: {{ body: never; response: SourceRt.{response}; path: {path_type}; query: {{}} }};')
    metadata[oid] = {'method': 'GET', 'path': route, 'family': 'source_rt', 'body': [], 'response': ['source_rt', response],
                     'multipart': False, 'stream': False, 'requiredHeaders': [], 'maxResponseBytes': 32768}
ifc_routes = [
    ("interpretIfcMaterial", "POST", "/runtime/ifc/0.1.0/projects/{project_id}/interpretations", ["project_id"], "Input"),
    ("getIfcInterpretation", "GET", "/runtime/ifc/0.1.0/interpretations/{id}", ["id"], None),
]
for oid, method, route, params, body in ifc_routes:
    paths_type = "{ " + "; ".join(f"{json.dumps(p)}: string" for p in params) + " }"
    lines.append(f"  {oid}: {{ body: {'IfcRt.' + body if body else 'never'}; response: IfcRt.Receipt; path: {paths_type}; query: {{}} }};")
    metadata[oid] = {"method": method, "path": route, "family": "ifc_rt", "body": [["ifc_rt", body]] if body else [], "response": ["ifc_rt", "Receipt"],
                     "multipart": False, "stream": False, "requiredHeaders": ["If-Match", "Idempotency-Key"] if method == "POST" else [], "maxResponseBytes": 4 * 1024 * 1024}
lines += ["}", "export const frozenOperationIds = " + json.dumps(frozen_ids) + " as const;", "export const operations = " + json.dumps(metadata, ensure_ascii=False, indent=2) + " as const;", "export type OperationId = keyof Operations;"]
(APP / "src/api/operations.ts").parent.mkdir(parents=True, exist_ok=True)
(APP / "src/api/operations.ts").write_text("\n".join(lines) + "\n")
# Copied frozen schema definitions support structured forms, without remote schema fetch.
schema_data = {f: json.loads((p.parent / "schemas/domain.schema.json").read_text()) for f, _, p in SPECS}
(APP / "src/api/form-schemas.json").write_text(json.dumps(schema_data, ensure_ascii=False, separators=(",", ":")) + "\n")
print(f"Generated {len(metadata)} total operations: {len(frozen_ids)} frozen, {len(ui_routes)} UI, {len(runtime_routes)} whole-life, {len(epd_routes)} EPD contexts, {len(epd_set_routes)} EPD source sets, {len(ifc_routes)+sum(row[4]=='ifc_rt' for row in extra_runtime_routes)} IFC, {sum(row[4]=='inventory_rt' for row in extra_runtime_routes)} inventory, {len(source_routes)} source, 3 physical, 2 operational-energy 3 declared-maintenance and 5 legacy + 10 v2 average-replacement + 8 water-cycle + 2 explicit review-batch runtime routes.")
