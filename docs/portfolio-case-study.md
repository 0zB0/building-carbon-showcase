# Building Carbon — traceable building assessment

I worked on an AI-assisted prototype connecting IFC building models, material quantities and environmental product declaration evidence in a reviewable assessment workflow.

## The problem

I wanted the path from an input to a comparison to remain inspectable. A useful building-carbon comparison needs material quantities, declared units, methods, life-cycle modules and missing inputs to stay connected to their sources. An apparently precise total can otherwise hide incompatible scope or unresolved assumptions.

## My engineering focus

I focused on the main platform: architecture, integration between inputs, API, database and interface, and the verification and delivery workflow. I used AI development tools extensively and kept engineering decisions, integration and review central to the work.

## Implementation

I worked across a C17 API and workers, PostgreSQL and a React/TypeScript interface. The workflow connects source artifacts, material records, proposed EPD matches, explicit review decisions and scoped calculation results. Source and revision references preserve the relationship between the input and the result being reviewed.

## Evidence I can show

I prepared a standalone sample using the original comparison components with fictional test quantities and factors. It demonstrates unknown values versus explicit zero, changes of unit, review status and comparisons restricted to the same known scope. The export includes selected implementation source and a file-hash provenance manifest.

I verified dependency installation, type checking, all 17 selected tests and the static build. I also checked the controls and rendered results in a browser. These checks cover the sample and selected behaviour, not full production acceptance.

## What I learned

I found that the most valuable part of this workflow is preserving the limits of the evidence: a candidate declaration is not an approved match, a missing quantity is not zero, and a partial comparison is not a verified whole-building footprint.

I published selected source and a standalone demonstration under MIT for my project-owned code. The fictional sample illustrates software behaviour and does not provide certified LCA results or measured carbon savings.
