"""Record real package checks and their exact source boundary. No deployment."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import time
from datetime import datetime, timezone
from pathlib import Path

APP = Path(__file__).resolve().parents[1]
ROOT = APP.parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--oracle", required=True, type=Path)
parser.add_argument("--review-oracle", required=True, type=Path)
parser.add_argument("--output-dir", type=Path, default=APP / "validation")
args = parser.parse_args()
OUTPUT = args.output_dir.resolve()
OUTPUT.relative_to(APP / "validation")
OUTPUT.mkdir(parents=True, exist_ok=True)


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


excluded = {"node_modules", "dist", "validation", "test-results", "test-results-connected", "playwright-report", ".git"}


def app_sources() -> list[dict]:
    return [{"path": str(path.relative_to(APP)), "bytes": path.stat().st_size, "sha256": digest(path)}
            for path in sorted(APP.rglob("*")) if path.is_file()
            and not excluded.intersection(path.relative_to(APP).parts) and path.suffix != ".tsbuildinfo"]


def shared_sources() -> dict[str, str]:
    paths = [ROOT / "implementation/contracts/ui-0.1.0.schema.json"]
    paths.extend(ROOT / entry["path"] for entry in json.loads((ROOT / "packages/contracts/generated/manifest.json").read_text())["source_files"])
    paths.extend(ROOT / "tests/document-parsers/fixtures" / name for name in [
        "quantity-ifc4.ifc", "quantity-ifc4-stored.ifczip", "quantity-ifc4-deflated.ifczip",
    ])
    paths.extend(p for p in (ROOT / "packages/contracts").rglob("*") if p.is_file()
                 and p.suffix in {".ts", ".json"} and not {"node_modules", "dist", "validation"}.intersection(p.relative_to(ROOT).parts))
    return {str(path.relative_to(ROOT)): digest(path) for path in sorted(set(paths))}


checks: list[dict] = []


def run(name: str, command: list[str]) -> None:
    start = time.monotonic()
    result = subprocess.run(command, cwd=APP, capture_output=True, text=True)
    log = OUTPUT / f"{name}.log"
    log.write_text(result.stdout + result.stderr)
    checks.append({"name": name, "command": command, "exit_code": result.returncode,
                   "duration_seconds": round(time.monotonic() - start, 3),
                   "log": str(log.relative_to(APP)), "log_sha256": digest(log)})
    print(f"{name}: exit={result.returncode}", flush=True)


generated = [APP / "src/api/operations.ts", APP / "src/api/form-schemas.json",
             APP / "src/api/validators.generated.mjs", APP / "src/api/validators.generated.d.mts"]
run("shared-contract-build", ["npm", "--prefix", "../../packages/contracts", "run", "build"])
before = {str(path.relative_to(APP)): digest(path) for path in generated}
run("generated-api", ["python3", "tools/generate_api.py"])
run("generated-validators", ["npm", "run", "generate:validators"])
after = {str(path.relative_to(APP)): digest(path) for path in generated}
if before != after:
    checks.append({"name": "generated-api-stable", "exit_code": 1,
                   "reason": "Generated sources changed; review and rerun verification."})
else:
    checks.append({"name": "generated-api-stable", "exit_code": 0})

source_before = app_sources()
shared_before = shared_sources()
oracles_before = {str(path.resolve()): digest(path) for path in [args.oracle, args.review_oracle]}
physical_fixture = Path(os.environ["BC_PHYSICAL_NATIVE_FIXTURE"]).resolve() if os.environ.get("BC_PHYSICAL_NATIVE_FIXTURE") else None
physical_fixture_names = ["physical-prospective-preview.json", "transport-snapshot.json",
                          "physical-full-flow-page.json", "physical-full-source-line-page.json",
                          "physical-preview-document.json"]
physical_fixture_before = {name: digest(physical_fixture / name) for name in physical_fixture_names} if physical_fixture else {}

for name, command in [
    ("typecheck", ["npm", "run", "typecheck"]),
    ("unit", ["npm", "test"]),
    ("format", ["npm", "run", "format:check"]),
    ("build", ["npm", "run", "build"]),
    ("browser-contract", ["npm", "run", "test:browser"]),
    ("canonical-c-oracle", ["npm", "run", "test:oracle", "--", str(args.oracle.resolve())]),
    ("review-c-oracle", ["npm", "run", "test:review-oracle", "--", str(args.review_oracle.resolve())]),
]:
    run(name, command)

screenshots: list[dict] = []
for name in ["inventory-desktop.png", "results-desktop.png", "scope-mobile.png", "configuration-mobile.png",
             "pdf-viewer-desktop.png", "ifc-viewer-desktop.png", "pdf-evidence-app.png",
             "ifc-inventory-app.png", "pdf-evidence-mobile.png", "alternative-desktop.png", "comparison-desktop.png",
             "epd-context-desktop.png", "epd-context-mobile.png", "ifc-interpretation-mobile.png",
             "ifc-raw-source-desktop.png", "ifc-raw-source-mobile.png"]:
    source = APP / "test-results" / name
    if source.is_file():
        destination = OUTPUT / "screenshots" / name
        destination.parent.mkdir(exist_ok=True)
        shutil.copyfile(source, destination)
        screenshots.append({"path": str(destination.relative_to(APP)), "sha256": digest(destination)})

transport_source = APP / "test-results/local-cookie-transport.json"
transport_destination = OUTPUT / "local-cookie-transport.json"
if transport_source.is_file():
    shutil.copyfile(transport_source, transport_destination)
else:
    checks.append({"name": "local-cookie-transport-proof", "exit_code": 1,
                   "reason": "The real local HTTP browser probe did not emit its evidence."})

sources = app_sources()
shared_after = shared_sources()
oracles_after = {str(path.resolve()): digest(path) for path in [args.oracle, args.review_oracle]}
physical_fixture_after = {name: digest(physical_fixture / name) for name in physical_fixture_names} if physical_fixture else {}
sources_unchanged = sources == source_before and shared_after == shared_before and all(
    digest(Path(path)) == sha for path, sha in oracles_before.items()) and physical_fixture_after == physical_fixture_before
source_before_map = {row["path"]: row for row in source_before}
source_after_map = {row["path"]: row for row in sources}
checks.append({"name": "source-boundary-stable", "exit_code": 0 if sources_unchanged else 1})

contracts = []
for relative in [
    "specification/openapi.yaml", "specification/schemas/domain.schema.json",
    "specification/extensions/whole-life-inputs-0.3.0/openapi.yaml",
    "specification/extensions/whole-life-inputs-0.3.0/schemas/domain.schema.json",
    "specification/extensions/quantity-imports-0.2.0/openapi.yaml",
    "specification/extensions/quantity-imports-0.2.0/schemas/domain.schema.json",
]:
    contracts.append({"path": relative, "sha256": digest(ROOT / relative)})

operation_source = (APP / "src/api/operations.ts").read_text()
operation_inventory = json.loads(re.search(
    r"export const operations = (\{.*\}) as const;", operation_source, re.S).group(1))
frozen_ids = json.loads(re.search(
    r"export const frozenOperationIds = (\[.*?\]) as const;", operation_source, re.S).group(1))
runtime_prefixes = {"whole_life": "/runtime/whole-life/", "epd": "/runtime/epd/",
                    "epd_source_sets": "/runtime/epd-source-sets/", "ifc": "/runtime/ifc/",
                    "inventory": "/runtime/completeness/", "sources": "/runtime/sources/",
                    "physical": "/runtime/physical/", "operational_energy": "/runtime/energy-models/",
                    "declared_maintenance": "/runtime/maintenance/", "average_replacements": "/runtime/average-replacements/",
                    "water_cycles": "/runtime/water-cycles/", "review_batches": "/runtime/review-batches/"}
runtime_counts = {name: sum(value["path"].startswith(prefix) for value in operation_inventory.values())
                  for name, prefix in runtime_prefixes.items()}
ui_count = sum(value["path"].startswith("/ui/") for value in operation_inventory.values())
checks.append({"name": "operation-inventory-coverage", "exit_code": int(
    len(frozen_ids) + ui_count + sum(runtime_counts.values()) != len(operation_inventory))})

proof = {
    "recorded_at": datetime.now(timezone.utc).isoformat(),
    "layer": "local_frontend", "status": "passed" if all(c["exit_code"] == 0 for c in checks) else "failed",
    "exact_operations": len(frozen_ids), "additive_ui_operations": ui_count,
    "additive_runtime_operations": runtime_counts,
    "total_operations": len(operation_inventory),
    "static_validator_views": json.loads((ROOT / "packages/contracts/generated/manifest.json").read_text())["generated_views"],
    "contract_revisions": {"base": "0.3.0", "whole_life": "0.3.0", "quantity": "0.2.0", "ui": "0.1.0", "epd_rt": "0.1.0", "epd_set_rt": "0.1.0", "ifc_rt": "0.1.0", "inventory_rt": "0.1.0", "source_rt": "0.1.0", "export_rt": "0.1.0", "physical_rt": "0.1.0", "energy_rt": "0.1.0", "maintenance_rt": "0.1.0", "average_rt": "0.1.0", "average_v2_rt": "0.2.0", "water_cycle_rt": "0.1.0", "review_batch_rt": "0.1.0"},
    "generated_contract_manifest_sha256": digest(ROOT / "packages/contracts/generated/manifest.json"),
    "checks": checks, "source_files": sources, "frozen_contract_files": contracts,
    "sources_unchanged": sources_unchanged, "shared_source_files": shared_before,
    "source_files_before": source_before,
    "source_drift": [path for path in sorted(source_before_map.keys() | source_after_map.keys())
                     if source_before_map.get(path) != source_after_map.get(path)],
    "shared_source_files_after": shared_after,
    "oracle_files_before": oracles_before, "oracle_files_after": oracles_after,
    "retained_native_physical_fixture": {"directory": str(physical_fixture),
                                          "sha256_before": physical_fixture_before,
                                          "sha256_after": physical_fixture_after} if physical_fixture else None,
    "c_oracle": {"path": str(args.oracle.resolve()), "sha256": digest(args.oracle)},
    "review_c_oracle": {"path": str(args.review_oracle.resolve()), "sha256": digest(args.review_oracle)},
    "review_recipe_sha256": digest(ROOT / "packages/scenarios/src/review.c"),
    "local_cookie_transport": {"path": str(transport_destination.relative_to(APP)), "sha256": digest(transport_destination)} if transport_source.is_file() else None,
    "shared_schema_registry_sha256": digest(ROOT / "packages/contracts/generated/schemas.ts"),
    "viewer_fixtures": json.loads((APP / "tests/viewers/fixtures/manifest.json").read_text()),
    "screenshots": screenshots,
    "proof_boundaries": [
        "Unit tests use actual frozen schemas and records.",
        "Canonical tests execute the actual compiled C oracle, including Unicode/NUL and EXT state cases.",
        "Review dependencies execute the actual C scenario driver for all five subject types and five rejection cases.",
        "C raw integer canonicalisation is wider than browser safe-integer transport; the distinction is explicit.",
        "Product browser tests use Playwright route interception and separate test-only entries, not live C/PostgreSQL acceptance.",
        "An isolated real local HTTP public probe proves browser cookie transport for same-origin JSON/artifacts/events with a mandatory header; it has no security identity, session or application data.",
        "The public cookie marker and header marker are static test constants; the probe proves neither Cloudflare Access nor OIDC acceptance.",
        "Accepted quantity/factor proposals retain exact values and immutable history; only a separately checked exact ReviewDecision enables the local next action.",
        "Bounded UI summaries retain full-record hashes; exact line/coverage/review pages are checked against their immutable pins. Full DAG reads are explicit user actions.",
        "Product alternatives use exact selected historical source pins and actual current reviews; no current-slot reconstruction is used.",
        "Comparison summaries and paged alignment bind immutable comparison hashes; explicit byte downloads are bounded and cancellable.",
        "Report readers verify the selected project/workspace and exact source result pin before displaying download controls. Raw integrity manifests are bounded to 16 MiB and ZIPs to 256 MiB, byte-SHA checked and cancellable; individual exports remain available when ZIP is unavailable.",
        "Assessment approval requires all actual frozen review IDs, verified review hashes, current heads and explicit acknowledgement; the C API remains authoritative for roles and freshness.",
        "Typed EXT acceptance and proof reviews retain their real namespace/kind and whole-life canonical hashes; they are never rewritten as BASE decisions.",
        "Structured EPD authoring uses exact source identity and explicit method/unit/module bindings; stale review CAS and Project-before-Context normalization checks preserve user intent.",
        "IFC interpretation preserves the selected source quantity and exact Project/dataset/model/material/resource pins, explicitly confirms inclusion or exclusion, and checks receipt hashes, source artifacts and publication shape. The actual C API remains authoritative for both memberships, source bytes and current reviews.",
        "PDF.js and Fragments render actual local bytes; renderer, raycast and worker responses are not mocked.",
        "Self-authored IFC is converted by pinned browser-tooling libraries for test data, not the native server adapter.",
        "Strict same-origin CSP tests omit unsafe-eval; browser validators are build-generated Ajv standalone functions.",
        "The actual production entry shows a configuration error without existing OIDC references.",
        "No identity realm/client/credential was created or modified. No external AI or deployment was run.",
    ],
    "not_verified": [
        "Real configured Keycloak login, logout/expiry and project-role acceptance.",
        "This frontend proof is separate from the actual C/private-PG connected workflow recorded in connected-workflow.json; neither establishes production identity acceptance.",
        "Real-source EPD/IFC quality, operational capacity and production deployment.",
    ],
    "remaining_frontend_scope": [
        "Advanced scenario/EXT inputs use generated structured forms; real-domain usability and full screen acceptance still require integration review.",
    ],
}
(OUTPUT / "frontend.json").write_text(json.dumps(proof, ensure_ascii=False, indent=2) + "\n")
print(f"{OUTPUT / 'frontend.json'}: {proof['status']}")
raise SystemExit(0 if proof["status"] == "passed" else 1)
