# Session protocol (multi-session work)

*This is the English translation of the Korean original [sessions.md](sessions.md). On any divergence the Korean wins.*

How to run this project across several CLI sessions (and git worktrees) without
losing context or colliding. The principle: **the master state lives in files,
not in any one session.** Any session reads these files, becomes the "conductor"
for a task, and writes its progress back - so a fresh session (after compaction,
or on another machine/worktree) resumes cleanly, and parallel sessions stay out
of each other's way.

## The shared state (all committed, all in the repo)

- [`tasks.md`](tasks.en.md) - the board (Now / Done / Next / Later / Parking lot). The single place that
  says what is active and who owns it.
- [`active/`](active) - one handoff note per in-progress task
  (`active/<task>.md`): the resume point, decisions made, and the next step.
  This replaces session-local / personal memory, which other sessions cannot
  see.
- [`docs/decisions.md`](../docs/decisions.en.md), [`docs/spec/`](../docs/spec) -
  the durable source of truth (decisions and specs).

## Claiming a task

1. Read `tasks.md`. Pick a task from `Now` (if it is yours) or `Next`.
2. Mark it owned: in `tasks.md` the `Now` entry carries
   `owner: <name/branch>`. Do not start a task another session already owns.
3. Create `active/<task>.md` (see the template below) and commit it, so other
   sessions see the claim immediately.

## While working

- Keep context lean: delegate reading, searching, reviewing, and even bounded
  implementation to **subagents** (their context is disposable; only their
  conclusion returns). The conductor holds decisions and the plan, not raw work.
- Keep `active/<task>.md` current at each meaningful step (what is done, what is
  next, any decision). If this session is compacted or dropped, the next one
  resumes from this file + the board.

## Handing off / handing back

- **Handoff** (pausing, compacting, or passing to another session): flush the
  resume point into `active/<task>.md` and commit. That file is the contract for
  whoever picks it up.
- **Handback** (task done): fold the outcome into `tasks.md` Done (one line +
  commit hash), delete `active/<task>.md`, and remove the `Now` entry. The full
  record lives in git history and `decisions.md`.

## Parallel sessions

- One task per session; for independent tasks use a **git worktree per session**
  (branch per task) so builds and edits do not interfere.
- Only the owning session edits its task's files; the board (`tasks.md`) is
  edited by one session at a time (claim, then commit promptly) to avoid merge
  conflicts. Prefer per-task files over shared-doc edits where possible.

## active/<task>.md template

```
# <task name>

owner: <session/branch>
status: <spec | implementing | review | blocked>

## Resume point
<what state the task is in; the single next action>

## Decisions / context
<non-obvious choices made, links to the spec/decisions driving them>

## Next steps
1. ...
```
