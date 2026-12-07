# C++ coding guidelines

*This is the English translation of the Korean original [cpp-coding-guidelines.md](cpp-coding-guidelines.md). On any divergence the Korean wins.*

## Language standard

Target **C++17**, and do not rely on features from a later standard (C++20/23).
Rationale: C++17 is widely available across toolchains and ecosystems (for
example ROS), so staying on it keeps this library easy to adopt in other
projects. Keep the core near dependency-free for the same reason: adopt an
external library only when it clears the dependency policy (see
[external-libraries.en.md](external-libraries.en.md)); the tests may pull in
GoogleTest.

## Style and rules

Two separate standards, split by concern:

- **Code style** - formatting, naming, and layout follow the
  **[Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html)**,
  enforced by clang-format (Google base). This covers casing (types and
  functions in `PascalCase`, variables in `snake_case`, members with a trailing
  `_`; trivial accessors may be named after the member), include ordering, and
  layout.
- **Rules (design/safety)** - follow the
  **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)**
  as the baseline. The project-specific rules below take precedence.

We adopt Google for *style only*. Google's non-style rules do not apply here;
most notably we do **not** adopt Google's ban on exceptions - exception policy
comes from the Core Guidelines and sections 1 and 3 below.

## Project-specific rules

### 1. Prefer return-based error handling over exceptions (highest priority)

Expected failures (malformed input, unknown node ID, port conversion failure,
etc.) are **returned as values rather than thrown**. The caller must be able to
handle them locally.

- An operation that can fail returns `Result<T>` (or `std::optional<T>`).
  - C++17 has no `std::expected`, so define a lightweight `Result<T>` (a value
    or an error message/code).
- **The narrow case where exceptions are allowed**: a programming contract
  violation (precondition violation, an invariant that "must never happen").
  Prefer `assert`/contract-violation handling here, and use an exception only
  for genuinely unrecoverable situations. (Core Guidelines E.*: do not use
  exceptions for errors that can be handled locally.)

### 2. Other baseline principles (Core Guidelines summary)

- **RAII / clear ownership**: ownership is `unique_ptr`/value; non-owning
  references are raw pointers/references.
  - In this project, own nodes in `Tree` via `unique_ptr`, and reference
    children from control/decorator nodes with **non-owning raw pointers**;
    `Tree` guarantees their lifetime.
- **const correctness**, pass/move by value where appropriate, avoid
  unnecessary allocations.
- Build warning-free: `-Wall -Wextra` (`/W4` on MSVC) is always on, and CI
  builds with `ACTREE_WERROR=ON` so warnings are errors there.

### 3. Restricted constructs (MISRA C++:2023-informed)

The baseline is the Core Guidelines (what the tooling enforces). The high-risk
constructs below additionally follow stricter rules informed by **MISRA
C++:2023** (which targets C++17 and consolidates AUTOSAR C++14), because the
target includes safety-relevant robotics where deterministic timing and bounded
resources matter. These rules are enforced mainly by design and code review; the
current free tooling does not check them.

#### 3.1 Dynamic allocation

General principle: do all dynamic allocation during initialization, and none
afterward. Once the system enters its steady-state (operational) phase, there is
no further heap allocation or deallocation. This keeps the operational phase
deterministic - no allocator latency spikes, no fragmentation accumulating over
time - which is the standard requirement for real-time and safety-relevant code.
Prefer RAII owners (`unique_ptr`); never use `malloc`/`free`.

In this library the dividing line is tree build versus ticking:

- **Build / initialization** (allocation allowed): parse the JSON, create the
  node instances, and size the blackboard. A JSON tree is a fixed structure, so
  its instance count is fixed once parsed (a node reused in several branches is
  several JSON entries, hence several instances), and all instances are created
  here.
- **Tick / halt / callback hot path** (no allocation): ticking an already-built
  tree must not allocate.

The one case that resists front-loading is a *fan-out*: a single node that
spawns a runtime-variable number of sub-behaviors (for example one Pick subtree
per detected object), where the count is unknown at build time. Handle it by
encapsulating the iteration inside a single node that reserves its capacity at
build time, so the hot path still does not allocate.

#### 3.2 Exceptions

Governed by section 1 (return values for expected failures) and 3.3 (`noexcept`
boundaries). Never use exceptions for normal control flow, and never let one
escape uncaught to a thread entry, the tick entry point, or a callback boundary.

Handle an exception by *where it comes from* - not everything is treated like
`std::bad_alloc`:

- **Expected failures** (bad input, unknown node ID, conversion failure): these
  are not exceptions at all - return them as a value (section 1).
- **Contract violations** (an invariant that must never happen: a `tick()`
  returning `Idle`, a duplicate registration, or misusing a throwing STL API
  such as the value form of `std::get` on a `std::variant`): a bug. Prevent it by design -
  check preconditions and prefer non-throwing APIs - and if one is still thrown,
  fail fast (`assert`/terminate). Do not catch it to keep running.
- **Untrusted external code** (a user node's `tick()`, a plugin): catch at the
  isolation boundary and convert to a defined outcome (`Status::Failure` plus a
  report), so one misbehaving node cannot crash the process; an external safety
  layer is the final backstop.
- **`std::bad_alloc` (OOM)**: unrecoverable - let it terminate (see 3.3). Do not
  catch it to thread an error back; recovery would itself need to allocate.

So `std::bad_alloc` and contract violations are allowed to terminate (the former
is unrecoverable, the latter are bugs); only exceptions from untrusted external
code are caught and converted.

Isolate untrusted code - catch and convert (this boundary is deliberately not
`noexcept`, which is why it can catch):

```cpp
Status runChild(TreeNode& child) {
  try {
    return child.tick();  // untrusted user code
  } catch (const std::exception& e) {
    reportFault(child, e.what());
    return Status::Failure;
  } catch (...) {
    reportFault(child, "unknown exception");
    return Status::Failure;
  }
}
```

Prevent contract violations instead of catching them - prefer the non-throwing
API, and assert on an invariant:

```cpp
// get_if returns nullptr when the variant holds another alternative; the
// value form std::get<int>(stored) would throw std::bad_variant_access.
if (const int* v = std::get_if<int>(&stored)) {
  use(*v);
}

// An invariant that must never happen: fail fast rather than throw-to-catch.
assert(result != Status::Idle && "tick() must not return Idle");
```

#### 3.3 noexcept

Exceptions are not banned outright; still, the three places below are
**explicitly declared `noexcept`**, for safe and correct interaction with the
standard library.

`noexcept` constrains the *failure class*, not the types used. It does not
forbid allocation; it means an escaping exception calls `std::terminate`. So a
`noexcept` function may freely use `std::vector`, `std::string`, etc.: you do
not catch `std::bad_alloc` and thread it back as a return value. OOM is treated
as unrecoverable (terminate) at these boundaries, which is the accepted
trade-off for keeping them exception-free. Only expected failures and logic
errors are reported by return value, and those are not thrown in the first
place.

Ordinary functions (none of the three cases below) are not marked fully
`noexcept`, precisely because allocating STL types (`std::any`, `std::vector`,
`std::string`, `std::function`) can throw `std::bad_alloc` and we do not want to
force terminate-on-OOM everywhere.

##### 3.3.1 Destructors

`noexcept` (the default since C++11). Do not throw from a destructor; absorb
cleanup failures via logging/ignore.

##### 3.3.2 Move constructor / move assignment

`noexcept` wherever possible. This is required for performance so that
containers like `std::vector` move rather than fall back to copying on
reallocation (Core Guidelines C.66).

##### 3.3.3 Callback/hook boundaries

Callback types the library invokes (node status-change callbacks, pre-tick
hooks, the clock read) are `noexcept` by contract. An exception crossing that
boundary mid-tick would corrupt the traversal state, so a callback must report
**expected failures and logic errors by return value, never by throwing**. (The
clock read has no failure channel: it must not fail.)

##### Examples

Allowed and required at a `noexcept` boundary:

```cpp
// Allowed: noexcept does not forbid allocation. A std::bad_alloc that escapes
// here calls std::terminate, which is the accepted trade-off at this boundary.
void onStatusChange(const TreeNode& node, Status prev, Status next) noexcept
{
  log_.push_back(node.name() + ": " + toString(prev) + " -> " + toString(next));
}

// The other two cases: a destructor is noexcept (the default; never throw from
// it), and declare move operations noexcept so containers move instead of copy.
~MyNode() = default;
MyNode(MyNode&&) noexcept = default;
MyNode& operator=(MyNode&&) noexcept = default;
```

Avoid:

```cpp
// Throwing an expected/logic error across a noexcept boundary: the exception
// escapes and calls std::terminate. Handle it locally or report it by return.
void onStatusChange(const TreeNode& node, Status, Status) noexcept
{
  if (node.name().empty())
    throw std::invalid_argument("empty name");   // -> std::terminate
}
```

#### 3.4 Recursion

Avoid unbounded recursion. Parsing/build may recurse but must enforce a maximum
tree depth (reject deeper trees with an error `Result`) so stack usage is
bounded. Tick-time traversal descends the tree and is bounded by that same depth
limit. (Stricter option, if needed: iterative traversal with an explicit,
pre-sized stack.) Rationale: a bounded stack with no stack-overflow risk.

#### 3.5 std::function

Why MISRA C++:2023 restricts it:

- it can heap-allocate for its target - a hidden, non-deterministic allocation
  that is hostile to real-time and to the no-allocation-after-init principle;
- type erasure hides the concrete callable, which defeats static analysis;
- invoking an empty one throws `std::bad_function_call` - an extra runtime error
  path.

In this library: use `std::function` only for one-time setup (for example
storing a user functor at node registration), where construction happens at
build time. Never construct one on the hot path, and prefer function pointers,
references, or templates where type erasure is not needed. The core node
interface dispatches through virtual calls, not `std::function`.

Legitimate use - construct it once at registration (build time); it is then
invoked per tick but never re-constructed:

```cpp
// Setup time: the lambda is stored as a std::function once, here.
factory.registerSimpleAction("IsBatteryOk", [](TreeNode& n) {
  return n.getInput<int>("level").value_or(0) >= 20 ? Status::Success
                                                    : Status::Failure;
});
```

Avoid - constructing a `std::function` on the hot path (it may heap-allocate on
every tick); call the target directly or capture it once:

```cpp
Status tick() override {
  // Avoid: a fresh std::function built every tick.
  std::function<bool(int)> ok = [t = threshold_](int v) { return v >= t; };
  return ok(level_) ? Status::Success : Status::Failure;
}
```

#### 3.6 std::any

Why MISRA C++:2023 restricts it:

- it typically heap-allocates for the stored object - a hidden, non-deterministic
  allocation;
- it relies on runtime type identification (RTTI / `type_info`), which adds
  runtime overhead and is often disabled in safety builds;
- dynamic typing defeats static type checking - a wrong-type access surfaces
  only at runtime (and the reference form of `any_cast` throws).

In this library: do not use `std::any`. Use statically typed storage instead -
the value types are known at compile time.

### 3.7 Other MISRA-informed rules

- **`[[nodiscard]]` on fallible returns**: mark `Result<T>` and any bool/status
  "check" return `[[nodiscard]]`, so a caller cannot silently ignore a failure.
  This is what makes return-based error handling (section 1) actually safe.
- **Casts**: no C-style casts, no `reinterpret_cast`, no `const_cast`. Use
  `static_cast` and the typed port conversions; prefer designs that need no cast.
- **Virtual-function hygiene**: never call a virtual function from a constructor
  or destructor (the derived override is not in effect there); keep `override`
  on every override and a `virtual` base destructor; follow the rule of 0 or 5
  for special members.
- **`switch` exhaustiveness**: a `switch` over an enum (`Status`, `NodeCategory`)
  handles every enumerator with no implicit fall-through; rely on `-Wswitch`.
- **Integers and sentinels**: use fixed-width types where size matters, avoid
  mixing signed and unsigned, and do not overload a count with a magic sentinel.
  Express the "`-1` means infinite / relative-to-child-count" convention
  (`num_cycles`, `num_attempts`, `success_count`) with a named constant or a
  small tagged type, not a bare `-1`.
- **Member initialization**: initialize every member (in-class default or the
  constructor initializer list); leave no member uninitialized.

## Enforcement

- **clang-format**: unified formatting per the repo-root `.clang-format`.
  `scripts/format_check.sh` checks it (`--fix` reformats in place); the
  pre-commit hook checks the C++ files being committed and CI checks them all.
  clang-format output differs between major versions, so CI pins the version;
  use the same major version locally.
- **clang-tidy**: see the clang-tidy policy below.
- **Compiler warnings**: `-Wall -Wextra` (`/W4` on MSVC, set in CMake);
  `ACTREE_WERROR=ON` in CI.
- **Section 3 (restricted constructs)**: enforced by design and code review; the
  current free tooling does not fully check MISRA C++:2023 (that would need a
  conforming commercial analyzer).

### clang-tidy policy

The library (`include/`, `src/`) is held to a **clean clang-tidy baseline** (zero
warnings), so clang-tidy can act as a per-change gate alongside coverage. The
enabled set is `cppcoreguidelines-* google-* modernize-* performance-*
readability-* bugprone-*`, minus checks that conflict with a deliberate project
rule or are noise against the house style. Disabled, with the reason:

- `modernize-use-nodiscard` - `[[nodiscard]]` is applied selectively (section
  3.7: on `Result<T>` and fallible returns), not on every accessor.
- `google-runtime-int` - `long` / `unsigned long` are intentional
  `BlackboardValue` alternatives (they match `convertFromString`).
- `cppcoreguidelines-pro-type-static-cast-downcast` - the no-RTTI posture uses a
  `static_cast` after a category check instead of `dynamic_cast` (section 3.7).
- `cppcoreguidelines-pro-bounds-*` and
  `cppcoreguidelines-non-private-member-variables-in-classes` - index access and
  protected base-class members are deliberate in the node hierarchy.
- `performance-enum-size`, `readability-implicit-bool-conversion`,
  `readability-redundant-member-init`, `modernize-return-braced-init-list` -
  noise or in tension with other house rules (e.g. "initialize every member").
- `bugprone-easily-swappable-parameters` - fires on any two adjacent
  same-type parameters, which recur in legitimate signatures (the
  `SourceResolver`'s `(ref, from)`, a path-containment `(root, path)` check);
  too noisy for the value.

A handful of single, intentional sites keep the check active globally and are
waived locally with `NOLINT`: the `Result<T>` implicit constructor
(`explicit-constructor`), the process-wide uid counter
(`avoid-non-const-global-variables`), and the build-context reference members
(`avoid-const-or-ref-data-members`). Test translation units relax a few
test-only checks via `tests/.clang-tidy` (e.g. a top-level `using namespace`,
GoogleTest body complexity, `unchecked-optional-access`, which cannot see past
an `ASSERT_TRUE(has_value())`); the library keeps the full set.

CodeQL alerts are handled the same way: the rules stay enabled globally, and
only a site that was reviewed and found intentional is waived, with a comment
on its own line directly above the flagged line,
`// codeql[<rule-id>] <reason>` (e.g. `cpp/stack-address-escape` on the `Tree`
setters that store a non-owning pointer). The reason is mandatory; why the
code looks the way it does goes, briefly, in a normal comment above the
waiver line. The CodeQL
workflow filters the results carrying such a comment, and the code-quality
(non-security) results under `third_party/`, before upload
(`scripts/filter_sarif.py`).

`scripts/lint.sh` treats warnings as errors (`--warnings-as-errors='*'`), so
its exit status is the verdict. clang-tidy is not installed everywhere: locally
the script runs it only when present (and `scripts/lint_diff.sh` checks only
changed files), mirroring the coverage scripts; CI always lints the whole tree.

## Error-handling pattern

Structure fallible code so an exception never crosses a public API boundary: an
internal helper may use exceptions for control flow, but catch them at the
public boundary and return a `Result`. Reserve `assert`/exceptions for contract
violations (invariants that must never happen, such as a `tick()` that returns
`Idle`, or a duplicate node registration).
