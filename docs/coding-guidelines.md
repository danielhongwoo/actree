# Coding rules

## Baseline: C++ Core Guidelines

This project adopts the **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)**
as its baseline. The **project-specific rules/exceptions** below take
precedence; otherwise follow the Core Guidelines.

## Project-specific rules

### 1. Prefer return-based error handling over exceptions (highest priority)

Expected failures (malformed input, unknown node ID, port conversion failure,
etc.) are **returned as values rather than thrown**. The caller must be able to
handle them locally.

- An operation that can fail returns `Result<T>` (or `std::optional<T>`).
  - C++17 has no `std::expected`, so a lightweight `Result<T>` (a value or an
    error message/code) lives in the core.
- Control flow is already return-based: a node's `tick()` returns a `Status`.
- **The narrow case where exceptions are allowed**: a programming contract
  violation (precondition violation, an invariant that "must never happen").
  Prefer `assert`/contract-violation handling here, and use an exception only
  for genuinely unrecoverable situations. (Core Guidelines E.*: do not use
  exceptions for errors that can be handled locally.)

> Status: public fallible APIs are fully converted to `Result<T>`. Only
> contract-violation checks remain as exceptions/asserts. See below.

### 2. Partial noexcept rule (destructors/move/callbacks)

Exceptions are not banned outright (see the decision log). However, the three
places below are **explicitly declared `noexcept`**. This is a practical rule
for interacting with the standard library and for safety, not for certification.

- **Destructors**: `noexcept` (the default since C++11). Do not throw from a
  destructor; absorb cleanup failures via logging/ignore.
- **Move constructor / move assignment**: `noexcept` wherever possible. This is
  required for performance so that containers like `std::vector` move rather
  than fall back to copying on reallocation (Core Guidelines C.66).
- **Callback/hook boundaries**: callback types that the library invokes (node
  status-change callbacks, pre-tick hooks) are `noexcept` by contract. If an
  exception crosses that boundary mid-tick, the tree traversal state is
  corrupted, so a callback must report failure by value rather than throwing.

Not applicable / deferred: ordinary functions that use allocating STL types
(`std::any`, `std::vector`, `std::string`, `std::function`) can throw
`bad_alloc`, so they are not marked fully `noexcept`. A blanket policy that
treats OOM as fatal (terminate) is deferred per the decision log.

### 3. Other baseline principles (Core Guidelines summary)

- **RAII / clear ownership**: ownership is `unique_ptr`/value; non-owning
  references are raw pointers/references.
  - In this project a tree node is owned by `Tree` via `unique_ptr`, while
    control/decorator nodes point at their children with **non-owning raw
    pointers** (intended design). Lifetime is guaranteed by `Tree`.
- **const correctness**, pass/move by value where appropriate, avoid
  unnecessary allocations.
- Treat warnings as errors: build with `-Wall -Wextra`.

## Enforcement

- **clang-format**: unified formatting per the repo-root `.clang-format`.
- **clang-tidy**: `cppcoreguidelines-*`, `modernize-*`, `performance-*` checks
  enabled (`.clang-tidy`).
- **Compiler warnings**: `-Wall -Wextra` (set in CMake).

## Error handling status

Public APIs already converted to return-based (`Result<T>`):

- `parseJson()` (`actree/json.h`) -> `Result<JsonValue>`
- `ActionTreeFactory::parseDefinitionFromJson` -> `Result<NodeDef>`
- `ActionTreeFactory::createTreeFromJson` / `createTreeFromDefinition` ->
  `Result<Tree>` (unknown node ID, wrong child count, malformed JSON, etc.)

`Result<T>` is defined in `actree/result.h` (a lightweight stand-in for
`std::expected` since this is C++17). The internal recursive parser/builder uses
exceptions for control flow but catches them at the public boundary and converts
to a `Result` (no exception leaks to the caller).

Left as exceptions/asserts (contract violations, "must never happen"
invariants):

- `tick()` returning Idle in `executeTick`
- a child returning Idle in a control node
- duplicate registration in `registerNodeType`/`registerBuilder` (a programming
  error)
- a conversion failure in `convertFromString<T>` is already absorbed by
  `TreeNode::getInput<T>` as a `std::optional`

Whether to remove the internal exception paths as well is left as a separate
task.
