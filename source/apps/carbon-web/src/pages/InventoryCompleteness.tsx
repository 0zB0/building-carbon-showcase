import { t as translate, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useSearchParams } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, InventoryRt, WholeLife } from '@building-carbon/contracts';
import { parseTransportJSON } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError, validateContract } from '../api/client';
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
  usePreparedIntent,
} from '../components/ui';
import {
  canonicalJson,
  canonicalWholeLife,
  downloadBlob,
  hashRecord,
  sha256,
  wholeLifeRecordHash,
} from '../domain/canonical';
import { ref } from '../domain/inventory';
import {
  categoryLabels,
  inventoryContextRequest,
  inventoryFacts,
  inventoryFormat,
  inventoryFromEvidence,
  inventoryInput,
  inventoryLimit,
  inventoryMedia,
  inventoryStates,
  newInventoryDraft,
  readInventoryPolicy,
  verifyInventoryReceipt,
} from '../domain/inventoryCompleteness';
import type {
  CategoryDraft,
  InventoryAuthoringBase,
  InventoryContextFields,
  InventoryPolicy,
} from '../domain/inventoryCompleteness';

const resourceTypes: readonly WholeLife.ExtensionResourceType[] = [
  'project_context',
  'operational_models',
  'systems_equipment',
  'operational_inputs',
  'lifecycle_inputs',
  'transport_inputs',
  'mapping_rules',
];
const samePin = (a: Base.RevisionRef, b: Base.RevisionRef) =>
  a.id === b.id && a.content_hash === b.content_hash;
export const isInventoryEvidence = (e: Base.Evidence) =>
  e.locator.kind === 'json' &&
  e.locator.pointer === '' &&
  e.source_text.includes(`"format":"${inventoryFormat}"`);

export function InventoryCompleteness({
  evidence,
  openEvidence,
}: {
  evidence: readonly Base.Evidence[];
  openEvidence(id: string): void;
}) {
  useLocale();
  const { project, profile } = useProject(),
    { api } = useApp(),
    cache = useQueryClient();
  const [search, setSearch] = useSearchParams(),
    [editing, setEditing] = useState(false);
  let policy: InventoryPolicy | null = null,
    policyError: unknown;
  try {
    policy = profile ? readInventoryPolicy(profile) : null;
  } catch (error) {
    policyError = error;
  }
  const receiptId = search.get('inventory_declaration');
  const receipt = useQuery({
    queryKey: ['inventory-declaration', project.project_id, receiptId],
    enabled: !!receiptId,
    queryFn: async ({ signal }) => {
      const result = (
        await api.call('getInventoryDeclaration', { path: { id: receiptId! }, signal })
      ).data;
      if (
        result.project_id !== project.project_id ||
        result.workspace_id !== project.workspace_id ||
        (await hashRecord(result)).content_hash !== result.content_hash
      )
        throw new Error('Potrdilo popisa ne pripada temu projektu ali nima točnega SHA-256.');
      return result;
    },
  });
  const anchor = evidence.find(
    (e) => receipt.data && samePin(ref(e), receipt.data.evidence_revision),
  );
  const source = useQuery({
    queryKey: [
      'inventory-original-receipt',
      receipt.data?.id,
      receipt.data?.content_hash,
      anchor?.content_hash,
    ],
    enabled: !!receipt.data,
    queryFn: async ({ signal }) => {
      const r = receipt.data!;
      const blob = await api.artifact(r.source.artifact_id, r.source.content_hash, {
        signal,
        maxBytes: inventoryLimit,
      });
      const text = await blob.text();
      if (
        blob.type.split(';')[0] !== inventoryMedia ||
        blob.size !== r.source.byte_length ||
        (await sha256(text)) !== r.source.content_hash
      )
        throw new Error('Izvirni popis ne ustreza potrdilu vira.');
      const declaration = anchor
        ? await inventoryFromEvidence(anchor, blob)
        : (parseTransportJSON(text) as InventoryRt.Declaration);
      validateContract('inventory_rt', 'Declaration', declaration);
      if (
        canonicalJson(declaration) !== text ||
        declaration.project_id !== project.project_id ||
        declaration.workspace_id !== project.workspace_id
      )
        throw new Error('Vsebina izvirnega popisa ne pripada temu projektu.');
      return { blob, declaration };
    },
  });
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{translate('Popolnost inventarja stavbe')}</h2>
          <p>
            {translate(
              'Izrecno popiši zahtevane skupine, njihove dejanske vire in utemeljene izjeme.',
            )}
          </p>
        </div>
        <Button
          variant="outline"
          disabled={!policy || !profile || editing || project.status !== 'active'}
          onClick={() => setEditing(true)}
        >
          {translate('Pripravi popis inventarja')}
        </Button>
      </div>
      <ErrorNotice error={policyError} />
      {!policy && !policyError && (
        <Notice>
          {translate(
            'Izbrani profil še nima pregledanega pravila za popolnost inventarja. Izberi objavljeno izdajo profila s podprtim pravilom; obstoječe revizije se ohranijo.',
          )}
        </Notice>
      )}
      {policy && (
        <p>
          {policy.categories.length}
          {translate(' zahtevanih skupin ·')}{' '}
          {policy.wholeLife
            ? translate('profil dopušča oceno celotne življenjske dobe')
            : translate('popolnost velja za izbrani obseg profila')}
          {translate('. Prisotnost skupin in popolnost računa se preverjata ločeno.')}
        </p>
      )}
      {editing && profile && policy && (
        <InventoryEditor
          policy={policy}
          profile={profile}
          evidence={evidence}
          close={() => setEditing(false)}
          saved={(r) => {
            cache.setQueryData(['inventory-declaration', project.project_id, r.id], r);
            setSearch((old) => {
              const next = new URLSearchParams(old);
              next.set('inventory_declaration', r.id);
              return next;
            });
            setEditing(false);
          }}
        />
      )}
      <ErrorNotice
        error={receipt.error ?? source.error}
        retry={() => {
          void receipt.refetch();
          void source.refetch();
        }}
      />
      {receiptId && (receipt.isFetching || source.isFetching) && (
        <Busy>{translate('Preverjam točen izvirni popis …')}</Busy>
      )}
      {!receiptId && profile && policy && (
        <RecoveredInventory
          key={project.project_id}
          evidence={evidence}
          policy={policy}
          openEvidence={openEvidence}
        />
      )}
      {receipt.data && (
        <div className="workflow">
          <h3>{translate('Objavljeni izvirni popis')}</h3>
          <p>
            <Hash value={receipt.data.source.content_hash} /> · {receipt.data.source.byte_length}{' '}
            {translate('bajtov')}
          </p>
          <Notice>
            {translate(
              'Vir je shranjen. Ločeno preglej izvirnik in interpretacijo inventarja. Noben od teh korakov sam ne potrdi popolnosti računa.',
            )}
          </Notice>
          {source.data && (
            <>
              <DataTable
                caption={translate('Skupine objavljenega popisa')}
                minTableWidth={640}
                data={source.data.declaration.categories}
                columns={[
                  {
                    key: 'category',
                    title: 'Skupina',
                    value: (c) => categoryLabels[c.category_id] ?? c.category_id,
                  },
                  { key: 'state', title: 'Stanje', value: (c) => inventoryStates[c.state] },
                  { key: 'members', title: 'Obsegi', value: (c) => c.members.length },
                  { key: 'reason', title: 'Razlog', value: (c) => c.reason },
                ]}
              />
              <div className="button-row">
                <Button
                  variant="outline"
                  onClick={() => downloadBlob(source.data!.blob, `popis-${receipt.data!.id}.json`)}
                >
                  {translate('Prenesi izvirni popis')}
                </Button>
                <Button
                  variant="outline"
                  disabled={!anchor}
                  onClick={() => anchor && openEvidence(anchor.id)}
                >
                  {translate('Preglej izvirno dokazilo popisa')}
                </Button>
              </div>
              {!anchor && (
                <Notice tone="warning">
                  {translate(
                    'Točno dokazilo še ni razrešeno v trenutnih virih. Najprej ga naloži; pregleda se ne sestavi iz potrdila.',
                  )}
                </Notice>
              )}
              {anchor && profile && policy && (
                <InventoryContextReview
                  declaration={source.data.declaration}
                  evidence={anchor}
                  allEvidence={evidence}
                  policy={policy}
                />
              )}
              <JsonDetails
                value={receipt.data}
                title={translate('Tehnično potrdilo objave vira')}
              />
            </>
          )}
        </div>
      )}
    </Panel>
  );
}

/** A persisted canonical anchor is sufficient to resume an explicit review.
 * No synthetic Receipt or DatasetManifest is manufactured for navigation. */
function RecoveredInventory({
  evidence,
  policy,
  openEvidence,
}: {
  evidence: readonly Base.Evidence[];
  policy: InventoryPolicy;
  openEvidence(id: string): void;
}) {
  useLocale();
  const { api } = useApp(),
    { project } = useProject();
  const [selected, setSelected] = useState('');
  const choices = evidence.filter(isInventoryEvidence),
    anchor = choices.find((e) => e.id === selected);
  const original = useQuery({
    queryKey: [
      'inventory-resume-original',
      project.project_id,
      anchor?.id,
      anchor?.content_hash,
      anchor?.source_content_hash,
    ],
    enabled: !!anchor,
    queryFn: async ({ signal }) => {
      const current = anchor!;
      const blob = await api.artifact(current.source_document_id, current.source_content_hash, {
        signal,
        maxBytes: inventoryLimit,
      });
      const declaration = await inventoryFromEvidence(current, blob);
      if (
        declaration.workspace_id !== project.workspace_id ||
        declaration.project_id !== project.project_id
      )
        throw new Error('Shranjeni popis ne pripada izbranemu projektu.');
      return { declaration, evidenceId: current.id, evidenceHash: current.content_hash };
    },
  });
  if (!choices.length) return null;
  return (
    <section aria-label={translate('Nadaljevanje shranjenega popisa')}>
      <h3>{translate('Nadaljuj pregled objavljenega popisa')}</h3>
      <p>
        {translate(
          'Izberi dejanski izvirnik. Ponovno preverjanje vira in ločen sprejem interpretacije ostaneta obvezna.',
        )}
      </p>
      <Field label={translate('Shranjeni popis za nadaljevanje')} name="inventory-resume-evidence">
        <select
          id="inventory-resume-evidence"
          value={selected}
          onChange={(e) => setSelected(e.target.value)}
        >
          <option value="">{translate('Izberi objavljeno dokazilo popisa')}</option>
          {choices.map((e) => (
            <option key={e.id} value={e.id}>
              {e.supported_claim} · {e.content_hash.slice(0, 12)}
            </option>
          ))}
        </select>
      </Field>
      {original.isFetching && (
        <Busy>{translate('Preverjam dejanske bajte in SHA-256 shranjenega popisa …')}</Busy>
      )}
      <ErrorNotice error={original.error} retry={() => void original.refetch()} />
      {anchor &&
        !original.error &&
        original.data?.evidenceId === anchor.id &&
        original.data.evidenceHash === anchor.content_hash && (
          <>
            <p>
              {translate('Preverjeni izvirnik ')}
              <Hash value={anchor.source_content_hash} />
              {translate(' · dokazilo')} <Hash value={anchor.content_hash} />.
            </p>
            <DataTable
              caption={translate('Skupine obnovljenega popisa')}
              data={original.data.declaration.categories}
              columns={[
                {
                  key: 'category',
                  title: 'Skupina',
                  value: (r) => categoryLabels[r.category_id] ?? r.category_id,
                },
                { key: 'state', title: 'Stanje', value: (r) => inventoryStates[r.state] },
                { key: 'members', title: 'Obsegi', value: (r) => r.members.length },
              ]}
            />
            <Button variant="outline" onClick={() => openEvidence(anchor.id)}>
              {translate('Preglej obnovljeno dokazilo popisa')}
            </Button>
            <InventoryContextReview
              key={`${anchor.id}/${anchor.content_hash}`}
              declaration={original.data.declaration}
              evidence={anchor}
              allEvidence={evidence}
              policy={policy}
            />
          </>
        )}
    </section>
  );
}

function InventoryEditor({
  policy,
  profile,
  evidence,
  close,
  saved,
}: {
  policy: InventoryPolicy;
  profile: Base.MethodologyProfileRevision;
  evidence: readonly Base.Evidence[];
  close(): void;
  saved(receipt: InventoryRt.Receipt): void;
}) {
  useLocale();
  const parent = useProject(),
    { api } = useApp(),
    cache = useQueryClient(),
    prepared = usePreparedIntent<InventoryRt.Input>();
  const [project] = useState(() => structuredClone(parent.project)),
    [pinnedProfile] = useState(() => structuredClone(profile)),
    [etag] = useState(parent.etag);
  const materials = useDatasetRecords(project, 'material_use');
  const [base, setBase] = useState<InventoryAuthoringBase | null>(null),
    [drafts, setDrafts] = useState<CategoryDraft[]>(() => newInventoryDraft(policy));
  const [active, setActive] = useState(policy.categories[0]?.id ?? ''),
    [reason, setReason] = useState('');
  const inputs = useQuery({
    queryKey: ['inventory-authoring-sources', project.project_id, project.content_hash],
    retry: false,
    refetchOnWindowFocus: false,
    staleTime: Infinity,
    queryFn: async ({ signal }) => {
      const scope = (
        await api.call('getProjectResource', {
          path: { id: project.project_id, resource_type: 'assessment_scope' },
          signal,
        })
      ).data;
      if (
        scope.resource_type !== 'assessment_scope' ||
        scope.project_id !== project.project_id ||
        (await hashRecord(scope)).content_hash !== scope.content_hash
      )
        throw new Error('Obseg ocene ni točno razrešen.');
      const resources = (
        await Promise.all(
          resourceTypes.map(async (type) => {
            const slot = (
              await api.call('getWholeLifeResourceSlot', {
                path: { project_id: project.project_id, resource_type: type },
                signal,
              })
            ).data;
            if (!slot.current_revision) return null;
            const resource = (
              await api.call('getWholeLifeResourceRevision', {
                path: { id: slot.current_revision.revision.id },
                signal,
              })
            ).data;
            if (
              resource.project_id !== project.project_id ||
              resource.workspace_id !== project.workspace_id ||
              resource.resource_type !== type ||
              !samePin(ref(resource), slot.current_revision.revision) ||
              (await wholeLifeRecordHash(resource)) !== resource.content_hash
            )
              throw new Error('Razširjeni vir ne ustreza pripeti reviziji.');
            return resource;
          }),
        )
      ).filter((r): r is WholeLife.ExtensionResourceRevision => r !== null);
      return { scope: scope.payload, resources };
    },
  });
  const prepare = useMutation({
    mutationFn: async () => {
      if (!inputs.data || materials.some((q) => q.isPending || q.error || q.data?.next_cursor))
        throw new Error('Najprej naloži vse pripete materialne postavke in vire.');
      const uses = materials.flatMap((q) => (q.data?.kind === 'material_use' ? q.data.items : []));
      const facts = await inventoryFacts(uses, inputs.data.resources);
      setBase({
        project,
        etag,
        profile: pinnedProfile,
        scope: structuredClone(inputs.data.scope),
        policy,
        facts,
        evidence: structuredClone([...new Map(evidence.map((e) => [e.id, e])).values()]),
      });
    },
  });
  const save = useMutation({
    mutationFn: async () => {
      if (!base) throw new Error('Najprej pripni naložene vire.');
      const command = await prepared.prepare(
        {
          drafts,
          reason,
          project: base.project.content_hash,
          profile: base.profile.content_hash,
          scope: base.scope.content_hash,
        },
        () => inventoryInput(base, drafts, reason),
      );
      const response = await api.call('authorInventoryDeclaration', {
        path: { project_id: project.project_id },
        body: command.value,
        ifMatch: base.etag,
        idempotencyKey: command.key,
      });
      await verifyInventoryReceipt(command.value, project, response.data);
      return response.data;
    },
    onSuccess: async (r) => {
      saved(r);
      await Promise.all([
        parent.refresh(),
        cache.invalidateQueries({ queryKey: ['catalog', project.project_id] }),
        cache.invalidateQueries({ queryKey: ['resources', project.project_id] }),
      ]);
    },
  });
  const selected = drafts.find((d) => d.id === active);
  const update = (next: CategoryDraft) =>
    setDrafts((old) => old.map((d) => (d.id === next.id ? next : d)));
  return (
    <section className="workflow" aria-label={translate('Priprava popisa inventarja')}>
      <h3>{translate('1. Pripni dejanske vhode')}</h3>
      <p>
        {translate('Projekt ')}
        <Hash value={project.content_hash} />
        {translate(' · profil')} <Hash value={pinnedProfile.content_hash} />
      </p>
      <Notice>
        {translate(
          'Prisotno pomeni celoten popis skupine. Pričakovano in manjkajoče ohranita nepopolnost. Nobena postavka ali pregled se ne izbere samodejno.',
        )}
      </Notice>
      <ErrorNotice error={inputs.error ?? materials.find((q) => q.error)?.error ?? prepare.error} />
      {(inputs.isPending || materials.some((q) => q.isPending)) && <Busy />}
      {materials.some((q) => q.data?.next_cursor) && (
        <Button
          variant="outline"
          onClick={() => {
            void Promise.allSettled(materials.map((q) => q.loadNext()));
          }}
        >
          {translate('Naloži naslednje materialne postavke')}
        </Button>
      )}
      {!base && (
        <Button
          disabled={
            !inputs.data ||
            materials.some((q) => q.isPending || q.error || q.data?.next_cursor) ||
            prepare.isPending
          }
          onClick={() => prepare.mutate()}
        >
          {translate('Pripni naložene vire za popis')}
        </Button>
      )}
      {base && (
        <>
          <h3>{translate('2. Razvrsti skupine in postavke')}</h3>
          <DataTable
            caption={translate('Zahtevane skupine inventarja')}
            minTableWidth={640}
            data={drafts}
            columns={[
              { key: 'category', title: 'Skupina', value: (d) => categoryLabels[d.id] ?? d.id },
              { key: 'state', title: 'Stanje', value: (d) => inventoryStates[d.state] },
              { key: 'members', title: 'Izbrani viri', value: (d) => d.members.length },
              {
                key: 'edit',
                title: 'Urejanje',
                value: (d) => d.id,
                render: (d) => (
                  <Button variant="quiet" onClick={() => setActive(d.id)}>
                    {translate('Uredi ')}
                    {translate(categoryLabels[d.id] ?? d.id)}
                  </Button>
                ),
              },
            ]}
          />
          {selected && (
            <CategoryEditor key={selected.id} draft={selected} update={update} base={base} />
          )}
          <Field label={translate('Razlog objave popisa')} name="inventory-author-reason">
            <textarea
              id="inventory-author-reason"
              value={reason}
              onChange={(e) => setReason(e.target.value)}
            />
          </Field>
          <ErrorNotice error={save.error} />
          {save.error instanceof ApiError && [409, 412].includes(save.error.status) && (
            <Notice tone="warning">
              {translate(
                'Namera, razlog in stare revizije so ohranjeni. Ponovitev uporabi isti zahtevek. Za nove vhode zapri urejanje, osveži projekt in odpri novo namero.',
              )}
            </Notice>
          )}
          {save.error instanceof ApiError && [409, 412].includes(save.error.status) && (
            <Button
              variant="outline"
              onClick={() => {
                void parent.refresh().then(() => close());
              }}
            >
              {translate('Osveži projekt za novo namero popisa')}
            </Button>
          )}
          <Button disabled={!reason.trim() || save.isPending} onClick={() => save.mutate()}>
            {translate('Objavi izvirni popis za pregled')}
          </Button>
          <Notice>
            {translate(
              'Ta korak shrani izvirnik in dokazilo. Ločeno sledi pregled izvirnega dokazila, nov osnovni račun in pregled Contexta. Popolnost računa se s to objavo ne potrdi.',
            )}
          </Notice>
        </>
      )}
      <Button variant="quiet" onClick={close}>
        {translate('Zapri urejanje popisa')}
      </Button>
    </section>
  );
}

function CategoryEditor({
  draft,
  update,
  base,
}: {
  draft: CategoryDraft;
  update(draft: CategoryDraft): void;
  base: InventoryAuthoringBase;
}) {
  useLocale();
  const rule = base.policy.categories.find((c) => c.id === draft.id)!;
  const excluded = draft.state === 'not_applicable' || draft.state === 'excluded';
  const [treatment, setTreatment] = useState({
    scope: '',
    report: '',
    module: '',
    state: 'not_applicable' as 'not_applicable' | 'excluded',
    rule: '',
    evidence: '',
    reason: '',
  });
  const [treatmentError, setTreatmentError] = useState<unknown>();
  const scopes = [
    ...new Set(
      draft.members.flatMap((token) => base.facts.find((f) => f.token === token)?.scopeId ?? []),
    ),
  ];
  return (
    <fieldset className="check-group">
      <legend>{translate(categoryLabels[draft.id] ?? draft.id)}</legend>
      <p>
        {translate('Zahtevani moduli: ')}
        {rule.moduleIds.join(', ')}
        {translate(' · poročila: ')}
        {rule.reportIds.join(', ')}
      </p>
      <Field label={translate('Stanje skupine')} name="inventory-category-state">
        <select
          id="inventory-category-state"
          value={draft.state}
          onChange={(e) => {
            const state = e.target.value as CategoryDraft['state'];
            update({
              ...draft,
              state,
              ...(['not_applicable', 'excluded'].includes(state)
                ? { members: [], treatments: [] }
                : {}),
            });
          }}
        >
          {Object.entries(inventoryStates).map(([key, label]) => (
            <option key={key} value={key}>
              {translate(label)}
            </option>
          ))}
        </select>
      </Field>
      <Field label={translate('Razlog stanja skupine')} name="inventory-category-reason">
        <textarea
          id="inventory-category-reason"
          value={draft.reason}
          onChange={(e) => update({ ...draft, reason: e.target.value })}
        />
      </Field>
      {excluded && (
        <Field label={translate('Dovoljeno pravilo izključitve')} name="inventory-category-rule">
          <select
            id="inventory-category-rule"
            value={draft.ruleId}
            onChange={(e) => update({ ...draft, ruleId: e.target.value })}
          >
            <option value="">{translate('Izberi pregledano pravilo')}</option>
            {rule.exclusionRuleIds.map((id) => (
              <option key={id} value={id}>
                {id}
              </option>
            ))}
          </select>
        </Field>
      )}
      <Field label={translate('Dokazila za stanje skupine')} name="inventory-category-evidence">
        <select
          multiple
          id="inventory-category-evidence"
          value={draft.evidenceIds}
          onChange={(e) =>
            update({ ...draft, evidenceIds: [...e.target.selectedOptions].map((o) => o.value) })
          }
        >
          {base.evidence.map((e) => (
            <option key={e.id} value={e.id}>
              {e.supported_claim} · {e.id.slice(0, 8)}
            </option>
          ))}
        </select>
      </Field>
      {!excluded && (
        <DataTable
          caption={translate('Postavke skupine {0}', { 0: categoryLabels[draft.id] ?? draft.id })}
          minTableWidth={640}
          data={base.facts}
          columns={[
            { key: 'source', title: 'Dejanski vir in obseg', value: (f) => f.label },
            {
              key: 'state',
              title: 'Razpoložljivost',
              value: (f) => (f.eligible ? 'Sprejet vir' : 'Nepregledan vir ali nepodprt obseg'),
            },
            {
              key: 'select',
              title: 'Izberi',
              value: (f) => f.token,
              render: (f) => (
                <input
                  type="checkbox"
                  aria-label={translate('Vključi {0}', { 0: f.label })}
                  disabled={!f.eligible}
                  checked={draft.members.includes(f.token)}
                  onChange={(e) =>
                    update({
                      ...draft,
                      members: e.target.checked
                        ? [...draft.members, f.token]
                        : draft.members.filter((t) => t !== f.token),
                    })
                  }
                />
              ),
            },
          ]}
        />
      )}
      {draft.state === 'present' && (
        <details>
          <summary>{translate('Utemeljene obravnave posameznih modulov')}</summary>
          <p>
            {translate(
              'Dodaj samo neuporabljiv ali izključen modul z dejanskim dokazilom. Modul ne sme hkrati imeti numeričnega lastnika.',
            )}
          </p>
          <div className="form-grid">
            <Field label={translate('Obseg obravnave')} name="inventory-treatment-scope">
              <select
                id="inventory-treatment-scope"
                value={treatment.scope}
                onChange={(e) => setTreatment({ ...treatment, scope: e.target.value })}
              >
                <option value="">{translate('Izberi dejanski obseg')}</option>
                {scopes.map((s) => (
                  <option key={s}>{s}</option>
                ))}
              </select>
            </Field>
            <Field label={translate('Modul obravnave')} name="inventory-treatment-module">
              <select
                id="inventory-treatment-module"
                value={treatment.module}
                onChange={(e) => setTreatment({ ...treatment, module: e.target.value })}
              >
                <option value="">{translate('Izberi modul')}</option>
                {rule.moduleIds.map((id) => (
                  <option key={id}>{id}</option>
                ))}
              </select>
            </Field>
            <Field label={translate('Poročilo obravnave')} name="inventory-treatment-report">
              <select
                id="inventory-treatment-report"
                value={treatment.report}
                onChange={(e) => setTreatment({ ...treatment, report: e.target.value })}
              >
                <option value="">{translate('Izberi poročilo')}</option>
                {rule.reportIds.map((id) => (
                  <option key={id}>{id}</option>
                ))}
              </select>
            </Field>
            <Field label={translate('Stanje obravnave')} name="inventory-treatment-state">
              <select
                id="inventory-treatment-state"
                value={treatment.state}
                onChange={(e) =>
                  setTreatment({ ...treatment, state: e.target.value as typeof treatment.state })
                }
              >
                <option value="not_applicable">{translate('Se ne uporablja')}</option>
                <option value="excluded">{translate('Izključeno')}</option>
              </select>
            </Field>
            <Field label={translate('Pravilo obravnave')} name="inventory-treatment-rule">
              <select
                id="inventory-treatment-rule"
                value={treatment.rule}
                onChange={(e) => setTreatment({ ...treatment, rule: e.target.value })}
              >
                <option value="">{translate('Izberi pravilo')}</option>
                {rule.exclusionRuleIds.map((id) => (
                  <option key={id}>{id}</option>
                ))}
              </select>
            </Field>
            <Field label={translate('Dokazilo obravnave')} name="inventory-treatment-evidence">
              <select
                id="inventory-treatment-evidence"
                value={treatment.evidence}
                onChange={(e) => setTreatment({ ...treatment, evidence: e.target.value })}
              >
                <option value="">{translate('Izberi dokazilo')}</option>
                {base.evidence.map((e) => (
                  <option key={e.id} value={e.id}>
                    {e.supported_claim}
                  </option>
                ))}
              </select>
            </Field>
          </div>
          <Field label={translate('Razlog obravnave')} name="inventory-treatment-reason">
            <textarea
              id="inventory-treatment-reason"
              value={treatment.reason}
              onChange={(e) => setTreatment({ ...treatment, reason: e.target.value })}
            />
          </Field>
          <ErrorNotice error={treatmentError} />
          <Button
            variant="outline"
            onClick={() => {
              try {
                const e = base.evidence.find((e) => e.id === treatment.evidence);
                if (
                  !scopes.includes(treatment.scope) ||
                  !rule.moduleIds.includes(treatment.module) ||
                  !rule.reportIds.includes(treatment.report) ||
                  !rule.exclusionRuleIds.includes(treatment.rule) ||
                  !e ||
                  !treatment.reason.trim()
                )
                  throw new Error('Dopolni obseg, modul, poročilo, pravilo, dokazilo in razlog.');
                if (
                  draft.treatments.some(
                    (t) =>
                      t.scope_id === treatment.scope &&
                      t.module_id === treatment.module &&
                      t.report_set_id === treatment.report,
                  )
                )
                  throw new Error('Ta obravnava modula je že vnesena.');
                update({
                  ...draft,
                  treatments: [
                    ...draft.treatments,
                    {
                      scope_id: treatment.scope,
                      report_set_id: treatment.report,
                      module_id: treatment.module,
                      state: treatment.state,
                      reason: treatment.reason,
                      rule_id: treatment.rule,
                      evidence_refs: [ref(e)],
                    },
                  ],
                });
                setTreatmentError(undefined);
              } catch (error) {
                setTreatmentError(error);
              }
            }}
          >
            {translate('Dodaj utemeljeno obravnavo')}
          </Button>
          {draft.treatments.map((t, i) => (
            <p key={`${t.scope_id}-${t.module_id}-${t.report_set_id}`}>
              {t.module_id} · {t.report_set_id} · {translate(t.reason)}{' '}
              <Button
                variant="quiet"
                onClick={() =>
                  update({ ...draft, treatments: draft.treatments.filter((_, n) => n !== i) })
                }
              >
                {translate('Odstrani obravnavo ')}
                {t.module_id}
              </Button>
            </p>
          ))}
        </details>
      )}
    </fieldset>
  );
}

function InventoryContextReview({
  declaration,
  evidence,
  allEvidence,
  policy,
}: {
  declaration: InventoryRt.Declaration;
  evidence: Base.Evidence;
  allEvidence: readonly Base.Evidence[];
  policy: InventoryPolicy;
}) {
  useLocale();
  const { project, profile, refresh } = useProject(),
    { api } = useApp(),
    cache = useQueryClient(),
    prepared = usePreparedIntent<WholeLife.ResourceWriteRequest>();
  const lifecycle = useRef({ active: true, controller: new AbortController() });
  useEffect(() => {
    lifecycle.current = { active: true, controller: new AbortController() };
    return () => {
      lifecycle.current.active = false;
      lifecycle.current.controller.abort();
      prepared.reset();
    };
  }, []);
  const [base, setBase] = useState<{
    slot: WholeLife.ResourceSlot;
    resource: Extract<
      WholeLife.ExtensionResourceRevision,
      { resource_type: 'project_context' }
    > | null;
  } | null>(null);
  const [fields, setFields] = useState<InventoryContextFields>({
    previousContextId: '',
    intervention: '',
    boundary: '',
    use: project.functional_equivalent,
    country: project.location.country,
    location: project.location.label,
  });
  const [reason, setReason] = useState(''),
    [reviewed, setReviewed] = useState(false);
  const read = useMutation({
    mutationFn: async () => {
      if (!profile || !samePin(declaration.profile_revision, ref(profile)))
        throw new Error(
          'Popis ne pripada trenutnemu profilu. Objavi nov popis po izrecnem pregledu spremembe.',
        );
      const scope = (
        await api.call('getProjectResource', {
          path: { id: project.project_id, resource_type: 'assessment_scope' },
          signal: lifecycle.current.controller.signal,
        })
      ).data;
      if (
        scope.resource_type !== 'assessment_scope' ||
        !samePin(ref(scope.payload), declaration.assessment_scope_revision)
      )
        throw new Error('Obseg ocene se je od objave vira spremenil.');
      const slot = (
        await api.call('getWholeLifeResourceSlot', {
          path: { project_id: project.project_id, resource_type: 'project_context' },
          signal: lifecycle.current.controller.signal,
        })
      ).data;
      const resource = slot.current_revision
        ? (
            await api.call('getWholeLifeResourceRevision', {
              path: { id: slot.current_revision.revision.id },
              signal: lifecycle.current.controller.signal,
            })
          ).data
        : null;
      if (
        resource &&
        (resource.resource_type !== 'project_context' ||
          !samePin(ref(resource), slot.current_revision!.revision) ||
          resource.project_id !== project.project_id ||
          (await wholeLifeRecordHash(resource)) !== resource.content_hash)
      )
        throw new Error('Izhodiščni Context ne ustreza pripetemu slotu.');
      return { slot, resource: resource?.resource_type === 'project_context' ? resource : null };
    },
    onSuccess: (r) => {
      if (!lifecycle.current.active) return;
      setBase(r);
      setReviewed(false);
    },
  });
  const save = useMutation({
    mutationFn: async (state: 'candidate' | 'accepted') => {
      if (!base || (state === 'accepted' && !reviewed))
        throw new Error('Najprej preglej točno interpretacijo in vse njene postavke.');
      const command = await prepared.prepare(
        {
          fields,
          reason,
          state,
          slot: base.slot.slot_etag,
          source: evidence.content_hash,
          reviewed,
        },
        async () =>
          inventoryContextRequest(
            declaration,
            evidence,
            base.slot,
            base.resource,
            policy,
            fields,
            state,
            reason,
            crypto.randomUUID(),
            allEvidence.filter(isInventoryEvidence).map((e) => e.id),
          ),
      );
      const result = (
        await api.call('putWholeLifeResource', {
          path: { project_id: project.project_id, resource_type: 'project_context' },
          signal: lifecycle.current.controller.signal,
          body: command.value,
          ifMatch: base.slot.slot_etag,
          idempotencyKey: command.key,
        })
      ).data;
      if (
        result.resource_type !== 'project_context' ||
        result.project_id !== project.project_id ||
        result.workspace_id !== project.workspace_id ||
        !samePin(
          result.parent_revision ?? { id: '', content_hash: '' },
          base.slot.current_revision?.revision ?? { id: '', content_hash: '' },
        ) ||
        (await wholeLifeRecordHash(result)) !== result.content_hash ||
        canonicalWholeLife(result.payload) !== canonicalWholeLife(command.value.replacement.payload)
      )
        throw new Error(
          'Potrdilo Contexta ne vsebuje točno pregledanih kategorij, dokazil in pripetih podatkov.',
        );
      return result;
    },
    onSuccess: async () => {
      if (!lifecycle.current.active) return;
      setBase(null);
      setReviewed(false);
      prepared.reset();
      await Promise.all([
        refresh(),
        cache.invalidateQueries({ queryKey: ['ext-slot', project.project_id] }),
      ]);
    },
  });
  return (
    <section className="workflow" aria-label={translate('Ločen pregled inventarja')}>
      <h3>{translate('Ločen pregled interpretacije inventarja')}</h3>
      <p>
        {translate(
          'Najprej preglej izvirno dokazilo. Za izračun izberi nov osnovni račun, ki že vsebuje ta vir. Context veže iste kategorije, razloge, pravila in dejanske postavke.',
        )}
      </p>
      <Notice>
        {translate(
          'Popolnost profila in celotna življenjska doba se določita pri računu. Sprejeta interpretacija inventarja ne odobri količin, povezav ali numeričnih faktorjev.',
        )}
      </Notice>
      {!base && (
        <Button variant="outline" disabled={read.isPending} onClick={() => read.mutate()}>
          {translate('Odpri Context za pregled inventarja')}
        </Button>
      )}
      <ErrorNotice error={read.error ?? save.error} />
      {save.isSuccess && !base && (
        <Notice>
          {translate(
            'Revizija Contexta je shranjena. Pri zamrznitvi se preverita točen trenutni pregled in dostop do vseh virov.',
          )}
        </Notice>
      )}
      {base && (
        <>
          <Field label={translate('Izhodiščni Context')} name="inventory-context-previous">
            <select
              id="inventory-context-previous"
              value={fields.previousContextId}
              onChange={(e) => {
                const old = base.resource?.payload.contexts.find((c) => c.id === e.target.value);
                setFields(
                  old
                    ? {
                        previousContextId: old.id,
                        intervention: old.intervention_type,
                        boundary: old.physical_boundary,
                        use: old.functional_equivalent.use,
                        country: old.site_location.country,
                        location: old.site_location.label,
                      }
                    : { ...fields, previousContextId: '' },
                );
                setReviewed(false);
              }}
            >
              <option value="">{translate('Nov Context; obstoječi zapisi ostanejo')}</option>
              {base.resource?.payload.contexts.map((c) => (
                <option key={c.id} value={c.id}>
                  {c.id} · {c.physical_boundary}
                </option>
              ))}
            </select>
          </Field>
          <div className="form-grid">
            <Field label={translate('Vrsta posega')} name="inventory-context-intervention">
              <select
                id="inventory-context-intervention"
                value={fields.intervention}
                onChange={(e) => {
                  setFields({
                    ...fields,
                    intervention: e.target.value as InventoryContextFields['intervention'],
                  });
                  setReviewed(false);
                }}
              >
                <option value="">{translate('Izberi dejansko vrsto')}</option>
                <option value="new">{translate('Nova stavba')}</option>
                <option value="existing">{translate('Obstoječa stavba')}</option>
                <option value="extension">{translate('Prizidava')}</option>
                <option value="refurbishment">{translate('Prenova')}</option>
              </select>
            </Field>
            <Field label={translate('Fizična meja inventarja')} name="inventory-context-boundary">
              <input
                id="inventory-context-boundary"
                value={fields.boundary}
                onChange={(e) => {
                  setFields({ ...fields, boundary: e.target.value });
                  setReviewed(false);
                }}
              />
            </Field>
            <Field label={translate('Funkcionalni namen')} name="inventory-context-use">
              <input
                id="inventory-context-use"
                value={fields.use}
                onChange={(e) => {
                  setFields({ ...fields, use: e.target.value });
                  setReviewed(false);
                }}
              />
            </Field>
            <Field label={translate('Država inventarja')} name="inventory-context-country">
              <input
                id="inventory-context-country"
                readOnly={!!fields.previousContextId}
                value={fields.country}
                onChange={(e) => {
                  setFields({ ...fields, country: e.target.value });
                  setReviewed(false);
                }}
              />
            </Field>
            <Field label={translate('Opis lokacije inventarja')} name="inventory-context-location">
              <input
                id="inventory-context-location"
                readOnly={!!fields.previousContextId}
                value={fields.location}
                onChange={(e) => {
                  setFields({ ...fields, location: e.target.value });
                  setReviewed(false);
                }}
              />
            </Field>
          </div>
          <Field
            label={translate('Razlog interpretacije inventarja')}
            name="inventory-context-reason"
          >
            <textarea
              id="inventory-context-reason"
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
              onChange={(e) => setReviewed(e.target.checked)}
            />
            {translate(
              'Preveril sem celoten popis skupin, pripete postavke, manjkajoče podatke in utemeljene izjeme.',
            )}
          </label>
          <div className="button-row">
            <Button
              variant="outline"
              disabled={save.isPending || !reason.trim()}
              onClick={() => save.mutate('candidate')}
            >
              {translate('Shrani osnutek Contexta')}
            </Button>
            <Button
              disabled={save.isPending || !reviewed || !reason.trim()}
              onClick={() => save.mutate('accepted')}
            >
              {translate('Preglej in sprejmi interpretacijo inventarja')}
            </Button>
          </div>
          <p>
            {translate(
              'Za sprejem je potrebno dovoljenje za pregled. Ta zahteva ne sprejme izvirnega dokazila namesto njegovega ločenega pregleda.',
            )}
          </p>
          <Button
            variant="quiet"
            onClick={() => {
              setBase(null);
              setReviewed(false);
              prepared.reset();
            }}
          >
            {translate('Zapri namero Contexta')}
          </Button>
        </>
      )}
    </section>
  );
}
