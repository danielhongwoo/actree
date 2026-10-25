// Example: include - split one behavior across several JSON files.
//
// A large tree can be split into reusable library files. The entry document
// lists other documents in a top-level "include" array; their named trees merge
// into one namespace, so a SubTree in one file expands a tree defined in
// another. createTreeFromFile reads the entry file and follows the includes
// relative to it on the filesystem. (A non-filesystem host - e.g. a web editor
// serving trees over the wire - would instead pass its own SourceResolver to
// createTreeFromJson.)
//
// This demo writes a two-file project to a temp directory, loads it, then
// cleans up.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

  const fs::path dir = fs::temp_directory_path() / "actree_multi_file_example";
  fs::create_directories(dir);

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

  Result<Tree> built =
      factory.createTreeFromFile((dir / "mission.json").string());

  int rc = 0;
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    rc = 2;
  } else {
    rc = actree_demo::runTree(built.value(),
                              "include - one behavior split across two files");
  }

  std::error_code ec;
  fs::remove_all(dir, ec);  // best-effort cleanup of the demo files
  return rc;
}
