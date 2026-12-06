import { Moon, Sun } from 'lucide-react';
import { usePreferences, setPreferences } from '../preferences';
import { t } from '../i18n';

export function AppearanceControls() {
  const { theme, language } = usePreferences();
  const label = theme === 'light' ? t('Vklopi temni način') : t('Vklopi svetli način');
  return (
    <div className="appearance-controls">
      <button
        type="button"
        className="theme-toggle"
        aria-label={label}
        title={label}
        onClick={() => setPreferences({ theme: theme === 'light' ? 'dark' : 'light' })}
      >
        {theme === 'light' ? (
          <Moon size={20} aria-hidden="true" />
        ) : (
          <Sun size={20} aria-hidden="true" />
        )}
      </button>
      <select
        className="language-select"
        aria-label={t('Jezik vmesnika')}
        value={language}
        onChange={(event) =>
          setPreferences({ language: event.target.value === 'en' ? 'en' : 'sl' })
        }
      >
        <option value="sl" lang="sl">
          SL · Slovenščina
        </option>
        <option value="en" lang="en">
          EN · English
        </option>
      </select>
    </div>
  );
}
