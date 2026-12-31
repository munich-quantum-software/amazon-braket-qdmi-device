# Amazon Braket QDMI Device Agent Guide

Follow the nearest scoped `AGENTS.md`. Use
[development and testing](docs/development.md) for commands and
[capabilities](docs/capabilities.md) for supported behavior. For test-contract
audits, follow [the audit procedure](.agent/AUDITS.md) and its
[template](.agent/audits/TEMPLATE.md). Keep evidence separate from remediation.

## Scope and design

- Inspect the working tree and preserve unrelated changes. Keep reviews and
  audits read-only unless changes are requested. Complete authorized work
  through validation. If blocked, finish independent checks and report the gap.
- Trace a real caller through QDMI, the AWS request and S3 result retrieval.
  Check failure paths, ownership and cancellation. Preserve released contracts
  and deliberate limits. Check whether a constraint comes only from a fixture or
  an unreleased design.
- Prevent unnecessary work at its source before adding a check, adapter or
  cache. Prefer C++20, AWS SDK and MQT Core facilities. Check each consumer in
  isolation for unnecessary dependencies. Keep unrelated upgrades and cleanup
  separate.
- After a substantial change, revisit the largest remaining cost or complexity.
  Test the strongest simpler alternative with a real caller. Continue within
  scope while a feasible check could materially change the decision.

## Amazon Braket contracts

- Preserve the QDMI C ABI, `AMAZON_BRAKET_` prefix and
  [device IDs](docs/device_catalog.md), including `amazon.braket.default`. Never
  let C++ exceptions cross the C boundary. Honor size queries, null checks,
  handle validation and status codes.
- In `src/` and `include/amazon-braket-qdmi-device/`, preserve process-wide AWS
  SDK initialization and shutdown, request lifetimes, session isolation,
  credential refresh and synchronization of caches. Distinguish the device ARN's
  Region, client Region, S3 destination and reservation ARN. Freeing a handle
  does not cancel remote work.
- A QDMI job maps to one QuantumTask. Check
  [ProgramSet limits](docs/usage.md#multiple-circuits) before submission. MQT
  Core can split larger groups. Preserve input indices, partial successes and
  the QuantumTask ARN. Failed result downloads must not repeat execution. Check
  both static classical layouts and the
  [measured-qubit fallback](docs/api.md#job-results).
- Keep `amazon.braket.qdmi` and its discovery entry point stable. Check
  `python/amazon/braket/qdmi/` against the installed catalogue generated from
  `cmake/amazon-braket-qdmi-device.qdmi.json.in`.
- Use C++ casts, `///` for Doxygen at declarations, `//` for implementation
  comments and Google-style Python docstrings. Fix Ruff and ty findings at the
  source. Keep suppressions narrow and justified.

## Offline validation

- Extend tests in `test/` for observable behavior and concrete regressions. Use
  injected AWS clients and independent expectations. Before removing tests,
  check which remaining assertions cover each distinct failure.
- Use `uv sync --locked --only-group dev` for dependencies. Nox package builds
  and CMake share `build/`. Run them sequentially in a checkout. Keep generated
  files out of commits.
- Run `cmake --preset release`, `cmake --build --preset release` and
  `ctest --preset release`. Keep `BUILD_AMAZON_BRAKET_LIVE_TESTS=OFF` and never
  reuse a live build for offline tests. Use `-R DeviceConformance` for shared
  QDMI checks and `cmake -P test/install.cmake` for the installed consumer.
- Start with `uvx nox -s tests-3.14 -- <path>`. Use `uvx nox -s tests minimums`
  for the supported matrix. Keep the `live` marker excluded.
- For performance claims, measure end-to-end cost, request counts and output
  quality. Compare the baseline and candidate on the original workload, an
  independent case and one that could regress. Report variation and keep
  experiments outside the repository.
- Run `uvx nox -s lint` after each batch of changes. For C++ changes, reproduce
  the [shared Clang linter](.github/workflows/ci.yml) on every line of each
  changed file. Report existing diagnostics. Inspect formatter edits and rerun
  affected checks.

## Live AWS access

- Require explicit authorization for the service, device, Region and spending
  scope, including metadata-only catalogue queries. Live tests can create paid
  QuantumTasks and S3 objects. Verify the credential source before access.
- Use the AWS credential provider chain and short-lived credentials. Never print
  or commit credentials, tokens, account IDs, bucket names or private device
  details. Use the automatic regional result bucket unless testing an explicit
  destination override.
- Keep CI metadata checks separate from paid execution. The
  [SV1 smoke test](docs/development.md#continuous-integration) requires a fresh
  authorized manual dispatch on `main` and an offline-tested wheel. Limit it to
  one optimizer step on four qubits at 100 shots and at most 20 submissions.
  Reruns do not authorize new submissions.

## Documentation and contributions

- Explain current behavior in established terms. Keep prompts and review history
  out of public text. Change generated files at their source and shared
  templates in the owning repository. Build documentation with
  `uvx nox --non-interactive -s docs`. Mark cells requiring credentials or Slurm
  with `:tags: [skip-execution]`.
- Group related user-visible changes in `CHANGELOG.md`. End entries with the PR
  and all human contributor links, e.g. `([#123]) ([**@username**])`, without a
  period. Define links at the bottom.
- Start focused commits with a gitmoji and an imperative subject. Aim for 50
  characters, maximum 72. Sign commits and annotated tags. Verify each commit
  with `git verify-commit HEAD` before pushing. Never bypass signing. Preserve
  human attribution. Use `Assisted-by` for AI, never `Co-authored-by`.
- Require explicit authorization to push, publish, merge or expand scope. Start
  every agent-authored or agent-edited public text body with
  `🤖 *AI text below* 🤖`. Titles are exempt. Follow the applicable PR template,
  describe AI assistance, apply appropriate labels and use the requested
  assignee. Never invent checklist items or attest to human review. Do not work
  on `good first issue` tasks or post repetitive reviews.
- Inspect the final diff and status. After an authorized push, verify the remote
  head. Distinguish local, live AWS and hosted checks for that revision,
  including gaps. Never count queued or earlier runs as passes. Monitor CI only
  on request.
