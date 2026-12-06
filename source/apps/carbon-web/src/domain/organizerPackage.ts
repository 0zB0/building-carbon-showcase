import { workbenchArtifact } from './workbenchPersistence';
import type { WorkbenchArtifact } from './workbenchPersistence';
import { validateStudyModel } from './ifcStudyModel';
import type { StudyModelMetadata } from './ifcStudyModel';
import type { VariantLayer } from './quarryStudy';

export type OrganizerVariant = {
  id: string;
  name: string;
  elementCount: number;
  rows: VariantLayer[];
  workbook: WorkbenchArtifact;
  workbookName: string;
  ifc: WorkbenchArtifact;
  ifcName: string;
  model: StudyModelMetadata;
};
export type OrganizerPackage = {
  version: 1;
  projectId: string;
  source: 'organizer-package';
  archiveName: string;
  archiveHash: string;
  assessmentConfigured: false;
  variants: OrganizerVariant[];
};

/** Source-only projections contain no EPD candidates, defaults, factors or scenarios. */
export function readOrganizerPackage(raw: string, projectId: string): OrganizerPackage {
  const data = JSON.parse(raw) as OrganizerPackage;
  const text = (v: unknown): v is string =>
    typeof v === 'string' && v.length > 0 && v.length < 1000;
  const only = (v: object, keys: string[]) => Object.keys(v).every((key) => keys.includes(key));
  const decimal = (v: unknown) =>
    v === null || (typeof v === 'string' && v.length < 80 && /^(?:0|[1-9]\d*)(?:\.\d+)?$/u.test(v));
  if (
    !data ||
    data.version !== 1 ||
    data.projectId !== projectId ||
    data.source !== 'organizer-package' ||
    data.assessmentConfigured !== false ||
    !text(data.archiveName) ||
    !/^[a-f0-9]{64}$/u.test(data.archiveHash) ||
    !Array.isArray(data.variants) ||
    data.variants.length < 1 ||
    data.variants.length > 10 ||
    !only(data, [
      'version',
      'projectId',
      'source',
      'archiveName',
      'archiveHash',
      'assessmentConfigured',
      'variants',
    ]) ||
    new Set(data.variants.map((v) => v?.id)).size !== data.variants.length
  )
    throw new Error('Neveljaven paket izvirnikov organizatorja.');
  for (const variant of data.variants) {
    if (
      !variant ||
      !only(variant, [
        'id',
        'name',
        'elementCount',
        'rows',
        'workbook',
        'workbookName',
        'ifc',
        'ifcName',
        'model',
      ]) ||
      ![variant.id, variant.name, variant.workbookName, variant.ifcName].every(text) ||
      !Number.isSafeInteger(variant.elementCount) ||
      variant.elementCount < 0 ||
      !Array.isArray(variant.rows) ||
      variant.rows.length > 10000 ||
      new Set(variant.rows.map((r) => r?.id)).size !== variant.rows.length
    )
      throw new Error('Neveljavna varianta izvornega paketa.');
    workbenchArtifact(variant.workbook);
    workbenchArtifact(variant.ifc);
    if (
      variant.workbook.media_type !==
        'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet' ||
      variant.ifc.media_type !== 'application/x-step'
    )
      throw new Error('Vrsta izvirnika se ne ujema z datoteko.');
    for (const row of variant.rows) {
      if (
        !row ||
        !only(row, [
          'id',
          'globalId',
          'tag',
          'storey',
          'layer',
          'material',
          'sourceRow',
          'volume',
          'mass',
          'area',
        ]) ||
        ![row.id, row.globalId, row.tag, row.storey, row.layer, row.material].every(text) ||
        row.id !== `${row.globalId}:${row.layer}` ||
        !Number.isSafeInteger(row.sourceRow) ||
        row.sourceRow < 2 ||
        ![row.volume, row.mass, row.area].every(decimal)
      )
        throw new Error('Neveljavna izvorna vrstica popisa.');
    }
    validateStudyModel(variant.model, variant.ifc.content_hash, variant.rows);
    if (
      !only(variant.model, ['sourceHash', 'schema', 'spaceCount', 'elements']) ||
      variant.model.elements.some(
        (element) =>
          !only(element, [
            'globalId',
            'expressId',
            'name',
            'tag',
            'kind',
            'storey',
            'loadBearing',
            'bearingSource',
            'layers',
          ]) || element.layers.some((layer) => !only(layer, ['rowId', 'category', 'thickness'])),
      )
    )
      throw new Error('Paket izvirnikov vsebuje dodatne podatke modela.');
    if (variant.model.elements.length !== variant.elementCount)
      throw new Error('Število elementov se ne ujema z modelom.');
  }
  return data;
}
