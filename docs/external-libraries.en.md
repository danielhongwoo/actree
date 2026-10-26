# External libraries

*This is the English translation of the Korean original [external-libraries.md](external-libraries.md). On any divergence the Korean wins.*

> Nature: a reference / decision record, not a spec. Like the README it may
> reference anything and is outside the requirements/design/implementation
> layering. It records which third-party libraries actree depends on and why,
> and the evaluation behind each choice.

## Dependency policy

The core aims to stay **near dependency-free**. A third-party library is adopted
into the core only when it clears all of:

- **Simplicity**: small and easy to audit; no heavy template/macro machinery.
- **Exceptions**: does not rely on exceptions for normal operation (error codes
  or a no-throw mode), consistent with the return-based error posture.
- **Allocation**: no uncontrolled or per-element dynamic allocation; allocation
  must be bounded or front-loaded to build time (never on the tick path).
- **License**: permissive (MIT / BSD / public-domain-like).

Test-only dependencies (GoogleTest) are not subject to this policy; they never
enter the shipped library.

## Current dependencies

| Library | Scope | Purpose | License | Status |
|---|---|---|---|---|
| yyjson 0.10.0 | core | parse the tree-definition JSON | MIT | in use (vendored in `third_party/yyjson`) |
| GoogleTest | tests only | unit testing (FetchContent) | BSD-3 | in use |

## JSON parser evaluation

The tree-definition format is JSON (see `spec/tree-format.md`). Parsing happens
only at tree build (`createTreeFromJson`), never on the tick path, so build-time
allocation is acceptable; the constraints that bite are **no exceptions**,
**controlled allocation**, and **simplicity**. At the time of the evaluation a
hand-rolled parser (`src/json.cpp`) was the starting point, and the evaluation
was about replacing it with a small, well-tested library (see Decision below
for the outcome).

| Library | Lang / model | Exceptions | Allocation | Serialize | Size | Fit |
|---|---|---|---|---|---|---|
| jsmn | C / tokens | none (error codes) | zero (caller token buffer) | no | ~470 lines, 1 header | best minimalist; needs token-walking glue; parse-only |
| yyjson | C / DOM (+mutable) | none (error codes) | C runtime by default; optional fixed pool | yes | 1 .c + 1 .h | best balance: robust + serialize + poolable |
| RapidJSON (SAX) | C++ / SAX (+DOM) | none (configurable ASSERT) | pool allocator (bounded) | yes (Writer) | many headers, large | robust but the heaviest; macro/template heavy |
| PicoJSON | C++ / DOM | none (error string) | std containers (uncontrolled) | yes | 1 header, small | simple but weak allocation control |
| sheredom/json.h | C / DOM | none | single malloc block | no | 1 header, small | simple; parse-only |

Rejected (violate the policy):

- **nlohmann/json**: exceptions by default and heavy per-node allocation
  (`std::map`/`std::string`), ~24k-line header. The exact profile to avoid.
- **simdjson**: fast but SIMD runtime dispatch, a padded input buffer, and a
  larger binary; parse-only. Overkill for small behavior-tree JSON.
- **Glaze**: requires C++20+, while the core is C++17.

### Recommendation

- **Best balance: yyjson** - no exceptions (C error codes), single-file, and it
  also serializes (reusable for the planned web transport in P2/P3). It allocates
  with the C runtime by default; because parsing happens only at tree build (not
  on the tick path), that is policy-compliant as-is. If parse-time determinism is
  ever required, yyjson can run on a **fixed memory pool**
  (`yyjson_alc_pool_init` sized from `yyjson_read_max_memory_usage`) without a
  library change - we do not do this today.
- **Most minimal: jsmn** - zero-allocation, no exceptions, tiny; the closest to
  the predictable-memory posture, at the cost of writing the token -> `NodeDef`
  glue and having no serialization.
- **RapidJSON (SAX)** is a fine robust option (no-throw mode + pool allocator +
  serialization) but is the heaviest to vendor and audit.

### Decision

**Chosen: yyjson (MIT).** Best balance of robustness, no-exceptions, build-time-
only allocation (poolable if determinism is later needed), and serialization for
the planned web transport. Vendored as a
single `.c`/`.h` pair under `third_party/yyjson` (compiled into the `actree`
library; the header is a private include, not part of the public API). The
hand-rolled `src/json.cpp` and `include/actree/json.h` were removed. The public
API (`createTreeFromJson -> Result<Tree>`) is unchanged: parse errors still come
back as an error `Result`, never as a thrown exception.
