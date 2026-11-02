# spec: protocol (runner <-> editor) [contract]

*This is the English translation of the Korean original [protocol.md](protocol.md). On any divergence the Korean wins.*

<!-- status: written (v1: monitoring stream + log format; control commands reserved) -->

## Purpose

This is the **message and log format contract** between the execution host
(runner) and the web editor/monitor (editor). Thanks to this contract, the two
components can evolve independently. v1 of this document normatively defines
the **observation direction** (producer -> consumer): a live monitoring stream
and a log format for timeline replay, both made of the same messages. For the
control direction (consumer -> producer) it defines only the request/response
envelope and one observation-only command (`resync`); commands that affect the
tree are left open.

## Scope and non-goals

- **Scope**: message encoding and value ranges, the lifetime and ordering rules
  of streams and runs, the tree snapshot (`tree`), per-tick status changes
  (`tick`), halts outside a tick (`halt`), the end of a run (`end`), the
  invariants a producer must keep and the consumer's state reconstruction and
  violation handling rules, the bindings for the two transports (live
  connection, log file), versioning and compatibility, and the observation-only
  request/response envelope and `resync`.
- **Non-goals (v1)**: control commands that affect the tree (hot reload,
  pause/step/breakpoints, fault injection - see Open questions), transmission
  of blackboard values, deterministic replay (forcing the recorded results of
  Leaf nodes to reproduce the same decisions -
  [../design-backlog.en.md](../design-backlog.en.md) item 8), transport-layer
  details (endpoints, TLS, authentication, multi-consumer management -
  [runner.en.md](runner.en.md)), UI behavior (= [editor.en.md](editor.en.md)),
  execution logic (= [runner.en.md](runner.en.md), [core.en.md](core.en.md)).

## Core concepts

- **Producer and consumer.** A producer is a **role**: it sits on the path that
  drives one tree instance and emits the messages of this document. It may be
  a standalone runner process or a component inside a host process (for
  example, a ROS node). A consumer is the side that receives and interprets the
  messages (a live monitor, a replayer, the editor's attach mode). Several
  consumers may attach to one producer.
- **Precondition.** This document applies when the host performs every root
  tick and halt on that tree instance by calling `Tree::tickOnce()` /
  `Tree::halt()` **through the producer**. Changes made by `tickWhileRunning`
  (which does not expose per-iteration results) or by a direct
  `executeTick()` / `halt()` on the root or on an individual node are not
  expressed by the messages of this document. This precondition is the host's
  obligation and cannot be verified from the stream alone.
- **Message.** A single JSON object. Every message has a string field `type`,
  whose value is the kind of the message.
- **Stream.** The ordered sequence of messages a producer sends to one
  consumer. It starts with `hello`. There are two transports: a **live
  connection** (one connection = one stream) and a **log file** (one file = one
  stream). The messages and ordering rules are identical in both transports.
  Therefore a replayer reads a log file exactly like a live connection, and the
  live monitor and the replay view share the same interpretation rules
  ("Consumer state reconstruction").
- **Run.** The observation span of one tree instance that starts with a `tree`
  message and ends with an `end` message (or the start of a new run, or the end
  of the stream). Normally the whole lifetime of a tree instance is one run. A
  hot reload (the "BT restart" approach, see
  [../decisions.en.md](../decisions.en.md)) ends the previous run and starts a
  new run on a new instance. Some runs continue observing the same instance
  after a run that ended with an exception (see `end`). The run number `run`
  starts at 1 within a producer process and increases by 1 for each new run.
- **Node index.** An integer assigned from 0 in the pre-order traversal of the
  fully expanded node graph when the tree is built (root = 0). Trees with the
  same expanded graph have the same index assignment in any process, so this
  document refers to nodes by index, not by the process-local identifier
  (`uid`). The definition is in [core.en.md](core.en.md) "Node model".
- **Tick index and tick time.** The concepts of [core.en.md](core.en.md) are
  used as they are. The tick index is a counter that is 0 when the tree
  instance is built and increases by 1 when each root tick (`tickOnce`) starts
  (the first tick is 1; a tick that ended with an exception is also counted);
  a status change that happens outside a root tick is reported with the last
  tick index. Tick time is a non-decreasing time axis (nanoseconds, 0 at build)
  accumulated from one clock reading per tick. Both start at 0 per tree
  instance, so the run of a new instance starts at 0, and a run that continues
  observing the same instance carries those values on.
- **Status change (change).** An item in 1:1 correspondence with one
  notification - a node, its previous status, its new status - that
  [core.en.md](core.en.md) "Status-change observation" delivers to the
  observer. The messages of this document carry these notifications grouped per
  tick (or per halt).

## Normative behavior

### Encoding

- A message MUST be exactly one JSON object encoded in UTF-8. JSON text whose
  top level is not an object, invalid UTF-8, and duplicate keys within the same
  object are violations.
- Every message MUST have the string field `type`. Each field in the tables
  below MUST have the JSON type given; a different type is a violation.
- Integer fields MUST be serialized as JSON integers without a fractional part
  or exponent notation. Value ranges: `time_ns` MUST be from `0` to
  `2^63 - 1` inclusive (the range of the core's tick time representation; it
  stays at the maximum when it saturates); `protocol`, `run`, `tick`, node
  indices, the two integers of `wall`, and an integer request `id` MUST be from
  `0` to `2^53 - 1` inclusive (the range exactly representable in double
  precision floating point). `run` is at least `1`. As an exception, a format
  or range error in `wall` causes only that field to be ignored ("Wall-clock time").
  (Informative: when `time_ns` exceeds `2^53` - after about 104 days of tick
  time - a consumer that represents numbers only in double precision suffers a
  rounding error proportional to the magnitude of the value (about 1
  microsecond near `2^63`). Rounding is monotonic, so the non-decreasing order
  is preserved. No rule in this document depends on that precision; a consumer
  that needs the exact value uses a parser that preserves 64-bit integers.)
- A status value MUST be one of `"Idle"`, `"Running"`, `"Success"`,
  `"Failure"`, and a category value MUST be one of `"Leaf"`, `"Control"`,
  `"Decorator"`. These two sets are closed within `protocol` 1 (a change that
  adds a value is an incompatible change).
- String fields (node names, registration IDs, port values, messages) follow
  the JSON string escaping rules, and the serialization of one message MUST NOT
  contain a newline character. Standard JSON serialization escapes a newline
  inside a string as `\n`, so it satisfies this condition naturally. This
  guarantees line-by-line separation in log files.

### Messages (producer -> consumer)

#### `hello`

The first message of a stream.

```json
{"type": "hello", "protocol": 1, "producer": "example-runner 1.0",
 "session": "2026-11-03T09:00:00Z#4121"}
```

| Field | Required | Type | Description |
|---|---|---|---|
| `protocol` | yes | integer | Protocol version. The value this document defines is `1` |
| `producer` | no | string | Producer identification string (informational; the format is not specified; the example value is a placeholder) |
| `session` | SHOULD in a log file | string | An opaque string identifying the lifetime of the producer process. It is the same in all streams made by the same producer process and differs after a restart. It is used to tell which startup a `run` number belongs to and to link rotated files ("Transport bindings") |

#### `tree`

A snapshot that starts a run or re-synchronizes a consumer's state (resync). It
carries the structure of the tree and the status of every node at the time of
the snapshot.

```json
{"type": "tree", "run": 1, "tick": 0, "time_ns": 0,
 "wall": {"sec": 1793523601, "nsec": 250000000},
 "nodes": [
   {"index": 0, "parent": null, "type": "Sequence", "name": "Main",
    "category": "Control", "status": "Idle"},
   {"index": 1, "parent": 0, "type": "SaySomething", "name": "SaySomething",
    "category": "Leaf", "status": "Idle", "ports": {"message": "hi"}},
   {"index": 2, "parent": 0, "type": "SubTree", "name": "Grasp",
    "category": "Decorator", "status": "Idle"},
   {"index": 3, "parent": 2, "type": "Approach", "name": "Approach",
    "category": "Leaf", "status": "Idle", "ports": {"to": "{target}"}}
 ]}
```

| Field | Required | Type | Description |
|---|---|---|---|
| `run` | yes | integer | Run number |
| `tick` | yes | integer | Tick index at the time of the snapshot |
| `time_ns` | yes | integer | Tick time at the time of the snapshot |
| `continues` | yes in a run that continues observing | integer | Number of the previous run that observed the same tree instance. Absent in the run of a newly built instance |
| `wall` | no | object | Wall-clock time at which the snapshot was made (see "Wall-clock time") |
| `nodes` | yes | array | Node array, in node index order (pre-order) |

- Every `tree` of the run of a newly built instance (a **new run**) has no
  `continues`, and every `tree` of a run that continues observing the same
  instance (a **continuing run**) - start, resync, late join, rotation - MUST
  have `continues` = `run - 1` (any other value is a violation). The `tree`
  that starts a new run has `tick` 0 and `time_ns` 0, and the `tree` that
  starts a continuing run carries the instance's current `tick` and `time_ns`.
  In a form verifiable from the stream alone: when the current run of the
  ordering baseline is N, the first `tree` that arrives with `run` N + 1
  (whether or not it is accepted), if it has no `continues`, MUST have `tick`
  0 and `time_ns` 0. This check does not apply to the first `tree` of a stream
  (late join, rotation). A consumer can join two runs onto one time axis by
  `continues`.

Each element of `nodes` (this element is not a message, so `type` means
something different):

| Field | Required | Type | Description |
|---|---|---|---|
| `index` | yes | integer | Node index. MUST equal the position in the array |
| `parent` | yes | integer or `null` | Node index of the parent. Only the root is `null` |
| `type` | yes | string | Registration ID (a built-in ID including `SubTree`, or a user registration ID) |
| `name` | yes | string | Instance name (not empty) |
| `category` | yes | string | `"Leaf"` / `"Control"` / `"Decorator"` |
| `status` | yes | string | Status at the time of the snapshot |
| `ports` | no | object | Name -> value of **all** ports set on the node. A value is the string exactly as the core keeps it (a blackboard reference keeps the `{key}` notation; a number/boolean literal of the definition document is also carried as the stored string), and a non-string JSON value MUST NOT appear. It MAY be omitted or carried as an empty object when there are no ports. A `SubTree` node has an empty port map, so it MUST omit `ports` or carry an empty object (in v1 the boundary remapping is not carried) |

Structure rules (the producer MUST keep them; the consumer handles violations
as in "Violations"):

- `nodes` is not empty, only `nodes[0].parent` is `null`, and every other
  element satisfies `parent < index`.
- The array is a valid pre-order: the `parent` of element `i` (`i >= 1`) is
  `i - 1` or an ancestor of `i - 1`. Therefore a parent's index is always
  smaller than its children's, and for siblings ascending index order is the
  child order. A consumer reconstructs each node's child list from `parent`
  alone.
- The number of children fits the category: `Leaf` 0, `Decorator` exactly 1,
  `Control` 1 or more.
- A `SubTree` node appears as an ordinary node of the Decorator category, and
  the root of the expanded body is its only child (index + 1). The referenced
  tree name and the boundary remapping of a `SubTree` are not carried in v1
  (see Open questions).

Snapshot rules:

- A snapshot MUST be the state at a point between root ticks (not a state in
  the middle of `tickOnce`). The core specifies that node status is read only
  on the tree thread ([core.en.md](core.en.md) "Time", tree thread rule), so a
  producer MUST NOT read the tree's status concurrently with a running
  `tickOnce` / `halt()`. (Informative: a producer can build the snapshot from a
  state copy it maintains from the observer notifications it received. Then it
  can build it on any thread without disturbing the tick. The structure
  information is immutable after build, so it may be read on any thread.)
- Sending a `tree` again with the same `run` value is a **resync**. A producer
  MUST send a resync only in response to a consumer's `resync` request, or
  after dropping messages for that consumer (so a `tree` with the same `run` in
  the middle of a run means one of the two). A resync snapshot MUST be of a
  state after reflecting all messages of that run already sent to that
  consumer, and its `tick` MUST be greater than or equal to the `tick` value of
  the last `tick`/`tree` of that run sent to that consumer. The structure does
  not change within a run, so in the `nodes` of a resync `tree` all fields
  except `status`, and `continues`, MUST be equal to those of the first
  accepted `tree` of that run (a difference is a Reject-class violation). The
  consumer MUST replace the structure and status of that run that it holds
  wholesale with this snapshot.

#### `tick`

The result of one normally returned root tick (`tickOnce`). It carries all
status changes observed during that tick, in observed order.

```json
{"type": "tick", "run": 1, "tick": 17, "time_ns": 1700000000,
 "result": "Running",
 "changes": [[1, "Idle", "Running"], [0, "Idle", "Running"]]}
```

| Field | Required | Type | Description |
|---|---|---|---|
| `run` | yes | integer | The run this tick belongs to |
| `tick` | yes | integer | Tick index |
| `time_ns` | yes | integer | Tick time of this tick |
| `wall` | no | object | Wall-clock time (see "Wall-clock time") |
| `result` | yes | string | Status the root returned in this tick: `"Running"` / `"Success"` / `"Failure"`. `"Idle"` is a violation |
| `changes` | yes | array | Array of status changes. An empty array when there are no changes |

Each item of `changes` is an array `[node index, previous status, new status,
...]` with 3 or more elements. The meaning of the first three elements is
fixed, and elements may be appended after them within the same `protocol`
number, so a consumer MUST ignore elements **from the fourth on** (position 3
or more, counting from 0). An item with fewer than 3 elements, an out-of-range
node index, or an item whose previous and new status are equal (the core does
not notify an unchanged status) is a violation.

- A producer MUST make one `tick` message for **every** normally returned root
  tick of a run. This includes ticks without changes - because it is the only
  means of delivering that tick's tick time. (For allowed omissions on a live
  connection, see "Ordering and delivery".) A root tick that ended with an
  exception is expressed by `end` (below).
- The items of `changes` MUST correspond 1:1, in the same order, to the
  notifications the core delivered to the status observer during that
  `tickOnce`. A result forced by a pre-tick hook is also notified by the core
  as an ordinary status change, so it appears the same way. A node may appear
  several times within one tick (a re-tick of a reactive Control node, a
  `Repeat` that iterates a synchronous child). The number of items of a tick is
  proportional to that tick's number of notifications, not to the number of
  nodes. If a producer collects the changes of one `tick` (or `halt`) into a
  finite buffer and it overflows, it is treated as a dropped message for that
  consumer (live, resync needed) and as "cannot continue writing" for a log
  ("Transport bindings").
- The `time_ns` of consecutive `tick` messages MAY be equal (when the clock
  stalls or goes backward, or a clock that is not yet valid). A consumer MUST
  NOT assume strict increase. The first `tick` of a new instance has `time_ns`
  0 (the core's first reading adds nothing).

#### `halt`

A status change caused by the host halting the tree (`Tree::halt()`) outside a
root tick. The core reports this change with the last tick index. Tick time
does not change, so it is not carried.

```json
{"type": "halt", "run": 1, "tick": 17,
 "changes": [[1, "Running", "Idle"], [0, "Running", "Idle"]]}
```

| Field | Required | Type | Description |
|---|---|---|---|
| `run` | yes | integer | Run |
| `tick` | yes | integer | MUST equal the `tick` value of the previous `tick`/`tree` sent in that run |
| `wall` | no | object | Wall-clock time (see "Wall-clock time") |
| `changes` | yes | array | Array of changes in the same format as `tick` |

- The changes produced by one normally returned `Tree::halt()` call MUST be
  carried in exactly one `halt` message, in observed order. For a call that
  produced no change (for example, a tree that is already `Idle`, or a
  `RunOnce` root that keeps its terminal status), the producer MAY send a
  `halt` with empty `changes` or omit it; a consumer accepts both. Several `halt`
  messages can arrive with the same tick index.
- (Informative) On the tree time axis, a `halt` is placed at the tick time of
  the last tick. Even if it actually happened several seconds later, tick time
  does not flow in between, so when the halt actually happened can be known
  only from `wall`.

#### `end`

The end of a run.

```json
{"type": "end", "run": 1, "tick": 42, "reason": "stopped"}
{"type": "end", "run": 2, "tick": 9, "time_ns": 900000000, "reason": "error",
 "message": "tick() returned Idle", "changes": [[3, "Idle", "Running"]]}
```

| Field | Required | Type | Description |
|---|---|---|---|
| `run` | yes | integer | The run that ends |
| `tick` | yes | integer | As the rules below state |
| `time_ns` | yes for `"error"` | integer | Tick time of the tick that ended with an exception (the clock is read before the root tick, so it has already advanced) |
| `wall` | no | object | Wall-clock time (see "Wall-clock time") |
| `reason` | yes | string | The reason it ended (below) |
| `message` | no | string | Human-readable description (recommended for `"error"`) |
| `changes` | no | array | Changes observed up to the exception during the tick that ended with an exception (same format as `tick`). If present, the consumer applies them by the same rules as `tick`/`halt` |

- `reason` is `"stopped"` (the host stopped the run: shutdown, hot reload,
  etc.) or `"error"` (the root tick threw an exception, for example on a
  contract violation). Values may be added to this set within the same
  `protocol` number, so a consumer MUST interpret an unknown `reason` only as
  "the run ended".
- `tick` rule (MUST): for `"stopped"` it equals the `tick` value of the
  previous `tick`/`tree` sent in that run to that consumer; for `"error"` it is
  that value + 1 (the index of the tick that ended with an exception) - if a
  message was dropped for that consumer it may be greater than that value + 1,
  and in that case `changes` MUST NOT be carried (the consumer's check, for
  either transport, is "`tick` >= previous + 1, and `changes` only when `tick`
  = previous + 1"; a log file producer does not drop, so it is always + 1); for
  an unknown `reason` it is greater than or equal to that value. `changes` is
  allowed only for `"error"`: if it comes on an `end` of `"stopped"` it is
  rejected, and if it comes on an `end` of an unknown `reason` it is applied.
- **Root tick that ended with an exception.** When a root tick throws an
  exception, the producer MUST NOT send a `tick` message for that tick, and
  MUST end that run by sending (enqueuing) an `end` with `reason: "error"`, to
  every stream that has already received the `tree` of that run, before any
  other message. A snapshot that reflects state from after the exception tick
  started MUST NOT be used anywhere (including queue replacement) as a `tree` of
  that run; therefore the `tick` of every `tree` of that run is less than the
  `tick` of the `"error"` `end`. The span from the start of the exception tick
  to that `end` is "no run in progress" for late join, `resync`, and a new log
  file: a stream that joins or starts in between receives neither the `tree`
  nor the `end` of that run and starts receiving from the `tree` of the next
  run, and a `resync` request whose processing time falls in that span is
  processed after the `end` (then `error` if no run is in progress, otherwise as
  in the table). If a log file is rotated in that span, the `end` is written to
  the old file before closing it. The changes observed up to the exception
  SHOULD be carried in the `changes` of the `end`. To a consumer that has a
  dropped message, an `end` without `changes` is sent with no resync (the
  `tick` rule above).
- (Informative) The core does not define the tree state after a root tick that
  ended with an exception. Whether the host keeps driving the same instance
  afterward (for example, re-entry after `halt()`) is the host's choice. The
  message rule for that case is "driving outside a run" in "Ordering and
  delivery".
- A producer SHOULD send `end` when a run ends normally. It SHOULD call
  `Tree::halt()` before a normal shutdown to return the nodes to `Idle` and
  leave that `halt`. If the producer process terminates abnormally, the stream
  may end without `end`, so a consumer MUST treat that case as the end of the
  run too. (Informative) The node statuses remaining after `end` or the end of
  the stream are "last known values" and do not mean the nodes are still
  running.

### Wall-clock time

- `time_ns` is the **tree time axis** of that tree instance (under a real-time
  clock it is close to the elapsed time since the instance started, under a
  simulation clock it is the simulator's elapsed time, and spans where the clock
  stalls or goes backward are not counted - [core.en.md](core.en.md) "Time").
  A consumer MUST NOT interpret `time_ns` as wall-clock time, nor add it to a
  reference time to display an absolute time. (This rule is a display rule and
  not a subject of conformance tests.)
- If a correspondence with wall-clock time is needed, a producer MAY carry the
  optional field `wall` in `tree`, `tick`, `halt`, and `end`: the value read
  from the real-time (UTC) system clock of the producer host at the moment the
  message was made, as an integer pair based on the Unix epoch,
  `{"sec": <seconds>, "nsec": <nanoseconds, 0 to 999999999 inclusive>}` (the
  two integers follow the range rules of "Encoding", so they are exact in
  double precision as well). It is informational: a consumer can use it to
  align with other records (for example, other logs of the robot), but MUST NOT
  judge the interval or order between ticks by `wall` (the wall clock can jump
  or go backward through adjustment). If `wall` is malformed, only that field
  is ignored.

### Ordering and delivery

- The first message of a stream MUST be `hello`. If a consumer does not support
  the `protocol` value of `hello`, it MUST NOT try to interpret the rest of
  that stream (a live connection is closed, a log is rejected). A `hello` that
  reappears in the middle of a stream is the start of a new stream (for
  example, when rotated log files are concatenated): the consumer MUST discard
  the state of the previous stream and interpret again from the beginning, and
  if it does not support that `protocol`, it stops interpreting there.
- The `tick`, `halt`, and `end` of a run MUST come only after a `tree` with the
  same `run` value. Within a stream, the `run` value of a `tree` MUST be equal
  to the previous run (resync) or the previous run + 1 (new run). The first
  `run` of a stream may not be 1 (late join, rotated file).
- A `tree` with a larger `run` ends the previous run even if there was no `end`
  before it. A producer SHOULD send `end` before that. A run has at most one
  `end` (MUST), and after the `end` of run N or after a `tree` with `run > N`,
  a message with `run = N` MUST NOT come.
- Within a run, the `tick` values of `tick` messages MUST strictly increase,
  the `tick` values of two consecutive `tick` messages with no `tree` between
  them MUST differ by exactly 1, and the first `tick` after a `tree` MUST be
  that `tree`'s `tick` + 1. `time_ns` MUST NOT decrease across the `tree`,
  `tick`, and `end` of a run.
- **Driving outside a run.** If, after an `end` and before the next `tree`, the
  host drives the same instance again (`tickOnce` or `halt()`), the producer
  MUST send, before that drive's messages (`tick`/`halt`), the `tree` of a
  continuing run (`run` + 1, `continues` = the previous run, the current state
  just before the drive). A drive that produces no message (a `halt()` without
  changes for which it was decided not to send an empty `halt`) does not start
  a new run. Therefore no drive that produces messages happens outside a run.
- **The producer does not delay ticks.** A producer MUST NOT delay the call or
  the return of `tickOnce` / `halt()` to wait for a consumer's reception or a
  log write. A per-consumer send queue MAY be finite.
- **Omissions on a live connection.** When a consumer cannot keep up, the
  producer MAY drop `tick`/`halt` messages not yet sent from that consumer's
  queue, and MAY close the connection. `hello`, `tree`, `end`, and request
  responses MUST NOT be dropped (the connection is closed instead). One
  exception: a producer MAY discard together a resync `tree` of the same run
  that is not yet sent and the `tick`/`halt` of the same run queued after it,
  and replace them with a newer resync `tree` (it MUST NOT replace across a run
  boundary or an `end`). The replacement `tree` is put in the place of the
  discarded `tree`, and `ack`/`error` are not discarded and keep their order.
  If anything was dropped, the producer MUST send a resync `tree` of the
  current state to that consumer before sending the next `tick`/`halt`/`end`
  (`"stopped"`) of that run. Exception: an `end` of `"error"` is sent with no
  resync and no `changes` ("Root tick that ended with an exception").
- **Late join.** A consumer that joins a live connection late receives `hello`,
  and if a run is in progress it MUST receive a `tree` carrying the current
  state of that run; after that it receives the following messages exactly like
  the other consumers. If there is no run in progress (before the first run,
  after an `end` and before the next run, or from the start of an exception
  tick to its `end`), it receives only `hello` and starts receiving from the
  `tree` of the next run. Past ticks are not sent back (that is the role of the
  log). A reconnection is a new stream: the consumer MUST discard the state of
  the previous connection.

### Consumer state reconstruction

A consumer maintains the current status of every node by the following rules.
These rules are common to the live monitor and the replayer.

- `tree`: replace the structure and status with the snapshot.
- `tick` / `halt` / an `end` with `changes`: apply `changes` in array order -
  for each item, set that node's status to the new status. Even if an item's
  previous status differs from the status the consumer holds for that node, the
  consumer MUST continue to apply the new status (so that all consumers reach
  the same state from the same input). That mismatch is (when the run is
  trusted) a producer violation ("Producer invariants"); a consumer of a live
  connection SHOULD request a `resync`.
- **Replay position.** The unit of a timeline position is the message order in
  the stream (an ignored or rejected message - `ack`/`error`, an unknown
  `type`, a violating message - also occupies a position but does not change
  state). The state right after position `p` (the `p`-th message of the stream)
  is the result of applying, in order, to the last **accepted** `tree` at or
  before `p` in the current run that the ordering baseline at `p` points to,
  the `changes` of the accepted `tick`/`halt`/`end` after that `tree` up to
  `p`; if that run has no accepted `tree`, it is "unknown" (untrusted is
  only a mark attached to that position - "Violations"). "Right after tick `i`"
  is the position of the `tick` message with `tick = i`, and a `halt` after it
  is a separate position. The state of a position before the first `tree`
  cannot be known from that log. (Informative) The time of an item is the
  `time_ns` of the `tick`/`end` that carried it, and for a `halt` item the
  `time_ns` of the previous `tick`/`tree`. Building intermediate keyframes to
  make scrubbing fast is the consumer's own business.

### Producer invariants

A producer MUST guarantee the following. The first two items can be verified
from the stream alone, so consumers check them (a violation is a defect of the
producer); the rest are subject to producer-side checks.

- When the `changes` that follow a `tree` are applied in order, the previous
  status of each item equals the status of that node just before the
  application.
- After all `changes` of a `tick` message are applied, the status of the root
  (index 0) equals the `result` of that message.
- The status of each node in a resync `tree` equals the state obtained by
  applying everything up to the previous message sent to that consumer (if no
  message was dropped for that consumer). A consumer cannot know whether a drop
  occurred, so it does not check this item; it is the subject of producer-side
  tests (driving the producer with known input and checking the output).
- The producer obligation of a log file ("The log has no gaps") is of the same
  kind: it is not a rejection condition for the consumer but a subject of
  producer-side checks. The consumer's checks are the same in both transports.

### Violations

A consumer MUST treat the following as protocol violations. There are two
classes of violation.

| Class | What it covers | Consumer handling (MUST) |
|---|---|---|
| **Reject** | All violations of the **format rules**. Format rules are the MUSTs of this document that can be judged from one message and the ordering baseline below alone (excluding "Producer invariants"): a missing required field, a field type mismatch, a fractional part or exponent notation in an integer, a value outside an integer range or an enumerated set (including `result: "Idle"`), JSON/UTF-8/duplicate key errors, non-object text, a newline inside the serialization, a malformed `changes` item (fewer than 3 elements, an out-of-range index, previous = new status), `changes` carried in an `end` of `"stopped"`, `changes` carried in an `"error"` `end` whose `tick` is greater than previous + 1, a violation of the structure rules of a `tree` (`index` mismatch, empty `name`, a non-string `ports` value, `ports` that is not empty on a `SubTree`), a violation of the `continues` rules, a structure mismatch between a resync `tree` and the first accepted `tree`, and a violation of the ordering rules (the order of `run`, a `tick`/`halt`/`end` without a `tree`, a message after `end`, the increase and difference-of-1 rules of `tick`, a decrease of `time_ns`, the `tick` value rules of `halt`/`end`). Exception: a format or range error in `wall` causes only that field to be ignored | Do not apply the whole message (do not change state). That run becomes **untrusted** (below) |
| **Record after applying** | The two "Producer invariants" that the consumer checks (previous status mismatch, root status and `result` mismatch) | Apply the message and record it as a violation. While the run is untrusted, it is a derived result and is not recorded |

- **Check state.** The state a consumer uses to judge the format rules is the
  **ordering baseline** (the current run, the last `tick` value of the current
  run, the last `time_ns`, and whether the current run has ended), the first
  accepted `tree` of the current run (structure, `continues`, node count), and
  "whether a `tree` has been seen in this stream". All are empty at the start
  of a stream (and at a `hello` in the middle of a stream).
- **Updating the ordering baseline.** The baseline is updated **whether or not
  the message is accepted**, independently per field. `tree`: if `run` is an
  integer in range and the baseline is empty or `run` equals the current run or
  the current run + 1, the current run is set to that value (when the current
  run changes, "ended" and the first accepted `tree` are cleared), and on top
  of that, if `tick` is an integer in range the last `tick` is set to it, and if
  `time_ns` is an integer in range the last `time_ns` is set to it - so a
  `tree` of the unended current run or of the next run is always a recovery
  point (the ordering check on a `tree` is only `run` and "ended").
  `tick`/`halt`/`end`: if `run` is the current run, the last `tick` is updated
  when `tick` is an integer in range, the last `time_ns` is updated when
  `time_ns` is an integer in range, and `end` records "ended". A field that is
  absent or out of range leaves only that entry as it is. A message of another
  run does not change the baseline. Since the baseline moves even on a rejected
  message, one wrong value causes at most one more ordering rejection for the
  very next message and does not cascade into rejecting what follows.
- **Ordering MUSTs the consumer does not check** (producer obligations): the
  `tick` of a resync `tree` >= the previous value, the non-decrease of the
  `time_ns` of a `tree`, and the no-gap rule of a log.
- **Untrusted.** If even one message of the current run is rejected, that run
  is untrusted until the next accepted `tree` (including a resync of the same
  run). The `tick`/`halt`/`end` accepted in the meantime are applied as usual,
  but invariant mismatches are not recorded. If what was rejected is the first
  `tree` of that run, there is no basis to apply to, so the `tick`/`halt`/`end`
  of that run are rejected (while the baseline is updated) until the next
  accepted `tree`. The state is always the result of applying **accepted**
  messages only; untrusted is a mark attached to the state and does not change
  the state. If the current run has no accepted `tree` yet, the state of that
  run is "unknown", and a consumer MUST NOT present the state of the previous
  run as the state of the current run.
- When both classes are present in one message, Reject takes precedence.
- Stream-level rejection: if the first message is not `hello`, or the log file
  starts with a BOM, or the `protocol` of `hello` is not supported, the whole
  stream is not interpreted.
- On a live connection, for either class a consumer SHOULD request a `resync`
  or close the connection.
- A message of an unknown `type`, and an unknown field at any depth, are not
  violations ("Versioning and compatibility").

### Transport bindings

- **Live connection.** The transport MUST preserve message boundaries and
  order. The default binding is WebSocket, and in both directions one
  WebSocket text message MUST carry exactly one protocol message (frame
  fragmentation in the transport layer does not affect message boundaries).
  Binary messages MUST NOT be used. Endpoints, TLS, authentication, and
  multi-consumer management are the responsibility of
  [runner.en.md](runner.en.md).
- **Log file.** JSON Lines: one message is one line, and a line MUST end with
  `\n`. A file MUST NOT start with a byte order mark (BOM), MUST start with
  `hello`, and may hold several runs one after another. The extension SHOULD be
  `.jsonl`. A consumer SHOULD tolerate a `\r` at the end of a line and MUST
  ignore empty lines. If the last byte of the file is not `\n`, the unfinished
  fragment after it is a truncated line (abnormal termination during
  recording), and a consumer MUST discard that fragment and accept the file. An
  empty file and a file with only `hello` are valid streams with no runs. A
  producer MUST NOT append to an existing file: it creates a new file per
  stream (so a truncated fragment and a new `hello` never join into one line).
- **The log has no gaps.** A log file producer MUST NOT drop messages: within
  one file the `tick` values of a run increase by 1 after the first `tree`, and
  the `tick` of a resync `tree` in a log (when a live stream was recorded) is
  equal to the `tick` of the previous `tick`/`tree`. A log is "a complete
  record after the first `tree`" - the `tick` of the first `tree` may not be 0
  (a file whose recording started in the middle of a run, a rotated file). If
  the producer cannot continue writing (disk full, write error, exceeding a
  finite buffer), it MUST stop writing to that file, and a consumer treats that
  file as a stream that ended without `end`. A new file started after that is a
  new stream (`hello`, then if a run is in progress a `tree` of the current
  state); there may be unrecorded ticks between a file that ended by a write
  failure and the next file. Rotation is done the same way but connects without
  gaps: each file starts with `hello` and (if a run is in progress) a `tree`,
  and the first `tree` of a file that starts by rotation MUST have the same
  `tick` and `time_ns` as the last `tick`/`tree` of the previous file. If the
  `hello` of the two files has the same `session` (if absent they are not
  linked), the `run` of the first `tree` of the later file equals the current
  run of the final ordering baseline of the earlier file, that run has not ended
  (if it has ended they are not linked), and that equality (compared with the
  `tick`/`time_ns` of the final baseline of the earlier file) holds, then the
  later file is a file that continues that run without gaps (a consumer MAY
  join the two files into one timeline); if the `session` and `run` are the
  same but the equality does not hold, there is a gap in between (a restart
  after a write failure; if only a `halt` was lost in between, the equality
  holds and the lost `halt` is not visible, but the status is carried by the
  new `tree`, so it is correct).
- A live stream written to a file as it is, is a valid log if there was no
  omission while recording. Resync `tree` and `ack`/`error` inside it are
  allowed, and a replayer MUST ignore `ack`/`error`. A log recorder SHOULD NOT
  record response messages.

### Versioning and compatibility

- A consumer MUST ignore unknown fields at any depth. A consumer MUST ignore
  messages of an unknown `type`. A producer MUST ignore unknown fields of a
  request.
- Within the same `protocol` number, a producer MAY add fields and message
  kinds. It MUST NOT remove a field of this document or change its meaning,
  MUST NOT add values to the closed enumerated sets (status, category), MUST
  NOT change the node index assignment rule, and a message kind or field added
  within the same `protocol` number MUST NOT change the result of "Consumer
  state reconstruction" (because the state of a v1 consumer that ignores it
  would go wrong). Any other incompatible change MUST raise the `protocol`
  value.

### Requests (consumer -> producer)

Meaningful only on a live connection. A log file has no requests.

- **Observation only.** Every request in v1 is observation-only. While
  handling a request, a producer MUST NOT tick or halt the tree or change the
  clock, the blackboard, or the instrumentation taps, and a consumer's
  connection and request handling MUST NOT affect the tick results or tick
  timing of the tree (see "The producer does not delay ticks"). Commands that
  affect the tree are not defined until they are defined together with a
  control authority model.
- A request is a JSON object with a string `type` and a request identifier
  `id`. `id` is a string or an integer (from `0` to `2^53 - 1` inclusive) and
  is chosen by the consumer. A consumer MUST NOT reuse an `id` for which it has
  not yet received a response; a producer MAY respond with `error` to a request
  with a reused `id`.
- A producer MUST send exactly one response, `ack` or `error`, to every
  request, and the response echoes the request's `id` with its type and value
  unchanged. Requests MUST be processed in arrival order and the responses MUST
  be sent in that order. Stream messages produced as the effect of a request
  (for example, `tree`) MUST be sent **before** its response - so that when the
  response arrives, the effect is already reflected in the stream. The response
  and its effect messages MUST be sent only to the requesting connection.
- To a request whose `id` cannot be identified (not JSON, not an object, or
  `id` missing or malformed), the producer MUST respond with an `error` whose
  `id` is `null` or close the connection. To a request of an unknown `type`, it
  MUST respond with `error`.
- A producer MAY coalesce the pending `resync` requests of the same consumer
  into one (each request is still responded to), and MAY put an upper bound on
  the number of pending requests and respond with `error` to the requests that
  overflow.

```json
{"type": "resync", "id": 7}
{"type": "tree", "run": 1, "tick": 17, "time_ns": 1700000000, "nodes": ["..."]}
{"type": "ack", "id": 7}
{"type": "error", "id": 8, "message": "unknown request type"}
```

| Request | Effect |
|---|---|
| `resync` | The producer MUST send a `tree` carrying the current state of the current run and then `ack`. If there is no run in progress, it MUST respond with `error` |

Responses:

| Field | Required | Type | Description |
|---|---|---|---|
| `type` | yes | string | `"ack"` or `"error"` |
| `id` | yes | same type as the request's `id`, or `null` | The request's `id` (`null` if it could not be identified) |
| `message` | recommended for `error` | string | Human-readable reason for the failure |

(Informative) A `tree` is idempotent, so a consumer does not need to
distinguish whether a `tree` received between a request and its response is the
effect of its own request or a resync after an omission.

## Interface

This document itself is the interface. Summary:

| Message | Direction | Role |
|---|---|---|
| `hello` | producer -> consumer | Start of stream, protocol version |
| `tree` | producer -> consumer | Run start or resync snapshot |
| `tick` | producer -> consumer | One normally returned root tick: tick time, root result, status changes |
| `halt` | producer -> consumer | Status changes caused by a halt outside a tick |
| `end` | producer -> consumer | End of a run (including a tick that ended with an exception) |
| `ack` / `error` | producer -> consumer | Response to a request |
| `resync` | consumer -> producer | Request for a `tree` of the current state (observation-only) |

Everything a producer needs from the core is in [core.en.md](core.en.md): the
status-change observer (the change items; the index of the node a notification
points to is read), the tick index (`Tree::tickIndex()` and its rules) and tick
time (the `tick`, `tree`, `end` messages), the node index and child traversal
(the structure of the `tree` snapshot), the registration ID / instance name /
category / port settings (the node elements), and the tree thread rule (the
snapshot time). Since the producer drives root ticks through itself, it knows
the tick boundaries and the root result. The core's observer is one per tree,
so if the host wants to use its own observer too, the producer must forward
(fan out) the notifications.

## Open questions

- **Concrete schemas of the control commands that affect the tree**: hot reload
  (pass a new tree JSON -> a new run), debugging (pause/resume/step/
  breakpoints), fault injection (target node index + trigger + forced result).
  The staged design of the debugger is
  [../design-backlog.en.md](../design-backlog.en.md) item 1. Control
  authority/authentication and control rights among multiple consumers are
  decided together with [runner.en.md](runner.en.md).
- **A `Tree::halt()` that throws an exception** (when the user's `onHalted`
  throws): the core does not define the tree state afterward, so whether to
  send the partial changes as a `halt` or to end the run with `end`
  (`"error"`) first needs a core rule.
- **Version negotiation on a live connection**: there is no means for a
  consumer to announce the `protocol` it supports, so when a producer raises the
  version, an old consumer has no choice but to disconnect.
- **The raw reading of the clock source**: under a simulation clock, alignment
  must be with simulator time (for example, ROS time), not the wall clock. An
  optional field that carries the clock's raw reading per tick is a candidate
  (can be added within the same `protocol`).
- **Blackboard**: snapshots of values and a change stream. The blackboard can
  neither enumerate keys nor announce changes, so a core extension comes first -
  [../design-backlog.en.md](../design-backlog.en.md) item 6 (entry stamps),
  item 8 (write tap).
- **Passive recorder**: when the host drives the tree directly without going
  through a producer (including `tickWhileRunning`), seeing ticks without
  changes and their tick time needs a tick-boundary notification from the core -
  [../design-backlog.en.md](../design-backlog.en.md) item 8.
- Whether to carry the **referenced tree name and boundary remapping of a
  `SubTree`** in the snapshot (needed for the editor to fold a subtree or jump
  to its definition and to draw data flow; the core would have to expose this
  information). The canonical string form of a number literal among port values
  must be decided by [tree-format.en.md](tree-format.en.md).
- Additional messages needed for **deterministic replay** (the forced results of
  Leaf nodes, blackboard writes) -
  [../design-backlog.en.md](../design-backlog.en.md) item 8.
- **Log operations**: file naming, retention and rotation period, compression.
  For scale: recording at 100 Hz for a day is about 8.6 million lines, and even
  if a `tick` line without changes is about 80 bytes, that is several hundred MB
  per day.
- Message size for **high-frequency/large trees**: a rule for batching `tick`
  messages without changes, an upper bound on the number of `changes` per tick
  (a `Repeat` wrapping a synchronous child produces items every cycle), and a
  binary encoding will be handled in a next version once the need is confirmed.
