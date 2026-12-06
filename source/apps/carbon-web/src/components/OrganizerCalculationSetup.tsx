import { useEffect, useRef, useState } from 'react';
import { useQuery } from '@tanstack/react-query';
import { Link } from 'react-router';
import { Calculator } from 'lucide-react';
import { useApp } from '../auth';
import { t, useLocale } from '../i18n';
import {
  connectOrganizerCalculation,
  prepareOrganizerCalculation,
} from '../domain/organizerCalculation';
import type { OrganizerPackage } from '../domain/organizerPackage';
import { readScheduleInWorker } from '../domain/workbenchDocuments';
import { useWorkbenchSession } from './WorkbenchSession';
import { Button, ErrorNotice, Field, Notice } from './ui';

export function OrganizerCalculationSetup({
  data,
  sourceHash,
  readOnly,
  unsaved,
}: {
  data: OrganizerPackage;
  sourceHash: string;
  readOnly: boolean;
  unsaved: boolean;
}) {
  useLocale();
  const { api } = useApp();
  const session = useWorkbenchSession();
  const saved = session.journey.organizerCalculation;
  const [country, setCountry] = useState(saved?.body.location.country ?? '');
  const [profileId, setProfileId] = useState(saved?.body.methodology_profile_revision_id ?? '');
  const [variantId, setVariantId] = useState(saved?.variantId ?? '');
  const [running, setRunning] = useState(false);
  const [error, setError] = useState<unknown>(null);
  const flight = useRef<AbortController | null>(null);
  useEffect(() => () => flight.current?.abort(), []);
  const profiles = useQuery({
    queryKey: ['profiles'],
    queryFn: async ({ signal }) =>
      (await api.call('listMethodologyProfiles', { query: { limit: 200 }, signal })).data,
  });
  const assessment = session.journey.organizerAssessment;
  const complete =
    !!assessment &&
    assessment.sourceHash === sourceHash &&
    Object.values(assessment.fields).every((value) => !!value.trim());
  const resumable = !!saved && !saved.initialized;
  const disabled = readOnly || running || session.busy || session.persistence === 'error';
  const changed =
    !saved ||
    JSON.stringify(saved.assessment) !== JSON.stringify(assessment) ||
    saved.body.location.label !== assessment?.fields.location ||
    saved.body.assessment_start_year !== Number(assessment?.fields.startYear) ||
    Number(saved.body.reference_period.value) !== Number(assessment?.fields.referencePeriod) ||
    saved.body.functional_equivalent !== assessment?.fields.functionalEquivalence ||
    saved.body.assessment_purpose !== assessment?.fields.methodology ||
    saved.body.location.country !== country ||
    saved.body.methodology_profile_revision_id !== profileId ||
    saved.variantId !== variantId;
  async function connect() {
    if (disabled || !assessment || unsaved) return;
    const abort = new AbortController();
    flight.current = abort;
    setRunning(true);
    session.setBusy(true);
    setError(null);
    try {
      let checkpoint = resumable ? saved : undefined;
      if (!checkpoint) {
        const profile = profiles.data?.items.find((entry) => entry.id === profileId);
        if (!profile) throw new Error('Izberi metodološki profil.');
        const source = (
          await api.call('getProject', { path: { id: data.projectId }, signal: abort.signal })
        ).data;
        checkpoint = await prepareOrganizerCalculation(
          data,
          assessment,
          source,
          profile,
          variantId,
          country,
        );
        await session.saveJourney({ ...session.journey, organizerCalculation: checkpoint });
      }
      await connectOrganizerCalculation(
        api,
        data,
        checkpoint.assessment,
        checkpoint,
        async (value) => {
          await session.saveJourney({ ...session.journey, organizerCalculation: value });
        },
        readScheduleInWorker,
        abort.signal,
      );
    } catch (failure) {
      if (!abort.signal.aborted) setError(failure);
    } finally {
      session.setBusy(false);
      setRunning(false);
      flight.current = null;
    }
  }
  const target = saved?.initialized ? `/projects/${saved.project!.project_id}` : null;
  return (
    <section
      className="organizer-calculation-setup"
      aria-label={t('Povezava s celotnim življenjskim ciklom')}
    >
      <h3>
        <Calculator size={18} aria-hidden="true" /> {t('Celoten življenjski cikel v izračunu')}
      </h3>
      <p>
        {t(
          'Vneseni kontekst se prenese v izračunski projekt skupaj z IFC in popisom ene variante. Tam dopolni prevoz, zamenjave, energijo, vodo in EPD-povezave; izračun uporabi njihove shranjene revizije.',
        )}
      </p>
      {!complete && (
        <Notice>
          {t(
            'Najprej izpolni in shrani vseh šest polj konteksta. Številčni rezultat potrebuje tudi količine in faktorje za izbrane faze.',
          )}
        </Notice>
      )}
      <fieldset className="form-grid" disabled={disabled || resumable}>
        <Field name="assessment-country" label={t('Država (koda ISO)')}>
          <input
            id="assessment-country"
            value={country}
            maxLength={2}
            placeholder="SI"
            onChange={(event) => setCountry(event.target.value.toUpperCase())}
          />
        </Field>
        <Field name="assessment-variant" label={t('Varianta za izračun')}>
          <select
            id="assessment-variant"
            value={variantId}
            onChange={(event) => setVariantId(event.target.value)}
          >
            <option value="">{t('Izberi eno varianto')}</option>
            {data.variants.map((variant) => (
              <option key={variant.id} value={variant.id}>
                {variant.name}
              </option>
            ))}
          </select>
        </Field>
        <Field name="assessment-profile" label={t('Računski metodološki profil')}>
          <select
            id="assessment-profile"
            value={profileId}
            onChange={(event) => setProfileId(event.target.value)}
          >
            <option value="">{t('Izberi metodološki profil')}</option>
            {profiles.data?.items.map((profile) => (
              <option key={profile.id} value={profile.id}>
                {profile.version} · {profile.purpose}
              </option>
            ))}
          </select>
        </Field>
      </fieldset>
      <ErrorNotice error={error ?? profiles.error} />
      {unsaved && <p>{t('Pred povezovanjem shrani spremembe konteksta.')}</p>}
      {(!target || changed) && (
        <div className="actions organizer-assessment-actions">
          <Button
            disabled={
              disabled ||
              unsaved ||
              !complete ||
              (!resumable && (!/^[A-Z]{2}$/u.test(country) || !variantId || !profileId))
            }
            onClick={() => void connect()}
          >
            {running
              ? t('Povezujem izračunski projekt …')
              : resumable
                ? t('Nadaljuj povezovanje z izračunom')
                : target
                  ? t('Uporabi spremenjeni kontekst v novi računski različici')
                  : t('Uporabi podatke v izračunskem projektu')}
          </Button>
        </div>
      )}
      {target && (
        <>
          {changed && (
            <Notice tone="warning">
              {t(
                'Kontekst je spremenjen. Prejšnji izračunski projekt ohrani svoje vhode; za nove podatke pripravi novo računsko različico.',
              )}
            </Notice>
          )}
          <nav className="actions" aria-label={t('Računski postopki življenjskega cikla')}>
            <Button asChild>
              <Link to={`${target}/workflow`}>{t('Odpri povezani izračunski projekt')}</Link>
            </Button>
            <Link to={`${target}/scope`}>{t('Obseg ocene')}</Link>
            <Link to={`${target}/lifecycle`}>{t('Prevoz in življenjski scenarij')}</Link>
            <Link to={`${target}/building-use`}>{t('Uporaba stavbe')}</Link>
            <Link to={`${target}/results`}>{t('Izračun')}</Link>
          </nav>
        </>
      )}
    </section>
  );
}
