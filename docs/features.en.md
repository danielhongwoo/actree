# Actree - Features

*This is the English translation of the Korean original [features.md](features.md). On any divergence the Korean wins.*

Describes the features the C++17 behavior tree (BT) core engine `actree`
provides. Its only third-party dependency is a small vendored JSON parser, and
it aims for a simple execution model with a single, tick-based way of handling
async actions (no coroutines), plus an optional thread-backed node for genuinely
blocking calls. For what is not supported yet, see section 9.

- Public header: `#include "actree/actree.h"` (individual headers also work)
- Namespace: `actree`
- Build: C++17, CMake static library target `actree`

New to BTs? Start with "0. Core concepts" below, or follow the step-by-step
[tutorial](tutorial/README.en.md), which builds up the same ideas with runnable
programs.

---

## 0. Core concepts

If this is your first behavior tree, read this section top to bottom; later
parts build on earlier ones.

### What is a behavior tree

A behavior tree (BT) expresses **"what to do right now" as a tree structure**
for a robot or game AI. It lets you assemble decision-making like modules, while
avoiding tangled if/else and the transition explosion of a state machine (FSM).

### Tick: how a tree runs

A tree is not a static data structure; it is **run periodically**. When you
"tick" the root of the tree at a fixed rate, that signal flows down to the
children and the nodes execute. One tick is one top-to-bottom sweep of the tree.
"Ticking a node" = "running a node once".

### The value a node returns

When ticked, a node **returns** one of:

- `SUCCESS` : finished its work successfully
- `FAILURE` : failed
- `RUNNING` : still in progress; means "please continue evaluating me on the
  next tick" (e.g. "still moving")

(The initial state before being ticked is `IDLE`, which is never used as a
return value.)

`RUNNING` is the important one. Even long-running work does not block a single
tick: it returns `RUNNING` and resumes a little on each subsequent tick, so the
whole tree stays responsive (this is the basic way a BT handles async work).

A parent node **looks at the value its child returned** to decide what to do
next. So values flow up from child to parent, and the value returned by the
topmost root is the whole tree's result for that tick.

### Kinds of nodes (by child count)

Nodes split into three kinds by how many children they can have.

- **Leaf node** : a terminal node with no children. It does the actual work.
  - **Action node** : a real action (move, grasp, etc.)
  - **Condition node** : a true/false check (battery OK? etc.)
- **Control node** : has multiple children and decides **execution order and
  conditions**.
  - **Sequence** : run children in order; succeeds only if **all succeed**
    (logical AND)
  - **Fallback** : run children in order; succeeds if **any succeeds** (logical
    OR). Also called a Selector.
- **Decorator node** : has exactly **one** child and transforms/repeats/limits
  its result (e.g. an Inverter that flips success and failure, a Repeat that
  loops).

### A small example

Writing "if the battery is OK, approach the object and grasp it" as a tree:

```
Sequence
  - IsBatteryOk     (Condition node)
  - ApproachObject  (Action node)
  - Grasp           (Action node)
```

On a tick, `Sequence` runs its children from the top.

- If `IsBatteryOk` is `FAILURE`, `Sequence` is immediately `FAILURE` (low
  battery, so stop).
- If it succeeds, move on to `ApproachObject`. If the motion is not finished it
  returns `RUNNING`, and `Sequence` returns `RUNNING` too, ending this tick. On
  the **next tick** it resumes from `ApproachObject`.
- Once approaching succeeds, `Grasp` must also succeed for `Sequence` to end in
  `SUCCESS`.

### Passing data: blackboard and ports

To share values between nodes, use a shared whiteboard (key-value store) called
the **Blackboard**. A node reads (input port) and writes (output port) the
blackboard through **ports**. For example, when one node writes a measured
battery value to the blackboard via an output port, another node reads it via an
input port.

### A few more terms

The three below come up often later. For now just skim them.

- **halt / preemption** : stopping a `RUNNING` node mid-way. Happens when the
  situation changes and you switch to another branch.
- **reactive** : re-evaluating from the start on every tick so you react
  immediately to condition changes (ReactiveSequence, etc.).
- **memory** : remembering the progress position up to the previous tick and
  resuming from there (SequenceWithMemory).

> Note: these are standard terms widely used in the behavior tree domain. The
> same concepts also go by other names: a **Fallback node** is also a
> **Selector node**; a **Control node** is also a **Composite node**.

---

## 1. Status (`Status`)

```cpp
enum class Status { Idle, Running, Success, Failure };
```

`Status` is **the value a node returns when ticked**; `tick()` returns it. The
return value of `tree.tickOnce()` is the value returned by the root node, and by
convention that is taken as the whole tree's result. (A node
also keeps the last value it returned, available via `status()`.)

| Value | Meaning | Note |
|---|---|---|
| `Success` | the node finished its work successfully | |
| `Failure` | the node failed | |
| `Running` | still in progress; please continue on the next tick | returned by async/long-running actions |
| `Idle` | not yet ticked, or reset to this by halt | **not used as a return value; `tick()` must not return Idle** |

Helpers: `toString(Status)` (e.g. "SUCCESS"), `isCompleted(Status)` (whether it
is Success or Failure).

---

## 2. Node model

Every node inherits from `TreeNode`. You usually only implement `tick()`.

```cpp
class TreeNode {
 public:
  Status executeTick();          // calls tick() and records the resulting status
  virtual void halt();           // stops a RUNNING node (and its subtree), resetting to Idle
  Status status() const;         // current status
  const std::string& name() const;
  uint16_t uid() const;
  const std::string& registrationId() const;   // the type ID registered with the factory
  template<class T> std::optional<T> getInput(const std::string& key) const;  // read an input port
  template<class T> bool setOutput(const std::string& key, const T& value);   // write an output port
 protected:
  virtual Status tick() = 0;     // the actual behavior each node implements
};
```

Nodes fall into three structural categories (`NodeCategory`). The factory uses
the category to check that children are wired up correctly.

- **Leaf node**: 0 children (Action node, Condition node)
- **Control node (Composite node)**: 1 or more children (Sequence, Fallback,
  Parallel, etc.)
- **Decorator node**: exactly 1 child (Inverter, Repeat, etc.)

### Class hierarchy

Every node starts from the common abstract base `TreeNode`. `TreeNode` provides
the shared functionality (tick handling via `executeTick`, stopping via `halt`,
port read/write), while the actual behavior `tick()` is implemented by derived
classes. Below it the three category bases (`LeafNode` / `ControlNode` /
`DecoratorNode`) branch off, and concrete nodes attach under each category.
(BehaviorTree.CPP also uses the same structure rooted at `TreeNode`.)

**Top level**: the common base and the three category bases.

```mermaid
classDiagram
    class TreeNode {
      <<abstract>>
      +executeTick() Status
      +halt()
      +status() Status
      #tick() Status*
    }
    class LeafNode { <<abstract>> }
    class ControlNode { <<abstract>> }
    class DecoratorNode { <<abstract>> }

    TreeNode <|-- LeafNode
    TreeNode <|-- ControlNode
    TreeNode <|-- DecoratorNode
```

**Leaf nodes** (section 3): actions and conditions.

```mermaid
classDiagram
    class LeafNode { <<abstract>> }
    class ActionNode { <<abstract>> }
    class ConditionNode { <<abstract>> }

    LeafNode <|-- ActionNode
    LeafNode <|-- ConditionNode
    ActionNode <|-- StatefulActionNode
    ActionNode <|-- SimpleActionNode
    ActionNode <|-- ThreadedActionNode
    ActionNode <|-- SetBlackboardNode
    ConditionNode <|-- SimpleConditionNode
```

**Control nodes** (section 4).

```mermaid
classDiagram
    class ControlNode { <<abstract>> }

    ControlNode <|-- SequenceNode
    ControlNode <|-- SequenceWithMemoryNode
    ControlNode <|-- FallbackNode
    ControlNode <|-- ReactiveSequenceNode
    ControlNode <|-- ReactiveFallbackNode
    ControlNode <|-- ParallelNode
    ControlNode <|-- ParallelAllNode
    ControlNode <|-- IfThenElseNode
    ControlNode <|-- WhileDoElseNode
    ControlNode <|-- SwitchNode
    ControlNode <|-- TryCatchNode
```

**Decorator nodes** (section 5).

```mermaid
classDiagram
    class DecoratorNode { <<abstract>> }

    DecoratorNode <|-- InverterNode
    DecoratorNode <|-- ForceSuccessNode
    DecoratorNode <|-- ForceFailureNode
    DecoratorNode <|-- KeepRunningUntilFailureNode
    DecoratorNode <|-- RunOnceNode
    DecoratorNode <|-- RepeatNode
    DecoratorNode <|-- RetryNode
    DecoratorNode <|-- TimeoutNode
    DecoratorNode <|-- DelayNode
    DecoratorNode <|-- SubTreeNode
```

`SubTreeNode` is the built-in node that inserts a named tree (see section 7).

The three category bases define the child-count rule (0 / 1 or more / exactly 1)
and the common halt behavior. To write a custom node you usually inherit one of
`ActionNode`, `ConditionNode`, or `StatefulActionNode` (see section 3).

---

## 3. Leaf nodes (the behavior you implement)

The actual "work" and "conditions" are built by inheriting the bases below.

| Class | Role | What to implement |
|---|---|---|
| `ActionNode` | an action; synchronous or asynchronous (may return `RUNNING`) | `Status tick()` |
| `ConditionNode` | a condition; a true/false check, so always `SUCCESS`/`FAILURE` | `Status tick()` |
| `StatefulActionNode` | **the standard way to write a multi-tick async action** | `onStart()`, `onRunning()`, `onHalted()` |
| `SimpleActionNode` | an action made on the fly from a lambda/function | a `std::function<Status(TreeNode&)>` at construction |
| `SimpleConditionNode` | a condition made on the fly from a lambda/function | same |
| `ThreadedActionNode` | **opt-in**: wraps a genuinely blocking call on a worker thread | `work()` (+ optional `onStart()`/`onComplete()`) |

### Async action: `StatefulActionNode`

The standard pattern to express long-running work (like "send a request to a
server and wait for the response") by **making a little progress each tick**,
without coroutines or a separate thread. (The async-action convention from the
BT literature.) For a blocking call that cannot be chunked this way, see
`ThreadedActionNode` below.

Lifecycle:

- First tick (status Idle) : calls `onStart()`. Returning `RUNNING` switches to
  async.
- Subsequent ticks (status Running) : calls `onRunning()`. When done,
  `SUCCESS`/`FAILURE`; if more time is needed, `RUNNING`.
- If halted (preempted) while in progress : calls `onHalted()` (clean up
  resources here if needed).

```cpp
class ApproachObject : public actree::StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override   { sendGoal(); return Status::Running; }  // send request, start waiting
  Status onRunning() override { return arrived() ? Status::Success : Status::Running; }
  void   onHalted() override  { cancelGoal(); }   // cancel if stopped mid-way
};
```

### Blocking action: `ThreadedActionNode`

`StatefulActionNode` covers work you can advance a little each tick. Some work,
though, is a **blocking call that cannot be chunked** (a blocking syscall, a slow
synchronous library call); ticking it directly would stall the whole tree.
`ThreadedActionNode` is an **opt-in** node that runs such work on a worker thread
while the tree keeps ticking.

- `onStart()` runs on the **tick thread** before the worker starts - read input
  ports here and stash them.
- `work()` runs on the **worker thread** - do the blocking work. It must **not**
  touch the blackboard, and should poll `isHaltRequested()` and return promptly
  when it is set.
- `onComplete(Status)` runs on the **tick thread** after the worker finishes -
  write output ports here.

```cpp
class BlockingCall : public actree::ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;
 protected:
  void   onStart() override          { request_ = getInput<std::string>("req").value_or(""); }
  Status work() override             { ok_ = doBlockingCall(request_); return ok_ ? Status::Success : Status::Failure; }
  void   onComplete(Status) override { setOutput("done", ok_); }
 private:
  std::string request_;
  bool ok_ = false;
};
```

Use it sparingly, only when the work cannot be chunked into ticks (prefer
`StatefulActionNode` otherwise). Caveats: the worker sees only the snapshot taken
in `onStart()` (no mid-flight blackboard reactivity); `halt()` signals
cancellation and then **joins** the worker, so if the blocking call cannot be
cancelled, `halt()` waits for it to return; a subtree using threaded actions is
no longer deterministic in timing. Pass large data through a user-owned side
channel, not the blackboard.

---

## 4. Control nodes (Control node / Composite node)

Have multiple children and control the execution flow. The name in parentheses
is the registration ID (the name used in JSON `type`).

### Sequential execution

- **`Sequence`** - "all must succeed" (logical AND). Ticks children from the
  front, and **the moment one fails it is immediately `FAILURE`** and returns to
  the start. If all succeed, `SUCCESS`. Remembers the position of a `RUNNING`
  child.
- **`SequenceWithMemory`** - like `Sequence` but **does not reset its progress
  on failure**. On the next tick it retries from the failed child, and does not
  re-tick the already-succeeded earlier children. (The "memory" sequence from
  the BT literature / BehaviorTree.CPP, formerly named SequenceStar.)

### Selection (Fallback = Selector)

- **`Fallback`** - "any success means success" (logical OR, also called a
  Selector). Ticks children from the front, and **the moment one succeeds it is
  immediately `SUCCESS`**. If all fail, `FAILURE`. Remembers the position of a
  `RUNNING` child.

### Reactive (react immediately to condition changes)

- **`ReactiveSequence`** - a Sequence that **re-evaluates from the start every
  tick**. If some child is `RUNNING`, the other children are halted (preempted).
  Use it when an earlier condition must react immediately when it changes.
- **`ReactiveFallback`** - the reactive version of Fallback. Also re-evaluates
  from the start every tick.

### Parallel

- **`Parallel`** - **evaluates all children** within one tick. When the number
  of succeeded children reaches the **success threshold**, `SUCCESS`; when
  failures reach the **failure threshold** (or the success threshold can no
  longer be met), `FAILURE`; otherwise `RUNNING`.

The Parallel thresholds are tuned by input ports (optional):

- `success_count` : default `-1` (= all children must succeed)
- `failure_count` : default `1` (= any one failure fails)
- A negative value is relative to the child count (`-1` is all, `-2` is one
  fewer than all).

- **`ParallelAll`** - the **predictable sibling of `Parallel`**: it **never halts
  a child early**. It ticks every child to completion first (each child runs
  exactly once per round, not re-ticked after it finishes) and returns `RUNNING`
  until all are done, even once enough have already failed. Then it returns
  `FAILURE` if at least `failure_count` children failed, otherwise `SUCCESS`.
  There is no `success_count`.

- `failure_count` : default `1` (negative is relative to the child count, `-1` =
  all must fail), clamped to `[1, child count]` so both outcomes stay reachable.

### Conditional branching

- **`IfThenElse`** - **2 or 3 children**: child 0 is the condition, child 1 the
  `then` branch, child 2 the optional `else` branch. If the condition returns
  `SUCCESS` it runs `then`; on `FAILURE` it runs `else` (`FAILURE` if there is
  no `else`). The selected branch is **latched**: the condition is not ticked
  again while the branch is `RUNNING`.
- **`WhileDoElse`** - the **reactive** version of `IfThenElse` (2 or 3
  children). It **re-evaluates the condition every tick**; when the condition
  flips, it halts the running branch and moves to the other one (`FAILURE` if
  there is no `else`).
- **`Switch`** - **2 or more children**: `N` case branches followed by one
  default branch. It compares the value of the `variable` port with
  `case_1 .. case_N` as strings and ticks the first child that matches, or the
  last (default) child if none does. It reads `variable` again every tick; if
  the selection changes while a child is `RUNNING`, it halts that child and
  ticks the new selection.

```json
{ "type": "Switch",
  "ports": { "variable": "{mode}", "case_1": "patrol", "case_2": "charge" },
  "children": [
    { "type": "Patrol" },
    { "type": "GoCharge" },
    { "type": "Wait" }
  ] }
```

### Error handling

- **`TryCatch`** - **2 or more children**: children `0 .. N-2` are the **try**
  body (run in order like a `Sequence`), and the last child is the **catch**. If
  every try child succeeds, `SUCCESS` and the catch is skipped. If a try child
  fails, the later try children are skipped and the catch runs (in the same tick)
  as cleanup; the node then returns `FAILURE` regardless of the catch's own
  result. A way to guarantee cleanup/rollback without scripting.

---

## 5. Decorator nodes (Decorator node)

Wrap a **single** child to change its result or repeat/limit it.

| Registration ID | Behavior | Input ports |
|---|---|---|
| `Inverter` | flips success and failure (`SUCCESS` <-> `FAILURE`). `RUNNING` passes through. | - |
| `ForceSuccess` | `RUNNING` if the child is `RUNNING`, otherwise always `SUCCESS`. | - |
| `ForceFailure` | `RUNNING` if the child is `RUNNING`, otherwise always `FAILURE`. | - |
| `KeepRunningUntilFailure` | stays `RUNNING` while the child keeps succeeding, and `FAILURE` once the child fails. | - |
| `RunOnce` | runs the child once to a terminal result, then replays that result on every later tick without re-running the child. The latch survives `halt()`. | - |
| `Repeat` | repeats until the child succeeds `num_cycles` times. If the child fails mid-way, immediately `FAILURE`. | `num_cycles` (default 1, `-1` is infinite) |
| `RetryUntilSuccessful` | retries up to `num_attempts` times when the child fails. `SUCCESS` on success, `FAILURE` when all attempts are used up. | `num_attempts` (default 1, `-1` is infinite) |
| `Timeout` | if the child does not finish within `msec` milliseconds of tick time, halts the child and returns `FAILURE`. Checked only when ticked; `0` fails at once. | `msec` (default 0) |
| `Delay` | defers the child by `delay_msec` of tick time (returns `RUNNING` without ticking the child), then ticks it to completion. | `delay_msec` (default 0) |

---

## 6. Blackboard and ports (passing data between nodes)

### Blackboard

A shared key-value store through which nodes exchange values.

```cpp
auto bb = actree::Blackboard::create();
bb->set<int>("battery", 87);
```

API: `set<T>(key, value)` (`T` must be a `BlackboardValue` alternative),
`setValue(key, BlackboardValue)`, `get(key)` (returns a value by copy),
`contains(key)`, `clear()`. Internally it stores a bounded `std::variant`
(`BlackboardValue`) - no `std::any`, so no RTTI or hidden allocation - and is
thread-safe (mutex).

### Port

Each entry in a node's configuration (`NodeConfig::ports`) is either a
**literal value** or a **`{key}` that refers to a blackboard key**. This is the
standard way BTs connect nodes to the blackboard (port remapping).

```cpp
template<class T> std::optional<T> getInput(key);   // input port: nullopt if missing or conversion fails
template<class T> bool setOutput(key, value);        // output port: writes to the blackboard
```

- `"message": "hello"` : a literal value. `getInput<std::string>("message")` is
  `"hello"`.
- `"level": "{battery}"` : refers to the `battery` entry in the blackboard. If
  stored as type `T` it is read directly; if stored as a `std::string` it is
  converted via `convertFromString<T>`.

### Writing a value from the tree (`SetBlackboard`)

The built-in action **`SetBlackboard`** writes a value to the blackboard from
the tree, with no C++ code.

```json
{ "type": "SetBlackboard", "ports": { "output_key": "mode", "value": "patrol" } }
```

- `output_key` : the name of the key to write (a literal, not the `{key}` form).
- `value` : a literal (stored as a string) or `{src}` (copies the current value
  of `src`, keeping its type).
- Returns `SUCCESS` after writing. Returns `FAILURE` if a port is missing,
  `{src}` has no value, or the key cannot be written.

### String conversion (`convertFromString<T>`)

Used to turn a value that arrived at a port as a string into a type. Built-in
support: `std::string`, `int`, `long`, `unsigned`, `unsigned long`, `float`,
`double`, `bool` (`true/false/1/0`). For a user type, add a `convertFromString<T>`
specialization.

---

## 7. Tree definition (JSON)

A tree is declared in JSON. Each node is an object with the following fields.

| Field | Required | Description |
|---|---|---|
| `type` | yes | registration ID. A built-in node name (Sequence, etc.) or a user-registered action/condition name. |
| `name` | - | instance name (defaults to `type` if omitted). |
| `ports` | - | port names and values (string/number/boolean, kept internally as strings). |
| `children` | - | array of child nodes. Control node 1 or more, Decorator node exactly 1, Leaf node 0. |

The top level allows either `{"root": <node>}` or a node object itself.

A document is checked strictly. An undefined field (including a misspelled
field name), a field of the wrong type, or a key that appears twice in one
object makes tree creation return an error. A number port value is kept in the
notation written in the document (`1e-7` stays `1e-7`), so it loses no
precision.

```json
{
  "root": {
    "type": "Sequence",
    "children": [
      { "type": "SaySomething", "ports": { "message": "hi" } },
      { "type": "RetryUntilSuccessful", "ports": { "num_attempts": 3 },
        "children": [ { "type": "ApproachObject" } ] }
    ]
  }
}
```

> The tree format is standard JSON, parsed by the vendored yyjson library (see
> [docs/external-libraries.en.md](external-libraries.en.md)): object/array/string/
> number/boolean/null and the usual escapes (`\n \t \" \\ \uXXXX`).

### Named trees and `SubTree`

A document can hold several **named trees** in a `trees` object and name the
tree to start from in `root`. The built-in **`SubTree`** node inserts a named
tree in its place, so the same tree can be reused in several places.

```json
{
  "root": "Main",
  "trees": {
    "Main": { "type": "Sequence", "children": [
      { "type": "SubTree", "id": "Fetch", "remap": { "item": "{cup}" } },
      { "type": "SubTree", "id": "Fetch", "remap": { "item": "blue plate" } }
    ] },
    "Fetch": { "type": "Sequence", "children": [ ... ] }
  }
}
```

| Field | Required | Description |
|---|---|---|
| `type` | yes | `"SubTree"` |
| `id` | yes | The name of the tree to insert |
| `name` | - | Instance name (defaults to `id` if omitted) |
| `remap` | - | Boundary remapping: a key inside the subtree -> a value outside |
| `children` | - | Not allowed |
| `ports` | - | Not allowed. Data crossing the boundary is given through `remap` |

- A subtree is **expanded at build time**. At tick time the `SubTree` node is a
  passthrough that returns the result of its tree.
- Each `SubTree` has **its own blackboard scope**. Keys inside the subtree are
  private by default, and only the keys listed in `remap` cross the boundary:
  `"item": "{cup}"` is the same entry as the parent's `cup` (read and write),
  and `"item": "blue plate"` is a read-only literal.
- The build fails (an error Result) if a `SubTree` names a tree that does not
  exist, or if a tree reaches itself through `SubTree` (directly or through
  other trees).

See the `examples/subtree.cpp` example (`./build/actree_ex_subtree`).

### Splitting a tree across files (`include`)

A large behavior can be split into several JSON documents. A document lists
other documents in a top-level `include` array; the named trees (`trees`) of
every reachable document merge into **one flat namespace**, so a `SubTree` in one
file can expand a tree defined in another.

```json
// patrol.json - a library document: named trees only, no root needed
{ "trees": { "Patrol": { "type": "Sequence", "children": [ ... ] } } }

// mission.json - the entry document: it MUST select the root
{
  "include": ["patrol.json"],
  "root": "Mission",
  "trees": {
    "Mission": { "type": "Sequence", "children": [
      { "type": "Say", "ports": { "message": "begin" } },
      { "type": "SubTree", "id": "Patrol" }
    ] }
  }
}
```

- `include` is allowed only at the document top level, never inside a node.
- Includes may be transitive. A document reached along several paths (a
  diamond) is merged once.
- Errors (returned as an error Result at tree build): the same tree name defined
  by two different documents (no silent override), an include cycle (including a
  self-include), and a reference that cannot be loaded.
- Composition happens entirely at build time; the resulting tree ticks exactly
  like a single-document tree.

---

## 8. Factory and tree execution

### Registering nodes

Register your actions/conditions under a **string ID equal to the JSON `type`**.
Built-in nodes are registered automatically.

```cpp
actree::ActionTreeFactory factory;
factory.registerNodeType<MyAction>("MyAction");
factory.registerSimpleAction("Ok", [](actree::TreeNode&){ return Status::Success; });
factory.registerSimpleCondition("IsBatteryOk", [](actree::TreeNode&){ return Status::Success; });
```

Also: `registerBuilder(id, builder)`, `isRegistered(id)`.

### Creating a tree (return-based error handling)

The creation APIs return `Result<T>` instead of throwing. Malformed JSON, an
unknown `type`, a wrong child count, etc. are delivered as an error Result (see
docs/cpp-coding-guidelines.md).

```cpp
Result<Tree> built = factory.createTreeFromJson(jsonText);
if (!built) {
  std::cerr << built.error() << "\n";   // the failure reason
} else {
  Tree& tree = built.value();
  // ... use tree
}

Result<Tree>    b2  = factory.createTreeFromDefinition(nodeDef);              // from an in-memory IR (NodeDef)
Result<TreeSet> def = ActionTreeFactory::parseDefinitionFromJson(jsonText);  // parse only
```

`Result<T>` API: `hasValue()` / `explicit operator bool`, `value()`, `error()`.

### Loading multiple documents (files or a custom source)

The plain `createTreeFromJson(text)` / `parseDefinitionFromJson(text)` reject a
document with a non-empty `include`, since they have no way to fetch the other
documents. Two ways to load a multi-document tree:

```cpp
// 1) From the filesystem: includes resolve relative to the referring file.
Result<Tree>    t1 = factory.createTreeFromFile("trees/mission.json");
Result<TreeSet> d1 = ActionTreeFactory::parseDefinitionFromFile("trees/mission.json");

// 2) From any other source (in-memory, network, editor, ...): pass a resolver.
SourceResolver resolver = [&](const std::string& ref, const std::string& from)
    -> Result<ResolvedDocument> {
  // ref: the include string as written; from: id of the referring document
  // (empty for the in-memory entry document). Return a non-empty, stable id
  // that identifies the document, plus its JSON text, or an error Result.
  auto it = docs.find(ref);  // e.g. std::map<std::string, std::string> docs
  if (it == docs.end()) return Result<ResolvedDocument>::failure("no such doc: " + ref);
  return ResolvedDocument{ref, it->second};
};
Result<Tree>    t2 = factory.createTreeFromJson(entryJson, resolver);
Result<TreeSet> d2 = ActionTreeFactory::parseDefinitionFromJson(entryJson, resolver);
```

- **Filesystem loading** is confined to the entry file's directory subtree:
  absolute references and escapes via `..` or symlinks are errors, and a missing
  file is a read error. A document's identity is its canonical
  (symlink-resolved) path, so two spellings of the same file count as one
  document.
- **Custom resolver**: the `id` it returns is the document identity used for
  diamond dedup, cycle detection, and duplicate-name checks.
- Every failure (unreadable reference, duplicate tree name, include cycle,
  invalid tree) comes back as an error Result, like the other creation APIs.

See the `examples/multi_file.cpp` example (`./build/actree_ex_multi_file`).

### Ticking

```cpp
Status s = tree.tickOnce();            // tick once
Status s = tree.tickWhileRunning();    // repeat until not RUNNING (short sleep between ticks)
tree.halt();                           // stop running nodes
```

- `tickOnce()` ticks the root once. If there is an async action it may return
  `RUNNING`; then calling `tickOnce()` again on the next cycle resumes it.
- `tickWhileRunning()` is a convenience that loops "until it finishes" for you.

Accessors: `tree.root()`, `tree.blackboard()`, `tree.nodes()`.

### Time (clock)

Time-based nodes read the tree's **tick time**, not the system clock directly:

```cpp
ManualClock clock;                     // starts at 0; set() / advance()
tree.setClock(&clock);                 // not owned; nullptr restores the default
clock.advance(std::chrono::milliseconds(100));
tree.tickOnce();                       // reads the clock once
std::chrono::nanoseconds t = tree.tickTime();  // also node.tickTime()
```

- The tree reads its clock **once per `tickOnce`** and adds only the
  non-negative difference since the previous reading to its tick time, which
  starts at 0 and never decreases. Every node in one tick sees the same value.
- The default clock is the steady clock, so timers run in real time. A
  `ManualClock` makes tests and simulations exact and instant; implement `Clock`
  (`now() noexcept`) to wrap another source, such as a ROS or simulator clock.
- A clock that steps back (a simulator reset) adds nothing, so running timers
  keep their progress; swapping clocks between ticks neither jumps nor rewinds
  the tick time. Calling `setClock` from within a tick is a `LogicError`.
- With your own loop or time source, call `tickOnce` yourself:
  `tickWhileRunning` sleeps in real time.
- To replay a run, record `tree.tickTime()` after each tick and feed the values
  back through a `ManualClock` into a freshly built tree.

See the `examples/clock.cpp` example (`./build/actree_ex_clock`).

### Observing and steering a running tree

Two optional hooks can be attached to a tree. Both are off by default.

```cpp
struct Logger : actree::TreeObserver {
  void onStatusChange(const actree::TreeNode& node, Status previous, Status next,
                      uint64_t tick_index) noexcept override { /* log it */ }
};
struct FailGrasp : actree::PreTickHook {
  std::optional<Status> onPreTick(const actree::TreeNode& node,
                                  uint64_t tick_index) noexcept override {
    return node.name() == "grasp" ? std::optional<Status>(Status::Failure)
                                  : std::nullopt;
  }
};

Logger logger;
FailGrasp hook;
tree.setObserver(&logger);     // not owned; nullptr removes it
tree.setPreTickHook(&hook);    // not owned; nullptr removes it
```

- **`TreeObserver`** - called whenever a node's status changes (including the
  reset caused by a halt). It must only observe; it must not change the tree.
  Use it for logging, visualization, and recording.
- **`PreTickHook`** - called right before each node is ticked. If it returns a
  status, that value becomes the result instead of the node's `tick()`; if it
  returns `std::nullopt`, the node is ticked as usual. The forced status must
  be one the node could return (`Idle`, or `RUNNING` for a Condition node, is
  an error). Use it for fault injection, test substitution, and pausing.
- The tree owns neither. Keep them alive while the tree can be ticked or
  halted, or detach them with `nullptr`. Neither may throw (`noexcept`).

See the `examples/instrumentation.cpp` example
(`./build/actree_ex_instrumentation`).

### Recording a run (monitor log)

`protocol::Producer` turns a tree's execution into the JSON messages of the
monitor protocol, and `protocol::JsonLinesWriter` writes them to a stream, one
per line (JSON Lines). The host ticks and halts through the producer instead of
the tree.

```cpp
std::ofstream log("run.jsonl");
actree::protocol::JsonLinesWriter writer(log);
actree::protocol::Producer producer(tree, writer);   // before the first tick

while (producer.tickOnce() == Status::Running) { /* ... */ }
producer.halt();     // back to Idle, recorded in the log
producer.endRun();
```

- The log starts with `hello` and holds a tree snapshot (`tree`), then the
  status changes of each tick (`tick`), the halts between ticks (`halt`), and
  the end of the run (`end`).
  Applying the changes to the snapshot in order rebuilds the node states at any
  point.
- The producer uses the tree's observer slot, so do not call
  `tree.setObserver` while it is attached. To receive the notifications
  yourself as well, use `producer.setObserver(&logger)`.
- The tree and the writer (and the writer's stream) must outlive the producer.

See the `examples/monitor_log.cpp` example (`./build/actree_ex_monitor_log`).

---

## 9. Not yet supported (later phases)

This is the P1 (core engine) scope, so the following are **not supported** yet.

- **Visualization** (P2: web browser monitor, live status streaming).
  Recording a run to a log already works (section 8, "Recording a run").
- **Remote editing and hot-reload** (P3)
- **Interactive debugger and static analysis** (the validation/debug tools
  phase)

The following are not planned (non-goals).

- **XML input** and BehaviorTree.CPP-compatible XML import (JSON only)
- **Scripting and pre/post-conditions** (`_skipIf`, `_failureIf`, etc.) and the
  `SKIPPED` status

See [`prd.md`](requirements/prd.en.md) for the full roadmap.
