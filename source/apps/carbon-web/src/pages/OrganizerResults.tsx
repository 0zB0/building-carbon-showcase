import { Link } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import { useProject } from '../App';
import { useApp } from '../auth';
import { useHistory } from '../data';
import type { Base } from '@building-carbon/contracts';
import { useWorkbenchSession } from '../components/WorkbenchSession';
import { Busy, ErrorNotice, Notice, PageTitle, Panel, State } from '../components/ui';
import { t, useLocale, getLocale } from '../i18n';
import type { OrganizerPackage } from '../domain/organizerPackage';
import { demoScenarioHash, readDemoResult } from '../domain/demoStatics';
import { RelatedQuarryEvidence, SourceInventory } from './ResultsEvidence';
import './ProjectResults.css';

export function ResultsTitle() {
  useLocale();
  return (
    <PageTitle
      title={t('Rezultati')}
      description={t('Pregled trenutne ocene in materialnih variant.')}
    />
  );
}

export function OrganizerResults({
  data,
  packageHash,
}: {
  data: OrganizerPackage;
  packageHash: string;
}) {
  useLocale();
  const { project } = useProject();
  const { journey } = useWorkbenchSession();
  const assessment =
    journey.organizerAssessment?.sourceHash === packageHash
      ? journey.organizerAssessment
      : undefined;
  const link =
    journey.organizerCalculation?.sourceHash === packageHash
      ? journey.organizerCalculation
      : undefined;
  const linkedProject =
    link?.initialized && link.project?.workspace_id === project.workspace_id
      ? link.project
      : undefined;
  const assemblies =
    journey.organizerAssemblies?.studyHash === packageHash
      ? journey.organizerAssemblies.elements.filter((e) => e.proposal !== null)
      : [];
  const changes =
    journey.organizerScenario?.studyHash === packageHash ? journey.organizerScenario.overrides : [];
  const energy =
    journey.buildingEnergy?.packageHash === packageHash ? journey.buildingEnergy.drafts : [];
  const value = (text?: string) => text || t('Manjka v kontekstu LCA');
  return (
    <div className="project-results">
      <ResultsTitle />
      <Panel className="results-current">
        <div className="panel-heading">
          <div>
            <h2>{t('Trenutno stanje projekta')}</h2>
            <p>{data.archiveName}</p>
          </div>
          <span className="badge">{t('Izvorni podatki')}</span>
        </div>
        <dl className="results-settings">
          <div>
            <dt>{t('Izvorne datoteke')}</dt>
            <dd>
              {data.variants.length * 2} <small>IFC / Excel</small>
            </dd>
          </div>
          <div>
            <dt>{t('Ločene variante')}</dt>
            <dd>{data.variants.length}</dd>
          </div>
          <div>
            <dt>{t('Predlogi sestav')}</dt>
            <dd>{assemblies.length}</dd>
          </div>
          <div>
            <dt>{t('Shranjene zamenjave materialov')}</dt>
            <dd>{changes.length}</dd>
          </div>
        </dl>
        <div className="button-row">
          <Link to="../lifecycle">{t('Odpri kontekst življenjskega cikla')}</Link>
          <Link to="../model">{t('Odpri izvorni 3D-model')}</Link>
        </div>
      </Panel>
      {linkedProject && <LinkedCalculation project={linkedProject} />}
      <SourceInventory data={data} />
      <RelatedQuarryEvidence data={data} packageHash={packageHash} />
      <Panel>
        <h2>{t('Kaj manjka in kaj še ni potrjeno')}</h2>
        <p>
          {t(
            'Manjkajoče nastavitve LCA ne izničijo razpoložljivih količin in EPD-predlogov. Obseg Quarry predlogov je A1–A3; obseg končne ocene mora biti določen posebej.',
          )}
        </p>
        <dl className="results-settings">
          <div>
            <dt>{t('Lokacija stavbe')}</dt>
            <dd>{value(assessment?.fields.location)}</dd>
          </div>
          <div>
            <dt>{t('Leto začetka ocene')}</dt>
            <dd>{value(assessment?.fields.startYear)}</dd>
          </div>
          <div>
            <dt>{t('Referenčno obdobje (let)')}</dt>
            <dd>{value(assessment?.fields.referencePeriod)}</dd>
          </div>
          <div>
            <dt>{t('Metodologija in vključene faze')}</dt>
            <dd>{value(assessment?.fields.methodology)}</dd>
          </div>
        </dl>
        {assessment && (
          <>
            <p>
              <strong>{t('Funkcionalna enakovrednost variant')}: </strong>
              {assessment.fields.functionalEquivalence || t('Še ni potrjeno')}
            </p>
            <p>
              <strong>{t('EPD-ji, emisijski faktorji in potrjene povezave')}: </strong>
              {assessment.fields.environmentalSources ||
                t('Predlogi obstajajo ločeno; povezave še niso potrjene v kontekstu LCA.')}
            </p>
          </>
        )}
        {!linkedProject && (
          <Notice>
            {t(
              'Projekt še nima povezanega izračuna GWP. Shranjene nastavitve in predlogi ostajajo prikazani; manjkajoči faktorji niso ničelne emisije.',
            )}
          </Notice>
        )}
      </Panel>
      <SavedStatics data={data} packageHash={packageHash} />
      {energy.length > 0 && (
        <Panel>
          <h2>{t('Shranjeni energijski scenariji')}</h2>
          <p>
            {t(
              'Shranjeni parametri za uporabo stavbe in sončno elektrarno. Rezultati simulacije se pregledajo na strani Uporaba stavbe.',
            )}
          </p>
          <ul>
            {energy.map((draft) => (
              <li key={`${draft.variantId}:${draft.modelHash}:${draft.label}`}>
                {draft.label} ·{' '}
                {data.variants.find((v) => v.id === draft.variantId)?.name ?? draft.variantId} · PV{' '}
                {draft.parameters.pvKwp} kWp
              </li>
            ))}
          </ul>
          <Link to="../building-use?section=energy">{t('Uporaba stavbe')}</Link>
        </Panel>
      )}
      <MaterialExamples variants={data.variants} projectId={data.projectId} />
    </div>
  );
}

function LinkedCalculation({ project }: { project: Base.Project }) {
  useLocale();
  const { api } = useApp();
  const history = useHistory(project.project_id, 'calculations');
  const latest = history.data?.items[0];
  const query = useQuery({
    queryKey: ['results-linked-calculation', project.project_id, latest?.namespace, latest?.id],
    enabled: !!latest,
    queryFn: async ({ signal }) => {
      const result =
        latest!.namespace === 'whole_life_inputs_0_3'
          ? (await api.call('getWholeLifeCalculation', { path: { id: latest!.id }, signal })).data
          : (await api.call('getCalculationSummary', { path: { id: latest!.id }, signal })).data;
      const context = 'input_bundle' in result ? result.input_bundle : result;
      if (
        result.id !== latest!.id ||
        context.project_id !== project.project_id ||
        context.workspace_id !== project.workspace_id
      )
        throw new Error('Izračun ne pripada projektu.');
      return result;
    },
  });
  return (
    <Panel>
      <h2>{t('Shranjeni rezultat GWP')}</h2>
      <ErrorNotice error={history.error ?? query.error} />
      {(history.isPending || (!!latest && query.isPending)) && <Busy />}
      {query.data ? (
        <>
          <State value={query.data.state} />
          <p className="muted">{new Date(query.data.created_at).toLocaleString(getLocale())}</p>
          <div className="result-grid">
            {query.data.report_totals.map((total) => (
              <div className="result-card" key={total.report_set_id}>
                <p>{'label' in total ? t(total.label) : total.report_set_id}</p>
                <strong>
                  {total.known_total_kgco2e}
                  <small>{t('kg CO₂e')}</small>
                </strong>
                <span>
                  {('complete' in total ? total.complete : total.complete_for_profile)
                    ? t('Celoten zahtevani sklop')
                    : t('Znani del · nepopolna pokritost')}
                </span>
              </div>
            ))}
          </div>
          <p className="muted">
            {t('Shranjeni rezultat ohrani svoje vhode. Nove nastavitve zahtevajo nov izračun.')}
          </p>
        </>
      ) : !history.isPending && !history.error && !latest ? (
        <p>{t('Izračunski projekt je povezan, rezultat GWP pa še ni shranjen.')}</p>
      ) : null}
      <Link
        to={`/projects/${project.project_id}/results${latest ? `?snapshot=${latest.id}&namespace=${latest.namespace}` : ''}`}
      >
        {t('Odpri izračunski projekt')}
      </Link>
    </Panel>
  );
}

function SavedStatics({ data, packageHash }: { data: OrganizerPackage; packageHash: string }) {
  useLocale();
  const { api } = useApp();
  const { journey } = useWorkbenchSession();
  const saved = journey.organizerStatics;
  const record =
    saved?.packageHash === packageHash &&
    data.variants.some((v) => v.ifc.content_hash === saved.sourceHash)
      ? saved
      : undefined;
  const query = useQuery({
    queryKey: [
      'results-statics',
      record?.inputHash,
      record?.result?.content_hash,
      journey.organizerAssemblies,
      journey.organizerScenario,
    ],
    enabled: !!record?.result,
    queryFn: async ({ signal }) => {
      const raw = await (
        await api.artifact(record!.result!.artifact_id, record!.result!.content_hash, {
          signal,
          maxBytes: 3 * 1024 * 1024,
        })
      ).text();
      return {
        result: readDemoResult(raw, record!),
        current:
          (await demoScenarioHash(packageHash, record!.sourceHash, journey)) ===
          record!.scenarioHash,
      };
    },
  });
  if (!record) return null;
  const fmt = (n: number) =>
    new Intl.NumberFormat(getLocale(), { maximumFractionDigits: 3 }).format(n);
  return (
    <Panel>
      <h2>{t('Shranjeni rezultat demo statike')}</h2>
      <ErrorNotice error={query.error} />
      {!!record.result && query.isPending && <Busy />}
      {query.data && (
        <>
          {!query.data.current && (
            <Notice tone="warning">
              {t('Shranjeni statični rezultat pripada prejšnjemu scenariju.')}
            </Notice>
          )}
          <dl className="results-settings">
            <div>
              <dt>{t('Največji pomik')}</dt>
              <dd>{fmt(query.data.result.maxDisplacementMm)} mm</dd>
            </div>
            <div>
              <dt>{t('Elementi mreže')}</dt>
              <dd>{query.data.result.elements}</dd>
            </div>
            <div>
              <dt>{t('Računski program')}</dt>
              <dd>{query.data.result.solver}</dd>
            </div>
          </dl>
          <p>{t('Nosilnost ni potrjena')}</p>
        </>
      )}
      {!record.result && <p>{t('Demo račun še nima shranjenega rezultata.')}</p>}
      <Link to="../model">{t('Odpri izvorni 3D-model')}</Link>
    </Panel>
  );
}

type SourceVariant = {
  id: string;
  name: string;
  elementCount: number;
  rows: { material: string }[];
};
const isMaterialExample = (name: string) => /opek|brick|les|wood|timber|clt/iu.test(name);

function VariantFacts({ variant }: { variant: SourceVariant }) {
  useLocale();
  return (
    <>
      <h3>{variant.name}</h3>
      <dl className="results-variant-facts">
        <div>
          <dt>{t('Elementi IFC')}</dt>
          <dd>{variant.elementCount}</dd>
        </div>
        <div>
          <dt>{t('Materialni sloji')}</dt>
          <dd>{variant.rows.length}</dd>
        </div>
        <div>
          <dt>{t('Materiali')}</dt>
          <dd>{new Set(variant.rows.map((r) => r.material)).size}</dd>
        </div>
      </dl>
    </>
  );
}

export function MaterialExamples({
  variants,
  projectId,
}: {
  variants: SourceVariant[];
  projectId: string;
}) {
  useLocale();
  const examples = variants.filter((v) => isMaterialExample(v.name));
  if (!examples.length) return null;
  return (
    <section className="results-examples" aria-labelledby="results-examples-heading">
      <h2 id="results-examples-heading">{t('Primer opeke in lesa')}</h2>
      <p className="muted">
        {t(
          'Podatki iz ločenih izvornih modelov in popisov. Primerjava emisij potrebuje pregledane faktorje in enakovreden obseg.',
        )}
      </p>
      <div className="results-example-grid">
        {examples.map((variant) => (
          <Panel key={variant.id}>
            <VariantFacts variant={variant} />
            <p className="muted">{t('Samo količine ne določajo ogljičnega odtisa.')}</p>
            <Link to={`/projects/${projectId}/model?variant=${encodeURIComponent(variant.id)}`}>
              {t('Odpri to varianto v 3D-modelu')}
            </Link>
          </Panel>
        ))}
      </div>
    </section>
  );
}
