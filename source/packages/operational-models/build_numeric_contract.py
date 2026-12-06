#!/usr/bin/env python3
"""Author the separate opt-in net-delivered PV allocation contract."""
import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEST = ROOT / 'implementation/contracts/operational-energy-source-0.2.0.schema.json'
BASE = '../../specification/schemas/domain.schema.json#/$defs/'
EXT = '../../specification/extensions/whole-life-inputs-0.3.0/schemas/domain.schema.json#/$defs/'


def obj(properties):
    return {'type': 'object', 'properties': properties, 'required': list(properties), 'additionalProperties': False}


def build():
    base = lambda name: {'$ref': BASE + name}
    ext = lambda name: {'$ref': EXT + name}
    own = lambda name: {'$ref': '#/$defs/' + name}
    text = lambda maximum=256: {'type': 'string', 'minLength': 1, 'maxLength': maximum}
    nullable = lambda value: {'oneOf': [value, {'type': 'null'}]}
    array = lambda value, maximum: {'type': 'array', 'items': value, 'maxItems': maximum}
    pin = base('RevisionRef')
    quantity = {'type': 'string', 'pattern': r'^(?:0|[1-9][0-9]*)(?:\.[0-9]*[1-9])?$', 'maxLength': 64}
    source = obj({'artifact_id': base('Id'), 'content_hash': base('Hash'),
        'byte_length': {'type': 'integer', 'minimum': 1, 'maximum': 262144},
        'media_type': {'const': 'application/vnd.building-carbon.pv-net-delivery+json;version=0.2.0'}})
    document = obj({'contract_version': {'const': '0.2.0'}, 'kind': {'const': 'pv_net_delivery_allocation'},
        'workspace_id': base('Id'), 'project_id': base('Id'), 'physical_origin_id': base('Id'),
        'physical_scope_id': text(), 'technical_system_revision': pin, 'factor_revision': pin,
        'profile_revision': pin, 'policy_revision': pin, 'interval': ext('Interval'), 'carrier_id': {'const': 'electricity'},
        'unit_id': {'const': 'kWh'},
        **{key: quantity for key in ['generation_kwh', 'self_consumption_kwh', 'export_kwh', 'non_storage_losses_kwh']},
        'measurement_boundary': {'const': 'ac_generation_to_net_building_use_export_and_nonstorage_losses'},
        'factor_basis': {'const': 'per_1_kwh_net_delivered_output_losses_included'},
        'process_scope': {'const': 'operational_generation_excluding_equipment_materials'},
        'storage_scope': {'const': 'not_modelled_by_this_source'},
        'grid_import_scope': {'const': 'not_provided_by_this_source'},
        'export_credit_policy': {'const': 'none'}, 'numeric_output_policy': {'const': 'B6_self_consumption_only'},
        'authority': {'enum': ['synthetic', 'project_assumption', 'measured_document']}, 'normative': {'const': False}})
    allocation = obj({'physical_origin_id': base('Id'), 'technical_system_revision': pin,
        'interval': ext('Interval'), 'net_output_kwh': quantity, 'self_consumption_kwh': quantity,
        'export_kwh': quantity, 'non_storage_losses_kwh': quantity, 'factor_revision': pin,
        'factor_kgco2e_per_net_kwh': base('NonnegativeDecimal'),
        'self_consumption_kgco2e': base('NonnegativeDecimal'),
        'outside_export_kgco2e': base('NonnegativeDecimal'),
        'total_net_output_kgco2e': base('NonnegativeDecimal'),
        'process_scope': document['properties']['process_scope'],
        'ledger_scope': {'const': 'B6_self_consumption_only'},
        'export_reporting': {'const': 'positive_outside_boundary_allocation_not_D_or_D2_credit'},
        'grid_import_scope': document['properties']['grid_import_scope'],
        'contributes_to_ledger': {'const': False}})
    check = obj({'guard_id': {'const': 'pv-net-delivery-allocation'}, 'guard_revision': {'const': '0.2.0'},
        'source_schema_sha256': base('Hash'), 'workspace_id': base('Id'), 'project_id': base('Id'),
        'source': own('SourcePin'), 'document': own('PvSourceDocument'), 'residual_kwh': base('Decimal'),
        'balance_state': {'enum': ['balanced', 'unbalanced']}, 'calculation_allowed': {'type': 'boolean'},
        'model_revision': nullable(pin), 'model_input_hash': nullable(base('Hash')),
        'resource_revision': nullable(pin), 'policy_revision': nullable(pin),
        'allocation': nullable(own('AllocationView')), 'normative': {'const': False}})
    metadata = {'id': base('Id'), 'workspace_id': base('Id'), 'project_id': base('Id'),
        'created_at': base('UtcTimestamp'), 'created_by': text(800)}
    capture = obj({**metadata, 'contract_version': {'const': '0.2.0'}, 'snapshot_id': base('Id'),
        'result_hash': base('Hash'), 'input_bundle': obj({'id': base('Id'), 'input_hash': base('Hash')}),
        'scenario_revision': pin, 'guard_id': {'const': 'pv-net-delivery-allocation'},
        'guard_revision': {'const': '0.2.0'}, 'guard_binary_sha256': base('Hash'),
        'source_schema_sha256': base('Hash'), 'checks': array(own('PvSourceCheck'), 16),
        'source_pins': array(own('SourcePin'), 16),
        'record_pins': array({'$ref': './operational-energy-source-0.1.0.schema.json#/$defs/RecordPin'}, 1024),
        'immutable': {'const': True}, 'normative': {'const': False}, 'content_hash': base('Hash')})
    return {'$schema': 'https://json-schema.org/draft/2020-12/schema',
        '$id': 'https://building-carbon.local/runtime/operational-energy-source/0.2.0',
        'title': 'Explicit nonnormative net-delivered PV allocation, outside frozen EXT0.3',
        '$defs': {'SourcePin': source, 'PvSourceDocument': document, 'AllocationView': allocation,
            'PvSourceCheck': check, 'SourceUploadResult': obj({'source': own('SourcePin'),
                'source_content_url': text(512), 'evidence': base('Evidence'), 'check': own('PvSourceCheck'),
                'review_required': {'const': True}}), 'SnapshotCapture': capture,
            'SourceChecksView': obj({'snapshot_id': base('Id'), 'result_hash': base('Hash'),
                'capture': nullable(own('SnapshotCapture'))})}}


def main():
    p = argparse.ArgumentParser(description=__doc__); p.add_argument('--check', action='store_true'); a = p.parse_args()
    raw = (json.dumps(build(), indent=2) + '\n').encode()
    header = ROOT / 'packages/operational-models/include/bc/pv_numeric_schema.h'
    body = ('#ifndef BC_PV_NUMERIC_SCHEMA_H\n#define BC_PV_NUMERIC_SCHEMA_H\n'
        '#define BC_PV_NUMERIC_SCHEMA_SHA256 "' + hashlib.sha256(raw).hexdigest() + '"\n#endif\n').encode()
    spec = {'openapi': '3.1.0', 'info': {'title': 'Explicit PV net-delivery source allocation', 'version': '0.2.0'},
        'servers': [{'url': '/api/v1/runtime/energy-models/0.2.0'}], 'paths': {}}
    routes = []
    for method, path, operation, definition, target in [
        ('post', '/projects/{project_id}/sources', 'uploadPvNumericSource', 'SourceUploadResult', 'project_id'),
        ('get', '/snapshots/{snapshot_id}/source-checks', 'getPvNumericSourceChecks', 'SourceChecksView', 'snapshot_id')]:
        parameters = [{'name': target, 'in': 'path', 'required': True, 'schema': {'type': 'string', 'format': 'uuid'}}]
        if method == 'post': parameters += [{'name': name, 'in': 'header', 'required': True,
            'schema': {'type': 'string', 'minLength': 1}} for name in ['If-Match', 'Idempotency-Key']]
        op = {'operationId': operation, 'parameters': parameters, 'responses': {
            '201' if method == 'post' else '200': {'description': 'Exact native source result', 'content': {
                'application/json': {'schema': {'$ref': '../contracts/operational-energy-source-0.2.0.schema.json#/$defs/' + definition}}}}}}
        if method == 'post': op['requestBody'] = {'required': True, 'content': {
            'application/vnd.building-carbon.pv-net-delivery+json;version=0.2.0': {'schema': {'type': 'string', 'format': 'binary'}}}}
        spec['paths'][path] = {method: op}
        routes.append({'method': method.upper(), 'path': '/api/v1/runtime/energy-models/0.2.0' + path,
            'operation': operation, 'family': 'pv_numeric_rt', 'query_parameters': []})
    openapi = (json.dumps(spec, indent=2) + '\n').encode()
    route_bytes = ('/* Generated by packages/operational-models/build_numeric_contract.py. */\n' + ''.join(
        '    {' + ', '.join(json.dumps(r[k]) for k in ['method', 'path', 'operation', 'family']) + ', ""},\n' for r in routes)).encode()
    outputs = {DEST: raw, header: body,
        ROOT / 'implementation/openapi/operational-energy-source-0.2.0.openapi.json': openapi,
        ROOT / 'apps/carbon-api/generated/pv_numeric_routes.inc': route_bytes}
    for path, value in outputs.items():
        if a.check: assert path.read_bytes() == value, 'PV_NUMERIC_CONTRACT_DRIFT: ' + str(path)
        else: path.write_bytes(value)
    print(json.dumps({'status': 'PASS', 'defs': len(build()['$defs']), 'sha256': hashlib.sha256(raw).hexdigest()}))


if __name__ == '__main__': main()
