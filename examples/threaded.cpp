// Example: wrap a blocking call in a ThreadedActionNode.
//
// Some work cannot be split into small steps: a blocking library call, a slow
// query, a long computation. A ThreadedActionNode runs its work() on a worker
// thread and returns Running until it finishes, so the tree keeps ticking (and
// stays reactive) meanwhile. The split of duties:
//   onStart()    - tick thread, before the worker starts: read input ports.
//   work()       - worker thread: the blocking work; no blackboard access; poll
//                  isHaltRequested() and return promptly when it is set.
//   onComplete() - tick thread, after the worker finishes: write output ports.
// halt() requests a cooperative stop and waits for the worker to return; a
// halted run does not call onComplete().

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

namespace {

// Answers a query after "msec" milliseconds of blocking work (a sleep standing
// in for a slow call), writing the answer to its "answer" output port.
class SlowQuery : public ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;

 protected:
  void onStart() override {
    query_ = getInput<std::string>("query").value_or("?");
    msec_ = getInput<int>("msec").value_or(50);
    std::cout << "  [SlowQuery] " << name() << " start: " << query_ << "\n";
  }

  Status work() override {
    // Printing and name() are safe here; ports and the blackboard are not.
    // Sleep in 10 ms slices so a halt is noticed promptly.
    for (int waited = 0; waited < msec_; waited += 10) {
      if (isHaltRequested()) {
        std::cout << "  [SlowQuery] " << name()
                  << " saw the halt request, stopping\n";
        return Status::Failure;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    answer_ = "answer to " + query_;
    return Status::Success;
  }

  void onComplete(Status result) override {
    if (result == Status::Success) {
      (void)setOutput("answer", answer_);
    }
    std::cout << "  [SlowQuery] " << name() << " finished: " << toString(result)
              << "\n";
  }

 private:
  std::string query_;
  std::string answer_;
  int msec_ = 0;
};

}  // namespace

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);
  factory.registerNodeType<SlowQuery>("SlowQuery");

  int rc = 0;

  // 1. The query blocks for ~50 ms; the tree keeps ticking every 5 ms, then the
  //    next node reads the answer the query wrote to "{reply}".
  {
    Result<Tree> built = factory.createTreeFromJson(R"({
      "root": {
        "type": "Sequence",
        "children": [
          { "type": "SlowQuery", "name": "ask",
            "ports": { "query": "weather", "msec": 50, "answer": "{reply}" } },
          { "type": "Say", "name": "show", "ports": { "message": "{reply}" } }
        ]
      }
    })");
    if (!built) {
      std::cerr << "error: " << built.error() << "\n";
      return 2;
    }
    std::cout << "=== ThreadedActionNode runs blocking work off the tick "
                 "thread ===\n";
    int ticks = 0;
    Status s = Status::Running;
    while (s == Status::Running) {
      s = built.value().tickOnce();
      ++ticks;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    // The exact count depends on timing (about 50 ms / 5 ms).
    std::cout << "  the tree ticked " << ticks << " times meanwhile\n";
    std::cout << "=== result: " << toString(s) << " ===\n\n";
  }

  // 2. A Timeout of 30 ms halts a query that would take 1 s. halt() asks the
  //    worker to stop and waits for it, so no thread outlives the node.
  rc |= actree_demo::runJson(factory, "Timeout halts the worker cooperatively",
                             R"({
    "root": {
      "type": "Timeout", "ports": { "msec": 30 },
      "children": [
        { "type": "SlowQuery", "name": "slow",
          "ports": { "query": "the meaning of life", "msec": 1000 } }
      ]
    }
  })");

  return rc;
}
