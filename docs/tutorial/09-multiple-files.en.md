# Chapter 9 - Splitting a tree across files

*This is the English translation of the Korean original [09-multiple-files.md](09-multiple-files.md). On any divergence the Korean wins.*

Goal: keep reusable trees in library files, load a tree from disk, and supply
documents from somewhere other than the filesystem.

## Why split

As a project grows, one JSON document becomes hard to manage, and teams want to
share common trees ("navigate to a place", "pick up an item") between missions.
actree lets a document **include** other documents. The named trees of every
included document become available to `SubTree` as if they were written in the
same file.

## The files

Create this layout in a working directory of your own (outside the actree
repository, which has its own `trees/` directory):

```
trees/
|-- mission.json
`-- lib/
    |-- navigation.json
    `-- arm.json
```

`trees/lib/navigation.json` - a library document. It has only named trees and
no `root`:

```json
{
  "trees": {
    "GoTo": { "type": "Say", "ports": { "message": "{place}" } }
  }
}
```

`trees/lib/arm.json` - another library, which itself uses `GoTo`:

```json
{
  "include": ["navigation.json"],
  "trees": {
    "PickUp": {
      "type": "Sequence",
      "children": [
        { "type": "SubTree", "id": "GoTo", "remap": { "place": "{item}" } },
        { "type": "Say", "ports": { "message": "grab" } }
      ]
    }
  }
}
```

`trees/mission.json` - the **entry document**, the one you load. It includes
both libraries and must name its `root`:

```json
{
  "include": ["lib/navigation.json", "lib/arm.json"],
  "root": "Mission",
  "trees": {
    "Mission": {
      "type": "Sequence",
      "children": [
        { "type": "SubTree", "id": "GoTo", "remap": { "place": "kitchen" } },
        { "type": "SubTree", "id": "PickUp", "remap": { "item": "cup" } },
        { "type": "SubTree", "id": "GoTo", "remap": { "place": "table" } }
      ]
    }
  }
}
```

An include path is **relative to the file that contains it**: `mission.json`
says `lib/navigation.json`, while `arm.json` (already in `lib/`) says just
`navigation.json`.

## The program

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main(int argc, char** argv) {
  const std::string path = argc > 1 ? argv[1] : "trees/mission.json";

  ActionTreeFactory factory;
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  Result<Tree> built = factory.createTreeFromFile(path);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Status result = built.value().tickOnce();
  std::cout << "result: " << toString(result) << "\n";
  return 0;
}
```

Output:

```
  [Say] kitchen
  [Say] cup
  [Say] grab
  [Say] table
result: SUCCESS
```

`createTreeFromFile` reads the entry file, follows every `include`, merges all
named trees, and builds the tree selected by `root`.

## The rules

- **One namespace.** All named trees from all reachable documents share one flat
  set of names. There are no prefixes such as `lib::GoTo`.
- **Included more than once is fine.** `navigation.json` is reached twice here
  (directly from `mission.json`, and through `arm.json`). The same document is
  merged only once, so this is not a conflict.
- **The same name in two different documents is an error.** If another file
  also defined `GoTo`, building fails instead of silently picking one:
  `duplicate tree name [GoTo] defined in more than one document`. Rename one of
  them.
- **Include cycles are errors**, including a file that includes itself.
- **Only the entry document's `root` counts.** A library may omit `root`; if it
  has one, it is ignored when the file is included.
- **Every reached document is checked.** An error in an included tree is a
  build error even if nothing uses that tree.
- **`include` is top-level only** - it cannot appear inside a node.
- **Everything happens at build time.** The finished tree ticks exactly like a
  tree written in a single file.

## Filesystem safety

`createTreeFromFile` only reads files **inside the entry file's directory
(and its subdirectories)**. An absolute include path, or one that leaves the
directory through `..` or a symbolic link, is rejected:

```
build error: cannot resolve include [../outside.json] from [.../trees/mission.json]: include [../outside.json] escapes the allowed directory
```

A missing file is an error too (`cannot open file [...]`). So loading a tree
from a directory cannot make the program read arbitrary files elsewhere on the
machine.

## Parsing without building

`ActionTreeFactory::parseDefinitionFromFile(path)` follows the includes and
returns the merged definition (a `TreeSet`) without creating any nodes - useful
for tools that inspect or validate trees.

## Documents that are not files

The plain `createTreeFromJson(text)` from earlier chapters has no way to fetch
other documents, so it rejects a document with a non-empty `include`:

```
a document declaring "include" requires a resolver (use createTreeFromFile, or createTreeFromJson / parseDefinitionFromJson with a resolver)
```

When documents come from memory, a database, or the network, pass a
**resolver**: a function that turns an include reference into a document.

```cpp
#include <iostream>
#include <map>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  // Documents held in memory, e.g. received from an editor or a database.
  std::map<std::string, std::string> docs = {
      {"greetings", R"({ "trees": { "Hello": { "type": "Say", "ports": { "message": "hello" } } } })"},
  };

  SourceResolver resolver = [&docs](const std::string& ref,
                                    const std::string& /*from*/) -> Result<ResolvedDocument> {
    auto it = docs.find(ref);
    if (it == docs.end()) {
      return Result<ResolvedDocument>::failure("unknown document [" + ref + "]");
    }
    return ResolvedDocument{ref, it->second};  // id = the name, text = the JSON
  };

  const std::string entry = R"({
    "include": ["greetings"],
    "root": { "type": "SubTree", "id": "Hello" }
  })";

  Result<Tree> built = factory.createTreeFromJson(entry, resolver);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Status result = built.value().tickOnce();
  std::cout << "result: " << toString(result) << "\n";
  return 0;
}
```

Output:

```
  [Say] hello
result: SUCCESS
```

The resolver receives:

- `ref` - the include string exactly as written (`"greetings"`).
- `from` - the identity of the document that contains the include (empty for
  the entry document passed as text).

It returns a `ResolvedDocument{id, text}`, or an error `Result` if the document
cannot be found. The **`id`** must be non-empty and must identify the document
uniquely and stably: actree uses it to recognize "the same document reached
twice" and to detect cycles. When references can be relative (like file paths),
use `from` to resolve them and return a canonical `id`.

The entry document here also shows that `include` works with the single-tree
form: `root` is an inline node whose `SubTree` uses an included name.

[examples/multi_file.cpp](../../examples/multi_file.cpp) shows
`createTreeFromFile` with two files, `parseDefinitionFromFile`, and a custom
resolver.

## Try it

- Add a `GoTo` tree to `arm.json` and read the error.
- Make `navigation.json` include `arm.json`. What error do you get?
- In the resolver program, include `"missing"` as well.

Previous: [Chapter 8](08-subtrees.en.md) -
Next: [Chapter 10 - Trees in code, and watching them run](10-code-and-instrumentation.en.md) -
[Tutorial index](README.en.md)
