import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useMutation, useQuery } from '@tanstack/react-query';
import { useSearchParams } from 'react-router';
import { useApp } from '../auth';
import { useProject } from '../App';
import { useResources } from '../data';
import { validateContract } from '../api/client';
import { ref } from '../domain/inventory';
import { hashRecord } from '../domain/canonical';
import { useWorkbenchSession } from './WorkbenchSession';
import { Button, Busy, ErrorNotice, Notice, Panel } from './ui';
import { JobPanel } from '../pages/Results';
import { BaseSnapshotView } from '../pages/BaseSnapshotView';
import { waitForWorkspace } from '../domain/workbenchQueue';

/** The browser coordinates existing native operations. It never supplies an
 * approval or turns a missing factor into zero. Partial results require an
 * explicit choice that is pinned with the calculation request. */
export function WorkbenchCalculation({ prepareOnly = false }: { prepareOnly?: boolean }) {
  useLocale();
  const { api } = useApp(),
    { project, profile, refresh } = useProject();
  const session = useWorkbenchSession(),
    resources = useResources(project.project_id, project.content_hash);
  const saved = session.journey.calculation;
  const pending = saved?.mode === 'calculate' && !saved.jobId;
  const [search, setSearch] = useSearchParams();
  const [chosenSets, setChosenSets] = useState<string[] | null>(null);
  const [allowPartial, setAllowPartial] = useState(false),
    [allowConditional, setAllowConditional] = useState(false);
  const [waiting, setWaiting] = useState(false);
  const flight = useRef<AbortController | null>(null);
  useEffect(() => () => flight.current?.abort(), []);
  const scope = resources.resources.find((r) => r.resource_type === 'assessment_scope');
  const modules = scope?.payload.module_refs.map((m) => m.module_id) ?? [];
  const exactSets =
    profile?.report_sets.filter(
      (s) =>
        s.module_refs.length === modules.length &&
        s.module_refs.every((m) => modules.includes(m.module_id)),
    ) ?? [];
  const reportSets = pending
    ? saved.reportSets
    : (chosenSets ?? (exactSets.length === 1 ? [exactSets[0].report_set_id] : []));
  const missing = [
    ...(!project.active_dataset_revision_refs.length ? ['Dodaj popis in izvorne dokumente.'] : []),
    ...(!scope ? ['Potrdi fizični obseg in življenjske faze.'] : []),
    ...(!resources.resources.some((r) => r.resource_type === 'lifecycle_plan')
      ? ['Opredeli življenjski scenarij za izbrani obseg.']
      : []),
    ...(!profile ? ['Izberi metodološki profil projekta.'] : []),
  ];
  const run = useMutation({
    mutationFn: async () => {
      if (missing.length || resources.isPending || resources.error || !profile)
        throw new Error('Najprej razreši prikazane manjkajoče vhode.');
      if (!prepareOnly && !reportSets.length) throw new Error('Izberi poročilni sklop.');
      session.setBusy(true);
      const abort = new AbortController();
      flight.current = abort;
      try {
        const mode = prepareOnly ? 'prepare' : 'calculate';
        let command =
          saved?.mode === mode && !saved.jobId && (!saved.scenario || mode === 'calculate')
            ? structuredClone(saved)
            : undefined;
        if (!command) {
          const fresh = (await api.call('getProject', { path: { id: project.project_id } })).data;
          if (fresh.content_hash !== project.content_hash) {
            await refresh();
            throw new Error('Vhodi so se spremenili. Preglej osveženi projekt in ponovi.');
          }
          command = {
            mode,
            key: crypto.randomUUID(),
            createKey: crypto.randomUUID(),
            reportSets,
            allowPartial,
            allowConditional,
            createBody: {
              parent_revision_id: null,
              baseline_revision_id: null,
              changes: [],
              reason: prepareOnly
                ? 'Priprava trenutnih vhodov za ročni pregled povezav.'
                : 'Izračun trenutno pregledanih projektnih vhodov v vodenem pregledu.',
              base_project_revision: ref(fresh),
              resource_revision_refs: resources.resources.map((r) => ({
                resource_type: r.resource_type,
                revision: ref(r),
              })),
              dataset_revision_refs: fresh.active_dataset_revision_refs,
            },
          };
          await session.saveJourney({ ...session.journey, calculation: command });
        }
        validateContract('base', 'ScenarioCreateRequest', command.createBody);
        if (!command.scenario) {
          const result = (
            await waitForWorkspace(
              () =>
                api.call('createScenarioRevision', {
                  path: { id: project.project_id },
                  body: command.createBody,
                  ifMatch: command.createBody.base_project_revision.content_hash,
                  idempotencyKey: command.createKey,
                  signal: abort.signal,
                }),
              abort.signal,
              setWaiting,
            )
          ).data;
          const scenario = result.scenario_revision;
          if (
            scenario.project_id !== project.project_id ||
            scenario.workspace_id !== project.workspace_id ||
            (await hashRecord(scenario)).content_hash !== scenario.content_hash
          )
            throw new Error('Scenarij nima pričakovane projektne vsebine.');
          command.scenario = scenario;
          await session.saveJourney({
            ...session.journey,
            scenarioId: scenario.id,
            calculation: command,
          });
        }
        if (prepareOnly) {
          await refresh();
          return;
        }
        command.request ??= {
          scenario_revision_id: command.scenario.id,
          methodology_profile_revision_id: profile.id,
          report_set_ids: command.reportSets,
          allow_partial: command.allowPartial,
          allow_conditional: command.allowConditional,
        };
        validateContract('base', 'CalculationRequest', command.request);
        await session.saveJourney({
          ...session.journey,
          scenarioId: command.scenario.id,
          calculation: command,
        });
        const scenario = command.scenario,
          request = command.request;
        const op = (
          await waitForWorkspace(
            () =>
              api.call('enqueueCalculation', {
                path: { id: scenario.scenario_id },
                body: request,
                ifMatch: scenario.content_hash,
                idempotencyKey: command.key,
                signal: abort.signal,
              }),
            abort.signal,
            setWaiting,
          )
        ).data;
        command.jobId = op.job_id;
        await session.saveJourney({
          ...session.journey,
          scenarioId: command.scenario.id,
          calculation: command,
        });
        await refresh();
      } finally {
        session.setBusy(false);
        flight.current = null;
      }
    },
  });
  const resultId = saved?.resultId ?? search.get('snapshot');
  const result = useQuery({
    queryKey: ['workbench-calculation', project.project_id, resultId],
    enabled: !prepareOnly && !!resultId,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getCalculationSummary', { path: { id: resultId! }, signal }))
        .data;
      if (value.project_id !== project.project_id || value.workspace_id !== project.workspace_id)
        throw new Error('Rezultat ne pripada projektu.');
      return value;
    },
  });
  return (
    <>
      <Panel>
        <h2>{prepareOnly ? t('Priprava povezav') : t('Pripravljenost za izračun')}</h2>
        {missing.length > 0 ? (
          <ul>
            {missing.map((item) => (
              <li key={item}>{item}</li>
            ))}
          </ul>
        ) : (
          <p>
            {t(
              'Osnovni vhodi so prisotni. Strežnik pred rezultatom preveri še preglede, povezave in pokritost izbranih faz.',
            )}
          </p>
        )}
        {!prepareOnly && (
          <fieldset className="check-group">
            <legend>{t('Obseg rezultata')}</legend>
            {profile?.report_sets.map((s) => (
              <label className="check-label" key={s.report_set_id}>
                <input
                  type="checkbox"
                  checked={reportSets.includes(s.report_set_id)}
                  disabled={run.isPending || pending}
                  onChange={(e) =>
                    setChosenSets(
                      e.target.checked
                        ? [...reportSets, s.report_set_id]
                        : reportSets.filter((id) => id !== s.report_set_id),
                    )
                  }
                />
                {t(s.label)} · {s.module_refs.map((m) => m.module_id).join(', ')}
              </label>
            ))}
          </fieldset>
        )}
        {!prepareOnly && (
          <details className="technical">
            <summary>{t('Delni rezultat in omejitve')}</summary>
            <p>
              {t(
                'Za izbrani del življenjskega cikla lahko izrecno dovoliš prikaz znanega prispevka. Vrzel ostane vidna in se ne nadomesti z ničlo.',
              )}
            </p>
            <label className="check-label">
              <input
                type="checkbox"
                checked={pending ? saved.allowPartial : allowPartial}
                disabled={run.isPending || pending}
                onChange={(e) => setAllowPartial(e.target.checked)}
              />
              {t('Dovoli delni rezultat z izrecno prikazanimi manjkajočimi podatki')}
            </label>
            <label className="check-label">
              <input
                type="checkbox"
                checked={pending ? saved.allowConditional : allowConditional}
                disabled={run.isPending || pending}
                onChange={(e) => setAllowConditional(e.target.checked)}
              />
              {t('Dovoli pogojni rezultat z navedenimi omejitvami')}
            </label>
          </details>
        )}
        <ErrorNotice error={resources.error ?? run.error} />
        <Button
          disabled={
            session.busy ||
            session.persistence === 'error' ||
            resources.isPending ||
            !!resources.error ||
            !!missing.length ||
            (!prepareOnly && !reportSets.length) ||
            project.status !== 'active'
          }
          onClick={() => run.mutate()}
        >
          {prepareOnly
            ? t('Pripravi scenarij za povezave')
            : saved?.mode === 'calculate' && !saved.jobId
              ? t('Nadaljuj pripravo in izračun')
              : t('Pripravi scenarij in izračunaj')}
        </Button>
        {run.isPending && (
          <>
            <Busy>
              {waiting
                ? t(
                    'Čakam na zaključek obdelave dokumentov. Izračun se nadaljuje samodejno z isto shranjeno zahtevo.',
                  )
                : t('Shranjujem točne vhode in nadaljujem strežniški postopek.')}
            </Busy>
            <Button variant="outline" onClick={() => flight.current?.abort()}>
              {t('Prekini čakanje')}
            </Button>
          </>
        )}
        {saved?.scenario?.state === 'blocked' && (
          <Notice>
            {t(
              'Scenarij vsebuje nerešene podatke. Preglej količine, faktorje in povezave; blokiran rezultat ni potrjena ocena.',
            )}
            <ul>
              {saved.scenario.dependency_nodes
                .filter((n) => n.state !== 'current')
                .slice(0, 20)
                .map((n) => (
                  <li key={n.node_id}>
                    {n.kind}: {n.reason ?? n.state}
                  </li>
                ))}
            </ul>
          </Notice>
        )}
        {prepareOnly && session.journey.scenarioId && (
          <p>{t('Scenarij za pregled je pripravljen. Povezave potrdi spodaj.')}</p>
        )}
      </Panel>
      {!prepareOnly && saved?.jobId && !saved.resultId && (
        <JobPanel
          jobId={saved.jobId}
          onResult={(job) => {
            if (
              job.result &&
              ['calculation', 'calculation_snapshot'].includes(job.result.resource_type)
            ) {
              void session.saveJourney({
                ...session.journey,
                calculation: { ...saved, resultId: job.result.resource_id },
              });
              setSearch((old) => {
                old.set('snapshot', job.result!.resource_id);
                return old;
              });
            }
          }}
        />
      )}
      {!prepareOnly && <ErrorNotice error={result.error} />}
      {!prepareOnly && result.data && <BaseSnapshotView snapshot={result.data} />}
      {!prepareOnly && result.data && (
        <div className="workbench-actions">
          <Button
            variant="outline"
            onClick={() => session.setJourney((old) => ({ ...old, step: 'comparison' }))}
          >
            {t('Primerjaj zamenjavo izdelka')}
          </Button>
          <Button onClick={() => session.setJourney((old) => ({ ...old, step: 'report' }))}>
            {t('Pripravi poročilo tega rezultata')}
          </Button>
        </div>
      )}
    </>
  );
}
