import { t, useLocale } from '../i18n';
import { Children, cloneElement, isValidElement, forwardRef, useRef } from 'react';
import type { ButtonHTMLAttributes, HTMLAttributes, ReactNode } from 'react';
import { Slot } from '@radix-ui/react-slot';
import { clsx } from 'clsx';
import { twMerge } from 'tailwind-merge';
import {
  AlertCircle,
  ArrowRight,
  Check,
  Circle,
  Info,
  LoaderCircle,
  TriangleAlert,
  X,
} from 'lucide-react';
import type { LucideIcon } from 'lucide-react';
import { ApiError } from '../api/errors';
import { HelpTip } from './Tooltip';

export function cn(...values: Parameters<typeof clsx>): string {
  return twMerge(clsx(values));
}
export const Button = forwardRef<
  HTMLButtonElement,
  ButtonHTMLAttributes<HTMLButtonElement> & {
    variant?: 'primary' | 'outline' | 'quiet' | 'danger';
    asChild?: boolean;
  }
>(function Button({ className, variant = 'primary', asChild, children, ...props }, ref) {
  useLocale();
  const Component = asChild ? Slot : 'button';
  return (
    <Component ref={ref} className={cn('button', `button-${variant}`, className)} {...props}>
      {typeof children === 'string' ? t(children) : children}
    </Component>
  );
});
export function Panel({ className, ...props }: HTMLAttributes<HTMLElement>) {
  useLocale();
  return <section className={cn('panel', className)} {...props} />;
}
export function PageTitle({
  title,
  description,
  action,
  tone = 'green',
  embedded = false,
}: {
  eyebrow?: string;
  title: string;
  description?: string;
  action?: ReactNode;
  icon?: LucideIcon;
  tone?: 'green' | 'blue' | 'amber' | 'violet';
  embedded?: boolean;
}) {
  useLocale();
  if (embedded) return description ? <p className="lede">{t(description)}</p> : null;
  return (
    <div className="page-heading" data-tone={tone}>
      <div className="page-heading-main">
        <div className="page-heading-copy">
          <h1>{t(title)}</h1>
          {description && <p className="lede">{t(description)}</p>}
        </div>
      </div>
      {action}
    </div>
  );
}
export function SectionTitle({ icon: Icon, children }: { icon: LucideIcon; children: ReactNode }) {
  useLocale();
  return (
    <h2 className="section-title">
      <span className="section-symbol">
        <Icon size={18} strokeWidth={1.8} aria-hidden="true" />
      </span>
      {typeof children === 'string' ? t(children) : children}
    </h2>
  );
}
export function Status({
  children,
  tone = 'neutral',
}: {
  children: ReactNode;
  tone?: 'neutral' | 'success' | 'warning' | 'error';
}) {
  useLocale();
  return (
    <span className={`status status-${tone}`}>
      {tone === 'success' && <Check size={12} strokeWidth={2.5} aria-hidden="true" />}
      {tone === 'warning' && <TriangleAlert size={12} aria-hidden="true" />}
      {tone === 'error' && <X size={12} strokeWidth={2.5} aria-hidden="true" />}
      {tone === 'neutral' && <Circle size={6} fill="currentColor" aria-hidden="true" />}
      {typeof children === 'string' ? t(children) : children}
    </span>
  );
}
export const toneFor = (state: string) =>
  ['succeeded', 'accepted', 'current', 'comparable', 'approved', 'issued', 'verified'].includes(
    state,
  )
    ? ('success' as const)
    : ['failed', 'blocked', 'rejected', 'incompatible'].includes(state)
      ? ('error' as const)
      : ['partial', 'conditional', 'in_review', 'experimental', 'planned'].includes(state)
        ? ('warning' as const)
        : ('neutral' as const);
export function Busy({ children = 'Nalagam podatke …' }: { children?: ReactNode }) {
  useLocale();
  return (
    <div className="busy" role="status">
      <span className="busy-indicator">
        <LoaderCircle size={19} className="spin" aria-hidden="true" />
      </span>
      <span>{typeof children === 'string' ? t(children) : children}</span>
    </div>
  );
}
export function ErrorNotice({ error, retry }: { error: unknown; retry?: () => void }) {
  useLocale();
  if (!error) return null;
  const api = error instanceof ApiError ? error : null;
  return (
    <div className="notice notice-error" role="alert">
      <AlertCircle size={20} aria-hidden="true" />
      <div>
        <strong>
          {api?.status === 409 || api?.status === 412
            ? t('Podatki so se vmes spremenili.')
            : t('Dejanja ni mogoče dokončati.')}
        </strong>
        <p>{error instanceof Error ? t(error.message) : t('Neznana napaka.')}</p>
        {api?.problem && (
          <>
            <p>{t(api.problem.allowed_next_action)}</p>
            <small>
              {t('Koda: ')}
              {api.code}
              {t(' · Zahteva: ')}
              {api.problem.request_id}
              {api.problem.data_path && t(' · Polje: {0}', { 0: api.problem.data_path })}
            </small>
          </>
        )}
        {(api?.status === 409 || api?.status === 412) && (
          <p>
            {t(
              'Lokalni vnos je ohranjen. Osveži podatke in preglej spremembo pred ponovno oddajo.',
            )}
          </p>
        )}
        {retry && (
          <Button variant="outline" onClick={retry}>
            {t('Poskusi ponovno')}
          </Button>
        )}
      </div>
    </div>
  );
}
export function Empty({
  title,
  children,
  action,
}: {
  title: string;
  children?: ReactNode;
  action?: ReactNode;
}) {
  useLocale();
  return (
    <div className="empty">
      <span className="empty-marker" aria-hidden="true">
        <ArrowRight size={24} />
      </span>
      <h2>{t(title)}</h2>
      {children && <p>{typeof children === 'string' ? t(children) : children}</p>}
      {action}
    </div>
  );
}
export function Notice({
  children,
  tone = 'info',
}: {
  children: ReactNode;
  tone?: 'info' | 'warning';
}) {
  useLocale();
  const Icon = tone === 'warning' ? TriangleAlert : Info;
  return (
    <div className={`notice notice-${tone} notice-with-icon`}>
      <Icon size={18} aria-hidden="true" />
      <div className="notice-copy">{typeof children === 'string' ? t(children) : children}</div>
    </div>
  );
}
export function Field({
  label,
  name,
  children,
  hint,
  help,
  error,
  icon,
}: {
  label: string;
  name: string;
  children: ReactNode;
  hint?: string;
  help?: string | readonly string[];
  error?: string;
  icon?: ReactNode;
}) {
  useLocale();
  return (
    <div className="field">
      <div className="field-label">
        <label htmlFor={name}>
          {icon}
          {t(label)}
        </label>
        {help && <HelpTip label={t(label)}>{help}</HelpTip>}
      </div>
      {Children.map(children, (child) => {
        if (
          !isValidElement<{ id?: string; 'aria-describedby'?: string; 'aria-invalid'?: boolean }>(
            child,
          ) ||
          typeof child.type !== 'string' ||
          !['input', 'textarea', 'select'].includes(child.type)
        )
          return child;
        return cloneElement(child, {
          'aria-describedby':
            [child.props['aria-describedby'], hint && `${name}-hint`, error && `${name}-error`]
              .filter(Boolean)
              .join(' ') || undefined,
          'aria-invalid': error ? true : child.props['aria-invalid'],
        });
      })}
      {hint && <small id={`${name}-hint`}>{t(hint)}</small>}
      {error && (
        <p className="field-error" id={`${name}-error`} role="alert">
          {error}
        </p>
      )}
    </div>
  );
}
export function JsonDetails({
  value,
  title = 'Revizije in tehnični podatki',
}: {
  value: unknown;
  title?: string;
}) {
  useLocale();
  return (
    <details className="technical">
      <summary>{t(title)}</summary>
      <pre>{JSON.stringify(value, null, 2)}</pre>
    </details>
  );
}
export function Hash({ value }: { value: string }) {
  useLocale();
  return <code title={value}>{value.slice(0, 12)}</code>;
}
export function useIntentKey() {
  const previous = useRef<{ signature: string; key: string } | null>(null);
  return {
    key(value: unknown) {
      const signature = JSON.stringify(value);
      if (previous.current?.signature !== signature)
        previous.current = { signature, key: crypto.randomUUID() };
      return previous.current.key;
    },
    reset() {
      previous.current = null;
    },
  };
}
export function usePreparedIntent<T>() {
  const pending = useRef<{ signature: string; key: string; value: Promise<T> } | null>(null);
  return {
    async prepare(signatureValue: unknown, factory: () => Promise<T>) {
      const signature = JSON.stringify(signatureValue);
      if (pending.current?.signature !== signature)
        pending.current = { signature, key: crypto.randomUUID(), value: factory() };
      return { key: pending.current.key, value: await pending.current.value };
    },
    reset() {
      pending.current = null;
    },
  };
}
export const stateLabels: Record<string, string> = {
  active: 'Aktiven',
  archived: 'Arhiviran',
  deletion_pending: 'Čaka na izbris',
  candidate: 'Predlog',
  accepted: 'Pregledano',
  rejected: 'Zavrnjeno',
  queued: 'V vrsti',
  leased: 'Prevzeto',
  running: 'V obdelavi',
  succeeded: 'Končano',
  failed: 'Neuspešno',
  cancelled: 'Prekinjeno',
  cancel_requested: 'Zahtevana prekinitev',
  superseded: 'Nadomeščeno',
  current: 'Trenutno',
  partial: 'Delno',
  conditional: 'Pogojno',
  blocked: 'Blokirano',
  generated: 'Osnutek',
  in_review: 'V pregledu',
  draft: 'Osnutek',
  approved: 'Odobreno',
  issued: 'Izdano',
  withdrawn: 'Umaknjeno',
  changes_requested: 'Zahtevani popravki',
  comparable: 'Primerljivo',
  incompatible: 'Neprimerljivo',
  verified: 'Preverjeno',
  experimental: 'Eksperimentalno',
  planned: 'Načrtovano',
  ready: 'Pripravljeno',
  committed: 'Sprejeto',
  expired: 'Potečeno',
};
export function State({ value }: { value: string }) {
  useLocale();
  return <Status tone={toneFor(value)}>{t(stateLabels[value] ?? value)}</Status>;
}
