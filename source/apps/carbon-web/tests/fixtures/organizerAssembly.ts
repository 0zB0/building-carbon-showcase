import type { OrganizerPackage, OrganizerVariant } from '../../src/domain/organizerPackage';
export const studyHash = 'f'.repeat(64);
export function assemblyPackage(): OrganizerPackage {
  const variant = (
    id: string,
    area: string,
    layers: [string, string, string | null, string, string][],
  ): OrganizerVariant => {
    const globalId = `wall-${id}`;
    return {
      id,
      name: id,
      elementCount: 1,
      ifcName: `${id}.ifc`,
      workbookName: `${id}.xlsx`,
      ifc: {
        artifact_id: `00000000-0000-4000-8000-00000000000${id === 'A' ? '1' : '2'}`,
        content_hash: (id === 'A' ? 'a' : 'c').repeat(64),
        media_type: 'application/x-step',
      },
      workbook: {
        artifact_id: `00000000-0000-4000-8000-00000000000${id === 'A' ? '3' : '4'}`,
        content_hash: 'b'.repeat(64),
        media_type: 'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet',
      },
      rows: layers.map(([material, , thickness, volume, mass], i) => ({
        id: `${globalId}:${i + 1}`,
        globalId,
        tag: 'W1',
        storey: 'NS',
        layer: `${i + 1}`,
        material,
        sourceRow: i + 2,
        volume,
        mass,
        area: thickness === null ? null : area,
      })),
      model: {
        sourceHash: (id === 'A' ? 'a' : 'c').repeat(64),
        schema: 'IFC4',
        spaceCount: 0,
        elements: [
          {
            globalId,
            expressId: 42,
            name: 'Wall',
            tag: 'W1',
            storey: 'NS',
            kind: 'IFCWALL',
            loadBearing: true,
            bearingSource: 'Pset_WallCommon.LoadBearing',
            layers: layers.map(([, category, thickness], i) => ({
              rowId: `${globalId}:${i + 1}`,
              category,
              thickness,
            })),
          },
        ],
      },
    };
  };
  return {
    version: 1,
    projectId: '11111111-1111-4111-8111-111111111111',
    source: 'organizer-package',
    archiveName: 'source.zip',
    archiveHash: 'd'.repeat(64),
    assessmentConfigured: false,
    variants: [
      variant('A', '30', [
        ['Omet', 'plaster', '0.01', '0.3', '540'],
        ['EPS', 'insulation', '0.2', '6', '120'],
        ['Beton', 'concrete', '0.2', '6', '14400'],
        ['Jeklo', 'steel', null, '0.1', '785'],
      ]),
      variant('C', '60', [
        ['Lesena obloga', 'wood', '0.02', '1.2', '600'],
        ['Volna', 'insulation', '0.16', '9.6', '480'],
        ['Križno lepljen les (CLT)', 'wood', '0.1', '6', '3000'],
        ['Mavčna plošča', 'gypsum', '0.0125', '0.75', '600'],
      ]),
    ],
  };
}
