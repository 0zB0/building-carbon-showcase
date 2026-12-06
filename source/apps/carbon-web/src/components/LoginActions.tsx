import { useState } from 'react';
import { t } from '../i18n';
import { Button, ErrorNotice } from './ui';
import './LoginActions.css';

export function LoginActions({
  login,
  loginGuest,
}: {
  login: () => Promise<void>;
  loginGuest?: () => Promise<void>;
}) {
  const [pending, setPending] = useState(false);
  const [error, setError] = useState<unknown>();
  async function start(action: () => Promise<void>) {
    setPending(true);
    setError(undefined);
    try {
      await action();
    } catch (reason) {
      setError(reason);
      setPending(false);
    }
  }
  return (
    <>
      <div className={`connection-actions${loginGuest ? ' login-layout' : ''}`}>
        {loginGuest && (
          <>
            <Button variant="outline" disabled={pending} onClick={() => void start(loginGuest)}>
              {t('Prijavi se kot gost')}
            </Button>
            <a className="login-qr" href="/guest" aria-label={t('Vstopi kot gost')}>
              <img
                src="/guest-login.svg"
                width="176"
                height="176"
                alt={t('QR koda za prijavo kot gost')}
              />
            </a>
          </>
        )}
        <Button disabled={pending} onClick={() => void start(login)}>
          {t('Prijavi se')}
        </Button>
      </div>
      {error !== undefined && <ErrorNotice error={error} />}
    </>
  );
}
