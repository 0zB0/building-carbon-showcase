# Pure scenario commands

Compile `src/command.c` with the existing scenario sources and export
`include/bc/scenario_commands.h`. The three functions create a baseline,
prepare a change preview, and validate/commit that exact preview. They perform
no database access, current-head lookup, clock read or ID generation.

The caller supplies `BcScenarioCommandContext` with an exact parent source
context and an exact proposed source context. Baseline creation has no parent.
The proposed context's `scenario_revision` field is ignored. The parent context
uses the historical Project pinned by its ScenarioRevision; the proposed
context uses the Project pinned by the requested input state. Each context has
only current ReviewDecision heads for its selected subjects. Historical source
records resolve old typed pins; historical reviews cannot authorize the proposed
context. Contradictory review heads fail closed.

For `BcDomainGraph`, borrow `entry.value` and `entry.kind` from entries whose
`namespace_name` is `base` to construct `BcScenarioRecord[]`. Supply exact Project,
MethodologyProfileRevision and ScenarioRevision separately. Keep graph documents
alive through the call. Include pinned DatasetManifest/RevisionedResource payload
records and exact parent/ancestor ScenarioRevision records. Previous material,
quantity, selection, mapping, product and requirement records must remain
resolvable for old bindings. Their presence does not make them numeric inputs.
Supply source artifact metadata only after scoped artifact-byte SHA verification.
For CSV/manual QI input, `active_model_revision` is null.

All publication IDs/times and the command's UTC `checked_at` come from the
caller. The caller obtains current source heads and reviewer decisions while
holding its project/scenario locks. It enforces membership, roles, If-Match,
idempotency, CAS and atomic record/head/audit/outbox publication. Commit receives
the server's trusted stored immutable ChangePreview. Its frozen canonical hash
excludes expiry and publication metadata, so a client-supplied preview cannot
authenticate those fields. Store the prepared preview server-side before
returning it and retrieve that stored value for commit.

The factory resolves exact previous/new bindings, checks physical scope,
rebuilds the selected source closure and accepted reviews, derives a typed DAG,
preserves resolvable explicit parent rules and computes transitive effects.
Cycles, immutable identity conflicts and stale exact pins block the command.
The preview hash uses the frozen BASE projection; publication IDs/times do not
change it. Commit verifies that hash, actual UTC expiry, exact parent, exact
changes, exact proposed input state and a freshly rebuilt preview. Failure
returns no partial document.

A first baseline with valid exact source pins can be immutable `blocked` when
quantity review or product mapping/review is still missing. It contains the
checked typed source DAG and no fabricated numeric flow or accepted status.
This supplies the real ScenarioRevision required by mapping preview. A later
reviewed source closure creates a fresh current baseline. Invalid schemas,
seals, project/workspace scope, pins or contradictory reviews remain errors.

Current numeric source support covers initial production, product substitution,
quantity override and assessment scope. Energy, transport and lifecycle changes
resolve their typed records but remain noncommittable until their physical
process closure is implemented. Missing resources/reviews produce explicit
conditions. An explicit `source_recommendation_revision` invokes the native
recommendation evidence gate after the ordinary fresh preview gate. The caller
supplies the current ready recommendation and both persisted snapshot artifacts;
it checks current source grants and each exact current source review head. The
native gate replays their comparison, verifies compatible conditions, robust
sensitivity, scope/product/quantity pins and the actual alternative input sources.
Inheritance parent and comparison baseline remain independent. It returns a new
accepted recommendation tied to the new scenario; the API publishes that pair,
the recommendation resource head and Project atomically. Resource PUT cannot
forge acceptance. Recommendation and review provenance edges remain available
for scoped history/replay but cannot activate historical numeric inputs.

Run the native ASan/UBSan test driver with the independent fixture/hash oracle:

```sh
uv run --with-requirements requirements-review.txt python -B tools/check_scenario_commands.py \
  --binary /path/to/scenario-command-driver --allocation-check \
  --output implementation/validation/scenario-commands.json
```
