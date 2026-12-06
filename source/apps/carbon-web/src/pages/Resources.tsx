import { t, useLocale } from '../i18n';
import { Truck, Zap } from 'lucide-react';
import { useState } from 'react';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, WholeLife } from '@building-carbon/contracts';
import { parseTransportJSON } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError, validateContract } from '../api/client';
import {
  definitionSchema,
  fieldLabel,
  resolveSchema,
  SchemaFields,
  seed,
} from '../components/SchemaForm';
import type { Schema } from '../components/SchemaForm';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  JsonDetails,
  Notice,
  PageTitle,
  Panel,
  useIntentKey,
  usePreparedIntent,
} from '../components/ui';
import { resourceLabels } from '../data';
import { finalizeBaseRecords } from '../domain/records';
import { hashRecord } from '../domain/canonical';
import { ref } from '../domain/inventory';
import { EnergyAuthoring } from './EnergyAuthoring';
import { PhysicalInputs } from './PhysicalInputs';
import { DeclaredMaintenance } from './DeclaredMaintenance';
import { WaterCycles } from './WaterCycles';

function payloadSchema(type: Base.ResourceType): Schema {
  const union = definitionSchema('base', 'ResourceWriteRequest');
  return (
    union.oneOf?.find((s) => s.properties?.resource_type.const === type)?.properties?.payload ?? {}
  );
}
export function ResourceEditor({ type }: { type: Base.ResourceType }) {
  useLocale();
  const { project, etag, refresh } = useProject(),
    { api, session } = useApp(),
    cache = useQueryClient(),
    prepared = usePreparedIntent<Base.ResourceWriteRequest>();
  const query = useQuery({
    queryKey: ['resource-edit', project.project_id, type, project.id, project.content_hash],
    staleTime: 0,
    refetchOnMount: 'always',
    queryFn: async ({ signal }) => {
      let resource: Base.RevisionedResource | null;
      try {
        resource = (
          await api.call('getProjectResource', {
            path: { id: project.project_id, resource_type: type },
            signal,
          })
        ).data;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) resource = null;
        else throw error;
      }
      if (
        resource &&
        (resource.project_id !== project.project_id ||
          resource.workspace_id !== project.workspace_id ||
          resource.resource_type !== type ||
          (await hashRecord(resource)).content_hash !== resource.content_hash)
      )
        throw new Error('Naloženi vir nima točne projektne, vrstne in vsebinske vezave.');
      const current = (await api.call('getProject', { path: { id: project.project_id }, signal }))
        .data;
      if (
        current.id !== project.id ||
        current.content_hash !== project.content_hash ||
        current.project_id !== project.project_id ||
        current.workspace_id !== project.workspace_id
      )
        throw new Error('Projekt se je med branjem spremenil. Osveži projekt in preglej novi vir.');
      return resource;
    },
  });
  const resourceReady =
    !query.isPending && !query.isFetching && !query.error && query.data !== undefined;
  const [editing, setEditing] = useState(false),
    [value, setValue] = useState<unknown>(),
    [reason, setReason] = useState('');
  const [editBase, setEditBase] = useState<{
    etag: string;
    revision: Base.RevisionRef | null;
    payload: unknown;
  } | null>(null);
  const context = {
    workspaceId: project.workspace_id,
    projectId: project.project_id,
    actor: session.subject,
  };
  const save = useMutation({
    mutationFn: async () => {
      if (!editBase) throw new Error('Najprej odpri pregledano revizijo za urejanje.');
      const command = await prepared.prepare(
        { value, reason, previous: editBase.revision },
        async () => {
          const payload = await finalizeBaseRecords(value, editBase.payload);
          const body = {
            resource_type: type,
            previous_revision: editBase.revision,
            payload,
            reason,
          } as Base.ResourceWriteRequest;
          validateContract('base', 'ResourceWriteRequest', body);
          return body;
        },
      );
      return api.call('putProjectResource', {
        path: { id: project.project_id, resource_type: type },
        body: command.value,
        ifMatch: editBase.etag,
        idempotencyKey: command.key,
      });
    },
    onSuccess: async () => {
      prepared.reset();
      setEditing(false);
      await Promise.all([
        query.refetch(),
        refresh(),
        cache.invalidateQueries({ queryKey: ['resources', project.project_id] }),
      ]);
    },
  });
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{t(resourceLabels[type])}</h2>
          <p>
            {query.data
              ? t('Shranjena revizija {0}', { 0: query.data.version })
              : t('Vir še ni shranjen.')}
          </p>
        </div>
        {!editing && (
          <Button
            variant="outline"
            disabled={project.status !== 'active' || !resourceReady}
            onClick={() => {
              if (!resourceReady) return;
              setEditBase({
                etag,
                revision: query.data ? ref(query.data) : null,
                payload: query.data?.payload,
              });
              setValue(query.data?.payload ?? seed(payloadSchema(type), 'base', context));
              setEditing(true);
            }}
          >
            {query.data ? t('Uredi novo revizijo') : t('Pripravi vnos')}
          </Button>
        )}
      </div>
      {query.isFetching && <Busy />}
      <ErrorNotice
        error={query.error}
        retry={() => {
          void query.refetch();
        }}
      />
      {editing ? (
        <form
          onSubmit={(e) => {
            e.preventDefault();
            save.mutate();
          }}
        >
          {type === 'lifecycle_plan' && (
            <Notice>
              {t(
                'Dodaj samo dokazano opredeljene dogodke, življenjske dobe in poti po koncu uporabe. Prazni seznami pomenijo, da ti vplivi še niso opredeljeni; ne pomenijo ničelnih emisij. Tudi začetni načrt brez teh podatkov shrani z izrecnim razlogom omejitve.',
              )}
            </Notice>
          )}
          <SchemaFields
            schema={payloadSchema(type)}
            family="base"
            value={value}
            onChange={setValue}
            label={t(resourceLabels[type])}
            context={context}
          />
          <Field label={t('Razlog spremembe')} name={`${type}-reason`}>
            <input
              id={`${type}-reason`}
              required
              value={reason}
              onChange={(e) => setReason(e.target.value)}
            />
          </Field>
          <ErrorNotice error={save.error} />
          <div className="button-row">
            <Button disabled={save.isPending || project.status !== 'active'}>
              {t('Shrani novo revizijo')}
            </Button>
            <Button variant="quiet" type="button" onClick={() => setEditing(false)}>
              {t('Prekliči urejanje')}
            </Button>
          </div>
        </form>
      ) : (
        query.data && <JsonDetails value={query.data.payload} title={t('Preberi shranjeni vir')} />
      )}
      {save.isSuccess && !editing && (
        <p className="saved" role="status">
          {t('Nova revizija je shranjena. Obstoječi scenarij ostaja pripet na svoje podatke.')}
        </p>
      )}
      <details className="technical">
        <summary>{t('Uvoz preverjenega pogodbenega podatka')}</summary>
        <p>
          {t('Datoteka vsebuje samo payload tega vira. Pred oddajo se odpre strukturiran obrazec.')}
        </p>
        <input
          type="file"
          accept="application/json,.json"
          aria-label={t('Uvozi {0}', { 0: resourceLabels[type] })}
          disabled={project.status !== 'active' || !resourceReady}
          onChange={async (e) => {
            const file = e.target.files?.[0];
            if (!file || !resourceReady) return;
            try {
              setEditBase({
                etag,
                revision: query.data ? ref(query.data) : null,
                payload: query.data?.payload,
              });
              setValue(parseTransportJSON(await file.text()));
              setEditing(true);
            } catch (error) {
              setValue(undefined);
              save.reset();
              window.alert(error instanceof Error ? error.message : 'Neveljaven JSON.');
            }
          }}
        />
      </details>
    </Panel>
  );
}
export function ResourcePage({
  types,
  title,
}: {
  types: readonly Base.ResourceType[];
  title: string;
}) {
  useLocale();
  const { project } = useProject();
  return (
    <>
      <PageTitle
        eyebrow="Življenjski cikel"
        title={t(title)}
        icon={Truck}
        description={t(
          'Vnesi pregledane aktivnosti, dokaze in meje pokritosti. Neznani podatki ostanejo izrecni.',
        )}
      />
      <Notice>
        {t(
          'Sprememba vira ustvari novo revizijo. Za nov izračun jo je treba pregledano prevzeti v scenarij.',
        )}
      </Notice>
      <PhysicalInputs />
      {types.includes('lifecycle_plan') && <DeclaredMaintenance key={project.project_id} />}
      {types.map((type) => (
        <ResourceEditor key={type} type={type} />
      ))}
      <ExtensionResourceEditors
        types={['transport_inputs', 'lifecycle_inputs', 'systems_equipment']}
      />
    </>
  );
}
export function ExtendedResources({ embedded = false }: { embedded?: boolean }) {
  useLocale();
  return (
    <>
      <PageTitle
        eyebrow="07 / Operativni vplivi"
        embedded={embedded}
        title={t('Energija in voda')}
        icon={Zap}
        tone="amber"
        description={t(
          'Koristna potreba, končna energija in intenzivnost imajo različne količinske osnove.',
        )}
      />
      <Notice>
        {t(
          'Vneseni podatki so pripeti na vir, interval in pregled. Energetski simulator se s tem vnosom ne izvede.',
        )}
      </Notice>
      <PhysicalInputs energyOnly />
      <EnergyAuthoring />
      <WaterCycles />
      <ExtensionResourceEditors
        types={['project_context', 'operational_models', 'operational_inputs', 'systems_equipment']}
      />
    </>
  );
}
export function ExtensionResourceEditors({
  types,
}: {
  types: readonly WholeLife.ExtensionResourceType[];
}) {
  useLocale();
  const { api } = useApp();
  const capabilities = useQuery({
    queryKey: ['ext-capabilities'],
    queryFn: async ({ signal }) =>
      (await api.call('getWholeLifeInputCapabilities', { signal })).data,
  });
  if (capabilities.isPending) return <Busy>{t('Nalagam podporo razširjenim vhodom …')}</Busy>;
  if (capabilities.error)
    return (
      <ErrorNotice
        error={capabilities.error}
        retry={() => {
          void capabilities.refetch();
        }}
      />
    );
  return (
    <>
      {types
        .filter((type) => capabilities.data?.resource_types.includes(type))
        .map((type) => (
          <ExtensionEditor key={type} type={type} />
        ))}
    </>
  );
}
function ExtensionEditor({ type }: { type: WholeLife.ExtensionResourceType }) {
  useLocale();
  const { project, refresh } = useProject(),
    { api, session } = useApp(),
    intent = useIntentKey();
  const [value, setValue] = useState<unknown>(),
    [editing, setEditing] = useState(false),
    [reason, setReason] = useState('');
  const [editBase, setEditBase] = useState<WholeLife.ResourceSlot | null>(null);
  const slot = useQuery({
    queryKey: ['ext-slot', project.project_id, type],
    queryFn: async ({ signal }) =>
      (
        await api.call('getWholeLifeResourceSlot', {
          path: { project_id: project.project_id, resource_type: type },
          signal,
        })
      ).data,
  });
  const revisionId = slot.data?.current_revision?.revision.id;
  const current = useQuery({
    queryKey: ['ext-resource', revisionId],
    enabled: !!revisionId,
    queryFn: async ({ signal }) =>
      (await api.call('getWholeLifeResourceRevision', { path: { id: revisionId! }, signal })).data,
  });
  const payloadUnion = definitionSchema('whole_life', 'ExtensionResourcePayload');
  const resolved = resolveSchema(payloadUnion, 'whole_life').schema;
  const schema =
    resolved.oneOf?.find((s) => s.properties?.resource_type.const === type)?.properties?.payload ??
    {};
  const context = {
    workspaceId: project.workspace_id,
    projectId: project.project_id,
    actor: session.subject,
  };
  const save = useMutation({
    mutationFn: async () => {
      if (!editBase) throw new Error('Najprej preberi trenutni slot.');
      const body = {
        expected_slot_etag: editBase.slot_etag,
        expected_current_revision: editBase.current_revision?.revision ?? null,
        replacement: { resource_type: type, payload: value },
        reason,
      } as WholeLife.ResourceWriteRequest;
      validateContract('whole_life', 'ResourceWriteRequest', body);
      return api.call('putWholeLifeResource', {
        path: { project_id: project.project_id, resource_type: type },
        body,
        ifMatch: editBase.slot_etag,
        idempotencyKey: intent.key(body),
      });
    },
    onSuccess: async () => {
      intent.reset();
      setEditing(false);
      await Promise.all([slot.refetch(), refresh()]);
    },
  });
  return (
    <Panel>
      <div className="panel-heading">
        <div>
          <h2>{fieldLabel(type)}</h2>
          <p>{t('Vsaka sprememba ustvari novo revizijo.')}</p>
        </div>
        <Button
          variant="outline"
          disabled={
            !slot.data ||
            (revisionId !== undefined && !current.data) ||
            !!current.error ||
            project.status !== 'active'
          }
          onClick={() => {
            setEditBase(slot.data ?? null);
            setValue(current.data?.payload ?? seed(schema, 'whole_life', context));
            setEditing(!editing);
          }}
        >
          {editing ? t('Zapri urejanje') : t('Uredi novo revizijo')}
        </Button>
      </div>
      <ErrorNotice error={slot.error ?? current.error} />
      {editing && (
        <form
          onSubmit={(e) => {
            e.preventDefault();
            save.mutate();
          }}
        >
          <SchemaFields
            schema={schema}
            family="whole_life"
            value={value}
            onChange={setValue}
            label={fieldLabel(type)}
            context={context}
          />
          <Field name={`ext-${type}-reason`} label={t('Razlog')}>
            <input
              id={`ext-${type}-reason`}
              required
              value={reason}
              onChange={(e) => setReason(e.target.value)}
            />
          </Field>
          <ErrorNotice error={save.error} />
          <Button disabled={save.isPending}>{t('Shrani novo revizijo')}</Button>
        </form>
      )}
      {current.data && !editing && (
        <JsonDetails value={current.data} title={t('Preberi shranjeno revizijo')} />
      )}
      {save.isSuccess && !editing && <p role="status">{t('Revizija je shranjena.')}</p>}
    </Panel>
  );
}
