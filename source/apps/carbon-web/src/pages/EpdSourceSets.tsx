import { t, useLocale } from '../i18n';
import { useState } from 'react';
import { useSearchParams } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, EpdSetRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/errors';
import { useDatasetRecords } from '../data';
import { DataTable } from '../components/DataTable';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  State,
  stateLabels,
  usePreparedIntent,
} from '../components/ui';
import { downloadBlob } from '../domain/canonical';
import { ref } from '../domain/inventory';
import {
  buildRepresentation,
  cellStates,
  declarationIdentity,
  epdSourceLimit,
  initialCellDecisions,
  observationText,
  observationToken,
  programmeStates,
  programmeStatusInput,
  reviewSourceSetInput,
  samePin,
  sourceFormats,
  sourceSetInput,
  verifyEpdPool,
  verifyProgrammeRecorded,
  verifySourceSetCreated,
  verifySourceSetDetails,
  verifySourceSetPool,
  verifySourceSetReviewed,
} from '../domain/epdSourceSets';
import type {
  CellDraft,
  EpdSourcePool,
  ProgrammeDraft,
  RepresentationDraft,
} from '../domain/epdSourceSets';

type Props = {
  artifacts: readonly Base.DatasetArtifactRef[];
  evidence: readonly Base.Evidence[];
  openEvidence(id: string): void;
  openImpact(impact: Base.ImpactObservation): void;
};

function useEpdPool(project: Base.Project) {
  const { api } = useApp();
  const products = useDatasetRecords(project, 'product'),
    declarations = useDatasetRecords(project, 'declaration'),
    impacts = useDatasetRecords(project, 'impact'),
    evidence = useDatasetRecords(project, 'evidence');
  const catalog = useQuery({
    queryKey: ['catalog', project.project_id],
    queryFn: async ({ signal }) => {
      try {
        const r = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            signal,
          })
        ).data;
        return r.resource_type === 'manual_catalog' ? r : null;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  const all = [...products, ...declarations, ...impacts, ...evidence];
  return {
    pending: catalog.isPending || all.some((p) => p.isPending),
    error: catalog.error ?? all.find((p) => p.error)?.error,
    hasMore: all.some((p) => p.data?.next_cursor),
    more: () => Promise.allSettled(all.map((p) => p.loadNext())),
    async pin(): Promise<EpdSourcePool> {
      if (
        catalog.isPending ||
        catalog.error ||
        all.some((p) => p.isPending || p.error || p.data?.next_cursor)
      )
        throw new Error(
          'Najprej naloži vse pripete proizvode, deklaracije, opazovanja in dokazila.',
        );
      return verifyEpdPool(project, {
        products: [
          ...products.flatMap((p) => (p.data?.kind === 'product' ? p.data.items : [])),
          ...(catalog.data?.payload.products ?? []),
        ],
        declarations: [
          ...declarations.flatMap((p) => (p.data?.kind === 'declaration' ? p.data.items : [])),
          ...(catalog.data?.payload.declarations ?? []),
        ],
        impacts: [
          ...impacts.flatMap((p) => (p.data?.kind === 'impact' ? p.data.items : [])),
          ...(catalog.data?.payload.impacts ?? []),
        ],
        evidence: [
          ...evidence.flatMap((p) => (p.data?.kind === 'evidence' ? p.data.items : [])),
          ...(catalog.data?.payload.evidence ?? []),
        ],
      });
    },
  };
}

export function EpdSourceSets(props: Props) {
  useLocale();
  const { project } = useProject(),
    { api } = useApp(),
    cache = useQueryClient();
  const [search, setSearch] = useSearchParams(),
    selectedId = search.get('epd_source_set');
  const [editing, setEditing] = useState<{ previous: EpdSetRt.SourceSetDetails | null } | null>(
    null,
  );
  const key = ['epd-source-sets', project.project_id];
  const sets = useQuery({
    queryKey: key,
    queryFn: async ({ signal }) => {
      const page = (
        await api.call('listEpdSourceSets', {
          path: { project_id: project.project_id },
          query: { limit: 20 },
          signal,
        })
      ).data;
      await Promise.all(page.items.map((d) => verifySourceSetDetails(d, project)));
      return page;
    },
  });
  const more = useMutation({
    mutationFn: async () => {
      if (!sets.data?.next_cursor) throw new Error('Ni naslednje strani.');
      const page = (
        await api.call('listEpdSourceSets', {
          path: { project_id: project.project_id },
          query: { limit: 20, cursor: sets.data.next_cursor },
        })
      ).data;
      await Promise.all(page.items.map((d) => verifySourceSetDetails(d, project)));
      return page;
    },
    onSuccess: (page) =>
      cache.setQueryData<EpdSetRt.SourceSetPage>(key, (old) => ({
        ...page,
        items: [...(old?.items ?? []), ...page.items],
      })),
  });
  const selected = useQuery({
    queryKey: ['epd-source-set', project.project_id, selectedId],
    enabled: !!selectedId,
    queryFn: async ({ signal }) => {
      const details = (
        await api.call('getEpdSourceSet', { path: { source_set_id: selectedId! }, signal })
      ).data;
      await verifySourceSetDetails(details, project);
      return details;
    },
  });
  function show(details: EpdSetRt.SourceSetDetails) {
    cache.setQueryData(['epd-source-set', project.project_id, details.source_set.id], details);
    setSearch((old) => {
      const next = new URLSearchParams(old);
      next.set('epd_source_set', details.source_set.id);
      return next;
    });
    void cache.invalidateQueries({ queryKey: key });
  }
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t('Uskladi več virov istega EPD')}</h2>
          <p>
            {t(
              'Primerjaj izvirne navedbe, izrecno razreši vsako celico in ločeno preveri stanje pri programu.',
            )}
          </p>
        </div>
        <Button
          variant="outline"
          disabled={!!editing || project.status !== 'active'}
          onClick={() => setEditing({ previous: null })}
        >
          {t('Poveži vire istega EPD')}
        </Button>
      </div>
      <Notice>
        {t(
          'Različna natančnost PDF in XML se ohrani. Ne izbere se nižja vrednost ali prednostna oblika. Izbira vira ne sprejme numeričnega faktorja.',
        )}
      </Notice>
      <ErrorNotice
        error={sets.error ?? more.error ?? selected.error}
        retry={() => {
          void sets.refetch();
          if (selectedId) void selected.refetch();
        }}
      />
      {sets.isPending && <Busy />}
      {sets.data && (
        <DataTable
          caption={t('Povezave virov EPD')}
          minTableWidth={640}
          data={sets.data.items}
          next={sets.data.next_cursor ? () => more.mutate() : undefined}
          loadingMore={more.isPending}
          columns={[
            {
              key: 'document',
              title: 'Dokument in različica',
              value: (d) =>
                `${d.source_set.identity.program_document_id} · ${d.source_set.identity.version}`,
              render: (d) => (
                <Button variant="quiet" onClick={() => show(d)}>
                  {d.source_set.identity.program_document_id} · {d.source_set.identity.version}
                </Button>
              ),
            },
            {
              key: 'sources',
              title: 'Izvirniki',
              value: (d) => d.source_set.representations.length,
            },
            {
              key: 'conflicts',
              title: 'Različne navedbe',
              value: (d) => d.source_set.cells.filter((c) => c.state === 'conflict').length,
            },
            {
              key: 'programme',
              title: 'Program',
              value: (d) =>
                d.programme_status
                  ? programmeStates[d.programme_status.status]
                  : 'Neznano; še ni preverjeno',
            },
          ]}
        />
      )}
      {editing && (
        <SourceSetEditor
          {...props}
          previous={editing.previous}
          close={() => setEditing(null)}
          saved={(d) => {
            setEditing(null);
            show(d);
          }}
        />
      )}
      {selected.isFetching && <Busy>{t('Preverjam točno povezavo EPD …')}</Busy>}
      {selected.data && (
        <SourceSetDetails
          key={selected.data.source_set.id}
          {...props}
          details={selected.data}
          saved={show}
          refresh={() => selected.refetch()}
          replace={() => setEditing({ previous: structuredClone(selected.data!) })}
        />
      )}
    </Panel>
  );
}

function SourceSetEditor({
  artifacts,
  previous,
  close,
  saved,
}: Props & {
  previous: EpdSetRt.SourceSetDetails | null;
  close(): void;
  saved(details: EpdSetRt.SourceSetDetails): void;
}) {
  useLocale();
  const parent = useProject(),
    { api } = useApp(),
    prepared = usePreparedIntent<EpdSetRt.SourceSetInput>();
  const [project] = useState(() => structuredClone(parent.project)),
    [etag] = useState(parent.etag),
    [prior] = useState(() => structuredClone(previous));
  const sources = useEpdPool(project),
    [pool, setPool] = useState<EpdSourcePool | null>(null);
  const [identity, setIdentity] = useState<EpdSetRt.DeclarationIdentity>(() =>
    previous
      ? structuredClone(previous.source_set.identity)
      : { program_operator_namespace: '', program_document_id: '', version: '' },
  );
  const [representations, setRepresentations] = useState<EpdSetRt.Representation[]>([]),
    [reason, setReason] = useState('');
  const [draft, setDraft] = useState<RepresentationDraft>({
    format: '',
    declarationId: '',
    identityEvidenceIds: [],
    claims: [],
  });
  const [artifact, setArtifact] = useState(''),
    [productId, setProduct] = useState(''),
    [impactId, setImpact] = useState(''),
    [claimError, setClaimError] = useState<unknown>();
  const pin = useMutation({ mutationFn: () => sources.pin(), onSuccess: setPool });
  const originals = pool
    ? [
        ...new Map(
          [
            ...artifacts.map((a) => ({
              id: a.artifact_id,
              hash: a.content_hash,
              label: `${a.media_type} · ${a.artifact_id.slice(0, 8)}`,
              media: a.media_type,
            })),
            ...pool.evidence.map((e) => ({
              id: e.source_document_id,
              hash: e.source_content_hash,
              label: `${e.supported_claim} · ${e.source_document_id.slice(0, 8)}`,
              media: '',
            })),
          ].map((a) => [`${a.id}:${a.hash}`, a]),
        ).values(),
      ]
    : [];
  const selectedSource = originals.find((a) => `${a.id}:${a.hash}` === artifact),
    declaration = pool?.declarations.find((d) => d.id === draft.declarationId);
  const ownEvidence =
    pool?.evidence.filter(
      (e) =>
        e.source_document_id === selectedSource?.id &&
        e.source_content_hash === selectedSource.hash &&
        declaration?.evidence_ids.includes(e.id),
    ) ?? [];
  const products =
    pool?.products.filter((p) => p.declaration_revision_ids.includes(draft.declarationId)) ?? [];
  const product = products.find((p) => p.id === productId);
  const impacts =
    pool?.impacts.filter(
      (i) =>
        i.declaration_revision_id === draft.declarationId &&
        i.product_variant_id === product?.product_variant_id,
    ) ?? [];
  const add = useMutation({
    mutationFn: async () => {
      if (!pool || !selectedSource) throw new Error('Izberi dejanski izvirnik in pripete zapise.');
      const blob = await api.artifact(selectedSource.id, selectedSource.hash, {
        maxBytes: epdSourceLimit,
      });
      const media = blob.type.split(';')[0].trim().toLowerCase();
      if (selectedSource.media && selectedSource.media.toLowerCase() !== media)
        throw new Error('Dejanski izvirnik nima pripete medijske vrste.');
      const representation = buildRepresentation(
        identity,
        draft,
        {
          artifact_id: selectedSource.id,
          content_hash: selectedSource.hash,
          byte_length: blob.size,
          media_type: media,
        },
        pool,
      );
      if (
        representations.some(
          (r) =>
            samePin(r.declaration_ref, representation.declaration_ref) &&
            r.source.artifact_id === representation.source.artifact_id,
        )
      )
        throw new Error('Ta deklaracija iz istega izvirnika je že pripeta.');
      return representation;
    },
    onSuccess: (r) => {
      setRepresentations((old) => [...old, r]);
      setDraft({ format: '', declarationId: '', identityEvidenceIds: [], claims: [] });
      setArtifact('');
      setProduct('');
      setImpact('');
    },
  });
  const save = useMutation({
    mutationFn: async () => {
      const command = await prepared.prepare(
        { identity, representations, reason, etag, previous: prior?.source_set.content_hash },
        async () => sourceSetInput(identity, representations, reason, prior),
      );
      const details = (
        await api.call('createEpdSourceSet', {
          path: { project_id: project.project_id },
          body: command.value,
          ifMatch: etag,
          idempotencyKey: command.key,
        })
      ).data;
      await verifySourceSetCreated(command.value, details, project);
      return details;
    },
    onSuccess: async (d) => {
      saved(d);
      await parent.refresh();
    },
  });
  return (
    <section className="workflow" aria-label={t('Povezovanje izvirnikov EPD')}>
      <h3>{t('1. Pripni točne zapise in identiteto')}</h3>
      <p>
        {t('Projekt ')}
        <Hash value={project.content_hash} /> ·{' '}
        {prior
          ? t('nova izdaja izrecno izbrane povezave')
          : t('nova identiteta; brez samodejnega dedupliciranja')}
      </p>
      <ErrorNotice error={sources.error ?? pin.error} />
      {sources.pending && <Busy />}
      {sources.hasMore && (
        <Button
          variant="outline"
          onClick={() => {
            void sources.more();
          }}
        >
          {t('Naloži naslednje zapise EPD')}
        </Button>
      )}
      {!pool && (
        <Button
          disabled={sources.pending || sources.hasMore || !!sources.error || pin.isPending}
          onClick={() => pin.mutate()}
        >
          {t('Pripni naložene revizije EPD')}
        </Button>
      )}
      {pool && (
        <>
          <Notice>
            {t(
              'Uvoženi kandidati se lahko primerjajo. Za nov numerični račun so še vedno potrebni izrecno prevzeta revizija, ločen pregled faktorja, sprejeta razrešitev in dokazano veljavno stanje programa.',
            )}
          </Notice>
          <div className="form-grid">
            <Field label={t('Imenski prostor programa')} name="epd-set-operator">
              <input
                id="epd-set-operator"
                value={identity.program_operator_namespace}
                readOnly={!!prior || !!representations.length}
                onChange={(e) =>
                  setIdentity({ ...identity, program_operator_namespace: e.target.value })
                }
              />
            </Field>
            <Field label={t('Identifikator dokumenta EPD')} name="epd-set-document">
              <input
                id="epd-set-document"
                value={identity.program_document_id}
                readOnly={!!prior || !!representations.length}
                onChange={(e) => setIdentity({ ...identity, program_document_id: e.target.value })}
              />
            </Field>
            <Field label={t('Različica dokumenta EPD')} name="epd-set-version">
              <input
                id="epd-set-version"
                value={identity.version}
                readOnly={!!prior || !!representations.length}
                onChange={(e) => setIdentity({ ...identity, version: e.target.value })}
              />
            </Field>
          </div>
          <h3>{t('2. Dodaj posamezni izvirnik in njegove navedbe')}</h3>
          <div className="form-grid">
            <Field label={t('Izvirnik predstavitve')} name="epd-set-source">
              <select
                id="epd-set-source"
                value={artifact}
                onChange={(e) => {
                  setArtifact(e.target.value);
                  setDraft({ ...draft, identityEvidenceIds: [] });
                }}
              >
                <option value="">{t('Izberi dejanski vir')}</option>
                {originals.map((a) => (
                  <option key={`${a.id}:${a.hash}`} value={`${a.id}:${a.hash}`}>
                    {t(a.label)} · {a.hash.slice(0, 12)}
                  </option>
                ))}
              </select>
            </Field>
            <Field label={t('Oblika predstavitve')} name="epd-set-format">
              <select
                id="epd-set-format"
                value={draft.format}
                onChange={(e) =>
                  setDraft({ ...draft, format: e.target.value as RepresentationDraft['format'] })
                }
              >
                <option value="">{t('Izberi obliko')}</option>
                {Object.entries(sourceFormats).map(([k, v]) => (
                  <option key={k} value={k}>
                    {v}
                  </option>
                ))}
              </select>
            </Field>
            <Field label={t('Točna deklaracija')} name="epd-set-declaration">
              <select
                id="epd-set-declaration"
                value={draft.declarationId}
                onChange={(e) => {
                  setDraft({
                    ...draft,
                    declarationId: e.target.value,
                    identityEvidenceIds: [],
                    claims: [],
                  });
                  setProduct('');
                  setImpact('');
                }}
              >
                <option value="">{t('Izberi revizijo deklaracije')}</option>
                {pool.declarations.map((d) => (
                  <option key={d.id} value={d.id}>
                    {d.program_document_id} · {d.version} · {d.id.slice(0, 8)}
                  </option>
                ))}
              </select>
            </Field>
          </div>
          {declaration && (
            <>
              <p>
                {declaration.program_operator_namespace} · {declaration.program_document_id} ·{' '}
                {declaration.version}
              </p>
              {!prior && !representations.length && (
                <Button
                  variant="outline"
                  onClick={() => setIdentity(declarationIdentity(declaration))}
                >
                  {t('Uporabi identiteto izbrane deklaracije')}
                </Button>
              )}
            </>
          )}
          <Field
            label={t('Dokazila identitete iz tega izvirnika')}
            name="epd-set-identity-evidence"
          >
            <select
              multiple
              id="epd-set-identity-evidence"
              value={[...draft.identityEvidenceIds]}
              onChange={(e) =>
                setDraft({
                  ...draft,
                  identityEvidenceIds: [...e.target.selectedOptions].map((o) => o.value),
                })
              }
            >
              {ownEvidence.map((e) => (
                <option key={e.id} value={e.id}>
                  {e.supported_claim} · {e.id.slice(0, 8)}
                </option>
              ))}
            </select>
          </Field>
          <div className="form-grid">
            <Field label={t('Proizvod predstavitve')} name="epd-set-product">
              <select
                id="epd-set-product"
                value={productId}
                onChange={(e) => {
                  setProduct(e.target.value);
                  setImpact('');
                }}
              >
                <option value="">{t('Izberi točen proizvod')}</option>
                {products.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.name} · {p.product_variant_id.slice(0, 8)}
                    {t(' · obrat')} {p.plant_id ?? t('ni naveden')}
                  </option>
                ))}
              </select>
            </Field>
            <Field label={t('Izvirna vrednost predstavitve')} name="epd-set-impact">
              <select
                id="epd-set-impact"
                value={impactId}
                onChange={(e) => setImpact(e.target.value)}
              >
                <option value="">{t('Izberi točno opazovanje')}</option>
                {impacts.map((i) => (
                  <option key={i.id} value={i.id}>
                    {i.indicator_id} · {i.covered_module_ids.join(', ')} · {i.declaration_state} ·{' '}
                    {i.value ?? t('brez številke')} ·{' '}
                    {t(stateLabels[i.status.review] ?? i.status.review)} · {i.id.slice(0, 8)}
                  </option>
                ))}
              </select>
            </Field>
          </div>
          <ErrorNotice error={claimError} />
          <Button
            variant="outline"
            onClick={() => {
              if (
                !productId ||
                !impactId ||
                draft.claims.some((c) => c.productId === productId && c.impactId === impactId)
              ) {
                setClaimError(new Error('Izberi nov točen par proizvoda in opazovanja.'));
                return;
              }
              setDraft({ ...draft, claims: [...draft.claims, { productId, impactId }] });
              setClaimError(undefined);
            }}
          >
            {t('Pripni proizvod in opazovanje')}
          </Button>
          {draft.claims.map((c, i) => (
            <p key={`${c.productId}:${c.impactId}`}>
              {pool.products.find((p) => p.id === c.productId)?.name} ·{' '}
              {pool.impacts.find((p) => p.id === c.impactId)?.raw_value ||
                pool.impacts.find((p) => p.id === c.impactId)?.value ||
                t('brez numerične vrednosti')}{' '}
              <Button
                variant="quiet"
                onClick={() =>
                  setDraft({ ...draft, claims: draft.claims.filter((_, n) => n !== i) })
                }
              >
                {t('Odstrani navedbo ')}
                {i + 1}
              </Button>
            </p>
          ))}
          <ErrorNotice error={add.error} />
          <Button
            variant="outline"
            disabled={add.isPending || representations.length >= 16}
            onClick={() => add.mutate()}
          >
            {t('Preveri bajte in dodaj izvirnik')}
          </Button>
          <DataTable
            caption={t('Izrecno pripeti izvirniki EPD')}
            minTableWidth={640}
            data={representations}
            columns={[
              { key: 'format', title: 'Oblika', value: (r) => sourceFormats[r.format] },
              { key: 'source', title: 'Izvirnik SHA-256', value: (r) => r.source.content_hash },
              { key: 'claims', title: 'Navedbe', value: (r) => r.claims.length },
              {
                key: 'remove',
                title: 'Uredi',
                value: (r) => r.source.artifact_id,
                render: (r) => (
                  <Button
                    variant="quiet"
                    onClick={() => setRepresentations((old) => old.filter((v) => v !== r))}
                  >
                    {t('Odstrani izvirnik')}
                  </Button>
                ),
              },
            ]}
          />
          <Field label={t('Razlog povezave izvirnikov')} name="epd-set-reason">
            <textarea
              id="epd-set-reason"
              value={reason}
              onChange={(e) => setReason(e.target.value)}
            />
          </Field>
          <ErrorNotice error={save.error} />
          {save.error instanceof ApiError && [409, 412].includes(save.error.status) && (
            <>
              <Notice tone="warning">
                {t(
                  'Razlog, telo in stari Projekt ostanejo pripeti isti nameri. Za novo stanje izrecno zapri in odpri novo namero.',
                )}
              </Notice>
              <Button
                variant="outline"
                onClick={() => {
                  void parent.refresh().then(close);
                }}
              >
                {t('Osveži projekt za novo povezavo EPD')}
              </Button>
            </>
          )}
          <Button
            disabled={!representations.length || !reason.trim() || add.isPending || save.isPending}
            onClick={() => save.mutate()}
          >
            {t('Shrani povezavo za ločen pregled')}
          </Button>
        </>
      )}
      <Button variant="quiet" onClick={close}>
        {t('Zapri povezovanje EPD')}
      </Button>
    </section>
  );
}

function SourceSetDetails({
  details,
  saved,
  refresh,
  replace,
  openEvidence,
  openImpact,
}: Props & {
  details: EpdSetRt.SourceSetDetails;
  saved(d: EpdSetRt.SourceSetDetails): void;
  refresh(): unknown;
  replace(): void;
}) {
  useLocale();
  const { api } = useApp(),
    [reviewing, setReviewing] = useState(false),
    [programme, setProgramme] = useState(false);
  const set = details.source_set,
    current = samePin(ref(set), details.current_source_set_ref);
  const download = useMutation({
    mutationFn: async (index: number) => {
      const r = set.representations[index],
        blob = await api.artifact(r.source.artifact_id, r.source.content_hash, {
          maxBytes: epdSourceLimit,
        });
      if (
        blob.size !== r.source.byte_length ||
        blob.type.split(';')[0].trim().toLowerCase() !== r.source.media_type.toLowerCase()
      )
        throw new Error('Izvirnik ne ustreza pripetim bajtom in medijski vrsti.');
      downloadBlob(
        blob,
        `epd-${set.identity.program_document_id.replace(/[^a-z0-9_.-]/giu, '-')}-${index + 1}`,
      );
    },
  });
  return (
    <section className="workflow" aria-label={t('Pregled povezave virov EPD')}>
      <h3>
        {set.identity.program_document_id} · {set.identity.version}
      </h3>
      <p>
        {set.identity.program_operator_namespace} · <Hash value={set.content_hash} />
      </p>
      {!current && (
        <Notice tone="warning">
          {t(
            'To je zgodovinska revizija povezave. Novi račun potrebuje izrecno trenutno povezavo in njene ločene preglede.',
          )}
        </Notice>
      )}
      <Notice>
        {details.available_for_new_numeric_use
          ? t(
              'Strežnik trenutno potrjuje povezavo in stanje programa za nov numerični izbor. Posamezni faktor še vedno potrebuje svoj ločen veljaven pregled.',
            )
          : t(
              'Povezava trenutno ni razpoložljiva za nov numerični izbor. Preveri razrešitev celic, uradno stanje programa, veljavnost, dokazila in njihove preglede.',
            )}
      </Notice>
      <p>
        {t('Pregled navedb:')}{' '}
        {details.review?.decision === 'accepted'
          ? t('sprejet')
          : details.review?.decision === 'rejected'
            ? t('zavrnjen')
            : t('še ni opravljen')}{' '}
        {t('· Program:')}{' '}
        {details.programme_status
          ? programmeStates[details.programme_status.status]
          : t('neznano; brez uradne potrditve')}
      </p>
      <p>
        {t(
          'Po spremembi povezave, pregleda ali stanja programa pripravi in potrdi nov predogled scenarija pred novim računom. Shranjeni scenarij ohrani svoje stare pripete preglede; zgodovinski rezultat ostane nespremenjen.',
        )}
      </p>
      {details.programme_status && (
        <p>
          {t('Preverjeno ')}
          {details.programme_status.checked_at} · {details.programme_status.programme_uri} ·{' '}
          {t(details.programme_status.reason)}
        </p>
      )}
      <ErrorNotice error={download.error} />
      <DataTable
        caption={t('Ohranjeni izvirniki EPD')}
        minTableWidth={640}
        data={set.representations}
        columns={[
          { key: 'format', title: 'Oblika', value: (r) => sourceFormats[r.format] },
          {
            key: 'sha',
            title: 'SHA-256 in bajti',
            value: (r) => `${r.source.content_hash} · ${r.source.byte_length}`,
          },
          {
            key: 'source',
            title: 'Izvirnik',
            value: (r) => r.source.artifact_id,
            render: (r) => (
              <Button
                variant="outline"
                disabled={download.isPending}
                onClick={() => download.mutate(set.representations.indexOf(r))}
              >
                {t('Prenesi izvirnik ')}
                {set.representations.indexOf(r) + 1}
              </Button>
            ),
          },
          {
            key: 'evidence',
            title: 'Dokazila identitete',
            value: (r) => r.identity_evidence_refs.map((p) => p.id).join(', '),
            render: (r) => <EvidenceLinks pins={r.identity_evidence_refs} open={openEvidence} />,
          },
        ]}
      />
      <DataTable
        caption={t('Vse primerljive celice EPD')}
        minTableWidth={760}
        data={set.cells}
        columns={[
          {
            key: 'scope',
            title: 'Proizvod / varianta / obrat',
            value: (c) =>
              `${c.scope.product_id} / ${c.scope.product_variant_id} / ${c.scope.plant_id ?? 'obrat ni naveden'}`,
          },
          {
            key: 'boundary',
            title: 'Metoda in meja',
            value: (c) =>
              `${c.scope.indicator_id} · ${c.scope.covered_module_ids.join(', ')} · ${c.scope.source_scenario_id}`,
          },
          { key: 'state', title: 'Primerjava', value: (c) => cellStates[c.state] },
          {
            key: 'values',
            title: 'Vse izvirne navedbe',
            value: (c) => c.observations.map(observationText).join('; '),
            render: (c) => (
              <>
                {c.observations.map((o) => (
                  <p key={`${o.representation_index}:${observationToken(o)}`}>
                    {sourceFormats[set.representations[o.representation_index].format]} ·{' '}
                    {observationText(o)}
                    <EvidenceLinks pins={o.evidence_refs} open={openEvidence} />
                  </p>
                ))}
              </>
            ),
          },
        ]}
      />
      <div className="button-row">
        <Button
          variant="outline"
          disabled={!current || reviewing || programme}
          onClick={() => setReviewing(true)}
        >
          {t('Razreši in preglej vse celice')}
        </Button>
        <Button
          variant="outline"
          disabled={!current || reviewing || programme}
          onClick={() => setProgramme(true)}
        >
          {t('Ločeno preveri stanje programa')}
        </Button>
        <Button variant="quiet" disabled={!current || reviewing || programme} onClick={replace}>
          {t('Pripravi novo izdajo povezave')}
        </Button>
      </div>
      {reviewing && (
        <SourceSetReview
          key={`review-${set.id}`}
          details={details}
          openEvidence={openEvidence}
          openImpact={openImpact}
          close={() => setReviewing(false)}
          refresh={refresh}
          saved={(d) => {
            setReviewing(false);
            saved(d);
          }}
        />
      )}
      {programme && (
        <ProgrammeReview
          key={`programme-${set.id}`}
          details={details}
          openEvidence={openEvidence}
          close={() => setProgramme(false)}
          refresh={refresh}
          saved={(d) => {
            setProgramme(false);
            saved(d);
          }}
        />
      )}
      <JsonDetails title={t('Točne revizije in potrdila povezave')} value={details} />
    </section>
  );
}

function EvidenceLinks({
  pins,
  open,
}: {
  pins: readonly Base.RevisionRef[];
  open(id: string): void;
}) {
  useLocale();
  return (
    <span>
      {pins.map((pin) => (
        <Button key={`${pin.id}:${pin.content_hash}`} variant="quiet" onClick={() => open(pin.id)}>
          {t('Dokazilo ')}
          {pin.id.slice(0, 8)} · {pin.content_hash.slice(0, 12)}
        </Button>
      ))}
    </span>
  );
}

function SourceSetReview({
  details,
  openEvidence,
  openImpact,
  close,
  saved,
  refresh,
}: {
  details: EpdSetRt.SourceSetDetails;
  openEvidence(id: string): void;
  openImpact(impact: Base.ImpactObservation): void;
  close(): void;
  saved(d: EpdSetRt.SourceSetDetails): void;
  refresh(): unknown;
}) {
  useLocale();
  const parent = useProject(),
    { api } = useApp(),
    prepared = usePreparedIntent<EpdSetRt.SourceSetReviewInput>();
  const [base] = useState(() => structuredClone(details)),
    [project] = useState(() => structuredClone(parent.project)),
    sources = useEpdPool(project);
  const [pool, setPool] = useState<EpdSourcePool | null>(null),
    [drafts, setDrafts] = useState(() => initialCellDecisions(base.source_set)),
    [active, setActive] = useState(base.source_set.cells[0].cell_key),
    [reason, setReason] = useState(''),
    [reviewed, setReviewed] = useState(false);
  const pin = useMutation({
    mutationFn: async () => {
      const exact = await sources.pin();
      verifySourceSetPool(base.source_set, exact);
      for (const r of base.source_set.representations) {
        const blob = await api.artifact(r.source.artifact_id, r.source.content_hash, {
          maxBytes: epdSourceLimit,
        });
        if (
          blob.size !== r.source.byte_length ||
          blob.type.split(';')[0].trim().toLowerCase() !== r.source.media_type.toLowerCase()
        )
          throw new Error('Izvirnik ne ustreza točno pregledovani predstavitvi.');
      }
      return exact;
    },
    onSuccess: setPool,
  });
  const cell = base.source_set.cells.find((c) => c.cell_key === active)!,
    draft = drafts.find((d) => d.cellKey === active)!;
  const pins = [
    ...new Map(cell.observations.flatMap((o) => o.evidence_refs).map((p) => [p.id, p])).values(),
  ];
  const update = (next: CellDraft) => {
    setDrafts((old) => old.map((d) => (d.cellKey === next.cellKey ? next : d)));
    setReviewed(false);
  };
  const save = useMutation({
    mutationFn: async (decision: 'accepted' | 'rejected') => {
      if (decision === 'accepted' && (!reviewed || !pool))
        throw new Error('Najprej razreši vse točne zapise, izvirnike in celice.');
      const command = await prepared.prepare(
        {
          drafts,
          decision,
          reason,
          reviewed,
          sourceSet: base.source_set.content_hash,
          etag: base.review_etag,
        },
        async () => reviewSourceSetInput(base, drafts, decision, reason),
      );
      const after = (
        await api.call('reviewEpdSourceSet', {
          path: { source_set_id: base.source_set.id },
          body: command.value,
          ifMatch: base.review_etag,
          idempotencyKey: command.key,
        })
      ).data;
      await verifySourceSetReviewed(command.value, base, after, project);
      return after;
    },
    onSuccess: async (d) => {
      saved(d);
      await parent.refresh();
    },
  });
  return (
    <section className="workflow" aria-label={t('Izrecni pregled vseh celic EPD')}>
      <h4>{t('Pregled vseh celic')}</h4>
      <Notice>
        {t(
          'Vsaka celica, tudi skladna ali neznana, potrebuje izrecno odločitev. Izvirnih številk se ne popravlja. Ta pregled ne ustvari ločenega pregleda faktorja.',
        )}
      </Notice>
      <ErrorNotice error={sources.error ?? pin.error} />
      {sources.pending && <Busy />}
      {sources.hasMore && (
        <Button
          variant="outline"
          onClick={() => {
            void sources.more();
          }}
        >
          {t('Naloži naslednje zapise za pregled')}
        </Button>
      )}
      {!pool && (
        <Button
          variant="outline"
          disabled={sources.pending || sources.hasMore || !!sources.error || pin.isPending}
          onClick={() => pin.mutate()}
        >
          {t('Preveri vse pripete zapise in bajte izvirnikov')}
        </Button>
      )}
      {pool && (
        <>
          <DataTable
            caption={t('Odločitve o vsaki celici EPD')}
            minTableWidth={640}
            data={base.source_set.cells}
            columns={[
              {
                key: 'cell',
                title: 'Celica',
                value: (c) =>
                  `${c.scope.indicator_id} · ${c.scope.covered_module_ids.join(', ')} · ${c.cell_key.slice(0, 8)}`,
                render: (c) => (
                  <Button variant="quiet" onClick={() => setActive(c.cell_key)}>
                    {c.scope.indicator_id} · {c.scope.covered_module_ids.join(', ')} ·{' '}
                    {c.cell_key.slice(0, 8)}
                  </Button>
                ),
              },
              { key: 'state', title: 'Razlika', value: (c) => cellStates[c.state] },
              {
                key: 'decision',
                title: 'Izrecna odločitev',
                value: (c) =>
                  drafts.find((d) => d.cellKey === c.cell_key)?.choice
                    ? 'Izbrano; preveri razlog in dokazila'
                    : 'Še ni izbrano',
              },
            ]}
          />
          <fieldset className="check-group">
            <legend>
              {t('Celica ')}
              {cell.cell_key.slice(0, 12)}
            </legend>
            <p>
              {t('Proizvod ')}
              {cell.scope.product_id}
              {t(' · varianta ')}
              {cell.scope.product_variant_id}
              {t(' · obrat')} {cell.scope.plant_id ?? t('ni naveden')}
            </p>
            <p>
              {t('Metoda ')}
              {cell.scope.method.family} / {cell.scope.method.edition}
              {t(' · indikator')} {cell.scope.indicator_id}
              {t(' · enota ')}
              {cell.scope.numerator_unit.unit_id} · {cell.scope.covered_module_ids.join(', ')}
              {t(' · scenarij ')}
              {cell.scope.source_scenario_id} · {cell.scope.representativeness}
            </p>
            {cell.observations.map((o) => {
              const impact = pool.impacts.find((i) => samePin(ref(i), o.impact_ref))!,
                product = pool.products.find((p) => samePin(ref(p), o.product_ref))!;
              return (
                <div
                  className="mapping-decision"
                  key={`${o.representation_index}:${observationToken(o)}`}
                >
                  <strong>
                    {sourceFormats[base.source_set.representations[o.representation_index].format]}{' '}
                    · {observationText(o)}
                  </strong>
                  <p>
                    {product.name}
                    {t(' · izvirni zapis »')}
                    {impact.raw_value || impact.raw_code || t('ni naveden')}
                    {t('« · stanje pregleda faktorja ')}
                    <State value={impact.status.review} />
                  </p>
                  <p>
                    {t('Referenčna osnova: ')}
                    {impact.reference_basis.quantity} {impact.reference_basis.unit.unit_id} ·{' '}
                    {impact.reference_basis.basis_kind}
                  </p>
                  <EvidenceLinks pins={o.evidence_refs} open={openEvidence} />
                  <Button variant="quiet" onClick={() => openImpact(impact)}>
                    {t('Odpri ločen pregled faktorja ')}
                    {impact.id.slice(0, 8)}
                  </Button>
                  <JsonDetails
                    title={t('Celotna pripeta referenčna osnova')}
                    value={impact.reference_basis}
                  />
                </div>
              );
            })}
            <Field label={t('Odločitev za to celico')} name="epd-cell-choice">
              <select
                id="epd-cell-choice"
                value={draft.choice}
                onChange={(e) => update({ ...draft, choice: e.target.value, evidenceIds: [] })}
              >
                <option value="">{t('Izrecno izberi opazovanje ali izključitev')}</option>
                {cell.observations.map((o) => (
                  <option
                    key={`${o.representation_index}:${observationToken(o)}`}
                    value={observationToken(o)}
                  >
                    {sourceFormats[base.source_set.representations[o.representation_index].format]}{' '}
                    · {observationText(o)} · {o.impact_ref.id.slice(0, 8)}
                  </option>
                ))}
                <option value="exclude">{t('Izključi celico z dokazilom in razlogom')}</option>
              </select>
            </Field>
            <Field label={t('Dokazila odločitve o celici')} name="epd-cell-evidence">
              <select
                multiple
                id="epd-cell-evidence"
                value={[...draft.evidenceIds]}
                onChange={(e) =>
                  update({
                    ...draft,
                    evidenceIds: [...e.target.selectedOptions].map((o) => o.value),
                  })
                }
              >
                {pins.map((p) => (
                  <option key={`${p.id}:${p.content_hash}`} value={p.id}>
                    {pool.evidence.find((e) => samePin(ref(e), p))?.supported_claim ?? p.id} ·{' '}
                    {p.content_hash.slice(0, 12)}
                  </option>
                ))}
              </select>
            </Field>
            <Field label={t('Razlog odločitve o celici')} name="epd-cell-reason">
              <textarea
                id="epd-cell-reason"
                value={draft.reason}
                onChange={(e) => update({ ...draft, reason: e.target.value })}
              />
            </Field>
          </fieldset>
        </>
      )}
      <Field label={t('Razlog skupnega pregleda virov EPD')} name="epd-set-review-reason">
        <textarea
          id="epd-set-review-reason"
          value={reason}
          onChange={(e) => {
            setReason(e.target.value);
            setReviewed(false);
          }}
        />
      </Field>
      <label className="check-label">
        <input
          type="checkbox"
          checked={reviewed}
          disabled={!pool}
          onChange={(e) => setReviewed(e.target.checked)}
        />
        {t(
          'Preveril sem vse izvirnike, primerljive meje, natančnost navedb ter vsako izrecno odločitev in dokazilo.',
        )}
      </label>
      <ErrorNotice error={save.error} />
      {save.error instanceof ApiError && [409, 412].includes(save.error.status) && (
        <Notice tone="warning">
          {t(
            'Razlog, odločitve in stari pregled ostanejo pripeti isti nameri. Za novo stanje izrecno zapri pregled in znova naloži povezavo.',
          )}
        </Notice>
      )}
      <div className="button-row">
        <Button
          disabled={save.isPending || !reviewed || !reason.trim() || !pool}
          onClick={() => save.mutate('accepted')}
        >
          {t('Sprejmi izrecne odločitve vseh celic')}
        </Button>
        <Button
          variant="outline"
          disabled={save.isPending || !reason.trim()}
          onClick={() => save.mutate('rejected')}
        >
          {t('Zavrni povezavo virov EPD')}
        </Button>
      </div>
      <Button
        variant="quiet"
        onClick={() => {
          close();
          void refresh();
        }}
      >
        {t('Zapri in naloži nov pregled virov')}
      </Button>
    </section>
  );
}

function ProgrammeReview({
  details,
  openEvidence,
  close,
  saved,
  refresh,
}: {
  details: EpdSetRt.SourceSetDetails;
  openEvidence(id: string): void;
  close(): void;
  saved(d: EpdSetRt.SourceSetDetails): void;
  refresh(): unknown;
}) {
  useLocale();
  const parent = useProject(),
    { api } = useApp(),
    prepared = usePreparedIntent<EpdSetRt.ProgrammeStatusInput>();
  const [base] = useState(() => structuredClone(details)),
    [project] = useState(() => structuredClone(parent.project)),
    sources = useEpdPool(project);
  const [pool, setPool] = useState<EpdSourcePool | null>(null),
    [reviewed, setReviewed] = useState(false);
  const [draft, setDraft] = useState<ProgrammeDraft>({
    status: 'unknown',
    checkedAt: '',
    authority: '',
    uri: '',
    evidenceIds: [],
    reason: '',
  });
  const pin = useMutation({ mutationFn: () => sources.pin(), onSuccess: setPool });
  const update = (next: ProgrammeDraft) => {
    setDraft(next);
    setReviewed(false);
  };
  const save = useMutation({
    mutationFn: async () => {
      if (!pool || !reviewed)
        throw new Error('Najprej izrecno preveri uradno podlago in njena dokazila.');
      const command = await prepared.prepare(
        { draft, reviewed, set: base.source_set.content_hash, etag: base.programme_etag },
        async () => programmeStatusInput(base, draft, pool.evidence, new Date().toISOString()),
      );
      const after = (
        await api.call('recordEpdProgrammeStatus', {
          path: { source_set_id: base.source_set.id },
          body: command.value,
          ifMatch: base.programme_etag,
          idempotencyKey: command.key,
        })
      ).data;
      await verifyProgrammeRecorded(command.value, base, after, project);
      return after;
    },
    onSuccess: async (d) => {
      saved(d);
      await parent.refresh();
    },
  });
  return (
    <section className="workflow" aria-label={t('Ločen pregled stanja programa EPD')}>
      <h4>{t('Uradno stanje pri programu')}</h4>
      <Notice>
        {t(
          'Datum veljavnosti in prisotnost v katalogu ne dokazujeta aktivnega stanja. Dokazilo mora izrecno navesti identifikator ',
        )}
        {base.source_set.identity.program_document_id}
        {t(' in uradni naslov programa. Neznano se ohrani kot neznano.')}
      </Notice>
      <ErrorNotice error={sources.error ?? pin.error} />
      {sources.pending && <Busy />}
      {sources.hasMore && (
        <Button
          variant="outline"
          onClick={() => {
            void sources.more();
          }}
        >
          {t('Naloži naslednja uradna dokazila')}
        </Button>
      )}
      {!pool && (
        <Button
          variant="outline"
          disabled={sources.pending || sources.hasMore || !!sources.error || pin.isPending}
          onClick={() => pin.mutate()}
        >
          {t('Pripni dokazila za stanje programa')}
        </Button>
      )}
      {pool && (
        <>
          <div className="form-grid">
            <Field label={t('Uradno stanje dokumenta')} name="epd-programme-status">
              <select
                id="epd-programme-status"
                value={draft.status}
                onChange={(e) =>
                  update({ ...draft, status: e.target.value as ProgrammeDraft['status'] })
                }
              >
                {Object.entries(programmeStates).map(([k, v]) => (
                  <option key={k} value={k}>
                    {v}
                  </option>
                ))}
              </select>
            </Field>
            <Field label={t('Čas preverjanja pri programu (UTC)')} name="epd-programme-checked">
              <input
                type="datetime-local"
                id="epd-programme-checked"
                value={draft.checkedAt}
                onChange={(e) => update({ ...draft, checkedAt: e.target.value })}
              />
            </Field>
            <Field label={t('Uradna podlaga preverjanja')} name="epd-programme-authority">
              <select
                id="epd-programme-authority"
                value={draft.authority}
                onChange={(e) =>
                  update({ ...draft, authority: e.target.value as ProgrammeDraft['authority'] })
                }
              >
                <option value="">{t('Izberi dejansko podlago')}</option>
                <option value="programme_listing">{t('Uradni seznam programa')}</option>
                <option value="programme_notice">{t('Uradno obvestilo programa')}</option>
                <option value="programme_confirmation">{t('Izrecna potrditev programa')}</option>
              </select>
            </Field>
            <Field label={t('Uradni naslov programa')} name="epd-programme-uri">
              <input
                type="url"
                id="epd-programme-uri"
                value={draft.uri}
                onChange={(e) => update({ ...draft, uri: e.target.value })}
              />
            </Field>
          </div>
          <Field label={t('Dokazila uradnega stanja')} name="epd-programme-evidence">
            <select
              multiple
              id="epd-programme-evidence"
              value={[...draft.evidenceIds]}
              onChange={(e) =>
                update({ ...draft, evidenceIds: [...e.target.selectedOptions].map((o) => o.value) })
              }
            >
              {pool.evidence.map((e) => (
                <option key={e.id} value={e.id}>
                  {e.supported_claim} · {e.id.slice(0, 8)}
                </option>
              ))}
            </select>
          </Field>
          {pool.evidence
            .filter((e) => draft.evidenceIds.includes(e.id))
            .map((e) => (
              <div key={e.id}>
                <blockquote>{e.source_text}</blockquote>
                <EvidenceLinks pins={[ref(e)]} open={openEvidence} />
              </div>
            ))}
          <Field label={t('Razlog zapisa uradnega stanja')} name="epd-programme-reason">
            <textarea
              id="epd-programme-reason"
              value={draft.reason}
              onChange={(e) => update({ ...draft, reason: e.target.value })}
            />
          </Field>
          <label className="check-label">
            <input
              type="checkbox"
              checked={reviewed}
              onChange={(e) => setReviewed(e.target.checked)}
            />
            {t(
              'Pregledal sem uradno objavo, identiteto dokumenta, čas in točna dokazila tega stanja.',
            )}
          </label>
          <ErrorNotice error={save.error} />
          {save.error instanceof ApiError && [409, 412].includes(save.error.status) && (
            <Notice tone="warning">
              {t(
                'Namera in stari etag stanja programa sta ohranjena. Za nove podatke izrecno zapri in ponovno odpri pregled.',
              )}
            </Notice>
          )}
          <Button
            disabled={save.isPending || !reviewed || !draft.reason.trim()}
            onClick={() => save.mutate()}
          >
            {t('Zapiši ločeno preverjeno stanje programa')}
          </Button>
        </>
      )}
      <Button
        variant="quiet"
        onClick={() => {
          close();
          void refresh();
        }}
      >
        {t('Zapri in osveži stanje programa')}
      </Button>
    </section>
  );
}
