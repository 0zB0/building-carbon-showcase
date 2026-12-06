import { t, useLocale } from '../i18n';
import { useState } from 'react';
import { useMutation, useQuery } from '@tanstack/react-query';
import type { Base, IfcRt } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import { ApiError } from '../api/errors';
import {
  Button,
  Busy,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  useIntentKey,
} from '../components/ui';
import {
  ifcInterpretationInput,
  isExactIfcQuantity,
  verifyIfcInterpretationReceipt,
} from '../domain/ifcInterpretation';
import type { IfcInterpretationContext } from '../domain/ifcInterpretation';

export function IfcInterpretation({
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
  // Keep the Project and quantity-resource CAS presented for this explicit
  // review. Background refreshes cannot silently change a submitted intent.
  const [frozen] = useState({ source, etag, quantities });
  const [inclusion, setInclusion] = useState<'included' | 'excluded'>('included'),
    [quantityId, setQuantityId] = useState(''),
    [reason, setReason] = useState(''),
    [exclusionReason, setExclusionReason] = useState(''),
    [rule, setRule] = useState(''),
    [ack, setAck] = useState(false),
    [receipt, setReceipt] = useState<IfcRt.Receipt | null>(null),
    intent = useIntentKey();
  const current = useQuery({
    queryKey: [
      'ifc-interpretation-resource',
      frozen.source.project.project_id,
      frozen.source.project.content_hash,
    ],
    queryFn: async ({ signal }) => {
      try {
        return (
          await api.call('getProjectResource', {
            path: {
              id: frozen.source.project.project_id,
              resource_type: 'quantity_selections',
            },
            signal,
          })
        ).data;
      } catch (error) {
        if (error instanceof ApiError && error.status === 404) return null;
        throw error;
      }
    },
    staleTime: 'static',
  });
  const available = frozen.quantities.filter(
    (quantity) => quantity.subject_id === frozen.source.element.id,
  );
  const chosen = available.find((quantity) => quantity.id === quantityId) ?? null;
  const save = useMutation({
    mutationFn: async () => {
      if (!ack || current.isPending || current.error)
        throw new Error('Najprej preberi izbiro količin in potrdi pregled izvirnika.');
      const body = ifcInterpretationInput(
        frozen.source,
        current.data ?? null,
        inclusion,
        chosen,
        reason,
        exclusionReason,
        rule,
      );
      const result = (
        await api.call('interpretIfcMaterial', {
          path: { project_id: frozen.source.project.project_id },
          body,
          ifMatch: frozen.etag,
          idempotencyKey: intent.key({ body, etag: frozen.etag }),
        })
      ).data;
      await verifyIfcInterpretationReceipt(result, body, frozen.source);
      return result;
    },
    onSuccess: async (result) => {
      setReceipt(result);
      intent.reset();
      setAck(false);
      await refresh();
    },
  });
  const reloadProject = useMutation({ mutationFn: refresh });
  return (
    <section className="viewer-quantity" aria-label={t('Pregled vključitve in količine IFC')}>
      <div className="panel-heading">
        <h3>{t('Izrecni pregled postavke IFC')}</h3>
        <Button variant="quiet" onClick={onClose}>
          {t('Zapri pregled IFC')}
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
              'Pregledana postavka je objavljena v novi reviziji zbirke. Nadaljuj s povezavo proizvoda v pogledu Povezave materialov.',
            )}
          </Notice>
          <p>
            {t('Objavljena zbirka ')}
            <Hash value={receipt.dataset_revision.content_hash} />
          </p>
          <JsonDetails value={receipt} title={t('Nespremenljivo potrdilo pregleda IFC')} />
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
              'Za to objavo potrebuješ vlogi urejevalca in pregledovalca. Pred vključitvijo preglej izvirna dokazila izbrane količine v pogledu Viri in dokazila.',
            )}
          </Notice>
          <ErrorNotice
            error={current.error}
            retry={() => {
              void current.refetch();
            }}
          />
          {current.isPending && <Busy>{t('Nalagam točno trenutno izbiro količin …')}</Busy>}
          <Field label={t('Vključitev IFC postavke')} name="ifc-interpretation-inclusion">
            <select
              id="ifc-interpretation-inclusion"
              value={inclusion}
              onChange={(event) => {
                setInclusion(event.target.value as typeof inclusion);
                setAck(false);
              }}
            >
              <option value="included">{t('Vključi in potrdi izvorno količino')}</option>
              <option value="excluded">{t('Izključi z navedenim pravilom obsega')}</option>
            </select>
          </Field>
          {inclusion === 'included' ? (
            <>
              <Field label={t('Točna izvorna količina IFC')} name="ifc-interpretation-quantity">
                <select
                  id="ifc-interpretation-quantity"
                  required
                  value={quantityId}
                  onChange={(event) => {
                    setQuantityId(event.target.value);
                    setAck(false);
                  }}
                >
                  <option value="">{t('Izberi eno izvorno količino')}</option>
                  {available.map((quantity) => (
                    <option
                      key={quantity.id}
                      value={quantity.id}
                      disabled={!isExactIfcQuantity(frozen.source, quantity)}
                    >
                      {quantity.value_state === 'known'
                        ? `${quantity.value} ${quantity.unit?.unit_id ?? quantity.raw_unit}`
                        : quantity.value_state}{' '}
                      · {quantity.quantity_semantics} · {quantity.net_gross} ·{' '}
                      {quantity.measurement_basis}
                    </option>
                  ))}
                </select>
              </Field>
              {chosen && (
                <>
                  <p>
                    {t('Izvirna vrednost:')}{' '}
                    <strong>
                      {chosen.raw_value} {chosen.raw_unit}
                    </strong>
                  </p>
                  <p>
                    {t('Razrešena vrednost:')}{' '}
                    <strong>
                      {chosen.value} {chosen.unit?.unit_id}
                    </strong>{' '}
                    · {chosen.quantity_semantics} · {chosen.net_gross}
                  </p>
                  <p>
                    <code>{chosen.source_path}</code>
                  </p>
                  <JsonDetails
                    value={chosen}
                    title={t('Preberi vsa polja točne izvorne količine')}
                  />
                </>
              )}
            </>
          ) : (
            <div className="form-grid">
              <Field
                label={t('Razlog izključitve IFC postavke')}
                name="ifc-interpretation-exclusion"
              >
                <textarea
                  id="ifc-interpretation-exclusion"
                  required
                  value={exclusionReason}
                  onChange={(event) => {
                    setExclusionReason(event.target.value);
                    setAck(false);
                  }}
                />
              </Field>
              <Field label={t('Identifikator pravila obsega')} name="ifc-interpretation-rule">
                <input
                  id="ifc-interpretation-rule"
                  required
                  value={rule}
                  onChange={(event) => {
                    setRule(event.target.value);
                    setAck(false);
                  }}
                />
              </Field>
            </div>
          )}
          <Field label={t('Utemeljitev pregleda IFC')} name="ifc-interpretation-reason">
            <textarea
              id="ifc-interpretation-reason"
              required
              value={reason}
              onChange={(event) => {
                setReason(event.target.value);
                setAck(false);
              }}
            />
          </Field>
          <label className="check-label">
            <input
              type="checkbox"
              required
              checked={ack}
              onChange={(event) => setAck(event.target.checked)}
            />
            {inclusion === 'included'
              ? t(
                  'Preveril sem izvirnik, obseg, točno vrednost, enoto in pomen količine ter izrecno potrjujem izbrano izvorno količino.',
                )
              : t(
                  'Preveril sem obseg in izrecno potrjujem izključitev postavke z navedenim pravilom.',
                )}
          </label>
          <ErrorNotice error={save.error} />
          <ErrorNotice error={reloadProject.error} />
          {save.error instanceof ApiError && [409, 412].includes(save.error.status) && (
            <Button
              type="button"
              variant="outline"
              disabled={reloadProject.isPending}
              onClick={() => reloadProject.mutate()}
            >
              {t('Osveži projekt za nov pregled IFC')}
            </Button>
          )}
          <Button
            disabled={
              save.isPending ||
              current.isPending ||
              !!current.error ||
              !ack ||
              !reason.trim() ||
              (inclusion === 'included' && (!chosen || !isExactIfcQuantity(frozen.source, chosen)))
            }
          >
            {t('Objavi pregledano IFC postavko')}
          </Button>
          <p className="muted">
            {t(
              'Ob zastareli reviziji zapri pregled in odpri postavko iz nove zbirke. Objavo in razlog pregleda ohrani nespremenljivo potrdilo.',
            )}
          </p>
        </form>
      )}
    </section>
  );
}
