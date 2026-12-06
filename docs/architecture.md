# Architecture

The main platform separates source documents, proposed interpretations, accepted decisions and calculated results. The diagram describes the wider prototype; only the synthetic comparison sample runs from this repository's quickstart.

```mermaid
flowchart LR
    IFC[IFC models and quantity records] --> Artifacts[Immutable source artifacts]
    EPD[Environmental product declarations] --> Artifacts
    Artifacts --> Parse[Native parsers and workers]
    Parse --> Proposal[Candidate mappings and factors]
    Proposal --> Review[Explicit human review]
    Review --> Calculation[Versioned calculation and scope]
    Calculation --> UI[React evidence and comparison views]
    Artifacts --> UI
    DB[(PostgreSQL)] --- Calculation
    DB --- Review
```

## Main implementation areas

- **C17 API and jobs:** request handling, domain operations, artifact storage, calculation/review workflows and audit-oriented persistence.
- **Native parsing:** IFC, document extraction and OCR integration boundaries. Some parser integration source is C++.
- **Contracts:** generated shared types and runtime validators make the data boundary explicit.
- **React/TypeScript:** model and document inspection, material review, candidate selection and evidence-aware comparisons.
- **PostgreSQL:** source and revision records belong to the full system. The standalone sample has no database connection.

Source inspection starts at `source/apps/carbon-api/`, `source/packages/` and `source/apps/carbon-web/src/`. The public sample reuses the original `ResultsCharts` components and synthetic test fixtures. It does not emulate login, document ingestion or the API.

## Why the boundaries matter

A candidate EPD match is not automatically a valid numerical factor. A validated factor still has a declared unit, method, module and scope. Calculation output must retain those limits so a partial result is not presented as a complete building assessment.
