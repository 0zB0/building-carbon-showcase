import { useState } from 'react';
import { Link, useParams, useSearchParams } from 'react-router';
import { ChevronDown, RotateCw, Zap } from 'lucide-react';
import { useProject } from '../App';
import { t, useLocale } from '../i18n';
import { averageReplacementOptInV2 } from '../domain/averageReplacements';
import { PageTitle, Notice } from '../components/ui';
import { AverageReplacements } from './AverageReplacements';
import { AverageReplacementsV2 } from './AverageReplacementsV2';
import { ExtendedResources } from './Resources';
import './BuildingUse.css';
import { IfcEnergyWorkbench, ConnectedIfcEnergy } from '../components/IfcEnergyWorkbench';
import type { OrganizerPackage } from '../domain/organizerPackage';
import type { AssemblyScenario } from '../domain/organizerAssemblies';
import type { ModelScenario } from '../domain/modelScenarios';

function ReplacementInputs() {
  const { profile } = useProject();
  return profile && averageReplacementOptInV2(profile) ? (
    <AverageReplacementsV2 embedded />
  ) : (
    <AverageReplacements embedded />
  );
}

export function BuildingUse({
  sourceOnly = false,
  embedded = false,
  energyContext,
}: {
  sourceOnly?: boolean;
  embedded?: boolean;
  energyContext?: {
    data: OrganizerPackage;
    packageHash: string;
    variantId: string;
    onVariantChange: (id: string) => void;
    assemblies?: AssemblyScenario;
    legacy?: ModelScenario;
    readOnly: boolean;
  };
}) {
  useLocale();
  const { projectId } = useParams();
  const [search] = useSearchParams();
  const energyFirst = search.get('section') === 'energy';
  // Mount a flow on first opening and retain it when collapsed so pending
  // inputs are not discarded by opening the other part of the same page.
  const [replacementsOpened, setReplacementsOpened] = useState(!energyFirst);
  const [energyOpened, setEnergyOpened] = useState(energyFirst);
  return (
    <div className="building-use">
      {!embedded && (
        <PageTitle
          title={t('Uporaba stavbe')}
          description={t(
            'Zamenjave materialov ter poraba energije in vode v obdobju uporabe stavbe.',
          )}
        />
      )}
      {energyContext ? (
        <IfcEnergyWorkbench {...energyContext} />
      ) : (
        !sourceOnly && <ConnectedIfcEnergy />
      )}
      {sourceOnly && !energyContext && (
        <Notice>
          {t(
            'Za uporabo teh podatkov v izračunu najprej določi kontekst in poveži izbrano varianto.',
          )}{' '}
          <Link to={`/projects/${projectId}/lifecycle`}>
            {t('Odpri kontekst življenjskega cikla')}
          </Link>
        </Notice>
      )}
      <details
        className="building-use-section"
        open={!energyFirst && !energyContext}
        onToggle={(event) => {
          if (event.currentTarget.open) setReplacementsOpened(true);
        }}
      >
        <summary>
          <RotateCw size={18} aria-hidden="true" />
          <span>{t('Zamenjave materialov')}</span>
          <ChevronDown size={16} aria-hidden="true" />
        </summary>
        <div className="building-use-content">
          {sourceOnly ? (
            <p>
              {t(
                'Življenjska doba materialov določa njihov povprečni prispevek zamenjav v izbranem obdobju. Količine in proizvodni faktorji morajo biti povezani z izbrano varianto.',
              )}
            </p>
          ) : (
            replacementsOpened && <ReplacementInputs />
          )}
        </div>
      </details>
      {!energyContext && (
        <details
          className="building-use-section"
          open={energyFirst}
          onToggle={(event) => {
            if (event.currentTarget.open) setEnergyOpened(true);
          }}
        >
          <summary>
            <Zap size={18} aria-hidden="true" />
            <span>{t('Energija in voda')}</span>
            <ChevronDown size={16} aria-hidden="true" />
          </summary>
          <div className="building-use-content">
            {sourceOnly ? (
              <p>
                {t(
                  'Porabo energije in vode med uporabo stavbe poveži z ustreznimi emisijskimi faktorji, obdobji in dokazili. Voda vključuje oskrbo, ponovno uporabo ter obdelavo odpadne vode.',
                )}
              </p>
            ) : (
              energyOpened && <ExtendedResources embedded />
            )}
          </div>
        </details>
      )}
    </div>
  );
}
