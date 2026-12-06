import { createContext, useContext } from 'react';
import Keycloak from 'keycloak-js';
import type { ApiClient } from './api/client';
import { ApiError } from './api/errors';

export type RuntimeConfig = Readonly<{
  apiBaseUrl: string;
  oidc: { url: string; realm: string; clientId: string };
  reportTemplateId?: string;
}>;
export interface Session {
  displayName: string;
  subject: string;
  login(): Promise<void>;
  logout(): Promise<void>;
  token(): Promise<string>;
}
export type AppContext = Readonly<{ api: ApiClient; session: Session; reportTemplateId?: string }>;
const Context = createContext<AppContext | null>(null);
export const AppContextProvider = Context.Provider;
export function useApp(): AppContext {
  const app = useContext(Context);
  if (!app) throw new Error('APP_CONTEXT_REQUIRED');
  return app;
}

export function readConfig(value: unknown): RuntimeConfig {
  if (!value || typeof value !== 'object')
    throw new Error('Konfiguracije aplikacije ni mogoče prebrati.');
  const config = value as Partial<RuntimeConfig>;
  if (Object.keys(value).some((key) => !['apiBaseUrl', 'oidc', 'reportTemplateId'].includes(key)))
    throw new Error('Javna konfiguracija vsebuje nepodprta polja.');
  if (
    !config.oidc ||
    typeof config.oidc.url !== 'string' ||
    typeof config.oidc.realm !== 'string' ||
    !config.oidc.realm ||
    typeof config.oidc.clientId !== 'string' ||
    !config.oidc.clientId
  ) {
    throw new Error('Manjka odobrena konfiguracija OIDC: url, realm in clientId v /config.json.');
  }
  if (Object.keys(config.oidc).some((key) => !['url', 'realm', 'clientId'].includes(key)))
    throw new Error(
      'OIDC konfiguracija sme vsebovati samo javne reference url, realm in clientId.',
    );
  if (config.apiBaseUrl !== undefined && typeof config.apiBaseUrl !== 'string')
    throw new Error('apiBaseUrl mora biti javna pot API.');
  if (
    config.reportTemplateId !== undefined &&
    (typeof config.reportTemplateId !== 'string' ||
      !/^[A-Za-z0-9][A-Za-z0-9_.:-]{0,127}$/u.test(config.reportTemplateId))
  )
    throw new Error('reportTemplateId mora biti javna oznaka nameščene predloge.');
  const url = new URL(config.oidc.url);
  if (
    url.protocol !== 'https:' &&
    !(url.protocol === 'http:' && ['localhost', '127.0.0.1', '[::1]'].includes(url.hostname))
  )
    throw new Error('OIDC potrebuje HTTPS.');
  if (url.username || url.password || url.search || url.hash)
    throw new Error('OIDC URL mora biti javna referenca brez poverilnic.');
  return {
    apiBaseUrl: config.apiBaseUrl ?? '/api/v1',
    oidc: config.oidc,
    ...(config.reportTemplateId ? { reportTemplateId: config.reportTemplateId } : {}),
  };
}
export async function initializeApp(
  onExpired: () => void,
): Promise<AppContext | { login: () => Promise<void>; loginGuest?: () => Promise<void> }> {
  const response = await fetch('/config.json', {
    cache: 'no-store',
    credentials: 'same-origin',
    redirect: 'error',
  });
  if (!response.ok) throw new Error('Manjka /config.json.');
  const configText = await response.text();
  if (configText.length > 16_384) throw new Error('Javna konfiguracija je prevelika.');
  // Deployment config contains strings only. Domain transport always uses the
  // shared strict parser; it is loaded with the authenticated application.
  const config = readConfig(JSON.parse(configText) as unknown);
  const keycloak = new Keycloak(config.oidc);
  const redirectUri = new URL('/oidc/callback', window.location.origin).href;
  const callback = window.location.pathname === '/oidc/callback';
  const guestEntry = window.location.pathname === '/guest';
  let authenticated: boolean;
  try {
    authenticated = await keycloak.init({
      ...(guestEntry ? {} : { onLoad: 'check-sso' as const }),
      flow: 'standard',
      pkceMethod: 'S256',
      responseMode: 'query',
      redirectUri,
      checkLoginIframe: false,
    });
  } finally {
    // The adapter consumes the authorization response before routing starts.
    // Return navigation uses no persistent state or caller-controlled URL.
    if (callback) window.history.replaceState(null, '', '/');
  }
  const login = () => keycloak.login({ redirectUri });
  if (guestEntry || !authenticated) {
    const publicGuest =
      config.oidc.url === 'https://carbon-auth.ozbejbohanec.com' &&
      config.oidc.realm === 'carbon' &&
      config.oidc.clientId === 'building-carbon-spa';
    return {
      login,
      ...(publicGuest
        ? {
            async loginGuest() {
              const authorization = await keycloak.createLoginUrl({
                redirectUri,
                prompt: 'login',
                loginHint: 'gost',
              });
              const entry = new URL('/resources/carbon-guest/', config.oidc.url);
              // The adapter owns the PKCE verifier and callback state. Only the
              // public authorization request crosses to the same-origin form helper.
              entry.hash = encodeURIComponent(authorization);
              window.location.assign(entry.href);
            },
          }
        : {}),
    };
  }
  const { ApiClient } = await import('./api/client');
  keycloak.onAuthLogout = onExpired;
  keycloak.onTokenExpired = () => {
    void keycloak.updateToken(30).catch(onExpired);
  };
  const session: Session = {
    displayName:
      keycloak.tokenParsed?.name ??
      keycloak.tokenParsed?.preferred_username ??
      'Prijavljeni uporabnik',
    subject: keycloak.subject ?? '',
    login,
    logout: () =>
      keycloak.logout({
        redirectUri: new URL('/', window.location.origin).href,
        logoutMethod: 'POST',
      }),
    async token() {
      try {
        await keycloak.updateToken(30);
      } catch {
        onExpired();
        throw new ApiError(401, 'AUTHENTICATION_REQUIRED', 'Seja je potekla.');
      }
      if (!keycloak.token)
        throw new ApiError(401, 'AUTHENTICATION_REQUIRED', 'Za nadaljevanje je potrebna prijava.');
      return keycloak.token;
    },
  };
  return {
    api: new ApiClient(config.apiBaseUrl, session.token, fetch, onExpired),
    session,
    reportTemplateId: config.reportTemplateId,
  };
}
