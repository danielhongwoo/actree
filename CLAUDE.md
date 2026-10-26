# Project instructions (Actree)

This file holds the working rules and process for this repository. It is
committed to the repo so it **applies identically on any machine**. This file,
not a personal directory (`~/.claude`), is the authoritative source of project
decisions.

## Spec-driven development (SDD)

- **Requirements analysis**: every new or changed requirement must get a
  **(at least shallow) feasibility check**. Even without deep design, confirm
  "is it implementable, and what are the key risks/constraints?"; record any
  constraints in `docs/requirements/prd.md` (adjust requirement scope) or
  `docs/design-backlog.md` (design challenges).
- The specs under `docs/spec/` are the **single source of truth**.
  Implementation follows the spec.
- **Change procedure**:
  1. When a requirement or behavior changes, **edit/write the relevant spec
     first** (spec before code).
  2. Confirm the change scope and contract (interface) impact, and agree with
     the user.
  3. Then update the implementation and tests to match the spec.
  4. If implementation and spec diverge, align to the spec (or re-run the
     procedure to change the spec).
- A new spec follows the common template: Purpose / Scope and non-goals /
  Core concepts / Normative behavior / Interface / Open questions.
- Contract documents (tree-format, protocol) are the interfaces that connect
  components, so agree especially carefully when changing them.

### Multi-agent spec authoring

Specs are authored with a writer/reviewer loop to raise completeness. Spec
quality comes first - this runs before the implementation.

1. The author (the main agent) drafts or edits the spec under `docs/spec/`,
   following the common template.
2. Review: spawn the `spec-reviewer` subagent against the shared checklist
   `docs-for-agent/spec-review-checklist.md` - for a thorough pass, once per
   lens in parallel. Reviewers are read-only and report blocker/minor findings.
3. **Blocking gate**: the author must resolve or explicitly justify every
   `blocker` finding before the spec is done. Re-review after non-trivial
   changes.
4. **User checkpoints**: the user approves the spec before implementation, and
   the final diff before commit. The write/review loop runs autonomously
   between those two checkpoints.

The same loop applies to code. The order of one code iteration is:

1. Implement against the approved spec and write the tests. Build and run the
   tests (`ctest`) freely during this step to catch compile errors and
   regressions - that is cheap and expected. For a new built-in node or other
   major feature, also add or extend an example under `examples/` (see
   [examples/README.md](examples/README.md)) in the same change - treat the
   example as part of the feature's definition-of-done.
2. Code review: spawn the `code-reviewer` subagent against
   `docs-for-agent/code-review-checklist.md` (once per lens group in parallel
   for a thorough pass; read-only). The orchestrator provides the build/test
   results; reviewers judge the code statically. Resolve every blocker (the
   blocking gate).
3. Only once the code is stable (implemented, tested, reviewed) run the two
   heavier checks a **single time** - `scripts/lint_diff.sh` (clang-tidy) and
   `scripts/coverage_diff.sh` (coverage). Do not run these per edit; they do an
   instrumented / full-analysis build and belong at the end of the iteration.
4. The user approves the final diff, then commit.

The two heavier checks are also wired into the git pre-commit hook
(`scripts/hooks/pre-commit`, installed by `scripts/install-hooks.sh`), so they
run **exactly once at commit** regardless of step 3 - the hook is the mechanical
guarantee:

- **clang-tidy** (`scripts/lint_diff.sh`): the library must stay at a clean
  zero-warning baseline (see the clang-tidy policy in
  [docs/cpp-coding-guidelines.md](docs/cpp-coding-guidelines.md)). Skips cleanly
  where clang-tidy is not installed; bypass a commit with `git commit
  --no-verify`.
- **coverage** (`scripts/coverage_diff.sh`): all added/changed lines in
  `include/` and `src/` must be covered, or each uncovered line is justified as
  exempt per the coverage note in the checklist (lens F). Bypass with
  `ACTREE_SKIP_COVERAGE=1` for exempt lines.

## Documentation rules

- **Language/characters**: English is the authoritative language for every doc,
  and English text uses **ASCII characters only**. Non-ASCII punctuation (em
  dash, arrows, bullets, ellipsis, check marks, smart quotes, etc.) is not
  allowed. Use instead: `-`, `->`, `<->`, `*`, `...`, plain quotes. The only
  place non-ASCII (Korean) is allowed is the Korean translation files (see
  "Bilingual docs").
- **Bilingual docs (English authoritative, Korean translation)**: the
  requirements (`docs/requirements/prd.md`), the design specs
  (`docs/spec/*.md`), the features overview (`docs/features.md`), and the
  tutorial (`docs/tutorial/*.md`) are kept in two languages. English is the
  single source of truth; the Korean version is a translation that follows it,
  and on any divergence the English wins (translate the English change; do not change
  meaning in the Korean alone). File convention:
    - requirements: English `docs/requirements/prd.md`, Korean
      `docs/requirements/prd.ko.md` (sibling file, `.ko.md` suffix).
    - specs: English `docs/spec/<name>.md`, Korean `docs/spec/ko/<name>.md` (a
      `ko/` subdirectory mirroring the English file names).
    - features overview: English `docs/features.md`, Korean
      `docs/features.ko.md` (sibling file, `.ko.md` suffix).
    - tutorial: English `docs/tutorial/<name>.md`, Korean
      `docs/tutorial/ko/<name>.md` (a `ko/` subdirectory mirroring the English
      file names).
  Translate (or re-translate) a doc **only after its English version has been
  reviewed and is stable** - e.g. once a spec has passed its review loop and is
  approved - **not** on every intermediate English edit, so review churn does
  not create throwaway translation work. The Korean file may therefore lag the
  English between updates; the English is authoritative regardless. A new or
  updated Korean translation is reviewed by a separate agent before commit.
- **Check**: the ASCII rule is enforced by a single script,
  `scripts/check_docs_ascii.py`, which exempts the Korean translation files (any
  `ko/` directory and any `*.ko.md` file). The `doc-check` skill (`/doc-check`)
  calls it, and the PostToolUse hook (`.claude/hooks/sdd_checks.py`) calls the
  same script, so the skill, the hook, manual runs, and CI share the same logic.
- **Terminology**: use the standard terms widely used in the behavior tree
  domain (overlap with BehaviorTree.CPP is fine). Always append "node" to node
  categories: Leaf node, Control node, Decorator node, Action node, Condition
  node.
- **Document layers (abstraction)**: requirements > design > implementation.
  Higher-layer docs do not reference lower-layer docs/artifacts. In particular,
  **design docs (specs) do not mention implementation** (no implementation
  status, code file paths, build/test results, or links to implementation
  notes). Cross-references between peer (design) docs are allowed.
- **Document status**: mark the authoring status (written / draft / scaffold)
  near the top of each **working doc** - the requirements, the specs, and the
  decision log - since that status serves the authors and the review loop. A
  higher-layer doc does not track the status of a lower-layer doc.
- **Reader-facing docs carry no process metadata**: the README, the features
  overview, the tutorial, and the examples are written for library users, so
  they have no status marker or other authoring/agent bookkeeping (review
  state, task IDs, "TODO for the agent" notes). Before adding anything to a
  doc, ask who reads it; if only the authors or agents need it, it belongs in
  `docs-for-agent/`, not in a reader-facing doc.
- README is a "whole-project description" doc, so it is not a higher-layer doc
  under this layering rule (free to reference anything; but if requirement-like
  content creeps in, split it out).

## Build and test

- Build: `cmake -S . -B build && cmake --build build`
- Test: `ctest --test-dir build --output-on-failure`
- Examples: standalone concept apps under `examples/` (see
  [examples/README.md](examples/README.md)), e.g. `./build/actree_ex_reactive`;
  `./build/actree_example trees/sample.json` loads a tree from a file.
- Coverage: `scripts/coverage.sh` (whole-tree report) and
  `scripts/coverage_diff.sh [BASE]` (lists only the added/changed lines a change
  left uncovered; exits nonzero if any). Both build with `-DACTREE_COVERAGE=ON`.
- Git hooks: run `scripts/install-hooks.sh` once after cloning to install the
  pre-commit coverage check.
- CI: `.github/workflows/ci.yml` builds with `-DACTREE_WERROR=ON` and runs the tests, every
  example (`scripts/run_examples.sh`), and an `add_subdirectory` consumer build
  (`tests/consumer/`) on Linux gcc/clang, an `ubuntu:20.04` container (old
  glibc), and macOS; plus the docs ASCII check.
- Tests live in per-topic files under `tests/` sharing `tests/test_helpers.h`;
  all compile into the single `actree_tests` target.
- The core library is C++17 with one vendored dependency (yyjson, JSON parsing);
  only the tests use GoogleTest (FetchContent). See docs/external-libraries.md.

## Coding rules

- The baseline is the C++ Core Guidelines; project-specific rules follow
  [docs/cpp-coding-guidelines.md](docs/cpp-coding-guidelines.md).
- Prefer **return-based error handling** (`Result<T>`) over exceptions for
  expected failures.
