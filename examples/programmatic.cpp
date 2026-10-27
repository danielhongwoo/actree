// Example: build a tree in C++ without JSON.
//
// JSON is the usual authoring path, but a tree can also be assembled from
// NodeDef structs and handed to ActionTreeFactory::createTreeFromDefinition.
// This is useful for generating trees in code or for embedding a fixed tree
// without shipping a JSON file. The node types still come from the factory
// registry, so registerDemoNodes applies here too.

#include <iostream>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  // Sequence { Say "hello", RunFor "work" (2 ticks) }, assembled by hand.
  NodeDef hello;
  hello.type = "Say";
  hello.name = "hello";
  hello.ports["message"] = "built from NodeDef, no JSON";

  NodeDef work;
  work.type = "RunFor";
  work.name = "work";
  work.ports["ticks"] = "2";

  NodeDef root;
  root.type = "Sequence";
  root.name = "main";
  root.children = {hello, work};

  Result<Tree> built = factory.createTreeFromDefinition(root);
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  return actree_demo::runTree(built.value(),
                              "Tree built programmatically (no JSON)");
}
