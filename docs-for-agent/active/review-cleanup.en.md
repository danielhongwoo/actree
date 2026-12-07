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

Suspected (to be confirmed):

- `registerBuilder("SubTree", ...)` is accepted, but the built-in handling
  hides it at build time.
- `ports` on a SubTree node, and `id`/`remap` on a non-SubTree node, are
  silently ignored.
- `readFile` checks only the open: a read error returns partial text as
  success.
- `scripts/format_check.sh` does not look in `/opt/homebrew/opt/llvm/bin`, so
  on this Mac it silently skips when run without that PATH (`lint.sh` does
  look there).
- The 100 ms / 200 ms wall-clock bounds in `tests/test_leaf_nodes.cpp` may be
  unstable under ASan/TSan.
- "no hidden allocation" in the `blackboard.h` class comment may mislead,
  given `std::string` values and return by copy.
- Minor: the repeated `run_active_ = false` in `protocol.cpp`
  `emitEndOnError`, the unused `<stdexcept>` in `convert.h`, and the
  unreachable `return Running` in ReactiveSequence/ReactiveFallback.

Gaps and mismatches in the docs:

- `docs/features.en.md` has no IfThenElse, WhileDoElse, Switch, SetBlackboard,
  and no SubTree section.
- Only the "3.7" heading in `docs/cpp-coding-guidelines.en.md` is level 3
  (3.1-3.6 are level 4).
- `docs/spec/tree-format.md` (Korean) has 0 normative keyword markers while
  the English file has 4. In protocol "Encoding" the Korean has one (MUST)
  and the English has two.
- In `docs/spec/analyzer.en.md` the sentence "subtree support must exist
  first" and the `analyze(NodeDef ...)` signature are out of date.
- Layering rule: core.md links the coding guidelines, runner.md mentions
  `.so` and uWebSockets, and design-backlog items 7/9/10 and decisions.md
  name implementation items.
- Items that are already settled remain under Open questions (`lib::Grasp` in
  tree-format, scripting/SKIPPED in core). XML import is under Open questions
  in tree-format but is a non-goal in other docs.
- Tutorial 05 does not say that `work()` must not call `tickTime()`.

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
