import { t, useLocale, getLocale } from '../i18n';
import { useState } from 'react';
import { useMutation, useQuery } from '@tanstack/react-query';
import { useSearchParams } from 'react-router';
import type { Base, SourceRt } from '@building-carbon/contracts';
import { useProject } from '../App';
import { useApp } from '../auth';
import {
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
  useIntentKey,
} from '../components/ui';
import { hashRecord } from '../domain/canonical';
import {
  urlImportRequest,
  verifySourceReceipt,
  verifyUrlImportPreview,
} from '../domain/urlSources';
import type { UrlImportKind, UrlSourceRow } from '../domain/urlSources';
import { ImportIssues } from './Inventory';
import { JobPanel } from './Results';
import { ApiError } from '../api/errors';

export function SourceRetrievalDetails({ receipt }: { receipt: SourceRt.Receipt }) {
  useLocale();
  const metadata = receipt.retrieval;
  return (
    <div className="source-retrieval-details">
      <h3>{t('Izvor prenesene datoteke')}</h3>
      <p>
        <a href={metadata.requested_url} target="_blank" rel="noreferrer">
          {metadata.requested_url}
        </a>
      </p>
      {metadata.final_url !== metadata.requested_url && (
        <p>
          {t('Končni naslov:')}{' '}
          <a href={metadata.final_url} target="_blank" rel="noreferrer">
            {metadata.final_url}
          </a>
        </p>
      )}
      <dl className="definition-grid">
        <dt>{t('Preneseno')}</dt>
        <dd>
          <time dateTime={metadata.retrieved_at}>{metadata.retrieved_at}</time>
        </dd>
        <dt>{t('Velikost')}</dt>
        <dd>
          {metadata.byte_length.toLocaleString(getLocale())}
          {t(' B')}
        </dd>
        <dt>{t('Vrsta')}</dt>
        <dd>{metadata.media_type}</dd>
        <dt>{t('SHA-256 izvirnika')}</dt>
        <dd>
          <Hash value={metadata.sha256} />
        </dd>
      </dl>
      <JsonDetails value={receipt} title={t('Potrdilo prenosa in preusmeritve')} />
    </div>
  );
}

export function SourceRetrievalLookup({
  artifact,
}: {
  artifact: Pick<Base.DatasetArtifactRef, 'artifact_id' | 'content_hash' | 'media_type'>;
}) {
  useLocale();
  const { api } = useApp(),
    { project } = useProject();
  const receipt = useQuery({
    queryKey: [
      'source-retrieval-history',
      project.project_id,
      artifact.artifact_id,
      artifact.content_hash,
    ],
    staleTime: 0,
    refetchOnMount: 'always',
    queryFn: async ({ signal }) => {
      try {
        const value = (
          await api.call('getSourceRetrieval', {
            path: { source_id: artifact.artifact_id },
            signal,
          })
        ).data;
        await verifySourceReceipt(value, artifact, project);
        return value;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  if (receipt.error) return <ErrorNotice error={receipt.error} />;
  if (receipt.isPending || receipt.isFetching)
    return <p className="muted">{t('Preverjam izvor prenosa …')}</p>;
  return receipt.data ? <SourceRetrievalDetails receipt={receipt.data} /> : null;
}

export function UrlSources() {
  useLocale();
  const { project, etag, refresh } = useProject(),
    { api } = useApp(),
    intent = useIntentKey();
  const [search, setSearch] = useSearchParams();
  const [pin, setPin] = useState<{ project: Base.Project; etag: string } | null>(null),
    [kind, setKind] = useState<UrlImportKind>('web'),
    [rows, setRows] = useState<UrlSourceRow[]>([{ url: '', expectedHash: '' }]),
    [reason, setReason] = useState(''),
    [ack, setAck] = useState(false),
    [completed, setCompleted] = useState<SourceRt.Receipt[]>([]);
  const scope = pin?.project ?? project;
  function move(name: string | null, value = '') {
    setSearch((old) => {
      const next = new URLSearchParams(old);
      next.delete('urlJob');
      next.delete('urlPreview');
      if (name) next.set(name, value);
      return next;
    });
    setAck(false);
  }
  const capability = useQuery({
    queryKey: ['source-url-capabilities'],
    queryFn: async ({ signal }) =>
      (await api.call('getSourceRetrievalCapabilities', { signal })).data,
  });
  const prepare = useMutation({
    mutationFn: async () => {
      if (!pin || pin.project.project_id !== project.project_id)
        throw new Error('Najprej odpri obrazec za trenutni projekt.');
      const body = urlImportRequest(kind, rows, reason);
      return (
        await api.call('prepareImport', {
          path: { id: pin.project.project_id },
          body,
          ifMatch: pin.etag,
          idempotencyKey: intent.key({ project: pin.project.content_hash, body }),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setCompleted([]);
      move('urlJob', operation.job_id);
    },
  });
  const previewId = search.get('urlPreview');
  const preview = useQuery({
    queryKey: ['url-import-preview', project.project_id, previewId],
    enabled: !!previewId,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getImportPreview', { path: { id: previewId! }, signal })).data;
      if (value.id !== previewId) throw new Error('Strežnik je vrnil drug predogled.');
      await verifyUrlImportPreview(value, scope);
      return value;
    },
  });
  const sources = useQuery({
    queryKey: ['url-import-source-receipts', project.project_id, preview.data?.preview_hash],
    enabled: !!preview.data?.dataset_revision_ref,
    queryFn: async ({ signal }) => {
      const reference = preview.data!.dataset_revision_ref!;
      const manifest = (
        await api.call('getDatasetManifest', { path: { id: reference.id }, signal })
      ).data;
      if (
        manifest.id !== reference.id ||
        manifest.content_hash !== reference.content_hash ||
        manifest.workspace_id !== scope.workspace_id ||
        (await hashRecord(manifest)).content_hash !== manifest.content_hash
      )
        throw new Error('Zbirka izvirnikov se ne ujema s predogledom.');
      const originals = manifest.artifacts.filter((a) =>
        ['source_document', 'source_model'].includes(a.role),
      );
      if (!originals.length || originals.length > 8)
        throw new Error('Predogled nima pričakovanih izvirnikov.');
      return Promise.all(
        originals.map(async (artifact) => {
          const receipt = (
            await api.call('getSourceRetrieval', {
              path: { source_id: artifact.artifact_id },
              signal,
            })
          ).data;
          await verifySourceReceipt(receipt, artifact, scope);
          if (!preview.data!.source_hashes.includes(receipt.source_content_hash))
            throw new Error('Izvirnik ni pripet na ta predogled.');
          return receipt;
        }),
      );
    },
  });
  const commit = useMutation({
    mutationFn: async () => {
      const value = preview.data;
      if (
        !value ||
        !sources.data ||
        !ack ||
        !value.committable ||
        value.project_id !== project.project_id
      )
        throw new Error('Najprej preglej izvirnike in opozorila.');
      const body: Base.CommitRequest = {
        preview_hash: value.preview_hash,
        source_hashes: value.source_hashes,
        acknowledged_issue_codes: [
          ...new Set(value.issues.filter((i) => i.severity !== 'blocking').map((i) => i.code)),
        ],
      };
      return (
        await api.call('commitImport', {
          path: { id: value.id },
          body,
          ifMatch: value.project_revision.content_hash,
          idempotencyKey: intent.key(body),
        })
      ).data;
    },
    onSuccess: (operation) => {
      intent.reset();
      setCompleted(sources.data ?? []);
      move('urlJob', operation.job_id);
    },
  });
  const job = search.get('urlJob');
  return (
    <>
      <Panel>
        <h2>{t('Dodaj vir prek povezave')}</h2>
        <p>
          {t(
            'Javna povezava do izvirnega PDF-ja, strukturirane EPD, IFC-ja ali spletnega besedila. Skupaj največ 16 MiB.',
          )}
        </p>
        {!pin ? (
          <Button
            variant="outline"
            disabled={project.status !== 'active'}
            onClick={() => {
              setPin({ project, etag });
              intent.reset();
              prepare.reset();
            }}
          >
            {t('Odpri uvoz s povezave')}
          </Button>
        ) : (
          <form
            className="form-grid"
            onSubmit={(event) => {
              event.preventDefault();
              prepare.mutate();
            }}
          >
            <Field label={t('Vrsta vira na povezavi')} name="url-source-kind">
              <select
                id="url-source-kind"
                value={kind}
                onChange={(event) => setKind(event.target.value as UrlImportKind)}
              >
                <option value="web">{t('Spletna stran ali besedilo')}</option>
                <option value="epd_pdf">{t('EPD PDF')}</option>
                <option value="openepd">{t('openEPD JSON')}</option>
                <option value="ilcd_epd">{t('ILCD EPD XML')}</option>
                <option value="ifc">{t('IFC')}</option>
              </select>
            </Field>
            <div className="full-width">
              {rows.map((row, index) => (
                <fieldset key={index} className="url-source-row">
                  <legend>
                    {t('Izvirnik ')}
                    {index + 1}
                  </legend>
                  <Field label={t('Povezava {0}', { 0: index + 1 })} name={`url-source-${index}`}>
                    <input
                      id={`url-source-${index}`}
                      type="url"
                      required
                      maxLength={2048}
                      value={row.url}
                      onChange={(event) =>
                        setRows((old) =>
                          old.map((item, i) =>
                            i === index ? { ...item, url: event.target.value } : item,
                          ),
                        )
                      }
                    />
                  </Field>
                  <Field
                    label={t('Pričakovani SHA-256 {0} (neobvezno)', { 0: index + 1 })}
                    name={`url-hash-${index}`}
                  >
                    <input
                      id={`url-hash-${index}`}
                      spellCheck={false}
                      value={row.expectedHash}
                      maxLength={64}
                      onChange={(event) =>
                        setRows((old) =>
                          old.map((item, i) =>
                            i === index ? { ...item, expectedHash: event.target.value } : item,
                          ),
                        )
                      }
                    />
                  </Field>
                  {rows.length > 1 && (
                    <Button
                      type="button"
                      variant="outline"
                      onClick={() => setRows((old) => old.filter((_, i) => i !== index))}
                    >
                      {t('Odstrani povezavo ')}
                      {index + 1}
                    </Button>
                  )}
                </fieldset>
              ))}
              <Button
                type="button"
                variant="outline"
                disabled={rows.length >= 8}
                onClick={() => setRows((old) => [...old, { url: '', expectedHash: '' }])}
              >
                {t('Dodaj povezavo')}
              </Button>
            </div>
            <div className="full-width">
              <Field label={t('Razlog in namen prenosa')} name="url-source-reason">
                <input
                  id="url-source-reason"
                  required
                  maxLength={2000}
                  value={reason}
                  onChange={(event) => setReason(event.target.value)}
                />
              </Field>
              <p className="muted">
                {t(
                  'Spletno besedilo se prebere brez izvajanja skript. Dokazila in številčne podatke pregledaš ločeno.',
                )}
              </p>
              <ErrorNotice error={capability.error ?? prepare.error} />
              {capability.data && !capability.data.available && (
                <Notice>{t('Prenos povezav na tem strežniku še ni na voljo.')}</Notice>
              )}
              <div className="button-row">
                <Button
                  disabled={
                    !capability.data?.available ||
                    prepare.isPending ||
                    project.project_id !== pin.project.project_id
                  }
                >
                  {t('Prenesi in pripravi vir')}
                </Button>
                <Button
                  type="button"
                  variant="outline"
                  disabled={prepare.isPending}
                  onClick={() => setPin(null)}
                >
                  {t('Zapri obrazec')}
                </Button>
              </div>
            </div>
          </form>
        )}
      </Panel>
      {job && (
        <JobPanel
          jobId={job}
          onResult={(operation) => {
            if (operation.operation === 'import_prepare' && operation.result)
              move('urlPreview', operation.result.resource_id);
            else if (operation.operation === 'import_commit') {
              void refresh();
              move(null);
              setPin(null);
            }
          }}
        />
      )}
      <ErrorNotice error={preview.error ?? sources.error} />
      {preview.data && (
        <Panel>
          <h2>{t('Pregled prenesenih izvirnikov')}</h2>
          {(sources.data ?? []).map((receipt) => (
            <SourceRetrievalDetails key={receipt.id} receipt={receipt} />
          ))}
          <ImportIssues issues={preview.data.issues} />
          <label className="check-label">
            <input
              type="checkbox"
              checked={ack}
              onChange={(event) => setAck(event.target.checked)}
            />
            {t('Pregledal sem izvirnike in prikazana opozorila.')}
          </label>
          <ErrorNotice error={commit.error} />
          <Button
            disabled={
              !ack ||
              !sources.data ||
              !preview.data.committable ||
              commit.isPending ||
              Date.parse(preview.data.expires_at) <= Date.now()
            }
            onClick={() => commit.mutate()}
          >
            {t('Pripni prenesene vire')}
          </Button>
        </Panel>
      )}
      {!preview.data && completed.length > 0 && (
        <Panel>
          <h2>{t('Preneseni viri')}</h2>
          {completed.map((receipt) => (
            <SourceRetrievalDetails key={receipt.id} receipt={receipt} />
          ))}
        </Panel>
      )}
    </>
  );
}
