import { t, useLocale } from '../i18n';
import { useEffect, useMemo, useRef, useState } from 'react';
import { useMutation } from '@tanstack/react-query';
import type { Base, Quantity } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/client';
import { hashRecord } from '../domain/canonical';
import { confirmsResourceWrite } from '../domain/reviewProposal';
import type { QuantitySelectionRevision } from '../domain/reviewProposal';
import { quantityBatchProposal, readQuantityBatchSources } from '../domain/quantityBatch';
import { Busy, Button, ErrorNotice, Field, JsonDetails, Notice, usePreparedIntent } from './ui';
import { ReviewBatch } from './ReviewBatch';
import { materialDescriptionIssues } from '../domain/workbenchSchedule';

type Props = { inventory: Quantity.InventoryRevision; automatic?: boolean; strict?: boolean };
export function InventoryBatchReview(props: Props) {
  useLocale();
  const { project } = useProject(),
    { session } = useApp();
  return (
    <ScopedInventoryBatchReview
      key={`${project.workspace_id}/${project.project_id}/${session.subject}/${props.inventory.id}`}
      {...props}
    />
  );
}
function ScopedInventoryBatchReview({ inventory, automatic = false, strict = false }: Props) {
  useLocale();
  const { api, session } = useApp(),
    { project, profile, refresh } = useProject();
  const active = useRef<AbortController | null>(null);
  useEffect(() => () => active.current?.abort(), []);
  const [reason, setReason] = useState(''),
    [ack, setAck] = useState(false);
  const prepared = usePreparedIntent<{
    project: Base.Project;
    body: Extract<Base.ResourceWriteRequest, { resource_type: 'quantity_selections' }>;
  }>();
  const load = useMutation({
    mutationFn: async () => {
      active.current?.abort();
      const controller = new AbortController();
      active.current = controller;
      const current = (
        await api.call('getProject', {
          path: { id: project.project_id },
          signal: controller.signal,
        })
      ).data;
      if (
        current.project_id !== project.project_id ||
        current.workspace_id !== project.workspace_id
      )
        throw new Error('Projekt je spremenil obseg.');
      const sources = await readQuantityBatchSources(api, current, inventory, controller.signal);
      if (
        strict &&
        inventory.entries.some(
          (entry) =>
            entry.source_row.quantity_basis === 'unknown' ||
            materialDescriptionIssues(entry.source_row.description).length,
        )
      )
        throw new Error(
          'Popis vsebuje neznano količinsko osnovo ali sestavljene postavke. Te količine ostanejo v posamičnem pregledu; skupinska potrditev ni na voljo.',
        );
      let previous: QuantitySelectionRevision | null = null;
      try {
        const resource = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'quantity_selections' },
            signal: controller.signal,
          })
        ).data;
        if (
          resource.resource_type !== 'quantity_selections' ||
          resource.project_id !== current.project_id ||
          resource.workspace_id !== current.workspace_id ||
          (await hashRecord(resource)).content_hash !== resource.content_hash
        )
          throw new Error('Strežnik je vrnil drug vir.');
        previous = resource;
      } catch (error) {
        if (!(error instanceof ApiError) || error.status !== 404) throw error;
      }
      controller.signal.throwIfAborted();
      return { project: current, sources, previous, signal: controller.signal };
    },
    onSuccess: async (context) => {
      if (context.signal.aborted) return;
      prepared.reset();
      save.reset();
      setAck(false);
      await refresh();
    },
  });
  const autoLoaded = useRef(false);
  useEffect(() => {
    if (automatic && !autoLoaded.current) {
      autoLoaded.current = true;
      load.mutate();
    }
  }, [automatic]);
  const save = useMutation({
    mutationFn: async () => {
      if (!load.data || !ack) throw new Error('Najprej preberi in preglej pripeti inventar.');
      const context = load.data;
      context.signal.throwIfAborted();
      const command = await prepared.prepare(
        { project: context.project.content_hash, inventory: inventory.content_hash, reason },
        async () => ({
          project: context.project,
          body: await quantityBatchProposal(
            context.project,
            context.sources,
            context.previous,
            reason,
            session.subject,
            new Date().toISOString(),
            context.signal,
          ),
        }),
      );
      context.signal.throwIfAborted();
      const result = (
        await api.call('putProjectResource', {
          path: { id: command.value.project.project_id, resource_type: 'quantity_selections' },
          body: command.value.body,
          ifMatch: command.value.project.content_hash,
          idempotencyKey: command.key,
          signal: context.signal,
        })
      ).data;
      if (
        result.resource_type !== 'quantity_selections' ||
        result.project_id !== project.project_id ||
        result.workspace_id !== project.workspace_id ||
        (await hashRecord(result)).content_hash !== result.content_hash ||
        !confirmsResourceWrite(result, command.value.body)
      )
        throw new Error('Strežnik ni potrdil točnega celotnega predloga količin.');
      context.signal.throwIfAborted();
      await refresh();
      context.signal.throwIfAborted();
      return result;
    },
  });
  const currentResource = save.data ?? load.data?.previous;
  const materials = useMemo(
    () => new Set(inventory.entries.map((entry) => entry.material_use_revision_ref.id)),
    [inventory],
  );
  const existing =
    !save.data &&
    !!load.data?.previous?.payload.selections.some((selection) =>
      materials.has(selection.material_use_id),
    );
  const locked = save.isPending || save.isError || save.isSuccess || existing;
  const quantities = useMemo(() => {
    if (!currentResource || !load.data) return [];
    const chosen = new Map(load.data.sources.quantities.map((q) => [q.id, q]));
    for (const q of currentResource.payload.observations) chosen.set(q.id, q);
    const unique = new Map<string, Base.QuantityObservation>();
    for (const selection of currentResource.payload.selections) {
      if (!materials.has(selection.material_use_id)) continue;
      const q = chosen.get(selection.quantity_observation_id);
      if (q) unique.set(q.id, q);
    }
    return [...unique.values()];
  }, [currentResource, load.data, materials]);
  return (
    <details className="workflow" open={automatic || undefined}>
      <summary>{t('Paketna priprava in ločeni pregledi količin')}</summary>
      <p>
        {t(
          'Preberi celotni točno pripeti inventar, nato z eno objavo pripravi sprejete metapodatkovne revizije in izbire. Vrednosti, enote in izvorne povezave se ohranijo. Pred izračunom ločeno potrdi običajne preglede količin po največ 200 zapisov.',
        )}
      </p>
      <Button
        variant="outline"
        disabled={load.isPending || save.isPending}
        onClick={() => load.mutate()}
      >
        {t('Preberi celotni inventar za paketni pregled')}
      </Button>
      {load.isPending && (
        <>
          <Busy>{t('Preverjam pripete strani količin in dokazil …')}</Busy>
          <Button variant="outline" onClick={() => active.current?.abort()}>
            {t('Prekliči branje inventarja')}
          </Button>
        </>
      )}
      <ErrorNotice error={load.error} />
      {load.data && (
        <>
          <p>
            {t('Prebranih ')}
            {load.data.sources.quantities.length}
            {t(' izvornih količin in')} {load.data.sources.evidence.length}
            {t(' dokazil za ')}
            {inventory.entries.length}
            {t(' postavk.')}
          </p>
          <Notice>
            {t(
              'Izvorna dokazila najprej preglej na strani Viri in dokazila. Shranjeni predlog še nima odobritev za račun; brez zahtevanih ločenih pregledov ga strežnik blokira.',
            )}
          </Notice>
          <fieldset disabled={locked}>
            <Field name="quantity-batch-proposal-reason" label={t('Razlog priprave količin')}>
              <input
                id="quantity-batch-proposal-reason"
                value={reason}
                onChange={(e) => {
                  setReason(e.target.value);
                  setAck(false);
                }}
              />
            </Field>
            <label className="check-label">
              <input type="checkbox" checked={ack} onChange={(e) => setAck(e.target.checked)} />
              {t(
                'Pregledal sem celotni pripeti popis in potrjujem pripravo nespremenjenih količinskih vrednosti.',
              )}
            </label>
          </fieldset>
          <ErrorNotice error={save.error} />
          <Button
            disabled={!ack || !reason.trim() || save.isPending || save.isSuccess || existing}
            onClick={() => save.mutate()}
          >
            {t('Shrani predlog vseh količin in izbir')}
          </Button>
          {save.isPending && <Busy>{t('Pripravljam in shranjujem en celoten predlog …')}</Busy>}
          {save.isError && (
            <p>
              {t(
                'Ponovitev ohrani isto telo in ključ. Za nov predlog izrecno ponovno preberi inventar.',
              )}
            </p>
          )}
        </>
      )}
      {currentResource && load.data && quantities.length > 0 && (
        <>
          <p role="status">
            {t('Predlog je shranjen. Nadaljuj z izrecnimi pregledi ')}
            {quantities.length}
            {t(' izbranih količin.')}
          </p>
          <JsonDetails
            value={{
              id: currentResource.id,
              content_hash: currentResource.content_hash,
              observations: currentResource.payload.observations.length,
              selections: currentResource.payload.selections.length,
            }}
            title={t('Shranjena revizija predloga količin')}
          />
          <ReviewBatch
            subjects={quantities.map((record) => ({ definition: 'QuantityObservation', record }))}
            records={[
              ...load.data.sources.evidence.map((record) => ({
                definition: 'Evidence' as const,
                record,
              })),
              ...(profile
                ? [{ definition: 'MethodologyProfileRevision' as const, record: profile }]
                : []),
            ]}
            artifacts={load.data.sources.artifacts}
          />
        </>
      )}
    </details>
  );
}
