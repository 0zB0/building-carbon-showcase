#!/usr/bin/env python3
"""Author the additive operational source contract, never a frozen schema."""
import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEST = ROOT / "implementation/contracts/operational-energy-source-0.1.0.schema.json"
BASE = "../../specification/schemas/domain.schema.json#/$defs/"
EXT = "../../specification/extensions/whole-life-inputs-0.3.0/schemas/domain.schema.json#/$defs/"


def obj(properties, optional=()):
    return {"type": "object", "properties": properties,
            "required": [k for k in properties if k not in optional], "additionalProperties": False}


def string(maximum=256):
    return {"type": "string", "minLength": 1, "maxLength": maximum}


def array(item, maximum):
    return {"type": "array", "items": item, "maxItems": maximum}


def ref(name):
    return {"$ref": "#/$defs/" + name}


def build():
    identity, digest = {"$ref": BASE + "Id"}, {"$ref": BASE + "Hash"}
    pin = {"$ref": BASE + "RevisionRef"}
    energy = {"type": "string", "pattern": "^(?:0|[1-9][0-9]*)(?:\\.[0-9]*[1-9])?$", "maxLength": 64}
    quantities = {name: energy for name in ["generation_kwh", "self_consumption_kwh", "export_kwh", "non_storage_losses_kwh"]}
    metadata = {"id": identity, "workspace_id": identity, "project_id": identity,
                "created_at": {"$ref": BASE + "UtcTimestamp"}, "created_by": string(800)}
    typed_pin = obj({"namespace": {"enum": ["base", "whole_life"]}, "definition": string(100), "revision": pin})
    source = obj({"artifact_id": identity, "content_hash": digest,
                  "byte_length": {"type": "integer", "minimum": 1, "maximum": 262144},
                  "media_type": {"const": "application/vnd.building-carbon.pv-source-balance+json;version=0.1.0"}})
    document = obj({"contract_version": {"const": "0.1.0"}, "kind": {"const": "pv_nonstorage_balance"},
        "workspace_id": identity, "project_id": identity, "physical_scope_id": string(),
        "interval": {"$ref": EXT + "Interval"}, "carrier_id": {"const": "electricity"},
        "unit_id": {"const": "kWh"}, **quantities,
        "measurement_boundary": {"const": "generation_to_self_use_export_and_nonstorage_losses"},
        "storage_scope": {"const": "not_modelled_by_this_source"}, "export_credit_policy": {"const": "none"},
        "numeric_output_policy": {"const": "context_only"},
        "authority": {"enum": ["synthetic", "project_assumption", "measured_document"]},
        "normative": {"const": False}})
    check = obj({"guard_id": {"const": "pv-source-balance"}, "guard_revision": {"const": "0.1.0"},
        "source_schema_sha256": digest,
        "workspace_id": identity, "project_id": identity, "source": ref("SourcePin"),
        "document": ref("PvSourceDocument"), "residual_kwh": {"$ref": BASE + "Decimal"},
        "balance_state": {"enum": ["balanced", "unbalanced"]}, "calculation_allowed": {"type": "boolean"},
        "model_revision": {"oneOf": [pin, {"type": "null"}]},
        "model_input_hash": {"oneOf": [digest, {"type": "null"}]},
        "resource_revision": {"oneOf": [pin, {"type": "null"}]},
        "policy_revision": {"oneOf": [pin, {"type": "null"}]}, "normative": {"const": False}})
    upload = obj({"source": ref("SourcePin"), "source_content_url": string(512),
                  "evidence": {"$ref": BASE + "Evidence"}, "check": ref("PvSourceCheck"),
                  "review_required": {"const": True}})
    capture = obj({**metadata, "contract_version": {"const": "0.1.0"},
        "snapshot_id": identity, "result_hash": digest,
        "input_bundle": obj({"id": identity, "input_hash": digest}), "scenario_revision": pin,
        "guard_id": {"const": "pv-source-balance"}, "guard_revision": {"const": "0.1.0"},
        "guard_binary_sha256": digest, "source_schema_sha256": digest, "checks": array(ref("PvSourceCheck"), 16),
        "source_pins": array(ref("SourcePin"), 16), "record_pins": array(ref("RecordPin"), 512),
        "immutable": {"const": True}, "normative": {"const": False}, "content_hash": digest})
    view = obj({"snapshot_id": identity, "result_hash": digest, "capture": {"oneOf": [ref("SnapshotCapture"), {"type": "null"}]}})
    return {"$schema": "https://json-schema.org/draft/2020-12/schema",
            "$id": "https://building-carbon.local/runtime/operational-energy-source/0.1.0",
            "title": "Versioned native PV source-model verification, separate from frozen EXT0.3",
            "$defs": {"SourcePin": source, "RecordPin": typed_pin, "PvSourceDocument": document,
                      "PvSourceCheck": check, "SourceUploadResult": upload,
                      "SnapshotCapture": capture, "SourceChecksView": view}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    body = json.dumps(build(), indent=2) + "\n"
    pin = ROOT / "packages/operational-models/include/bc/operational_source_schema.h"
    header = "#ifndef BC_OPERATIONAL_SOURCE_SCHEMA_H\n#define BC_OPERATIONAL_SOURCE_SCHEMA_H\n"
    header += '#define BC_PV_SOURCE_SCHEMA_SHA256 "' + hashlib.sha256(body.encode()).hexdigest() + '"\n'
    header += '#define BC_PV_SOURCE_BASE_SCHEMA_SHA256 "' + hashlib.sha256((ROOT / "specification/schemas/domain.schema.json").read_bytes()).hexdigest() + '"\n'
    header += '#define BC_PV_SOURCE_EXT_SCHEMA_SHA256 "' + hashlib.sha256((ROOT / "specification/extensions/whole-life-inputs-0.3.0/schemas/domain.schema.json").read_bytes()).hexdigest() + '"\n#endif\n'
    if args.check:
        assert DEST.read_text() == body
        assert pin.read_text() == header
    else:
        DEST.write_text(body)
        pin.write_text(header)
    print(json.dumps({"status": "PASS", "definitions": len(build()["$defs"]), "mode": "check" if args.check else "author"}))


if __name__ == "__main__":
    main()
