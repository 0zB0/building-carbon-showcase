import { t, useLocale, getLocale } from '../i18n';
import { useEffect, useState } from 'react';
import { Link, useNavigate, useSearchParams } from 'react-router';
import { useInfiniteQuery, useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, Quantity, TemplateMaterialSchedule } from '@building-carbon/contracts';
import {
  Check,
  FileCheck2,
  FileSpreadsheet,
  Layers3,
  PencilLine,
  Plus,
  Upload,
} from 'lucide-react';
import { useApp } from '../auth';
import { ApiError } from '../api/client';
import { useProject } from '../App';
import { DataTable } from '../components/DataTable';
import {
  Busy,
  Button,
  Empty,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  PageTitle,
  SectionTitle,
  Panel,
  State,
  useIntentKey,
  usePreparedIntent,
} from '../components/ui';
import { materialCsv, quantityCommit, quantityPrepareOptions } from '../domain/inventory';
import { downloadBlob, hashRecord } from '../domain/canonical';
import { useDatasetRecords } from '../data';
import { SubjectReview } from './Sources';
import {
  acceptedObservation,
  confirmsProposal,
  confirmsResourceWrite,
  quantityReviewProposal,
} from '../domain/reviewProposal';
import type { QuantitySelectionRevision } from '../domain/reviewProposal';
import { ref } from '../domain/inventory';
import { JobPanel } from './Results';
import { ModelInventorySection } from '../viewers/ModelInventory';
import { InventoryBatchReview } from '../components/InventoryBatchReview';
import { manualQuantityProposal } from '../domain/manualQuantity';

const modeLabels: Record<Quantity.PrepareOptions['import_mode'], string> = {
  create_new: 'Prvi popis tega inventarja',
  merge: 'Posodobi in ohrani ostale vrstice',
  replace: 'Zamenjaj celotni popis inventarja',
};
const rowColumns = [
  { key: 'id', title: 'Izvorna oznaka', value: (r: Quantity.InventoryEntry) => r.source_item_id },
  {
    key: 'description',
    title: 'Opis',
    value: (r: Quantity.InventoryEntry) => r.source_row.description,
  },
  {
    key: 'scope',
    title: 'Skupina',
    value: (r: Quantity.InventoryEntry) => r.source_row.scope_category,
  },
  {
    key: 'quantity',
    title: 'Količina',
    value: (r: Quantity.InventoryEntry) =>
      r.source_row.value_state === 'known' ? r.source_row.quantity : 'Manjka količina',
  },
  { key: 'unit', title: 'Enota', value: (r: Quantity.InventoryEntry) => r.source_row.unit },
  {
    key: 'basis',
    title: 'Osnova',
    value: (r: Quantity.InventoryEntry) => r.source_row.quantity_basis,
  },
  {
    key: 'product',
    title: 'Izvorna referenca proizvoda',
    value: (r: Quantity.InventoryEntry) => r.source_row.product_ref ?? 'Ni povezano',
  },
];
function useInventories(projectId: string) {
  const { api } = useApp();
  return useInfiniteQuery({
    queryKey: ['inventories', projectId],
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ pageParam, signal }) =>
      (
        await api.call('listQuantityInventories', {
          path: { project_id: projectId },
          query: { limit: 50, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data,
    getNextPageParam: (last) => last.next_cursor ?? undefined,
  });
}
export function Inventory() {
  useLocale();
  const { project } = useProject(),
    { api } = useApp(),
    [search, setSearch] = useSearchParams(),
    inventories = useInventories(project.project_id);
  const [creating, setCreating] = useState(false),
    [staging, setStaging] = useState<TemplateMaterialSchedule.Root[]>([]),
    [editIndex, setEditIndex] = useState<number | null>(null),
    [reviewEntry, setReviewEntry] = useState<Quantity.InventoryEntry | null>(null);
  const selected =
    search.get('inventory') ?? inventories.data?.pages[0]?.items[0]?.source_inventory_id;
  const slot = useQuery({
    queryKey: ['inventory', selected],
    enabled: !!selected,
    queryFn: async ({ signal }) =>
      (await api.call('getQuantityInventory', { path: { source_inventory_id: selected! }, signal }))
        .data,
  });
  const revisionId = slot.data?.current_inventory_revision_ref?.id;
  const revision = useQuery({
    queryKey: ['inventory-revision', revisionId],
    enabled: !!revisionId,
    queryFn: async ({ signal }) =>
      (await api.call('getQuantityInventoryRevision', { path: { id: revisionId! }, signal })).data,
  });
  useEffect(() => {
    if (!staging.length) return;
    const handler = (event: BeforeUnloadEvent) => {
      event.preventDefault();
    };
    window.addEventListener('beforeunload', handler);
    return () => window.removeEventListener('beforeunload', handler);
  }, [staging.length]);
  const entries = revision.data?.entries ?? [];
  return (
    <>
      <PageTitle
        eyebrow="02 / Količinski inventar"
        title={t('Popis in model')}
        icon={Layers3}
        description={t(
          'Začni s popisom. IFC ni potreben. Vsaka vrstica ohrani svoj vir in fizično identiteto.',
        )}
        action={
          <Button
            variant="outline"
            onClick={() => setCreating(!creating)}
            disabled={project.status !== 'active'}
          >
            <Plus size={16} aria-hidden="true" />
            {t('Nov inventar')}
          </Button>
        }
      />
      <ol className="process-strip" aria-label={t('Postopek vključitve popisa')}>
        <li>
          <Upload size={17} aria-hidden="true" />
          <span>{t('1 · Dodaj popis')}</span>
        </li>
        <li>
          <FileCheck2 size={17} aria-hidden="true" />
          <span>{t('2 · Preglej podatke')}</span>
        </li>
        <li>
          <Check size={17} aria-hidden="true" />
          <span>{t('3 · Sprejmi uvoz')}</span>
        </li>
      </ol>
      <ModelInventorySection />
      <ErrorNotice
        error={inventories.error}
        retry={() => {
          void inventories.refetch();
        }}
      />
      {creating && (
        <InventoryCreate
          onCreated={(id) => {
            setSearch({ inventory: id });
            setCreating(false);
            void inventories.refetch();
          }}
        />
      )}
      {inventories.isPending ? (
        <Busy>{t('Nalagam inventarje …')}</Busy>
      ) : !inventories.data?.pages.some((p) => p.items.length) && !inventories.error ? (
        <Panel>
          <Empty
            title={t('Popisa še ni.')}
            action={
              <Button onClick={() => setCreating(true)}>{t('Ustvari imenovan inventar')}</Button>
            }
          >
            {t('Inventarju določi ime in fizični obseg, nato dodaj postavke ali CSV.')}
          </Empty>
        </Panel>
      ) : (
        <>
          <Panel>
            <Field label={t('Izbrani inventar')} name="inventory-choice">
              <select
                id="inventory-choice"
                value={selected ?? ''}
                disabled={staging.length > 0}
                onChange={(e) => {
                  setSearch({ inventory: e.target.value });
                  setEditIndex(null);
                }}
              >
                {inventories.data?.pages
                  .flatMap((p) => p.items)
                  .map((i) => (
                    <option value={i.source_inventory_id} key={i.source_inventory_id}>
                      {i.display_name}
                    </option>
                  ))}
              </select>
            </Field>
            {inventories.hasNextPage && (
              <Button
                variant="quiet"
                onClick={() => {
                  void inventories.fetchNextPage();
                }}
              >
                {t('Naloži še inventarje')}
              </Button>
            )}
            {slot.data && (
              <div className="inventory-description">
                <p>{slot.data.physical_scope_description}</p>
                <small>
                  {revision.data
                    ? t('Sprejeta revizija {0} · {1} postavk', {
                        0: revision.data.version,
                        1: entries.length,
                      })
                    : t('Inventar še nima sprejetega popisa.')}
                </small>
              </div>
            )}
            <ErrorNotice error={slot.error ?? revision.error} />
            {revision.isPending && revisionId ? (
              <Busy>{t('Nalagam sprejeti popis …')}</Busy>
            ) : (
              entries.length > 0 && (
                <DataTable
                  caption={t('Sprejeti inventar')}
                  data={entries}
                  columns={[
                    ...rowColumns,
                    {
                      key: 'action',
                      title: 'Pregled',
                      value: (r) => r.source_item_id,
                      render: (r) => (
                        <div className="button-row">
                          <Button variant="quiet" onClick={() => setReviewEntry(r)}>
                            {t('Preglej količino ')}
                            {r.source_item_id}
                          </Button>
                          <Button
                            variant="quiet"
                            disabled={project.status !== 'active'}
                            onClick={() => {
                              const next = [...staging, r.source_row];
                              setStaging(next);
                              setEditIndex(next.length - 1);
                            }}
                          >
                            {t('Uredi postavko ')}
                            {r.source_item_id}
                          </Button>
                        </div>
                      ),
                    },
                  ]}
                />
              )
            )}
            {!revisionId && <p>{t('Dodaj prvi ročni vnos ali izberi CSV.')}</p>}
          </Panel>
          {revision.data && (
            <Panel>
              <InventoryBatchReview key={revision.data.id} inventory={revision.data} />
            </Panel>
          )}
          {reviewEntry && (
            <QuantityReview
              key={`${reviewEntry.material_use_revision_ref.id}:${reviewEntry.quantity_observation_ref.id}`}
              entry={reviewEntry}
              onClose={() => setReviewEntry(null)}
            />
          )}
          <Panel>
            <div className="panel-heading">
              <div>
                <SectionTitle icon={PencilLine}>{t('Ročni vnos')}</SectionTitle>
                <p>{t('Neshranjeni podatki so samo v tem zavihku.')}</p>
              </div>
              <Button
                variant="outline"
                disabled={project.status !== 'active'}
                onClick={() => {
                  setStaging([
                    ...staging,
                    {
                      source_item_id: '',
                      scope_category: '',
                      description: '',
                      value_state: 'known',
                      quantity: '',
                      unit: 'kg',
                      quantity_basis: 'net_installed',
                      product_ref: null,
                      evidence_ref: '',
                    },
                  ]);
                  setEditIndex(staging.length);
                }}
              >
                <Plus size={16} aria-hidden="true" />
                {t('Dodaj postavko')}
              </Button>
            </div>
            {staging.length > 0 && (
              <>
                <Notice tone="warning">
                  {t('Lokalni osnutek · ')}
                  {staging.length}
                  {t(' postavk. Objavljen bo šele po pregledu in sprejemu uvoza.')}
                </Notice>
                <div className="draft-tabs">
                  {staging.map((r, i) => (
                    <Button
                      variant={editIndex === i ? 'primary' : 'quiet'}
                      key={i}
                      onClick={() => setEditIndex(i)}
                    >
                      {r.source_item_id || t('Postavka {0}', { 0: i + 1 })}
                    </Button>
                  ))}
                </div>
                {editIndex !== null && staging[editIndex] && (
                  <RowEditor
                    row={staging[editIndex]}
                    onChange={(r) =>
                      setStaging(staging.map((old, i) => (i === editIndex ? r : old)))
                    }
                    onRemove={() => {
                      setStaging(staging.filter((_, i) => i !== editIndex));
                      setEditIndex(null);
                    }}
                  />
                )}
                {slot.data && <PrepareQuantity slot={slot.data} rows={staging} />}
                <Button
                  variant="quiet"
                  onClick={() => {
                    setStaging([]);
                    setEditIndex(null);
                  }}
                >
                  {t('Zavrzi lokalni osnutek')}
                </Button>
              </>
            )}
          </Panel>
          {slot.data && (
            <Panel>
              <SectionTitle icon={FileSpreadsheet}>{t('Uvozi materialni CSV')}</SectionTitle>
              <PrepareQuantity slot={slot.data} />
            </Panel>
          )}
          {revision.data && (
            <JsonDetails
              value={revision.data}
              title={t('Fizične identitete in pripete revizije')}
            />
          )}
        </>
      )}
    </>
  );
}
function InventoryCreate({ onCreated }: { onCreated(id: string): void }) {
  useLocale();
  const { project, etag, refresh } = useProject(),
    { api } = useApp(),
    intent = useIntentKey();
  const [name, setName] = useState(''),
    [scope, setScope] = useState(''),
    [ack, setAck] = useState(false),
    [reason, setReason] = useState('');
  const create = useMutation({
    mutationFn: async () => {
      const body: Quantity.InventoryCreate = {
        display_name: name,
        physical_scope_description: scope,
        acknowledged_scope_disjoint: true,
        reason,
      };
      return (
        await api.call('createQuantityInventory', {
          path: { project_id: project.project_id },
          body,
          ifMatch: etag,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: async (data) => {
      intent.reset();
      await refresh();
      onCreated(data.source_inventory_id);
    },
  });
  return (
    <Panel>
      <h2>{t('Nov fizični inventar')}</h2>
      <form
        className="form-grid"
        onSubmit={(e) => {
          e.preventDefault();
          create.mutate();
        }}
      >
        <Field label={t('Ime inventarja')} name="inventory-name">
          <input
            id="inventory-name"
            required
            value={name}
            onChange={(e) => setName(e.target.value)}
          />
        </Field>
        <Field
          label={t('Fizični obseg')}
          name="inventory-scope"
          hint={t('Npr. nosilna konstrukcija objekta A; opredeli mejo brez dvojnega štetja.')}
        >
          <input
            id="inventory-scope"
            required
            value={scope}
            onChange={(e) => setScope(e.target.value)}
          />
        </Field>
        <Field label={t('Razlog')} name="inventory-reason">
          <input
            id="inventory-reason"
            required
            value={reason}
            onChange={(e) => setReason(e.target.value)}
          />
        </Field>
        <label className="check-label">
          <input
            type="checkbox"
            checked={ack}
            required
            onChange={(e) => setAck(e.target.checked)}
          />
          {t('Potrjujem, da se fizični obseg ne podvaja z drugimi aktivnimi inventarji.')}
        </label>
        <div className="full-width">
          <ErrorNotice error={create.error} />
          <Button disabled={!ack || create.isPending || project.status !== 'active'}>
            {t('Ustvari inventar')}
          </Button>
        </div>
      </form>
    </Panel>
  );
}
function RowEditor({
  row,
  onChange,
  onRemove,
}: {
  row: TemplateMaterialSchedule.Root;
  onChange(row: TemplateMaterialSchedule.Root): void;
  onRemove(): void;
}) {
  useLocale();
  const update = (key: keyof TemplateMaterialSchedule.Root, value: unknown) =>
    onChange({ ...row, [key]: value });
  return (
    <div className="form-grid row-editor">
      <Field
        label={t('Izvorna oznaka')}
        name="row-id"
        hint={t(
          'Enolična v tem inventarju; ponoven vnos iste oznake posodobi isto fizično postavko.',
        )}
      >
        <input
          id="row-id"
          required
          value={row.source_item_id}
          onChange={(e) => update('source_item_id', e.target.value)}
        />
      </Field>
      <Field label={t('Inventarna skupina')} name="row-category">
        <input
          id="row-category"
          required
          value={row.scope_category}
          onChange={(e) => update('scope_category', e.target.value)}
          placeholder={t('Npr. konstrukcija')}
        />
      </Field>
      <Field label={t('Opis postavke')} name="row-description">
        <input
          id="row-description"
          required
          value={row.description}
          onChange={(e) => update('description', e.target.value)}
        />
      </Field>
      <Field label={t('Stanje količine')} name="row-state">
        <select
          id="row-state"
          value={row.value_state}
          onChange={(e) =>
            onChange({
              ...row,
              value_state: e.target.value as 'known' | 'unknown',
              quantity: e.target.value === 'unknown' ? null : '',
              unit: e.target.value === 'unknown' ? null : 'kg',
            })
          }
        >
          <option value="known">{t('Znana količina')}</option>
          <option value="unknown">{t('Količina manjka')}</option>
        </select>
      </Field>
      {row.value_state === 'known' && (
        <>
          <Field
            label={t('Količina')}
            name="row-quantity"
            hint={t('Decimalna pika; ničla je dovoljen izrecen podatek.')}
          >
            <input
              id="row-quantity"
              inputMode="decimal"
              value={row.quantity ?? ''}
              onChange={(e) => update('quantity', e.target.value)}
            />
          </Field>
          <Field label={t('Enota')} name="row-unit">
            <select
              id="row-unit"
              value={row.unit ?? ''}
              onChange={(e) => update('unit', e.target.value)}
            >
              {['kg', 't', 'm', 'm2', 'm3', 'item'].map((u) => (
                <option key={u}>{u}</option>
              ))}
            </select>
          </Field>
        </>
      )}
      <Field label={t('Količinska osnova')} name="row-basis">
        <select
          id="row-basis"
          value={row.quantity_basis}
          onChange={(e) => update('quantity_basis', e.target.value)}
        >
          {Object.entries({
            net_installed: 'Neto vgrajeno',
            gross_element: 'Bruto element',
            delivered: 'Dostavljeno',
            purchased: 'Kupljeno',
            unknown: 'Neznano',
          }).map(([v, l]) => (
            <option key={v} value={v}>
              {t(l)}
            </option>
          ))}
        </select>
      </Field>
      <Field label={t('Dokaz / referenca vira')} name="row-evidence">
        <input
          id="row-evidence"
          value={row.evidence_ref}
          onChange={(e) => update('evidence_ref', e.target.value)}
          placeholder={t('Npr. popis PZI, postavka 3.4')}
        />
      </Field>
      <Field label={t('Izvorna oznaka proizvoda (neobvezno)')} name="row-product">
        <input
          id="row-product"
          value={row.product_ref ?? ''}
          onChange={(e) => update('product_ref', e.target.value || null)}
        />
      </Field>
      <Field label={t('Gostota kg/m³ (neobvezno)')} name="row-density">
        <input
          id="row-density"
          inputMode="decimal"
          value={row.density_kg_m3 ?? ''}
          onChange={(e) => update('density_kg_m3', e.target.value || null)}
        />
      </Field>
      <Field label={t('Debelina m (neobvezno)')} name="row-thickness">
        <input
          id="row-thickness"
          inputMode="decimal"
          value={row.thickness_m ?? ''}
          onChange={(e) => update('thickness_m', e.target.value || null)}
        />
      </Field>
      <div>
        <Button variant="quiet" onClick={onRemove}>
          {t('Odstrani lokalno postavko')}
        </Button>
      </div>
    </div>
  );
}
function PrepareQuantity({
  slot,
  rows,
}: {
  slot: Quantity.InventorySlot;
  rows?: readonly TemplateMaterialSchedule.Root[];
}) {
  useLocale();
  const { project, refresh } = useProject(),
    { api } = useApp(),
    navigate = useNavigate(),
    cache = useQueryClient(),
    intent = useIntentKey();
  const [file, setFile] = useState<File | null>(null),
    [mode, setMode] = useState<Quantity.PrepareOptions['import_mode']>(
      slot.current_inventory_revision_ref ? 'merge' : 'create_new',
    ),
    [reason, setReason] = useState(''),
    [requirementsId, setRequirementsId] = useState('');
  const support = useQuery({
    queryKey: ['support-context', project.project_id, project.content_hash],
    queryFn: async ({ signal }) =>
      (
        await api.call('getQuantitySupportContext', {
          path: { project_id: project.project_id },
          signal,
        })
      ).data,
  });
  const capability = useQuery({
    queryKey: ['qi-capabilities'],
    queryFn: async ({ signal }) =>
      (await api.call('getQuantityInventoryCapabilities', { signal })).data,
  });
  const prepare = useMutation({
    mutationFn: async () => {
      if (!capability.data || capability.data.state === 'planned')
        throw new Error('Količinski uvoz na strežniku še ni aktiviran.');
      const source = rows
        ? new File([materialCsv(rows)], 'rocni-popis.csv', { type: 'text/csv;charset=utf-8' })
        : file;
      if (!source || !source.size) throw new Error('Izberi CSV datoteko.');
      if (source.size > capability.data.max_upload_bytes)
        throw new Error(
          `Datoteka presega dovoljeno velikost ${capability.data.max_upload_bytes} bajtov.`,
        );
      if (rows && rows.length > capability.data.max_rows) throw new Error('Preveč postavk.');
      const freshSlot = (
        await api.call('getQuantityInventory', {
          path: { source_inventory_id: slot.source_inventory_id },
        })
      ).data;
      const context = (
        await api.call('getQuantitySupportContext', { path: { project_id: project.project_id } })
      ).data;
      if (
        freshSlot.slot_etag !== slot.slot_etag ||
        context.project_revision.content_hash !== project.content_hash
      )
        throw new ApiError(
          409,
          'INPUT_CONTEXT_CHANGED',
          'Inventar ali projekt se je spremenil. Osveži podatke in preglej spremembo pred novim predogledom.',
        );
      const selectedRequirement = support.data?.application_requirements_resource.payload.find(
        (r) => r.id === requirementsId,
      );
      if (!selectedRequirement) throw new Error('Izberi pregledani nabor aplikacijskih zahtev.');
      const options = await quantityPrepareOptions(source, freshSlot, context, mode, reason, {
        id: selectedRequirement.id,
        content_hash: selectedRequirement.content_hash,
      });
      const body = new FormData();
      body.set('file', source);
      body.set('options', new Blob([JSON.stringify(options)], { type: 'application/json' }));
      return (
        await api.call('prepareQuantityInventoryImport', {
          path: { project_id: project.project_id },
          body,
          ifMatch: freshSlot.slot_etag,
          idempotencyKey: intent.key(options),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      navigate(`../imports?job=${encodeURIComponent(operation.job_id)}`);
    },
  });
  return (
    <form
      className="import-form"
      onSubmit={(e) => {
        e.preventDefault();
        prepare.mutate();
      }}
    >
      {!rows && (
        <Field
          label={t('CSV datoteka')}
          name="quantity-file"
          hint={t('UTF-8, vejica, decimalna pika; material_schedule_csv_v1.')}
        >
          <input
            id="quantity-file"
            type="file"
            accept=".csv,text/csv"
            required
            onChange={(e) => setFile(e.target.files?.[0] ?? null)}
          />
        </Field>
      )}
      <Field
        label={t('Nabor aplikacijskih zahtev')}
        name={rows ? 'manual-requirements' : 'csv-requirements'}
      >
        <select
          id={rows ? 'manual-requirements' : 'csv-requirements'}
          required
          value={requirementsId}
          onChange={(e) => setRequirementsId(e.target.value)}
        >
          <option value="">{t('Izberi pregledani nabor zahtev')}</option>
          {support.data?.application_requirements_resource.payload.map((r) => (
            <option key={r.id} value={r.id}>
              {t('Izdaja ')}
              {r.version} · {r.requirements.map((q) => q.property_id).join(', ')}
            </option>
          ))}
        </select>
      </Field>
      <Field label={t('Način vključitve')} name={rows ? 'manual-mode' : 'csv-mode'}>
        <select
          id={rows ? 'manual-mode' : 'csv-mode'}
          value={mode}
          onChange={(e) => setMode(e.target.value as typeof mode)}
        >
          {Object.entries(modeLabels)
            .filter(([m]) =>
              slot.current_inventory_revision_ref ? m !== 'create_new' : m === 'create_new',
            )
            .map(([m, l]) => (
              <option key={m} value={m}>
                {t(l)}
              </option>
            ))}
        </select>
      </Field>
      <Notice tone={mode === 'replace' ? 'warning' : 'info'}>
        {mode === 'replace'
          ? t(
              'Izpuščene postavke bodo odstranjene iz nove aktivne revizije. Zgodovina ostane ohranjena.',
            )
          : mode === 'merge'
            ? t(
                'Izpuščene postavke ostanejo. Ista izvorna oznaka z novo količino zamenja prejšnjo vrednost.',
              )
            : t('Ustvari prvi popis izbranega fizičnega inventarja.')}
      </Notice>
      <Field label={t('Razlog vnosa')} name={rows ? 'manual-reason' : 'csv-reason'}>
        <input
          id={rows ? 'manual-reason' : 'csv-reason'}
          required
          value={reason}
          onChange={(e) => setReason(e.target.value)}
        />
      </Field>
      <ErrorNotice error={support.error ?? capability.error ?? prepare.error} />
      {prepare.error instanceof ApiError && prepare.error.status === 409 && (
        <Button
          type="button"
          variant="outline"
          onClick={() => {
            void refresh();
            void cache.invalidateQueries({ queryKey: ['inventory', slot.source_inventory_id] });
          }}
        >
          {t('Osveži in preglej inventar')}
        </Button>
      )}
      {capability.data?.state === 'planned' && (
        <Notice tone="warning">
          {t('Strežnik oglašuje načrtovano podporo. Uvoz je onemogočen.')}
        </Notice>
      )}
      <div className="button-row">
        <Button
          type="submit"
          disabled={
            prepare.isPending ||
            !capability.data ||
            capability.data.state === 'planned' ||
            project.status !== 'active'
          }
        >
          <Upload size={16} aria-hidden="true" />
          {prepare.isPending ? t('Pripravljam …') : t('Pripravi predogled')}
        </Button>
        {rows && (
          <Button
            type="button"
            variant="outline"
            onClick={() => {
              try {
                downloadBlob(
                  new Blob([materialCsv(rows)], { type: 'text/csv' }),
                  'rocni-popis.csv',
                );
              } catch (error) {
                window.alert(error instanceof Error ? error.message : 'Neveljaven vnos.');
              }
            }}
          >
            {t('Prenesi lokalni CSV')}
          </Button>
        )}
      </div>
    </form>
  );
}
export function Imports() {
  useLocale();
  const { project, refresh } = useProject(),
    { api } = useApp(),
    [search, setSearch] = useSearchParams(),
    cache = useQueryClient();
  const importId = search.get('import'),
    jobId = search.get('job');
  const list = useInfiniteQuery({
    queryKey: ['quantity-imports', project.project_id],
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ pageParam, signal }) =>
      (
        await api.call('listQuantityInventoryImports', {
          path: { project_id: project.project_id },
          query: { limit: 50, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data,
    getNextPageParam: (p) => p.next_cursor ?? undefined,
  });
  const resource = useQuery({
    queryKey: ['quantity-import', importId],
    enabled: !!importId,
    queryFn: async ({ signal }) =>
      (await api.call('getQuantityInventoryImport', { path: { id: importId! }, signal })).data,
    refetchInterval: (q) =>
      ['queued', 'preparing'].includes(q.state.data?.state ?? '') ? 2000 : false,
  });
  const preview = useQuery({
    queryKey: ['quantity-preview', importId],
    enabled: !!importId && ['ready', 'blocked', 'committed'].includes(resource.data?.state ?? ''),
    queryFn: async ({ signal }) =>
      (await api.call('getQuantityInventoryImportPreview', { path: { id: importId! }, signal }))
        .data,
  });
  const receiptId = resource.data?.receipt_ref?.id;
  const receipt = useQuery({
    queryKey: ['quantity-receipt', receiptId],
    enabled: !!receiptId,
    queryFn: async ({ signal }) =>
      (await api.call('getQuantityInventoryCommit', { path: { id: receiptId! }, signal })).data,
  });
  const [removedAck, setRemovedAck] = useState(false),
    [reason, setReason] = useState(''),
    intent = useIntentKey();
  const commit = useMutation({
    mutationFn: async () => {
      if (!preview.data) throw new Error('Predogled ni na voljo.');
      const body = quantityCommit(preview.data, reason);
      return (
        await api.call('commitQuantityInventoryImport', {
          path: { id: preview.data.import_id },
          body,
          ifMatch: preview.data.options.expected_inventory_slot_etag,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (result) => {
      intent.reset();
      cache.setQueryData(['quantity-receipt', result.id], result);
      void resource.refetch();
      void list.refetch();
      void refresh();
      void cache.invalidateQueries({ queryKey: ['inventories', project.project_id] });
      void cache.invalidateQueries({ queryKey: ['inventory'] });
    },
  });
  return (
    <>
      <PageTitle
        eyebrow="03 / Uvoz"
        title={t('Preglej vir pred vključitvijo')}
        icon={Upload}
        tone="blue"
        description={t(
          'Priprava → pregled → sprejem. Opravilo ne pomeni, da so podatki že objavljeni.',
        )}
        action={
          <Button variant="outline" asChild>
            <Link to="../inventory">{t('Dodaj CSV ali ročni popis')}</Link>
          </Button>
        }
      />
      {jobId && (
        <JobPanel
          jobId={jobId}
          onResult={(job) => {
            if (job.result?.resource_type === 'quantity_import_preview') {
              setSearch({ import: job.result.resource_id });
              void list.refetch();
            }
          }}
        />
      )}
      <ErrorNotice error={resource.error ?? preview.error ?? receipt.error} />
      {resource.isPending && importId && <Busy>{t('Nalagam uvoz …')}</Busy>}
      {resource.data && (
        <div className="inline-meta">
          <State value={resource.data.state} />
          <Hash value={resource.data.request_hash} />
        </div>
      )}
      {preview.data && (
        <Panel>
          <h2>{t('Predogled inventarja')}</h2>
          <p>
            {preview.data.candidate_inventory.entries.length}
            {t(' postavk v novi reviziji · veljavno do')}{' '}
            {new Date(preview.data.expires_at).toLocaleString(getLocale())}
          </p>
          <ImportIssues issues={preview.data.issues} />
          <DataTable
            data={preview.data.candidate_inventory.entries}
            columns={rowColumns}
            caption={t('Kandidatni popis pred sprejemom')}
          />
          {preview.data.removed_source_item_ids.length > 0 && (
            <Notice tone="warning">
              <p>
                {t('Odstranjene oznake: ')}
                {preview.data.removed_source_item_ids.join(', ')}
              </p>
              <label className="check-label">
                <input
                  type="checkbox"
                  checked={removedAck}
                  onChange={(e) => setRemovedAck(e.target.checked)}
                />
                {t('Pregledal sem odstranitev vseh navedenih postavk.')}
              </label>
            </Notice>
          )}
          {preview.data.dependency_diagnostics.map((d, i) => (
            <Notice key={i} tone={d.resolution === 'unresolved' ? 'warning' : 'info'}>
              {d.source_item_id}: {d.detail} · {d.resolution}
            </Notice>
          ))}
          {resource.data?.state !== 'committed' && !commit.isSuccess && (
            <form
              onSubmit={(e) => {
                e.preventDefault();
                commit.mutate();
              }}
            >
              <Field label={t('Razlog sprejema')} name="commit-reason">
                <input
                  id="commit-reason"
                  required
                  value={reason}
                  onChange={(e) => setReason(e.target.value)}
                />
              </Field>
              <ErrorNotice error={commit.error} />
              <Button
                disabled={
                  !preview.data.committable ||
                  Date.parse(preview.data.expires_at) <= Date.now() ||
                  commit.isPending ||
                  (preview.data.removed_source_item_ids.length > 0 && !removedAck) ||
                  project.status !== 'active'
                }
              >
                {t('Sprejmi uvoz')}
              </Button>
            </form>
          )}
          <JsonDetails value={preview.data.options} title={t('Pregledani vhodni pogoji')} />
        </Panel>
      )}
      {(receipt.data ?? commit.data) && (
        <Panel>
          <h2>{t('Uvoz je sprejet')}</h2>
          <p>
            {t(
              'Inventar in podatkovna zbirka sta objavljena. Obstoječi scenariji ohranijo svoje pine.',
            )}
          </p>
          <JsonDetails value={receipt.data ?? commit.data} title={t('Trajno potrdilo sprejema')} />
          <Button asChild>
            <Link to="../inventory">{t('Odpri sprejeti popis')}</Link>
          </Button>
        </Panel>
      )}
      <Panel className="flush">
        <div className="panel-padding">
          <h2>{t('Zgodovina količinskih uvozov')}</h2>
          <ErrorNotice
            error={list.error}
            retry={() => {
              void list.refetch();
            }}
          />
        </div>
        {list.isPending ? (
          <Busy />
        ) : (
          <DataTable
            caption={t('Zgodovina uvozov')}
            data={list.data?.pages.flatMap((p) => p.items) ?? []}
            columns={[
              {
                key: 'created',
                title: 'Pripravljen',
                value: (r) => r.created_at,
                render: (r) => (
                  <button
                    className="text-link"
                    onClick={() => {
                      setRemovedAck(false);
                      setReason('');
                      commit.reset();
                      setSearch({ import: r.id });
                    }}
                  >
                    {new Date(r.created_at).toLocaleString(getLocale())}
                  </button>
                ),
              },
              {
                key: 'state',
                title: 'Stanje',
                value: (r) => r.state,
                render: (r) => <State value={r.state} />,
              },
              {
                key: 'job',
                title: 'Opravilo',
                value: (r) => r.job_id,
                render: (r) => (
                  <button className="text-link" onClick={() => setSearch({ job: r.job_id })}>
                    {t('Odpri opravilo')}
                  </button>
                ),
              },
            ]}
            next={
              list.hasNextPage
                ? () => {
                    void list.fetchNextPage();
                  }
                : undefined
            }
            loadingMore={list.isFetchingNextPage}
          />
        )}
      </Panel>
      <Notice>
        {t('IFC in EPD imata ločen vhodni tok v pogledu ')}
        <Link to="../sources">{t('Viri in dokazila')}</Link>.
      </Notice>
    </>
  );
}
export function ImportIssues({ issues }: { issues: readonly Base.ImportIssue[] }) {
  useLocale();
  return (
    <>
      {issues.map((issue, i) => (
        <div
          className={`notice ${issue.severity === 'blocking' ? 'notice-error' : issue.severity === 'warning' ? 'notice-warning' : 'notice-info'}`}
          key={`${issue.code}-${i}`}
        >
          <strong>{issue.code}</strong>
          <p>{issue.detail}</p>
          <small>
            {issue.allowed_next_action} · {issue.path || '/'}
          </small>
        </div>
      ))}
    </>
  );
}
export function QuantityReview({
  entry,
  onClose,
}: {
  entry: Quantity.InventoryEntry;
  onClose(): void;
}) {
  useLocale();
  const { project, etag, profile, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient(),
    pages = useDatasetRecords(project, 'quantity'),
    evidencePages = useDatasetRecords(project, 'evidence'),
    prepared = usePreparedIntent<Base.ResourceWriteRequest>(),
    proposalIntent = usePreparedIntent<{
      subject: Base.QuantityObservation;
      body: Base.ResourceWriteRequest;
    }>();
  const [acceptedHash, setAcceptedHash] = useState(''),
    [reason, setReason] = useState('');
  const [overrideValue, setOverrideValue] = useState(''),
    [overrideQuote, setOverrideQuote] = useState(''),
    [overrideEvidence, setOverrideEvidence] = useState(''),
    [overrideReason, setOverrideReason] = useState('');
  const overrideIntent = usePreparedIntent<Base.ResourceWriteRequest>();
  const [context, setContext] = useState<{
    subject: Base.QuantityObservation;
    resource: QuantitySelectionRevision | null;
    etag: string;
  } | null>(null);
  const [proposal, setProposal] = useState<{
    subject: Base.QuantityObservation;
    resource: QuantitySelectionRevision;
  } | null>(null);
  const [selectionBase, setSelectionBase] = useState<{
    resource: QuantitySelectionRevision | null;
    etag: string;
  } | null>(null);
  const pinned = pages
    .flatMap((q) => (q.data?.kind === 'quantity' ? q.data.items : []))
    .find(
      (q) =>
        q.id === entry.quantity_observation_ref.id &&
        q.content_hash === entry.quantity_observation_ref.content_hash,
    );
  const evidence = evidencePages.flatMap((q) => (q.data?.kind === 'evidence' ? q.data.items : []));
  const current = useQuery({
    queryKey: ['resource-edit', project.project_id, 'quantity_selections'],
    queryFn: async ({ signal }) => {
      try {
        const result = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'quantity_selections' },
            signal,
          })
        ).data;
        return result.resource_type === 'quantity_selections' ? result : null;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  useEffect(() => {
    if (!context && pinned && !current.isPending && !current.error) {
      const selection = current.data?.payload.selections.find(
        (item) => item.material_use_id === entry.material_use_revision_ref.id,
      );
      const chosen = current.data?.payload.observations.find(
        (item) =>
          item.id === selection?.quantity_observation_id && item.subject_id === pinned.subject_id,
      );
      const initial = { subject: chosen ?? pinned, resource: current.data ?? null, etag };
      setContext(initial);
      setSelectionBase(initial);
    }
  }, [
    context,
    pinned,
    current.isPending,
    current.error,
    current.data,
    entry.material_use_revision_ref.id,
    etag,
  ]);
  const quantity = proposal?.subject ?? context?.subject;
  const createOverride = useMutation({
    mutationFn: async () => {
      if (!quantity || !selectionBase) throw new Error('Najprej naloži točno količino.');
      const source = evidence.find((e) => e.id === overrideEvidence);
      if (!source) throw new Error('Izberi dokazilo nove količine.');
      const command = await overrideIntent.prepare(
        {
          base: quantity.content_hash,
          source: source.content_hash,
          value: overrideValue,
          quote: overrideQuote,
          reason: overrideReason,
          etag: selectionBase.etag,
        },
        async () => {
          const candidate = await manualQuantityProposal(
            quantity,
            source,
            overrideValue,
            overrideQuote,
            overrideReason,
            session.subject,
            new Date().toISOString(),
          );
          return {
            resource_type: 'quantity_selections',
            previous_revision: selectionBase.resource ? ref(selectionBase.resource) : null,
            payload: {
              observations: [...(selectionBase.resource?.payload.observations ?? []), candidate],
              selections: selectionBase.resource?.payload.selections ?? [],
            },
            reason: overrideReason,
          };
        },
      );
      const result = await api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: 'quantity_selections' },
        body: command.value,
        ifMatch: selectionBase.etag,
        idempotencyKey: command.key,
      });
      if (
        result.data.resource_type !== 'quantity_selections' ||
        !confirmsResourceWrite(result.data, command.value)
      )
        throw new Error('Predlog količine ni potrjen.');
      const latest = await api.call('getProject', { path: { id: project.project_id } });
      return {
        resource: result.data,
        subject: result.data.payload.observations.at(-1)!,
        etag: latest.etag ?? latest.data.content_hash,
      };
    },
    onSuccess: async (next) => {
      overrideIntent.reset();
      setContext(next);
      setSelectionBase(next);
      setProposal(null);
      setAcceptedHash('');
      setReason('');
      cache.setQueryData(
        ['resource-edit', project.project_id, 'quantity_selections'],
        next.resource,
      );
      await refresh();
    },
  });
  async function prepareAccepted(reason: string): Promise<Base.QuantityObservation> {
    if (!context) throw new Error('Najprej naloži točno količinsko revizijo in trenutno izbiro.');
    if (context.subject.status.review === 'accepted') return context.subject;
    let persisted = proposal;
    if (!persisted) {
      const command = await proposalIntent.prepare(
        {
          quantity: context.subject.content_hash,
          reason,
          previous: context.resource?.content_hash,
          etag: context.etag,
        },
        async () => {
          const timestamp = new Date().toISOString();
          const subject = await acceptedObservation(
            'QuantityObservation',
            context.subject,
            session.subject,
            timestamp,
          );
          return {
            subject,
            body: await quantityReviewProposal(
              context.subject,
              subject,
              context.resource,
              reason,
              session.subject,
              timestamp,
            ),
          };
        },
      );
      const result = await api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: 'quantity_selections' },
        body: command.value.body,
        ifMatch: context.etag,
        idempotencyKey: command.key,
      });
      if (
        result.data.resource_type !== 'quantity_selections' ||
        !confirmsProposal(result.data, command.value.subject, command.value.body)
      )
        throw new Error('Strežnik ni potrdil predlagane točne revizije količine.');
      persisted = { subject: command.value.subject, resource: result.data };
      setProposal(persisted);
      cache.setQueryData(['resource-edit', project.project_id, 'quantity_selections'], result.data);
    }
    const latest = await api.call('getProject', { path: { id: project.project_id } });
    if (
      latest.data.project_id !== project.project_id ||
      latest.data.workspace_id !== project.workspace_id
    )
      throw new Error('Vrnjeni projekt se ne ujema s pregledovano količino.');
    setSelectionBase({
      resource: persisted.resource,
      etag: latest.etag ?? latest.data.content_hash,
    });
    await refresh();
    return persisted.subject;
  }
  const save = useMutation({
    mutationFn: async () => {
      if (
        !quantity ||
        quantity.status.review !== 'accepted' ||
        acceptedHash !== quantity.content_hash ||
        !selectionBase
      )
        throw new Error('Najprej izrecno preglej točno količinsko revizijo.');
      const command = await prepared.prepare(
        {
          quantity: quantity.content_hash,
          reason,
          previous: selectionBase.resource?.content_hash,
          etag: selectionBase.etag,
        },
        async () => {
          const selection = await hashRecord({
            id: crypto.randomUUID(),
            workspace_id: project.workspace_id,
            created_at: new Date().toISOString(),
            created_by: session.subject,
            material_use_id: entry.material_use_revision_ref.id,
            quantity_observation_id: quantity.id,
            manual_override: quantity.method === 'manual_override',
            reason,
          });
          return {
            resource_type: 'quantity_selections',
            previous_revision: selectionBase.resource ? ref(selectionBase.resource) : null,
            payload: {
              observations: selectionBase.resource?.payload.observations ?? [],
              selections: [
                ...(selectionBase.resource?.payload.selections.filter(
                  (s) => s.material_use_id !== entry.material_use_revision_ref.id,
                ) ?? []),
                selection,
              ],
            },
            reason,
          };
        },
      );
      const result = await api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: 'quantity_selections' },
        body: command.value,
        ifMatch: selectionBase.etag,
        idempotencyKey: command.key,
      });
      if (!confirmsResourceWrite(result.data, command.value))
        throw new Error('Strežnik ni potrdil zahtevane točne izbire količine.');
      return result;
    },
    onSuccess: () => {
      prepared.reset();
      void current.refetch();
      void refresh();
    },
  });
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>
            {t('Pregled količine ')}
            {entry.source_item_id}
          </h2>
          <p>{entry.source_row.description}</p>
        </div>
        <Button variant="quiet" onClick={onClose}>
          {t('Zapri pregled')}
        </Button>
      </div>
      <ErrorNotice
        error={
          pages.find((q) => q.error)?.error ??
          evidencePages.find((q) => q.error)?.error ??
          current.error
        }
      />
      {quantity && context ? (
        <>
          <Field label={t('Pregledovano količinsko opazovanje')} name="quantity-observation-choice">
            <select
              id="quantity-observation-choice"
              value={context.subject.id}
              onChange={(e) => {
                const chosen = [
                  context.subject,
                  ...(current.data?.payload.observations ?? []),
                ].find((q) => q.id === e.target.value);
                if (chosen) {
                  const next = { subject: chosen, resource: current.data ?? null, etag };
                  setContext(next);
                  setSelectionBase(next);
                  setProposal(null);
                  setAcceptedHash('');
                  setReason('');
                }
              }}
            >
              {[
                ...new Map(
                  [
                    context.subject,
                    ...(current.data?.payload.observations.filter(
                      (q) => q.subject_id === context.subject.subject_id,
                    ) ?? []),
                  ].map((q) => [q.id, q]),
                ).values(),
              ].map((q) => (
                <option key={q.id} value={q.id}>
                  {q.raw_value} {q.raw_unit} · {q.status.review} · {q.id.slice(0, 8)}
                </option>
              ))}
            </select>
          </Field>
          <div className="result-card">
            <p>{t('Izvorna / interpretirana količina')}</p>
            <strong>
              {quantity.raw_value} {quantity.raw_unit}
            </strong>
            <span>
              {quantity.value_state === 'known'
                ? `${quantity.value} ${quantity.unit?.unit_id} · ${quantity.net_gross}`
                : t('Količina ni nedvoumno določena.')}
            </span>
          </div>
          {quantity.evidence_ids.map((id) => (
            <blockquote key={id}>
              {evidence.find((e) => e.id === id)?.source_text ?? t('Dokazilo še ni razrešeno.')}
            </blockquote>
          ))}
          {evidencePages.some((query) => query.data?.next_cursor) && (
            <Button
              variant="outline"
              disabled={evidencePages.some((query) => query.isLoadingMore)}
              onClick={() => {
                void Promise.allSettled(evidencePages.map((query) => query.loadNext()));
              }}
            >
              {t('Naloži naslednja dokazila za pregled')}
            </Button>
          )}
          <SubjectReview
            key={context.subject.id}
            subject={context.subject}
            type="quantity_observation"
            scope="quantity_value"
            fields={['/value', '/unit', '/measurement_basis', '/net_gross']}
            dependencies={{
              definition: 'QuantityObservation',
              records: [
                ...evidence.map((record) => ({ definition: 'Evidence' as const, record })),
                ...(profile
                  ? [{ definition: 'MethodologyProfileRevision' as const, record: profile }]
                  : []),
              ],
              artifacts: [],
            }}
            prepareAccepted={prepareAccepted}
            onReviewed={(review) =>
              setAcceptedHash(review.decision === 'accepted' ? review.subject_content_hash : '')
            }
          />
          <hr />
          <Field name="quantity-selection-reason" label={t('Razlog izbire za račun')}>
            <input
              id="quantity-selection-reason"
              value={reason}
              onChange={(e) => setReason(e.target.value)}
            />
          </Field>
          <ErrorNotice error={save.error} />
          <Button
            disabled={
              acceptedHash !== quantity.content_hash ||
              quantity.status.review !== 'accepted' ||
              quantity.value_state !== 'known' ||
              !reason ||
              save.isPending ||
              save.isSuccess ||
              !selectionBase ||
              project.status !== 'active'
            }
            onClick={() => save.mutate()}
          >
            {t('Izberi pregledano količino za račun')}
          </Button>
          {save.isSuccess && (
            <p role="status">
              {t(
                'Izbira je shranjena v novi reviziji. Scenarij jo prevzame z izrecnim pripenjanjem vhodov.',
              )}
            </p>
          )}
          <JsonDetails value={quantity} title={t('Preberi vezano opazovanje količine')} />
          <details>
            <summary>{t('Dodaj količinski scenarij iz dokazila')}</summary>
            <p>
              {t(
                'Izvirna količina ostane shranjena. Nov predlog zahteva lasten pregled in izrecno izbiro za račun. Nato znova preglej povezavo materiala, ker se njene količinske odvisnosti spremenijo. Količinski scenarij sam ne potrdi tehnične ustreznosti rešitve.',
              )}
            </p>
            <Field label={t('Nova scenarijska količina')} name="quantity-override-value">
              <input
                id="quantity-override-value"
                value={overrideValue}
                onChange={(e) => setOverrideValue(e.target.value)}
                maxLength={48}
              />
            </Field>
            <Field label={t('Dokazilo nove količine')} name="quantity-override-evidence">
              <select
                id="quantity-override-evidence"
                value={overrideEvidence}
                onChange={(e) => setOverrideEvidence(e.target.value)}
              >
                <option value="">{t('Izberi izvirno dokazilo')}</option>
                {evidence.map((e) => (
                  <option key={e.id} value={e.id}>
                    {e.supported_claim}
                  </option>
                ))}
              </select>
            </Field>
            <Field label={t('Točen navedek nove količine in enote')} name="quantity-override-quote">
              <input
                id="quantity-override-quote"
                value={overrideQuote}
                onChange={(e) => setOverrideQuote(e.target.value)}
                maxLength={1000}
              />
            </Field>
            <Field label={t('Utemeljitev količinskega scenarija')} name="quantity-override-reason">
              <input
                id="quantity-override-reason"
                value={overrideReason}
                onChange={(e) => setOverrideReason(e.target.value)}
                maxLength={1000}
              />
            </Field>
            <ErrorNotice error={createOverride.error} />
            <Button
              disabled={
                createOverride.isPending ||
                !overrideValue ||
                !overrideEvidence ||
                overrideQuote.trim().length < 24 ||
                overrideReason.trim().length < 24
              }
              onClick={() => createOverride.mutate()}
            >
              {t('Pripravi količinski predlog')}
            </Button>
          </details>
        </>
      ) : (
        <>
          {pages.some((query) => query.isPending) || current.isPending ? (
            <Busy>{t('Razrešujem točno pripeto količino …')}</Busy>
          ) : (
            <Notice tone="warning">
              {t(
                'Točna pripeta količinska revizija še ni razrešena. Pregled ostane onemogočen; naloži preostale strani ali preveri pripeto izvorno zbirko.',
              )}
            </Notice>
          )}
          {pages.some((q) => q.data?.next_cursor) && (
            <Button
              variant="outline"
              onClick={() => {
                void Promise.allSettled(pages.map((q) => q.loadNext()));
              }}
            >
              {t('Naloži naslednje količine')}
            </Button>
          )}
        </>
      )}
    </Panel>
  );
}
