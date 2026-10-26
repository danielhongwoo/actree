# Core wrap-up (v0.1.0) + injectable clock spec

owner: main session
status: implementing

## Resume point
Part 1 committed (1f304c3); v0.1.0 tag awaits the user's go-ahead. Part 2: the
clock spec (core.md "Time" + ko translation) was approved by the user on
2026-10-26 and committed. Remaining: the tag decision, then hand back this task
(clock implementation and the re-execution prerequisites are follow-up tasks).
Prototype for the implementation: worktree
.claude/worktrees/agent-a1d8fa487ad205ad8 (add Timeout tests - none exist,
examples/clock.cpp, tutorial 07/10 and features.md (+ko) updates).

## Decisions / context
- Order agreed with the user (2026-10-26): core wrap-up first, then the clock
  decision + spec; record/replay comes after and is not part of this task.
- Clock design chosen by the user (2026-10-26): accumulate non-negative deltas
  into the tree timeline (no epochs / quiescence rule); keep Clock +
  ManualClock (not tickOnce(now)). Re-execution prerequisites found in review
  are design-backlog item 8.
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
