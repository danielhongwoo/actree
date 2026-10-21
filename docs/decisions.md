# Decision log

> Status: written

Records settled decisions with their date and a short rationale. If a decision
is reversed or changed, update this log.

- **Implement the BT engine ourselves** (2026-10). BehaviorTree.CPP is treated
  as a reference only (MIT). Reason: the web-based monitor and remote editing
  are the differentiators.
- **Implementation language is C++17**, and the core has no external
  dependencies (2026-10).
- **Unify the async action model** (2026-10). No coroutine/thread variants; a
  tick-based state machine where long-running work returns RUNNING. Reason: to
  resolve the "unclear structure" complaint.
- **Tree definition format is JSON** (2026-10). Reason: natural fit for web
  transport and editing (fitness for purpose over handwriting brevity).
- **Prefer return-based error handling (`Result<T>`) over exceptions** (2026-10).
- **Project / library / namespace name = `actree`; brand = Actree (ActionTree)**
  (2026-10-21, user decision). The factory class is `ActionTreeFactory`. Node
  names and other standard, descriptive BT API names (e.g. `register*`,
  `createTreeFrom*`, `tickOnce`) are kept even where they overlap with
  BehaviorTree.CPP; only the identity names (project and factory class) are
  rebranded. History: an earlier provisional name `btcore` was changed to
  `core`, then finalized as `actree`.
- **Process/doc rules live in CLAUDE.md, specs in docs/spec, undecided design
  in design-backlog, requirements/vision in prd.md** (2026-10-21).
- **Docs are written in English, ASCII only** (2026-10-21). Enforced by
  `scripts/check_docs_ascii.py`, shared by the doc-check skill, the PostToolUse
  hook, manual runs, and CI.
- **Hot-reload uses a "BT restart" approach** (2026-10-21). When applying a
  remote edit the process is not restarted (no recompile/process restart), but
  **the tree is rebuilt and restarted from the beginning**. In-progress runtime
  state (node progress values, in-progress async actions) is **not preserved**.
  Reason: state-preserving structural editing is complex and risky (node
  identity, state migration, async handover), whereas a restart is simple and
  safe. (Detail: whether to preserve or clear the blackboard on restart is still
  to be decided.)
- **Do not adopt a full exception ban (strict noexcept / `-fno-exceptions`);
  considered and deferred** (2026-10-21). Keep the current "disciplined
  exceptions + `Result<T>`" stance (public fallible APIs do not throw;
  exceptions only for contract violations/boundaries). Rationale: a BT is a
  higher-level coordination layer, so hard real-time and code-size pressure are
  weak, and zero-cost exceptions have no cost on the normal path. A full ban is
  only genuinely warranted by a specific certification requirement (e.g. JSF++
  AV Rule 208 bans exceptions, whereas AUTOSAR C++14 and the MISRA line allow
  disciplined exceptions), and it is currently uncertain whether such a
  requirement applies. Since the public boundary is already `Result`-based, the
  cost of switching to `-fno-exceptions` later (if a certification requirement
  is confirmed) is small. Until then, do not escalate. (As a partial rule,
  destructors/move/callbacks are noexcept; see the coding guidelines.)

A more compact JSON schema (string leaf shorthand, inline ports) is a pending,
unsettled item. See the tree definition format spec for details.
