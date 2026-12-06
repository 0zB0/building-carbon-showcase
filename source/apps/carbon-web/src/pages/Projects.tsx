import { t, useLocale, getLocale } from '../i18n';
import { useState } from 'react';
import { Link, useNavigate } from 'react-router';
import { useInfiniteQuery, useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import { useForm } from 'react-hook-form';
import type { Base } from '@building-carbon/contracts';
import { Archive, ArrowRight, Building2, Plus, SlidersHorizontal, Target } from 'lucide-react';
import { useApp } from '../auth';
import { useProject } from '../App';
import { DataTable } from '../components/DataTable';
import {
  Busy,
  Button,
  Empty,
  ErrorNotice,
  Field,
  JsonDetails,
  Notice,
  PageTitle,
  SectionTitle,
  Panel,
  State,
  useIntentKey,
} from '../components/ui';
import { ResourceEditor } from './Resources';
import { ProjectInputSetup } from './ProjectInputs';
import { GuestProjectAccess, useGuestSelection } from '../components/GuestProjectAccess';
import './Projects.css';

export const stageLabels: Record<Base.Project['assessment_stage'], string> = {
  concept: 'Zasnova',
  detailed_design: 'Projektiranje',
  procurement: 'Nabava',
  as_built: 'Izvedeno stanje',
  in_use: 'Uporaba',
};
export function Projects({ creating = false }: { creating?: boolean }) {
  useLocale();
  const { api } = useApp(),
    [status, setStatus] = useState<Base.Project['status']>('active');
  const guestSelection = useGuestSelection();
  const projects = useInfiniteQuery({
    queryKey: ['projects', status],
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ pageParam, signal }) =>
      (
        await api.call('listProjects', {
          query: { status, limit: 50, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data,
    getNextPageParam: (last) => last.next_cursor ?? undefined,
  });
  if (creating)
    return (
      <main className="standalone" id="main" tabIndex={-1}>
        <Link className="back-link" to="/projects">
          {t('Nazaj na projekte')}
        </Link>
        <PageTitle
          eyebrow="Nov projekt"
          title={t('Določi namen. Nato dodaj popis.')}
          icon={Building2}
          description={t('Obseg in metodološki profil določita, kaj bodo rezultati smeli trditi.')}
        />
        {guestSelection.data?.project_limited
          ? <Notice>{t('Gost: samo bralni dostop do izbranega projekta.')}</Notice>
          : <ProjectCreateForm />}
      </main>
    );
  const rows = projects.data?.pages.flatMap((p) => p.items) ?? [];
  return (
    <main className="standalone projects-page" id="main" tabIndex={-1}>
      <PageTitle
        eyebrow="Delovni prostor"
        title={t('Projekti')}
        icon={Building2}
        description={t('Pregledan popis. Sledljivi viri. Odločitve, ki jih lahko utemeljiš.')}
        action={!guestSelection.data?.project_limited &&
          <Button asChild>
            <Link to="/projects/new">
              <Plus size={17} aria-hidden="true" />
              {t('Nov projekt')}
            </Link>
          </Button>
        }
      />
      <GuestProjectAccess projects={rows.filter((project) => project.status === 'active')} />
      <div className="section-tabs" role="group" aria-label={t('Status projektov')}>
        {(['active', 'archived', 'deletion_pending'] as const).map((s) => (
          <Button
            key={s}
            variant={status === s ? 'primary' : 'quiet'}
            onClick={() => setStatus(s)}
            aria-pressed={status === s}
          >
            {{ active: 'Aktivni', archived: 'Arhivirani', deletion_pending: 'Čakajo na izbris' }[s]}
          </Button>
        ))}
      </div>
      <ErrorNotice
        error={projects.error}
        retry={() => {
          void projects.refetch();
        }}
      />
      {projects.isPending ? (
        <Busy>{t('Nalagam projekte …')}</Busy>
      ) : !rows.length && !projects.error ? (
        <Panel>
          <Empty
            title={t('Projektov še ni.')}
            action={
              <Button asChild>
                <Link to="/projects/new">
                  {t('Ustvari projekt')}
                  <ArrowRight size={16} aria-hidden="true" />
                </Link>
              </Button>
            }
          >
            {t('Ustvari projekt in dodaj prvi popis. IFC ni potreben.')}
          </Empty>
        </Panel>
      ) : (
        <Panel className="flush">
          <DataTable
            data={rows}
            caption={t('Dostopni projekti')}
            mobileRow={(p) => (
              <article className="project-card">
                <Link className="project-card-link" to={`/projects/${p.project_id}/overview`}>
                  <Building2 size={22} aria-hidden="true" />
                  <span><strong>{p.name}</strong><small>{p.assessment_purpose}</small></span>
                  <ArrowRight size={18} aria-hidden="true" />
                </Link>
                <dl className="project-card-facts">
                  <div><dt>{t('Lokacija')}</dt><dd>{p.location.label}</dd></div>
                  <div><dt>{t('Faza')}</dt><dd>{t(stageLabels[p.assessment_stage])}</dd></div>
                  <div><dt>{t('Status')}</dt><dd><State value={p.status} /></dd></div>
                  <div><dt>{t('Spremenjeno')}</dt><dd>{new Date(p.updated_at).toLocaleDateString(getLocale())}</dd></div>
                </dl>
              </article>
            )}
            columns={[
              {
                key: 'name',
                title: 'Projekt',
                value: (p) => p.name,
                render: (p) => (
                  <Link className="project-link" to={`/projects/${p.project_id}/overview`}>
                    <Building2 size={19} aria-hidden="true" />
                    <span>
                      <strong>{p.name}</strong>
                      <small>{p.assessment_purpose}</small>
                    </span>
                  </Link>
                ),
              },
              { key: 'location', title: 'Lokacija', value: (p) => p.location.label },
              {
                key: 'stage',
                title: 'Faza',
                value: (p) => stageLabels[p.assessment_stage],
                render: (p) => t(stageLabels[p.assessment_stage]),
              },
              {
                key: 'status',
                title: 'Status',
                value: (p) => p.status,
                render: (p) => <State value={p.status} />,
              },
              {
                key: 'updated',
                title: 'Spremenjeno',
                value: (p) => new Date(p.updated_at).toLocaleDateString(getLocale()),
              },
            ]}
            next={
              projects.hasNextPage
                ? () => {
                    void projects.fetchNextPage();
                  }
                : undefined
            }
            loadingMore={projects.isFetchingNextPage}
          />
        </Panel>
      )}
    </main>
  );
}
type CreateFields = {
  name: string;
  purpose: string;
  country: string;
  location: string;
  equivalent: string;
  year: number;
  period: string;
  profileId: string;
  stage: Base.Project['assessment_stage'];
};
function ProjectCreateForm() {
  useLocale();
  const { api } = useApp(),
    navigate = useNavigate(),
    client = useQueryClient(),
    intent = useIntentKey();
  const profiles = useQuery({
    queryKey: ['profiles'],
    queryFn: async ({ signal }) =>
      (await api.call('listMethodologyProfiles', { query: { limit: 200 }, signal })).data,
  });
  const form = useForm<CreateFields>({
    defaultValues: { country: 'SI', year: new Date().getFullYear(), stage: 'concept', period: '' },
  });
  const chosen = profiles.data?.items.find((p) => p.id === form.watch('profileId'));
  const create = useMutation({
    mutationFn: async (f: CreateFields) => {
      const profile = profiles.data?.items.find((p) => p.id === f.profileId);
      if (!profile) throw new Error('Izberi metodološki profil.');
      const body: Base.ProjectCreate = {
        name: f.name,
        assessment_purpose: f.purpose,
        location: { country: f.country, label: f.location },
        functional_equivalent: f.equivalent,
        assessment_start_year: Number(f.year),
        assessment_stage: f.stage,
        methodology_profile_revision_id: profile.id,
        reference_period: { value: f.period, unit: profile.reference_period.unit },
      };
      return (await api.call('createProject', { body, idempotencyKey: intent.key(body) })).data;
    },
    onSuccess: (p) => {
      intent.reset();
      void client.invalidateQueries({ queryKey: ['projects'] });
      navigate(`/projects/${p.project_id}/workflow`);
    },
  });
  const error = (key: keyof CreateFields) => form.formState.errors[key]?.message;
  return (
    <Panel>
      <form className="form-grid" onSubmit={form.handleSubmit((f) => create.mutate(f))}>
        <Field label={t('Ime projekta')} name="name" error={error('name')}>
          <input
            id="name"
            {...form.register('name', {
              required: 'Vnesi ime projekta.',
              maxLength: { value: 200, message: 'Največ 200 znakov.' },
            })}
            autoComplete="off"
          />
        </Field>
        <Field
          label={t('Namen ocene')}
          name="purpose"
          error={error('purpose')}
          help={t(
            'Opiši odločitev, pri kateri ti bo izračun pomagal, na primer izbiro konstrukcije ali primerjavo materialov.',
          )}
        >
          <input
            id="purpose"
            {...form.register('purpose', { required: 'Navedi namen ocene.' })}
            placeholder={t('Npr. primerjava konstrukcijskih alternativ')}
          />
        </Field>
        <Field label={t('Država (ISO koda)')} name="country" error={error('country')}>
          <input
            id="country"
            maxLength={2}
            {...form.register('country', {
              required: true,
              pattern: { value: /^[A-Z]{2}$/u, message: 'Vnesi dve veliki črki, npr. SI.' },
            })}
          />
        </Field>
        <Field label={t('Kraj / lokacija')} name="location" error={error('location')}>
          <input id="location" {...form.register('location', { required: 'Vnesi lokacijo.' })} />
        </Field>
        <div className="full-width">
          <Field
            label={t('Funkcionalni ekvivalent')}
            name="equivalent"
            error={error('equivalent')}
            hint={t('Opiši, kaj mora stavba zagotavljati: rabo, zmogljivost in pogoje primerjave.')}
            help={t(
              'To je skupna osnova primerjave. Alternative naj zagotavljajo primerljivo uporabnost stavbe, na primer enako površino, število uporabnikov in udobje.',
            )}
          >
            <textarea
              id="equivalent"
              {...form.register('equivalent', { required: 'Opiši funkcionalni ekvivalent.' })}
              placeholder={t(
                'Npr. poslovna stavba za 120 delovnih mest z enako uporabno površino in toplotnim udobjem.',
              )}
            />
          </Field>
        </div>
        <Field label={t('Leto začetka ocene')} name="year" error={error('year')}>
          <input
            id="year"
            type="number"
            {...form.register('year', {
              required: true,
              min: { value: 1900, message: 'Najmanj 1900.' },
              max: { value: 2300, message: 'Največ 2300.' },
              valueAsNumber: true,
            })}
          />
        </Field>
        <Field label={t('Faza projekta')} name="stage">
          <select id="stage" {...form.register('stage')}>
            {Object.entries(stageLabels).map(([v, label]) => (
              <option key={v} value={v}>
                {t(label)}
              </option>
            ))}
          </select>
        </Field>
        <Field
          label={t('Metodološki profil in izdaja')}
          name="profileId"
          error={error('profileId')}
          help={t(
            'Profil določa vključene dele življenjskega cikla, potrebne podatke in računska pravila. Njegova izbira sama po sebi ne potrjuje skladnosti s standardom.',
          )}
        >
          <select id="profileId" {...form.register('profileId', { required: 'Izberi profil.' })}>
            <option value="">{t('Izberi profil')}</option>
            {profiles.data?.items.map((p) => (
              <option value={p.id} key={p.id}>
                {p.purpose} · {p.version} · {p.status}
              </option>
            ))}
          </select>
        </Field>
        <Field
          label={t('Referenčno obdobje')}
          name="period"
          error={error('period')}
          help={t(
            'Časovno obdobje, za katero ocenjuješ stavbo. Uporabi obdobje v enoti izbranega profila; vpliva tudi na vključene zamenjave in razlago letnih kazalnikov.',
          )}
          hint={
            chosen
              ? t('Enota iz profila: {0}.', { 0: chosen.reference_period.unit.unit_id })
              : t('Najprej izberi profil.')
          }
        >
          <input
            id="period"
            inputMode="decimal"
            {...form.register('period', {
              required: 'Vnesi obdobje.',
              pattern: {
                value: /^(?:[1-9][0-9]*|0\.[0-9]*[1-9]|[1-9][0-9]*\.[0-9]*[1-9])$/u,
                message: 'Vnesi pozitivno decimalno vrednost s piko brez zaključnih ničel.',
              },
            })}
          />
        </Field>
        {chosen && (
          <div className="full-width">
            <Notice>
              {chosen.normative_compliance_claim
                ? t(
                    'Profil vsebuje navedeno trditev skladnosti. Velja samo znotraj njegovega preverjenega obsega.',
                  )
                : t(
                    'Razvojni oziroma projektni profil. Rezultat ne bo trditev normativne skladnosti.',
                  )}
            </Notice>
            <small>
              {t('Zahtevani moduli: ')}
              {chosen.required_modules.map((x) => x.module_id).join(', ')}
            </small>
          </div>
        )}
        <div className="full-width">
          <ErrorNotice error={profiles.error ?? create.error} />
          {profiles.isPending && <Busy>{t('Nalagam profile …')}</Busy>}
          <Button type="submit" disabled={create.isPending || !profiles.data}>
            {create.isPending ? t('Ustvarjam projekt …') : t('Ustvari projekt')}
          </Button>
        </div>
      </form>
    </Panel>
  );
}
export function Scope() {
  useLocale();
  const { project, etag, refresh } = useProject(),
    { api } = useApp(),
    intent = useIntentKey();
  const [editEtag, setEditEtag] = useState(etag);
  const form = useForm<Base.ProjectPatch>({
    defaultValues: {
      name: project.name,
      assessment_purpose: project.assessment_purpose,
      functional_equivalent: project.functional_equivalent,
      assessment_start_year: project.assessment_start_year,
      assessment_stage: project.assessment_stage,
    },
  });
  const update = useMutation({
    mutationFn: (body: Base.ProjectPatch) =>
      api.call('patchProject', {
        path: { id: project.project_id },
        body,
        ifMatch: editEtag,
        idempotencyKey: intent.key(body),
      }),
    onSuccess: (result) => {
      intent.reset();
      setEditEtag(result.etag ?? `"${result.data.content_hash}"`);
      void refresh();
    },
    onError: (error) => {
      if ('status' in error && [409, 412].includes(Number(error.status))) void refresh();
    },
  });
  return (
    <>
      <PageTitle
        eyebrow="01 / Kontekst ocene"
        title={t('Namen in obseg')}
        icon={Target}
        description={t('Določi fizično mejo, funkcionalni ekvivalent in dovoljene trditve.')}
      />
      <Panel>
        <SectionTitle icon={SlidersHorizontal}>{t('Osnovni podatki')}</SectionTitle>
        <form className="form-grid" onSubmit={form.handleSubmit((body) => update.mutate(body))}>
          <Field label={t('Ime projekta')} name="scope-name">
            <input id="scope-name" {...form.register('name', { required: true, maxLength: 200 })} />
          </Field>
          <Field
            label={t('Namen ocene')}
            name="scope-purpose"
            help={t(
              'Opiši odločitev, pri kateri ti bo izračun pomagal, na primer izbiro konstrukcije ali primerjavo materialov.',
            )}
          >
            <input
              id="scope-purpose"
              {...form.register('assessment_purpose', { required: true })}
            />
          </Field>
          <div className="full-width">
            <Field
              label={t('Funkcionalni ekvivalent')}
              name="scope-equivalent"
              help={t(
                'To je skupna osnova primerjave. Alternative naj zagotavljajo primerljivo uporabnost stavbe, na primer enako površino, število uporabnikov in udobje.',
              )}
            >
              <textarea
                id="scope-equivalent"
                {...form.register('functional_equivalent', { required: true })}
              />
            </Field>
          </div>
          <Field label={t('Leto začetka')} name="scope-year">
            <input
              id="scope-year"
              type="number"
              {...form.register('assessment_start_year', {
                valueAsNumber: true,
                min: 1900,
                max: 2300,
              })}
            />
          </Field>
          <Field label={t('Faza')} name="scope-stage">
            <select id="scope-stage" {...form.register('assessment_stage')}>
              {Object.entries(stageLabels).map(([v, l]) => (
                <option key={v} value={v}>
                  {t(l)}
                </option>
              ))}
            </select>
          </Field>
          <div className="full-width form-actions">
            <ErrorNotice error={update.error} />
            {editEtag !== etag && (
              <Notice tone="warning">
                <p>{t('Strežnik ima novejšo projektno revizijo. Lokalni vnos je ohranjen.')}</p>
                <JsonDetails
                  value={{ lokalniVnos: form.getValues(), trenutniProjekt: project }}
                  title={t('Preglej razlike pred ponovno oddajo')}
                />
                <Button type="button" variant="outline" onClick={() => setEditEtag(etag)}>
                  {t('Po pregledu uporabi novo osnovo')}
                </Button>
              </Notice>
            )}
            <Button disabled={update.isPending || project.status !== 'active'}>
              {t('Shrani obseg')}
            </Button>
            {update.isSuccess && <p role="status">{t('Nova projektna revizija je shranjena.')}</p>}
          </div>
        </form>
        <JsonDetails value={project} />
      </Panel>
      <ProjectLifecycle />
      <ProjectInputSetup />
      <details className="technical">
        <summary>{t('Napredni strukturirani vhodi obsega in zahtev')}</summary>
        <ResourceEditor type="assessment_scope" />
        <ResourceEditor type="application_requirements" />
      </details>
    </>
  );
}

export function ProjectLifecycle() {
  useLocale();
  const { project, etag, refresh } = useProject();
  const { api } = useApp();
  const cache = useQueryClient();
  const intent = useIntentKey();
  const [confirmation, setConfirmation] = useState('');
  const [reviewedEtag, setReviewedEtag] = useState(etag);
  const change = useMutation({
    mutationFn: (status: Base.Project['status']) => {
      const body = { status };
      return api.call('patchProject', {
        path: { id: project.project_id },
        body,
        ifMatch: reviewedEtag,
        idempotencyKey: intent.key(body),
      });
    },
    onSuccess: (result) => {
      intent.reset();
      setConfirmation('');
      setReviewedEtag(result.etag ?? `"${result.data.content_hash}"`);
      void cache.invalidateQueries({ queryKey: ['projects'] });
      void refresh();
    },
    onError: (error) => {
      if ('status' in error && [409, 412].includes(Number(error.status))) void refresh();
    },
  });
  const current = reviewedEtag === etag;
  return (
    <Panel>
      <SectionTitle icon={Archive}>{t('Hramba projekta')}</SectionTitle>
      <ErrorNotice error={change.error} />
      {!current && (
        <Notice tone="warning">
          <p>{t('Projekt ima novejšo revizijo. Preveri trenutno ime in status pred spremembo.')}</p>
          <Button type="button" variant="outline" onClick={() => setReviewedEtag(etag)}>
            {t('Po pregledu potrdi trenutno revizijo')}
          </Button>
        </Notice>
      )}
      {project.status === 'deletion_pending' ? (
        <>
          <Notice tone="warning">
            <p>
              {t(
                'Projekt čaka na izbris. Novi uvozi in spremembe so ustavljeni. Skrbnik lahko dokončni izbris izvede po izteku določenega roka hrambe in preverjanju odvisnosti.',
              )}
            </p>
            <p>{t('Skupni izvirniki in podatki drugih projektov se ohranijo.')}</p>
          </Notice>
          <Button
            type="button"
            variant="outline"
            disabled={change.isPending || !current}
            onClick={() => change.mutate('archived')}
          >
            {t('Umakni zahtevo za izbris in arhiviraj')}
          </Button>
        </>
      ) : (
        <>
          <p>
            {t(
              'Arhiviranje ohrani projekt in zgodovino ter ustavi novo delo. Zahteva za izbris projekt umakne iz aktivnega urejanja; dokončni izbris je ločen skrbniški postopek.',
            )}
          </p>
          <Button
            type="button"
            variant="outline"
            disabled={change.isPending || !current}
            onClick={() => change.mutate(project.status === 'active' ? 'archived' : 'active')}
          >
            {project.status === 'active' ? t('Arhiviraj projekt') : t('Vrni projekt med aktivne')}
          </Button>
          <form
            className="form-grid"
            aria-label={t('Zahteva za izbris projekta')}
            onSubmit={(event) => {
              event.preventDefault();
              if (current && confirmation === project.name) change.mutate('deletion_pending');
            }}
          >
            <Field
              label={t('Za zahtevo za izbris prepiši ime: {0}', { 0: project.name })}
              name="project-delete-name"
            >
              <input
                id="project-delete-name"
                autoComplete="off"
                value={confirmation}
                onChange={(event) => setConfirmation(event.target.value)}
              />
            </Field>
            <div className="full-width">
              <Button
                variant="danger"
                disabled={change.isPending || !current || confirmation !== project.name}
              >
                {t('Zahtevaj izbris projekta')}
              </Button>
            </div>
          </form>
        </>
      )}
      {change.isSuccess && <p role="status">{t('Status projekta je posodobljen.')}</p>}
    </Panel>
  );
}
