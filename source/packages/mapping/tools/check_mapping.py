#!/usr/bin/env python3
"""Actual C mapping engine checks using independently authored synthetic domain records.

No fixture is a production data source. Review dependency expectations use the
existing independent Python oracle and are compared with the native C helper.
"""
from __future__ import annotations
import argparse
import copy
from datetime import datetime, timezone
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import uuid

ROOT = Path(__file__).resolve().parents[3]
sys.dont_write_bytecode = True

def source_manifest():
    paths = [p for p in (ROOT / "packages/mapping").rglob("*") if p.is_file() and
             "validation" not in p.parts and "__pycache__" not in p.parts]
    for directory in ["packages/domain", "packages/calculation", "packages/contracts", "packages/scenarios"]:
        paths.extend(p for p in (ROOT / directory).rglob("*") if p.is_file() and p.suffix in [".c", ".h", ".inc", ".json"])
    paths.extend(ROOT / p for p in ["tools/check_scenarios.py", "tools/check_calculation.py", "scripts/validate_specification.py", "scripts/validate_extensions_v0_3.py"])
    return {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(set(paths))}

def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result

scenarios = module("mapping_scenario_oracle", ROOT / "tools/check_scenarios.py")
core = scenarios.core

def uid(label):
    return str(uuid.uuid5(uuid.NAMESPACE_URL, "mapping-native-fixture:" + label))

def fixture():
    b = json.loads((ROOT / "specification/examples/valid-input-bundle.json").read_text())
    b["mapping_rules"][0]["conditions"] = [{"field": "unit_dimension", "operator": "eq", "value": "volume"}]
    return b

def source(b):
    s = scenarios.reviewed(copy.deepcopy(b))
    s["records"] = [r for r in s["records"] if r["definition"] != "MappingDecision" and not
                    (r["definition"] == "ReviewDecision" and r["record"]["approval_scope"] == "mapping")]
    s["request"] = {"scenario_revision_id": s["scenario_revision"]["id"],
                    "mapping_rule_revision_ids": [r["record"]["id"] for r in s["records"] if r["definition"] == "MappingRule"],
                    "material_use_ids": [r["record"]["id"] for r in s["records"] if r["definition"] == "MaterialUseRevision"],
                    "reason": "Explicit synthetic native mapping compatibility test"}
    return s

def record(s, kind):
    return next(r["record"] for r in s["records"] if r["definition"] == kind)

def identity_fixture(kind="product", second=False):
    b = fixture()
    product = b["product_revisions"][0]
    if second:
        product = copy.deepcopy(product)
        product.update(id=uid("catalogue-product-b"), product_id=uid("catalogue-product-identity-b"),
                       product_variant_id=uid("catalogue-variant-b"), name="Synthetic explicitly selected product B")
        product["reference_basis"]["product_variant_id"] = product["product_variant_id"]
        b["product_revisions"].append(product)
        impact = copy.deepcopy(b["factor_observations"][0])
        impact.update(id=uid("catalogue-impact-b"), product_variant_id=product["product_variant_id"], value="80")
        impact["reference_basis"]["product_variant_id"] = product["product_variant_id"]
        b["factor_observations"].append(impact)
        for section_kind, value in [("product", product), ("impact", impact)]:
            next(section for section in b["dataset_manifests"][0]["sections"] if section["kind"] == section_kind)["record_refs"].append(
                {"id":value["id"],"content_hash":value["content_hash"]})
        extra = copy.deepcopy(b["source_artifacts"][0]); extra["artifact_id"] = uid("uncited-catalogue-artifact")
        b["source_artifacts"].append(extra)
        source_ref = copy.deepcopy(b["dataset_manifests"][0]["artifacts"][0])
        source_ref.update(artifact_id=extra["artifact_id"],role="other",content_url="/api/v1/artifacts/"+extra["artifact_id"]+"/content")
        b["dataset_manifests"][0]["artifacts"].append(source_ref)
    if kind == "plant": product["plant_id"] = uid("explicit-catalogue-plant")
    product["properties"].append({"property_id": "library_identity." + kind,
        "property_namespace": "urn:synthetic:reviewed-catalogue", "property_revision": "1",
        "value": "EXPLICIT-CATALOGUE-IDENTITY", "reference_conditions": [],
        "evidence_ids": [b["evidence"][0]["id"]],
        "scaling": {"mode": "forbidden", "validity_conditions": []},
        "test_method": {"kind": "not_applicable", "reason": "Explicit identity assertion; no technical test or normative claim"},
        "applicability": {"conditions": [], "limitations": []}})
    return b, product["id"]

def identity_request(s, product_id, kind="product"):
    product = next(r["record"] for r in s["records"] if r["definition"] == "ProductRevision" and r["record"]["id"] == product_id)
    return {"scenario_revision_id": s["scenario_revision"]["id"],
        "source_revision_id": record(s, "DatasetManifest")["id"],
        "identity": {"namespace": "urn:synthetic:reviewed-catalogue", "identity_kind": kind,
                     "external_id": "EXPLICIT-CATALOGUE-IDENTITY"},
        "proposed_target_revision": {"id": product["id"], "content_hash": product["content_hash"]},
        "material_use_ids": s["request"]["material_use_ids"],
        "reason": "Explicit exact catalogue identity selection; no guessed name or default factor"}

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--binary", required=True, type=Path)
    p.add_argument("--review-binary", type=Path)
    p.add_argument("--output", type=Path)
    p.add_argument("--allocation-check", action="store_true")
    args = p.parse_args()
    env = os.environ.copy()
    env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
    env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
    binary = args.binary.resolve()
    checks = []
    started = time.monotonic()
    source_before = source_manifest()
    counter = 0
    with tempfile.TemporaryDirectory(prefix="bc-mapping-") as td:
        tmp = Path(td)
        def run(value, mode=None, error=None, executable=binary):
            nonlocal counter
            counter += 1
            path = tmp / f"{counter}.json"
            path.write_text(json.dumps(value, ensure_ascii=False))
            result = subprocess.run([str(executable), str(path)] + ([mode] if mode else []),
                                    capture_output=True, text=True, env=env,
                                    timeout=1200 if mode == "allocation-check" else 180)
            if error:
                assert result.returncode != 0 and error in result.stderr, (error, result.returncode, result.stderr[:4000])
                return None
            assert result.returncode == 0, (result.returncode, result.stderr[:6000])
            return json.loads(result.stdout)
        def result_check(preview):
            assert preview["preview_hash"] == core.digest(preview, "preview")
            assert all(r["content_hash"] == core.digest(r) for r in preview["decisions"])
        def unknown(b, requirement=None):
            value = run(source(b)); result_check(value)
            assert not value["committable"] and not any(r["decision"] == "accepted" for r in value["decisions"])
            if requirement:
                assert any(c["requirement_id"] == requirement and c["status"] == "unknown"
                           for d in value["decisions"] for c in d["condition_results"]), value
            return value

        b = fixture(); s = source(b); prepared = run(s); result_check(prepared)
        assert prepared["committable"] and len(prepared["decisions"]) == 1
        assert prepared["decisions"][0]["decision"] == "candidate"
        assert all(c["status"] == "compatible" for c in prepared["decisions"][0]["condition_results"])
        assert prepared == run(s)
        blocked = copy.deepcopy(s); blocked["scenario_revision"]["state"] = "blocked"
        blocked["scenario_revision"]["content_hash"] = core.digest(blocked["scenario_revision"])
        assert run(blocked)["committable"]
        checks.append({"name": "exact baseline and blocked initial baseline produce deterministic compatible candidates, never approval", "status": "PASS"})

        committed_input = copy.deepcopy(s)
        committed_input.update(preview=prepared, command={"preview_hash": prepared["preview_hash"],
                                "accepted_decision_ids": [prepared["decisions"][0]["id"]],
                                "reason": "Reviewer explicitly accepts the displayed exact synthetic compatibility and source values"})
        published = run(committed_input); accepted = published["preview"]["decisions"][0]
        proof = published["reviews"][0]; result_check(published["preview"])
        assert accepted["decision"] == "accepted" and accepted["id"] != prepared["decisions"][0]["id"]
        assert not published["preview"]["committable"] and accepted["review_decision_id"] == proof["id"]
        assert proof["subject_revision"] == {"id": accepted["id"], "content_hash": accepted["content_hash"]}
        assert proof["interpreted_value_hash"] == accepted["content_hash"]
        records = s["records"] + [{"definition": "MethodologyProfileRevision", "record": s["methodology_profile"]}]
        dependencies = scenarios.deps("MappingDecision", accepted, records, s["source_artifacts"])
        assert proof["dependency_hashes"] == dependencies and proof["evidence_ids"]
        if args.review_binary:
            assert run({"definition": "MappingDecision", "subject": accepted, "records": records,
                        "source_artifacts": s["source_artifacts"]}, executable=args.review_binary.resolve()) == dependencies
        assert prepared["decisions"][0]["decision"] == "candidate"
        checks.append({"name": "explicit acceptance creates new sealed decision and exact full-hash ReviewDecision; dependency parity with independent and actual C recipes", "status": "PASS"})

        two = fixture(); second = copy.deepcopy(two["material_uses"][0]); quantity = copy.deepcopy(two["quantity_observations"][0])
        second.update(id=uid("second-material"), physical_scope_id=uid("second-physical-scope"), quantity_observation_id=uid("second-quantity"))
        quantity.update(id=second["quantity_observation_id"], subject_id=second["id"])
        two["material_uses"].append(second); two["quantity_observations"].append(quantity)
        two_sources = source(two); two_preview = run(two_sources); assert two_preview["committable"] and len(two_preview["decisions"]) == 2
        partial = copy.deepcopy(two_sources); partial.update(preview=two_preview,
            command={"preview_hash": two_preview["preview_hash"], "accepted_decision_ids": [two_preview["decisions"][1]["id"]], "reason": "Only this explicitly selected material is approved"})
        partial_result = run(partial)
        assert len(partial_result["preview"]["decisions"]) == len(partial_result["reviews"]) == 1
        assert partial_result["preview"]["decisions"][0]["material_use_id"] == two_preview["decisions"][1]["material_use_id"]
        checks.append({"name": "explicit subset accepts only the selected compatible material and emits exactly its new review", "status": "PASS"})

        for name, field, value in [("property identity", "property_id", "different"),
                                   ("namespace", "property_namespace", "urn:different"),
                                   ("revision", "property_revision", "2")]:
            case = fixture(); case["product_revisions"][0]["properties"][0][field] = value
            unknown(case, "application.synthetic")
        case = fixture(); case["product_revisions"][0]["properties"] = []
        unknown(case, "application.synthetic")
        case = fixture(); case["application_requirements"][0]["requirements"][0]["required_test_method"] = {
            "kind": "declared_test_method", "namespace": "urn:synthetic:tests", "method_id": "actual-method", "revision": "1",
            "evidence_ids": [case["evidence"][0]["id"]]}
        unknown(case, "application.synthetic")
        case = fixture(); case["product_revisions"][0]["properties"][0]["value"] = "different_application"
        assert unknown(case)["decisions"][0]["decision"] == "rejected"
        checks.append({"name": "missing property, exact namespace/revision and test method remain unknown; declared mismatch is incompatible", "status": "PASS"})

        case = fixture(); req = case["application_requirements"][0]["requirements"][0]; prop = case["product_revisions"][0]["properties"][0]
        context_a = {"property_id": "reference.context.a", "property_namespace": "urn:synthetic:context", "property_revision": "1", "operator": "eq", "value": "declared-a", "evidence_ids": [case["evidence"][0]["id"]]}
        context_b = dict(copy.deepcopy(context_a), property_id="reference.context.b", value="declared-b")
        req["reference_conditions"] = [context_a, context_b]
        prop["reference_conditions"] = [copy.deepcopy(context_a), copy.deepcopy(context_b)]
        assert run(source(case))["committable"]
        prop["reference_conditions"] = [copy.deepcopy(context_a), copy.deepcopy(context_a)]
        unknown(case, "application.synthetic")
        case = fixture(); evidence = copy.deepcopy(case["evidence"][0]); evidence["id"] = uid("method-source-evidence"); case["evidence"].append(evidence)
        method = {"kind": "declared_test_method", "namespace": "urn:synthetic:method", "method_id": "actual-declared-method", "revision": "1", "evidence_ids": [evidence["id"]]}
        case["application_requirements"][0]["requirements"][0]["required_test_method"] = copy.deepcopy(method)
        case["product_revisions"][0]["properties"][0]["test_method"] = copy.deepcopy(method)
        method_source = source(case); method_preview = run(method_source); assert method_preview["committable"]
        method_source.update(preview=method_preview, command={"preview_hash": method_preview["preview_hash"], "accepted_decision_ids": [method_preview["decisions"][0]["id"]], "reason": "Explicit exact test-method evidence approval"})
        method_commit = run(method_source)
        method_evidence = next(r["record"] for r in method_source["records"] if r["definition"] == "Evidence" and r["record"]["id"] == evidence["id"])
        assert method_evidence["content_hash"] in method_commit["reviews"][0]["dependency_hashes"]
        assert evidence["id"] in method_commit["reviews"][0]["evidence_ids"]
        checks.append({"name": "reference conjunction cannot replace a missing condition with a duplicate; nested test-method evidence is bound in exact approval", "status": "PASS"})

        case = fixture(); prop = case["product_revisions"][0]["properties"][0]
        req = case["application_requirements"][0]["requirements"][0]
        unit = copy.deepcopy(case["quantity_observations"][0]["unit"])
        prop["value"] = {"value": "1.00000000000000000000000000001", "unit": unit}
        req["comparator"] = "gte"; req["expected"] = {"value": "1.00000000000000000000000000002", "unit": unit}
        assert unknown(case)["decisions"][0]["decision"] == "rejected"
        prop["value"]["value"] = "1.00000000000000000000000000003"
        assert run(source(case))["committable"]
        registry = case["methodology_profile"]["module_registry"]
        registry["units"].append({"unit_id": "litre", "dimension": "volume", "scale_to_si": "0.001", "si_unit_id": "m3"})
        prop["value"] = {"value": "1000", "unit": dict(unit, unit_id="litre")}
        req["expected"]["value"] = "1"
        assert run(source(case))["committable"]
        prop["value"]["value"] = "1000.000000000000000000000000001"
        unknown(case, "application.synthetic")
        checks.append({"name": "decimal thresholds beyond 28 digits compare exactly; registered exact conversion succeeds and inexact conversion stays unknown", "status": "PASS"})

        for field in ["material_name", "classification", "technical_property", "external_product_id", "plant_id"]:
            case = fixture(); case["mapping_rules"][0]["conditions"] = [{"field": field, "operator": "eq", "value": "volume"}]
            unknown(case)
        case = fixture(); case["mapping_rules"][0]["scope"] = "external_identity"
        unknown(case, "mapping.scope")
        library = copy.deepcopy(s)
        library["request"] = {"scenario_revision_id": s["scenario_revision"]["id"], "source_revision_id": uid("library-source"),
                              "identity": {"namespace": "urn:synthetic:library", "identity_kind": "product", "external_id": "actual-unresolved"},
                              "proposed_target_revision": {"id": b["product_revisions"][0]["id"], "content_hash": "0" * 64},
                              "material_use_ids": s["request"]["material_use_ids"], "reason": "No binding may be invented"}
        run(library, error="LIBRARY_SOURCE_UNRESOLVED")
        checks.append({"name": "absent source selectors and external library provenance cannot be guessed from target metadata", "status": "PASS"})

        for identity_kind in ["product", "variant", "plant"]:
            identity_bundle, product_id = identity_fixture(identity_kind)
            exact = source(identity_bundle); exact["request"] = identity_request(exact, product_id, identity_kind)
            candidate = run(exact); result_check(candidate)
            assert candidate["committable"] and candidate["library_identity"] == exact["request"]["identity"]
            assert all(c["status"] == "compatible" for c in candidate["decisions"][0]["condition_results"])
            accepted_input = copy.deepcopy(exact)
            accepted_input.update(preview=candidate, command={"preview_hash": candidate["preview_hash"],
                "accepted_decision_ids": [candidate["decisions"][0]["id"]], "reason": "Reviewer explicitly accepts this exact local identity"})
            result = run(accepted_input); result_check(result["preview"])
            rule = result["rules"][0]; decision = result["preview"]["decisions"][0]
            assert rule["review_state"] == "accepted" and rule["scope"] == "material_use_override"
            assert rule["scope_id"] == exact["request"]["material_use_ids"][0]
            assert rule["id"] != candidate["decisions"][0]["mapping_rule_revision"]["id"]
            assert rule["content_hash"] == core.digest(rule) and decision["mapping_rule_revision"] == {"id":rule["id"],"content_hash":rule["content_hash"]}
            deps_records = exact["records"] + [{"definition":"MappingRule","record":rule},
                {"definition":"MethodologyProfileRevision","record":exact["methodology_profile"]}]
            assert result["reviews"][0]["dependency_hashes"] == scenarios.deps("MappingDecision", decision, deps_records, exact["source_artifacts"])
            for identity_field in ["namespace", "identity_kind", "external_id"]:
                bad = copy.deepcopy(exact)
                bad["request"]["identity"][identity_field] = "variant" if identity_field == "identity_kind" and identity_kind != "variant" else "product" if identity_field == "identity_kind" else "urn:different" if identity_field == "namespace" else "different"
                run(bad, error="LIBRARY_IDENTITY_UNRESOLVED")
            bad = copy.deepcopy(exact); bad["request"]["proposed_target_revision"]["content_hash"] = "0" * 64
            run(bad, error="MAPPING_SOURCE_PIN")
            bad = copy.deepcopy(exact); bad["request"]["material_use_ids"] *= 2
            run(bad, error="MAPPING_MATERIAL_DUPLICATE")
            bad = copy.deepcopy(exact)
            next(r["record"] for r in bad["records"] if r["definition"] == "ReviewDecision" and r["record"]["approval_scope"] == "evidence_anchor")["decision"] = "rejected"
            run(bad, error="LIBRARY_IDENTITY_EVIDENCE_UNREVIEWED")
        checks.append({"name": "product variant and plant exact reviewed identity assertions create new per-material accepted rules and exact reviews; namespace kind ID hash duplicate and revoked-evidence negatives", "status": "PASS"})

        multi_bundle, product_b_id = identity_fixture(second=True)
        multi_bundle["product_revisions"][0]["properties"].append(copy.deepcopy(multi_bundle["product_revisions"][1]["properties"][-1]))
        multi = source(multi_bundle); multi["request"] = identity_request(multi,product_b_id)
        assert run(multi)["decisions"][0]["product_revision"]["id"] == product_b_id
        multi["request"] = identity_request(multi,multi_bundle["product_revisions"][0]["id"])
        assert run(multi)["decisions"][0]["product_revision"]["id"] == multi_bundle["product_revisions"][0]["id"]
        manual = copy.deepcopy(exact)
        catalogue = {"id":uid("exact-manual-catalogue"),"workspace_id":exact["project_revision"]["workspace_id"],
            "project_id":exact["project_revision"]["project_id"],"created_at":"2026-11-06T14:00:00Z","created_by":"explicit-local-fixture",
            "resource_type":"manual_catalog","version":1,"previous_revision":None,
            "payload":{key:[r["record"] for r in manual["records"] if r["definition"]==kind]
                for key,kind in [("products","ProductRevision"),("declarations","DeclarationRevision"),("impacts","ImpactObservation"),("evidence","Evidence")]}}
        catalogue["content_hash"] = core.digest(catalogue)
        manual["records"].append({"definition":"RevisionedResource","record":catalogue})
        manual["request"]["source_revision_id"] = catalogue["id"]
        assert run(manual)["committable"]
        for change, code in [("count","LIBRARY_SOURCE_SECTION_COUNT"),("hash","LIBRARY_SOURCE_SECTION_HASH"),("ownership","LIBRARY_TARGET_NOT_OWNED")]:
            bad = copy.deepcopy(exact); manifest = record(bad,"DatasetManifest")
            section = next(s for s in manifest["sections"] if s["kind"]=="product")
            if change=="count": section["record_count"] += 1
            elif change=="hash": section["section_hash"] = "0"*64
            else:
                section["record_refs"] = []; section["record_count"] = 0
                section["section_hash"] = core.section_digest([])
            manifest["content_hash"] = core.digest(manifest)
            run(bad,error=code)
        bad = copy.deepcopy(exact); manifest=record(bad,"DatasetManifest")
        artifact = copy.deepcopy(manifest["artifacts"][0]); artifact["artifact_id"] = uid("uncited-unverified-artifact")
        artifact["content_url"] = "/api/v1/artifacts/"+artifact["artifact_id"]+"/content"
        manifest["artifacts"].append(artifact); manifest["content_hash"] = core.digest(manifest)
        run(bad,error="LIBRARY_SOURCE_ARTIFACT_MISSING")
        weak, product_id = identity_fixture(); weak["product_revisions"][0]["properties"] = weak["product_revisions"][0]["properties"][-1:]
        weak_source = source(weak); weak_source["request"] = identity_request(weak_source,product_id)
        assert not run(weak_source)["committable"]
        checks.append({"name":"explicit target resolves multi-product identity without choosing lower impact; manual catalogue works; section seals ownership all artifacts and independent functional properties remain mandatory","status":"PASS"})

        alternative = json.loads((ROOT / "specification/examples/valid-alternative-snapshot.json").read_text())["input_bundle"]
        alternative["mapping_rules"][0]["conditions"] = [{"field":"unit_dimension","operator":"eq","value":"volume"}]
        changed = source(alternative)
        original = scenarios.reviewed(fixture())
        for kind in ["ScenarioRevision", "MaterialUseRevision", "QuantityObservation", "QuantitySelection"]:
            rows = [original["scenario_revision"]] if kind == "ScenarioRevision" else [r["record"] for r in original["records"] if r["definition"] == kind]
            changed["records"].extend({"definition":kind,"record":r} for r in rows)
        changed_preview = run(changed); assert changed_preview["committable"]
        old_selection = record(original,"QuantitySelection")
        new_selection = record(changed,"QuantitySelection")
        assert old_selection["id"] != new_selection["id"]
        changed.update(preview=changed_preview, command={"preview_hash":changed_preview["preview_hash"],
            "accepted_decision_ids":[changed_preview["decisions"][0]["id"]],"reason":"Explicit changed-scenario mapping using the effective 1.8m3 selection"})
        changed_result = run(changed)
        assert new_selection["content_hash"] in changed_result["reviews"][0]["dependency_hashes"]
        assert old_selection["content_hash"] not in changed_result["reviews"][0]["dependency_hashes"]
        checks.append({"name":"changed quantity-override scenario resolves exact effective 1.8m3 selection and excludes superseded selection from accepted review dependencies", "status":"PASS"})

        case = fixture(); duplicate = copy.deepcopy(case["mapping_rules"][0]); duplicate.update(id=uid("equal-rule"), rule_id=uid("equal-rule-identity"))
        case["mapping_rules"].append(duplicate)
        conflict = run(source(case)); assert not conflict["committable"] and all(d["decision"] == "conflict" for d in conflict["decisions"])
        duplicate["priority"] = 11
        priority = run(source(case)); assert priority["committable"] and sum(d["decision"] == "candidate" for d in priority["decisions"]) == 1
        candidate = next(d for d in priority["decisions"] if d["decision"] == "candidate")
        assert candidate["mapping_rule_revision"]["id"] == duplicate["id"]
        case["mapping_rules"][0]["priority"] = 12
        case["mapping_rules"][0]["conditions"][0]["field"] = "material_name"
        assert not run(source(case))["committable"]
        checks.append({"name": "equal highest priority conflicts even with same target; higher uncertain rule blocks silent lower-priority fallback", "status": "PASS"})

        for scope in ["evidence_anchor", "quantity_value", "impact_value"]:
            bad = copy.deepcopy(s)
            review = next(r["record"] for r in bad["records"] if r["definition"] == "ReviewDecision" and r["record"]["approval_scope"] == scope)
            review["decision"] = "rejected"
            assert not run(bad)["committable"]
            review["decision"] = "accepted"; review["interpreted_value_hash"] = "0" * 64
            assert not run(bad)["committable"]
            review["interpreted_value_hash"] = review["subject_content_hash"]; review["dependency_hashes"] = ["0" * 64]
            assert not run(bad)["committable"]
        bad = copy.deepcopy(s); bad["source_artifacts"][0]["content_hash"] = "0" * 64
        run(bad, error="REVIEW_ARTIFACT_HASH_MISMATCH")
        bad = copy.deepcopy(s); record(bad, "QuantityObservation")["value"] = "3"
        run(bad, error="MAPPING_SOURCE_HASH")
        bad = copy.deepcopy(s); record(bad, "MappingRule")["target_product_revision"]["content_hash"] = "0" * 64
        record(bad, "MappingRule")["content_hash"] = core.digest(record(bad, "MappingRule"))
        run(bad, error="MAPPING_SOURCE_PIN")
        case = fixture(); case["quantity_observations"][0]["subject_id"] = uid("another-physical-subject")
        unknown(case, "mapping.quantity")
        checks.append({"name": "status flags without exact current approvals, rejected or stale hashes/dependencies, source byte hashes and different physical quantity never approve", "status": "PASS"})

        for mutator in [lambda b: b["factor_observations"][0].update(indicator_id="unsupported"),
                        lambda b: b["factor_observations"][0]["method"].update(edition="other"),
                        lambda b: b["declaration_revisions"][0].update(valid_until="2026-11-05"),
                        lambda b: b["declaration_revisions"][0].update(declaration_status="withdrawn"),
                        lambda b: b["factor_observations"][0]["reference_basis"].update(coverage_status="unknown")]:
            case = fixture(); mutator(case); unknown(case, "mapping.factor")
        case = fixture(); factor = copy.deepcopy(case["factor_observations"][0]); factor.update(id=uid("overlap-factor"), value="1")
        case["factor_observations"].append(factor); unknown(case, "mapping.factor")
        checks.append({"name": "method/indicator/declaration/basis and overlapping factor ambiguity block acceptance; lower GWP is never selected", "status": "PASS"})

        for field, value, code in [("checked_at", "2026-11-06T15:00:00Z", "MAPPING_PREVIEW_EXPIRED"),
                                   ("checked_at", "2026-11-06T15:00:00.0001Z", "MAPPING_PREVIEW_EXPIRED")]:
            bad = copy.deepcopy(committed_input); bad[field] = value; run(bad, error=code)
        bad = copy.deepcopy(committed_input); bad["command"]["preview_hash"] = "0" * 64
        run(bad, error="MAPPING_PREVIEW_STALE")
        bad = copy.deepcopy(committed_input); bad["project_revision"].update(id=uid("newer-project-revision"), version=2)
        bad["project_revision"]["content_hash"] = core.digest(bad["project_revision"])
        run(bad, error="MAPPING_PREVIEW_STALE")
        bad = copy.deepcopy(committed_input); bad["command"]["accepted_decision_ids"] = [uid("absent")]
        run(bad, error="MAPPING_DECISION_BLOCKED")
        bad = copy.deepcopy(committed_input); record(bad, "ReviewDecision")["decision"] = "rejected"
        run(bad, error="MAPPING_PREVIEW_STALE")
        bad = copy.deepcopy(committed_input); bad["preview"]["decisions"][0]["reason"] = "tampered"
        run(bad, error="MAPPING_PREVIEW_HASH")
        for mode, code in [("cancel", "MAPPING_CANCELLED"), ("reference-limit", "MAPPING_REFERENCE_LIMIT"),
                           ("record-limit", "MAPPING_RECORD_LIMIT"), ("decision-limit", "MAPPING_DECISION_LIMIT")]:
            run(s, mode, error=code); run(committed_input, mode, error=code)
        checks.append({"name": "expiry boundaries, exact hash/project/review freshness, selected IDs, cancellation and all budgets leave no output", "status": "PASS"})
        allocations = []
        for value in [s, committed_input]:
            allocations.append(run(value, "allocation-check" if args.allocation_check else "allocation-count"))
        for value in [exact, accepted_input, changed]:
            allocations.append(run(value, "allocation-check" if args.allocation_check else "allocation-sampled"))
        checks.append({"name": "allocator cleanup for preview and commit", "status": "PASS", "results": allocations,
                       "every_boundary": args.allocation_check})
        proof = {"status": "PASS", "verified_at": datetime.now(timezone.utc).isoformat(),
                 "duration_seconds": round(time.monotonic() - started, 3), "native_invocations": counter,
                 "checks": checks, "binary": str(binary), "binary_sha256": hashlib.sha256(binary.read_bytes()).hexdigest(),
                 "sources": source_before, "sources_unchanged": source_manifest() == source_before,
                 "scope": "native pure mapping compatibility and immutable approval; database/HTTP worker acceptance is separate"}
        if args.output:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_text(json.dumps(proof, indent=2) + "\n")
        print(json.dumps(proof, indent=2))

if __name__ == "__main__":
    main()
