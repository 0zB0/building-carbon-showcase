import type { ApiClient } from './client';
import { ApiError } from './errors';
import { JobEventDecoder } from './events';

export type JobStreamState = { decoder: JobEventDecoder };
const terminal = new Set(['succeeded', 'failed', 'cancelled', 'superseded']);
const MAX_BATCH_BYTES = 256 * 1024;
function delay(milliseconds: number, signal: AbortSignal): Promise<void> {
  return new Promise((resolve, reject) => {
    const abort = () => {
      clearTimeout(timer);
      signal.removeEventListener('abort', abort);
      reject(signal.reason);
    };
    const timer = setTimeout(() => {
      signal.removeEventListener('abort', abort);
      resolve();
    }, milliseconds);
    signal.addEventListener('abort', abort, { once: true });
    if (signal.aborted) abort();
  });
}

/** Finite authenticated batches reconnect no faster than once a second, including empty batches. */
export async function followJobEvents(
  api: Pick<ApiClient, 'eventStream'>,
  jobId: string,
  signal: AbortSignal,
  state: JobStreamState,
  callbacks: { onBatch(): void; onConnected(): void; onError(error: unknown): void },
): Promise<'terminal' | 'aborted' | 'unavailable'> {
  let failures = 0;
  while (!signal.aborted) {
    let reader: ReadableStreamDefaultReader<Uint8Array> | undefined;
    let nextDelay = 1000;
    const abort = () => {
      void reader?.cancel(signal.reason).catch(() => {});
    };
    try {
      const response = await api.eventStream(jobId, signal, state.decoder.cursor);
      reader = response.body?.getReader();
      if (!reader) throw new ApiError(502, 'EMPTY_EVENT_STREAM', 'Tok dogodkov nima vsebine.');
      signal.addEventListener('abort', abort, { once: true });
      signal.throwIfAborted();
      callbacks.onConnected();
      const text = new TextDecoder('utf-8', { fatal: true });
      let bytes = 0,
        received = false,
        finished = false;
      while (!signal.aborted) {
        const chunk = await reader.read();
        signal.throwIfAborted();
        if (chunk.done) {
          state.decoder.feed(text.decode());
          break;
        }
        bytes += chunk.value.byteLength;
        if (bytes > MAX_BATCH_BYTES)
          throw new ApiError(
            502,
            'EVENT_BATCH_SIZE_LIMIT',
            'Paket dogodkov presega dovoljeno velikost.',
          );
        for (const event of state.decoder.feed(text.decode(chunk.value, { stream: true }))) {
          if (event.job_id !== jobId)
            throw new ApiError(502, 'EVENT_JOB_MISMATCH', 'Dogodek pripada drugemu opravilu.');
          received = true;
          if (event.type === 'terminal') {
            if (!terminal.has(event.state))
              throw new ApiError(
                502,
                'EVENT_TERMINAL_STATE_INVALID',
                'Zaključni dogodek nima zaključnega stanja.',
              );
            finished = true;
          }
        }
        if (finished) break;
      }
      if (received) callbacks.onBatch();
      if (finished) return 'terminal';
      failures = 0;
    } catch (error) {
      if (signal.aborted) return 'aborted';
      callbacks.onError(error);
      if (error instanceof ApiError && [401, 403, 404].includes(error.status)) return 'unavailable';
      if (
        error instanceof ApiError &&
        (error.code === 'EVENT_CURSOR_EXPIRED' ||
          error.code === 'EVENT_JOB_MISMATCH' ||
          error.code === 'EVENT_TERMINAL_STATE_INVALID')
      )
        state.decoder = new JobEventDecoder();
      failures += 1;
      nextDelay = Math.min(
        30_000,
        Math.max(
          1000 * 2 ** Math.min(failures - 1, 5),
          error instanceof ApiError ? (error.retryAfter ?? 0) * 1000 : 0,
        ),
      );
    } finally {
      signal.removeEventListener('abort', abort);
      state.decoder.discardPartialFrame();
      if (reader) {
        await reader.cancel().catch(() => {});
        reader.releaseLock();
      }
    }
    try {
      await delay(nextDelay, signal);
    } catch {
      return 'aborted';
    }
  }
  return 'aborted';
}
