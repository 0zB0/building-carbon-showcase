import { t, useLocale } from '../i18n';
import { useEffect, useRef, useState } from 'react';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { Button, ErrorNotice, Field, Notice, Panel } from '../components/ui';
import { epdAiSchema, epdAiSystem, epdAiText, groundedAiProposals } from '../domain/epdAi';
import type { EpdAiCapabilities, EpdAiProvider } from '../domain/epdAi';
import type { EpdProposal } from '../domain/epdProposal';
import type { OcrObservation } from '../domain/epdOcr';

export type EpdProposalDraft = Readonly<{
  proposal: EpdProposal;
  artifact: Base.DatasetArtifactRef;
}>;
export function EpdProposals({
  artifacts,
  onSelect,
  onInspect,
}: {
  artifacts: readonly Base.DatasetArtifactRef[];
  onSelect: (draft: EpdProposalDraft) => void;
  onInspect: (draft: EpdProposalDraft) => void;
}) {
  useLocale();
  const { api } = useApp(),
    { project } = useProject();
  const [selected, setSelected] = useState(''),
    [busy, setBusy] = useState(false),
    [error, setError] = useState<unknown>(null),
    [drafts, setDrafts] = useState<readonly EpdProposalDraft[]>([]);
  const [provider, setProvider] = useState<'parsed' | 'ocr' | EpdAiProvider>('parsed');
  const [progress, setProgress] = useState('');
  const [ocrReport, setOcrReport] = useState<{
    observations: OcrObservation[];
    reviewReason: string;
    pageCount: number;
  } | null>(null);
  const [capabilities, setCapabilities] = useState<EpdAiCapabilities | null>(null);
  const [consent, setConsent] = useState(false);
  const [permissionReason, setPermissionReason] = useState('');
  const [capabilityError, setCapabilityError] = useState<unknown>(null);
  useEffect(() => {
    const c = new AbortController();
    api
      .epdAiCapabilities(c.signal)
      .then(setCapabilities)
      .catch((e) => {
        if (!c.signal.aborted) setCapabilityError(e);
      });
    return () => c.abort();
  }, [api]);
  const flight = useRef<AbortController | null>(null);
  useEffect(() => () => flight.current?.abort(), [project.project_id, selected, provider]);
  useEffect(() => {
    setDrafts([]);
    setError(null);
    setOcrReport(null);
    setProgress('');
  }, [project.project_id, selected, provider]);
  async function extract() {
    flight.current?.abort();
    const controller = new AbortController();
    flight.current = controller;
    const timer = window.setTimeout(
      () => controller.abort(new Error('Čas izluščenja EPD je potekel.')),
      provider === 'parsed' ? 45000 : provider === 'ocr' ? 20 * 60000 : 120000,
    );
    setBusy(true);
    setError(null);
    setDrafts([]);
    setOcrReport(null);
    try {
      const artifact = artifacts.find(
        (a) => a.artifact_id === selected && a.media_type === 'application/pdf',
      );
      if (!artifact) throw new Error('Izberi pripeti izvirni PDF.');
      const blob = await api.artifact(artifact.artifact_id, artifact.content_hash, {
        signal: controller.signal,
        maxBytes: 16 * 1024 * 1024,
      });
      const { readEpdPdf, readEpdPages } = await import('../viewers/readEpdPdf');
      let proposals: readonly EpdProposal[];
      if (provider === 'parsed') proposals = await readEpdPdf(blob, controller.signal);
      else if (provider === 'ocr') {
        if (!capabilities?.ocr?.enabled)
          throw new Error('Lokalni tok OCR ni omogočen na strežniku.');
        const { readEpdOcrPdf } = await import('../viewers/readEpdOcrPdf');
        const report = await readEpdOcrPdf(
          blob,
          artifact,
          capabilities.ocr.model,
          (request) =>
            api.extractEpdAi(project.project_id, request, controller.signal, project.content_hash),
          controller.signal,
          (message) => {
            if (!controller.signal.aborted) setProgress(message);
          },
        );
        controller.signal.throwIfAborted();
        setOcrReport(report);
        proposals = report.proposals;
      } else {
        const configured = capabilities?.providers.find((p) => p.id === provider);
        if (
          !configured?.enabled ||
          !configured.key_configured ||
          !configured.model ||
          configured.available === false
        )
          throw new Error('Ponudnik ali model ni nastavljen na strežniku.');
        if (provider !== 'ollama' && (!consent || permissionReason.trim().length < 12))
          throw new Error('Za ta izvirnik potrdi zunanje procesiranje in navedi razlog.');
        const pages = await readEpdPages(blob, controller.signal);
        const result = await api.extractEpdAi(
          project.project_id,
          {
            provider,
            model: configured.model,
            artifact_id: artifact.artifact_id,
            source_hash: artifact.content_hash,
            system: epdAiSystem,
            text: epdAiText(pages),
            schema: epdAiSchema,
            external_processing_consent: consent && provider !== 'ollama',
            permission_reason: permissionReason.trim(),
          },
          controller.signal,
          project.content_hash,
        );
        proposals = groundedAiProposals(
          pages,
          result,
          artifact,
          new Date().toISOString().slice(0, 10),
        );
      }
      controller.signal.throwIfAborted();
      setDrafts(proposals.map((proposal) => ({ proposal, artifact })));
    } catch (failure) {
      if (flight.current === controller) setError(controller.signal.reason ?? failure);
    } finally {
      window.clearTimeout(timer);
      if (flight.current === controller) setBusy(false);
    }
  }
  return (
    <Panel title={t('Samodejni predlog iz EPD')}>
      <p>
        {t(
          'Tok OCR podpira EPD-je za beton, les, jeklo in izolacijo ter izrecno deklarirane kg, m² in m³. Enota, metoda, referenčni pogoji in scenarij se ne privzamejo. Dvoumni podatki ostanejo za ročni pregled. Besedilni način LLM ohranja dosedanji preverjeni betonski obseg.',
        )}
      </p>
      <Field label={t('Način izluščenja')} name="epd-ai-provider">
        <select
          id="epd-ai-provider"
          value={provider}
          disabled={busy}
          onChange={(e) => {
            setProvider(e.target.value as typeof provider);
            setConsent(false);
          }}
        >
          <option value="parsed">{t('Lokalno branje tabele')}</option>
          <option
            value="ocr"
            disabled={!capabilities?.ocr?.enabled || capabilities.ocr.available === false}
          >
            {t('Samodejne tabele + MiniCPM-OCR')}
            {!capabilities?.ocr?.enabled
              ? t(' · izključeno')
              : capabilities.ocr.available === false
                ? t(' · ni povezave')
                : ''}
          </option>
          {capabilities?.providers.map((p) => (
            <option
              key={p.id}
              value={p.id}
              disabled={!p.enabled || !p.key_configured || !p.model || p.available === false}
            >
              {p.id === 'ollama'
                ? t('Lokalni LLM')
                : p.id === 'openai'
                  ? t('OpenAI')
                  : t('Anthropic')}{' '}
              · {p.model || t('model ni nastavljen')}
              {!p.enabled
                ? t(' · izključeno')
                : !p.key_configured
                  ? t(' · ključ ni nastavljen')
                  : p.available === false
                    ? t(' · ni povezave')
                    : p.available === true
                      ? t(' · povezan')
                      : ''}
            </option>
          ))}
        </select>
      </Field>
      <ErrorNotice error={capabilityError} />
      {capabilities && (
        <p>
          {t('Privzeto izvajanje: lokalno. Samodejni prehod v oblak je izključen. OCR:')}{' '}
          {capabilities.ocr?.available === true
            ? t('povezan')
            : capabilities.ocr?.available === false
              ? t('ni povezave')
              : t('stanje ni preverjeno')}
          {t('. Povezovanje popisa:')}{' '}
          {capabilities.matching?.available === true
            ? t('povezano')
            : capabilities.matching?.available === false
              ? t('ni povezave')
              : t('stanje ni preverjeno')}
          .
        </p>
      )}
      {capabilities && !capabilities.cloud_execution_enabled && (
        <p>
          {t(
            'Oblačni klici so izključeni. Skrbnik nastavi model in obstoječi strežniški API-ključ; ključ se ne vnaša v brskalnik.',
          )}
        </p>
      )}
      {provider !== 'parsed' && provider !== 'ollama' && provider !== 'ocr' && (
        <>
          <Field
            label={t('Razlog za zunanje procesiranje izbranega EPD')}
            name="epd-ai-permission-reason"
          >
            <input
              id="epd-ai-permission-reason"
              value={permissionReason}
              onChange={(e) => setPermissionReason(e.target.value)}
              disabled={busy}
              maxLength={500}
            />
          </Field>
          <label>
            <input
              type="checkbox"
              checked={consent}
              disabled={busy}
              onChange={(e) => setConsent(e.target.checked)}
            />{' '}
            {t(
              'Dovoljujem pošiljanje besedila izbranega EPD temu ponudniku. Klic lahko povzroči strošek.',
            )}
          </label>
        </>
      )}
      <Field label={t('EPD za samodejni predlog')} name="epd-proposal-artifact">
        <select
          id="epd-proposal-artifact"
          value={selected}
          disabled={busy}
          onChange={(e) => setSelected(e.target.value)}
        >
          <option value="">{t('Izberi izvirni PDF')}</option>
          {artifacts
            .filter((a) => a.media_type === 'application/pdf')
            .map((a) => (
              <option key={a.artifact_id} value={a.artifact_id}>
                {a.artifact_id.slice(0, 8)} · {a.content_hash.slice(0, 12)}
              </option>
            ))}
        </select>
      </Field>
      <Button
        disabled={!selected || busy || project.status !== 'active'}
        onClick={() => void extract()}
      >
        {busy ? t('Berem EPD …') : t('Pridobi samodejni predlog')}
      </Button>
      {busy && (
        <Button variant="outline" onClick={() => flight.current?.abort()}>
          {t('Prekliči izluščenje')}
        </Button>
      )}
      <ErrorNotice error={error} />
      {busy && progress && <p role="status">{t(progress)}</p>}
      {ocrReport && (
        <div className="notice" data-testid="epd-ocr-report">
          <strong>{t('Pregled samodejnega toka OCR')}</strong>
          <p>
            {t('Pregledane strani: ')}
            {ocrReport.pageCount}
            {t('. Zaznane in prebrane tabele:')} {ocrReport.observations.length}
            {t('. Predlogi z neodvisno potrjeno celico in podprtimi metapodatki:')}{' '}
            {
              drafts.filter(
                (d) => !d.proposal.review || !d.proposal.review.issues.some((i) => i.blocking),
              ).length
            }
            {t('. Dodatni predlogi za ročni pregled:')}{' '}
            {drafts.filter((d) => d.proposal.review?.issues.some((i) => i.blocking)).length}.
          </p>
          {ocrReport.reviewReason && <Notice>{t(ocrReport.reviewReason)}</Notice>}
          {ocrReport.observations
            .filter((o) => o.cells.length || o.issues.some((s) => s.startsWith('OCR_QUALIFIED')))
            .map((o, i) => (
              <p key={i}>
                {t('Stran ')}
                {o.pageIndex + 1}:{' '}
                {o.cells.map((c) => `${c.rawCell} (GWP-total, A1–A3)`).join('; ')}
                {o.issues.filter((s) => s !== 'OCR_TARGET_NOT_FOUND').join('; ')}
                {t('. Rezultat OCR potrebuje pregled izvirnika, enote in scenarija.')}
              </p>
            ))}
          <p>
            {t(
              'Brez neodvisne potrditve ostane številčno polje prazno; ročni pregled zahteva utemeljitev. Pretekla deklaracija ne omogoča novega numeričnega vnosa. Manjkajoči podatki niso ničle.',
            )}
          </p>
        </div>
      )}
      {drafts.map((draft, index) => (
        <div className="notice" key={index} data-testid="epd-proposal-card">
          <strong>{draft.proposal.fields.name}</strong>
          <p>
            {draft.proposal.fields.documentId} · {draft.proposal.methodLabel}
          </p>
          <p>
            {t('GWP-total A1–A3:')}{' '}
            <strong>
              {draft.proposal.fields.value || t('potreben ročni pregled')}
              {t(' kg CO₂e /')} {draft.proposal.fields.basisQuantity || '?'}{' '}
              {draft.proposal.fields.basisUnit || t('nepotrjena enota')}
            </strong>{' '}
            {t('· izvirnik ')}
            {draft.proposal.rawValue}
            {t(' · stran ')}
            {draft.proposal.locator.page_index + 1}
          </p>
          <Notice>{draft.proposal.warnings.join(' ')}</Notice>
          {draft.proposal.review && (
            <>
              <p>
                {draft.proposal.review.numeric === 'source_checked'
                  ? t('Število se ujema z neodvisno izvorno celico.')
                  : t('Število ni neodvisno potrjeno; polje za faktor ostane prazno.')}
              </p>
              <p>{t(draft.proposal.review.context)}</p>
              {draft.proposal.review.qualifiedInterpretation && (
                <div data-testid="epd-qualified-interpretation">
                  <p>
                    {t('Bruto: ')}
                    {draft.proposal.review.qualifiedInterpretation.gross}
                    {t(' (vpliv sežiga sekundarnih goriv vključen). Neto:')}{' '}
                    {draft.proposal.review.qualifiedInterpretation.net}
                    {t(' (vpliv izključen). Izbira ostane za ročni pregled.')}
                  </p>
                  <p>
                    {t('Opomba iz izvirnika, stran')}{' '}
                    {draft.proposal.review.qualifiedInterpretation.pageIndex + 1}:{' '}
                    {draft.proposal.review.qualifiedInterpretation.sourceQuote}
                  </p>
                </div>
              )}
              {draft.proposal.review.conditions.map((c) => (
                <p key={c.id}>
                  <strong>{c.id}:</strong> {c.value}
                </p>
              ))}
            </>
          )}
          <Button variant="outline" onClick={() => onInspect(draft)}>
            {t('Odpri označeno celico EPD')}
          </Button>
          <Button
            disabled={!!draft.proposal.review?.issues.some((i) => i.permanent)}
            onClick={() => onSelect(draft)}
          >
            {t('Preglej predlog v katalogu')}
          </Button>
        </div>
      ))}
    </Panel>
  );
}
