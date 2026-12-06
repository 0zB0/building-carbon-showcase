import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import { useMutation } from '@tanstack/react-query';
import type { Base, Quantity } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { Button, Busy, ErrorNotice, Hash, JsonDetails, Notice, Panel } from '../components/ui';
import {
  MATCH_PROMPT_REVISION,
  matchingInput,
  matchingSchemaFor,
  matchingSystem,
  parseMatches,
} from '../domain/epdMatching';
import type { MatchContext, MatchProposal } from '../domain/epdMatching';
import { ref } from '../domain/inventory';
import { sha256 } from '../domain/canonical';
import type { MatchingDraft } from '../domain/workbenchJourney';

export function EpdMatching({
  scenarioId,
  materials,
  quantities,
  products,
  applications,
  inputsReady,
  inputError,
  onChoose,
  draft,
  onDraft,
  automatic = false,
}: {
  scenarioId: string;
  materials: Base.MaterialUseRevision[];
  quantities: Base.QuantityObservation[];
  products: Base.ProductRevision[];
  applications: readonly Base.ApplicationRequirementSet[];
  inputsReady: boolean;
  inputError: unknown;
  onChoose: (materialId: string, productId: string, reason: string) => void;
  draft?: MatchingDraft | null;
  onDraft?: (value: MatchingDraft | null) => void;
  automatic?: boolean;
}) {
  useLocale();
  const { api } = useApp(),
    { project } = useProject();
  const flight = useRef<AbortController | null>(null);
  useEffect(() => () => flight.current?.abort(), []);
  const pins = (items: readonly { id: string; content_hash: string }[]) =>
    items.map(ref).sort((a, b) => a.id.localeCompare(b.id));
  const fingerprint = JSON.stringify([
    project.project_id,
    scenarioId,
    pins(project.active_dataset_revision_refs),
    pins(materials),
    pins(quantities),
    pins(products),
    pins(applications),
  ]);
  const current = useRef(fingerprint);
  current.current = fingerprint;
  const [internalResult, setInternalResult] = useState<MatchingDraft | null>(null);
  const result = onDraft ? draft : internalResult;
  const setResult = (value: MatchingDraft | null) => {
    setInternalResult(value);
    onDraft?.(value);
  };
  const attempted = useRef(new Set<string>());
  const [progress, setProgress] = useState('');
  const suggest = useMutation({
    mutationFn: async () => {
      if (!inputsReady) throw new Error('Počakaj na vse pripete postavke, količine in katalog.');
      const previous = result?.fingerprint === fingerprint ? result : null;
      if (!previous) setResult(null);
      const controller = new AbortController();
      flight.current = controller;
      const signal = controller.signal;
      try {
        const capabilities = await api.epdAiCapabilities(signal);
        if (!capabilities.matching?.local_only)
          throw new Error('Strežnik ne podpira lokalnega povezovanja.');
        if (capabilities.matching.available === false)
          throw new Error(
            'Lokalni model za povezovanje ni dosegljiv. Oblačni nadomestni klic ni dovoljen.',
          );
        const model = capabilities.matching.model;
        const inventories: Quantity.InventorySlot[] = [];
        let cursor: string | undefined;
        do {
          const page = (
            await api.call('listQuantityInventories', {
              path: { project_id: project.project_id },
              query: { limit: 50, ...(cursor ? { cursor } : {}) },
              signal,
            })
          ).data;
          inventories.push(...page.items);
          cursor = page.next_cursor ?? undefined;
          if (inventories.length > 100)
            throw new Error('Več kot 100 inventarjev: najprej omeji projekt.');
        } while (cursor);
        const proposals: MatchProposal[] = [],
          seen = new Set<string>();
        for (const inventory of inventories) {
          const pin = inventory.current_inventory_revision_ref;
          if (!pin) continue;
          const revision = (
            await api.call('getQuantityInventoryRevision', { path: { id: pin.id }, signal })
          ).data;
          if (
            revision.id !== pin.id ||
            revision.content_hash !== pin.content_hash ||
            revision.project_id !== project.project_id
          )
            throw new Error('Revizija inventarja se ne ujema s projektom ali pripeto revizijo.');
          const items = revision.entries.flatMap((entry) => {
            const material = materials.find((m) => m.id === entry.material_use_revision_ref.id);
            if (!material || material.inclusion === 'excluded') return [];
            const quantity = quantities.find((q) => q.id === entry.quantity_observation_ref.id);
            const application = applications.find(
              (a) => a.id === material.application_requirements_revision_id,
            );
            if (
              !quantity ||
              !application ||
              material.content_hash !== entry.material_use_revision_ref.content_hash ||
              quantity.content_hash !== entry.quantity_observation_ref.content_hash ||
              material.quantity_observation_id !== quantity.id
            )
              throw new Error('Postavka, količina in aplikacijske zahteve niso razrešene.');
            if (seen.has(material.id)) throw new Error('Podvojena postavka v inventarjih.');
            seen.add(material.id);
            return [{ entry, material, quantity, application }];
          });
          if (!items.length) continue;
          const manifest = (
            await api.call('getDatasetManifest', {
              path: { id: revision.dataset_revision_ref.id },
              signal,
            })
          ).data;
          if (
            manifest.content_hash !== revision.dataset_revision_ref.content_hash ||
            !project.active_dataset_revision_refs.some(
              (p) => p.id === manifest.id && p.content_hash === manifest.content_hash,
            )
          )
            throw new Error('Izvorna zbirka inventarja ni več aktivna; osveži popis.');
          const sources = manifest.artifacts.filter(
            (a) =>
              ['text/csv', 'application/csv'].includes(a.media_type) &&
              manifest.import_provenance.source_hashes.includes(a.content_hash),
          );
          if (sources.length !== 1)
            throw new Error('Za predlog je potreben en nedvoumen izvorni CSV popis.');
          const source = sources[0];
          const context: MatchContext = {
            scenario_id: scenarioId,
            inventory: pin,
            source: { artifact_id: source.artifact_id, content_hash: source.content_hash },
            items,
            products,
          };
          const input = matchingInput(context),
            contextHash = await sha256(input);
          const cached =
            previous?.model === model
              ? previous.proposals.filter((p) => p.contextHash === contextHash)
              : [];
          if (
            cached.length === items.length &&
            items.every((item) => cached.some((p) => p.item.material.id === item.material.id))
          ) {
            proposals.push(...cached);
            setResult({ fingerprint, model, proposals: [...proposals], complete: false });
            continue;
          }
          setProgress(inventory.display_name);
          if (current.current !== fingerprint)
            throw new Error('Viri so se spremenili. Zaženi nov predlog.');
          const fresh = (await api.call('getProject', { path: { id: project.project_id }, signal }))
            .data;
          const response = await api.extractEpdAi(
            project.project_id,
            {
              provider: 'ollama',
              model,
              mode: 'material_matching',
              artifact_id: source.artifact_id,
              source_hash: source.content_hash,
              system: matchingSystem,
              text: input,
              schema: matchingSchemaFor(context),
              source_region: JSON.stringify({
                prompt_revision: MATCH_PROMPT_REVISION,
                context_sha256: contextHash,
                inventory: pin,
                scenario_id: scenarioId,
              }),
              external_processing_consent: false,
              permission_reason: '',
            },
            signal,
            fresh.content_hash,
          );
          if (
            response.inference?.requested_model !== model ||
            response.inference?.actual_model !== model
          )
            throw new Error('Odgovor ni iz konfiguriranega lokalnega modela.');
          proposals.push(...(await parseMatches(response, context)));
          setResult({ fingerprint, model, proposals: [...proposals], complete: false });
        }
        if (!proposals.length) throw new Error('Ni razrešenih postavk iz aktivnega CSV popisa.');
        const missing = materials.filter((m) => m.inclusion !== 'excluded' && !seen.has(m.id));
        if (missing.length)
          throw new Error(
            `${missing.length} postavk nima sledljivega aktivnega CSV izvora. Predloge pripravi po razrešitvi inventarja.`,
          );
        if (current.current !== fingerprint)
          throw new Error('Viri so se spremenili. Zaženi nov predlog.');
        setResult({ fingerprint, model, proposals, complete: true });
      } catch (error) {
        if (signal.aborted)
          throw new Error(
            'Predlaganje je bilo prekinjeno. Shranjeni predlogi ostanejo; nadaljuj za preostale postavke.',
          );
        throw error;
      } finally {
        flight.current = null;
        setProgress('');
      }
    },
  });
  useEffect(() => {
    if (
      !automatic ||
      !scenarioId ||
      !inputsReady ||
      !materials.length ||
      !products.length ||
      suggest.isPending ||
      project.status !== 'active' ||
      (result?.fingerprint === fingerprint && result.complete !== false) ||
      attempted.current.has(fingerprint)
    )
      return;
    attempted.current.add(fingerprint);
    suggest.mutate();
  }, [
    automatic,
    scenarioId,
    inputsReady,
    materials.length,
    products.length,
    fingerprint,
    result?.fingerprint,
    project.status,
    suggest.isPending,
  ]);
  const stale = result && result.fingerprint !== fingerprint;
  return (
    <Panel className="epd-matching">
      <h2>{t('Predlogi povezav z lokalnim LLM')}</h2>
      <p>
        {t(
          'Model primerja opise iz popisa z izdelki v katalogu. Razlog modela ni dokaz ustreznosti. Izbiri sledi ročni pregled in potrditev povezave pred izračunom.',
        )}
      </p>
      <Button
        type="button"
        disabled={
          !scenarioId ||
          !inputsReady ||
          !materials.length ||
          !products.length ||
          suggest.isPending ||
          project.status !== 'active'
        }
        onClick={() => suggest.mutate()}
      >
        {result?.complete === false
          ? t('Nadaljuj lokalno predlaganje')
          : t('Predlagaj povezave lokalno')}
      </Button>
      {suggest.isPending && (
        <>
          <Busy>
            {t('Pripravljam lokalne predloge: ')}
            {progress || t('nalagam vire')}.
          </Busy>
          <Button type="button" variant="outline" onClick={() => flight.current?.abort()}>
            {t('Prekini predlaganje')}
          </Button>
        </>
      )}
      {!inputsReady && !inputError && (
        <p>{t('Nalagam vse pripete postavke, količine, zahteve in katalog.')}</p>
      )}
      <ErrorNotice error={inputError ?? suggest.error} />
      {stale && (
        <Notice>
          {t('Viri ali scenarij so se spremenili. Predlogi so zastareli; zaženi jih znova.')}
        </Notice>
      )}
      {result && !stale && (
        <>
          {result.complete === false && (
            <Notice>
              {t('Prikazan je shranjeni del predlogov. Preostale postavke še čakajo na obdelavo.')}
            </Notice>
          )}
          <p>
            {t('Model: ')}
            {result.model}
            {t('. Vsi rezultati so nepotrjeni predlogi. Plačljivi klici niso dovoljeni.')}
          </p>
          {result.proposals.map((p) => (
            <article
              className="epd-match-row"
              key={p.item.material.id}
              data-material-id={p.item.material.id}
            >
              <h3>
                {p.item.entry.source_item_id} · {p.item.entry.source_row.description}
              </h3>
              <p>
                {t('Izvorna enota: ')}
                {p.item.entry.source_row.unit}
                {t(' · material ')}
                {p.item.material.id}
              </p>
              {p.noMatchReason && (
                <Notice>
                  {t('Brez predloga: ')}
                  {p.noMatchReason}
                  {t(' Postavka ostaja za ročni pregled.')}
                </Notice>
              )}
              {p.candidates.map((c, index) => (
                <div
                  className="epd-match-candidate"
                  key={c.product.id}
                  data-product-id={c.product.id}
                >
                  <h4>
                    {index + 1}. {c.product.name}
                  </h4>
                  <p>
                    {c.origin === 'llm' ? t('Razlog modela') : t('Razlog preverjanja kataloga')}:{' '}
                    {t(c.reason)}
                  </p>
                  {c.modelWarnings.length > 0 && (
                    <p>
                      {t('Opozorila modela: ')}
                      {c.modelWarnings.join(' ')}
                    </p>
                  )}
                  <ul aria-label={t('Preverjena opozorila')}>
                    {c.warnings.map((w) => (
                      <li key={w}>{t(w)}</li>
                    ))}
                  </ul>
                  {c.blocked && (
                    <p>
                      {t(
                        'Predlog je blokiran zaradi enote ali izrecnih zahtev. Potreben je ročni pregled podatkov.',
                      )}
                    </p>
                  )}
                  <Button
                    type="button"
                    variant="outline"
                    disabled={c.blocked}
                    onClick={() =>
                      onChoose(
                        p.item.material.id,
                        c.product.id,
                        `Lokalni predlog ${p.result.id}; kontekst ${p.contextHash}; izdelek ${c.product.id}@${c.product.content_hash}. Izvor predloga: ${c.origin}. Razlog: ${c.reason} Opozorila: ${[...c.warnings, ...c.modelWarnings].join(' ')}`,
                      )
                    }
                  >
                    {t('Prenesi v ročni pregled')}
                  </Button>
                </div>
              ))}
              <JsonDetails
                value={{
                  attempt_id: p.result.attempt_id,
                  result_id: p.result.id,
                  model: p.result.inference?.actual_model,
                  model_digest: p.result.inference?.preflight_local_model_digest,
                  source_artifact_id: p.result.source_artifact_id,
                  source_sha256: p.result.source_hash,
                  context_sha256: p.contextHash,
                  prompt_revision: MATCH_PROMPT_REVISION,
                  material: ref(p.item.material),
                  products: p.candidates.map((c) => ({
                    ...ref(c.product),
                    proposal_origin: c.origin,
                  })),
                  candidate_only: true,
                }}
              />
              <Hash value={p.contextHash} />
            </article>
          ))}
        </>
      )}
    </Panel>
  );
}
