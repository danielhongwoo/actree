# Core wrap-up (v0.1.0) + injectable clock spec

owner: main session
status: implementing

## Resume point
Part 1 done and verified; awaiting the user's diff approval -> commit, then the
v0.1.0 tag. Part 2 spec (core.md "Time", Timeout/Delay) passed review (3 lenses
+ 3 re-review rounds, no findings left); awaiting the user's spec approval ->
translate docs/spec/ko/core.md (+ review) -> commit. Clock implementation is a
later task (then update features.md / tutorial 07 Timeout wording + ko).

## Decisions / context
- Order agreed with the user (2026-10-26): core wrap-up first, then the clock
  decision + spec; record/replay comes after and is not part of this task.
- No git remote yet, so the CI workflow cannot run on GitHub; it is verified
  locally with the same steps in docker (ubuntu:20.04, ubuntu:latest).
- GitHub's hosted ubuntu-20.04 runner is retired, so the old-glibc job runs in
  an `ubuntu:20.04` container on ubuntu-latest.
- Parallel / ParallelAll keep a per-child flag vector sized in addChild()
  (now virtual). Deriving "done" from child status() was rejected: RunOnce
  keeps a terminal status across halt and would be skipped in later rounds
  (regression tests: *.TerminalStatusAcrossRoundsStillTickedEachRound).

## Next steps
1. CMake: ACTREE_BUILD_TESTS / ACTREE_BUILD_EXAMPLES (ON only when top-level).
2. Parallel / ParallelAll: drop the per-round std::set (former design-backlog item 7, now removed).
3. CI workflow (.github/workflows/ci.yml).
4. v0.1.0 tag (after user approval).
5. Injectable clock: decide, then spec (core.md) + spec-reviewer loop; user
   approves the spec. Implementation is a later task.
