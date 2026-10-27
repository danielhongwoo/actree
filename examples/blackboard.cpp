// Example: the blackboard and data-driven branching.
//
// The blackboard is the tree's shared key/value store. A port value that is the
// whole string "{key}" is a blackboard reference (read at tick time); any other
// value is a literal. SetBlackboard writes a value; Switch and IfThenElse then
// branch on what they read back.

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  int rc = 0;

  // SetBlackboard writes "green" into "signal"; Switch reads "{signal}" and
  // ticks the child whose case value matches (here case_2 -> the green branch).
  // children = N cases + 1 default (the last child).
  rc |= actree_demo::runJson(factory,
                             "Switch selects a branch by a blackboard value",
                             R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "SetBlackboard", "ports": { "output_key": "signal", "value": "green" } },
        { "type": "Switch", "ports": { "variable": "{signal}", "case_1": "red", "case_2": "green" },
          "children": [
            { "type": "Say", "name": "on-red", "ports": { "message": "stop" } },
            { "type": "Say", "name": "on-green", "ports": { "message": "go" } },
            { "type": "Say", "name": "on-default", "ports": { "message": "unknown signal" } }
          ]
        }
      ]
    }
  })");

  // SetBlackboard writes "false" into "door_open"; CheckFlag reads
  // "{door_open}" as the IfThenElse condition. It is false, so the else branch
  // runs.
  rc |=
      actree_demo::runJson(factory, "IfThenElse branches on a blackboard flag",
                           R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "SetBlackboard", "ports": { "output_key": "door_open", "value": "false" } },
        { "type": "IfThenElse",
          "children": [
            { "type": "CheckFlag", "name": "is-open", "ports": { "flag": "{door_open}" } },
            { "type": "Say", "name": "walk-through", "ports": { "message": "walk through" } },
            { "type": "Say", "name": "open-first", "ports": { "message": "door closed; open it first" } }
          ]
        }
      ]
    }
  })");

  return rc;
}
