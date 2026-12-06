import { t, useLocale } from '../i18n';
import { useState } from 'react';
import { useInfiniteQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import type { Quantity } from '@building-carbon/contracts';
import { useProject } from '../App';
import { useApp } from '../auth';
import { useCoreScenarios } from '../data';
import {
  Button,
  Busy,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  useIntentKey,
} from '../components/ui';
import { DataTable } from '../components/DataTable';
import {
  quantityHash,
  quantityRebaseRequest,
  samePin,
  verifyRebasePreview,
  verifyRebaseReceipt,
} from '../domain/quantityRebase';
import { ref } from '../domain/inventory';

export function QuantityRebase() {
  useLocale();
  const { project, refresh } = useProject(),
    { api } = useApp(),
    cache = useQueryClient(),
    intent = useIntentKey();
  const scenarios = useCoreScenarios(project.project_id);
  const [open, setOpen] = useState(false),
    [scenarioId, setScenarioId] = useState(''),
    [inventoryId, setInventoryId] = useState(''),
    [reason, setReason] = useState(''),
    [ack, setAck] = useState(false);
  const inventories = useInfiniteQuery({
    queryKey: ['inventories', project.project_id],
    enabled: open,
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ pageParam, signal }) =>
      (
        await api.call('listQuantityInventories', {
          path: { project_id: project.project_id },
          query: { limit: 50, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data,
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
  const saved = useInfiniteQuery({
    queryKey: ['quantity-rebases', project.project_id],
    enabled: open,
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ pageParam, signal }) =>
      (
        await api.call('listQuantityProvenanceRebases', {
          path: { project_id: project.project_id },
          query: { limit: 50, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data,
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
  const signature = JSON.stringify({
    scenarioId,
    inventoryId,
    reason,
    project: project.content_hash,
  });
  const preview = useMutation({
    mutationFn: async () => {
      const parent = scenarios.data?.items.find((s) => s.id === scenarioId && s.current_head);
      if (!parent || !inventoryId || !reason || scenarios.error)
        throw new Error('Izberi trenutno revizijo scenarija, inventar in razlog.');
      const current = (await api.call('getProject', { path: { id: project.project_id } })).data;
      const head = (
        await api.call('getQuantityCoreScenarioHead', {
          path: { project_id: project.project_id, scenario_id: parent.scenario_id },
        })
      ).data;
      if (
        head.workspace_id !== project.workspace_id ||
        head.project_id !== project.project_id ||
        head.scenario_id !== parent.scenario_id ||
        !samePin(head.current_revision_ref, ref(parent))
      )
        throw new Error('Scenarij ima novejšo trenutno revizijo. Osveži seznam.');
      const slot = (
        await api.call('getQuantityInventory', { path: { source_inventory_id: inventoryId } })
      ).data;
      const revisions: Quantity.InventoryRevision[] = [],
        seen = new Set<string>();
      let cursor: string | undefined, token: string | undefined;
      do {
        const page = (
          await api.call('listQuantityInventoryRevisions', {
            path: { source_inventory_id: inventoryId },
            query: { limit: 50, ...(cursor ? { cursor } : {}) },
          })
        ).data;
        if (
          (token && page.list_snapshot_token !== token) ||
          (page.next_cursor && seen.has(page.next_cursor))
        )
          throw new Error('Zgodovina inventarja se je spremenila. Ponovi predogled.');
        token = page.list_snapshot_token;
        if (page.next_cursor) seen.add(page.next_cursor);
        for (const revision of page.items) {
          if (
            revision.project_id !== project.project_id ||
            revision.workspace_id !== project.workspace_id ||
            revision.source_inventory_id !== inventoryId ||
            (await quantityHash(revision, 'content_hash')) !== revision.content_hash
          )
            throw new Error('Revizija inventarja ne ustreza zahtevani zgodovini.');
        }
        revisions.push(...page.items);
        if (revisions.length > 10000)
          throw new Error('Zgodovina inventarja presega omejitev tega prikaza.');
        cursor = page.next_cursor ?? undefined;
      } while (cursor);
      const request = quantityRebaseRequest(parent, current, slot, revisions, reason);
      const first = (
        await api.call('previewQuantityProvenanceRebase', {
          path: { project_id: project.project_id, scenario_id: parent.scenario_id },
          body: request,
          ifMatch: parent.content_hash,
          idempotencyKey: intent.key(request),
        })
      ).data;
      await verifyRebasePreview(first, {
        projectId: project.project_id,
        workspaceId: project.workspace_id,
        scenarioId: parent.scenario_id,
        request,
      });
      const reread = (
        await api.call('getQuantityProvenanceRebasePreview', { path: { id: first.id } })
      ).data;
      await verifyRebasePreview(reread, {
        projectId: project.project_id,
        workspaceId: project.workspace_id,
        scenarioId: parent.scenario_id,
        request,
      });
      if (reread.preview_hash !== first.preview_hash)
        throw new Error('Ponovno prebrani predogled se ne ujema.');
      return { preview: reread, signature };
    },
    onSuccess: () => {
      setAck(false);
      intent.reset();
      void saved.refetch();
    },
  });
  const commit = useMutation({
    mutationFn: async () => {
      if (
        !preview.data ||
        preview.data.signature !== signature ||
        !ack ||
        !preview.data.preview.committable
      )
        throw new Error('Preglej in potrdi trenutni predogled.');
      const p = preview.data.preview;
      if (Date.parse(p.expires_at) <= Date.now())
        throw new Error('Predogled je potekel. Pripravi novega.');
      const body: Quantity.RebaseCommitCommand = {
        expected_preview_hash: p.preview_hash,
        expected_project_revision_ref: p.expected_project_revision_ref,
        expected_scenario_revision_ref: p.parent_revision_ref,
        expected_target_state_hash: p.target_state_hash,
        reason,
      };
      const receipt = (
        await api.call('commitQuantityProvenanceRebase', {
          path: { id: p.id },
          body,
          ifMatch: p.preview_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
      await verifyRebaseReceipt(receipt, p);
      const reread = (
        await api.call('getQuantityProvenanceRebaseReceipt', { path: { id: receipt.id } })
      ).data;
      await verifyRebaseReceipt(reread, p);
      if (reread.content_hash !== receipt.content_hash)
        throw new Error('Potrdilo bralnika ne ustreza sprejemu.');
      return reread;
    },
    onSuccess: async () => {
      intent.reset();
      await Promise.all([
        refresh(),
        scenarios.refetch(),
        saved.refetch(),
        cache.invalidateQueries({ queryKey: ['history', project.project_id] }),
      ]);
    },
  });
  const reopen = useMutation({
    mutationFn: async (item: Quantity.RebaseResource) => {
      const operation = (await api.call('getQuantityProvenanceRebase', { path: { id: item.id } }))
        .data;
      if (
        operation.id !== item.id ||
        operation.project_id !== project.project_id ||
        operation.workspace_id !== project.workspace_id ||
        operation.scenario_id !== item.scenario_id ||
        !samePin(operation.preview_ref, item.preview_ref)
      )
        throw new Error('Shranjeni postopek pripada drugim vhodom.');
      const p = (
        await api.call('getQuantityProvenanceRebasePreview', {
          path: { id: operation.preview_ref.id },
        })
      ).data;
      await verifyRebasePreview(p, {
        projectId: project.project_id,
        workspaceId: project.workspace_id,
        scenarioId: item.scenario_id,
      });
      if (
        p.id !== operation.preview_ref.id ||
        p.preview_hash !== operation.preview_ref.content_hash
      )
        throw new Error('Predogled ne ustreza shranjenemu postopku.');
      const receipt = operation.receipt_ref
        ? (
            await api.call('getQuantityProvenanceRebaseReceipt', {
              path: { id: operation.receipt_ref.id },
            })
          ).data
        : null;
      if (receipt) {
        await verifyRebaseReceipt(receipt, p);
        if (!samePin(ref(receipt), operation.receipt_ref))
          throw new Error('Potrdilo ne ustreza shranjenemu postopku.');
      }
      return { operation, preview: p, receipt };
    },
  });
  const invalidate = () => {
    setAck(false);
    preview.reset();
    commit.reset();
  };
  const p = preview.data?.preview;
  const savedPages = saved.data?.pages ?? [];
  const savedChanged = savedPages.some(
    (page) => page.list_snapshot_token !== savedPages[0]?.list_snapshot_token,
  );
  return (
    <Panel>
      <details onToggle={(e) => setOpen(e.currentTarget.open)}>
        <summary>{t('Posodobi izvor inventarja v scenariju')}</summary>
        {open && (
          <>
            <p>
              {t(
                'Predogled zamenja samo izbrano starejšo zbirko inventarja. Vsi drugi pripeti viri in zbirke ostanejo točno zgodovinski. Strežnik sprejem dovoli samo, če se količine, dokazila, izbire in drugi vzročni podatki niso spremenili.',
              )}
            </p>
            <Notice>
              {t(
                'Posodobitev izvora ustvari novo revizijo scenarija brez domenske spremembe. Prejšnji scenarij in vsi rezultati ostanejo nespremenjeni.',
              )}
            </Notice>
            <Field name="rebase-scenario" label={t('Scenarij za posodobitev izvora')}>
              <select
                id="rebase-scenario"
                value={scenarioId}
                onChange={(e) => {
                  setScenarioId(e.target.value);
                  invalidate();
                }}
              >
                <option value="">{t('Izberi trenutno revizijo')}</option>
                {scenarios.data?.items
                  .filter((s) => s.current_head)
                  .map((s) => (
                    <option key={s.id} value={s.id}>
                      {t('Revizija ')}
                      {s.version} · {s.content_hash.slice(0, 12)}
                    </option>
                  ))}
              </select>
            </Field>
            {scenarios.data?.next_cursor && (
              <Button
                variant="outline"
                onClick={scenarios.loadNext}
                disabled={scenarios.isLoadingMore}
              >
                {t('Naloži naslednje scenarije')}
              </Button>
            )}
            <Field name="rebase-inventory" label={t('Inventar za posodobitev izvora')}>
              <select
                id="rebase-inventory"
                value={inventoryId}
                onChange={(e) => {
                  setInventoryId(e.target.value);
                  invalidate();
                }}
              >
                <option value="">{t('Izberi inventar')}</option>
                {inventories.data?.pages
                  .flatMap((page) => page.items)
                  .map((slot) => (
                    <option key={slot.source_inventory_id} value={slot.source_inventory_id}>
                      {slot.display_name}
                    </option>
                  ))}
              </select>
            </Field>
            {inventories.hasNextPage && (
              <Button
                variant="outline"
                onClick={() => void inventories.fetchNextPage()}
                disabled={inventories.isFetchingNextPage}
              >
                {t('Naloži naslednje inventarje')}
              </Button>
            )}
            <Field name="rebase-reason" label={t('Razlog posodobitve izvora')}>
              <input
                id="rebase-reason"
                value={reason}
                onChange={(e) => {
                  setReason(e.target.value);
                  invalidate();
                }}
              />
            </Field>
            <ErrorNotice
              error={scenarios.error ?? inventories.error ?? preview.error ?? commit.error}
            />
            <Button
              onClick={() => preview.mutate()}
              disabled={
                !scenarioId ||
                !inventoryId ||
                !reason ||
                preview.isPending ||
                commit.isPending ||
                project.status !== 'active'
              }
            >
              {preview.isPending ? t('Preverjam pripete izvore …') : t('Pripravi predogled izvora')}
            </Button>
            {p && (
              <div className="preview-result">
                <h3>{t('Predogled posodobitve izvora')}</h3>
                <p>
                  {t('Vzročni podatki ')}
                  <Hash value={p.unchanged_causal_hash} />
                  {t('; cilj')} <Hash value={p.target_state_hash} />.
                </p>
                <DataTable
                  caption={t('Točne zamenjave zbirk')}
                  data={p.dataset_changes}
                  columns={[
                    { key: 'inventory', title: 'Inventar', value: (r) => r.source_inventory_id },
                    {
                      key: 'old',
                      title: 'Prejšnja zbirka',
                      value: (r) => r.previous_dataset_revision_ref.id,
                    },
                    {
                      key: 'next',
                      title: 'Nova zbirka',
                      value: (r) => r.target_dataset_revision_ref.id,
                    },
                  ]}
                />
                <JsonDetails
                  title={t('Vsi ohranjeni in zamenjani pripeti vhodi')}
                  value={p.target_state}
                />
                <JsonDetails title={t('Sporočila predogleda')} value={p.issues} />
                <label className="check-label">
                  <input
                    type="checkbox"
                    checked={ack}
                    disabled={
                      commit.isPending ||
                      !!commit.data ||
                      !p.committable ||
                      preview.data?.signature !== signature
                    }
                    onChange={(e) => setAck(e.target.checked)}
                  />
                  {t(
                    'Potrjujem prikazano zamenjavo izvora in ohranitev vseh drugih pripetih vhodov.',
                  )}
                </label>
                <Button
                  onClick={() => commit.mutate()}
                  disabled={
                    !ack ||
                    !p.committable ||
                    commit.isPending ||
                    !!commit.data ||
                    preview.data?.signature !== signature ||
                    project.status !== 'active'
                  }
                >
                  {t('Sprejmi posodobitev izvora')}
                </Button>
              </div>
            )}
            {commit.data && (
              <Notice>
                {t('Posodobitev izvora je shranjena. Nova revizija scenarija')}{' '}
                {commit.data.scenario_revision.id}
                {t('. Izračun še ni izveden.')}
              </Notice>
            )}
            <h3>{t('Shranjene posodobitve izvora')}</h3>
            <ErrorNotice
              error={
                saved.error ??
                reopen.error ??
                (savedChanged
                  ? new Error('Seznam postopkov se je spremenil. Osveži seznam.')
                  : null)
              }
            />
            {saved.isPending ? (
              <Busy />
            ) : (
              !savedChanged && (
                <DataTable
                  caption={t('Postopki posodobitve izvora')}
                  data={savedPages.flatMap((page) => page.items)}
                  columns={[
                    { key: 'created', title: 'Ustvarjeno', value: (r) => r.created_at },
                    { key: 'state', title: 'Stanje', value: (r) => r.state },
                    {
                      key: 'open',
                      title: 'Odpri',
                      value: (r) => r.id,
                      render: (r) => (
                        <Button
                          variant="outline"
                          disabled={reopen.isPending}
                          onClick={() => reopen.mutate(r)}
                        >
                          {t('Odpri posodobitev ')}
                          {r.id.slice(0, 8)}
                        </Button>
                      ),
                    },
                  ]}
                />
              )
            )}
            {saved.hasNextPage && (
              <Button
                variant="outline"
                onClick={() => void saved.fetchNextPage()}
                disabled={saved.isFetchingNextPage}
              >
                {t('Naloži naslednje posodobitve')}
              </Button>
            )}
            <Button variant="outline" onClick={() => void saved.refetch()}>
              {t('Osveži shranjene posodobitve')}
            </Button>
            {reopen.data && (
              <>
                <p role="status">
                  {t('Postopek ')}
                  {reopen.data.operation.id}: {reopen.data.operation.state};{' '}
                  {reopen.data.receipt
                    ? t('potrjena revizija {0}', { 0: reopen.data.receipt.scenario_revision.id })
                    : t('še brez potrdila sprejema')}
                  .
                </p>
                <JsonDetails
                  title={t('Ponovno prebrani predogled in potrdilo')}
                  value={reopen.data}
                />
              </>
            )}
          </>
        )}
      </details>
    </Panel>
  );
}
