import { parseTransportJSON } from '@building-carbon/contracts';
import type { Base } from '@building-carbon/contracts';
import { ApiError, registry } from './client';

/** SSE framing is separate from network reconnect; the authoritative job reader always remains available. */
export class JobEventDecoder {
  private buffer = '';
  private lastSequence = -1;
  private readonly seen = new Set<string>();
  cursor: string | undefined;
  /** A disconnected partial frame is replayed from the last complete accepted cursor. */
  discardPartialFrame(): void {
    this.buffer = '';
  }
  feed(chunk: string): Base.JobEvent[] {
    this.buffer += chunk;
    if (this.buffer.length > 1024 * 1024)
      throw new ApiError(502, 'EVENT_SIZE_LIMIT', 'Dogodek opravila je prevelik.');
    this.buffer = this.buffer.replaceAll('\r\n', '\n');
    const frames = this.buffer.split('\n\n');
    this.buffer = frames.pop() ?? '';
    const events: Base.JobEvent[] = [];
    for (const frame of frames) {
      const data = frame
        .split('\n')
        .filter((x) => x.startsWith('data:'))
        .map((x) => x.slice(5).replace(/^ /u, ''))
        .join('\n');
      if (!data) continue;
      const result = registry.decode('base', 'JobEvent', parseTransportJSON(data));
      if (!result.ok)
        throw new ApiError(502, 'EVENT_CONTRACT_INVALID', 'Neveljaven dogodek opravila.');
      const event = result.value;
      if (this.seen.has(event.event_id) || event.sequence <= this.lastSequence) continue;
      this.seen.add(event.event_id);
      this.lastSequence = event.sequence;
      this.cursor = event.event_id;
      if (this.seen.size > 2048) this.seen.delete(this.seen.values().next().value!);
      events.push(event);
    }
    return events;
  }
}
