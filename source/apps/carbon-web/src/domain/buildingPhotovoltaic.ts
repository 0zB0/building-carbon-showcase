/** Reference c-Si modules, ventilated mounting. No spectral or inverter clipping
 * model. The user-entered system loss is applied after these physical effects.
 * Huld / Faiman coefficients: JRC PVGIS, Data sources & calculation methods,
 * sections 5.2.3–5.2.5. Martin–Ruiz IAM uses the reference a_r = 0.16.
 * https://joint-research-centre.ec.europa.eu/photovoltaic-geographical-information-system-pvgis/general-information/data-sources-calculation-methods_en
 * https://pvlib-python.readthedocs.io/en/stable/reference/generated/pvlib.iam.martin_ruiz.html
 */
export const PHOTOVOLTAIC_MODEL = 'c-si-huld-faiman-martin-ruiz-ventilated-v1';

export function incidenceModifier(cosine: number): number {
  return cosine <= 0 ? 0 : (1 - Math.exp(-Math.min(1, cosine) / 0.16)) / (1 - Math.exp(-1 / 0.16));
}

/** Integrate isotropic radiance over each hemisphere. Midpoint quadrature uses
 * dΩ = d(azimuth) d(cos(zenith)); projected irradiance is proportional to cos(AOI).
 * Ratios preserve the existing isotropic sky/ground view factors exactly.
 */
export function diffuseIncidenceModifiers(tiltDeg: number): { sky: number; ground: number } {
  const tilt = (tiltDeg * Math.PI) / 180;
  const integrate = (side: number) => {
    let incident = 0,
      transmitted = 0;
    for (let i = 0; i < 32; i++) {
      const z = (i + 0.5) / 32;
      for (let j = 0; j < 64; j++) {
        const bearing = (2 * Math.PI * (j + 0.5)) / 64;
        const cosine = Math.max(
          0,
          Math.sin(tilt) * Math.sqrt(1 - z * z) * Math.cos(bearing) + side * Math.cos(tilt) * z,
        );
        incident += cosine;
        transmitted += cosine * incidenceModifier(cosine);
      }
    }
    return incident > 0 ? transmitted / incident : 0;
  };
  return { sky: integrate(1), ground: integrate(-1) };
}

export function pvModuleTemperature(
  ambientC: number,
  effectiveWm2: number,
  wind10m: number,
): number {
  // PVGIS Faiman coefficients for ventilated crystalline-silicon modules;
  // wind speed is the source WS10m, not an invented on-roof measurement.
  return ambientC + effectiveWm2 / (26.9 + 6.2 * wind10m);
}

export function pvRelativeEfficiency(effectiveWm2: number, moduleC: number): number {
  if (effectiveWm2 <= 0) return 0;
  const logG = Math.log(effectiveWm2 / 1000),
    dt = moduleC - 25;
  return Math.max(
    0,
    1 -
      0.017237 * logG -
      0.040465 * logG * logG -
      0.004702 * dt +
      0.000149 * dt * logG +
      0.00017 * dt * logG * logG +
      0.000005 * dt * dt,
  );
}

export function photovoltaicPowerKw(
  peakKwp: number,
  effectiveWm2: number,
  ambientC: number,
  wind10m: number,
  systemLoss: number,
): number {
  if (peakKwp === 0 || effectiveWm2 <= 0) return 0;
  const moduleC = pvModuleTemperature(ambientC, effectiveWm2, wind10m);
  return (
    ((peakKwp * effectiveWm2) / 1000) *
    pvRelativeEfficiency(effectiveWm2, moduleC) *
    (1 - systemLoss)
  );
}
