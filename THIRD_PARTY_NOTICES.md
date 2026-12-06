# Third-party notices

Project-level licensing is described in `LICENSING.md`. External dependencies retain their upstream terms.

- JavaScript dependencies and exact resolved versions are recorded in `package.json` and `package-lock.json`. Their licence files ship with the installed packages.
- The vendored SheetJS archive is retained unchanged at `source/apps/carbon-web/vendor/xlsx-0.20.3.tgz`; see its included licence and the adjacent original vendor README.
- Native parser integrations reference third-party software including IfcOpenShell, PDFium, Tesseract, Leptonica and Boost. Upstream notices retained from the source project are under `source/packages/document-parsers/licenses/`. These notices do not imply that all of those native libraries are distributed or built by the sample.
- React, TypeScript, Vite, Vitest and other dependencies are not relicensed by the project.

The source-manifest verifier checks the retained source and notice bytes. This inventory is not a substitute for dependency-specific licence obligations when distributing binaries or the full native stack.
