// Example: include - split one behavior across several documents.
//
// A large tree can be split into reusable library documents. The entry document
// lists other documents in a top-level "include" array; their named trees merge
// into one namespace, so a SubTree in one document expands a tree defined in
// another. This demo shows the three ways to load such a set:
//   1. createTreeFromFile reads the entry file and follows the includes
//      relative to it on the filesystem.
//   2. parseDefinitionFromFile does the same reading and merging but builds no
//      nodes - for tools that inspect or validate trees.
//   3. createTreeFromJson with a SourceResolver takes the documents from
//      anywhere else (memory, a database, the network); the resolver maps each
//      include reference to a document.
//
// Parts 1 and 2 write a two-file project to a temp directory and clean it up.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <system_error>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;
namespace fs = std::filesystem;

namespace {
void writeFile(const fs::path& p, const std::string& content) {
  std::ofstream(p) << content;
}
}  // namespace

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  std::error_code ec;
  const fs::path dir =
      fs::temp_directory_path(ec) / "actree_multi_file_example";
  if (!ec) {
    fs::create_directories(dir, ec);
  }
  if (ec) {
    std::cerr << "error: cannot create a temp directory: " << ec.message()
              << "\n";
    return 2;
  }

  // patrol.json is a library document: only named trees, no root of its own.
  writeFile(dir / "patrol.json", R"({
    "trees": {
      "Patrol": {
        "type": "Sequence",
        "children": [
          { "type": "Say", "name": "go-a", "ports": { "message": "move to A" } },
          { "type": "Say", "name": "go-b", "ports": { "message": "move to B" } }
        ]
      }
    }
  })");

  // mission.json is the entry document: it includes patrol.json and expands the
  // Patrol tree (defined in the other file) through a SubTree.
  writeFile(dir / "mission.json", R"({
    "include": ["patrol.json"],
    "root": "Mission",
    "trees": {
      "Mission": {
        "type": "Sequence",
        "children": [
          { "type": "Say", "name": "start", "ports": { "message": "begin mission" } },
          { "type": "SubTree", "id": "Patrol" },
          { "type": "Say", "name": "done", "ports": { "message": "mission complete" } }
        ]
      }
    }
  })");

  int rc = 0;

  // 1. Load from files and run.
  Result<Tree> built =
      factory.createTreeFromFile((dir / "mission.json").string());
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    rc = 2;
  } else {
    rc |= actree_demo::runTree(built.value(),
                               "include - one behavior split across two files");
  }

  // 2. Parse the same files without building: the merged definition lists the
  //    named trees of both documents (unordered, so sorted here for display).
  Result<TreeSet> parsed = ActionTreeFactory::parseDefinitionFromFile(
      (dir / "mission.json").string());
  if (!parsed) {
    std::cerr << "error: " << parsed.error() << "\n";
    rc = 2;
  } else {
    std::cout
        << "=== parseDefinitionFromFile - merged definition, no nodes ===\n";
    std::map<std::string, std::string> names;
    for (const auto& [name, def] : parsed.value().trees) {
      names.emplace(name, def.type);
    }
    for (const auto& [name, type] : names) {
      std::cout << "  tree " << name << " (root node: " << type << ")\n";
    }
    std::cout << "  entry root node: " << parsed.value().root.type << "\n\n";
  }

  fs::remove_all(dir, ec);  // best-effort cleanup of the demo files

  // 3. The same composition with documents held in memory. The resolver gets
  //    the include reference as written and the including document's id ("" for
  //    the entry), and returns the document's stable id and its JSON text.
  const std::map<std::string, std::string> docs = {
      {"patrol", R"({ "trees": { "Patrol": {
          "type": "Say", "name": "patrol", "ports": { "message": "patrol from memory" } } } })"},
  };
  const SourceResolver resolver =
      [&docs](const std::string& ref,
              const std::string& /*from*/) -> Result<ResolvedDocument> {
    auto it = docs.find(ref);
    if (it == docs.end()) {
      return Result<ResolvedDocument>::failure("unknown document [" + ref +
                                               "]");
    }
    return ResolvedDocument{ref, it->second};  // id = the name, text = the JSON
  };
  const std::string entry = R"({
    "include": ["patrol"],
    "root": { "type": "SubTree", "id": "Patrol" }
  })";

  Result<Tree> from_memory = factory.createTreeFromJson(entry, resolver);
  if (!from_memory) {
    std::cerr << "error: " << from_memory.error() << "\n";
    rc = 2;
  } else {
    rc |= actree_demo::runTree(from_memory.value(),
                               "include through a custom SourceResolver");
  }

  // Without a resolver, a document with a non-empty include is rejected.
  Result<Tree> no_resolver = factory.createTreeFromJson(entry);
  if (!no_resolver) {
    std::cout << "without a resolver: " << no_resolver.error() << "\n";
  }
  return rc;
}
