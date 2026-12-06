import { useEffect, useId, useLayoutEffect, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import { createPortal } from 'react-dom';
import { ChevronDown, LockKeyhole } from 'lucide-react';
import { Tooltip } from './Tooltip';

/** Native radio keys remain available inside the icon-bearing disclosure. */
export function IconSelect({
  label,
  value,
  options,
  onChange,
  disabled = false,
  hint,
}: {
  label: string;
  value: string;
  options: { value: string; label: string; icon: ReactNode; disabledReason?: readonly string[] }[];
  onChange: (value: string) => void;
  disabled?: boolean;
  hint?: string;
}) {
  const id = useId();
  const root = useRef<HTMLDetailsElement>(null);
  const menu = useRef<HTMLFieldSetElement>(null);
  const [open, setOpen] = useState(false);
  const [position, setPosition] = useState({ top: 0, left: 0, width: 0, maxHeight: 320 });
  const close = (focus = false) => {
    if (root.current) root.current.open = false;
    setOpen(false);
    if (focus) root.current?.querySelector('summary')?.focus();
  };
  useEffect(() => {
    const outside = (event: PointerEvent) => {
      if (
        !root.current?.contains(event.target as Node) &&
        !menu.current?.contains(event.target as Node)
      )
        close();
    };
    document.addEventListener('pointerdown', outside);
    return () => document.removeEventListener('pointerdown', outside);
  }, []);
  useLayoutEffect(() => {
    if (!open) return;
    const place = () => {
      const rect = root.current!.getBoundingClientRect();
      const height = Math.min(options.length * 44 + 14, 320);
      const below = window.innerHeight - rect.bottom - 14;
      const above = rect.top - 14;
      const up = below < height && above > below;
      const maxHeight = Math.max(44, Math.min(320, up ? above : below));
      const width = Math.min(Math.max(rect.width, 240), window.innerWidth - 24);
      setPosition({
        top: up ? rect.top - Math.min(height, maxHeight) - 6 : rect.bottom + 6,
        left: Math.max(12, Math.min(rect.left, window.innerWidth - width - 12)),
        width,
        maxHeight,
      });
    };
    place();
    window.addEventListener('resize', place);
    window.addEventListener('scroll', place, true);
    return () => {
      window.removeEventListener('resize', place);
      window.removeEventListener('scroll', place, true);
    };
  }, [open, options.length]);
  useEffect(() => {
    if (open) menu.current?.querySelector<HTMLInputElement>('input:checked')?.focus();
  }, [open]);
  useEffect(() => {
    if (disabled) close();
  }, [disabled]);
  const selected = options.find((option) => option.value === value);
  const trigger = (
    <summary
      role="button"
      aria-label={label}
      aria-expanded={open}
      aria-controls={`${id}-options`}
      aria-disabled={disabled || undefined}
      onClick={(event) => {
        if (disabled) event.preventDefault();
      }}
    >
      {selected?.icon}
      <span>{selected?.label}</span>
      <ChevronDown size={14} aria-hidden="true" />
    </summary>
  );
  return (
    <details
      ref={root}
      className="icon-select"
      onToggle={() => setOpen(root.current?.open ?? false)}
      onBlur={(event) => {
        const next = event.relatedTarget as Node | null;
        if (!root.current?.contains(next) && !menu.current?.contains(next)) close();
      }}
      onKeyDown={(event) => {
        if (event.key === 'Escape') {
          event.preventDefault();
          event.stopPropagation();
          close(true);
        }
      }}
    >
      {hint ? <Tooltip content={hint}>{trigger}</Tooltip> : trigger}
      {open &&
        createPortal(
          <fieldset
            ref={menu}
            id={`${id}-options`}
            role="radiogroup"
            aria-label={label}
            className="icon-select-options"
            disabled={disabled}
            style={position}
          >
            <legend className="sr-only">{label}</legend>
            {options.map((option) =>
              option.disabledReason?.length ? (
                <Tooltip
                  key={option.value}
                  content={option.disabledReason}
                  heading={option.label}
                  side="left"
                >
                  <div
                    className="icon-select-locked-option"
                    tabIndex={0}
                    aria-label={option.label}
                    aria-disabled="true"
                    onClick={(event) => event.preventDefault()}
                    onKeyDown={(event) => {
                      if (event.key === 'Enter' || event.key === ' ') event.preventDefault();
                    }}
                  >
                    <input
                      type="radio"
                      name={id}
                      aria-label={option.label}
                      value={option.value}
                      checked={false}
                      disabled
                    />
                    {option.icon}
                    <span>{option.label}</span>
                    <LockKeyhole className="option-lock" size={14} aria-hidden="true" />
                  </div>
                </Tooltip>
              ) : (
                <label key={option.value}>
                  <input
                    type="radio"
                    name={id}
                    aria-label={option.label}
                    value={option.value}
                    checked={value === option.value}
                    onChange={() => {
                      onChange(option.value);
                      close(true);
                    }}
                    onClick={() => {
                      if (value === option.value) close(true);
                    }}
                  />
                  {option.icon}
                  <span>{option.label}</span>
                </label>
              ),
            )}
          </fieldset>,
          document.body,
        )}
    </details>
  );
}
