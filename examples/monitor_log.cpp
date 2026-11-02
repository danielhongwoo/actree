// Example: monitor log - record a tree's execution in the monitor protocol.
//
// A protocol::Producer sits between the host and the tree: the host ticks and
// halts through the producer, and the producer turns every status change into
// the protocol's JSON messages. A JsonLinesWriter writes them one per line
// (JSON Lines) - the log format a replayer or a live monitor reads. Here the
// log goes to std::cout; a real host writes it to a fresh .jsonl file.
//
// A ManualClock drives the tick time, so the "time_ns" values are exact.

#include <chrono>
#include <iostream>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  // Main = Sequence[greet, SubTree Fetch = Sequence[move (async, 3 ticks),
  // report]]. The SubTree is expanded in place: the log shows the SubTree
  // node and its body as ordinary nodes.
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "Sequence", "name": "main", "children": [
        { "type": "Say", "name": "greet", "ports": { "message": "hello" } },
        { "type": "SubTree", "id": "Fetch", "name": "fetch" } ] },
      "Fetch": { "type": "Sequence", "name": "fetch_root", "children": [
        { "type": "RunFor", "name": "move", "ports": { "ticks": "3" } },
        { "type": "Say", "name": "report", "ports": { "message": "done" } } ] }
    }
  })");
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  Tree& tree = built.value();
  ManualClock clock;
  tree.setClock(&clock);

  std::cout << "=== Monitor log (JSON Lines) ===\n"
            << "Lines starting with '{' are the log; the indented lines are\n"
            << "the demo nodes' own prints, interleaved as they run.\n\n";

  {
    protocol::JsonLinesWriter writer(std::cout);
    protocol::ProducerOptions options;
    options.producer = "actree monitor_log example";
    options.session = "example-session";
    // Sends "hello" and installs itself as the tree's observer.
    protocol::Producer producer(tree, writer, options);

    // Two ticks, 100 ms apart: the first starts run 1 with a "tree" snapshot.
    producer.tickOnce();
    clock.advance(std::chrono::milliseconds(100));
    producer.tickOnce();

    // Interrupt the running tree between ticks: one "halt" message.
    producer.halt();

    // Run it again to completion. Before ending the run, halt the tree so
    // every node is back to Idle and the log records that (a second "halt"),
    // then end the run ("end", reason stopped).
    Status status = Status::Running;
    while (status == Status::Running) {
      clock.advance(std::chrono::milliseconds(100));
      status = producer.tickOnce();
    }
    producer.halt();
    producer.endRun();
  }

  std::cout
      << "\nWhat the lines mean:\n"
      << "  hello  starts the stream (protocol version 1).\n"
      << "  tree   starts run 1: every node with its index (pre-order),\n"
      << "         parent, type, name, category, status, and ports.\n"
      << "  tick   one root tick: tick index, tick time (time_ns), the\n"
      << "         root result, and the status changes as\n"
      << "         [node index, previous, next], in the order observed.\n"
      << "  halt   the changes of the halt between ticks; it carries the\n"
      << "         last tick index (the tick time does not move).\n"
      << "         The last halt, right before the end, returns every node\n"
      << "         to Idle so the log ends in a clean state.\n"
      << "  end    the run is over (reason \"stopped\").\n"
      << "Replaying the changes on top of the tree snapshot reconstructs\n"
      << "every node's status after any message.\n";
  return 0;
}
