#!/usr/bin/env python3
"""Author private source records for native PG tests, never a runtime importer."""
import argparse
import hashlib
import json
from pathlib import Path
import check_mapping as mapping

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--identity", action="store_true")
    args = parser.parse_args()
    b, product_id = mapping.identity_fixture(second=True) if args.identity else (mapping.fixture(), None)
    artifact_bytes = {}
    hashes = {}
    for artifact in b["source_artifacts"]:
        raw = "Synthetic source for isolated native mapping test: " + artifact["artifact_id"] + "\n"
        artifact_bytes[artifact["artifact_id"]] = raw
        artifact["content_hash"] = hashlib.sha256(raw.encode()).hexdigest()
        hashes[artifact["artifact_id"]] = artifact["content_hash"]
    for evidence in b["evidence"]:
        evidence["source_content_hash"] = hashes[evidence["source_document_id"]]
    for dataset in b["dataset_manifests"]:
        for artifact in dataset["artifacts"]:
            artifact["content_hash"] = hashes[artifact["artifact_id"]]
    context = mapping.source(b)
    for row in context["records"]:
        if row["definition"] == "ReviewDecision" and row["record"]["approval_scope"] == "evidence_anchor":
            row["record"]["evidence_ids"] = [row["record"]["subject_id"]]
    output = {"test_only": True, "publication": "trusted private test publisher; no public import, login or OIDC acceptance claim",
              "artifact_bytes": artifact_bytes, "base": context}
    if args.identity:
        output["identity_request"] = mapping.identity_request(context, product_id)
        output["identity_extra_artifact"] = mapping.uid("uncited-catalogue-artifact")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(output, ensure_ascii=False, indent=2) + "\n")
    print(json.dumps({"status": "PASS", "output": str(args.output), "sha256": hashlib.sha256(args.output.read_bytes()).hexdigest()}))

if __name__ == "__main__":
    main()
