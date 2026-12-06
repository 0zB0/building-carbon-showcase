import { t, useLocale } from '../i18n';
import type { ScheduleLine } from '../domain/workbenchSchedule';
import { componentProposals } from '../domain/workbenchComponents';

export function ComponentProposals({ line }: { line: ScheduleLine }) {
  useLocale();
  const proposals = componentProposals(line);
  if (!proposals.length) return null;
  return (
    <section className="component-proposals" aria-label={t('Predlog razdelitve materialov')}>
      <h3>{t('Predlagane komponente in pretvorbe')}</h3>
      <p>
        {t(
          'Razdelitev je predlog za pregled. V izračunu uporabi komponente ali prvotno postavko; obeh ne seštevaj.',
        )}
      </p>
      {proposals.map((p) => (
        <article key={p.id} className="epd-match-candidate">
          <h4>{p.name}</h4>
          <blockquote>{p.sourceQuote}</blockquote>
          <strong>{p.formula ?? t('Količina še ni določena')}</strong>
          <p>
            {t('Izvor: ')}
            {p.source.sheet}
            {t(', vrstica ')}
            {p.source.row}
            {t(', celica ')}
            {p.source.cell} · {p.source.parent}
          </p>
          <ul>
            {p.issues.map((issue) => (
              <li key={issue}>{t(issue)}</li>
            ))}
          </ul>
        </article>
      ))}
    </section>
  );
}
