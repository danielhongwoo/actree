# docs-for-agent

Working documents for the agent (and anyone) driving day-to-day development:
task tracking and process state. These are **not** part of the layered project
documentation under [`docs/`](../docs) (requirements -> design -> specs).

Distinction:

- `docs/` holds the project's layered design documentation. It follows the
  abstraction layering (requirements > design > implementation) and the
  spec-driven process in [`CLAUDE.md`](../CLAUDE.md).
- `docs-for-agent/` holds transient, implementation-layer process artifacts
  (what to do next and its status). It may reference `docs/`, but the layered
  design docs must **not** reference back into here.

Rules:

- English, ASCII only (same as `docs/`; enforced by
  `scripts/check_docs_ascii.py`).
- Keep it current and lean. Record only active and queued work; completed work
  lives in git history and `docs/decisions.md`, so do not keep a "done" pile.

Contents:

- [`tasks.md`](tasks.md) - the task board (Now / Next / Later / Parking lot).
