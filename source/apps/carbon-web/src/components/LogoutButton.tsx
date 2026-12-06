import { useRef, useState } from 'react';
import { useQueryClient } from '@tanstack/react-query';
import { LogOut } from 'lucide-react';
import { toast } from 'sonner';
import { useApp } from '../auth';
import { t, useLocale } from '../i18n';
import { Button } from './ui';

export function LogoutButton() {
  useLocale();
  const { session } = useApp();
  const cache = useQueryClient();
  const started = useRef(false);
  const [pending, setPending] = useState(false);
  const label = pending ? t('Odjavljanje …') : t('Odjava');

  async function logout() {
    if (started.current) return;
    started.current = true;
    setPending(true);
    try {
      await cache.cancelQueries();
      cache.clear();
      await session.logout();
    } catch {
      started.current = false;
      setPending(false);
      toast.error(t('Odjava ni uspela. Poskusi znova.'));
    }
  }

  return (
    <Button
      type="button"
      variant="outline"
      className="logout-button"
      onClick={() => void logout()}
      disabled={pending}
      aria-label={label}
      aria-busy={pending}
      title={label}
    >
      <LogOut size={18} aria-hidden="true" />
      <span>{label}</span>
    </Button>
  );
}
