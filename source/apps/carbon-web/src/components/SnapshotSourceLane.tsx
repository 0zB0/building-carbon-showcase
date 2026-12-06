import { useLocale } from '../i18n';
import { createContext, useContext, useMemo } from 'react';
import type { ReactNode } from 'react';

type Read = <T>(signal: AbortSignal, request: () => Promise<T>) => Promise<T>;

export function createSnapshotSourceLane(): Read {
  let tail = Promise.resolve();
  return <T,>(signal: AbortSignal, request: () => Promise<T>): Promise<T> => {
    signal.throwIfAborted();
    const scheduled = tail.then(() => {
      signal.throwIfAborted();
      return request();
    });
    // An aborted queued caller must not release its place ahead of an earlier
    // running request. The scheduled node still waits, then skips its network.
    tail = scheduled.then(
      () => undefined,
      () => undefined,
    );
    return new Promise<T>((resolve, reject) => {
      const abort = () => reject(signal.reason ?? new DOMException('Aborted', 'AbortError'));
      signal.addEventListener('abort', abort, { once: true });
      scheduled.then(
        (value) => {
          signal.removeEventListener('abort', abort);
          resolve(value);
        },
        (error: unknown) => {
          signal.removeEventListener('abort', abort);
          reject(error);
        },
      );
      if (signal.aborted) abort();
    });
  };
}

const immediate: Read = (signal, request) => {
  signal.throwIfAborted();
  return request();
};
const SourceLane = createContext<Read>(immediate);

/** Scope to one selected snapshot. React Query owns cancellation on unmount;
 * every consumer passes its consumed signal to its actual API request. */
export function SnapshotSourceLane({ children }: { children: ReactNode }) {
  useLocale();
  const read = useMemo(createSnapshotSourceLane, []);
  return <SourceLane.Provider value={read}>{children}</SourceLane.Provider>;
}
export const useSnapshotSourceRead = () => useContext(SourceLane);
