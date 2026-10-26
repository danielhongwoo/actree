# docs-for-agent

*This is the English translation of the Korean original [README.md](README.md). On any divergence the Korean wins.*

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

- Korean authoritative with an English `.en.md` translation next to each file
  (same as `docs/`); the English files are ASCII only (enforced by
  `scripts/check_docs_ascii.py`).
- Keep it current and lean. Record only active and queued work; completed work
  lives in git history and `docs/decisions.md`, so do not keep a "done" pile.

Contents:

- [`tasks.md`](tasks.en.md) - the task board (Now / Done / Next / Later / Parking lot).
