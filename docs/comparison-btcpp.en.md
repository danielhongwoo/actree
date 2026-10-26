# actree vs BehaviorTree.CPP (reference comparison)

*This is the English translation of the Korean original [comparison-btcpp.md](comparison-btcpp.md). On any divergence the Korean wins.*

> Nature: a reference / background document, not a spec. Like the README, it may
> reference anything and is not part of the requirements/design/implementation
> layering; no design doc should depend on it. BehaviorTree.CPP (BT.CPP) is a
> reference only - it is not a dependency of actree.
>
> Snapshot: compared against BT.CPP v3.8.7 and v4.10.0. Feature lists drift over
> time; re-check against the pinned versions before trusting a row.

## Purpose and scope

actree reimplements the core of a behavior tree engine. BT.CPP is the best-known
C++ BT library and actree's semantic reference, so this document records, from
several angles, what actree's core covers relative to BT.CPP v3 and v4 - and,
just as importantly, where actree deliberately diverges.

This compares actree's **core spec** against BT.CPP's shipped features. The core
engine is now implemented, so for the core a `present` row is also shipped today
(the node manifest is the one item still only `proposed`).

## How to read the tables

Each actree cell uses one of:

- `present` - in the actree core spec.
- `roadmap` - planned but not specified in detail (see features.md section 9).
- `non-goal` - deliberately excluded by design.
- `replaced` - covered by a different actree mechanism or a planned subsystem.
- `none` - not present and not currently planned.

## Summary (the big picture)

- The **core execution engine** (status, node model, control/decorator
  behavior, blackboard and ports, subtree and scope, the async model) is at or
  near parity with both v3 and v4.
- The gap to **v4** is larger than to v3, because v4 added a large feature set on
  top: a scripting language with pre/post conditions and the `SKIPPED` status,
  node substitution for testing, an event-driven wake-up mechanism, and the
  Groot2 observability stack.
- With the convenience **built-in nodes** now largely present, what actree still
  lacks is mainly **tooling subsystems** (replaced by actree's planned web monitor
  / remote editing, which is the project's reason to exist) and a few
  **deliberate non-goals** (notably scripting and `SKIPPED`); only a few minor or
  queue-based nodes remain unadded or are non-goals.

## 1. Status model

| | BT.CPP v3 | BT.CPP v4 | actree |
|---|---|---|---|
| Idle / Running / Success / Failure | yes | yes | present |
| `SKIPPED` | no | yes (paired with pre-conditions) | non-goal |

## 2. Async model and node bases

| BT.CPP | actree | Note |
|---|---|---|
| SyncActionNode | ActionNode | present (synchronous) |
| AsyncActionNode (v3) / ThreadedAction (v4) | ThreadedActionNode | present (thread-backed) |
| StatefulActionNode | StatefulActionNode | present (tick-based, the default) |
| CoroActionNode (v3; retained as legacy in v4) | - | none (coroutine variant dropped) |
| WakeUp signal (v4: emitWakeUpSignal / sleepUntilWakeUp) | - | none (actree uses a plain tick loop; a possible backlog item) |

actree covers the mainstream async model of both versions (sync, thread-backed,
tick-based). It omits the coroutine variant and v4's event-driven wake-up
optimization.

## 3. Control nodes

| Node | v3 | v4 | actree |
|---|---|---|---|
| Sequence | yes | yes | present |
| SequenceWithMemory (v3 name: SequenceStar) | yes | yes | present |
| Fallback | yes | yes | present |
| ReactiveSequence / ReactiveFallback | yes | yes | present |
| Parallel | yes | yes | present |
| ParallelAll | no | yes | present |
| IfThenElse | yes | yes | present |
| WhileDoElse | yes | yes | present |
| Switch2..6 | yes | yes | present |
| ManualSelector | yes | yes | non-goal |
| TryCatch | no | yes | present |

## 4. Decorator nodes

| Node | v3 | v4 | actree |
|---|---|---|---|
| Inverter | yes | yes | present |
| ForceSuccess / ForceFailure | yes | yes | present |
| Repeat | yes | yes | present |
| RetryUntilSuccessful | yes | yes | present |
| KeepRunningUntilFailure | yes | yes | present |
| Timeout | yes | yes | present |
| Delay | yes | yes | present |
| RunOnce | no | yes | present |
| Loop (queue consumer: Int/Bool/Double/String) | no | yes | none |
| ConsumeQueue | yes | yes | none |
| BlackboardPrecondition (Check Int/Double/String/Bool) | yes | no (replaced by script Precondition) | non-goal |
| Precondition (script) | no | yes | non-goal (scripting) |
| SkipUnlessUpdated / WaitValueUpdate (entry-updated) | no | yes | none |
| SubTree | yes | yes | present |
| SubTreePlus | yes | no (merged into SubTree) | present (as the single SubTree + remap) |

## 5. Action / utility nodes

| Node | v3 | v4 | actree |
|---|---|---|---|
| AlwaysSuccess / AlwaysFailure | yes | yes | none (trivial to add) |
| SetBlackboard | yes | yes | present |
| UnsetBlackboard | no | yes | none |
| Sleep | no | yes | none |
| Script / ScriptCondition | no | yes | non-goal (scripting) |
| TestNode (mock) | no | yes | replaced (planned fault injection) |
| WasEntryUpdated | no | yes | none |
| PopFromQueue | yes | yes | none |

## 6. Scripting and pre/post conditions (v4's largest addition)

| Feature | v3 | v4 | actree |
|---|---|---|---|
| Pre-conditions `_skipIf` / `_failureIf` / `_successIf` / `_while` | no | yes | non-goal |
| Post-conditions `_onSuccess` / `_onFailure` / `_onHalted` / `_post` | no | yes | non-goal |
| Expression engine + `registerScriptingEnums` | no | yes | non-goal |

This is the sharpest divergence. actree deliberately avoids an embedded scripting
layer to keep the execution model simple and explicit; the project started from
frustration with "unclear structure", and inline scripts work against that goal.

## 7. Blackboard and ports

| | BT.CPP v3/v4 | actree |
|---|---|---|
| Value storage | `Any` (RTTI-based) | bounded `std::variant` (no RTTI, no hidden allocation) |
| Port reference `{key}` remapping | yes | present |
| String literal conversion | yes (`convertFromString`) | present (`convertFromString`) |
| JSON value conversion | v4 only (JsonExporter) | none |
| Internal synchronization | internal | mutex + copy-returning accessor |

## 8. Subtrees and scope

| Feature | BT.CPP v3/v4 | actree |
|---|---|---|
| SubTree node + child scope | yes | present |
| Boundary port remapping | yes | present (bidirectional, or literal) |
| Isolation by default | yes | present |
| autoremap (same-name forwarding) | yes | non-goal for now (deferred, additive) |

## 9. Tree definition format

| | BT.CPP v3 | BT.CPP v4 | actree |
|---|---|---|---|
| XML | yes (primary) | yes (primary) | none |
| JSON | no | yes (added) | present (primary) |
| Multi-file composition (`include`) | yes (`<include>`) | yes (`<include>`) | present (`include`, JSON) |

actree is JSON-native by choice (a natural fit for web transport and editing).
It does not aim for XML or BT.CPP-compatible import.

## 10. Node substitution / testing

| Feature | v3 | v4 | actree |
|---|---|---|---|
| addSubstitutionRule / loadSubstitutionRuleFromJSON | no | yes | replaced |
| TestNode (mock a node) | no | yes | replaced |

actree has no substitution mechanism in the core spec. The conceptually similar
"fault injection" (force a node to fail to validate error handling) is listed as
a validation/debug tool in the roadmap (prd.md), not yet specified.

## 11. Observability and tooling

| Feature | v3 | v4 | actree |
|---|---|---|---|
| Cout / File / Minitrace loggers | yes | yes (File v2) | replaced |
| Sqlite logger | no | yes | replaced |
| Real-time monitor | ZMQ publisher (Groot1) | Groot2 publisher + protocol | replaced |
| Tree observer | no | yes | replaced |

This row is where actree intends to differentiate rather than match: instead of
Groot (a desktop tool) plus C++ loggers, actree's roadmap is a browser-based
monitor with real-time status streaming and remote editing (P2/P3). None of it is
in the core engine today.

## 12. Extensibility, error handling, safety

| | BT.CPP v3/v4 | actree |
|---|---|---|
| registerNodeType / builders | yes | present |
| Node manifest (`providedPorts`) | yes | proposed, not settled |
| Plugin loading (registerFromPlugin / ROS) | yes | roadmap (P3, optional) |
| Error handling | exceptions | return-based `Result<T>` plus disciplined exceptions |
| Coding/safety baseline | general | C++ Core Guidelines plus MISRA C++:2023-informed rules |

## Where actree is intentionally different

- **No scripting, no pre/post conditions, no `SKIPPED`** - kept out to preserve a
  simple, explicit execution model.
- **Return-based error handling** (`Result<T>`) rather than exceptions on the
  normal path.
- **RTTI-free, allocation-light blackboard** (bounded `std::variant`) rather than
  an `Any`-based store.
- **JSON-native** rather than XML-first.
- **Web-based monitor and remote editing** as the planned differentiator, in
  place of Groot and the C++ logger stack.
- An explicit **thread contract** for the one thread-backed node type, and a
  MISRA C++:2023-informed safety posture.

## Notes

- Coroutine clarification: BT.CPP v3 ships `CoroActionNode` (Boost coroutines);
  v4 retains `CoroActionNode` as legacy but its mainstream async is
  `ThreadedAction` + `StatefulActionNode` + the WakeUp signal. actree provides no
  coroutine variant and covers the rest of the async model.
- "roadmap" rows track features.md section 9 and prd.md; "non-goal" rows track
  decisions.md and the specs' Open questions.
