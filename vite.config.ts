import { defineConfig } from "vitest/config";
import react from "@vitejs/plugin-react";
export default defineConfig({
  plugins: [react()],
  server: { host: "127.0.0.1", port: 5186, strictPort: true },
  test: {
    globals: true,
    environment: "jsdom",
    setupFiles: "./tests/setup.ts",
    include: [
      "source/apps/carbon-web/tests/resultsCharts.test.tsx",
      "source/apps/carbon-web/tests/resultsEvidence.test.ts",
      "source/apps/carbon-web/tests/organizerAssemblies.test.ts",
    ],
    maxWorkers: 2,
    restoreMocks: true,
  },
});
