# Code review checklist

*This is the English translation of the Korean original [code-review-checklist.md](code-review-checklist.md). On any divergence the Korean wins.*

The shared criteria for reviewing an `actree` code change (C++ in `include/`,
`src/`, `tests/`, `examples/`). Both human reviewers and the `code-reviewer`
subagent use this list, so it is the single source of truth for what "a good
change" means here. It complements the spec-review checklist: specs are reviewed
before code; code is reviewed against the approved spec.

A reviewer classifies each finding as **blocker** (must be resolved or explicitly
justified before the change is done - the review gate is blocking) or **minor**
(worth fixing, not gating). Every finding should cite `file:line` and propose a
concrete fix. Prefer concrete failure scenarios ("with an empty child list,
Sequence dereferences end()") over vague concerns.

## Lenses

### A. Spec conformance

- The code implements the approved spec under `docs/spec/` - behavior, interface
  names, and contracts. The spec is the source of truth; divergence is a blocker
  unless the spec is changed first.
- Normative behavior matches: status rules (Idle/Running/Success/Failure, no Idle
  return), control/decorator return rules, blackboard/port and scope resolution,
  subtree expansion (unknown-name/cycle/depth build errors), and the observation/
  instrumentation contracts.
- Public API names match the spec (e.g. `TreeNode`, `ActionTreeFactory`,
  `createTreeFrom*`, `Result<T>`).

### B. Error handling and exception posture

- Expected failures are returned as values (`Result<T>`), not thrown
  (cpp-coding-guidelines section 1 and 3.2).
- Exceptions are used only for contract violations (fail fast) and at untrusted
  boundaries (a user node's `tick()`), where they are caught and converted to a
  defined outcome (`Status::Failure`).
- `noexcept` where the rules require it (destructors, move, callback/hook
  boundaries - 3.3); no exception escapes a worker thread or a `noexcept`
  boundary (-> `std::terminate`).
- Fallible returns are `[[nodiscard]]`.

### C. Memory and resource safety

- No dynamic allocation on the tick/halt path; allocation is front-loaded to tree
  build (3.1). Predictable memory, no per-tick heap churn.
- RAII and clear ownership: `Tree` owns nodes via `unique_ptr`; control/decorator
  nodes hold non-owning raw pointers. No leaks, no dangling, no use-after-free.
- Rule of 0/5; members initialized; no virtual calls in constructors/destructors.
- A `ThreadedActionNode` joins its worker before destruction/halt; owners halt a
  running node before destroying it.

### D. Restricted constructs (MISRA C++:2023-informed, section 3)

- No `std::any`; blackboard values stay within the bounded `std::variant` type
  set. No RTTI reliance.
- No `std::function` where an interface, function pointer, or template suffices
  (3.5); instrumentation hooks use observer interfaces, not type-erased callables.
- No unbounded recursion; parse/build enforces a maximum depth (against the fully
  expanded tree) and tick traversal stays within it (3.4).
- No C-style casts, `reinterpret_cast`, or `const_cast` (3.7); exhaustive
  switches; sentinels/integers per the stated conventions.

### E. Concurrency (only where threads are involved)

- The core tick loop stays single-threaded; only `ThreadedActionNode` introduces
  a worker.
- The worker never touches the blackboard; inputs are snapshotted on the tick
  thread, results written on the tick thread; `halt()` is cooperative (signal
  then join).
- No data races; shared state crossing threads is synchronized or avoided by the
  contract above.

### F. Tests

- Tests cover the spec's normative behavior and the edge cases: empty children,
  `halt()` while Idle vs Running, re-tick after a terminal/latched result,
  `Result` error paths, scope isolation and bidirectional remapping, subtree
  expansion plus unknown-name/cycle/depth build errors, and (when implemented)
  the instrumentation on-change/halt/forced-result behavior.
- Tests assert behavior, not just run it. They are deterministic (threaded tests
  are bounded and join).
- A bug fix comes with a test that fails without the fix.
- **Coverage is a diagnostic, not a target.** There is no percentage quota; do
  not chase 100%. What MUST be covered: all normative behavior and every error
  path (each `Result::failure` and `LogicError`). What is exempt: defensive
  `// unreachable` / `default:` branches, trivial accessors and `= default`
  members, vendored third-party code, and `terminate`/OOM paths. A coverage drop
  is a signal to find the untested path and decide "cover it" (normative/error
  path) or "exempt it" (one of the above) - never to pad the number with weak
  tests. Run `scripts/coverage.sh` and, for a change, `scripts/coverage_diff.sh`
  to see which specific lines a change left uncovered. The pre-commit hook runs
  `coverage_diff.sh` and blocks a commit on an uncovered changed line; an
  intentionally exempt line is bypassed with `ACTREE_SKIP_COVERAGE=1`.

### G. Style and clarity

- Google C++ Style (formatting and naming), applied by clang-format; const
  correctness; minimal, clean public headers.
- The change reads like the surrounding code: matching idioms, naming, and
  comment density. No needless complexity.
