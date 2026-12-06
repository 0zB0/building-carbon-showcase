/** Whole-product analogues for explicitly requested indicative simulations.
 * No source IFC product or installed-product certificate is identified by these.
 */
export const OPENING_THERMAL_VERSION = 'opening-reference-2026-11-14-v1';
export type OpeningThermalReference = {
  id: string;
  symbol: 'Uw' | 'Ud';
  uValue: number;
  sourceTitle: string;
  sourceUrl: string;
  sourceLocator: string;
  note: string;
};
export const openingThermalReferences: Readonly<Record<string, OpeningThermalReference>> = {
  pvcTriple: {
    id: 'pvc-triple',
    symbol: 'Uw',
    uValue: 0.78,
    sourceTitle: 'MIK · PVC Elegance Line',
    sourceUrl:
      'https://www.mik-ce.si/wp-content/uploads/2020/11/MIK-Celje-Katalog-okna-in-vrata.pdf',
    sourceLocator: 'PVC Elegance Line · standardna troslojna zasteklitev Ug = 0,6',
    note: 'Referenčno celotno PVC-okno s troslojno zasteklitvijo. Profil, distančnik in velikost izdelka v IFC-ju niso potrjeni; Uw je primerjalna predpostavka, površina pa ostane iz IFC-ja.',
  },
  woodTriple: {
    id: 'spruce-triple',
    symbol: 'Uw',
    uValue: 0.91,
    sourceTitle: 'M SORA · NATURA 3',
    sourceUrl: 'https://www.m-sora.si/app/uploads/2022/10/okna-M-SORA-2021.pdf',
    sourceLocator: 'Primerjalna tabela · NATURA 3 · Ug = 0,6',
    note: 'Referenčno leseno okno NATURA 3 s troslojno zasteklitvijo. Vrsta okvirja ustreza skupini smrekovih oken; izdelek in referenčne mere niso potrjeni za ta IFC.',
  },
  woodEntrance: {
    id: 'wood-entrance',
    symbol: 'Ud',
    uValue: 1.3,
    sourceTitle: 'M SORA · standardna lesena vhodna vrata',
    sourceUrl: 'https://www.m-sora.si/app/uploads/2022/10/2021-vrata-m-sora.pdf',
    sourceLocator: 'Stran 8 · standardna izvedba, smreka · Ud do 1,3',
    note: 'Referenca za celotna standardna lesena vhodna vrata iz smreke. Krilo, polnilo, prag, zasteklitev in mere vgrajenega izdelka niso potrjeni. Notranja vrata se izločijo iz zunanjega ovoja.',
  },
};
export function openingThermalReference(
  kind: string,
  materials: string[],
  isExternal: boolean | null,
): OpeningThermalReference | null {
  const names = [...new Set(materials)].sort();
  const matches = (expected: string[]) =>
    names.length === expected.length && expected.every((name) => names.includes(name));
  if (kind.toUpperCase() === 'IFCWINDOW') {
    if (matches(['PVC okenski okvir', 'Troslojno izolacijsko steklo']))
      return openingThermalReferences.pvcTriple;
    if (matches(['Lesen okenski okvir (smreka)', 'Troslojno izolacijsko steklo']))
      return openingThermalReferences.woodTriple;
  }
  if (kind.toUpperCase() === 'IFCDOOR' && isExternal === true && matches(['Les (vrata)']))
    return openingThermalReferences.woodEntrance;
  return null;
}
