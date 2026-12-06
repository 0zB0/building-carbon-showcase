import { HelpTip } from './Tooltip';
import { createContext, useContext } from 'react';
import './ModelHelp.css';

export const ModelHelpVisibility = createContext(true);

export const modelHelpPoints = {
  volume: [
    'Prostornina izvornega materialnega sloja, izražena v kubičnih metrih.',
    'Podatek je prebran iz pripadajoče vrstice izvornega popisa.',
    'Izbira drugega materiala ne spremeni geometrije ali te vrednosti.',
  ],
  mass: [
    'Masa materiala iz izvornega popisa, izražena v kilogramih.',
    'Velja za izvorni material, ne za njegovo izbrano zamenjavo.',
    'Za novo maso sta potrebni ustrezna gostota in preverjena količina.',
  ],
  area: [
    'Površina izvornega sloja v kvadratnih metrih.',
    'Opisuje površino sloja; ne pomeni tlorisne površine celotne stavbe.',
    'Prazna vrednost ostane neznana in se ne šteje kot nič.',
  ],
  storey: [
    'Etaža, kateri element pripada v izvornem modelu IFC.',
    'Pomaga locirati izbrani element v stavbi.',
    'Ne spreminja geometrije ali materialov.',
  ],
  bearing: [
    'Oznaka pove, ali je element v izvornem IFC označen kot nosilen.',
    'Omejuje izbiro zamenjav nosilnih slojev.',
    'Ni statični izračun; manjkajoča oznaka pomeni neznano nosilnost.',
  ],
  bearingSource: [
    'Ime lastnosti IFC, iz katere je prebrana oznaka nosilnosti.',
    'Na primer Pset_WallCommon.LoadBearing za steno.',
    'Omogoča preverjanje podatka v izvornem modelu.',
  ],
  elementType: [
    'Razred elementa v modelu IFC, na primer IFCWALL za steno.',
    'Določa skupino elementa in njegovo barvo v prikazu vrst.',
    'Ni ime materiala in ne predstavlja izračuna CO₂.',
  ],
  material: [
    'Izbereš predlagani material samo za ta sloj izbranega elementa.',
    'Meni prikaže vse materiale iz izvornih variant; zaklenjene možnosti imajo pojasnilo.',
    'Izbira ostane neshranjena do shranjevanja elementa ali vseh sprememb.',
    'Geometrija in izvorne količine se pri izbiri ne spremenijo.',
  ],
  reset: [
    'Ponovno pokaže vse elemente trenutnega prikaza.',
    'Kamero vrne na pogled celotne stavbe.',
    'Ohrani izbrani element in obstoječe barve.',
  ],
  focus: [
    'Kamero približa izbranemu elementu.',
    'Ne spreminja trenutne vidnosti drugih elementov.',
    'Najprej izberi element v 3D-prikazu ali na seznamu.',
  ],
  isolate: [
    'Začasno prikaže samo izbrani element.',
    'Drugi elementi se skrijejo samo v pogledu; podatki ostanejo ohranjeni.',
    'Celoten pogled obnoviš z gumbom »Celotna stavba«.',
  ],
  colors: [
    'Vrste elementov obarvajo geometrijo po razredih IFC.',
    'Nevtralni prikaz izklopi te barvne oznake.',
    'Modra označuje izbiro; barve ne predstavljajo materialov ali CO₂.',
  ],
  display: [
    'Vklopi ali izklopi izris modela 3D.',
    'Seznam elementov in urejanje materialov ostaneta dosegljiva.',
    'Izklop sprosti vire 3D-prikaza in ne izbriše shranjenih sprememb.',
  ],
} as const;

export function ModelHelp({ kind, label }: { kind: keyof typeof modelHelpPoints; label: string }) {
  const visible = useContext(ModelHelpVisibility);
  if (!visible) return null;
  return <HelpTip label={label}>{modelHelpPoints[kind]}</HelpTip>;
}
