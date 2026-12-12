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
   `docs-for-agent/spec-review-checklist.md`. One reviewer covering every lens
   is the default. Run a thorough pass - one reviewer per lens, in parallel -
   for a new spec and for a change to a contract document (tree-format,
   protocol), because a defect missed there spreads to every component.
   Reviewers are read-only and report blocker/minor findings.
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
   `docs-for-agent/code-review-checklist.md` (read-only). One reviewer covering
   every lens is the default. Run a thorough pass - one reviewer per lens
   group, in parallel - for a new feature or built-in node and for a change to
   the public headers, the document parser, or threading code, because a
   defect there is costly to find later. The orchestrator provides the
   build/test results; reviewers judge the code statically. Resolve every
   blocker (the blocking gate).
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
  where clang-tidy is not installed. `git commit --no-verify` skips the whole
  hook, formatting included: use it only when the user asks for it, never to
  get past a failing check.
- **coverage** (`scripts/coverage_diff.sh`): all added/changed lines in
  `include/` and `src/` must be covered, or each uncovered line is justified as
  exempt per the coverage note in the checklist (lens F). Bypass with
  `ACTREE_SKIP_COVERAGE=1` for exempt lines.

## Documentation rules

- **Language (Korean authoritative, English translation)**: under `docs/`
  and `docs-for-agent/` the authoritative language is **Korean**. The Korean
  text lives at the default file name `<name>.md`; the English translation is
  the sibling file `<name>.en.md` in the same directory (e.g.
  `docs/spec/core.md` + `docs/spec/core.en.md`, `docs/tutorial/01-first-tree.md`
  + `docs/tutorial/01-first-tree.en.md`). Every doc in those two directories
  has both files. The Korean is the single source of truth: on any divergence
  the Korean wins (translate the Korean change into the English; do not change
  meaning in the English alone). Files outside those directories (README.md,
  CLAUDE.md, examples/README.md) and all code comments, identifiers, and commit
  messages stay in English.
    - Korean docs keep the headings in English (so anchors and cross-doc
      references stay stable), keep code blocks, identifiers, paths, and JSON
      verbatim, and write each normative keyword as the Korean verb phrase
      followed by the RFC keyword in parentheses - `(MUST)`, `(MUST NOT)`,
      `(SHOULD)`, `(MAY)` - in the form the existing specs use.
    - Links in a Korean doc point at the Korean files; links in an English
      translation point at the `.en.md` siblings. Each English translation
      opens with a one-line italic note naming its Korean original.
  Translate (or re-translate) a doc into English **only after its Korean
  version has been reviewed and is stable** - e.g. once a spec has passed its
  review loop and is approved - **not** on every intermediate edit, so review
  churn does not create throwaway translation work. The English file may
  therefore lag the Korean between updates; the Korean is authoritative
  regardless. A new or updated English translation is reviewed by a separate
  agent before commit; one reviewer can cover all the translations of a
  change.
- **Characters**: English text (the `.en.md` files, README.md, CLAUDE.md,
  examples/README.md, code comments) uses **ASCII characters only**. Non-ASCII
  punctuation (em dash, arrows, bullets, ellipsis, check marks, smart quotes,
  etc.) is not allowed. Use instead: `-`, `->`, `<->`, `*`, `...`, plain
  quotes. Korean docs are UTF-8 (Hangul allowed) but also use plain ASCII
  punctuation.
- **Check**: the ASCII rule is enforced by a single script,
  `scripts/check_docs_ascii.py`, which checks README.md, CLAUDE.md,
  examples/README.md and every `*.en.md` under `docs/` and `docs-for-agent/`,
  and skips the Korean files (any other `.md` in those two directories). The
  `doc-check` skill (`/doc-check`) calls it, and the PostToolUse hook
  (`.claude/hooks/sdd_checks.py`) calls the same script, so the skill, the
  hook, manual runs, and CI share the same logic. Two more scripts guard the
  doc set: `scripts/check_docs_links.py` (relative links and anchors resolve,
  and Korean docs link Korean files while `.en.md` files link `.en.md`
  files) and `scripts/check_docs_pairs.py` (every doc has both languages and
  each `.en.md` opens with its translation note). Run them after adding,
  renaming, or moving a doc; CI runs all three.
- **Terminology**: use the standard terms widely used in the behavior tree
  domain (overlap with BehaviorTree.CPP is fine). Always append "node" to node
  categories: Leaf node, Control node, Decorator node, Action node, Condition
  node.
- **Document layers (abstraction)**: requirements > design > implementation.
  Higher-layer docs do not reference lower-layer docs/artifacts. In particular,
  **design docs (specs) do not mention implementation** (no implementation
  status, code file paths, build/test results, or links to implementation
  notes). Cross-references between peer (design) docs are allowed.
- **Document status**: record the authoring status (written / draft /
  scaffold) near the top of each **working doc** - the requirements, the
  specs, and the decision log - as an HTML comment, `<!-- status: ... -->`,
  right after the title (after the translation note in an `.en.md`). It serves
  the authors and the review loop, so it is metadata that markdown renderers do
  not show, not visible text. A higher-layer doc does not track the status of
  a lower-layer doc.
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
- Formatting: `scripts/format_check.sh` (check) and `scripts/format_check.sh
  --fix` (reformat). CI pins clang-format 23; use the same major version.
- Headers: `scripts/check_headers.sh` compiles each public header on its own.
- Git hooks: run `scripts/install-hooks.sh` once after cloning to install the
  pre-commit checks (clang-format on staged C++; clang-tidy and coverage when
  include/ or src/ change).
- Install: `cmake --install build --prefix <dir>` installs the library,
  headers, and a CMake package; consumers `find_package(actree)` and link
  `actree::actree` (the same target name works under `add_subdirectory`).
- CI: `.github/workflows/ci.yml` builds with `-DACTREE_WERROR=ON` and runs the
  tests, every example (`scripts/run_examples.sh`), the header
  self-containment check, and consumer builds through both `add_subdirectory`
  and an installed package (`tests/consumer/`) on Linux gcc/clang (Debug and
  Release), an `ubuntu:20.04` container (old glibc, CMake 3.16 = the declared
  minimum), and macOS; Windows MSVC builds and tests (warnings not yet
  fatal). Separate jobs: the docs checks (ASCII, links, language pairs),
  clang-format, clang-tidy over the whole tree (`scripts/lint.sh`, zero
  warnings), a coverage report uploaded as an artifact with the changed-lines
  gate (`scripts/coverage_diff.sh`) on pull requests, and the test suite under
  ASan + UBSan and under TSan. `.github/workflows/codeql.yml` runs CodeQL
  (security-and-quality) on main, pull requests, and weekly; before upload,
  `scripts/filter_sarif.py` drops the code-quality (non-security) results
  under `third_party/` and the results waived in the source with a
  `// codeql[rule-id]` comment.
- Tests live in per-topic files under `tests/` sharing `tests/test_helpers.h`;
  all compile into the single `actree_tests` target.
- The core library is C++17 with one vendored dependency (yyjson, JSON parsing);
  only the tests use GoogleTest (FetchContent). See docs/external-libraries.md.

## Coding rules

- The baseline is the C++ Core Guidelines; project-specific rules follow
  [docs/cpp-coding-guidelines.md](docs/cpp-coding-guidelines.md).
- Prefer **return-based error handling** (`Result<T>`) over exceptions for
  expected failures.
