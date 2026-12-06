import { t, useLocale, getLocale } from '../i18n';
import { useState } from 'react';
import { useSearchParams } from 'react-router';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, IfcRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/client';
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
  useIntentKey,
} from '../components/ui';
import { DataTable } from '../components/DataTable';
import { ref } from '../domain/inventory';
import { sha256 } from '../domain/canonical';
import {
  identityMappingInput,
  readIfcReplacementDataset,
  replacementConfirmation,
  sameRevision,
  verifyIdentityMapping,
  verifyReplacementPreview,
  verifyReplacementReceipt,
} from '../domain/ifcReplacement';
import type { IfcMappingGroup, IfcReplacementDataset } from '../domain/ifcReplacement';
import { JobPanel } from './Results';

const labels: Record<string, string> = {
  added: 'Dodano',
  removed: 'Odstranjeno',
  quantity_changed: 'Spremenjena izvorna količina',
  geometry_source_changed: 'Spremenjena geometrija',
  name_only: 'Spremenjeno ime',
  unchanged: 'Brez spremembe',
  ambiguous: 'Dvoumna identiteta',
  preserve: 'Ohrani',
  replace_quantity_selections: 'Nov izbor količin',
  replace_mapping: 'Ponovno poveži proizvod',
  replace_mapping_rules: 'Nova pravila povezav',
  remap_scope: 'Ponovno določi obseg',
  remap_lifecycle: 'Ponovno določi življenjski scenarij',
  retire_review: 'Umakni stari pregled',
};

export function IfcReplacement() {
  useLocale();
  const { project, refresh } = useProject(),
    { api } = useApp(),
    cache = useQueryClient(),
    [search, setSearch] = useSearchParams(),
    intent = useIntentKey();
  // This pin belongs to the opened form. A background project refresh must not silently rebase it.
  const [commitCapture, setCommitCapture] = useState<{
      jobId: string;
      preview: IfcRt.ReplacementPreview;
      mapping?: IfcRt.IdentityMappingRevision;
      dataset?: Base.RevisionRef;
    } | null>(null),
    [pin, setPin] = useState<Base.Project | null>(null),
    [datasetId, setDatasetId] = useState(''),
    [file, setFile] = useState<File | null>(null),
    [reason, setReason] = useState(''),
    [lookup, setLookup] = useState('');
  const setStep = (name: string, id: string) => {
    const next = new URLSearchParams(search);
    for (const key of [
      'replacementPrepareJob',
      'replacementPrepared',
      'replacementPreview',
      'replacementMapping',
      'replacementJob',
      'replacementReceipt',
    ])
      next.delete(key);
    next.set(name, id);
    setSearch(next);
  };
  const candidates = useQuery({
    queryKey: ['replacement-old-datasets', pin?.id, pin?.content_hash],
    enabled: !!pin,
    queryFn: async ({ signal }) => {
      const manifests = await Promise.all(
        pin!.active_dataset_revision_refs.map(async (revision) => {
          const manifest = (
            await api.call('getDatasetManifest', { path: { id: revision.id }, signal })
          ).data;
          if (
            !sameRevision(manifest, revision) ||
            manifest.workspace_id !== pin!.workspace_id ||
            manifest.state !== 'accepted'
          )
            throw new Error('Aktivna zbirka se ne ujema z odprto revizijo projekta.');
          return manifest;
        }),
      );
      return Promise.all(
        manifests
          .filter((manifest) =>
            manifest.sections.some(
              (section) => section.kind === 'model_revision' && section.record_count > 0,
            ),
          )
          .map((manifest) =>
            readIfcReplacementDataset(api, ref(manifest), pin!.workspace_id, 'accepted', signal),
          ),
      );
    },
  });
  const old = candidates.data?.find((item) => item.manifest.id === datasetId);
  const prepare = useMutation({
    mutationFn: async () => {
      if (!pin || !old || !file || !reason.trim() || file.size < 1 || file.size > 16 * 1024 * 1024)
        throw new Error('Izberi stari model, novo datoteko do 16 MiB in razlog zamenjave.');
      const options: IfcRt.ReplacementImportOptions = {
        expected_project_revision: ref(pin),
        previous_model_revision: ref(old.models[0]),
        external_processing: 'forbidden',
        reason,
      };
      const bytes = await file.arrayBuffer(),
        sourceHash = await sha256(bytes),
        form = new FormData();
      form.set('file', new Blob([bytes], { type: 'application/octet-stream' }), file.name);
      form.set(
        'options',
        new Blob([JSON.stringify(options)], { type: 'application/json' }),
        'options.json',
      );
      return (
        await api.call('prepareIfcReplacementImport', {
          path: { project_id: pin.project_id },
          body: form,
          ifMatch: pin.content_hash,
          idempotencyKey: intent.key({ options, sourceHash }),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setStep('replacementPrepareJob', operation.job_id);
    },
  });
  const preparedId = search.get('replacementPrepared');
  const prepared = useQuery({
    queryKey: ['replacement-prepared', project.project_id, preparedId],
    enabled: !!preparedId,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getImportPreview', { path: { id: preparedId! }, signal }))
        .data;
      if (
        value.id !== preparedId ||
        value.project_id !== project.project_id ||
        value.workspace_id !== project.workspace_id
      )
        throw new Error('Pripravljeni vir pripada drugemu projektu.');
      return value;
    },
  });
  const createPreview = useMutation({
    mutationFn: async () => {
      const value = prepared.data;
      if (
        !pin ||
        !old ||
        !value?.dataset_revision_ref ||
        !sameRevision(value.project_revision, ref(pin))
      )
        throw new Error(
          'Pripravljeni vir zahteva isti izrecno izbrani stari model in revizijo projekta.',
        );
      const body: IfcRt.ReplacementPreviewInput = {
        import_id: value.id,
        expected_project_revision: value.project_revision,
        prepared_dataset_revision: value.dataset_revision_ref,
        previous_model_revision: ref(old.models[0]),
      };
      const result = (
        await api.call('createIfcReplacementPreview', {
          path: { project_id: pin.project_id },
          body,
          ifMatch: value.project_revision.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
      await verifyReplacementPreview(result, project, body);
      return result;
    },
    onSuccess: (value) => {
      intent.reset();
      setStep('replacementPreview', value.id);
    },
  });
  const previewId = search.get('replacementPreview');
  const preview = useQuery({
    queryKey: ['replacement-preview', project.project_id, previewId],
    enabled: !!previewId,
    queryFn: async ({ signal }) => {
      const value = (
        await api.call('getIfcReplacementPreview', { path: { id: previewId! }, signal })
      ).data;
      if (value.id !== previewId) throw new Error('Vrnjeni predogled nima izbrane oznake.');
      await verifyReplacementPreview(value, project);
      return value;
    },
  });
  const receiptId = search.get('replacementReceipt');
  const receipt = useQuery({
    queryKey: [
      'replacement-receipt',
      project.project_id,
      receiptId,
      commitCapture?.dataset?.content_hash,
    ],
    enabled: !!receiptId,
    queryFn: async ({ signal }) => {
      const value = (
        await api.call('getIfcReplacementReceipt', { path: { id: receiptId! }, signal })
      ).data;
      const capture = commitCapture?.jobId === receiptId ? commitCapture : null;
      await verifyReplacementReceipt(
        value,
        project,
        capture?.preview,
        capture?.mapping,
        receiptId!,
      );
      if (capture?.dataset && !sameRevision(value.dataset_revision, capture.dataset))
        throw new Error('Potrdilo ne pripada rezultatu izbranega opravila zamenjave.');
      return value;
    },
  });
  return (
    <>
      <Panel>
        <h2>{t('Zamenjaj obstoječi model IFC')}</h2>
        <p>
          {t(
            'Primerjaj novi model s starim. Količine, proizvodi in vključitev postavk se prenesejo šele po pregledu prikazanega načrta.',
          )}
        </p>
        {!pin && (
          <Button
            variant="outline"
            onClick={() => {
              setPin(project);
              setDatasetId('');
            }}
          >
            {t('Začni zamenjavo modela')}
          </Button>
        )}
        {pin && (
          <>
            <p>
              {t('Odprta revizija projekta: ')}
              <Hash value={pin.content_hash} />
            </p>
            {project.content_hash !== pin.content_hash && (
              <Notice tone="warning">
                {t(
                  'Projekt se je med urejanjem spremenil. Vnos in prvotna revizija sta ohranjena; pred novim poskusom preveri spremembe.',
                )}
              </Notice>
            )}
            <form
              className="form-grid"
              onSubmit={(event) => {
                event.preventDefault();
                prepare.mutate();
              }}
            >
              <Field label={t('Model, ki ga zamenjuješ')} name="replacement-old-model">
                <select
                  id="replacement-old-model"
                  required
                  value={datasetId}
                  onChange={(event) => setDatasetId(event.target.value)}
                >
                  <option value="">{t('Izberi sprejeti model')}</option>
                  {candidates.data?.map((item) => (
                    <option key={item.manifest.id} value={item.manifest.id}>
                      {item.models[0].schema_id} · {item.models[0].model_id} ·{' '}
                      {item.manifest.content_hash.slice(0, 12)}
                    </option>
                  ))}
                </select>
              </Field>
              <Field
                label={t('Nova datoteka IFC ali IFCZIP')}
                name="replacement-file"
                hint={t('Največ 16 MiB. Izvirnik ostane shranjen kot dokazilo.')}
              >
                <input
                  id="replacement-file"
                  type="file"
                  accept=".ifc,.ifczip,.zip"
                  required
                  onChange={(event) => setFile(event.target.files?.[0] ?? null)}
                />
              </Field>
              <Field label={t('Razlog zamenjave')} name="replacement-reason">
                <textarea
                  id="replacement-reason"
                  required
                  value={reason}
                  onChange={(event) => setReason(event.target.value)}
                />
              </Field>
              <div className="button-row">
                <Button type="submit" disabled={!old || prepare.isPending}>
                  {t('Pripravi novi model')}
                </Button>
                <Button
                  type="button"
                  variant="outline"
                  disabled={prepare.isPending}
                  onClick={() => {
                    setPin(null);
                    setFile(null);
                  }}
                >
                  {t('Zapri osnutek')}
                </Button>
              </div>
            </form>
            {candidates.isPending && <Busy>{t('Berem vse pripete modelne zapise …')}</Busy>}
          </>
        )}
        <ErrorNotice
          error={
            candidates.error ??
            prepare.error ??
            prepared.error ??
            createPreview.error ??
            preview.error ??
            receipt.error
          }
        />
        {search.get('replacementPrepareJob') && (
          <JobPanel
            jobId={search.get('replacementPrepareJob')!}
            onResult={(job) => {
              if (job.result) setStep('replacementPrepared', job.result.resource_id);
            }}
          />
        )}
        {prepared.data && (
          <>
            <h3>{t('Nova datoteka je pripravljena')}</h3>
            <p>
              {t('Priprava še ni zamenjala aktivnega modela. Odpri primerjavo in določi prenose.')}
            </p>
            {prepared.data.issues.map((issue, i) => (
              <Notice key={i} tone={issue.severity === 'info' ? 'info' : 'warning'}>
                {issue.detail} {issue.allowed_next_action}
              </Notice>
            ))}
            <Button
              disabled={
                !pin || !old || !prepared.data.dataset_revision_ref || createPreview.isPending
              }
              onClick={() => createPreview.mutate()}
            >
              {t('Primerjaj s starim modelom')}
            </Button>
          </>
        )}
        <details>
          <summary>{t('Ponovno odpri obstoječo zamenjavo')}</summary>
          <Field label={t('Oznaka predogleda ali potrdila')} name="replacement-lookup">
            <input
              id="replacement-lookup"
              value={lookup}
              onChange={(event) => setLookup(event.target.value)}
            />
          </Field>
          <div className="button-row">
            <Button
              variant="outline"
              disabled={!lookup.trim()}
              onClick={() => setStep('replacementPreview', lookup.trim())}
            >
              {t('Odpri predogled')}
            </Button>
            <Button
              variant="outline"
              disabled={!lookup.trim()}
              onClick={() => setStep('replacementReceipt', lookup.trim())}
            >
              {t('Odpri potrdilo')}
            </Button>
          </div>
        </details>
      </Panel>
      {preview.isPending && previewId && <Busy>{t('Nalagam pripeto primerjavo …')}</Busy>}
      {preview.data && (
        <ReplacementPlan
          key={preview.data.id}
          preview={preview.data}
          onCommitted={(jobId, mapping) => {
            setCommitCapture({ jobId, preview: preview.data!, mapping });
            setStep('replacementJob', jobId);
          }}
        />
      )}
      {search.get('replacementJob') && (
        <JobPanel
          jobId={search.get('replacementJob')!}
          onResult={(job) => {
            if (job.operation === 'import_commit') {
              if (job.result)
                setCommitCapture((previous) =>
                  previous?.jobId === job.id
                    ? {
                        ...previous,
                        dataset: {
                          id: job.result!.resource_id,
                          content_hash: job.result!.content_hash,
                        },
                      }
                    : previous,
                );
              setStep('replacementReceipt', job.id);
              void refresh();
              void cache.invalidateQueries();
            }
          }}
        />
      )}
      {receipt.data && (
        <Panel>
          <h3>{t('Zamenjava je objavljena')}</h3>
          <p>
            {t('Nov model ')}
            <Hash value={receipt.data.model_revision.content_hash} />
            {t(' · nova zbirka')} <Hash value={receipt.data.dataset_revision.content_hash} />
          </p>
          <p>
            {receipt.data.material_use_revisions.length}
            {t(' novih postavk ·')} {receipt.data.quantity_revisions.length}
            {t(' količin ·')} {receipt.data.mapping_revisions.length}
            {t(' povezav · ')}
            {receipt.data.review_revisions.length} {t('novih pregledov.')}
          </p>
          <p>
            {t(
              'Prejšnji scenariji in izračuni ohranijo svoje revizije. Za novi model pripravi nov scenarij in izračun.',
            )}
          </p>
          <JsonDetails value={receipt.data} />
        </Panel>
      )}
    </>
  );
}

function ReplacementPlan({
  preview,
  onCommitted,
}: {
  preview: IfcRt.ReplacementPreview;
  onCommitted(jobId: string, mapping?: IfcRt.IdentityMappingRevision): void;
}) {
  useLocale();
  const { project, profile } = useProject(),
    { api } = useApp(),
    [search, setSearch] = useSearchParams(),
    intent = useIntentKey();
  const [groups, setGroups] = useState<IfcMappingGroup[]>([]),
    [reason, setReason] = useState(''),
    [evidenceAck, setEvidenceAck] = useState<string[]>([]),
    [subjectAck, setSubjectAck] = useState<string[]>([]),
    [reviewReason, setReviewReason] = useState(''),
    [commitReason, setCommitReason] = useState(''),
    [retired, setRetired] = useState<string[]>([]),
    [discard, setDiscard] = useState(false),
    [issuesAck, setIssuesAck] = useState<string[]>([]);
  const records = useQuery({
    queryKey: ['replacement-plan-records', preview.id, preview.preview_hash],
    queryFn: async ({ signal }) => {
      const [old, next] = await Promise.all([
        readIfcReplacementDataset(
          api,
          preview.previous_dataset_revision,
          preview.workspace_id,
          'accepted',
          signal,
        ),
        readIfcReplacementDataset(
          api,
          preview.prepared_dataset_revision,
          preview.workspace_id,
          'prepared',
          signal,
        ),
      ]);
      let resource: Base.RevisionedResource | null = null;
      try {
        resource = (
          await api.call('getProjectResource', {
            path: { id: preview.project_id, resource_type: 'quantity_selections' },
            signal,
          })
        ).data;
      } catch (error) {
        if (!(error instanceof ApiError && error.status === 404)) throw error;
      }
      const expected = preview.active_roots.find(
        (root) => root.namespace === 'base' && root.slot_kind === 'resource.quantity_selections',
      );
      if (
        (expected && (!resource || !sameRevision(resource, expected.revision))) ||
        (!expected && resource)
      )
        throw new Error(
          'Izbor količin se je po pripravi primerjave spremenil. Osnutek ostane ohranjen.',
        );
      if (
        resource &&
        (resource.project_id !== preview.project_id ||
          resource.workspace_id !== preview.workspace_id)
      )
        throw new Error('Izbor količin pripada drugemu projektu.');
      return {
        old,
        next,
        selection: resource?.resource_type === 'quantity_selections' ? resource : null,
      };
    },
  });
  const mappingId = search.get('replacementMapping');
  const mapping = useQuery({
    queryKey: ['replacement-identity', preview.id, mappingId],
    enabled: !!mappingId,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getIfcIdentityMapping', { path: { id: mappingId! }, signal }))
        .data;
      if (value.id !== mappingId) throw new Error('Vrnjeni načrt prenosa nima izbrane oznake.');
      await verifyIdentityMapping(value, preview);
      return value;
    },
  });
  const selectMapping = (value: IfcRt.IdentityMappingRevision) => {
    const next = new URLSearchParams(search);
    next.set('replacementMapping', value.id);
    setSearch(next);
    setEvidenceAck([]);
    setSubjectAck([]);
    intent.reset();
  };
  const propose = useMutation({
    mutationFn: async () => {
      if (!records.data) throw new Error('Najprej preberi vse izvorne zapise.');
      const body = identityMappingInput(
        preview,
        records.data.old,
        records.data.next,
        groups,
        reason,
        mapping.data ? ref(mapping.data) : null,
      );
      const value = (
        await api.call('proposeIfcIdentityMapping', {
          path: { id: preview.id },
          body,
          ifMatch: preview.preview_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
      await verifyIdentityMapping(value, preview);
      return value;
    },
    onSuccess: selectMapping,
  });
  const confirm = useMutation({
    mutationFn: async () => {
      if (!mapping.data) throw new Error('Najprej pripravi načrt prenosa.');
      const body = replacementConfirmation(mapping.data, evidenceAck, subjectAck, reviewReason);
      const value = (
        await api.call('confirmIfcIdentityMapping', {
          path: { id: mapping.data.id },
          body,
          ifMatch: mapping.data.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
      await verifyIdentityMapping(value, preview);
      return value;
    },
    onSuccess: selectMapping,
  });
  const commit = useMutation({
    mutationFn: async () => {
      if (mapping.data && mapping.data.status !== 'confirmed')
        throw new Error('Potrdi novi načrt prenosa.');
      if (!mapping.data && !discard)
        throw new Error(
          'Zamenjava brez prenosa zahteva izrecno dovoljenje za umik starih povezav.',
        );
      const body: IfcRt.ReplacementCommitInput = {
        preview_hash: preview.preview_hash,
        confirmed_mapping_revision: mapping.data ? ref(mapping.data) : null,
        discard_unmapped_bindings: discard,
        retire_resource_revisions: preview.active_roots
          .filter((root) => retired.includes(root.revision.content_hash))
          .map((root) => root.revision),
        acknowledged_issue_codes: issuesAck,
        reason: commitReason,
      };
      return (
        await api.call('commitIfcReplacement', {
          path: { id: preview.id },
          body,
          ifMatch: preview.source_project_revision.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      onCommitted(operation.job_id, mapping.data);
    },
  });
  const expired = Date.parse(preview.expires_at) <= Date.now();
  return (
    <Panel>
      <h3>{t('Pregled sprememb in prenosa')}</h3>
      <p>
        {t('Primerjava ')}
        <Hash value={preview.preview_hash} /> ·{' '}
        {new Date(preview.expires_at).toLocaleString(getLocale())}
      </p>
      {(expired || project.content_hash !== preview.source_project_revision.content_hash) && (
        <Notice tone="warning">
          {t(
            'Primerjava je potekla ali je projekt spremenjen. Vnos je ohranjen; nova primerjava mora zajeti aktualno stanje.',
          )}
        </Notice>
      )}
      <p>
        {Object.entries(preview.counts)
          .map(([key, value]) => `${labels[key]}: ${value}`)
          .join(' · ')}
      </p>
      <DataTable
        caption={t('Spremembe elementov IFC')}
        data={preview.changes}
        columns={[
          {
            key: 'old',
            title: 'Prejšnji element',
            value: (item) => item.source_name ?? item.source_element_revision?.id ?? '—',
          },
          {
            key: 'new',
            title: 'Novi element',
            value: (item) => item.target_name ?? item.target_element_revision?.id ?? '—',
          },
          {
            key: 'changes',
            title: 'Spremembe',
            value: (item) => item.change_types.map((key) => labels[key]).join(', '),
          },
          {
            key: 'proof',
            title: 'Geometrija',
            value: (item) => (item.geometry_state === 'known' ? 'Znana' : 'Nerazrešena'),
          },
        ]}
      />
      {preview.issues.map((issue) => (
        <label className="check-label" key={issue.code}>
          <input
            type="checkbox"
            disabled={issue.severity === 'blocking'}
            checked={issuesAck.includes(issue.code)}
            onChange={(event) => toggle(setIssuesAck, issue.code, event.target.checked)}
          />
          <span>
            {issue.detail} {issue.allowed_next_action}
          </span>
        </label>
      ))}
      <ErrorNotice
        error={records.error ?? mapping.error ?? propose.error ?? confirm.error ?? commit.error}
      />
      {records.isPending && (
        <Busy>{t('Berem vse stare in nove postavke, količine ter dokazila …')}</Busy>
      )}
      {records.data && (
        <>
          <h4>{t('Izrecne povezave med postavkami')}</h4>
          <p>
            {t(
              'Ista oznaka IFC je predlog identitete. Razdelitev in združitev zahtevata strežniško dokazano geometrijsko particijo; uteži se ne vpisujejo ročno.',
            )}
          </p>
          {groups.map((group, index) => (
            <GroupEditor
              key={group.id}
              index={index}
              group={group}
              old={records.data.old}
              next={records.data.next}
              selection={records.data.selection}
              scopeRules={profile?.element_scope_rule_ids ?? []}
              onChange={(value) =>
                setGroups((items) => items.map((item) => (item.id === value.id ? value : item)))
              }
              onRemove={() => setGroups((items) => items.filter((item) => item.id !== group.id))}
            />
          ))}
          <Button
            variant="outline"
            onClick={() =>
              setGroups((items) => [
                ...items,
                {
                  id: crypto.randomUUID(),
                  kind: 'one_to_one',
                  source_material_use_revisions: [],
                  target_material_use_revisions: [],
                  source_quantity_revisions: [],
                  target_quantity_revisions: [],
                  quantity_mode: 'target_source_qto',
                  transfer_product_mapping: false,
                  target_inclusion: 'included',
                  evidence_refs: [],
                  reason: '',
                },
              ])
            }
          >
            {t('Dodaj povezavo postavk')}
          </Button>
          <Field label={t('Utemeljitev celotnega načrta')} name="replacement-plan-reason">
            <textarea
              id="replacement-plan-reason"
              required
              value={reason}
              onChange={(event) => setReason(event.target.value)}
            />
          </Field>
          <Button
            disabled={!groups.length || !reason.trim() || propose.isPending || expired}
            onClick={() => propose.mutate()}
          >
            {t('Pripravi pregledljiv načrt prenosa')}
          </Button>
        </>
      )}
      {mapping.data && (
        <section aria-label={t('Načrt prenosa IFC')}>
          <h4>{t('Načrt za ločen pregled')}</h4>
          <State value={mapping.data.status} />
          <p>
            {mapping.data.material_uses.length}
            {t(' postavk · ')}
            {mapping.data.quantity_selections.length} {t('izborov količin · ')}
            {mapping.data.mapping_rules.length}
            {t(' pravil ·')} {mapping.data.resource_replacements.length}
            {t(' novih virov.')}
          </p>
          {mapping.data.partition_proofs.map((proof) => (
            <Notice key={proof.group_id} tone={proof.state === 'verified' ? 'info' : 'warning'}>
              {proof.state === 'verified'
                ? t('Geometrijska particija preverjena.')
                : t('Geometrijska particija ni razrešena.')}{' '}
              {t(proof.reason)}
            </Notice>
          ))}
          <DataTable
            caption={t('Nove številčne razlage in povezave')}
            data={mapping.data.transfers}
            columns={[
              {
                key: 'type',
                title: 'Predmet',
                value: (item) =>
                  item.subject_type === 'quantity_observation' ? 'Količina' : 'Povezava proizvoda',
              },
              {
                key: 'value',
                title: 'Nova vrednost',
                value: (item) =>
                  'quantity_semantics' in item.subject
                    ? `${item.subject.value ?? '?'} ${item.subject.unit?.unit_id ?? ''}`
                    : item.subject.product_revision.id,
              },
              { key: 'reason', title: 'Izpeljava', value: (item) => item.derivation },
            ]}
          />
          {mapping.data.status === 'proposed' && (
            <>
              <h4>{t('1. Potrdi vsako zahtevano dokazilo')}</h4>
              {mapping.data.required_evidence_hashes.map((hash) => {
                const evidence = mapping.data!.evidence.find((item) => item.content_hash === hash);
                return (
                  <label className="check-label" key={hash}>
                    <input
                      type="checkbox"
                      checked={evidenceAck.includes(hash)}
                      onChange={(event) => toggle(setEvidenceAck, hash, event.target.checked)}
                    />
                    <span>
                      {evidence?.supported_claim ?? t('Dokazilo')} · <Hash value={hash} />
                      {evidence && <JsonDetails value={evidence} />}
                    </span>
                  </label>
                );
              })}
              <h4>{t('2. Potrdi vsako novo količino ali povezavo')}</h4>
              {mapping.data.required_transfer_subject_hashes.map((hash) => {
                const transfer = mapping.data!.transfers.find(
                  (item) => item.subject_revision.content_hash === hash,
                );
                return (
                  <label className="check-label" key={hash}>
                    <input
                      type="checkbox"
                      checked={subjectAck.includes(hash)}
                      onChange={(event) => toggle(setSubjectAck, hash, event.target.checked)}
                    />
                    <span>
                      {transfer?.derivation ?? t('Nova razlaga postavke')} · <Hash value={hash} />
                      {transfer && <JsonDetails value={transfer.subject} />}
                    </span>
                  </label>
                );
              })}
              <Field label={t('Razlog potrditve pregledovalca')} name="replacement-review-reason">
                <textarea
                  id="replacement-review-reason"
                  value={reviewReason}
                  onChange={(event) => setReviewReason(event.target.value)}
                />
              </Field>
              <p>{t('Za potrditev sta potrebni vlogi urejevalca in pregledovalca.')}</p>
              <Button
                disabled={
                  !reviewReason.trim() ||
                  confirm.isPending ||
                  expired ||
                  evidenceAck.length !== mapping.data.required_evidence_hashes.length ||
                  subjectAck.length !== mapping.data.required_transfer_subject_hashes.length
                }
                onClick={() => confirm.mutate()}
              >
                {t('Potrdi pregledani načrt')}
              </Button>
            </>
          )}
          <JsonDetails value={mapping.data} />
        </section>
      )}
      {(mapping.data?.status === 'confirmed' || !mapping.data) && (
        <>
          <h4>{t('Objava novega modela')}</h4>
          <p>
            {t(
              'Preglej vpliv na trenutne vire. Označi samo vire, ki jih želiš izrecno umakniti; neprenesene povezave zahtevajo posebej označeno dovoljenje.',
            )}
          </p>
          {!mapping.data && (
            <Notice tone="warning">
              {t(
                'Ni potrjenega načrta prenosa. Objava bo ustvarila novi model brez samodejnega sprejema količin ali povezav proizvodov.',
              )}
            </Notice>
          )}
          {preview.active_roots.map((root) => (
            <label
              className="check-label"
              key={`${root.namespace}:${root.slot_kind}:${root.slot_id}`}
            >
              <input
                type="checkbox"
                disabled={root.disposition === 'preserve'}
                checked={retired.includes(root.revision.content_hash)}
                onChange={(event) =>
                  toggle(setRetired, root.revision.content_hash, event.target.checked)
                }
              />
              <span>
                {root.slot_kind.replace('resource.', '')} · {t(labels[root.disposition])} ·{' '}
                <Hash value={root.revision.content_hash} />
                {root.disposition !== 'preserve' && t(' · Označi za izrecen umik')}
              </span>
            </label>
          ))}
          <label className="check-label">
            <input
              type="checkbox"
              checked={discard}
              onChange={(event) => setDiscard(event.target.checked)}
            />
            {t('Dovoljujem umik starih povezav, ki niso zajete v potrjenem načrtu.')}
          </label>
          <Field label={t('Razlog končne objave')} name="replacement-commit-reason">
            <textarea
              id="replacement-commit-reason"
              value={commitReason}
              onChange={(event) => setCommitReason(event.target.value)}
            />
          </Field>
          <Button
            disabled={
              !commitReason.trim() ||
              commit.isPending ||
              expired ||
              (!mapping.data && !discard) ||
              preview.issues.some(
                (issue) => issue.severity === 'blocking' || !issuesAck.includes(issue.code),
              )
            }
            onClick={() => commit.mutate()}
          >
            {t('Objavi zamenjavo modela')}
          </Button>
        </>
      )}
    </Panel>
  );
}

function toggle(
  set: (update: (items: string[]) => string[]) => void,
  value: string,
  selected: boolean,
) {
  set((items) =>
    selected ? [...new Set([...items, value])] : items.filter((item) => item !== value),
  );
}

function GroupEditor({
  group,
  index,
  old,
  next,
  selection,
  scopeRules,
  onChange,
  onRemove,
}: {
  group: IfcMappingGroup;
  index: number;
  old: IfcReplacementDataset;
  next: IfcReplacementDataset;
  selection: Extract<Base.RevisionedResource, { resource_type: 'quantity_selections' }> | null;
  scopeRules: readonly string[];
  onChange(group: IfcMappingGroup): void;
  onRemove(): void;
}) {
  useLocale();
  const prefix = `replacement-group-${index}`,
    update = (value: Partial<IfcMappingGroup>) => onChange({ ...group, ...value });
  const title = (data: IfcReplacementDataset, material: Base.MaterialUseRevision) => {
    const element = data.elements.find((item) => item.id === material.element_revision_id);
    return `${element?.ifc_class ?? 'Postavka'} · ${element?.global_id ?? material.id} · ${material.inclusion}`;
  };
  const sourceQuantity = (material: Base.MaterialUseRevision) => {
    const selected = selection?.payload.selections.find(
      (item) => item.material_use_id === material.id,
    );
    return selected
      ? [...(selection?.payload.observations ?? []), ...old.quantities].find(
          (item) => item.id === selected.quantity_observation_id,
        )
      : old.quantities.find((item) => item.id === material.quantity_observation_id);
  };
  const source = group.source_material_use_revisions.flatMap((pin) =>
      old.materials.filter((item) => sameRevision(pin, item)),
    ),
    target = group.target_material_use_revisions.flatMap((pin) =>
      next.materials.filter((item) => sameRevision(pin, item)),
    );
  const evidence = [
    ...new Map([...old.evidence, ...next.evidence].map((item) => [item.id, item])).values(),
  ];
  return (
    <fieldset className="panel-padding">
      <legend>
        {t('Povezava ')}
        {index + 1}
      </legend>
      <Field label={t('Vrsta povezave')} name={`${prefix}-kind`}>
        <select
          id={`${prefix}-kind`}
          value={group.kind}
          onChange={(event) => update({ kind: event.target.value as IfcMappingGroup['kind'] })}
        >
          <option value="one_to_one">{t('Ena stara → ena nova')}</option>
          <option value="split">{t('Ena stara → več novih')}</option>
          <option value="merge">{t('Več starih → ena nova')}</option>
        </select>
      </Field>
      <Field
        label={t('Prejšnje postavke')}
        name={`${prefix}-source`}
        hint={t('Izberi točne postavke; pri razdelitvi eno, pri združitvi več.')}
      >
        <select
          id={`${prefix}-source`}
          multiple
          value={source.map((item) => item.id)}
          onChange={(event) => {
            const ids = Array.from(event.target.selectedOptions, (option) => option.value);
            update({
              source_material_use_revisions: old.materials
                .filter((item) => ids.includes(item.id))
                .map(ref),
              source_quantity_revisions: [],
            });
          }}
        >
          {old.materials.map((item) => (
            <option key={item.id} value={item.id}>
              {title(old, item)}
            </option>
          ))}
        </select>
      </Field>
      <Field label={t('Nove postavke')} name={`${prefix}-target`}>
        <select
          id={`${prefix}-target`}
          multiple
          value={target.map((item) => item.id)}
          onChange={(event) => {
            const ids = Array.from(event.target.selectedOptions, (option) => option.value);
            update({
              target_material_use_revisions: next.materials
                .filter((item) => ids.includes(item.id))
                .map(ref),
              target_quantity_revisions: [],
            });
          }}
        >
          {next.materials.map((item) => (
            <option key={item.id} value={item.id}>
              {title(next, item)}
            </option>
          ))}
        </select>
      </Field>
      <Field label={t('Vključitev novih postavk')} name={`${prefix}-inclusion`}>
        <select
          id={`${prefix}-inclusion`}
          value={group.target_inclusion}
          onChange={(event) => {
            const included = event.target.value === 'included';
            update({
              target_inclusion: included ? 'included' : 'excluded',
              quantity_mode: included ? 'target_source_qto' : 'none',
              source_quantity_revisions: [],
              target_quantity_revisions: [],
              transfer_product_mapping: false,
            });
          }}
        >
          <option value="included">{t('Vključi v oceno')}</option>
          <option value="excluded">{t('Izrecno izključi')}</option>
        </select>
      </Field>
      {group.target_inclusion === 'included' ? (
        <>
          <Field label={t('Način določitve količin')} name={`${prefix}-quantity-mode`}>
            <select
              id={`${prefix}-quantity-mode`}
              value={group.quantity_mode}
              onChange={(event) =>
                update({
                  quantity_mode: event.target.value as IfcMappingGroup['quantity_mode'],
                  source_quantity_revisions: [],
                  target_quantity_revisions: [],
                })
              }
            >
              <option value="target_source_qto">{t('Izberi izvorne QTO novega modela')}</option>
              <option value="transfer_manual_override">
                {t('Prenesi pregledani ročni popravek starega modela')}
              </option>
            </select>
          </Field>
          {group.quantity_mode === 'target_source_qto'
            ? target.map((material) => {
                const selected = group.target_quantity_revisions.find((pin) =>
                  next.quantities.some(
                    (quantity) =>
                      quantity.id === pin.id &&
                      quantity.subject_id === material.element_revision_id,
                  ),
                );
                return (
                  <Field
                    key={material.id}
                    label={t('Nova izvorna količina: {0}', { 0: title(next, material) })}
                    name={`${prefix}-quantity-${material.id}`}
                  >
                    <select
                      id={`${prefix}-quantity-${material.id}`}
                      value={selected?.id ?? ''}
                      onChange={(event) => {
                        const chosen = next.quantities.find(
                          (item) => item.id === event.target.value,
                        );
                        const byMaterial = new Map(
                          target.map((item) => [
                            item.id,
                            item.id === material.id
                              ? chosen
                              : group.target_quantity_revisions.flatMap((pin) =>
                                  next.quantities.filter(
                                    (quantity) =>
                                      sameRevision(quantity, pin) &&
                                      quantity.subject_id === item.element_revision_id,
                                  ),
                                )[0],
                          ]),
                        );
                        update({
                          target_quantity_revisions: target.flatMap((item) =>
                            byMaterial.get(item.id) ? [ref(byMaterial.get(item.id)!)] : [],
                          ),
                        });
                      }}
                    >
                      <option value="">{t('Izberi točno izvorno QTO')}</option>
                      {next.quantities
                        .filter(
                          (quantity) =>
                            quantity.subject_id === material.element_revision_id &&
                            quantity.method === 'ifc_qto' &&
                            quantity.value_state === 'known' &&
                            quantity.net_gross !== 'unknown',
                        )
                        .map((quantity) => (
                          <option key={quantity.id} value={quantity.id}>
                            {quantity.value ?? '?'} {quantity.unit?.unit_id} ·{' '}
                            {quantity.quantity_semantics} · {quantity.net_gross} ·{' '}
                            {quantity.content_hash.slice(0, 12)}
                          </option>
                        ))}
                    </select>
                  </Field>
                );
              })
            : source.map((material) => {
                const quantity = sourceQuantity(material),
                  chosen =
                    !!quantity &&
                    group.source_quantity_revisions.some((pin) => sameRevision(pin, quantity));
                return (
                  <label className="check-label" key={material.id}>
                    <input
                      type="checkbox"
                      disabled={!quantity || quantity.method !== 'manual_override'}
                      checked={chosen}
                      onChange={(event) => {
                        const chosenIds = new Set(
                          group.source_quantity_revisions.map((pin) => pin.id),
                        );
                        if (event.target.checked && quantity) chosenIds.add(quantity.id);
                        else if (quantity) chosenIds.delete(quantity.id);
                        update({
                          source_quantity_revisions: source.flatMap((item) => {
                            const q = sourceQuantity(item);
                            return q && chosenIds.has(q.id) ? [ref(q)] : [];
                          }),
                        });
                      }}
                    />
                    <span>
                      {title(old, material)} ·{' '}
                      {quantity
                        ? `${quantity.value ?? '?'} ${quantity.unit?.unit_id ?? ''} · ${quantity.method}`
                        : t('Ročni popravek ni na voljo')}
                    </span>
                  </label>
                );
              })}
          <label className="check-label">
            <input
              type="checkbox"
              checked={group.transfer_product_mapping}
              onChange={(event) => update({ transfer_product_mapping: event.target.checked })}
            />
            {t('Ponovno preveri in prenesi povezavo izbranega proizvoda.')}
          </label>
        </>
      ) : (
        <>
          <Field label={t('Razlog izključitve')} name={`${prefix}-exclusion`}>
            <textarea
              id={`${prefix}-exclusion`}
              value={group.exclusion_reason ?? ''}
              onChange={(event) => update({ exclusion_reason: event.target.value })}
            />
          </Field>
          <Field label={t('Pravilo izključitve iz profila')} name={`${prefix}-rule`}>
            <select
              id={`${prefix}-rule`}
              value={group.scope_rule_id ?? ''}
              onChange={(event) => update({ scope_rule_id: event.target.value })}
            >
              <option value="">{t('Izberi dovoljeno pravilo')}</option>
              {scopeRules.map((rule) => (
                <option key={rule} value={rule}>
                  {rule}
                </option>
              ))}
            </select>
          </Field>
        </>
      )}
      <Field label={t('Dokazila za to povezavo')} name={`${prefix}-evidence`}>
        <select
          id={`${prefix}-evidence`}
          multiple
          value={group.evidence_refs.map((pin) => pin.id)}
          onChange={(event) => {
            const ids = Array.from(event.target.selectedOptions, (option) => option.value);
            update({ evidence_refs: evidence.filter((item) => ids.includes(item.id)).map(ref) });
          }}
        >
          {evidence.map((item) => (
            <option key={item.id} value={item.id}>
              {item.supported_claim} · {item.content_hash.slice(0, 12)}
            </option>
          ))}
        </select>
      </Field>
      <Field label={t('Utemeljitev povezave')} name={`${prefix}-reason`}>
        <textarea
          id={`${prefix}-reason`}
          value={group.reason}
          onChange={(event) => update({ reason: event.target.value })}
        />
      </Field>
      <Button variant="outline" onClick={onRemove}>
        {t('Odstrani povezavo ')}
        {index + 1}
      </Button>
    </fieldset>
  );
}
