import { useState } from "react";
import {
  SourceComparisonCharts,
  GwpComparisonCharts,
  QuarryComparisonCharts,
} from "../../source/apps/carbon-web/src/pages/ResultsCharts";
import { evidenceStudy } from "../../source/apps/carbon-web/tests/fixtures/resultsEvidence";
import { setPreferences } from "../../source/apps/carbon-web/src/preferences";
import type { QuarryChoice } from "../../source/apps/carbon-web/src/domain/quarryStudy";
import "./style.css";
setPreferences({ language: "en", theme: "dark" });
export default function App() {
  const [missing, setMissing] = useState(true);
  const [study] = useState(() => {
    const value = evidenceStudy();
    value.title = "Synthetic comparison";
    value.variants[0].name = "Synthetic masonry";
    value.variants[1].name = "Synthetic timber";
    for (const material of value.materials)
      for (const candidate of material.candidates) {
        candidate.name = "Fictional candidate for " + material.name;
        candidate.manufacturer = "Synthetic fixture";
        candidate.numericChecked = false;
        candidate.sourceUrl = "https://example.invalid/synthetic-fixture";
        candidate.pdf = undefined;
        candidate.reason = "Invented software-test input; no real EPD attached";
      }
    return value;
  });
  const variants = structuredClone(study.variants);
  if (missing) {
    variants[0].rows[0].mass = null;
    variants[0].rows[1].mass = "0";
  }
  const choices: Record<string, QuarryChoice> = {};
  const illustrative = evidenceStudy();
  illustrative.variants = structuredClone(study.variants);
  illustrative.materials = illustrative.materials.slice(0, 1);
  for (const variant of illustrative.variants)
    variant.rows = [
      {
        ...variant.rows[0],
        material: illustrative.materials[0].name,
        mass: "10",
      },
    ];
  illustrative.materials[0].candidates[0].numericChecked = true;
  return (
    <>
      <header className="site-header">
        <a className="brand" href="#">
          BUILDING CARBON
        </a>
        <nav aria-label="Page navigation">
          <a href="#evidence">Evidence</a>
          <a href="#scope">Scope</a>
          <a href="https://ozbejbohanec.com/">Ožbej Bohanec</a>
        </nav>
      </header>
      <main>
        <section className="hero">
          <p className="eyebrow">
            PUBLIC ENGINEERING SAMPLE · SYNTHETIC INPUTS
          </p>
          <h1>
            A comparison that keeps
            <br />
            its evidence in view.
          </h1>
          <p>
            Original Building Carbon comparison components, demonstrated with
            fictional test quantities and factors. Every chart keeps missing
            inputs, explicit zero and review status distinct.
          </p>
          <div className="chips">
            <span>React / TypeScript</span>
            <span>Source traceability</span>
            <span>Human review</span>
          </div>
        </section>
        <aside className="scope-banner" id="scope">
          <strong>Synthetic software demonstration</strong>
          <p>
            No real building, organiser files, manufacturer EPD, production API,
            account or database is connected. Values are invented and provide no
            basis for a building-carbon or structural decision. The repository
            also contains selected C17 platform source for technical review.
          </p>
        </aside>
        <section className="controls" aria-label="Demonstration controls">
          <label>
            <input
              type="checkbox"
              checked={missing}
              onChange={(event) => setMissing(event.target.checked)}
            />{" "}
            Demonstrate missing quantity and explicit zero
          </label>
          <p>
            Switch units in the material matrix below. A missing value stays
            unknown; a material absent from a variant stays absent.
          </p>
        </section>
        <div id="evidence">
          <SourceComparisonCharts variants={variants} />
        </div>
        <section className="factor-demo">
          <p className="eyebrow">FICTIONAL FACTORS · SOFTWARE BEHAVIOUR ONLY</p>
          <h2>Scope remains part of the result.</h2>
          <p>
            The following chart uses an invented factor and equal, fictional
            material scope. The fixture flag enables a chart code path; it is
            not evidence that an environmental declaration was checked.
          </p>
          <GwpComparisonCharts study={illustrative} choices={choices} />
        </section>
        <QuarryComparisonCharts study={study} choices={choices} />
        <section className="engineering">
          <h2>What this sample demonstrates</h2>
          <div className="principles">
            <article>
              <h3>Preserve the source</h3>
              <p>
                Quantities retain their material, row and element identity.
                Source hashes in these fixtures are deliberate placeholders,
                never receipts for real files.
              </p>
            </article>
            <article>
              <h3>Keep review explicit</h3>
              <p>
                Candidate discovery, numerical checks, a manual decision and an
                accepted result are separate states.
              </p>
            </article>
            <article>
              <h3>Bound the claim</h3>
              <p>
                Partial scope and unknown values stay visible. A comparison does
                not imply a verified footprint for an entire building.
              </p>
            </article>
          </div>
        </section>
      </main>
      <footer>
        Building Carbon · Engineering portfolio sample · Ožbej Bohanec
        <br />
        AI-assisted development; selected source and explicit verification
        boundaries.
      </footer>
    </>
  );
}
