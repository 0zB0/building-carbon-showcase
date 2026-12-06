/** Reviewed reference assumptions for the exact names in the organizer catalogue.
 * These are analogues, not product declarations for the unidentified IFC products.
 * Never use category/name fragments to silently match an unknown material.
 */
export const THERMAL_CATALOG_VERSION = 'organizer-thermal-2026-11-14-v1';
export type MaterialThermalReference = {
  conductivityWmK: number;
  sourceTitle: string;
  sourceUrl: string;
  sourceLocator: string;
  note: string;
  scope: 'layer' | 'constituent';
};
const lignum = (id: string) => `https://lignumdata.ch/system/sia_products/${id}?locale=en`;
const sources = {
  concrete: ['Lignum / SIA · EN ISO 10456', lignum('870')],
  plainConcrete: ['Lignum / SIA · EN ISO 10456', lignum('875')],
  steel: ['Lignum / SIA · EN ISO 10456', lignum('913')],
  bitumen: [
    'Lignum / SIA · EN ISO 10456',
    'https://lignumdata.ch/system/sia_products?locale=en&sia_material_group=2',
  ],
  wood: [
    'Lignum / SIA · EN ISO 10456',
    'https://lignumdata.ch/system/sia_products?locale=en&sia_material_group=18',
  ],
  brick: [
    'Lignum / SIA · SN EN 1745',
    'https://lignumdata.ch/system/sia_products?locale=en&sia_material_group=20',
  ],
  pvc: [
    'DIBt · ETA-17/0261',
    'https://www.dibt.de/pdf_storage/2017/ETA-17%210261%288.03.01-122%2113%29e.pdf',
  ],
  glass: [
    'Saint-Gobain Sekurit · Glass properties',
    'https://www.saint-gobain-sekurit.com/glass-propreties',
  ],
  eps: [
    'Austrotherm EPS AF39/AFF39 · tehnični list',
    'https://www.austrotherm.hr/fileadmin/user_upload/HR/Download/Tehnicki_listovi/Tehnicki_List_-_Austrotherm_EPS_AF39_AFF39_SLO.pdf',
  ],
  xps: [
    'FIBRANxps 300-I · tehnični list',
    'https://fibran.si/wp-content/uploads/sites/7/2024/11/SI_TDS_FIBRANxps_300-I.pdf',
  ],
  wool: ['ROCKWOOL RW3 · tehnični podatki', 'https://www.rockwool.com/uk/products/rw3/'],
  fibre: [
    'STEICO universal dry · tehnični list',
    'https://www.steico.com/fileadmin/user_upload/importer/downloads/produktinformationen_holzfaser-dmmstoffe/STEICO_technical-data-sheet_universal-dry_DEU-AUT-CHE_de_i.pdf',
  ],
  clt: [
    'best wood CLT / CLT XL · tehnični podatki',
    'https://www.schneider-holz.com/en/service/downloads/download/technical-information-clt-and-clt-xl/',
  ],
  gypsum: [
    'Knauf GKB · tehnični list',
    'https://knauf.com/api/download-center/v1/assets/01a551a7-31cb-49ac-b2dc-c2a4ba04607d?download=true',
  ],
  gypsumFibre: [
    'fermacell · Gypsum fibreboard',
    'https://www.fermacell.com/eu-en/products/wall-solutions/gypsum-fibreboard',
  ],
  plaster: [
    'Baumit MPI 25 · izjava o lastnostih',
    'https://hec01-00.ebau.at/pimdam/SI/pdf/DoP_MPI_25.pdf',
  ],
  finish: [
    'Baumit SilikatTop · tehnični list',
    'https://baumit.si/files/si/pdf_files/pds_silikattop_bsi_si_26664.pdf',
  ],
  screed: [
    'Baumit Estrich · tehnični podatki',
    'https://www.baumit-selbermachen.de/estrich-boden/estrich-estrich_pid_11_8817.html',
  ],
  gravel: [
    'EnergyPlus 24.2 · Auxiliary Programs',
    'https://energyplus.net/assets/nrel_custom/pdfs/pdfs_v24.2.0/AuxiliaryPrograms.pdf',
  ],
} as const;
function reference(
  value: number,
  source: keyof typeof sources,
  locator: string,
  note: string,
  scope: 'layer' | 'constituent' = 'layer',
): MaterialThermalReference {
  return {
    conductivityWmK: value,
    sourceTitle: sources[source][0],
    sourceUrl: sources[source][1],
    sourceLocator: locator,
    note,
    scope,
  };
}
export const materialThermalCatalog: Readonly<Record<string, MaterialThermalReference>> = {
  'Armirani beton C25/30': reference(
    2.3,
    'concrete',
    'SIA 3.01',
    'Referenca za armirani beton z 1 % jekla; delež armature, agregat in vlaga konkretnega izdelka niso potrjeni.',
  ),
  'Armaturno jeklo B500B': reference(
    50,
    'steel',
    'SIA 8.07',
    'Referenca za navadno jeklo. Armatura brez debeline ni zaporedni toplotni sloj; toplotni mostovi niso zajeti.',
  ),
  'Podložni beton C12/15': reference(
    2,
    'plainConcrete',
    'SIA 3.06',
    'Referenca za navadni beton gostote 2400 kg/m³. Trdnostni razred sam ne določa toplotne prevodnosti.',
  ),
  'Bitumenska hidroizolacija': reference(
    0.23,
    'bitumen',
    'SIA 2.2 · membrane',
    'Referenca za bitumensko membrano; polnila in nosilci konkretnega izdelka lahko spremenijo vrednost.',
  ),
  'Toplotna izolacija XPS': reference(
    0.035,
    'xps',
    'λD · 100 mm',
    'Primer XPS 300-I debeline 100 mm. Prevodnost je odvisna od debeline in tipa plošče; uporabi projektni podatek, ko je znan.',
  ),
  'Cementni estrih': reference(
    1.4,
    'screed',
    'Wärmeleitfähigkeit',
    'Primer cementnega estriha Baumit; ni potrjena identifikacija izdelka v IFC-ju.',
  ),
  'Silikatni zaključni omet': reference(
    0.7,
    'finish',
    'Tehnični podatki · str. 1',
    'Primer silikatnega zaključnega ometa; sestava konkretnega izdelka ni določena.',
  ),
  'Toplotna izolacija EPS': reference(
    0.039,
    'eps',
    'λD · AF39/AFF39',
    'Primer belega fasadnega EPS. Grafitni in drugi razredi EPS imajo drugačne vrednosti.',
  ),
  'Apneno-cementni omet': reference(
    0.45,
    'plaster',
    'λ10,dry · P = 50 %',
    'Primer MPI 25: suha tabelarična vrednost. Projektna vlaga in toplotni popravki niso vključeni.',
  ),
  'PVC okenski okvir': reference(
    0.17,
    'pvc',
    'Table C.7 · str. 26',
    'Vrednost velja za polni PVC-U. Komore, ojačitve in geometrija profila zahtevajo Uf oziroma Uw celotnega okna.',
    'constituent',
  ),
  'Troslojno izolacijsko steklo': reference(
    0.8,
    'glass',
    'Thermal properties · float glass',
    'Vrednost velja samo za trdno steklo. Plinske reže in premazi zahtevajo Ug zasteklitve ter Uw celotnega okna.',
    'constituent',
  ),
  'Les (vrata)': reference(
    0.13,
    'wood',
    'SIA 18.02 · 500 kg/m³',
    'Predpostavka mehkega lesa gostote 500 kg/m³. Sestavljena vrata potrebujejo Ud celotnega izdelka.',
    'constituent',
  ),
  'Mavčno-kartonska plošča': reference(
    0.21,
    'gypsum',
    'Wärmeleitfähigkeit λ',
    'Primer standardne plošče GKB; drugi razredi in gostote se lahko razlikujejo.',
  ),
  'Kamena volna': reference(
    0.034,
    'wool',
    'Thermal conductivity',
    'Primer plošče RW3. Razred in gostota vgrajene kamene volne nista določena.',
  ),
  Prodec: reference(
    1.9,
    'gravel',
    '§ 3.14.2.18 · str. 126',
    'Orientacijska referenca za prod iz modela podlage; vlažnost, zbitost in strešno nasutje zahtevajo projektno preverjanje.',
  ),
  'Opečni modularni blok': reference(
    0.44,
    'brick',
    'SIA 20.01 · Modulbackstein',
    'Referenca modularnega opečnega zidovja gostote 1100 kg/m³. Smer votlin, malta in tip zidaka vplivajo na vrednost.',
  ),
  'Lesena fasadna obloga (macesen)': reference(
    0.13,
    'wood',
    'SIA 18.02 · 500 kg/m³',
    'Približek mehkega lesa pri referenčni gostoti 500 kg/m³. Gostota, smer vlaken in vlaga macesna zahtevajo preverjanje.',
  ),
  'Lesena vlaknena izolacija': reference(
    0.045,
    'fibre',
    'λD · 35 mm',
    'Primer trde plošče universal dry pri 35 mm. Mehke in vpihane izolacije ter druge debeline imajo drugačne vrednosti.',
  ),
  'Križno lepljen les (CLT)': reference(
    0.12,
    'clt',
    'Heat conductivity · ETA-21/0568',
    'Primer CLT pravokotno na ploščo; vrsta lesa, gostota in vlaga konkretnega panela niso potrjene.',
  ),
  'Mavčno-vlaknena plošča': reference(
    0.32,
    'gypsumFibre',
    'Thermal conductivity',
    'Primer mavčno-vlaknene plošče fermacell; ni potrjena identifikacija izdelka v IFC-ju.',
  ),
  'Lesen okenski okvir (smreka)': reference(
    0.13,
    'wood',
    'SIA 18.02 · 500 kg/m³',
    'Referenca polnega mehkega lesa. Profil in rob zasteklitve zahtevata Uf oziroma Uw celotnega okna.',
    'constituent',
  ),
};
export function thermalReference(material: string): MaterialThermalReference | undefined {
  return Object.hasOwn(materialThermalCatalog, material)
    ? materialThermalCatalog[material]
    : undefined;
}
