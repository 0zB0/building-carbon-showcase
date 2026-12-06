import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { Link } from 'react-router';
import { useMutation, useQueryClient } from '@tanstack/react-query';
import type { MaintenanceRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/client';
import { useCoreScenarios, useHistory } from '../data';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  usePreparedIntent,
} from '../components/ui';
import { ref } from '../domain/inventory';
import {
  physicalFactorLabel,
  physicalMaterialLabel,
  readPhysicalInputContext,
} from '../domain/physicalInputs';
import { samePhysicalPin } from '../domain/physicalChanges';
import {
  emptyMaintenanceDraft,
  maintenanceBindingWrite,
  maintenanceDisclosure,
  maintenanceOptIn,
  readMaintenanceSources,
  verifyMaintenanceDetails,
} from '../domain/declaredMaintenance';
import type { MaintenanceContext, MaintenanceDraft } from '../domain/declaredMaintenance';

export function DeclaredMaintenance() {
  useLocale();
  const { api, session } = useApp(),
    { project, profile, refresh } = useProject(),
    cache = useQueryClient();
  const scenarios = useCoreScenarios(project.project_id),
    history = useHistory(project.project_id, 'calculations');
  const [parentId, setParentId] = useState(''),
    [snapshotId, setSnapshotId] = useState(''),
    [opened, setOpened] = useState<MaintenanceContext | null>(null),
    [draft, setDraft] = useState<MaintenanceDraft>(emptyMaintenanceDraft),
    [existing, setExisting] = useState<MaintenanceRt.BindingDetails | null>(null);
  const prepared = usePreparedIntent<MaintenanceRt.BindingWrite>();
  const lifetime = useRef<AbortController | null>(null);
  useEffect(() => {
    const controller = new AbortController();
    lifetime.current = controller;
    return () => {
      controller.abort();
      lifetime.current?.abort();
      lifetime.current = null;
    };
  }, [project.project_id, session.subject, api]);
  function capture() {
    const controller = lifetime.current;
    const current = () =>
      !!controller && lifetime.current === controller && !controller.signal.aborted;
    const check = () => {
      if (!current())
        throw new DOMException('Servisni obrazec je zaprt ali zamenjan.', 'AbortError');
    };
    check();
    return { signal: controller!.signal, current, check };
  }
  const patch = (value: Partial<MaintenanceDraft>) => setDraft((old) => ({ ...old, ...value }));
  const open = useMutation({
    mutationFn: async () => {
      const flight = capture();
      const baseline = scenarios.data?.items.find((v) => v.id === parentId),
        snapshot = history.data?.items.find((v) => v.id === snapshotId && v.namespace === 'base');
      if (
        !profile ||
        !baseline?.current_head ||
        !snapshot?.related_scenario_revision_ref ||
        !samePhysicalPin(ref(baseline), snapshot.related_scenario_revision_ref)
      )
        throw new Error('Izberi trenutni scenarij in njegov dejanski osnovni izračun.');
      const { context: input } = await readPhysicalInputContext(
        api,
        project.project_id,
        profile,
        snapshot,
        session.subject,
      );
      flight.check();
      if (!maintenanceOptIn(input.profile))
        throw new Error(
          'Profil nima izrecne projektne strategije za enkratno knjiženje servisnega agregata.',
        );
      const sources = await readMaintenanceSources(api, input.project, flight.signal);
      const current = (
        await api.call('getProject', { path: { id: project.project_id }, signal: flight.signal })
      ).data;
      if (!samePhysicalPin(ref(current), ref(input.project)))
        throw new Error('Projekt se je med branjem spremenil. Znova odpri vire.');
      const life = input.resources.find((v) => v.resource_type === 'lifecycle_plan');
      let receipt: MaintenanceRt.BindingDetails | null = null;
      if (life) {
        try {
          receipt = await verifyMaintenanceDetails(
            (
              await api.call('getDeclaredMaintenanceBinding', {
                path: { id: life.id },
                signal: flight.signal,
              })
            ).data,
          );
        } catch (error) {
          if (!(error instanceof ApiError && error.status === 404)) throw error;
        }
      }
      flight.check();
      return { context: { input, baseline: structuredClone(baseline), sources }, receipt, flight };
    },
    onSuccess: ({ context, receipt, flight }) => {
      if (!flight.current()) return;
      setOpened(context);
      setExisting(receipt);
      setDraft(emptyMaintenanceDraft());
      prepared.reset();
      save.reset();
    },
  });
  const save = useMutation({
    mutationFn: async () => {
      const flight = capture();
      if (!opened) throw new Error('Najprej preberi točne pregledane vire.');
      const command = await prepared.prepare(
        {
          draft,
          project: opened.input.project.content_hash,
          baseline: opened.baseline.content_hash,
          sources: opened.sources,
        },
        () => maintenanceBindingWrite(opened, draft),
      );
      flight.check();
      const receipt = await verifyMaintenanceDetails(
        (
          await api.call('writeDeclaredMaintenanceBinding', {
            path: { project_id: project.project_id },
            body: command.value,
            ifMatch: opened.input.etag,
            idempotencyKey: command.key,
            signal: flight.signal,
          })
        ).data,
        command.value,
      );
      flight.check();
      return { receipt, flight };
    },
    onSuccess: async ({ receipt, flight }) => {
      if (!flight.current()) return;
      setExisting(receipt);
      setOpened(null);
      prepared.reset();
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['resources', project.project_id] }),
        cache.invalidateQueries({ queryKey: ['resource-edit', project.project_id] }),
      ]);
    },
  });
  const aggregate = opened?.sources.aggregates.find((v) => v.value.id === draft.aggregateId),
    mapping = opened?.input.source.mappings.find((v) => v.material_use_id === draft.materialId),
    product = opened?.input.source.products.find((v) => v.id === mapping?.product_revision.id),
    impacts =
      opened?.input.pool.impacts.filter(
        (v) =>
          v.product_variant_id === product?.product_variant_id &&
          v.covered_module_ids.length === 1 &&
          v.covered_module_ids[0] === 'B2',
      ) ?? [];
  return (
    <Panel>
      <h2>{t('Enkratni deklarirani servisni agregat B2')}</h2>
      <Notice>{maintenanceDisclosure}</Notice>
      <p>
        {t(
          'Pot zahteva izrecno projektno strategijo, eno vključeno opremo 1 item, dejanski faktor BASE B2 ter že pregledane originalne vire. Shranjevanje zahteva vlogi editor in reviewer. Vezava ne potrdi količine ali faktorja.',
        )}
      </p>
      <Field name="maintenance-parent" label={t('Trenutni izhodiščni scenarij')}>
        <select
          id="maintenance-parent"
          value={parentId}
          disabled={!!opened}
          onChange={(e) => {
            setParentId(e.target.value);
            setSnapshotId('');
          }}
        >
          <option value="">{t('Izberi scenarij')}</option>
          {scenarios.data?.items
            .filter((v) => v.current_head)
            .map((v) => (
              <option key={v.id} value={v.id}>
                {t('Revizija ')}
                {v.version} · {v.change_count}
                {t(' sprememb · ')}
                {v.content_hash.slice(0, 8)}
              </option>
            ))}
        </select>
      </Field>
      {scenarios.data?.next_cursor && (
        <Button type="button" variant="quiet" onClick={scenarios.loadNext}>
          {t('Več scenarijev')}
        </Button>
      )}
      <Field name="maintenance-snapshot" label={t('Objavljeni osnovni izračun tega scenarija')}>
        <select
          id="maintenance-snapshot"
          value={snapshotId}
          disabled={!!opened}
          onChange={(e) => setSnapshotId(e.target.value)}
        >
          <option value="">{t('Izberi izračun')}</option>
          {history.data?.items
            .filter(
              (v) => v.namespace === 'base' && v.related_scenario_revision_ref?.id === parentId,
            )
            .map((v) => (
              <option key={v.id} value={v.id}>
                {v.state} · {v.created_at} · {v.content_hash.slice(0, 8)}
              </option>
            ))}
        </select>
      </Field>
      {history.data?.next_cursor && (
        <Button type="button" variant="quiet" onClick={history.loadNext}>
          {t('Več izračunov')}
        </Button>
      )}
      <Button
        type="button"
        variant="outline"
        disabled={
          open.isPending ||
          save.isPending ||
          !parentId ||
          !snapshotId ||
          project.status !== 'active'
        }
        onClick={() => {
          lifetime.current?.abort();
          lifetime.current = new AbortController();
          setOpened(null);
          void open.mutateAsync().catch(() => {});
        }}
      >
        {t('Preberi točne servisne vire')}
      </Button>
      <ErrorNotice error={scenarios.error ?? history.error ?? open.error} />
      {opened && (
        <form
          onSubmit={(e) => {
            e.preventDefault();
            save.mutate();
          }}
        >
          <fieldset disabled={save.isPending} className="contents">
            <Field
              name="maintenance-material"
              label={t('Vključena materialna uporaba opreme 1 item')}
            >
              <select
                id="maintenance-material"
                required
                value={draft.materialId}
                onChange={(e) => patch({ materialId: e.target.value, impactId: '' })}
              >
                <option value="">{t('Izberi fizično opremo')}</option>
                {opened.input.source.materials.map((v) => (
                  <option key={v.id} value={v.id}>
                    {physicalMaterialLabel(opened.input, v.id)}
                  </option>
                ))}
              </select>
            </Field>
            <Field name="maintenance-aggregate" label={t('Izvorni agregat že vključenih servisov')}>
              <select
                id="maintenance-aggregate"
                required
                value={draft.aggregateId}
                onChange={(e) => patch({ aggregateId: e.target.value, eventIds: [], factorId: '' })}
              >
                <option value="">{t('Izberi agregat')}</option>
                {opened.sources.aggregates.map((v) => (
                  <option key={v.value.id} value={v.value.id}>
                    {t(v.label)} · {v.value.event_count_included}
                    {t(' dogodkov ·')} {v.value.declared_service_period_years}
                    {t(' let · ')}
                    {v.value.data_nature}
                  </option>
                ))}
              </select>
            </Field>
            <Field
              name="maintenance-equipment"
              label={t('Točna pregledana oprema iz izvornega vira')}
            >
              <select
                id="maintenance-equipment"
                required
                value={draft.equipmentId}
                onChange={(e) => patch({ equipmentId: e.target.value })}
              >
                <option value="">{t('Izberi opremo')}</option>
                {opened.sources.equipment.map((v) => (
                  <option key={v.value.id} value={v.value.id}>
                    {t(v.label)} · {v.value.count}
                    {t(' item · ')}
                    {v.value.data_nature}
                  </option>
                ))}
              </select>
            </Field>
            <fieldset>
              <legend>{t('Izrecno izberi vse dogodke, ki jih agregat že vključuje')}</legend>
              {opened.sources.events.map((v) => (
                <label key={v.value.id} className="checkbox-row">
                  <input
                    type="checkbox"
                    checked={draft.eventIds.includes(v.value.id)}
                    onChange={(e) =>
                      patch({
                        eventIds: e.target.checked
                          ? [...draft.eventIds, v.value.id]
                          : draft.eventIds.filter((id) => id !== v.value.id),
                      })
                    }
                  />
                  {t(v.label)}
                  {t(' · leto ')}
                  {v.value.time_years}
                  {t(' · delež ')}
                  {v.value.affected_fraction} · {v.value.reporting_module.module_id}
                </label>
              ))}
            </fieldset>
            {aggregate?.value.factor_ref.definition === 'FactorRevision' && (
              <Field
                name="maintenance-source-factor"
                label={t('Izvorni faktor, izrecno posvojen v BASE')}
              >
                <select
                  id="maintenance-source-factor"
                  required
                  value={draft.factorId}
                  onChange={(e) => patch({ factorId: e.target.value })}
                >
                  <option value="">{t('Izberi izvorni faktor')}</option>
                  {opened.sources.factors.map((v) => (
                    <option key={v.value.id} value={v.value.id}>
                      {t(v.label)}
                    </option>
                  ))}
                </select>
              </Field>
            )}
            <Field
              name="maintenance-impact"
              label={t('Točen že pregledan faktor BASE B2 istega produkta')}
            >
              <select
                id="maintenance-impact"
                required
                value={draft.impactId}
                onChange={(e) => patch({ impactId: e.target.value })}
              >
                <option value="">{t('Izberi faktor B2')}</option>
                {impacts.map((v) => (
                  <option key={v.id} value={v.id}>
                    {physicalFactorLabel(opened.input.pool, v)}
                  </option>
                ))}
              </select>
            </Field>
            {!impacts.length && (
              <Notice>
                {t(
                  'V naboru ni ustreznega faktorja B2. Najprej ga izrecno posvoji v katalog in preglej z originalnim Evidence; izvorni agregat tega ne opravi.',
                )}
              </Notice>
            )}
            <Field name="maintenance-report" label={t('Pripeti prikaz z B2')}>
              <select
                id="maintenance-report"
                required
                value={draft.reportSetId}
                onChange={(e) => patch({ reportSetId: e.target.value })}
              >
                <option value="">{t('Izberi prikaz')}</option>
                {opened.input.profile.report_sets
                  .filter((v) => v.module_refs.some((m) => m.module_id === 'B2'))
                  .map((v) => (
                    <option key={v.report_set_id} value={v.report_set_id}>
                      {t(v.label)}
                    </option>
                  ))}
              </select>
            </Field>
            <Field name="maintenance-reason" label={t('Razlog projektne odločitve')}>
              <textarea
                id="maintenance-reason"
                required
                value={draft.reason}
                onChange={(e) => patch({ reason: e.target.value })}
              />
            </Field>
            <label className="checkbox-row">
              <input
                type="checkbox"
                required
                checked={draft.sourceAcknowledged}
                onChange={(e) => patch({ sourceAcknowledged: e.target.checked })}
              />
              {t(
                'Pregledal sem originalna dokazila, količino, mapping, opremo, pokritost agregata in faktor. Zahtevam točno te revizije.',
              )}
            </label>
            <label className="checkbox-row">
              <input
                type="checkbox"
                required
                checked={draft.temporalAcknowledged}
                onChange={(e) => patch({ temporalAcknowledged: e.target.checked })}
              />
              {t(
                'Izrecno sprejemam enkratno knjiženje celotnega vpliva ob zadnjem izbranem servisu. Obstoječi maintain markerji izbranega obsega se nadomestijo s temi dogodki; drugi viri načrta se ohranijo.',
              )}
            </label>
            {aggregate && (
              <JsonDetails
                value={aggregate}
                title={t('Preberi originalni agregat in točne izvorne pine')}
              />
            )}
            <ErrorNotice error={save.error} />
            {save.error && (
              <Notice>
                {t(
                  'Pri spremembi projekta, vira ali pregleda znova preberi vire in izrecno sestavi nov vnos. Stara zahteva in njen idempotency key se ob ponovitvi ohranita.',
                )}
              </Notice>
            )}
          </fieldset>
          <Button disabled={save.isPending}>{t('Shrani izrecno enkratno servisno vezavo')}</Button>
        </form>
      )}
      {existing && (
        <div role="status">
          <p>
            {t(
              'Točna servisna vezava je shranjena. Za izračun jo izrecno prevzemi z življenjsko spremembo v scenarij.',
            )}
          </p>
          <Hash value={existing.binding.content_hash} />
          <p>{maintenanceDisclosure}</p>
          <JsonDetails
            value={existing}
            title={t('Preberi nespremenljivo vezavo in fizični predlog')}
          />
          <Button asChild variant="outline">
            <Link to={`/projects/${project.project_id}/alternatives`}>
              {t('Odpri fizično spremembo scenarija')}
            </Link>
          </Button>
        </div>
      )}
    </Panel>
  );
}
