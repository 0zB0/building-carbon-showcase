import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { Link, useSearchParams } from 'react-router';
import { useInfiniteQuery, useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base, WaterCycleRt, WholeLife } from '@building-carbon/contracts';
import { parseTransportJSON } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { validateContract } from '../api/client';
import { useDatasets } from '../data';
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
import { WaterCycleAttribution } from '../components/WaterCycleAttribution';
import { hashRecord, sha256, wholeLifeRecordHash } from '../domain/canonical';
import { ref } from '../domain/inventory';
import { samePin } from '../domain/epdSourceSets';
import {
  attachWaterEvidence,
  freshWaterProject,
  verifyWaterBindingSources,
  verifyWaterModel,
  waterBindRequest,
  waterCycleOptIn,
  waterEvidenceCatalog,
  waterInputAdoption,
  waterResource,
} from '../domain/waterCycles';
import { SubjectReview } from './Sources';

type SourceFile = { name: string; bytes: Uint8Array<ArrayBuffer>; sha: string };
type Command =
  | { kind: 'upload'; bytes: Uint8Array<ArrayBuffer>; etag: string; sha: string; name: string }
  | { kind: 'prepare'; body: WaterCycleRt.PrepareInput; etag: string }
  | { kind: 'attach'; body: Base.ResourceWriteRequest; etag: string }
  | { kind: 'review'; body: WaterCycleRt.ReviewInput; modelId: string; etag: string }
  | { kind: 'adopt'; body: WholeLife.ResourceWriteRequest; etag: string }
  | { kind: 'bind'; body: WaterCycleRt.BindInput; modelId: string; etag: string };

export function WaterCycles() {
  useLocale();
  const { project } = useProject(),
    { session } = useApp();
  return <WaterFlow key={`${project.workspace_id}/${project.project_id}/${session.subject}`} />;
}

function WaterFlow() {
  useLocale();
  const { api } = useApp(),
    { project, profile, refresh } = useProject(),
    cache = useQueryClient();
  const [search, setSearch] = useSearchParams();
  const modelId = search.get('water_model') ?? '';
  const enabled = !!profile && waterCycleOptIn(profile);
  const datasets = useDatasets(project);
  const [file, setFile] = useState<SourceFile | null>(null),
    [uploaded, setUploaded] = useState<WaterCycleRt.SourceArtifact | null>(null);
  const [policyId, setPolicyId] = useState(''),
    [buildingId, setBuildingId] = useState(''),
    [reason, setReason] = useState('');
  const [ack, setAck] = useState(false),
    [reviewed, setReviewed] = useState(false),
    [adopted, setAdopted] = useState(false),
    [showSources, setShowSources] = useState(false);
  const [bindAck, setBindAck] = useState(false),
    [binding, setBinding] = useState<WaterCycleRt.Binding | null>(null);
  const [reviews, setReviews] = useState<ReadonlyMap<string, Base.ReviewDecision>>(new Map());
  const [fileError, setFileError] = useState<unknown>(null);
  const fileSelection = useRef(0);
  const intent = usePreparedIntent<Command>();
  const models = useQuery({
    queryKey: ['water-model-context', project.project_id, project.content_hash],
    enabled,
    queryFn: ({ signal }) => waterResource(api, project.project_id, 'operational_models', signal),
    retry: false,
  });
  const policies = useInfiniteQuery({
    queryKey: ['water-policies', project.project_id, profile?.content_hash],
    enabled,
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ signal, pageParam }) =>
      (
        await api.call('listWholeLifePolicies', {
          path: { project_id: project.project_id },
          query: { cursor: pageParam, limit: 50 },
          signal,
        })
      ).data,
    getNextPageParam: (last) => last.next_cursor ?? undefined,
  });
  const choices =
    policies.data?.pages
      .flatMap((p) => p.items)
      .filter((p) => profile && samePin(p.base_methodology_profile_ref, profile)) ?? [];
  const model = useQuery({
    queryKey: ['water-model', project.project_id, modelId],
    enabled: !!modelId,
    queryFn: async ({ signal }) => {
      const value = (await api.call('getWaterCycleModel', { path: { model_id: modelId }, signal }))
        .data;
      await verifyWaterModel(value, project);
      return value;
    },
    retry: false,
  });
  const sourceChecks = useQuery({
    queryKey: [
      'water-binding-sources',
      project.project_id,
      model.data?.content_hash,
      project.content_hash,
    ],
    enabled: showSources && !!model.data,
    queryFn: async ({ signal }) => {
      if (!model.data) throw new Error('Najprej odpri vodni model.');
      const value = (
        await api.call('getWaterCycleBindingSources', { path: { model_id: model.data.id }, signal })
      ).data;
      await verifyWaterBindingSources(value, model.data);
      return value;
    },
    retry: false,
    gcTime: 0,
  });
  const catalog = useQuery({
    queryKey: ['water-evidence-catalog', project.project_id, project.content_hash],
    enabled: !!model.data,
    queryFn: ({ signal }) => waterEvidenceCatalog(api, project, signal),
    retry: false,
  });
  const rootAttached =
    !!model.data &&
    !!catalog.data?.payload.evidence.some((e) => samePin(e, model.data!.root_evidence));
  useEffect(() => {
    setBindAck(false);
  }, [sourceChecks.data]);
  useEffect(() => {
    setReviewed(false);
    setAdopted(false);
    setShowSources(false);
    setBinding(null);
    setReviews(new Map());
  }, [modelId]);

  const act = useMutation({
    mutationFn: async (kind: Command['kind']) => {
      if (!profile || !enabled || !reason.trim() || !ack)
        throw new Error('Izberi veljavni projektni profil, vpiši razlog in potrdi obseg.');
      const command = await intent.prepare(
        {
          kind,
          file: file?.sha,
          uploaded,
          model: model.data?.content_hash,
          policyId,
          buildingId,
          reason,
          reviews: [...reviews.values()],
          sources: sourceChecks.data,
        },
        async () => {
          const opened = await freshWaterProject(api, project, profile.id);
          if (kind === 'upload') {
            if (!file) throw new Error('Najprej izberi izvorno vodno bilanco.');
            return { kind, bytes: file.bytes, sha: file.sha, name: file.name, etag: opened.etag! };
          }
          if (kind === 'prepare') {
            const selected = choices.find((p) => p.id === policyId);
            const actualModels = await waterResource(api, project.project_id, 'operational_models');
            const building = actualModels.current?.payload.buildings.find(
              (b) => b.id === buildingId,
            );
            if (!uploaded || !selected || !building || building.review_state !== 'accepted')
              throw new Error(
                'Izberi shranjeno bilanco, pravilen pravilnik in pregledani opis stavbe.',
              );
            if ((await wholeLifeRecordHash(selected)) !== selected.content_hash)
              throw new Error('Pravilnik nima pravilnega pečata.');
            const body: WaterCycleRt.PrepareInput = {
              source_project: ref(opened.data),
              profile_revision: ref(profile),
              policy_revision: ref(selected),
              building_description_revision: {
                id: building.id,
                content_hash: await wholeLifeRecordHash(building),
              },
              source_artifact: uploaded,
              reason,
            };
            validateContract('water_cycle_rt', 'PrepareInput', body);
            return { kind, body, etag: opened.etag! };
          }
          if (!model.data) throw new Error('Najprej odpri pripeti vodni model.');
          await verifyWaterModel(model.data, opened.data);
          if (!samePin(model.data.profile, profile))
            throw new Error('Model uporablja drug metodološki profil.');
          if (kind === 'attach') {
            const actual = await waterEvidenceCatalog(api, opened.data);
            return {
              kind,
              body: attachWaterEvidence(model.data, actual, reason),
              etag: opened.etag!,
            };
          }
          if (kind === 'review') {
            const evidence = [model.data.root_evidence, ...model.data.support_evidence];
            const exact = evidence.map((e) => reviews.get(e.id));
            if (
              exact.some(
                (r, i) =>
                  !r || r.decision !== 'accepted' || !samePin(r.subject_revision, evidence[i]),
              )
            )
              throw new Error('Najprej posebej preglej izvirnik in vsako podporno dokazilo.');
            const body: WaterCycleRt.ReviewInput = {
              source_project: ref(opened.data),
              model_revision: ref(model.data),
              decision: 'accepted',
              accepted_evidence_review_revisions: await Promise.all(
                exact.map(async (r) => ({
                  id: r!.id,
                  content_hash: (await hashRecord(r!)).content_hash,
                })),
              ),
              reason,
            };
            validateContract('water_cycle_rt', 'ReviewInput', body);
            return { kind, body, modelId: model.data.id, etag: opened.etag! };
          }
          if (kind === 'adopt') {
            const current = await waterResource(api, project.project_id, 'operational_inputs');
            const body = await waterInputAdoption(
              model.data,
              current.slot,
              current.current,
              reason,
            );
            return { kind, body, etag: current.slot.slot_etag };
          }
          if (
            !sourceChecks.data ||
            !bindAck ||
            !samePin(sourceChecks.data.source_project, opened.data)
          )
            throw new Error('Ponovno preberi trenutne odobritve in jih izrecno potrdi.');
          await verifyWaterBindingSources(sourceChecks.data, model.data);
          return {
            kind,
            body: waterBindRequest(model.data, sourceChecks.data, reason),
            modelId: model.data.id,
            etag: opened.etag!,
          };
        },
      );
      const value = command.value;
      if (value.kind === 'upload') {
        const data = (
          await api.call('uploadWaterCycleSource', {
            path: { project_id: project.project_id },
            body: value.bytes,
            ifMatch: value.etag,
            idempotencyKey: command.key,
          })
        ).data;
        if (data.sha256 !== value.sha || data.byte_length !== value.bytes.byteLength)
          throw new Error('Shranjeni izvirnik se ne ujema z izbrano datoteko.');
        return { kind: value.kind, data } as const;
      }
      if (value.kind === 'prepare') {
        const data = (
          await api.call('prepareWaterCycleModel', {
            path: { project_id: project.project_id },
            body: value.body,
            ifMatch: value.etag,
            idempotencyKey: command.key,
          })
        ).data;
        await verifyWaterModel(data, project);
        return { kind: value.kind, data } as const;
      }
      if (value.kind === 'review') {
        const data = (
          await api.call('reviewWaterCycleModel', {
            path: { model_id: value.modelId },
            body: value.body,
            ifMatch: value.etag,
            idempotencyKey: command.key,
          })
        ).data;
        if (
          data.subject.namespace !== 'base' ||
          data.subject.definition !== 'WaterCycleModelRevision' ||
          !samePin(data.subject.revision, value.body.model_revision) ||
          (await wholeLifeRecordHash(data)) !== data.content_hash
        )
          throw new Error('Odobritev interpretacije ne pripada izbranemu vodnemu modelu.');
        return { kind: value.kind, data } as const;
      }
      if (value.kind === 'attach') {
        const data = (
          await api.call('putProjectResource', {
            path: { id: project.project_id, resource_type: 'manual_catalog' },
            body: value.body,
            ifMatch: value.etag,
            idempotencyKey: command.key,
          })
        ).data;
        if (
          data.resource_type !== 'manual_catalog' ||
          data.project_id !== project.project_id ||
          !data.payload.evidence.some((e) => model.data && samePin(e, model.data.root_evidence)) ||
          (await hashRecord(data)).content_hash !== data.content_hash
        )
          throw new Error('Projektno dokazilo ni shranjeno v točnem katalogu.');
        return { kind: value.kind, data } as const;
      }
      if (value.kind === 'adopt')
        return {
          kind: value.kind,
          data: (
            await api.call('putWholeLifeResource', {
              path: { project_id: project.project_id, resource_type: 'operational_inputs' },
              body: value.body,
              ifMatch: value.etag,
              idempotencyKey: command.key,
            })
          ).data,
        } as const;
      const data = (
        await api.call('bindWaterCycleModel', {
          path: { model_id: value.modelId },
          body: value.body,
          ifMatch: value.etag,
          idempotencyKey: command.key,
        })
      ).data;
      if (
        data.project_id !== project.project_id ||
        !samePin(data.prepared_model_revision, value.body.prepared_model_revision) ||
        (await hashRecord(data)).content_hash !== data.content_hash
      )
        throw new Error('Shranjena vezava nima točnega modela in pečata.');
      return { kind: value.kind, data } as const;
    },
    onSuccess: async (result) => {
      intent.reset();
      setBindAck(false);
      setShowSources(false);
      if (result.kind === 'upload') setUploaded(result.data);
      else if (result.kind === 'prepare') {
        const next = new URLSearchParams(search);
        next.set('water_model', result.data.id);
        setSearch(next);
        cache.setQueryData(['water-model', project.project_id, result.data.id], result.data);
      } else if (result.kind === 'attach') {
        await cache.invalidateQueries({ queryKey: ['water-evidence-catalog', project.project_id] });
      } else if (result.kind === 'review') setReviewed(true);
      else if (result.kind === 'adopt') {
        setAdopted(true);
        setShowSources(false);
      } else setBinding(result.data);
      await refresh();
    },
  });

  const availableArtifacts = datasets.flatMap((q) => q.data?.artifacts ?? []);
  const evidence = model.data
    ? [model.data.root_evidence, ...model.data.support_evidence].filter(
        (v, i, all) => all.findIndex((e) => samePin(e, v)) === i,
      )
    : [];
  return (
    <Panel>
      <h2>{t('Voda in ponovna uporaba')}</h2>
      <p>
        {t(
          'Enkrat upoštevaj zunanji dovod in končni odtok. Notranje prenose ohrani kot sledljive poti iste vode.',
        )}
      </p>
      {!enabled && (
        <Notice>
          {t(
            'Za ta potek izberi nenormativni projektni profil z izrecnim pravilom vodnega kroga. Obstoječi rezultati ob spremembi profila ohranijo svoje vire.',
          )}
        </Notice>
      )}
      <Notice>
        {t(
          'Pokritost obsega zunanjo oskrbo in zunanjo obdelavo odpadne vode. Notranje črpanje, obdelava in infrastruktura ostanejo izrecno neopredeljeni vplivi.',
        )}
      </Notice>
      <Field name="water-reason" label={t('Razlog priprave, pregleda ali vezave')}>
        <textarea
          id="water-reason"
          value={reason}
          onChange={(e) => {
            setReason(e.target.value);
            setBindAck(false);
          }}
          disabled={act.isPending}
        />
      </Field>
      <label className="check-line">
        <input
          type="checkbox"
          checked={ack}
          onChange={(e) => setAck(e.target.checked)}
          disabled={act.isPending}
        />
        {t('Pregledal sem obseg in omejitve tega delnega vodnega modela.')}
      </label>
      <h3>{t('1. Izvorna bilanca')}</h3>
      <p>
        {t(
          'Izberi datoteko vodne bilance z zunanjimi dovodi, izgubami, zalogami, notranjimi prenosi in končnim odtokom. Predlog ohrani originalno datoteko ter njene pripete vire.',
        )}
      </p>
      <input
        type="file"
        accept="application/json,.json"
        aria-label={t('Izvorna vodna bilanca')}
        disabled={!enabled || act.isPending}
        onChange={async (e) => {
          const selection = ++fileSelection.current;
          const selected = e.target.files?.[0];
          setFile(null);
          setUploaded(null);
          setFileError(null);
          setAck(false);
          intent.reset();
          if (!selected) return;
          try {
            if (!selected.size || selected.size > 262144)
              throw new Error('Vodni izvirnik mora imeti od 1 do 262144 bajtov.');
            const buffer = await selected.arrayBuffer();
            const bytes = new Uint8Array(buffer);
            validateContract(
              'water_cycle_rt',
              'SourceDocument',
              parseTransportJSON(new TextDecoder('utf-8', { fatal: true }).decode(bytes)),
            );
            const sha = await sha256(buffer);
            if (selection === fileSelection.current) setFile({ name: selected.name, bytes, sha });
          } catch (error) {
            if (selection === fileSelection.current) setFileError(error);
          }
        }}
      />
      <ErrorNotice error={fileError} />
      {file && (
        <p>
          {file.name} · {file.bytes.byteLength}
          {t(' bajtov · ')}
          <Hash value={file.sha} />
        </p>
      )}
      <Button
        disabled={!enabled || !file || !!uploaded || act.isPending || !ack || !reason.trim()}
        onClick={() => act.mutate('upload')}
      >
        {t('Shrani izvirnik')}
      </Button>
      {uploaded && (
        <p role="status">
          {t('Izvirnik je shranjen: ')}
          <Hash value={uploaded.sha256} />
          {t('. Priprava modela je ločen korak.')}
        </p>
      )}
      <h3>{t('2. Opis stavbe in izračunski pravilnik')}</h3>
      {(models.isPending || policies.isPending) && enabled && (
        <Busy>{t('Nalagam projektne vire …')}</Busy>
      )}
      <ErrorNotice error={models.error ?? policies.error} />
      <Field name="water-building" label={t('Pregledani opis stavbe')}>
        <select
          id="water-building"
          value={buildingId}
          onChange={(e) => setBuildingId(e.target.value)}
          disabled={!enabled || act.isPending}
        >
          <option value="">{t('Izberi opis stavbe')}</option>
          {models.data?.current?.payload.buildings
            .filter((b) => b.review_state === 'accepted')
            .map((b, i) => (
              <option key={b.id} value={b.id}>
                {t('Opis stavbe ')}
                {i + 1} · {b.data_nature}
              </option>
            ))}
        </select>
      </Field>
      {enabled &&
        models.isSuccess &&
        !models.data.current?.payload.buildings.some((b) => b.review_state === 'accepted') && (
          <Notice>
            {t(
              'Bilanca ponovne uporabe potrebuje že pregledan opis stavbe iz dejanskega operativnega modela. Dodaj ga med projektne vire. Samostojne zunanje vodne vhode lahko vneseš v operativne vhode spodaj.',
            )}
          </Notice>
        )}
      <Field name="water-policy" label={t('Pravilnik za izbrani profil')}>
        <select
          id="water-policy"
          value={policyId}
          onChange={(e) => setPolicyId(e.target.value)}
          disabled={!enabled || act.isPending}
        >
          <option value="">{t('Izberi pravilnik')}</option>
          {choices.map((p, i) => (
            <option key={p.id} value={p.id}>
              {t('Pravilnik ')}
              {i + 1} · {p.version} · {p.content_hash.slice(0, 12)}
            </option>
          ))}
        </select>
      </Field>
      {policies.hasNextPage && (
        <Button
          variant="outline"
          disabled={policies.isFetchingNextPage}
          onClick={() => {
            void policies.fetchNextPage();
          }}
        >
          {t('Več pravilnikov')}
        </Button>
      )}
      <Button
        disabled={
          !enabled ||
          !uploaded ||
          !policyId ||
          !buildingId ||
          act.isPending ||
          !ack ||
          !reason.trim()
        }
        onClick={() => act.mutate('prepare')}
      >
        {t('Pripravi model bilance')}
      </Button>
      {model.isPending && modelId && <Busy>{t('Preverjam shranjeni vodni model …')}</Busy>}
      <ErrorNotice error={model.error} />
      {model.data && (
        <>
          <h3>{t('3. Pregled bilance in dokazil')}</h3>
          <WaterCycleAttribution key={model.data.content_hash} view={model.data.attribution} />
          <JsonDetails
            value={model.data.source_document}
            title={t('Izvorne poti in pripeti dokazi')}
          />
          <ErrorNotice error={catalog.error} />
          {!rootAttached && (
            <>
              <p>
                {t(
                  'Najprej pripni izvirno bilanco med projektna dokazila. Ta korak ne pomeni odobritve.',
                )}
              </p>
              <Button
                disabled={
                  act.isPending || catalog.isPending || !!catalog.error || !ack || !reason.trim()
                }
                onClick={() => act.mutate('attach')}
              >
                {t('Dodaj izvirno bilanco med projektna dokazila')}
              </Button>
            </>
          )}
          {evidence.map((e, i) => {
            const artifact = samePin(e, model.data!.root_evidence)
              ? {
                  artifact_id: model.data!.source_artifact.artifact_id,
                  content_hash: model.data!.source_artifact.sha256,
                  media_type: model.data!.source_artifact.media_type,
                  redistribution: model.data!.source_artifact.redistribution,
                }
              : availableArtifacts.find(
                  (a) =>
                    a.artifact_id === e.source_document_id &&
                    a.content_hash === e.source_content_hash,
                );
            return (
              <section key={e.id}>
                <h4>{i === 0 ? t('Izvirna bilanca') : t('Podporno dokazilo {0}', { 0: i })}</h4>
                <Hash value={e.content_hash} />
                <JsonDetails value={e} title={t('Preberi dokazilo pred odobritvijo')} />
                {artifact && (i !== 0 || rootAttached) ? (
                  <SubjectReview
                    subject={e}
                    type="evidence_anchor"
                    scope="evidence_anchor"
                    fields={[
                      '/source_document_id',
                      '/source_content_hash',
                      '/locator',
                      '/supported_claim',
                    ]}
                    dependencies={{ definition: 'Evidence', records: [], artifacts: [artifact] }}
                    onReviewed={(r) => {
                      setReviewed(false);
                      setShowSources(false);
                      setReviews((old) => new Map(old).set(e.id, r));
                    }}
                  />
                ) : (
                  <Notice tone="warning">
                    {artifact
                      ? t(
                          'Izvirno bilanco najprej pripni med projektna dokazila z zgornjim gumbom.',
                        )
                      : t(
                          'Metapodatki izvirnika še niso razrešeni v naloženih virih. Najprej odpri njegovo dokazilo v razdelku Viri in dokazila.',
                        )}
                  </Notice>
                )}
              </section>
            );
          })}
          <Button
            disabled={
              act.isPending ||
              !ack ||
              !reason.trim() ||
              evidence.some((e) => reviews.get(e.id)?.decision !== 'accepted')
            }
            onClick={() => act.mutate('review')}
          >
            {t('Potrdi pregled interpretacije bilance')}
          </Button>
          {reviewed && (
            <p role="status">
              {t('Interpretacija ima shranjeno odobritev. Vodni vhodi se objavijo posebej.')}
            </p>
          )}
          <h3>{t('4. Pregled zunanjih vodnih vhodov')}</h3>
          <JsonDetails
            value={model.data.water_input_candidates}
            title={t('Preberi količine, faktorje, obdobja in dokaze zunanjih vhodov')}
          />
          <p>
            {t(
              'Ta korak izrecno potrdi predlagane zunanje dovode in odtoke ter jih shrani med operativne vhode. Drugi obstoječi vhodi se ohranijo.',
            )}
          </p>
          <Button
            disabled={!reviewed || act.isPending || !ack || !reason.trim()}
            onClick={() => act.mutate('adopt')}
          >
            {t('Potrdi in shrani zunanje vodne vhode')}
          </Button>
          {adopted && (
            <p role="status">
              {t(
                'Zunanji vhodi so shranjeni. Za zadnjo vezavo preberi dejanske odobritve s strežnika.',
              )}
            </p>
          )}
          <h3>{t('5. Končne odobritve in vezava')}</h3>
          <Button
            variant="outline"
            disabled={act.isPending || sourceChecks.isFetching}
            onClick={() => {
              setBindAck(false);
              setShowSources(true);
              if (showSources) void sourceChecks.refetch();
            }}
          >
            {t('Prikaži trenutne odobritve')}
          </Button>
          {sourceChecks.isFetching && <Busy>{t('Preverjam trenutne pripete odobritve …')}</Busy>}
          <ErrorNotice error={sourceChecks.error} />
          {showSources &&
            sourceChecks.data &&
            !sourceChecks.isFetching &&
            !sourceChecks.isError && (
              <>
                <p>
                  {sourceChecks.data.water_input_revisions.length}
                  {t(' vodnih vhodov,')} {sourceChecks.data.factor_revisions.length}
                  {t(' faktorjev,')} {sourceChecks.data.review_records.length}
                  {t(' odobritev.')}
                </p>
                <JsonDetails
                  value={sourceChecks.data.review_records}
                  title={t('Preberi dejanske odobritve in njihove razloge')}
                />
                <label className="check-line">
                  <input
                    type="checkbox"
                    checked={bindAck}
                    onChange={(e) => setBindAck(e.target.checked)}
                    disabled={act.isPending}
                  />
                  {t('Pregledal sem te točne odobritve, količine, faktorje in tri projektne vire.')}
                </label>
                <Button
                  disabled={!bindAck || act.isPending || !ack || !reason.trim()}
                  onClick={() => act.mutate('bind')}
                >
                  {sourceChecks.data.current_binding_revision
                    ? t('Shrani novo vezavo')
                    : t('Veži pregledani vodni model')}
                </Button>
              </>
            )}
          {binding && (
            <Notice>
              {t('Vezava je shranjena: ')}
              <Hash value={binding.content_hash} />
              {t('. V razdelku')} <Link to={`../results`}>{t('Izračun')}</Link>
              {t(
                ' izrecno pripravi razširjeni scenarij iz pregledanih trenutnih virov in zaženi izračun.',
              )}
            </Notice>
          )}
        </>
      )}
      {act.isPending && <Busy>{t('Preverjam in shranjujem izbrani korak …')}</Busy>}
      <ErrorNotice error={act.error} />
    </Panel>
  );
}
