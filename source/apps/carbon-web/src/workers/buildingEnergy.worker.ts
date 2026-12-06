import { simulateBuildingEnergy } from '../domain/buildingEnergy';
import type { BuildingEnergyDraft, EnergyWeather } from '../domain/buildingEnergy';
import type { BuildingEnergyModel } from '../domain/buildingEnergyModel';

self.onmessage = (
  event: MessageEvent<{
    model: BuildingEnergyModel;
    draft: BuildingEnergyDraft;
    weather: EnergyWeather;
  }>,
) => {
  try {
    const { model, draft, weather } = event.data;
    self.postMessage({ result: simulateBuildingEnergy(model, draft, weather) });
  } catch (error) {
    self.postMessage({
      error: error instanceof Error ? error.message : 'Energijska simulacija ni uspela.',
    });
  }
};
