# Building Carbon

An engineering portfolio sample of a building-carbon decision-support prototype. The project connects IFC model quantities, material records, environmental product declarations (EPDs) and versioned calculations, keeping source evidence and human review visible.

This repository is a **selected source snapshot with a runnable synthetic comparison demo**. It is not the production deployment or a complete building life-cycle assessment tool.

![Comparison demo with fictional quantities](docs/comparison-preview.jpg)

[Full synthetic demonstration screenshot](docs/comparison-demo.jpg)

## Run the sample

Requirements: Node.js 24 LTS, npm and Python 3 for the export verification script.

```sh
npm ci --ignore-scripts
npm run verify:export
npm run typecheck
npm test
npm run build
npm run dev
```

Open <http://127.0.0.1:5186/>. No account, API key, server, database or environment file is required. The demo uses original comparison components from `source/apps/carbon-web/src/pages/ResultsCharts.tsx` with invented test inputs. The checkbox toggles an unknown quantity and explicit zero; unit controls switch between kg, m³ and m².

The GWP example uses fictional factors and a test flag to exercise the chart renderer. That flag is not an assertion that an EPD was independently verified. Do not use any demo number for a real building assessment.

## What I worked on

I focused on the main platform: its architecture, integration of model quantities and environmental evidence, explicit review states and verification of the data flow. I used AI tools during development and reviewed their output through code inspection and targeted checks.

This case study describes my contribution. It does not claim that I independently authored every component of the wider project. Separate presentation, energy-house and hardware applications are outside this source export.

## Explore the implementation

| Path                              | Purpose                                                               |
| --------------------------------- | --------------------------------------------------------------------- |
| `demo/`                           | Standalone wrapper and synthetic demonstration                        |
| `source/apps/carbon-web/src/`     | Original React/TypeScript application source, including comparison UI |
| `source/apps/carbon-api/`         | Selected C17 API source for inspection                                |
| `source/apps/carbon-worker/`      | Selected worker implementation source                                 |
| `source/packages/contracts/`      | Shared generated contracts and runtime validation                     |
| `source/packages/`                | Domain, evidence, calculation, storage and parser source              |
| `provenance/source-manifest.json` | Source paths, adaptations and SHA-256 for all 668 exported files             |

The C17 services and full authenticated application are included for technical reading. Their deployment files, native dependency setup, full server build and production acceptance tests are not included or validated by this quickstart. The runnable entry point is `demo/src/main.tsx`.

See [architecture](docs/architecture.md), [scope and provenance](docs/scope-and-provenance.md), [verification](docs/verification.md) and [third-party notices](THIRD_PARTY_NOTICES.md).

## Evidence boundaries

- An unknown input remains unknown. It is not silently treated as a measured zero.
- EPD discovery and proposed matches remain separate from numerical validation and human acceptance.
- Results retain a calculation scope. A partial comparison is not a verified whole-building footprint.
- Software tests demonstrate specific behaviour; they do not establish carbon savings, regulatory compliance, structural safety or a certified LCA.

## License

Project-owned code in this export is available under the [MIT License](LICENSE). Third-party components retain their [original terms](THIRD_PARTY_NOTICES.md).
