import type { OrganizerPackage } from '../domain/organizerPackage';
import { thermalReference, THERMAL_CATALOG_VERSION } from '../domain/materialThermalCatalog';
import { t, useLocale, getLocale } from '../i18n';
import { Panel } from './ui';
import { openingThermalReferences } from '../domain/openingThermalCatalog';

export function ThermalMaterialCatalogue({ data }: { data: OrganizerPackage }) {
  useLocale();
  const names = [...new Set(data.variants.flatMap((v) => v.rows.map((r) => r.material)))].sort(
    (a, b) => a.localeCompare(b, getLocale()),
  );
  const covered = names.filter((name) => thermalReference(name)).length;
  return (
    <Panel>
      <details className="energy-thermal-catalogue">
        <summary>
          {t('Toplotne lastnosti vseh izbirnih materialov')} · {covered}/{names.length}
        </summary>
        <p>
          {t(
            'Referenčne λ se samodejno uporabijo pri novem scenariju, kadar v IFC-ju ni podprtega podatka. To so označene projektne predpostavke za primerljive materiale; proizvajalec izdelka v IFC-ju s tem ni potrjen. Ročni vnosi imajo prednost.',
          )}
        </p>
        <p>
          {t(
            'Pri oknih in vratih λ sestavin ne nadomesti Uw oziroma Ud celotnega izdelka. Gostota, trdnost in emisijski faktorji se s tem katalogom ne spreminjajo.',
          )}
        </p>
        <div className="energy-table-scroll energy-envelope-table">
          <table>
            <caption>
              {t('Referenčni katalog toplotnih prevodnosti')} · {THERMAL_CATALOG_VERSION}
            </caption>
            <thead>
              <tr>
                <th>{t('Material')}</th>
                <th>λ [W/(m·K)]</th>
                <th>{t('Vir in pogoji uporabe')}</th>
              </tr>
            </thead>
            <tbody>
              {names.map((name) => {
                const reference = thermalReference(name);
                return (
                  <tr key={name}>
                    <td>{name}</td>
                    <td>
                      {reference
                        ? new Intl.NumberFormat(getLocale(), { maximumFractionDigits: 3 }).format(
                            reference.conductivityWmK,
                          )
                        : '—'}
                      <small>{t('Referenčna predpostavka')}</small>
                    </td>
                    <td>
                      {reference ? (
                        <>
                          <a href={reference.sourceUrl} target="_blank" rel="noreferrer">
                            {reference.sourceTitle}
                          </a>
                          <small>
                            {reference.sourceLocator} · {t('Preverjeno')}: 14. 11. 2026
                          </small>
                          <p>{t(reference.note)}</p>
                          {reference.scope === 'constituent' && (
                            <strong>{t('Samo sestavina; potreben je U celotnega izdelka.')}</strong>
                          )}
                        </>
                      ) : (
                        t('Za ta material še ni preverjene referenčne λ.')
                      )}
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        </div>
        <h3>{t('Referenčni Uw za okna in Ud za zunanja vrata')}</h3>
        <p>
          {t(
            'Vrednosti celotnega izdelka se izberejo po sestavi IFC-elementa. Dejanske mere, okvir in izvedba niso certificirani s tem izborom. Notranja vrata ostanejo izločena iz zunanjega ovoja.',
          )}
        </p>
        <div className="energy-table-scroll">
          <table>
            <thead>
              <tr>
                <th>{t('Izdelek za primerjavo')}</th>
                <th>U [W/(m²K)]</th>
                <th>{t('Vir in pogoji uporabe')}</th>
              </tr>
            </thead>
            <tbody>
              {Object.values(openingThermalReferences).map((reference) => (
                <tr key={reference.id}>
                  <td>{reference.sourceTitle}</td>
                  <td>
                    {reference.symbol} ={' '}
                    {new Intl.NumberFormat(getLocale(), { maximumFractionDigits: 3 }).format(
                      reference.uValue,
                    )}
                    <small>{t('Referenčna predpostavka')}</small>
                  </td>
                  <td>
                    <a href={reference.sourceUrl} target="_blank" rel="noreferrer">
                      {reference.sourceTitle}
                    </a>
                    <small>{reference.sourceLocator}</small>
                    <p>{t(reference.note)}</p>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </details>
    </Panel>
  );
}
