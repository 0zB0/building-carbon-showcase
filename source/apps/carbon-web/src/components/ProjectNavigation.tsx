import type { ReactNode } from 'react';
import { Link } from 'react-router';
import { t } from '../i18n';

type Destination = {
  to?: string;
  value: string;
  label: string;
  icon: ReactNode;
  help: string;
};

type Props = {
  groups: { id: string; label: string; items: Destination[] }[];
  activeValue: string;
  expanded: boolean;
  onNavigate: () => void;
};

export function ProjectNavigation({ groups, activeValue, expanded, onNavigate }: Props) {
  return (
    <nav id="project-navigation" aria-label={t('Navigacija projekta')} data-expanded={expanded}>
      {groups.map((group) => (
        <section key={group.id} aria-label={group.label}>
          <h2>{group.label}</h2>
          <ul>
            {group.items.map((item) => (
              <li key={item.value}>
                <Link
                  to={item.to ?? item.value}
                  aria-current={activeValue === item.value ? 'page' : undefined}
                  onClick={onNavigate}
                >
                  {item.icon} {item.label}
                </Link>
              </li>
            ))}
          </ul>
        </section>
      ))}
    </nav>
  );
}
