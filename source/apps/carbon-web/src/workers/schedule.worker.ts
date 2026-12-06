import { parseSchedule } from '../domain/readSchedule';
self.onmessage = (event: MessageEvent<{ bytes: ArrayBuffer }>) => {
  try {
    self.postMessage({ sheets: parseSchedule(event.data.bytes) });
  } catch (error) {
    self.postMessage({
      error: error instanceof Error ? error.message : 'Popisa ni mogoče prebrati.',
    });
  }
};
