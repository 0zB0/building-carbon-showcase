import { describe, expect, it } from 'vitest';
import { assemblyPackage, studyHash } from './fixtures/organizerAssembly';
import {
  assemblyQuantities,
  assemblyRatio,
  assemblyReadiness,
  assemblyTemplates,
  assemblyTotals,
  createAssembly,
  engineeringFields,
  mergeAssemblies,
  validateAssemblies,
  validateAssemblyScenario,
} from '../src/domain/organizerAssemblies';
import { organizerIfcLengthUnit } from '../src/domain/organizerIfcUnits';
const units = { A: '1', C: '1' };
const setup = (template = 'A') => {
  const data = assemblyPackage(),
    variant = data.variants[0],
    element = variant.model.elements[0];
  const edit = createAssembly(data, variant, element, template, units);
  return { data, variant, element, edit };
};
describe('source-based assembly quantities', () => {
  it('replaces the full assembly, carries no old reinforcement into timber, scales to recipient area and preserves originals', () => {
    const { data, edit } = setup('C'),
      before = structuredClone(data);
    expect(edit.proposal!.layers).toHaveLength(4);
    const quantities = assemblyQuantities(data, edit, units);
    expect(quantities.map((q) => q.material.row.material)).not.toContain('Jeklo');
    expect(quantities[2]).toMatchObject({ volume: '3', mass: '1500', density: '500', area: '30' });
    expect(assemblyTotals(quantities).mass).toBe('2340');
    expect(data).toEqual(before);
  });
  it('changes thickness and mass, keeps source density traceable and rounds half-up explicitly', () => {
    const { data, edit } = setup();
    edit.proposal!.layers[1].thicknessM = '0.1';
    const quantities = assemblyQuantities(data, edit, units);
    expect(quantities[1]).toMatchObject({
      volume: '3',
      mass: '60',
      density: '20',
      densityOrigin: 'schedule',
    });
    edit.proposal!.layers[1].density = { value: '45', evidence: 'Product datasheet, p. 3' };
    expect(assemblyQuantities(data, edit, units)[1].mass).toBe('135');
    expect(assemblyRatio(['1'], ['6'])).toBe('0.166667');
    expect(assemblyRatio(['1.0000005'])).toBe('1.000001');
    expect(assemblyRatio(['0'])).toBe('0');
    expect(() => assemblyRatio(['1'], ['0'])).toThrow();
  });
  it('does not invent quantities with inconsistent areas, unknown units, invalid in-progress values or unknown density', () => {
    const { data, edit } = setup();
    edit.proposal!.layers[1].thicknessM = 'invalid';
    expect(assemblyQuantities(data, edit, units)[1].volume).toBeNull();
    edit.proposal!.layers[1].thicknessM = '0.1';
    edit.proposal!.layers[1].density = { value: '', evidence: '' };
    expect(assemblyQuantities(data, edit, units)[1].mass).toBeNull();
    expect(assemblyQuantities(data, edit, {})[1].volume).toBeNull();
    data.variants[0].rows[0].area = '31';
    expect(assemblyQuantities(data, edit, units).every((q) => q.volume === null)).toBe(true);
    expect(assemblyTotals(assemblyQuantities(data, edit, units)).mass).toBeNull();
  });
  it('does not scale reinforcement after changing core depth or structural material', () => {
    const { data, edit } = setup();
    edit.proposal!.layers[2].thicknessM = '0.3';
    expect(assemblyQuantities(data, edit, units)[3]).toMatchObject({ volume: null, mass: null });
    edit.proposal!.layers[2].thicknessM = '0.2';
    edit.proposal!.layers[2].materialVariantId = 'C';
    edit.proposal!.layers[2].materialRowId = 'wall-C:3';
    expect(assemblyQuantities(data, edit, units)[3].volume).toBeNull();
  });
});
describe('assembly integrity and engineering readiness', () => {
  it('keeps source-bound drafts separate and saves/removes only the selected element', () => {
    const { data, edit } = setup();
    const other = createAssembly(
      data,
      data.variants[1],
      data.variants[1].model.elements[0],
      'C',
      units,
    );
    const saved = mergeAssemblies(data, studyHash, undefined, [edit, other]);
    expect(mergeAssemblies(data, studyHash, saved, [{ ...edit, proposal: null }]).elements).toEqual(
      [other],
    );
    expect(() => mergeAssemblies(data, 'e'.repeat(64), saved, [])).toThrow(/prejšnji/);
    expect(() =>
      mergeAssemblies(data, studyHash, saved, [{ ...edit, sourceHash: 'e'.repeat(64) }]),
    ).toThrow(/Izvor/);
  });
  it('requires matching location, kind and bearing flag for the entire template', () => {
    const { data, variant, element } = setup();
    data.variants[1].model.elements[0].storey = 'PR';
    expect(assemblyTemplates(data, variant, element).map((a) => a.variant.id)).toEqual(['A']);
    expect(() => createAssembly(data, variant, element, 'C', units)).toThrow();
  });
  it('rejects partial assemblies, wrong layer roles, spoofed donor refs and numeric inputs without evidence', () => {
    const { data, edit } = setup();
    const validate = () =>
      validateAssemblies(data, studyHash, { version: 1, studyHash, elements: [edit] });
    edit.proposal!.layers[1].materialVariantId = 'C';
    edit.proposal!.layers[1].materialRowId = 'wall-C:4';
    expect(validate).toThrow(/vlogi/);
    edit.proposal!.layers[1].materialRowId = 'wall-C:2';
    expect(validate).not.toThrow();
    edit.proposal!.layers[1].density = { value: '50', evidence: ' ' };
    expect(validate).toThrow(/Neveljaven/);
    edit.proposal!.layers[1].density = null;
    edit.proposal!.layers.pop();
    expect(validate).toThrow(/celotno/);
  });
  it('never converts filled observations into verified structural results; rejects forged approvals and results', () => {
    const { edit } = setup();
    for (const key of engineeringFields)
      edit.proposal!.engineering[key] = { value: 'Test value', evidence: 'Drawing ref' };
    expect(assemblyReadiness(edit)).toMatchObject({
      status: 'missing_data',
      solver: 'not_connected',
      fields: engineeringFields.map((key) => ({ key, state: 'review' })),
    });
    Object.assign(edit.proposal!, { verified: true, capacity: '1000' });
    expect(() => validateAssemblyScenario({ version: 1, studyHash, elements: [edit] })).toThrow();
  });
  it('rejects cross-model and cyclic manual load paths, including cycles introduced across saved elements', () => {
    const { data, variant, edit } = setup();
    const peer = structuredClone(variant.model.elements[0]);
    peer.globalId = 'other';
    peer.tag = 'W2';
    peer.layers = [];
    variant.model.elements.push(peer);
    const other = createAssembly(data, variant, peer, 'A', units);
    // Empty assemblies are not editable; give the peer its own source row.
    const row = { ...variant.rows[0], id: 'other:1', globalId: 'other', tag: 'W2' };
    variant.rows.push(row);
    peer.layers = [{ rowId: row.id, category: 'plaster', thickness: '0.01' }];
    const validOther = createAssembly(data, variant, peer, 'A', units);
    edit.proposal!.loadPaths = [{ fromGlobalId: 'other', evidence: 'Drawing A' }];
    validOther.proposal!.loadPaths = [{ fromGlobalId: edit.globalId, evidence: 'Drawing B' }];
    expect(() => mergeAssemblies(data, studyHash, undefined, [edit, validOther])).toThrow(/krožno/);
    edit.proposal!.loadPaths[0].fromGlobalId = 'wall-C';
    expect(() => mergeAssemblies(data, studyHash, undefined, [edit])).toThrow(/modelu/);
    expect(other.proposal!.layers).toEqual([]);
  });
});

describe('project-assigned IFC length unit', () => {
  const ifc = (prefix = '$') => `ISO-10303-21; HEADER; ENDSEC; DATA;
#1=IFCSIUNIT(*,.LENGTHUNIT.,${prefix},.METRE.);
#2=IFCUNITASSIGNMENT((#1));
#3=IFCPROJECT('id',$,'Project',$,$,$,$,(#4),#2); ENDSEC; END-ISO-10303-21;`;
  it('normalizes assigned SI units and ignores unassigned units and entity-looking string/comment text', () => {
    expect(organizerIfcLengthUnit(ifc('.MILLI.'))).toMatchObject({ factorM: '0.001' });
    expect(organizerIfcLengthUnit(ifc())).toMatchObject({ factorM: '1' });
    expect(
      organizerIfcLengthUnit(
        ifc().replace(
          '#1=IFCSIUNIT',
          `/* #77=IFCSIUNIT(*,.LENGTHUNIT.,.KILO.,.METRE.); */ #9=IFCLABEL('fake #88=IFCSIUNIT(*,.LENGTHUNIT.,.KILO.,.METRE.);'); #1=IFCSIUNIT`,
        ),
      ),
    ).toMatchObject({ factorM: '1' });
    const { data, variant, element } = setup();
    variant.model.elements[0].layers[1].thickness = '200';
    const edit = createAssembly(data, variant, element, 'A', { A: '0.001' });
    expect(edit.proposal!.layers[1].thicknessM).toBe('0.2');
  });
  it('fails closed for absent assignments, unsupported conversion-based units and malformed STEP', () => {
    expect(organizerIfcLengthUnit(ifc().replace('#2);', '$);'))).toBeNull();
    expect(
      organizerIfcLengthUnit(
        ifc().replace(
          'IFCSIUNIT(*,.LENGTHUNIT.,$,.METRE.)',
          "IFCCONVERSIONBASEDUNIT(#8,.LENGTHUNIT.,'FOOT',#9)",
        ),
      ),
    ).toBeNull();
    expect(organizerIfcLengthUnit(ifc() + "'unclosed")).toBeNull();
  });
});
