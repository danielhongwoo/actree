# Repo-wide review and cleanup

*This is the English translation of the Korean original [review-cleanup.md](review-cleanup.md). On any divergence the Korean wins.*

owner: main (local session, started 2026-12-08)
status: review (waiting for the user)

## Resume point

The cleanup and the behavior-preserving refactoring are finished, all as local
commits (not pushed). The next action is the user's review: check the commits
and decide whether to push, and decide which items under "Findings (not
fixed)" become tasks. After that, delete this note and move the `Now` entry in
`tasks.en.md` to Done.

## Decisions / context

Principles set by the user (2026-12-08):

- Scope: code (include/, src/, tests/, examples/, scripts/, CI) and all docs
  (docs/, docs-for-agent/, including the specs).
- Targets: meaningless comments, overly verbose comments, duplication.
- Allowed changes: comment/doc cleanup and behavior-preserving refactoring.
  Bugs and design problems are not fixed, only reported as a list.
- Commits: local commits per logical unit only. No push (the user decides
  after reviewing).
- Specs keep their normative content. A Korean doc edit is mirrored in the
  `.en.md` sibling.

How it ran: one cleanup agent per area (comments/docs only) -> a mechanical
check that no code token changed -> an independent review per area
(information loss, Korean/English mismatch) -> fixes for the findings ->
build/tests/doc checks -> local commit.

## Result

Local commits (on top of `origin/main` = `8146dc1`):

- `0c5e311` comment cleanup in the headers and sources (comments only)
- `22bf930` comment cleanup in the tests (comments only)
- `3bf9995` comment cleanup in the examples and scripts
- `22998d9` repeated non-normative passages removed from the specs (normative
  sentences unchanged, both languages together)
- `4b67aa1` repetition removed from the README, the guides, and the tutorial
  (both languages together)
- `fd54426` refactoring: the factory registers the built-in nodes through
  `registerNodeType<T>()`, the repeated parse/create code goes through two
  helpers, and the protocol writes the `changes` array through one helper (no
  behavior change)
- `5e63773` specs aligned with settled decisions and the layering rule
  (normative keyword markers, analyzer, Open questions, decision log; no
  requirement change)
- `f35e536` the missing built-in nodes, SubTree, the observation hooks, and
  recording a run added to `features.en.md`; tutorial 05 and a coding
  guidelines heading fixed

Verification: 283 tests pass, 16 examples run, 13 headers compile on their own,
clang-format, clang-tidy with zero warnings, changed-line coverage passes, the
docs ASCII/link/language-pair checks pass.

## Findings (not fixed)

Confirmed bugs (reproduced with a small program):

- `src/factory.cpp` `jsonScalarToString`: a real port value is turned into a
  string with `std::to_string(double)`, which cuts at 6 decimals (`1e-7` ->
  `"0.000000"`, `123456789.123456789` -> `"123456789.123457"`).
- `include/actree/convert.h` `convertFromString<unsigned>`: `"-1"` becomes
  `4294967295` (`std::stoul` accepts a minus sign) and `"4294967296"` becomes
  `0` (`static_cast<unsigned>` truncation). `unsigned long` also accepts
  `"-1"`.
- A duplicate JSON key within one document (a port key, a tree name in
  `trees`) silently keeps the last value. This does not match duplicate tree
  names across documents, which are an error.
- `registerBuilder("SubTree", ...)` is accepted and `isRegistered("SubTree")`
  becomes true, but the build uses only the built-in handling and never calls
  the registered builder.
- `ports` on a SubTree node, and `id`/`remap` on a non-SubTree node, are
  ignored without an error (tree-format.md does not define how unknown fields
  are handled).
- `scripts/format_check.sh` prints "skipping" and exits 0 when clang-format is
  not on PATH. It does not look in `/opt/homebrew/opt/llvm/bin` (`lint.sh`
  does), so a commit on this Mac without that PATH skips the format check.

Checked and judged low risk:

- `readFile` checks only the open. Given a directory path it yields empty text
  and fails with `JSON parse error: input length is 0`: not a silent success,
  but the message does not name the cause (the file cannot be read).
- The wall-clock bounds (100 ms / 200 ms) in `tests/test_leaf_nodes.cpp`: the
  `ThreadedAction*` tests ran 300 times with the CPU oversubscribed three
  times over without a failure, and the ASan/TSan jobs in CI pass. There is no
  evidence of instability.

Other suspected items (not checked):

- "no hidden allocation" in the `blackboard.h` class comment may mislead,
  given `std::string` values and return by copy.
- Minor: the repeated `run_active_ = false` in `protocol.cpp`
  `emitEndOnError`, the unused `<stdexcept>` in `convert.h`, and the
  unreachable `return Running` in ReactiveSequence/ReactiveFallback.

Gaps in the docs (fixed in the follow-up commits):

- `docs/features.en.md` gained sections for IfThenElse, WhileDoElse, Switch,
  SetBlackboard, SubTree, the observation hooks, and recording a run; section
  9 is split into "not supported yet" and "non-goals".
- `docs/spec/tree-format.md` gained the four (MUST)/(MAY) markers at the same
  places as the English file, and the Korean sentence in protocol "Encoding"
  now carries two (MUST) markers as well.
- The out-of-date prerequisite sentence and the `analyze(NodeDef ...)`
  signature in `docs/spec/analyzer.en.md` are fixed (`TreeSet`).
- Settled items are removed from Open questions: scripting/SKIPPED in core
  (already under non-goals), and in tree-format `lib::Grasp` (the decision
  moved to `decisions.en.md`) and XML import (`decisions.en.md` records it as
  a non-goal).
- Layering rule: the link to the coding guidelines in core.md and the "actual
  codebase boundaries" remark in overview.md are removed.
- The "3.7" heading level in `docs/cpp-coding-guidelines.en.md` is aligned,
  and tutorial 05 now says that `work()` must not call `tickTime()`.

Left as is in the docs (a judgment):

- The `.so` and uWebSockets mentions in runner.md, design-backlog items
  7/9/10, and the implementation item names in decisions.md are not what the
  rule forbids (implementation status, code paths, build/test results, links
  to implementation notes), and design-backlog is the place to record
  constraints, so they stay.
- XML: removed from Open questions following "kept as a non-goal" in
  `decisions.en.md`. To keep XML import as an open question, change
  `decisions.en.md` first.

Duplication left in place (behavior-preserving refactoring candidates, not
touched):

- `control_nodes.h`: `addChild`/`halt`/`checkCompletedSize`/`clearCompleted`
  in ParallelNode and ParallelAllNode; `current_` + `halt()` in the Sequence
  family; the "halt all but one" loop in ReactiveSequence/ReactiveFallback;
  ForceSuccess and ForceFailure. Deferred because it changes the structure of
  public classes.
- setValue/get/contains in `blackboard.h` (lock + remap resolution), the six
  numeric specializations in `convert.h`, registerSimpleAction/Condition in
  `factory.h`.
- Tests: three recording observers, six PreTickHook fixtures, constant-result
  leaf registrations, build boilerplate, TimeoutRig and DelayRig, twin tests
  such as Parallel/ParallelAll. They are small fixtures local to each file;
  the recommendation is to leave them.
- Examples: TrueForTicks and FalseForTicks, ApproachObject and RunFor, the
  JSON build boilerplate.
- Scripts: the llvm tool lookup and the coverage build steps are repeated in
  several scripts.

## Next steps

1. User: review the local commits and decide whether to push.
2. User: pick the findings to fix and move them to Next in `tasks.en.md`.
3. Hand back: add the Done entry, remove the `Now` entry and this note.
