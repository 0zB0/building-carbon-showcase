"""Deterministic self-authored PDF input for the isolated browser arithmetic test.

This is synthetic test data, with no EPD or independent verification claim.
"""
from pathlib import Path

APP = Path(__file__).resolve().parents[1]

def source_pdf(lines: list[str]) -> bytes:
    def literal(value: str) -> str:
        return value.replace('\\', '\\\\').replace('(', '\\(').replace(')', '\\)')
    stream = ('BT /F1 11 Tf 36 800 Td ' + ' 0 -24 Td '.join(f'({literal(line)}) Tj' for line in lines) + ' ET\n').encode('ascii')
    bodies = [b'<< /Type /Catalog /Pages 2 0 R >>', b'<< /Type /Pages /Kids [3 0 R] /Count 1 >>', b'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 842 842] /Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>', b'<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>', f'<< /Length {len(stream)} >>\nstream\n'.encode() + stream + b'endstream']
    result = b'%PDF-1.7\n'; offsets = []
    for index, body in enumerate(bodies, 1):
        offsets.append(len(result)); result += f'{index} 0 obj\n'.encode() + body + b'\nendobj\n'
    xref = len(result)
    result += b'xref\n0 6\n0000000000 65535 f \n' + b''.join(f'{offset:010d} 00000 n \n'.encode() for offset in offsets)
    return result + f'trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF\n'.encode()

lines = [
    'SYNTHETIC DEVELOPMENT INPUT - NOT A REAL EPD',
    'Product: synthetic structural alternative',
    'Declared quantity: 1 m3; GWP-total: 8 kgCO2e; modules: A1-A3.',
    'Method: synthetic-gwp100 fixture-v1; arithmetic-only.',
    'Property: application_kind = structural; namespace https://browser-test.example.invalid/properties; revision 1.',
    'Text classification; numerical test method is not applicable.',
    'Validity: 2020-01-01 to 2039-12-31. No third party verification claim.',
    'Synthetic imported electricity: 2500 kWh in calendar year 2026; whole project heating.',
    'Boundary: building_consumption; electricity_delivered; factor 0.4 kgCO2e per 1 kWh.',
    'Explicit partition: 2026-01-01 to 2026-07-01: 1250 kWh; 2026-07-01 to 2027-01-01: 1250 kWh.',
    'Static factor for the stated interval only. Arithmetic test; uncertainty and other services unassessed.',
]
(APP / 'tests/connected/source-second.pdf').write_bytes(source_pdf(lines))
