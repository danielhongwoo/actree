// Example: SubTree - compose a tree from named, reusable trees.
//
// A document can hold several named trees; a SubTree node expands one of them
// in its own blackboard scope (so a subtree's keys do not collide with the
// parent's). The "remap" table bridges the boundary: it binds a key inside the
// subtree to a parent value or to a parent blackboard reference ("{key}").

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  // The Main tree writes "ball" into its own "target", then expands the Grasp
  // subtree, remapping the subtree's "object" onto the parent "{target}".
  // Inside Grasp, "{object}" therefore resolves to "ball" across the scope
  // boundary.
  return actree_demo::runJson(factory, "SubTree with a boundary remap", R"({
    "root": "Main",
    "trees": {
      "Main": {
        "type": "Sequence",
        "children": [
          { "type": "SetBlackboard", "ports": { "output_key": "target", "value": "ball" } },
          { "type": "SubTree", "id": "Grasp", "remap": { "object": "{target}" } }
        ]
      },
      "Grasp": {
        "type": "Sequence",
        "children": [
          { "type": "Say", "name": "approach", "ports": { "message": "{object}" } },
          { "type": "Say", "name": "grab", "ports": { "message": "grabbing it" } }
        ]
      }
    }
  })");
}
