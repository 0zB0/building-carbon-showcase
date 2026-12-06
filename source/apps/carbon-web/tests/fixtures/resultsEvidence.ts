import type { QuarryStudy } from '../../src/domain/quarryStudy';
import { assemblyPackage } from './organizerAssembly';

export const quarryProjectId = '22222222-2222-4222-8222-222222222222';
export function evidenceStudy(): QuarryStudy {
  const source = assemblyPackage();
  return {
    version: 1,
    projectId: quarryProjectId,
    createdAt: '2026-11-13T12:00:00Z',
    assessmentDate: '2026-11-13',
    title: 'Source-matched Quarry study',
    scope: 'A1-A3',
    source: 'Quarry MCP',
    paidCalls: 0,
    evidence: {
      ...source.variants[0].ifc,
      media_type: 'application/vnd.building-carbon.workbench+json',
    },
    warnings: [],
    variants: source.variants,
    materials: [
      ...new Set(source.variants.flatMap((variant) => variant.rows.map((row) => row.material))),
    ].map((name, index) => ({
      name,
      query: name,
      suggestedId: `${index}:1`,
      warnings: [],
      candidates: [
        {
          id: `${index}:1`,
          productId: index + 1,
          documentId: 100 + index,
          name: `EPD for ${name}`,
          manufacturer: 'Fixture manufacturer',
          documentCode: `EPD-${index}`,
          declaredAmount: '1',
          declaredUnit: 'kg',
          validFrom: '2025-01-01',
          validUntil: '2030-01-01',
          factor: '0.123',
          method: 'EN 15804+A2 · EF 3.1',
          numericChecked: true,
          page: 3,
          reason: 'Source table',
          warnings: [],
          blockers: [],
          sourceUrl: 'https://example.com/epd',
          pdf: { ...source.variants[0].ifc, media_type: 'application/pdf' },
        },
      ],
    })),
  };
}
