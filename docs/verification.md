# Verification record

Review date: 6 December 2026.

## Checks performed

| Check | Result and boundary |
| --- | --- |
| `npm ci --ignore-scripts --no-audit --no-fund` | Dependencies installed from the committed lockfile |
| `npm run verify:export` | Source files match their SHA-256 manifest; excluded source payload types checked |
| `npm run typecheck` | Shared contracts and the standalone app/imported TypeScript graph compile |
| `npm test` | 3 original test files, 17 tests pass |
| `npm run build` | Vite creates the standalone static bundle |
| Browser verification | Missing value versus explicit zero, unit switching and synthetic GWP render checked |
| Secret scan | Gitleaks v8.30.1; reviewed narrow exceptions described below |

Tests exercise quantity/matrix handling, equal-scope GWP comparisons, source-evidence validation and assembly calculations. They do not execute the full authenticated production workflow, native service build, database or production acceptance suite.

## Fresh-clone result

A separate local clone of the initial commit was installed with `npm ci --ignore-scripts` and independently passed export verification, type checking, all 17 tests and the build. The fresh-history scan and a separate directory scan with archive traversal both returned no further findings after the reviewed exceptions. A clean browser load rendered without console errors.

## Reproduction

Run the README commands in a fresh clone. GitHub Actions repeats installation, manifest verification, type checking, 17 tests and the build on Node.js 24. Workflow existence is not itself proof that a particular hosted run passed; inspect the run for the commit being reviewed.

## Secret scan review

The initial Gitleaks scan reported five generic-key heuristic matches: four generated JSON schema comparisons involving `absolute_kgco2e` / `result_kgco2e`, and a login/logout checklist sentence. Inspection established that they were property names and prose. `.gitleaks.toml` retains the standard rules and allows only those specific patterns in their exact source paths. It does not exclude whole source files or directories.

To repeat the fresh-history scan with an installed Gitleaks v8.30.1:

```sh
gitleaks git --redact --no-banner
```

The manifest is an integrity record, not a secret detector. Gitleaks is pattern-based and does not guarantee that every sensitive item is detected. No private Git history is present to scan.

## Observed limitation

The static bundle includes the original generated contract validator and produces a large-chunk warning (approximately 10.3 MB uncompressed / 1 MB gzip in the reviewed build). This sample preserves original implementation source; it is not a frontend performance benchmark.
