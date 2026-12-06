import { ProjectActivity } from './pages/ProjectActivity';
import { LogoutButton } from './components/LogoutButton';
import { AppearanceControls } from './components/AppearanceControls';
import { usePreferences } from './preferences';
import { t, useLocale, getLocale } from './i18n';
import { useEffect, useRef, useState } from 'react';
import {
  Link,
  Navigate,
  Outlet,
  Route,
  Routes,
  useLocation,
  useOutletContext,
  useParams,
} from 'react-router';
import { useQuery } from '@tanstack/react-query';
import type { Base } from '@building-carbon/contracts';
import {
  Activity,
  ArrowLeft,
  ArrowLeftRight,
  Building2,
  ChartColumn,
  ChevronDown,
  ChevronRight,
  FileCheck2,
  FileText,
  GitBranch,
  Layers3,
  ClipboardList,
  Link2,
  Menu,
  Target,
  Truck,
  Upload,
  Zap,
} from 'lucide-react';
import { useApp } from './auth';
import { Toaster } from 'sonner';
import { ProjectOverview } from './pages/ProjectOverview';
import { ProjectWorkbench } from './pages/ProjectWorkbench';
import { ProjectModel } from './pages/ProjectModel';
import { WorkbenchSessionProvider, useWorkbenchSession } from './components/WorkbenchSession';
import { OrganizerProject } from './pages/OrganizerProject';
import { ProjectNavigation } from './components/ProjectNavigation';
import { Busy, Button, ErrorNotice, Notice, State } from './components/ui';
import { HelpTip } from './components/Tooltip';
import { Projects, Scope } from './pages/Projects';
import { Inventory, Imports } from './pages/Inventory';
import { Sources, Matching } from './pages/Sources';
import { ResourcePage } from './pages/Resources';
import { Jobs } from './pages/Results';
import { ProjectResults } from './pages/ProjectResults';
import { BuildingUse } from './pages/BuildingUse';

export interface ProjectContext {
  initialModuleRefs?: readonly Base.ModuleRef[];
  project: Base.Project;
  etag: string;
  profile: Base.MethodologyProfileRevision | undefined;
  refresh: () => Promise<unknown>;
}
export function useProject(): ProjectContext {
  return useOutletContext<ProjectContext>();
}
const sections = [
  ['overview', 'Pregled projekta'],
  ['workflow', 'Dokumenti in pregled'],
  ['model', '3D model in scenariji'],
  ['scope', 'Namen in obseg'],
  ['inventory', 'Popis in model'],
  ['imports', 'Uvoz'],
  ['sources', 'Viri in dokazila'],
  ['matching', 'Povezave materialov'],
  ['lifecycle', 'Prevoz in življenjski scenarij'],
  ['building-use', 'Uporaba stavbe'],
  ['results', 'Rezultati'],
  ['alternatives', 'Alternative'],
  ['compare', 'Primerjava'],
  ['reports', 'Poročilo in pregled'],
  ['jobs', 'Opravila'],
  ['activity/carbon-demo', '3D-demo in primerjava'],
  ['activity/passport', 'Demo potni list'],
  ['activity/helmet', 'Čelada in senzorji'],
  ['activity/blackbox', 'Črna skrinjica'],
  ['activity/pitch', 'Predstavitev'],
  ['activity/energy-study', 'Varčna hiša'],
] as const;
const sectionPresentation = {
  model: { icon: Building2, help: 'Izberi element IFC in preveri materialni scenarij.' },
  workflow: {
    icon: Upload,
    help: 'Skupni uvoz dokumentov in pregled odprtih vprašanj na enem mestu.',
  },
  overview: {
    icon: ClipboardList,
    help: 'Obseg, shranjeni rezultati in preverljiva EPD-dokazila na enem mestu.',
  },
  scope: { icon: Target, help: 'Določi namen, vključene dele stavbe in pravila izračuna.' },
  inventory: { icon: Layers3, help: 'Preglej postavke, količine in elemente modela.' },
  imports: {
    icon: Upload,
    help: 'Dodaj popis ali model in preglej predlagane podatke pred potrditvijo.',
  },
  sources: { icon: FileText, help: 'Dodaj EPD-je in preveri, na katerih virih temeljijo podatki.' },
  matching: { icon: Link2, help: 'Poveži materiale s primernimi podatki o njihovem odtisu.' },
  lifecycle: { icon: Truck, help: 'Dopolni prevoz, vgradnjo, vzdrževanje in konec uporabe.' },
  'building-use': {
    icon: Zap,
    help: 'Uredi zamenjave materialov ter energijo in vodo med uporabo stavbe.',
  },
  results: {
    icon: ChartColumn,
    help: 'Preglej trenutno stanje, rezultate in primere materialnih variant na eni strani.',
  },
  alternatives: {
    icon: GitBranch,
    help: 'Pripravi spremembo in ohrani prvotno različico projekta.',
  },
  compare: {
    icon: ArrowLeftRight,
    help: 'Primerjaj rezultate na istem obsegu in preveri razliko.',
  },
  reports: {
    icon: FileCheck2,
    help: 'Pripravi poročilo, preglej odobritve in zgodovino dokumentov.',
  },
  jobs: { icon: Activity, help: 'Spremljaj uvoze, izračune in pripravo poročil.' },
};
const navigationGroups = [
  { id: 'project', label: 'Projekt', paths: ['overview', 'workflow', 'model'] },
  {
    id: 'inputs',
    label: 'Vhodi in pregled',
    paths: ['scope', 'inventory', 'imports', 'sources', 'matching'],
  },
  {
    id: 'lifecycle',
    label: 'Življenjski cikel',
    paths: ['lifecycle', 'building-use'],
  },
  {
    id: 'results',
    label: 'Rezultati',
    paths: ['results'],
  },
  {
    id: 'activity',
    label: 'Dejavnost',
    paths: [
      'jobs',
      'activity/carbon-demo',
      'activity/passport',
      'activity/helmet',
      'activity/blackbox',
      'activity/pitch',
      'activity/energy-study',
    ],
  },
].map((group) => ({
  id: group.id,
  label: group.label,
  items: sections
    .filter(([path]) => group.paths.includes(path))
    .map(([path, label]) => {
      const { icon: Icon, help } = sectionPresentation[
        path as keyof typeof sectionPresentation
      ] ?? { icon: Activity, help: 'Ločen demonstracijski prikaz.' };
      return { value: path, label, help, icon: <Icon size={17} strokeWidth={1.8} /> };
    }),
}));
function FocusRoute() {
  useLocale();
  const { pathname } = useLocation();
  useEffect(() => {
    document.getElementById('main')?.focus({ preventScroll: true });
    window.scrollTo(0, 0);
  }, [pathname]);
  return null;
}
function ResultsRedirect({ section }: { section: string }) {
  const location = useLocation();
  const search = new URLSearchParams(location.search);
  search.set('section', section);
  return (
    <Navigate replace to={{ pathname: '../results', search: `?${search}`, hash: location.hash }} />
  );
}
export function App() {
  const { theme } = usePreferences();
  useLocale();
  const { api, session } = useApp();
  const capabilities = useQuery({
    queryKey: ['capabilities'],
    queryFn: async ({ signal }) => (await api.call('getCapabilities', { signal })).data,
    staleTime: 300_000,
  });
  return (
    <>
      <a className="skip-link" href="#main">
        {t('Preskoči na vsebino')}
      </a>
      <FocusRoute />
      <Toaster
        theme={theme}
        position="bottom-right"
        closeButton
        toastOptions={{ duration: 5000 }}
      />
      <header className="topbar">
        <Link to="/projects" className="brand" aria-label={t('Building Carbon')}>
          <svg className="brand-drawing" viewBox="0 0 34 34" fill="none" aria-hidden="true">
            <path d="M5 5h24v24H5zM5 17h12V5M17 17h12M17 17v12" />
            <path className="brand-opening" d="M11 5h6M29 17v6M11 29h6" />
            <path className="brand-detail" d="M8 8h6v6H8zM20 20h6v6h-6z" />
          </svg>
          <span className="brand-name">{t('Building Carbon')}</span>
        </Link>
        <div className="topbar-context">
          <AppearanceControls />
          <HelpTip label={t('Kako začeti')}>
            {t(
              'Začni s projektom in popisom ali modelom. Nato preveri vire in povezave materialov, dopolni manjkajoče podatke ter odpri izračun. Rezultat vedno preglej skupaj z njegovim obsegom in omejitvami.',
            )}
          </HelpTip>
          <span className="identity">
            <span className="identity-avatar" aria-hidden="true">
              {session.displayName
                .split(/[\s.@]+/u)
                .filter(Boolean)
                .slice(0, 2)
                .map((part) => part[0])
                .join('')
                .toLocaleUpperCase(getLocale())}
            </span>
            <span>{session.displayName}</span>
          </span>
          <LogoutButton />
        </div>
      </header>
      <ErrorNotice
        error={capabilities.error}
        retry={() => {
          void capabilities.refetch();
        }}
      />
      <Routes>
        <Route path="/" element={<Projects />} />
        <Route path="/projects" element={<Projects />} />
        <Route path="/projects/new" element={<Projects creating />} />
        <Route path="/projects/:projectId" element={<ProjectLayout />}>
          <Route index element={<ProjectOverview />} />
          <Route path="overview" element={<ProjectOverview />} />
          <Route path="workflow" element={<ProjectWorkbench />} />
          <Route path="model" element={<ProjectModel />} />
          <Route path="scope" element={<Scope />} />
          <Route path="inventory" element={<Inventory />} />
          <Route path="imports" element={<Imports />} />
          <Route path="sources" element={<Sources />} />
          <Route path="matching" element={<Matching />} />
          <Route
            path="lifecycle"
            element={
              <ResourcePage
                types={['transport_plan', 'lifecycle_plan', 'biogenic_stocks']}
                title={t('Prevoz in življenjski scenarij')}
              />
            }
          />
          <Route path="building-use" element={<BuildingUse />} />
          <Route path="energy" element={<BuildingUse />} />
          <Route path="average-replacements" element={<BuildingUse />} />
          <Route path="results" element={<ProjectResults />} />
          <Route path="alternatives" element={<ResultsRedirect section="alternatives" />} />
          <Route path="compare" element={<ResultsRedirect section="compare" />} />
          <Route path="reports" element={<ResultsRedirect section="reports" />} />
          <Route path="jobs" element={<Jobs />} />
          <Route path="activity/:activity" element={<ProjectActivity />} />
        </Route>
        <Route
          path="*"
          element={
            <main id="main" tabIndex={-1} className="standalone">
              <h1>{t('Pogled ne obstaja.')}</h1>
              <Button asChild>
                <Link to="/projects">{t('Odpri projekte')}</Link>
              </Button>
            </main>
          }
        />
      </Routes>
    </>
  );
}
function ProjectLayout() {
  useLocale();
  const { projectId = '' } = useParams(),
    { api } = useApp();
  const project = useQuery({
    queryKey: ['project', projectId],
    queryFn: ({ signal }) => api.call('getProject', { path: { id: projectId }, signal }),
  });
  useEffect(() => {
    if (project.isSuccess) document.getElementById('main')?.focus({ preventScroll: true });
  }, [project.isSuccess, projectId]);
  const profiles = useQuery({
    queryKey: ['profiles'],
    queryFn: async ({ signal }) =>
      (await api.call('listMethodologyProfiles', { query: { limit: 200 }, signal })).data,
  });
  if (project.isPending)
    return (
      <main className="standalone" id="main" tabIndex={-1}>
        <Busy>{t('Nalagam projekt …')}</Busy>
      </main>
    );
  if (!project.data)
    return (
      <main className="standalone" id="main" tabIndex={-1}>
        <ErrorNotice
          error={project.error}
          retry={() => {
            void project.refetch();
          }}
        />
        <Link to="/projects">{t('Nazaj na projekte')}</Link>
      </main>
    );
  const p = project.data.data;
  const profile = profiles.data?.items.find((x) => x.id === p.methodology_profile_revision_id);
  return (
    <WorkbenchSessionProvider key={p.project_id} api={api} projectId={p.project_id}>
      <ProjectShell
        context={{
          project: p,
          etag: project.data.etag ?? `"${p.content_hash}"`,
          profile,
          refresh: () => project.refetch(),
        }}
      />
    </WorkbenchSessionProvider>
  );
}
function ProjectShell({ context }: { context: ProjectContext }) {
  useLocale();
  const { project: p } = context;
  const projectId = p.project_id;
  const session = useWorkbenchSession();
  const original = session.journey.organizerPackage;
  const [mobileNav, setMobileNav] = useState(false);
  const navTrigger = useRef<HTMLButtonElement>(null);
  const location = useLocation();
  useEffect(() => {
    setMobileNav(false);
  }, [location.pathname]);
  useEffect(() => {
    if (!mobileNav) return;
    const close = (event: KeyboardEvent) => {
      if (event.key === 'Escape') {
        setMobileNav(false);
        navTrigger.current?.focus();
      }
    };
    document.addEventListener('keydown', close);
    return () => document.removeEventListener('keydown', close);
  }, [mobileNav]);
  const legacySection = location.pathname.split('/')[3];
  if (legacySection === 'energy' || legacySection === 'average-replacements') {
    const search = new URLSearchParams(location.search);
    search.set('section', legacySection === 'energy' ? 'energy' : 'replacements');
    return (
      <Navigate
        replace
        to={{
          pathname: `/projects/${projectId}/building-use`,
          search: `?${search}`,
          hash: location.hash,
        }}
      />
    );
  }
  return (
    <div className="workspace">
      <aside className="sidebar">
        <Link className="back-link" to="/projects">
          <ArrowLeft size={16} aria-hidden="true" />
          {t('Vsi projekti')}
        </Link>
        <div className="project-identity">
          <span className="project-icon">
            <Building2 size={22} aria-hidden="true" />
          </span>
          <strong>{p.name}</strong>
          <span>
            {original ? (
              t('Izvorni paket organizatorja')
            ) : (
              <>
                {p.location.label}, {p.location.country}
              </>
            )}
          </span>
          <div>
            <State value={p.status} />
            <small>
              {t('Revizija ')}
              {p.version}
            </small>
          </div>
        </div>
        <Button
          className="mobile-nav-toggle"
          variant="outline"
          onClick={() => setMobileNav(!mobileNav)}
          ref={navTrigger}
          aria-controls="project-navigation"
          aria-expanded={mobileNav}
        >
          <Menu size={17} aria-hidden="true" />
          {t('Navigacija projekta')}
          <ChevronDown size={15} className={mobileNav ? 'rotate-open' : ''} aria-hidden="true" />
        </Button>
        <ProjectNavigation
          key={projectId}
          groups={
            original && session.journey.organizerCalculation?.initialized
              ? navigationGroups.map((group) => ({
                  ...group,
                  items: group.items.map((item) => ({
                    ...item,
                    to: ['overview', 'model', 'lifecycle', 'results'].includes(item.value)
                      ? item.value
                      : `/projects/${session.journey.organizerCalculation!.project!.project_id}/${item.value}`,
                  })),
                }))
              : navigationGroups
          }
          activeValue={location.pathname.split('/').slice(3).join('/') || 'overview'}
          expanded={mobileNav}
          onNavigate={() => setMobileNav(false)}
        />
        <div className="sidebar-footer">
          <Layers3 size={17} aria-hidden="true" />
          <p>
            {t('Pripeti podatki')}
            <small>
              {original ? session.documents.length : p.active_dataset_revision_refs.length}
              {original ? t(' izvornih datotek') : t(' aktivnih podatkovnih zbirk')}
            </small>
          </p>
        </div>
      </aside>
      <main className="project-main" id="main" tabIndex={-1}>
        <div className="project-meta">
          <span>
            {p.name}
            <ChevronRight size={13} aria-hidden="true" />
          </span>
        </div>
        {p.status !== 'active' && (
          <Notice tone="warning">
            {t('Projekt je ')}
            {p.status === 'archived' ? t('arhiviran') : t('označen za izbris')}
            {t('. Pisanje je onemogočeno.')}
          </Notice>
        )}
        {original &&
        !['results', 'alternatives', 'compare', 'reports', 'activity'].includes(
          location.pathname.split('/')[3],
        ) ? (
          <OrganizerProject
            projectId={projectId}
            source={original.source}
            view={location.pathname.split('/')[3] || 'overview'}
            readOnly={p.status !== 'active'}
          />
        ) : (
          <>
            {session.journey.assessmentOrigin && (
              <details className="technical">
                <summary>{t('Prevzeti kontekst življenjskega cikla')}</summary>
                <p>
                  {t('Lokacija stavbe')}: {p.location.label}
                </p>
                <p>
                  {t('Leto začetka ocene')}: {p.assessment_start_year} ·{' '}
                  {t('Referenčno obdobje (let)')}: {p.reference_period.value}
                </p>
                <p>
                  {t('Funkcionalna enakovrednost variant')}: {p.functional_equivalent}
                </p>
                <p>
                  {t('Metodologija in vključene faze')}:{' '}
                  {session.journey.assessmentOrigin.assessment.fields.methodology}
                </p>
                <p>
                  {t('EPD-ji, emisijski faktorji in potrjene povezave')}:{' '}
                  {session.journey.assessmentOrigin.assessment.fields.environmentalSources}
                </p>
                <Link
                  to={`/projects/${session.journey.assessmentOrigin.sourceProjectId}/lifecycle`}
                >
                  {t('Odpri izvorni kontekst')}
                </Link>
              </details>
            )}
            <Outlet
              context={{ ...context, initialModuleRefs: session.journey.assessmentOrigin?.modules }}
            />
          </>
        )}
      </main>
    </div>
  );
}
