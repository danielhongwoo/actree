# WhileDoElse built-in node

owner: main session
status: implementing

## Resume point

Spec is approved and committed (`689baf5`). Next action: **implement
`WhileDoElseNode`** and run it through the code-review loop. Nothing implemented
yet.

## Decisions / context

WhileDoElse is the **reactive** counterpart of IfThenElse (see core.md
"Built-in node return rules" and tree-format.md). Reference: BT.CPP v4
`while_do_else_node`. Key behavior fixed during spec review (2 lens-B blockers):

- Condition (child 0, any node) re-evaluated **every tick**, not latched.
- On `Success` -> `do` (child 1); on `Failure` -> `else` (child 2) or, with no
  else, return `Failure`.
- A branch left `Running` that is not the newly selected one is halted this tick
  (includes a running `do` when a 2-child node's condition flips to `Failure`).
- Terminal branch result, or no-else `Failure`, resets **all children incl
  child 0** to `Idle` (next tick re-ticks the condition from `Idle`).
- No extra member state (unlike IfThenElse's `branch_` latch), so `halt()` is
  the base `ControlNode::halt()`. min/maxChildren = 2/3.

Feasibility was confirmed by a reviewer against the existing patterns
(ReactiveSequence halt-others, IfThenElse child-count hook, the 2-child
out-of-range guard).

## Next steps

1. Implement `WhileDoElseNode` in `include/actree/control_nodes.h` (after
   IfThenElseNode): tick child 0; Running->Running; select do/else; halt the
   non-selected running branch (guard index 2 for the 2-child form); tick
   selected; terminal or no-else-Failure -> `resetChildren()` + return.
2. Register `"WhileDoElse"` in `src/factory.cpp`.
3. Tests in `tests/test_control_nodes.cpp`: do/else/no-else, reactive flip
   halts the running branch (3-child and 2-child), Running branch continues +
   condition re-ticked, stateful-condition reset-to-Idle, halt, child-count
   2/3 build errors (in `tests/test_factory.cpp`).
4. Code-review loop -> resolve blockers -> run `scripts/lint_diff.sh` and
   `scripts/coverage_diff.sh` once -> user approves final diff -> commit.
   (clang-tidy needs `export PATH="/opt/homebrew/opt/llvm/bin:$PATH"`.)
