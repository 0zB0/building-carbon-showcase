import { t, useLocale } from '../i18n';
import { useState } from 'react';
import type { ReactElement } from 'react';
import * as Primitive from '@radix-ui/react-tooltip';
import { CircleHelp } from 'lucide-react';

export function Tooltip({
  children,
  content,
  side = 'top',
  heading,
}: {
  children: ReactElement;
  content: string | readonly string[];
  heading?: string;
  side?: 'top' | 'right' | 'bottom' | 'left';
}) {
  useLocale();
  return (
    <Primitive.Provider delayDuration={300} skipDelayDuration={150}>
      <Primitive.Root>
        <Primitive.Trigger asChild>{children}</Primitive.Trigger>
        <Primitive.Portal>
          <Primitive.Content
            className={`tooltip-content${typeof content === 'string' ? '' : ' tooltip-bullet-content'}`}
            side={side}
            sideOffset={8}
            collisionPadding={12}
          >
            {typeof content === 'string' ? (
              t(content)
            ) : (
              <>
                {heading && <strong className="tooltip-bullet-title">{t(heading)}</strong>}
                <ul>
                  {content.map((point) => (
                    <li key={point}>{t(point)}</li>
                  ))}
                </ul>
              </>
            )}
            <Primitive.Arrow className="tooltip-arrow" width={10} height={5} />
          </Primitive.Content>
        </Primitive.Portal>
      </Primitive.Root>
    </Primitive.Provider>
  );
}

/** Optional explanations also open by tap; essential instructions stay in the page. */
export function HelpTip({
  label,
  children,
}: {
  label: string;
  children: string | readonly string[];
}) {
  useLocale();
  const [open, setOpen] = useState(false);
  return (
    <Primitive.Provider delayDuration={250}>
      <Primitive.Root open={open} onOpenChange={setOpen}>
        <Primitive.Trigger asChild>
          <button
            type="button"
            className={`help-tip-trigger${typeof children === 'string' ? '' : ' bullet-help-trigger'}`}
            aria-label={t('Pojasnilo: {0}', { 0: t(label) })}
            onClick={(event) => {
              event.preventDefault();
              setOpen((value) => !value);
            }}
          >
            <CircleHelp size={16} strokeWidth={1.8} aria-hidden="true" />
          </button>
        </Primitive.Trigger>
        <Primitive.Portal>
          <Primitive.Content
            className={`tooltip-content${typeof children === 'string' ? '' : ' tooltip-bullet-content'}`}
            sideOffset={8}
            collisionPadding={12}
          >
            {typeof children === 'string' ? (
              t(children)
            ) : (
              <>
                <strong className="tooltip-bullet-title">{t(label)}</strong>
                <ul>
                  {children.map((point) => (
                    <li key={point}>{t(point)}</li>
                  ))}
                </ul>
              </>
            )}
            <Primitive.Arrow className="tooltip-arrow" width={10} height={5} />
          </Primitive.Content>
        </Primitive.Portal>
      </Primitive.Root>
    </Primitive.Provider>
  );
}
