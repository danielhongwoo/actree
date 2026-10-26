# Spec review checklist

*This is the English translation of the Korean original [spec-review-checklist.md](spec-review-checklist.md). On any divergence the Korean wins.*

The shared criteria for reviewing an `actree` spec (a document under
[`docs/spec/`](../docs/spec)). Both human reviewers and the `spec-reviewer`
subagent use this list, so it is the single source of truth for what "a good
spec" means here.

A reviewer classifies each finding as **blocker** (must be resolved or
explicitly justified before the spec is done - the review gate is blocking) or
**minor** (worth fixing, not gating). Every finding should cite the section and
propose a concrete fix.

## Lenses

### A. Template completeness

- Follows the common template: Purpose / Scope and non-goals / Core concepts /
  Normative behavior / Interface / Open questions.
- Each section is present and substantive (or explicitly marked N/A with a
  reason). No placeholder or empty section left silently.

### B. Normativity and testability

- Normative statements are unambiguous and individually testable (a reader can
  write a test from them). Prefer MUST / MUST NOT / SHOULD and use them
  consistently.
- Edge cases have a defined outcome: empty children, `halt()` while Idle vs
  Running, repeated ticks after a latched result, failure/`Running` propagation,
  re-entry after reset.
- No gaps in the `Status` state machine (Idle / Running / Success / Failure) for
  the behavior being specified.

### C. Consistency with existing specs and decisions

- Terminology matches the BT domain and existing docs (Leaf / Control /
  Decorator node; the `Status` values; port / blackboard terms).
- No contradiction with peer specs (`core.md`, `tree-format.md`, contracts) or
  with settled decisions in [`decisions.md`](../docs/decisions.en.md).
- Does not silently re-decide something already settled; if it revisits a
  decision, it says so.

### D. Feasibility and constraints (at least a shallow check)

- Implementable in C++17 with no third-party dependency beyond the vendored
  JSON parser (yyjson).
- Interactions and risks with the existing architecture are considered:
  single-threaded tick model, blackboard (bounded `std::variant` + mutex,
  copy-returning accessor), `ThreadedActionNode` contract, `Result<T>` error
  handling, factory / JSON build path.
- Respects the memory / exception posture (allocation front-loaded to build;
  MISRA C++:2023-informed restrictions on exceptions, recursion, dynamic
  allocation, `std::function`, and no `std::any`).
- Any new constraint is recorded in the right place: requirement scope in
  [`prd.md`](../docs/requirements/prd.en.md), or a design challenge in
  [`design-backlog.md`](../docs/design-backlog.en.md).

### E. Doc layering and house rules

- Stays in the design layer: no implementation details (no code snippets
  presented as the spec, file paths, build/test results, or implementation
  status).
- A higher-layer doc does not reference a lower-layer one.
- Written in Korean (the authoritative text, default file name); the English
  translation `.en.md` is ASCII only (enforced by `scripts/check_docs_ascii.py`).
- Authoring status recorded as an HTML comment (`<!-- status: ... -->`) near
  the top, as the other specs do.

### F. Scope and open questions

- Scope and non-goals are explicit; the boundary is clear.
- Genuine uncertainties are captured under Open questions rather than papered
  over with vague wording.
