import { useState } from 'react';
import { Link, useParams } from 'react-router';
import { t, useLocale } from '../i18n';
import { Button, Notice } from '../components/ui';

export const activityPages = {
  'carbon-demo': { label: '3D-demo in primerjava', path: '' },
  passport: { label: 'Demo potni list', path: 'passport' },
  helmet: { label: 'Čelada in senzorji', path: 'helmet' },
  blackbox: { label: 'Črna skrinjica', path: 'blackbox' },
  pitch: { label: 'Predstavitev', path: 'pitch' },
  'energy-study': { label: 'Varčna hiša', path: null },
} as const;

export function ProjectActivity() {
  useLocale();
  const { activity = 'carbon-demo' } = useParams();
  const [loaded, setLoaded] = useState(false);
  const entry = activityPages[activity as keyof typeof activityPages];
  if (!entry) return <Notice>{t('Pogled ne obstaja.')}</Notice>;
  const src = entry.path === null ? '/activities/energy/' : `/activities/demo/${entry.path}`;
  return (
    <section className="project-activity">
      <div className="page-heading">
        <h1>{t(entry.label)}</h1>
        <Button asChild variant="outline">
          <a href={src} target="_blank" rel="noopener noreferrer">
            {t('Odpri samostojno')}
          </a>
        </Button>
      </div>
      <Notice>
        {t(
          'Ločen demonstracijski prikaz. Izbire ne spreminjajo podatkov ali potrditev odprtega projekta. EPD-povezave in tehnično ustreznost je treba pregledati.',
        )}
      </Notice>
      <p className="muted">
        {t('Za podatke odprtega projekta uporabi')}{' '}
        <Link to="../model">{t('3D model in scenariji')}</Link>.
      </p>
      {!loaded && <p role="status">{t('Nalagam prikaz …')}</p>}
      <p>
        <a href="/activities/hardware/nicla/nicla.ino" download>
          Arduino Nicla
        </a>{' '}
        ·{' '}
        <a href="/activities/hardware/blackbox/blackbox.ino" download>
          ESP32
        </a>{' '}
        ·{' '}
        <a href="/activities/hardware/print/hiska-korent-dev-100mm.stl" download>
          STL 100 mm
        </a>{' '}
        ·{' '}
        <a href="/activities/hardware/print/hiska-korent-dev-70mm.stl" download>
          STL 70 mm
        </a>
      </p>
      <iframe
        key={src}
        title={t(entry.label)}
        src={src}
        onLoad={() => setLoaded(true)}
        className="activity-frame"
        allow="serial; bluetooth; fullscreen"
        allowFullScreen
      />
    </section>
  );
}
