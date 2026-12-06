import { t, useLocale } from '../i18n';
import { useState } from 'react';
import { Link } from 'react-router';
import { useMutation, useQuery } from '@tanstack/react-query';
import type { Base, IfcRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/errors';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  useIntentKey,
} from '../components/ui';
import type { IfcInterpretationContext } from '../domain/ifcInterpretation';
import {
  ifcQuantityInput,
  ifcQuantityMeaning,
  ifcQuantityOrigin,
  isUsableIfcQuantity,
  readIfcQuantityEvidence,
  verifyIfcQuantityProof,
  verifyIfcQuantityReceipt,
} from '../domain/ifcQuantities';

/** The displayed Project/resource and quantity proof remain frozen through a
 * conflict or retry. Reading a newer Project never silently changes an intent. */
export function IfcQuantityInterpretation({
  source,
  quantities,
  onClose,
}: {
  source: IfcInterpretationContext;
  quantities: readonly Base.QuantityObservation[];
  onClose(): void;
}) {
  useLocale();
  const { api } = useApp(),
    { etag, refresh } = useProject();
  const [frozen] = useState({ source, quantities, etag });
  const [inclusion, setInclusion] = useState<'included' | 'excluded'>('included'),
    [quantityId, setQuantityId] = useState(''),
    [reason, setReason] = useState(''),
    [exclusionReason, setExclusionReason] = useState(''),
    [rule, setRule] = useState(''),
    [proofAck, setProofAck] = useState(false),
    [evidenceAcks, setEvidenceAcks] = useState<ReadonlySet<string>>(new Set()),
    [scopeAck, setScopeAck] = useState(false),
    [receipt, setReceipt] = useState<IfcRt.QuantityInterpretationReceipt | null>(null),
    intent = useIntentKey();
  const associated = frozen.quantities.find(
    (q) => q.id === frozen.source.material.quantity_observation_id,
  );
  const componentScope =
    associated?.method === 'assembly_derivation' &&
    ['layer_net_volume', 'constituent_net_volume'].includes(associated.quantity_semantics);
  const choices = frozen.quantities.filter(
    (q) =>
      q.subject_id === frozen.source.element.id &&
      (!componentScope || q.id === associated.id) &&
      // A material component has its own absolute quantity. Other components of
      // the same source element cannot be chosen for this physical scope.
      (q.method !== 'assembly_derivation' ||
        q.quantity_semantics === 'assembly_net_volume' ||
        q.id === frozen.source.material.quantity_observation_id),
  );
  const chosen = choices.find((q) => q.id === quantityId) ?? null;
  const current = useQuery({
    queryKey: [
      'ifc-quantitative-resource',
      frozen.source.project.project_id,
      frozen.source.project.content_hash,
    ],
    staleTime: 'static',
    queryFn: async ({ signal }) => {
      try {
        return (
          await api.call('getProjectResource', {
            path: { id: frozen.source.project.project_id, resource_type: 'quantity_selections' },
            signal,
          })
        ).data;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
  });
  const proof = useQuery({
    queryKey: [
      'ifc-quantity-proof',
      frozen.source.material.content_hash,
      chosen?.id,
      chosen?.content_hash,
    ],
    enabled:
      inclusion === 'included' && chosen !== null && isUsableIfcQuantity(frozen.source, chosen),
    staleTime: 'static',
    retry: false,
    queryFn: async ({ signal }) => {
      const q = chosen!;
      const result = (
        await api.call('getIfcQuantityDerivation', { path: { quantity_id: q.id }, signal })
      ).data;
      await verifyIfcQuantityProof(frozen.source, q, result);
      return result;
    },
  });
  const evidence = useQuery({
    queryKey: ['ifc-quantity-proof-evidence', frozen.source.dataset.id, proof.data?.content_hash],
    enabled: inclusion === 'included' && proof.data !== undefined,
    staleTime: 'static',
    retry: false,
    queryFn: ({ signal }) => readIfcQuantityEvidence(api, frozen.source, proof.data!, signal),
  });
  const readyEvidence =
    evidence.data !== undefined &&
    proof.data !== undefined &&
    evidence.data.length === proof.data.evidence_revisions.length &&
    evidence.data.every((e) => evidenceAcks.has(e.content_hash));
  const canSave =
    !current.isPending &&
    !current.error &&
    reason.trim().length > 0 &&
    (inclusion === 'excluded'
      ? scopeAck && exclusionReason.trim().length > 0 && rule.trim().length > 0
      : chosen !== null &&
        isUsableIfcQuantity(frozen.source, chosen) &&
        proof.data !== undefined &&
        !proof.error &&
        proofAck &&
        readyEvidence &&
        !evidence.error);
  function resetAcks() {
    setProofAck(false);
    setEvidenceAcks(new Set());
    setScopeAck(false);
  }
  const save = useMutation({
    mutationFn: async () => {
      if (!canSave)
        throw new Error(
          'Najprej izberi točno količino ter preglej dokaz, merski pomen in vsa dokazila.',
        );
      const body = await ifcQuantityInput(
        frozen.source,
        current.data ?? null,
        inclusion,
        chosen,
        proof.data ?? null,
        reason,
        exclusionReason,
        rule,
      );
      const result = (
        await api.call('interpretIfcQuantity', {
          path: { project_id: frozen.source.project.project_id },
          body,
          ifMatch: frozen.etag,
          idempotencyKey: intent.key({ body, etag: frozen.etag }),
        })
      ).data;
      await verifyIfcQuantityReceipt(result, body, frozen.source);
      return result;
    },
    onSuccess: async (result) => {
      setReceipt(result);
      intent.reset();
      resetAcks();
      await refresh();
    },
  });
  const reload = useMutation({ mutationFn: refresh });
  return (
    <section className="viewer-quantity" aria-label={t('Pregled dokaza in količine IFC')}>
      <div className="panel-heading">
        <h3>{t('Pregled količine in fizičnega obsega IFC')}</h3>
        <Button variant="quiet" onClick={onClose}>
          {t('Zapri pregled količine')}
        </Button>
      </div>
      <p>
        {frozen.source.element.ifc_class} · #{frozen.source.element.ifc_step_id} ·{' '}
        <Hash value={frozen.source.material.content_hash} />
      </p>
      {receipt ? (
        <>
          <Notice>
            {t(
              'Pregledana količina in fizični obseg sta objavljena v novi reviziji zbirke. Sledi izrecna povezava združljivega proizvoda in faktorja.',
            )}
          </Notice>
          <p>
            {t('Objavljena zbirka ')}
            <Hash value={receipt.dataset_revision.content_hash} />
          </p>
          <p>
            {t('Potrjeni merski pomen: ')}
            <strong>{receipt.accepted_measurement_semantics}</strong>
          </p>
          <JsonDetails
            value={receipt}
            title={t('Nespremenljivo potrdilo količinske razlage IFC')}
          />
        </>
      ) : (
        <form
          onSubmit={(event) => {
            event.preventDefault();
            save.mutate();
          }}
        >
          <Notice>
            {t(
              'Za objavo sta potrebni vlogi urejevalca in pregledovalca. Vsako dokazilo potrebuje tudi običajen sprejeti pregled v pogledu Viri in dokazila. Izberi celoto ali njene dele; istega fizičnega obsega ni dovoljeno šteti dvakrat.',
            )}
          </Notice>
          <ErrorNotice
            error={current.error}
            retry={() => {
              void current.refetch();
            }}
          />
          {current.isPending && <Busy>{t('Nalagam pripeti izbor količin …')}</Busy>}
          <Field label={t('Vključitev količinske postavke IFC')} name="ifc-quantity-inclusion">
            <select
              id="ifc-quantity-inclusion"
              value={inclusion}
              onChange={(event) => {
                setInclusion(event.target.value as typeof inclusion);
                resetAcks();
              }}
            >
              <option value="included">{t('Vključi z izrecno pregledano količino')}</option>
              <option value="excluded">{t('Izključi z navedenim pravilom obsega')}</option>
            </select>
          </Field>
          {inclusion === 'included' ? (
            <>
              <Field
                label={t('Točna količina IFC in njen merski pomen')}
                name="ifc-quantity-choice"
              >
                <select
                  id="ifc-quantity-choice"
                  required
                  value={quantityId}
                  onChange={(event) => {
                    setQuantityId(event.target.value);
                    resetAcks();
                  }}
                >
                  <option value="">{t('Izberi eno količino; izbor ni samodejen')}</option>
                  {choices.map((q) => (
                    <option
                      key={q.id}
                      value={q.id}
                      disabled={!isUsableIfcQuantity(frozen.source, q)}
                    >
                      {q.value_state === 'known'
                        ? `${q.value} ${q.unit?.unit_id ?? q.raw_unit}`
                        : q.value_state}{' '}
                      · {ifcQuantityMeaning(q)} · {ifcQuantityOrigin(q)}
                    </option>
                  ))}
                </select>
              </Field>
              {chosen && (
                <>
                  <p>
                    {t('Izvirna vrednost: ')}
                    <strong>{chosen.raw_value}</strong>
                  </p>
                  <p>
                    {t('Normalizirana količina:')}{' '}
                    <strong>
                      {chosen.value} {chosen.unit?.unit_id}
                    </strong>
                  </p>
                  <p>
                    <strong>{ifcQuantityMeaning(chosen)}</strong> · {ifcQuantityOrigin(chosen)} ·{' '}
                    {chosen.net_gross}
                  </p>
                  <p>
                    <code>{chosen.source_path}</code>
                  </p>
                  <JsonDetails value={chosen} title={t('Vsa polja izvornega kandidata')} />
                </>
              )}
              {chosen && proof.isFetching && <Busy>{t('Preverjam točen dokaz količine …')}</Busy>}
              <ErrorNotice
                error={proof.error}
                retry={() => {
                  void proof.refetch();
                }}
              />
              {proof.data && chosen && (
                <div aria-label={t('Točen dokaz izbrane količine')}>
                  <h4>{t('Izvor in izpeljava')}</h4>
                  <p>{proof.data.derivation}</p>
                  <p>
                    {t('Material:')}{' '}
                    {proof.data.component?.material_name ??
                      proof.data.material_binding.definition_name ??
                      t('Izvor ne določa materiala')}{' '}
                    {t('· izvor povezave: ')}
                    {proof.data.material_binding.origin}
                  </p>
                  {proof.data.component && (
                    <Notice>
                      {t('To je absolutna količina dela. Izvorni delež')}{' '}
                      {proof.data.component.source_fraction ?? t('ni naveden')}
                      {t(' ima osnovo')} {proof.data.component.source_fraction_basis}
                      {t('; količina se z njim ne pomnoži še enkrat.')}
                    </Notice>
                  )}
                  <p>
                    {t('Original SHA-256 ')}
                    <Hash value={proof.data.source_artifact.content_hash} />
                  </p>
                  <p>
                    {t('Dokaz ')}
                    <Hash value={proof.data.content_hash} />
                  </p>
                  {proof.data.geometry_settings && (
                    <p>
                      {t('Geometrija: ')}
                      {proof.data.geometry_quality}
                      {t('; absolutna toleranca')}{' '}
                      {proof.data.geometry_settings.absolute_length_tolerance_m}
                      {t(' m, relativna toleranca ')}
                      {proof.data.geometry_settings.relative_quantity_tolerance}
                      {t('; odprtine')} {proof.data.opening_step_ids.length}
                      {t('; koordinate')} {proof.data.geometry_settings.coordinate_mode}.
                    </p>
                  )}
                  <Notice>
                    {t(
                      'Enota m2 sama ne izenači površine ene strani, tlorisa in vseh ploskev. Proizvod in faktor morata izrecno dokazati isti quantity_semantics.',
                    )}
                  </Notice>
                  <JsonDetails
                    value={proof.data.source_inputs}
                    title={t('Točni izvorni STEP zapisi in merski vhodi')}
                  />
                  <JsonDetails
                    value={proof.data}
                    title={t('Celoten dokaz količine in pripete revizije')}
                  />
                  <label className="check-row">
                    <input
                      type="checkbox"
                      checked={proofAck}
                      onChange={(event) => setProofAck(event.target.checked)}
                    />
                    {t('Potrjujem točno izpeljavo, fizični obseg in merski pomen')}{' '}
                    {ifcQuantityMeaning(chosen)}.
                  </label>
                </div>
              )}
              {proof.data && evidence.isFetching && (
                <Busy>{t('Nalagam točne izvorne lokatorje in besedilo dokazil …')}</Busy>
              )}
              <ErrorNotice
                error={evidence.error}
                retry={() => {
                  void evidence.refetch();
                }}
              />
              {evidence.data && (
                <fieldset>
                  <legend>{t('Pregled vseh pripetih dokazil')}</legend>
                  {evidence.data.map((item) => (
                    <div className="panel" key={item.content_hash}>
                      <p>
                        <Link
                          to={`/projects/${frozen.source.project.project_id}/sources?evidence=${encodeURIComponent(item.id)}`}
                          target="_blank"
                          rel="noreferrer"
                        >
                          {t('Odpri običajen pregled dokazila v novem zavihku')}
                        </Link>{' '}
                        · <Hash value={item.content_hash} />
                      </p>
                      <JsonDetails value={item.locator} title={t('Točen lokator v izvirniku')} />
                      <details>
                        <summary>{t('Izvorno besedilo tega dokazila')}</summary>
                        <pre className="json-block">{item.source_text}</pre>
                      </details>
                      <p>{item.supported_claim}</p>
                      <label className="check-row">
                        <input
                          type="checkbox"
                          aria-label={t('Pregledano dokazilo {0}', { 0: item.id })}
                          checked={evidenceAcks.has(item.content_hash)}
                          onChange={(event) => {
                            const next = new Set(evidenceAcks);
                            if (event.target.checked) next.add(item.content_hash);
                            else next.delete(item.content_hash);
                            setEvidenceAcks(next);
                          }}
                        />
                        {t('Pregledal sem lokator, izvorno besedilo in hash tega dokazila.')}
                      </label>
                    </div>
                  ))}
                </fieldset>
              )}
            </>
          ) : (
            <>
              <Field
                label={t('Razlog izključitve količinske postavke')}
                name="ifc-quantity-exclusion"
              >
                <textarea
                  id="ifc-quantity-exclusion"
                  required
                  value={exclusionReason}
                  onChange={(event) => {
                    setExclusionReason(event.target.value);
                    resetAcks();
                  }}
                />
              </Field>
              <Field label={t('Identifikator pravila obsega')} name="ifc-quantity-rule">
                <input
                  id="ifc-quantity-rule"
                  required
                  value={rule}
                  onChange={(event) => {
                    setRule(event.target.value);
                    resetAcks();
                  }}
                />
              </Field>
              <label className="check-row">
                <input
                  type="checkbox"
                  checked={scopeAck}
                  onChange={(event) => setScopeAck(event.target.checked)}
                />
                {t('Potrjujem izključitev tega fizičnega obsega z navedenim pravilom.')}
              </label>
            </>
          )}
          <Field label={t('Utemeljitev količinskega pregleda IFC')} name="ifc-quantity-reason">
            <textarea
              id="ifc-quantity-reason"
              required
              value={reason}
              onChange={(event) => {
                setReason(event.target.value);
                resetAcks();
              }}
            />
          </Field>
          <ErrorNotice error={save.error} />
          {save.error instanceof ApiError && save.error.status === 412 && (
            <Notice>
              {t(
                'Projekt ali izbor količin se je spremenil. Tvoja razlaga ostane prikazana. Osveži projekt, zapri ta pregled in odpri novega za izrecen pregled novih revizij.',
              )}
            </Notice>
          )}
          <div className="form-actions">
            <Button type="submit" disabled={!canSave || save.isPending}>
              {save.isPending ? t('Objavljam pregled …') : t('Objavi pregledano količino IFC')}
            </Button>
            <Button
              type="button"
              variant="outline"
              disabled={reload.isPending}
              onClick={() => reload.mutate()}
            >
              {t('Osveži projekt brez spremembe tega pregleda')}
            </Button>
          </div>
          <ErrorNotice error={reload.error} />
        </form>
      )}
    </section>
  );
}
