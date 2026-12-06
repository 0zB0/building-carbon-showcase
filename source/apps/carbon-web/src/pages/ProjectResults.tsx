import { useEffect, useState } from 'react';
import type { ReactNode } from 'react';
import { useSearchParams } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import { useProject } from '../App';
import { useApp } from '../auth';
import { useHistory, useResources } from '../data';
import { useWorkbenchSession } from '../components/WorkbenchSession';
import { Busy, ErrorNotice, Notice, Panel, State } from '../components/ui';
import { t, useLocale, getLocale } from '../i18n';
import { Alternatives, Compare, Reports, Results } from './Results';
import { OrganizerProject } from './OrganizerProject';
import { readQuarryStudy } from '../domain/quarryStudy';
import { ResultsTitle, MaterialExamples } from './OrganizerResults';
import { QuarryEvidence } from './ResultsEvidence';
import { SourceComparisonCharts } from './ResultsCharts';
import './ProjectResults.css';

type ResultSection = 'calculation' | 'alternatives' | 'compare' | 'reports';

export function ProjectResults() {
  useLocale();
  const { project } = useProject();
  const session = useWorkbenchSession();
  if (session.persistence === 'loading') return <Busy>{t('Nalagam shranjeno stanje …')}</Busy>;
  if (session.persistenceError) return <ErrorNotice error={session.persistenceError} />;
  if (session.journey.organizerPackage)
    return (
      <OrganizerProject
        projectId={project.project_id}
        source={session.journey.organizerPackage.source}
        view="results"
        readOnly={project.status !== 'active'}
      />
    );
  return <ConfiguredResults />;
}

function ConfiguredResults() {
  useLocale();
  const { project, profile } = useProject();
  const { api } = useApp();
  const [search] = useSearchParams();
  const resources = useResources(project.project_id, project.content_hash);
  const history = useHistory(project.project_id, 'calculations');
  const section = search.get('section');
  const selectedId = !section || section === 'calculation' ? search.get('snapshot') : null;
  const latest = history.data?.items[0];
  const snapshotId = selectedId ?? latest?.id;
  const namespace = selectedId ? search.get('namespace') : latest?.namespace;
  const snapshot = useQuery({
    queryKey: ['results-overview', project.project_id, namespace, snapshotId],
    enabled: !!snapshotId,
    queryFn: async ({ signal }) => {
      const value =
        namespace === 'whole_life_inputs_0_3'
          ? (await api.call('getWholeLifeCalculation', { path: { id: snapshotId! }, signal })).data
          : (await api.call('getCalculationSummary', { path: { id: snapshotId! }, signal })).data;
      const projectId = 'input_bundle' in value ? value.input_bundle.project_id : value.project_id;
      const workspaceId =
        'input_bundle' in value ? value.input_bundle.workspace_id : value.workspace_id;
      if (
        value.id !== snapshotId ||
        projectId !== project.project_id ||
        workspaceId !== project.workspace_id
      )
        throw new Error('Izračun ne pripada projektu.');
      return value;
    },
  });
  const scope = resources.resources.find((r) => r.resource_type === 'assessment_scope');
  return (
    <div className="project-results">
      <ResultsTitle />
      <Panel className="results-current">
        <h2>{t('Trenutno stanje projekta')}</h2>
        <dl className="results-settings">
          <div>
            <dt>{t('Izbrani moduli')}</dt>
            <dd>
              {scope?.payload.module_refs.map((m) => m.module_id).join(', ') ||
                t('Obseg še ni določen')}
            </dd>
          </div>
          <div>
            <dt>{t('Referenčno obdobje')}</dt>
            <dd>
              {project.reference_period.value} {t('let')}
            </dd>
          </div>
          <div>
            <dt>{t('Leto začetka ocene')}</dt>
            <dd>{project.assessment_start_year}</dd>
          </div>
          <div>
            <dt>{t('Metodologija')}</dt>
            <dd>{profile ? t(profile.purpose) : t('Ni podatka')}</dd>
          </div>
        </dl>
        <ErrorNotice error={resources.error ?? history.error ?? snapshot.error} />
        {(resources.isPending || history.isPending || (!!snapshotId && snapshot.isPending)) && (
          <Busy />
        )}
        {snapshot.data ? (
          <>
            <div className="panel-heading">
              <h3>{t('Shranjeni rezultat')}</h3>
              <State value={snapshot.data.state} />
            </div>
            <p className="muted">
              {new Date(snapshot.data.created_at).toLocaleString(getLocale())}
            </p>
            <div className="result-grid">
              {snapshot.data.report_totals.map((total) => (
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
        ) : !history.isPending && !history.error && !snapshotId ? (
          <Notice>
            {t('Projekt še nima shranjenega izračuna. Trenutne nastavitve so prikazane zgoraj.')}
          </Notice>
        ) : null}
      </Panel>
      <StudyExamples />
      <ResultTools />
    </div>
  );
}

function StudyExamples() {
  useLocale();
  const { project } = useProject();
  const { api } = useApp();
  const draft = useWorkbenchSession().journey.quarryStudy;
  const query = useQuery({
    queryKey: ['quarry-study', project.project_id, draft?.source.content_hash],
    enabled: !!draft,
    queryFn: async ({ signal }) =>
      readQuarryStudy(
        await (
          await api.artifact(draft!.source.artifact_id, draft!.source.content_hash, {
            signal,
            maxBytes: 8 * 1024 * 1024,
          })
        ).text(),
        project.project_id,
      ),
  });
  if (!draft) return null;
  if (query.isPending) return <Busy>{t('Nalagam variante.')}</Busy>;
  if (query.error || !query.data) return <ErrorNotice error={query.error} />;
  return (
    <>
      <Panel>
        <SourceComparisonCharts variants={query.data.variants} />
      </Panel>
      <QuarryEvidence study={query.data} choices={draft.choices} name={project.name} />
      <MaterialExamples variants={query.data.variants} projectId={project.project_id} />
    </>
  );
}

function ResultTools() {
  useLocale();
  const [search] = useSearchParams();
  const requested =
    search.get('section') ??
    (search.has('report')
      ? 'reports'
      : search.has('comparison')
        ? 'compare'
        : search.has('snapshot') || search.has('job')
          ? 'calculation'
          : '');
  const [open, setOpen] = useState(new Set([requested]));
  const [visited, setVisited] = useState(new Set([requested]));
  useEffect(() => {
    if (!requested) return;
    setOpen((old) => new Set([...old, requested]));
    setVisited((old) => new Set([...old, requested]));
  }, [requested]);
  const sections: { id: ResultSection; label: string; content: ReactNode }[] = [
    { id: 'calculation', label: t('Izračun in podrobnosti'), content: <Results embedded /> },
    { id: 'alternatives', label: t('Uredi alternative'), content: <Alternatives embedded /> },
    { id: 'compare', label: t('Primerjaj shranjene rezultate'), content: <Compare embedded /> },
    { id: 'reports', label: t('Poročilo in pregled'), content: <Reports embedded /> },
  ];
  return (
    <div className="results-tools">
      {sections.map(({ id, label, content }) => (
        <details
          key={id}
          id={`results-${id}`}
          open={open.has(id)}
          onToggle={(event) => {
            const expanded = event.currentTarget.open;
            setOpen((old) => {
              if (old.has(id) === expanded) return old;
              const next = new Set(old);
              if (expanded) next.add(id);
              else next.delete(id);
              return next;
            });
            if (expanded) setVisited((old) => (old.has(id) ? old : new Set([...old, id])));
          }}
        >
          <summary>{label}</summary>
          {visited.has(id) && <div className="results-tool-content">{content}</div>}
        </details>
      ))}
    </div>
  );
}
