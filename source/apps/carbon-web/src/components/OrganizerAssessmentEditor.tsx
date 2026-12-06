import { useEffect, useState } from 'react';
import {
  CalendarDays,
  Clock3,
  FileCheck2,
  GitCompareArrows,
  MapPin,
  Save,
  Workflow,
} from 'lucide-react';
import { t, useLocale } from '../i18n';
import { Button, ErrorNotice, Field, Notice, Panel } from './ui';
import { useWorkbenchSession } from './WorkbenchSession';
import { emptyAssessmentFields, prepareOrganizerAssessment } from '../domain/organizerAssessment';
import type { OrganizerAssessmentFields } from '../domain/organizerAssessment';
import type { OrganizerPackage } from '../domain/organizerPackage';
import { OrganizerCalculationSetup } from './OrganizerCalculationSetup';
import './OrganizerAssessmentEditor.css';

const assessmentHelp = {
  location: [
    'Kraj in država, kjer stoji ali bo stala ocenjevana stavba.',
    'Pomaga določiti geografski kontekst energetskih virov in dobavnih poti.',
    'Primer: Maribor, Slovenija. Razdalje prevoza se vnesejo posebej.',
  ],
  startYear: [
    'Koledarsko leto, v katerem se začne izbrano obdobje ocene.',
    'Določa časovni okvir uporabe stavbe in načrtovanih dogodkov.',
    'Primer: 2026 za oceno, ki se začne v letu 2026.',
  ],
  referencePeriod: [
    'Število let uporabe stavbe, ki jih zajema ocena.',
    'Uporablja se pri obravnavi zamenjav ter porabe energije in vode skozi čas.',
    'Primer: 60 let. Vnesi več kot 0 in največ 1000 let.',
  ],
  functionalEquivalence: [
    'Skupna uporabnost in zahtevane lastnosti primerjanih variant.',
    'Opiši namembnost, površino ali kapaciteto in zahtevano raven udobja.',
    'Primer: enaka stanovanjska površina in toplotno ugodje pri vseh treh variantah.',
  ],
  methodology: [
    'Pravila in življenjske faze, ki jih vključuje ocena.',
    'Proizvodnja, prevoz, uporaba in konec življenjske dobe imajo ločene vhodne podatke.',
    'Izbrane faze in računski profil morajo biti določeni tudi v strukturiranih vhodih.',
  ],
  environmentalSources: [
    'Izvorni EPD-ji in drugi dokumenti, iz katerih izhajajo emisijski faktorji.',
    'Navedi oznako dokumenta, povezavo, veljavnost ter material, na katerega se nanaša.',
    'Za številčni izračun je potrebna povezava količine z vrednostjo faktorja, njegovo enoto in fazo.',
  ],
} as const;

export function OrganizerAssessmentEditor({
  sourceHash,
  readOnly = false,
  data,
}: {
  sourceHash: string;
  readOnly?: boolean;
  data?: OrganizerPackage;
}) {
  useLocale();
  const session = useWorkbenchSession();
  const stored = session.journey.organizerAssessment;
  const stale = !!stored && stored.sourceHash !== sourceHash;
  const [fields, setFields] = useState<OrganizerAssessmentFields>(() => ({
    ...(stale ? emptyAssessmentFields : (stored?.fields ?? emptyAssessmentFields)),
  }));
  const [saving, setSaving] = useState(false);
  const [saved, setSaved] = useState(false);
  const [error, setError] = useState<unknown>(null);
  const dirty = JSON.stringify(fields) !== JSON.stringify(stored?.fields ?? emptyAssessmentFields);
  const disabled =
    saving ||
    readOnly ||
    stale ||
    session.busy ||
    session.persistence === 'loading' ||
    session.persistence === 'error';
  useEffect(() => {
    if (!dirty) return;
    const warn = (event: BeforeUnloadEvent) => {
      event.preventDefault();
      event.returnValue = '';
    };
    window.addEventListener('beforeunload', warn);
    return () => window.removeEventListener('beforeunload', warn);
  }, [dirty]);
  function change(key: keyof OrganizerAssessmentFields, value: string) {
    setFields((previous) => ({ ...previous, [key]: value }));
    setSaved(false);
    setError(null);
  }
  async function save() {
    if (disabled) return;
    setSaving(true);
    setSaved(false);
    setError(null);
    try {
      const draft = prepareOrganizerAssessment(sourceHash, fields);
      await session.saveJourney({ ...session.journey, organizerAssessment: draft });
      setFields({ ...draft.fields });
      setSaved(true);
    } catch (failure) {
      setError(failure);
    } finally {
      setSaving(false);
    }
  }
  return (
    <Panel className="organizer-assessment">
      <h2>{t('Ročni vnos podatkov za oceno ogljičnega odtisa')}</h2>
      <p>
        {t(
          'Dopolni podatke, ki jih izvorni paket ne vsebuje. Prazna polja ostanejo neopredeljena.',
        )}
      </p>
      <ErrorNotice error={error ?? session.persistenceError} />
      {stale && (
        <Notice tone="warning">
          {t('Podatki pripadajo drugi različici izvornega paketa. Ponovno odpri ustrezni projekt.')}
        </Notice>
      )}
      <form
        onSubmit={(event) => {
          event.preventDefault();
          void save();
        }}
      >
        <fieldset disabled={disabled}>
          <Field
            name="assessment-location"
            label={t('Lokacija stavbe')}
            icon={<MapPin size={16} aria-hidden="true" />}
            help={assessmentHelp.location}
          >
            <input
              id="assessment-location"
              value={fields.location}
              maxLength={500}
              onChange={(event) => change('location', event.target.value)}
            />
          </Field>
          <div className="form-grid">
            <Field
              name="assessment-year"
              label={t('Leto začetka ocene')}
              icon={<CalendarDays size={16} aria-hidden="true" />}
              help={assessmentHelp.startYear}
            >
              <input
                id="assessment-year"
                type="number"
                min={1}
                max={9999}
                step={1}
                value={fields.startYear}
                onChange={(event) => change('startYear', event.target.value)}
              />
            </Field>
            <Field
              name="assessment-period"
              label={t('Referenčno obdobje (let)')}
              icon={<Clock3 size={16} aria-hidden="true" />}
              help={assessmentHelp.referencePeriod}
            >
              <input
                id="assessment-period"
                inputMode="decimal"
                maxLength={8}
                pattern="(?:0|[1-9][0-9]{0,3})(?:[.,][0-9]{1,3})?"
                value={fields.referencePeriod}
                aria-describedby="assessment-period-help"
                onChange={(event) => change('referencePeriod', event.target.value)}
              />
              <small id="assessment-period-help">
                {t('Več kot 0 in največ 1000 let; največ tri decimalna mesta.')}
              </small>
            </Field>
          </div>
          <Field
            name="assessment-equivalence"
            label={t('Funkcionalna enakovrednost variant')}
            icon={<GitCompareArrows size={16} aria-hidden="true" />}
            help={assessmentHelp.functionalEquivalence}
          >
            <textarea
              id="assessment-equivalence"
              rows={3}
              maxLength={4000}
              value={fields.functionalEquivalence}
              onChange={(event) => change('functionalEquivalence', event.target.value)}
            />
          </Field>
          <Field
            name="assessment-methodology"
            label={t('Metodologija in vključene faze')}
            icon={<Workflow size={16} aria-hidden="true" />}
            help={assessmentHelp.methodology}
          >
            <textarea
              id="assessment-methodology"
              rows={3}
              maxLength={4000}
              value={fields.methodology}
              onChange={(event) => change('methodology', event.target.value)}
            />
          </Field>
          <Field
            name="assessment-sources"
            label={t('EPD-ji, emisijski faktorji in potrjene povezave')}
            icon={<FileCheck2 size={16} aria-hidden="true" />}
            help={assessmentHelp.environmentalSources}
          >
            <textarea
              id="assessment-sources"
              rows={3}
              maxLength={4000}
              aria-describedby="assessment-sources-help"
              value={fields.environmentalSources}
              onChange={(event) => change('environmentalSources', event.target.value)}
            />
            <small id="assessment-sources-help">
              {t(
                'Navedi vire, oznake EPD-jev, povezave in opombe o pregledu. Ta opis ne ustvari faktorjev ali potrjenih povezav za izračun.',
              )}
            </small>
          </Field>
          {(dirty || saving) && (
            <div className="actions organizer-assessment-actions">
              <Button type="submit" disabled={!dirty}>
                <Save size={16} aria-hidden="true" />
                {saving ? t('Shranjujem …') : t('Shrani podatke')}
              </Button>
              <Button
                type="button"
                variant="outline"
                disabled={!dirty}
                onClick={() => {
                  setFields({ ...(stored?.fields ?? emptyAssessmentFields) });
                  setError(null);
                  setSaved(false);
                }}
              >
                {t('Prekliči spremembe')}
              </Button>
            </div>
          )}
        </fieldset>
      </form>
      <p role="status" aria-live="polite">
        {saving
          ? t('Shranjujem …')
          : saved && session.persistence !== 'local'
            ? t('Podatki so shranjeni na projektu.')
            : dirty
              ? t('Neshranjene spremembe.')
              : stored
                ? t('Ročno vneseni podatki · za pregled.')
                : t('Podatki še niso vneseni.')}
      </p>
      {data && (
        <OrganizerCalculationSetup
          data={data}
          sourceHash={sourceHash}
          readOnly={readOnly}
          unsaved={dirty || saving}
        />
      )}
    </Panel>
  );
}
