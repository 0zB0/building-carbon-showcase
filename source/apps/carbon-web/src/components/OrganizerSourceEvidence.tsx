import { FileCode2, FileSearch, Import } from 'lucide-react';
import { t, useLocale } from '../i18n';
import type { IfcSourceProperty, OrganizerIfcEvidence } from '../domain/organizerIfcEvidence';
import { materialSourceEvidence } from '../domain/organizerIfcEvidence';
import { Button } from './ui';
function Properties({ properties }: { properties: IfcSourceProperty[] }) {
  return (
    <dl className="assembly-ifc-properties">
      {properties.map((property, i) => (
        <div key={`${property.setRef}:${property.propertyRef}:${i}`}>
          <dt>
            {property.name}
            <small>
              {property.setName} · {property.setRef} · {property.propertyRef}
            </small>
          </dt>
          <dd>
            <strong>{property.value}</strong>
            <small>{property.valueType}</small>
            {property.name === 'MassDensity' &&
              (property.densityKgM3 === null ? (
                <span className="assembly-status">{t('Enota gostote v IFC ni potrjena')}</span>
              ) : (
                <span>{property.densityKgM3} kg/m³</span>
              ))}
          </dd>
        </div>
      ))}
    </dl>
  );
}
export function OrganizerSourceElementEvidence({
  evidence,
  globalId,
  filename,
}: {
  evidence: OrganizerIfcEvidence | undefined;
  globalId: string;
  filename: string;
}) {
  useLocale();
  const element = evidence?.elements.find((e) => e.globalId === globalId);
  const unread = !evidence
    ? t('Berem lastnosti IFC …')
    : evidence.parseState !== 'read'
      ? t('Lastnosti IFC niso prebrane; podatki ostajajo neznani.')
      : null;
  return (
    <details className="assembly-provenance assembly-source-evidence">
      <summary>
        <FileSearch size={14} aria-hidden="true" />
        {t('Lastnosti izvornega elementa IFC')}
      </summary>
      <p>
        {filename} · {element ? `#${element.expressId}` : globalId}
      </p>
      <p>{t('Vrednosti pripadajo izvorni sestavi in niso potrditev novega predloga.')}</p>
      {unread ? (
        <p>{unread}</p>
      ) : (
        <>
          {element?.properties.length ? (
            <Properties properties={element.properties} />
          ) : (
            <p>{t('Za ta element ni prebranih mehanskih lastnosti IFC.')}</p>
          )}
          <p>
            {t('Statični model IFC')}:{' '}
            {evidence?.analysisModelRefs.length
              ? t('Zapis obstaja; povezava in ustreznost še nista preverjeni.')
              : t('Ni prebranega analitičnega modela.')}
          </p>
        </>
      )}
    </details>
  );
}
export function OrganizerSourceMaterialEvidence({
  evidence,
  globalId,
  material,
  filename,
  disabled,
  onUseDensity,
}: {
  evidence: OrganizerIfcEvidence | undefined;
  globalId: string;
  material: string;
  filename: string;
  disabled: boolean;
  onUseDensity: (value: string, proof: string) => void;
}) {
  useLocale();
  const matches = materialSourceEvidence(evidence, globalId, material);
  const densities = matches.flatMap((m) => m.properties.filter((p) => p.name === 'MassDensity'));
  const density = matches.length === 1 && densities.length === 1 ? densities[0] : undefined;
  return (
    <details className="assembly-provenance assembly-source-evidence">
      <summary>
        <FileCode2 size={14} aria-hidden="true" />
        {t('Lastnosti izvornega materiala IFC')}
      </summary>
      <p>{filename}</p>
      {matches.length ? (
        matches.map((m) => (
          <div key={m.materialRef}>
            <p>
              {m.name} · {m.materialRef}
            </p>
            <Properties properties={m.properties} />
          </div>
        ))
      ) : (
        <p>
          {!evidence
            ? t('Berem lastnosti IFC …')
            : evidence.parseState !== 'read'
              ? t('Lastnosti IFC niso prebrane; podatki ostajajo neznani.')
              : t('Povezava materiala z elementom IFC ni potrjena.')}
        </p>
      )}
      <p>
        {t(
          'Gostota brez potrjene enote ostane izvorno opažanje. Za količine se še naprej uporablja izvorni popis ali dokumentiran vnos.',
        )}
      </p>
      {density?.densityKgM3 && density.densityKgM3 !== '0' && (
        <Button
          variant="outline"
          disabled={disabled}
          onClick={() =>
            onUseDensity(
              density.densityKgM3!,
              `${filename}@${evidence!.sourceHash} · ${matches[0].materialRef} · ${density.setRef} · ${density.propertyRef} · ${density.resolvedUnitRefs.join(', ')}`,
            )
          }
        >
          <Import size={14} />
          {t('Uporabi izvorno gostoto IFC')}
        </Button>
      )}
    </details>
  );
}
