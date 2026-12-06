import { ApiError } from '../api/client';

/** Retry only a server-confirmed busy response. The caller closes over the same
 * immutable body, precondition and idempotency key throughout the wait. */
export async function waitForWorkspace<T>(
  operation: () => Promise<T>,
  signal: AbortSignal,
  waiting: (value: boolean) => void,
): Promise<T> {
  const until = Date.now() + 20 * 60 * 1000;
  let busySeen = false;
  try {
    for (;;) {
      signal.throwIfAborted();
      try {
        return await operation();
      } catch (error) {
        if (
          !(error instanceof ApiError) ||
          !(
            error.code === 'WORKSPACE_HEAVY_OPERATION_BUSY' ||
            (busySeen && error.code === 'RETRY_LATER')
          ) ||
          Date.now() >= until
        )
          throw error;
        busySeen = true;
        waiting(true);
        await new Promise<void>((resolve, reject) => {
          const abort = () => {
            clearTimeout(timer);
            reject(signal.reason);
          };
          const delay = Math.min(60000, Math.max(3000, (error.retryAfter ?? 0) * 1000));
          const timer = setTimeout(() => {
            signal.removeEventListener('abort', abort);
            resolve();
          }, delay);
          signal.addEventListener('abort', abort, { once: true });
          if (signal.aborted) abort();
        });
      }
    }
  } finally {
    waiting(false);
  }
}
