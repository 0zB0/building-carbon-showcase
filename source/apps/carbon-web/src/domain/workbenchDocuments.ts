import type { EpdTextPage } from './epdProposal';
import type { ScheduleSheet } from './workbenchSchedule';

export function readScheduleInWorker(
  bytes: ArrayBuffer,
  signal: AbortSignal,
): Promise<ScheduleSheet[]> {
  return new Promise((resolve, reject) => {
    const worker = new Worker(new URL('../workers/schedule.worker.ts', import.meta.url), {
      type: 'module',
    });
    const finish = () => {
      clearTimeout(timer);
      worker.terminate();
      signal.removeEventListener('abort', stop);
    };
    const stop = () => {
      finish();
      reject(signal.reason ?? new DOMException('Prekinjeno', 'AbortError'));
    };
    const timer = setTimeout(() => {
      finish();
      reject(new Error('Branje popisa je preseglo 30 sekund. Razdeli datoteko.'));
    }, 30000);
    worker.onmessage = (event: MessageEvent<{ sheets?: ScheduleSheet[]; error?: string }>) => {
      finish();
      event.data.error ? reject(new Error(event.data.error)) : resolve(event.data.sheets ?? []);
    };
    worker.onerror = () => {
      finish();
      reject(new Error('Popisa ni mogoče prebrati.'));
    };
    if (signal.aborted) return stop();
    signal.addEventListener('abort', stop, { once: true });
    worker.postMessage({ bytes }, [bytes]);
  });
}
/** Review-only source checks; no guessed dates, product bindings, factors or methods. */
export function documentReviewIssues(pages: readonly EpdTextPage[], today: string): string[] {
  const text = pages
    .map((p) => p.items.map((i) => i.text).join(' '))
    .join('\n')
    .normalize('NFKC');
  const issues: string[] = [];
  const year = Number(today.slice(0, 4));
  for (const match of text.matchAll(
    /(?:valid\s+(?:to|until)|veljavnost\s+do)\s*[:.]?\s*(\d{1,2}[/.]\d{1,2}[/.](\d{4})|((?:19|20)\d{2})-\d{2}-\d{2})/giu,
  )) {
    const expiryYear = Number(match[2] ?? match[3]);
    let iso: string | null = /^\d{4}-\d{2}-\d{2}$/u.test(match[1]) ? match[1] : null;
    if (!iso) {
      const [first, second] = match[1].split(/[/.]/u).map(Number);
      // Only one possible calendar interpretation. 4/11 stays unresolved.
      const day = first > 12 && second <= 12 ? first : second > 12 && first <= 12 ? second : null;
      const month = first > 12 && second <= 12 ? second : second > 12 && first <= 12 ? first : null;
      if (day && month)
        iso = `${expiryYear}-${String(month).padStart(2, '0')}-${String(day).padStart(2, '0')}`;
    }
    if (iso) {
      const date = new Date(iso + 'T00:00:00Z');
      if (!Number.isFinite(date.getTime()) || date.toISOString().slice(0, 10) !== iso) iso = null;
    }
    if (expiryYear < year)
      issues.push(
        `Veljavnost je potekla: izvirni zapis »${match[1]}«. Potrebna je ustrezna veljavna izdaja.`,
      );
    else if (!iso)
      issues.push(`Preveri zapis datuma veljavnosti »${match[1]}«; datum ni samodejno razložen.`);
    else if (iso < today) issues.push(`Veljavnost je potekla ${iso}.`);
  }
  if (
    /EN\s*15804[^\n]{0,30}\+\s*A1\b/iu.test(text) &&
    !/EN\s*15804[^\n]{0,30}\+\s*A2\b/iu.test(text)
  )
    issues.push(
      'Starejša metodologija EN 15804+A1: vrednosti ne preslikamo samodejno v GWP-total po A2.',
    );
  return [...new Set(issues)];
}
