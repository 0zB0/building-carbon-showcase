import { useSyncExternalStore } from 'react';

export type Language = 'sl' | 'en';
export type Theme = 'light' | 'dark';
export type UiPreferences = Readonly<{ language: Language; theme: Theme }>;
export const preferenceKey = 'building-carbon.ui-preferences.v1';
const defaults: UiPreferences = { language: 'sl', theme: 'light' };

function readPreferences(): UiPreferences {
  try {
    const saved: unknown = JSON.parse(localStorage.getItem(preferenceKey) ?? 'null');
    if (!saved || typeof saved !== 'object') return defaults;
    const value = saved as Partial<UiPreferences>;
    return {
      language: value.language === 'en' ? 'en' : 'sl',
      theme: value.theme === 'dark' ? 'dark' : 'light',
    };
  } catch {
    return defaults;
  }
}
let current = readPreferences();
const listeners = new Set<() => void>();
function apply(preferences: UiPreferences) {
  if (typeof document === 'undefined') return;
  document.documentElement.lang = preferences.language;
  document.documentElement.dataset.theme = preferences.theme;
  document.documentElement.style.colorScheme = preferences.theme;
  document
    .querySelector('meta[name="theme-color"]')
    ?.setAttribute('content', preferences.theme === 'dark' ? '#171717' : '#fafafa');
}
function publish(next: UiPreferences) {
  if (current.language === next.language && current.theme === next.theme) return;
  current = next;
  apply(current);
  listeners.forEach((listener) => listener());
}
export function getPreferences(): UiPreferences {
  return current;
}
export function subscribePreferences(listener: () => void) {
  listeners.add(listener);
  return () => {
    listeners.delete(listener);
  };
}
export function setPreferences(next: Partial<UiPreferences>) {
  const value = { ...current, ...next };
  publish(value);
  try {
    localStorage.setItem(preferenceKey, JSON.stringify(value));
  } catch {
    /* Browser storage may be blocked; the current tab remains usable. */
  }
}
export function usePreferences() {
  return useSyncExternalStore(subscribePreferences, getPreferences, () => defaults);
}
export function useLocale() {
  return usePreferences().language;
}
export function getLocale() {
  return current.language === 'en' ? 'en-GB' : 'sl-SI';
}
apply(current);
if (typeof window !== 'undefined')
  window.addEventListener('storage', (event) => {
    if (event.key === preferenceKey || event.key === null) publish(readPreferences());
  });
