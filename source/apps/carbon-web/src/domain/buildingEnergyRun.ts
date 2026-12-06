import { sha256 } from './canonical';
import { validateEnergyWeather } from './buildingEnergy';
import type { BuildingEnergyDraft, EnergyResult, EnergyWeather } from './buildingEnergy';
import type { BuildingEnergyModel } from './buildingEnergyModel';

export const MARIBOR_WEATHER_HASH =
  'f182a1c09a97cac0ca7781a90fa1c0571d50ddccfd6b834b8196e62bc5f4a610';
export async function readMariborWeather(signal: AbortSignal): Promise<EnergyWeather> {
  const response = await fetch('/climate/maribor-tmy.json', {
    signal,
    credentials: 'same-origin',
    cache: 'no-cache',
  });
  if (!response.ok) throw new Error('Vremenski podatki za Maribor niso dostopni.');
  const raw = await response.text();
  if (
    new TextEncoder().encode(raw).length > 2 * 1024 * 1024 ||
    (await sha256(raw)) !== MARIBOR_WEATHER_HASH
  )
    throw new Error('Vremenski podatki nimajo pričakovane vsebine.');
  const weather: unknown = JSON.parse(raw);
  validateEnergyWeather(weather);
  return weather;
}
export function runBuildingEnergy(
  model: BuildingEnergyModel,
  draft: BuildingEnergyDraft,
  weather: EnergyWeather,
  signal: AbortSignal,
): Promise<EnergyResult> {
  return new Promise((resolve, reject) => {
    const worker = new Worker(new URL('../workers/buildingEnergy.worker.ts', import.meta.url), {
      type: 'module',
    });
    const finish = () => {
      clearTimeout(timer);
      signal.removeEventListener('abort', abort);
      worker.terminate();
    };
    const abort = () => {
      finish();
      reject(signal.reason ?? new DOMException('Simulacija je prekinjena.', 'AbortError'));
    };
    const timer = setTimeout(() => {
      finish();
      reject(new Error('Energijska simulacija je presegla časovno omejitev.'));
    }, 30000);
    worker.onmessage = (event: MessageEvent<{ result?: EnergyResult; error?: string }>) => {
      finish();
      if (event.data.error || !event.data.result)
        reject(new Error(event.data.error ?? 'Energijska simulacija ni uspela.'));
      else resolve(event.data.result);
    };
    worker.onerror = () => {
      finish();
      reject(new Error('Delavca za energijsko simulacijo ni mogoče zagnati.'));
    };
    if (signal.aborted) return abort();
    signal.addEventListener('abort', abort, { once: true });
    worker.postMessage({ model, draft, weather });
  });
}
