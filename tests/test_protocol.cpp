#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "actree/protocol.h"
#include "test_helpers.h"
#include "yyjson.h"

using actree::protocol::JsonLinesWriter;
using actree::protocol::MessageSink;
using actree::protocol::Producer;
using actree::protocol::ProducerOptions;
using actree::protocol::toWallTime;
using actree::protocol::WallTime;

//--------------------------------------------------------------------
// Monitor-protocol producer (protocol spec, v1). The producer's output is
// checked by a log validator that implements the spec's consumer rules
// (encoding, tree structure, ordering, changes, state reconstruction) and the
// producer-side invariants a known input makes checkable (resync statuses).

namespace {

constexpr std::uint64_t kMaxSafeInt = 9'007'199'254'740'991;  // 2^53 - 1

//--------------------------------------------------------------------
// JSON access.

// One parsed message (a line of the log).
class Json {
 public:
  explicit Json(const std::string& text)
      : doc_(yyjson_read(text.data(), text.size(), 0), &yyjson_doc_free) {}

  bool isObject() const { return yyjson_is_obj(root()); }
  yyjson_val* root() const {
    return doc_ ? yyjson_doc_get_root(doc_.get()) : nullptr;
  }
  yyjson_val* get(const char* key) const { return yyjson_obj_get(root(), key); }
  bool has(const char* key) const { return get(key) != nullptr; }
  std::string str(const char* key) const { return strOf(get(key)); }
  std::uint64_t uint(const char* key) const { return uintOf(get(key)); }

  static std::string strOf(yyjson_val* v) {
    return yyjson_is_str(v) ? std::string(yyjson_get_str(v), yyjson_get_len(v))
                            : std::string("<not a string>");
  }
  static std::uint64_t uintOf(yyjson_val* v) {
    return yyjson_is_uint(v) ? yyjson_get_uint(v) : ~std::uint64_t{0};
  }

 private:
  std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc_;
};

// A JSON integer >= 0 (yyjson reads every non-negative integer as uint).
bool isUint(yyjson_val* v) { return yyjson_is_uint(v); }
bool isSafeUint(yyjson_val* v) {
  return isUint(v) && yyjson_get_uint(v) <= kMaxSafeInt;
}
bool isTimeNs(yyjson_val* v) {
  return isUint(v) &&
         yyjson_get_uint(v) <= static_cast<std::uint64_t>(
                                   std::numeric_limits<std::int64_t>::max());
}
bool isStatus(const std::string& s) {
  return s == "Idle" || s == "Running" || s == "Success" || s == "Failure";
}

// The structure of one tree element: every field except status.
struct NodeShape {
  std::optional<std::uint64_t> parent;
  std::string type;
  std::string name;
  std::string category;
  std::map<std::string, std::string> ports;
  bool operator==(const NodeShape& o) const {
    return std::tie(parent, type, name, category, ports) ==
           std::tie(o.parent, o.type, o.name, o.category, o.ports);
  }
};

//--------------------------------------------------------------------
// Log validator: feeds a whole JSON Lines text through the consumer rules and
// records every violation. The producer under test writes a single complete
// stream, so anything a consumer would reject or record is an error here.
class LogValidator {
 public:
  explicit LogValidator(const std::string& text) {
    if (!text.empty() && text.back() != '\n') {
      error("the log does not end with a newline");
    }
    std::size_t start = 0;
    while (start < text.size()) {
      std::size_t end = text.find('\n', start);
      if (end == std::string::npos) {
        end = text.size();
      }
      lines_.push_back(text.substr(start, end - start));
      start = end + 1;
    }
    for (line_ = 0; line_ < lines_.size(); ++line_) {
      messages_.emplace_back(lines_[line_]);
      feed(messages_.back());
    }
  }

  const std::vector<std::string>& errors() const { return errors_; }
  std::string errorText() const {
    std::string out;
    for (const auto& e : errors_) {
      out += e + "\n";
    }
    return out;
  }
  const std::vector<Json>& messages() const { return messages_; }
  std::vector<std::string> types() const {
    std::vector<std::string> out;
    out.reserve(messages_.size());
    for (const auto& m : messages_) {
      out.push_back(m.str("type"));
    }
    return out;
  }
  // The reconstructed status of every node of the current run.
  const std::vector<std::string>& state() const { return state_; }

 private:
  void error(const std::string& what) {
    errors_.push_back("line " + std::to_string(line_ + 1) + ": " + what);
  }
  void expect(bool ok, const std::string& what) {
    if (!ok) {
      error(what);
    }
  }

  void feed(const Json& msg) {
    if (!msg.isObject()) {
      error("not a JSON object: " + lines_[line_]);
      return;
    }
    if (!yyjson_is_str(msg.get("type"))) {
      error("no string type");
      return;
    }
    const std::string type = msg.str("type");
    if (line_ == 0) {
      expect(type == "hello", "the first message is not hello");
    }
    checkNoDuplicateKeys(msg.root(), "message");
    checkWall(msg);
    if (type == "hello") {
      onHello(msg);
    } else if (type == "tree") {
      onTree(msg);
    } else if (type == "tick") {
      onTick(msg);
    } else if (type == "halt") {
      onHalt(msg);
    } else if (type == "end") {
      onEnd(msg);
    } else {
      error("unexpected message type " + type);
    }
  }

  // yyjson accepts duplicate keys silently; the protocol rejects them.
  void checkNoDuplicateKeys(yyjson_val* obj, const std::string& where) {
    std::set<std::string> seen;
    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* key = nullptr;
    yyjson_val* value = nullptr;
    yyjson_obj_foreach(obj, idx, max, key, value) {
      expect(seen.insert(Json::strOf(key)).second,
             where + ": duplicate key " + Json::strOf(key));
    }
  }

  void checkWall(const Json& msg) {
    yyjson_val* wall = msg.get("wall");
    if (wall == nullptr) {
      return;
    }
    const std::string type = msg.str("type");
    expect(type == "tree" || type == "tick" || type == "halt" || type == "end",
           "wall on a " + type);
    expect(yyjson_is_obj(wall), "wall is not an object");
    checkNoDuplicateKeys(wall, "wall");
    expect(isSafeUint(yyjson_obj_get(wall, "sec")), "wall.sec");
    yyjson_val* nsec = yyjson_obj_get(wall, "nsec");
    expect(isUint(nsec) && yyjson_get_uint(nsec) <= 999999999, "wall.nsec");
  }

  void onHello(const Json& msg) {
    expect(line_ == 0, "hello in the middle of the stream");
    expect(isUint(msg.get("protocol")) && msg.uint("protocol") == 1,
           "hello.protocol is not 1");
    for (const char* key : {"producer", "session"}) {
      expect(!msg.has(key) || yyjson_is_str(msg.get(key)),
             std::string("hello.") + key + " is not a string");
    }
  }

  // Checks the common run/order fields of tick/halt/end.
  bool inRun(const Json& msg) {
    if (!isSafeUint(msg.get("run")) || !isSafeUint(msg.get("tick"))) {
      error("run/tick missing or not an integer");
      return false;
    }
    if (!run_ || msg.uint("run") != *run_) {
      error("message for run " + std::to_string(msg.uint("run")) +
            " without that run's tree");
      return false;
    }
    if (ended_) {
      error("message after the run's end");
      return false;
    }
    return true;
  }

  void checkTime(const Json& msg) {
    if (!isTimeNs(msg.get("time_ns"))) {
      error("time_ns missing or out of range");
      return;
    }
    expect(msg.uint("time_ns") >= last_time_, "time_ns decreased");
    last_time_ = msg.uint("time_ns");
  }

  void onTree(const Json& msg) {
    const std::uint64_t run = msg.uint("run");
    const std::uint64_t tick = msg.uint("tick");
    if (!isSafeUint(msg.get("run")) || run < 1 ||
        !isSafeUint(msg.get("tick")) || !isTimeNs(msg.get("time_ns"))) {
      error("tree.run/tick/time_ns");
      return;
    }
    const std::uint64_t time = msg.uint("time_ns");
    std::optional<std::uint64_t> continues;
    if (msg.has("continues")) {
      expect(
          isSafeUint(msg.get("continues")) && msg.uint("continues") == run - 1,
          "continues != run - 1");
      continues = msg.uint("continues");
    }
    std::vector<NodeShape> shape;
    std::vector<std::string> status;
    if (!readNodes(msg.get("nodes"), shape, status)) {
      return;
    }

    if (run_ && run == *run_) {  // resync
      expect(!ended_, "resync tree after the run's end");
      expect(tick >= last_tick_, "resync tick decreased");
      expect(time >= last_time_, "resync time_ns decreased");
      expect(shape == first_shape_, "resync structure differs");
      expect(continues == first_continues_, "resync continues differs");
      expect(status == state_, "resync statuses differ from the state");
    } else {
      expect(!run_ || run == *run_ + 1, "tree run is not current + 1");
      if (run_ && !continues) {
        expect(tick == 0 && time == 0, "a new run's tree is not at tick 0");
      }
      if (continues) {
        expect(tick >= last_tick_ && time >= last_time_,
               "a continuation run's tree goes back in time");
      }
      first_shape_ = std::move(shape);
      first_continues_ = continues;
    }
    run_ = run;
    ended_ = false;
    state_ = std::move(status);
    last_tick_ = tick;
    last_time_ = time;
  }

  bool readNodes(yyjson_val* nodes, std::vector<NodeShape>& shape,
                 std::vector<std::string>& status) {
    if (!yyjson_is_arr(nodes) || yyjson_arr_size(nodes) == 0) {
      error("tree.nodes is not a non-empty array");
      return false;
    }
    const std::size_t count = yyjson_arr_size(nodes);
    std::vector<std::size_t> children(count, 0);
    for (std::size_t i = 0; i < count; ++i) {
      yyjson_val* n = yyjson_arr_get(nodes, i);
      if (!yyjson_is_obj(n)) {
        error("node " + std::to_string(i) + " is not an object");
        return false;
      }
      const std::string where = "node " + std::to_string(i) + ": ";
      checkNoDuplicateKeys(n, where);
      NodeShape s;
      yyjson_val* index = yyjson_obj_get(n, "index");
      expect(isSafeUint(index) && yyjson_get_uint(index) == i,
             where + "index != position");
      yyjson_val* parent = yyjson_obj_get(n, "parent");
      if (i == 0) {
        expect(yyjson_is_null(parent), where + "root parent is not null");
      } else if (!isSafeUint(parent) || yyjson_get_uint(parent) >= i) {
        error(where + "parent missing or not < index");
        return false;
      } else {
        const std::uint64_t p = yyjson_get_uint(parent);
        // Pre-order: the parent is i - 1 or an ancestor of i - 1.
        bool ok = false;
        for (std::optional<std::uint64_t> a = i - 1; a; a = shape[*a].parent) {
          if (*a == p) {
            ok = true;
            break;
          }
        }
        expect(ok, where + "not a valid pre-order");
        s.parent = p;
        ++children[p];
      }
      s.type = Json::strOf(yyjson_obj_get(n, "type"));
      expect(yyjson_is_str(yyjson_obj_get(n, "type")), where + "type");
      yyjson_val* name = yyjson_obj_get(n, "name");
      expect(yyjson_is_str(name) && yyjson_get_len(name) > 0,
             where + "empty name");
      s.name = Json::strOf(name);
      s.category = Json::strOf(yyjson_obj_get(n, "category"));
      expect(s.category == "Leaf" || s.category == "Control" ||
                 s.category == "Decorator",
             where + "category");
      status.push_back(Json::strOf(yyjson_obj_get(n, "status")));
      expect(isStatus(status.back()), where + "status");
      yyjson_val* ports = yyjson_obj_get(n, "ports");
      if (ports != nullptr) {
        expect(yyjson_is_obj(ports), where + "ports is not an object");
        checkNoDuplicateKeys(ports, where + "ports");
        std::size_t idx = 0;
        std::size_t max = 0;
        yyjson_val* key = nullptr;
        yyjson_val* value = nullptr;
        yyjson_obj_foreach(ports, idx, max, key, value) {
          expect(yyjson_is_str(value), where + "a port value is not a string");
          s.ports[Json::strOf(key)] = Json::strOf(value);
        }
      }
      expect(s.type != "SubTree" || s.ports.empty(), where + "SubTree ports");
      shape.push_back(std::move(s));
    }
    for (std::size_t i = 0; i < count; ++i) {
      const std::string& c = shape[i].category;
      const std::size_t n = children[i];
      expect((c == "Leaf" && n == 0) || (c == "Decorator" && n == 1) ||
                 (c == "Control" && n >= 1),
             "node " + std::to_string(i) + ": child count " +
                 std::to_string(n) + " does not fit " + c);
    }
    return true;
  }

  // Validates and applies a changes array.
  void applyChanges(yyjson_val* changes) {
    if (!yyjson_is_arr(changes)) {
      error("changes is not an array");
      return;
    }
    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(changes, idx, max, item) {
      if (!yyjson_is_arr(item) || yyjson_arr_size(item) < 3) {
        error("a change has fewer than 3 elements");
        continue;
      }
      yyjson_val* index = yyjson_arr_get(item, 0);
      const std::string prev = Json::strOf(yyjson_arr_get(item, 1));
      const std::string next = Json::strOf(yyjson_arr_get(item, 2));
      if (!isUint(index) || yyjson_get_uint(index) >= state_.size() ||
          !isStatus(prev) || !isStatus(next) || prev == next) {
        error("malformed change");
        continue;
      }
      std::string& current = state_[yyjson_get_uint(index)];
      expect(current == prev,
             "change previous status differs from the state: " + prev);
      current = next;
    }
  }

  void onTick(const Json& msg) {
    if (!inRun(msg)) {
      return;
    }
    expect(msg.uint("tick") == last_tick_ + 1, "tick is not last + 1");
    last_tick_ = msg.uint("tick");
    checkTime(msg);
    const std::string result = msg.str("result");
    expect(result == "Running" || result == "Success" || result == "Failure",
           "tick.result " + result);
    applyChanges(msg.get("changes"));
    expect(!state_.empty() && state_[0] == result,
           "root status != result after the tick");
  }

  void onHalt(const Json& msg) {
    if (!inRun(msg)) {
      return;
    }
    expect(msg.uint("tick") == last_tick_, "halt.tick != last tick");
    applyChanges(msg.get("changes"));
  }

  void onEnd(const Json& msg) {
    if (!inRun(msg)) {
      return;
    }
    const std::string reason = msg.str("reason");
    if (reason == "stopped") {
      expect(msg.uint("tick") == last_tick_, "end(stopped).tick != last");
      expect(!msg.has("changes"), "changes on end(stopped)");
    } else if (reason == "error") {
      expect(msg.uint("tick") == last_tick_ + 1, "end(error).tick != last+1");
      checkTime(msg);
      if (msg.has("changes")) {
        applyChanges(msg.get("changes"));
      }
    } else {
      error("unknown end reason " + reason);
    }
    expect(!msg.has("message") || yyjson_is_str(msg.get("message")),
           "end.message is not a string");
    last_tick_ = msg.uint("tick");
    ended_ = true;
  }

  std::vector<std::string> lines_;
  std::vector<Json> messages_;
  std::vector<std::string> errors_;
  std::size_t line_ = 0;

  std::optional<std::uint64_t> run_;  // the current run (ordering basis)
  bool ended_ = false;
  std::uint64_t last_tick_ = 0;
  std::uint64_t last_time_ = 0;
  std::vector<NodeShape> first_shape_;
  std::optional<std::uint64_t> first_continues_;
  std::vector<std::string> state_;
};

//--------------------------------------------------------------------
// Fixtures.

// An async leaf: Running until its "ticks"-th tick (default 2), then Success.
class Countdown : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override {
    total_ = getInput<int>("ticks").value_or(2);
    elapsed_ = 1;
    return elapsed_ >= total_ ? Status::Success : Status::Running;
  }
  Status onRunning() override {
    ++elapsed_;
    return elapsed_ >= total_ ? Status::Success : Status::Running;
  }

 private:
  int total_ = 0;
  int elapsed_ = 0;
};

// An async leaf whose onHalted() throws (a misbehaving user node).
class ThrowsOnHalt : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override { return Status::Running; }
  Status onRunning() override { return Status::Running; }
  void onHalted() override { throw std::runtime_error("cleanup failed"); }
};

const char* statusText(Status s) {
  switch (s) {
    case Status::Idle:
      return "Idle";
    case Status::Running:
      return "Running";
    case Status::Success:
      return "Success";
    case Status::Failure:
      return "Failure";
  }
  return "?";
}

std::vector<std::string> realStatuses(const Tree& tree) {
  std::vector<std::string> out;
  for (const auto& node : tree.nodes()) {
    out.emplace_back(statusText(node->status()));
  }
  return out;
}

// Main = Sequence[greet (ports), SubTree work -> Sequence[step (async, 3
// ticks), done]].
const char* const kTree = R"({
  "root": "Main",
  "trees": {
    "Main": { "type": "Sequence", "name": "main", "children": [
      { "type": "Ok", "name": "greet",
        "ports": { "to": "{target}", "message": "hi" } },
      { "type": "SubTree", "id": "Work", "name": "work",
        "remap": { "object": "{target}" } } ] },
    "Work": { "type": "Sequence", "name": "work_root", "children": [
      { "type": "Countdown", "name": "step", "ports": { "ticks": "3" } },
      { "type": "Ok", "name": "done" } ] }
  }
})";

void registerNodes(ActionTreeFactory& factory) {
  factory.registerSimpleAction("Ok", [](TreeNode&) { return Status::Success; });
  factory.registerNodeType<Countdown>("Countdown");
  factory.registerNodeType<ThrowsOnHalt>("ThrowsOnHalt");
}

Tree build(const std::string& json) {
  ActionTreeFactory factory;
  registerNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  EXPECT_TRUE(built.hasValue()) << built.error();
  return std::move(built.value());
}

// A tree driven by a ManualClock and a producer writing JSON Lines to a
// string.
struct Harness {
  explicit Harness(const std::string& json, ProducerOptions options = {})
      : tree(build(json)) {
    tree.setClock(&clock);
    producer = std::make_unique<Producer>(tree, writer, std::move(options));
  }
  ~Harness() { producer.reset(); }
  Harness(const Harness&) = delete;
  Harness& operator=(const Harness&) = delete;
  Harness(Harness&&) = delete;
  Harness& operator=(Harness&&) = delete;

  LogValidator validate() const { return LogValidator(out.str()); }

  Tree tree;
  ManualClock clock;
  std::ostringstream out;
  JsonLinesWriter writer{out};
  std::unique_ptr<Producer> producer;
};

// A macro so a failure reports the caller's line.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define EXPECT_VALID(v) EXPECT_TRUE((v).errors().empty()) << (v).errorText()

std::string changesText(const Json& msg) {
  yyjson_val* changes = msg.get("changes");
  std::string out;
  std::size_t idx = 0;
  std::size_t max = 0;
  yyjson_val* item = nullptr;
  yyjson_arr_foreach(changes, idx, max, item) {
    out += std::to_string(Json::uintOf(yyjson_arr_get(item, 0))) + ":" +
           Json::strOf(yyjson_arr_get(item, 1)) + ">" +
           Json::strOf(yyjson_arr_get(item, 2)) + " ";
  }
  return out;
}

}  // namespace

//--------------------------------------------------------------------
// A fresh run.

TEST(Protocol, FreshRunTreeAndTicks) {
  ProducerOptions options;
  options.producer = "actree-test 1.0";
  options.session = "session-1";
  Harness h(kTree, options);
  EXPECT_EQ(h.producer->run(), 0u);
  EXPECT_FALSE(h.producer->runActive());

  std::vector<Status> results;
  for (int i = 0; i < 4; ++i) {
    results.push_back(h.producer->tickOnce());
    h.clock.advance(std::chrono::milliseconds(10));
    LogValidator v = h.validate();
    EXPECT_VALID(v);
    EXPECT_EQ(v.state(), realStatuses(h.tree)) << "after tick " << i + 1;
  }
  EXPECT_EQ(results[2], Status::Success);  // step needs 3 ticks
  EXPECT_EQ(results[3], Status::Running);  // a new cycle
  EXPECT_EQ(h.producer->run(), 1u);
  EXPECT_TRUE(h.producer->runActive());

  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree", "tick",
                                                 "tick", "tick", "tick"}));
  const auto& m = v.messages();
  EXPECT_EQ(m[0].uint("protocol"), 1u);
  EXPECT_EQ(m[0].str("producer"), "actree-test 1.0");
  EXPECT_EQ(m[0].str("session"), "session-1");
  EXPECT_FALSE(m[0].has("wall"));

  const Json& tree = m[1];
  EXPECT_EQ(tree.uint("run"), 1u);
  EXPECT_EQ(tree.uint("tick"), 0u);
  EXPECT_EQ(tree.uint("time_ns"), 0u);
  EXPECT_FALSE(tree.has("continues"));
  EXPECT_FALSE(tree.has("wall"));
  yyjson_val* nodes = tree.get("nodes");
  ASSERT_EQ(yyjson_arr_size(nodes), 6u);
  struct Expected {
    const char* type;
    const char* name;
    const char* category;
    int parent;  // -1: null
  };
  const std::vector<Expected> expected = {
      {"Sequence", "main", "Control", -1},
      {"Ok", "greet", "Leaf", 0},
      {"SubTree", "work", "Decorator", 0},
      {"Sequence", "work_root", "Control", 2},
      {"Countdown", "step", "Leaf", 3},
      {"Ok", "done", "Leaf", 3},
  };
  for (std::size_t i = 0; i < expected.size(); ++i) {
    yyjson_val* n = yyjson_arr_get(nodes, i);
    EXPECT_EQ(Json::uintOf(yyjson_obj_get(n, "index")), i);
    if (expected[i].parent < 0) {
      EXPECT_TRUE(yyjson_is_null(yyjson_obj_get(n, "parent")));
    } else {
      EXPECT_EQ(Json::uintOf(yyjson_obj_get(n, "parent")),
                static_cast<std::uint64_t>(expected[i].parent));
    }
    EXPECT_EQ(Json::strOf(yyjson_obj_get(n, "type")), expected[i].type);
    EXPECT_EQ(Json::strOf(yyjson_obj_get(n, "name")), expected[i].name);
    EXPECT_EQ(Json::strOf(yyjson_obj_get(n, "category")), expected[i].category);
    EXPECT_EQ(Json::strOf(yyjson_obj_get(n, "status")), "Idle");
  }
  // Ports only where configured, values as stored, sorted by name; the
  // SubTree's remap is not a port.
  yyjson_val* greet_ports = yyjson_obj_get(yyjson_arr_get(nodes, 1), "ports");
  ASSERT_TRUE(yyjson_is_obj(greet_ports));
  EXPECT_EQ(Json::strOf(yyjson_obj_get(greet_ports, "message")), "hi");
  EXPECT_EQ(Json::strOf(yyjson_obj_get(greet_ports, "to")), "{target}");
  EXPECT_EQ(yyjson_obj_get(yyjson_arr_get(nodes, 0), "ports"), nullptr);
  EXPECT_EQ(yyjson_obj_get(yyjson_arr_get(nodes, 2), "ports"), nullptr);
  EXPECT_EQ(Json::strOf(yyjson_obj_get(
                yyjson_obj_get(yyjson_arr_get(nodes, 4), "ports"), "ticks")),
            "3");

  // Ticks: index 1.., tick time from the ManualClock (the first reading only
  // sets the baseline), result = the returned status.
  for (std::size_t i = 0; i < 4; ++i) {
    const Json& tick = m[2 + i];
    EXPECT_EQ(tick.uint("run"), 1u);
    EXPECT_EQ(tick.uint("tick"), i + 1);
    EXPECT_EQ(tick.uint("time_ns"), i * 10'000'000u);
    EXPECT_EQ(tick.str("result"), statusText(results[i]));
  }
  EXPECT_EQ(changesText(m[2]),
            "1:Idle>Success 4:Idle>Running 3:Idle>Running 2:Idle>Running "
            "0:Idle>Running ");
  EXPECT_EQ(changesText(m[3]), "");  // step stays Running: no change
  ASSERT_TRUE(yyjson_is_arr(m[3].get("changes")));
}

TEST(Protocol, CompactOutputOneObjectPerLine) {
  Harness h(kTree);
  h.producer->tickOnce();
  const std::string text = h.out.str();
  // hello + tree + tick, each a compact object terminated by '\n'.
  EXPECT_EQ(text.substr(0, text.find('\n')),
            R"({"type":"hello","protocol":1})");
  std::size_t lines = 0;
  for (char c : text) {
    lines += c == '\n' ? 1 : 0;
  }
  EXPECT_EQ(lines, 3u);
  EXPECT_EQ(text.back(), '\n');
  EXPECT_EQ(text.find(": "), std::string::npos);  // no pretty printing
}

//--------------------------------------------------------------------
// halt.

TEST(Protocol, HaltBetweenTicksEmitsOneHaltWithTheLastTick) {
  Harness h(kTree);
  h.producer->tickOnce();
  h.producer->tickOnce();
  h.producer->halt();
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree", "tick",
                                                 "tick", "halt"}));
  const Json& halt = v.messages()[4];
  EXPECT_EQ(halt.uint("run"), 1u);
  EXPECT_EQ(halt.uint("tick"), 2u);
  EXPECT_FALSE(halt.has("time_ns"));
  EXPECT_EQ(changesText(halt),
            "1:Success>Idle 4:Running>Idle 3:Running>Idle 2:Running>Idle "
            "0:Running>Idle ");
  EXPECT_EQ(v.state(), realStatuses(h.tree));

  // A halt that changes nothing while the run is active emits nothing.
  const std::string before = h.out.str();
  h.producer->halt();
  EXPECT_EQ(h.out.str(), before);
  EXPECT_TRUE(h.producer->runActive());
}

TEST(Protocol, HaltOfAnIdleTreeWithoutARunEmitsNothing) {
  Harness h(kTree);
  h.producer->halt();
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  EXPECT_EQ(v.types(), std::vector<std::string>{"hello"});
  EXPECT_EQ(h.producer->run(), 0u);
  EXPECT_FALSE(h.producer->runActive());
}

//--------------------------------------------------------------------
// A tick that throws.

TEST(Protocol, ExceptionTickEndsTheRunAndTheNextTickContinuesIt) {
  bool broken = true;
  ActionTreeFactory factory;
  registerNodes(factory);
  factory.registerSimpleAction("Flaky", [&broken](TreeNode&) {
    return broken ? Status::Idle : Status::Success;  // Idle: a contract bug
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "name": "main", "children": [
      { "type": "Ok", "name": "first" }, { "type": "Flaky", "name": "flaky" } ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  ManualClock clock;
  tree.setClock(&clock);
  std::ostringstream out;
  JsonLinesWriter writer(out);
  Producer producer(tree, writer);

  clock.set(std::chrono::milliseconds(100));
  EXPECT_THROW(producer.tickOnce(), LogicError);
  clock.advance(std::chrono::milliseconds(7));
  EXPECT_FALSE(producer.runActive());
  EXPECT_EQ(producer.run(), 1u);

  {
    LogValidator v(out.str());
    EXPECT_VALID(v);
    ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree", "end"}));
    const Json& end = v.messages()[2];
    EXPECT_EQ(end.uint("run"), 1u);
    EXPECT_EQ(end.uint("tick"), 1u);  // the throwing tick's index
    EXPECT_EQ(end.uint("time_ns"), 0u);
    EXPECT_EQ(end.str("reason"), "error");
    EXPECT_NE(end.str("message").find("must not return Idle"),
              std::string::npos);
    EXPECT_EQ(changesText(end), "1:Idle>Success ");  // seen before the throw
  }

  // Driving the same instance again starts a continuation run.
  broken = false;
  EXPECT_EQ(producer.tickOnce(), Status::Success);
  LogValidator v(out.str());
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(),
            (std::vector<std::string>{"hello", "tree", "end", "tree", "tick"}));
  const Json& tree2 = v.messages()[3];
  EXPECT_EQ(tree2.uint("run"), 2u);
  EXPECT_EQ(tree2.uint("continues"), 1u);
  EXPECT_EQ(tree2.uint("tick"), 1u);
  EXPECT_EQ(tree2.uint("time_ns"), 0u);
  const Json& tick = v.messages()[4];
  EXPECT_EQ(tick.uint("run"), 2u);
  EXPECT_EQ(tick.uint("tick"), 2u);
  EXPECT_EQ(tick.uint("time_ns"), 7'000'000u);
  EXPECT_EQ(v.state(), realStatuses(tree));
}

TEST(Protocol, ExceptionWithoutChangesOrStdExceptionOmitsThoseFields) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("Throws", [](TreeNode&) -> Status {
    // NOLINTNEXTLINE(bugprone-std-exception-baseclass): the case under test
    throw 42;  // not a std::exception
  });
  Result<Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "Throws" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  std::ostringstream out;
  JsonLinesWriter writer(out);
  Producer producer(built.value(), writer);
  EXPECT_THROW(producer.tickOnce(), int);
  LogValidator v(out.str());
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree", "end"}));
  const Json& end = v.messages()[2];
  EXPECT_EQ(end.str("reason"), "error");
  EXPECT_TRUE(end.has("time_ns"));
  EXPECT_FALSE(end.has("message"));
  EXPECT_FALSE(end.has("changes"));
}

TEST(Protocol, HaltAfterAnErrorEndStartsAContinuationRun) {
  bool broken = true;
  ActionTreeFactory factory;
  registerNodes(factory);
  factory.registerSimpleAction("Flaky", [&broken](TreeNode&) {
    return broken ? Status::Idle : Status::Success;
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "Ok" }, { "type": "Flaky" } ] } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  std::ostringstream out;
  JsonLinesWriter writer(out);
  Producer producer(built.value(), writer);
  EXPECT_THROW(producer.tickOnce(), LogicError);

  producer.halt();  // "Ok" is still Success: the halt has a message
  LogValidator v(out.str());
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(),
            (std::vector<std::string>{"hello", "tree", "end", "tree", "halt"}));
  EXPECT_EQ(v.messages()[3].uint("continues"), 1u);
  EXPECT_EQ(v.messages()[3].uint("tick"), 1u);
  EXPECT_EQ(v.messages()[4].uint("tick"), 1u);
  EXPECT_EQ(changesText(v.messages()[4]), "1:Success>Idle ");
  EXPECT_EQ(v.state(), realStatuses(built.value()));
}

TEST(Protocol, HaltThatThrowsEndsTheRunSilently) {
  Harness h(R"({ "root": { "type": "Sequence", "children": [
      { "type": "Ok", "name": "a" }, { "type": "ThrowsOnHalt", "name": "b" } ] } })");
  h.producer->tickOnce();
  const std::string before = h.out.str();
  EXPECT_THROW(h.producer->halt(), std::runtime_error);
  EXPECT_EQ(h.out.str(), before);
  EXPECT_FALSE(h.producer->runActive());

  // The next tick starts a continuation run whose tree carries the state left
  // by the partial halt.
  h.producer->tickOnce();
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree", "tick",
                                                 "tree", "tick"}));
  EXPECT_EQ(v.messages()[3].uint("continues"), 1u);
  EXPECT_EQ(v.state(), realStatuses(h.tree));
}

//--------------------------------------------------------------------
// Runs.

TEST(Protocol, EndRunAndContinuationRuns) {
  Harness h(kTree);
  h.producer->endRun();  // no run: no-op
  h.producer->tickOnce();
  h.clock.advance(std::chrono::milliseconds(5));
  h.producer->tickOnce();
  h.producer->endRun();
  EXPECT_FALSE(h.producer->runActive());
  h.producer->endRun();  // already ended: no-op
  h.clock.advance(std::chrono::milliseconds(5));
  h.producer->tickOnce();  // a continuation run
  EXPECT_EQ(h.producer->run(), 2u);
  h.producer->beginRun();  // ends run 2 first
  EXPECT_EQ(h.producer->run(), 3u);
  EXPECT_TRUE(h.producer->runActive());

  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(),
            (std::vector<std::string>{"hello", "tree", "tick", "tick", "end",
                                      "tree", "tick", "end", "tree"}));
  const auto& m = v.messages();
  EXPECT_EQ(m[4].uint("run"), 1u);
  EXPECT_EQ(m[4].uint("tick"), 2u);
  EXPECT_EQ(m[4].str("reason"), "stopped");
  EXPECT_FALSE(m[4].has("time_ns"));
  EXPECT_FALSE(m[4].has("changes"));
  EXPECT_EQ(m[5].uint("run"), 2u);
  EXPECT_EQ(m[5].uint("continues"), 1u);
  EXPECT_EQ(m[5].uint("tick"), 2u);
  EXPECT_EQ(m[5].uint("time_ns"), 5'000'000u);
  EXPECT_EQ(m[6].uint("tick"), 3u);
  EXPECT_EQ(m[6].uint("time_ns"), 10'000'000u);
  EXPECT_EQ(m[7].uint("run"), 2u);
  EXPECT_EQ(m[7].str("reason"), "stopped");
  EXPECT_EQ(m[8].uint("run"), 3u);
  EXPECT_EQ(m[8].uint("continues"), 2u);
  EXPECT_EQ(v.state(), realStatuses(h.tree));
}

TEST(Protocol, SnapshotIsAResyncTreeOfTheActiveRun) {
  Harness h(kTree);
  EXPECT_FALSE(h.producer->snapshot());
  EXPECT_EQ(LogValidator(h.out.str()).types(),
            std::vector<std::string>{"hello"});

  h.producer->tickOnce();
  EXPECT_TRUE(h.producer->snapshot());
  h.producer->tickOnce();
  h.producer->endRun();
  EXPECT_FALSE(h.producer->snapshot());
  h.producer->tickOnce();
  EXPECT_TRUE(h.producer->snapshot());

  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(),
            (std::vector<std::string>{"hello", "tree", "tick", "tree", "tick",
                                      "end", "tree", "tick", "tree"}));
  const auto& m = v.messages();
  EXPECT_EQ(m[3].uint("run"), 1u);
  EXPECT_EQ(m[3].uint("tick"), 1u);
  EXPECT_FALSE(m[3].has("continues"));
  EXPECT_EQ(m[8].uint("run"), 2u);
  EXPECT_EQ(m[8].uint("continues"), 1u);
}

//--------------------------------------------------------------------
// Observer fan-out.

namespace {
struct Recorder : TreeObserver {
  std::vector<std::tuple<std::size_t, Status, Status, std::uint64_t>> seen;
  void onStatusChange(const TreeNode& node, Status prev, Status next,
                      std::uint64_t tick) noexcept override {
    seen.emplace_back(node.index(), prev, next, tick);
  }
};
}  // namespace

TEST(Protocol, ForwardsEveryNotificationToTheHostObserver) {
  Harness h(kTree);
  Recorder host;
  h.producer->setObserver(&host);
  for (int i = 0; i < 4; ++i) {
    h.producer->tickOnce();
  }
  h.producer->tickOnce();  // a new cycle
  h.producer->halt();

  // The forwarded notifications are exactly the changes of the messages, with
  // the tick index of the message that carries them.
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  std::vector<std::tuple<std::size_t, Status, Status, std::uint64_t>> expected;
  const auto parse = [](const std::string& s) {
    for (Status st :
         {Status::Idle, Status::Running, Status::Success, Status::Failure}) {
      if (statusText(st) == s) {
        return st;
      }
    }
    return Status::Idle;
  };
  for (const Json& m : v.messages()) {
    yyjson_val* changes = m.get("changes");
    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(changes, idx, max, item) {
      expected.emplace_back(Json::uintOf(yyjson_arr_get(item, 0)),
                            parse(Json::strOf(yyjson_arr_get(item, 1))),
                            parse(Json::strOf(yyjson_arr_get(item, 2))),
                            m.uint("tick"));
    }
  }
  EXPECT_FALSE(expected.empty());
  EXPECT_EQ(host.seen, expected);

  h.producer->setObserver(nullptr);
  const std::size_t count = host.seen.size();
  h.producer->tickOnce();
  EXPECT_EQ(host.seen.size(), count);
}

//--------------------------------------------------------------------
// Construction and options.

TEST(Protocol, RejectsATreeWithoutARoot) {
  Tree empty;
  std::ostringstream out;
  JsonLinesWriter writer(out);
  EXPECT_THROW((Producer{empty, writer}), LogicError);
  EXPECT_TRUE(out.str().empty());
}

TEST(Protocol, HelloOmitsEmptyProducerAndSession) {
  Harness h(kTree);
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.messages().size(), 1u);
  EXPECT_FALSE(v.messages()[0].has("producer"));
  EXPECT_FALSE(v.messages()[0].has("session"));
}

TEST(Protocol, WallTimeOnTreeTickHaltEndWhenEnabled) {
  ProducerOptions options;
  options.wall = true;
  Harness h(kTree, options);
  h.producer->tickOnce();
  h.producer->halt();
  h.producer->endRun();
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(),
            (std::vector<std::string>{"hello", "tree", "tick", "halt", "end"}));
  EXPECT_FALSE(v.messages()[0].has("wall"));
  for (std::size_t i = 1; i < v.messages().size(); ++i) {
    yyjson_val* wall = v.messages()[i].get("wall");
    ASSERT_TRUE(yyjson_is_obj(wall)) << i;
    // After 2023-11 and before 2100.
    EXPECT_GT(Json::uintOf(yyjson_obj_get(wall, "sec")), 1'700'000'000u);
    EXPECT_LT(Json::uintOf(yyjson_obj_get(wall, "sec")), 4'102'444'800u);
    EXPECT_LE(Json::uintOf(yyjson_obj_get(wall, "nsec")), 999'999'999u);
  }
}

TEST(Protocol, WallTimeSplitsSecondsAndRejectsPreEpochTimes) {
  const std::optional<WallTime> w =
      toWallTime(std::chrono::nanoseconds(1'500'000'001));
  ASSERT_TRUE(w.has_value());
  EXPECT_EQ(w->sec, 1);
  EXPECT_EQ(w->nsec, 500'000'001);
  EXPECT_EQ(toWallTime(std::chrono::nanoseconds(0))->sec, 0);
  EXPECT_FALSE(toWallTime(std::chrono::nanoseconds(-1)).has_value());
}

//--------------------------------------------------------------------
// Encoding and the JSON Lines writer.

TEST(Protocol, StringsAreEscapedAndMadeValidUtf8) {
  // Names straight from a definition: arbitrary bytes.
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"quote\"and\nnewline\\", "quote\"and\nnewline\\"},
      {"caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80 \xF4\x8F\xBF\xBF",
       "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80 \xF4\x8F\xBF\xBF"},
      {"\xED\x9F\xBF\xEE\x80\x80\xE1\x80\x80\xF1\x80\x80\x80",
       "\xED\x9F\xBF\xEE\x80\x80\xE1\x80\x80\xF1\x80\x80\x80"},
      {"a\xFF"
       "b",
       "a\xEF\xBF\xBD"
       "b"},                                                     // invalid byte
      {"\xC0\xAF", "\xEF\xBF\xBD\xEF\xBF\xBD"},                  // overlong
      {"\xE0\x80\x80", "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD"},  // overlong
      {"\xED\xA0\x80", "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD"},  // surrogate
      {"\xF4\x90\x80\x80",  // above U+10FFFF
       "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD"},
      {"\xE2\x82(", "\xEF\xBF\xBD\xEF\xBF\xBD("},  // bad continuation
      {"end\xC3", "end\xEF\xBF\xBD"},              // truncated
  };
  ActionTreeFactory factory;
  registerNodes(factory);
  NodeDef root;
  root.type = "Sequence";
  root.name = "main";
  for (const auto& c : cases) {
    NodeDef leaf;
    leaf.type = "Ok";
    leaf.name = c.first;
    leaf.ports["k\n"] = c.first;
    root.children.push_back(leaf);
  }
  Result<Tree> built = factory.createTreeFromDefinition(root);
  ASSERT_TRUE(built.hasValue()) << built.error();
  std::ostringstream out;
  JsonLinesWriter writer(out);
  Producer producer(built.value(), writer);
  producer.beginRun();

  // hello and tree: exactly two lines, so no raw newline inside a message.
  const std::string text = out.str();
  std::size_t newlines = 0;
  for (char c : text) {
    newlines += c == '\n' ? 1 : 0;
  }
  EXPECT_EQ(newlines, 2u);
  LogValidator v(text);
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree"}));
  yyjson_val* nodes = v.messages()[1].get("nodes");  // read back as UTF-8
  for (std::size_t i = 0; i < cases.size(); ++i) {
    yyjson_val* n = yyjson_arr_get(nodes, i + 1);
    EXPECT_EQ(Json::strOf(yyjson_obj_get(n, "name")), cases[i].second) << i;
    EXPECT_EQ(Json::strOf(yyjson_obj_get(yyjson_obj_get(n, "ports"), "k\n")),
              cases[i].second)
        << i;
  }
}

namespace {
// A stream buffer that rejects every write.
class FailingBuf : public std::streambuf {
 protected:
  int_type overflow(int_type) override { return traits_type::eof(); }
};
}  // namespace

TEST(Protocol, JsonLinesWriterTerminatesLinesAndStopsAfterAFailure) {
  std::ostringstream out;
  JsonLinesWriter writer(out);
  writer.onMessage(R"({"type":"x"})");
  EXPECT_EQ(out.str(), "{\"type\":\"x\"}\n");
  EXPECT_FALSE(writer.failed());

  out.setstate(std::ios::badbit);
  writer.onMessage(R"({"type":"y"})");
  EXPECT_TRUE(writer.failed());
  out.clear();  // even if the stream recovers, the file has a gap now
  writer.onMessage(R"({"type":"z"})");
  EXPECT_EQ(out.str(), "{\"type\":\"x\"}\n");

  // A stream whose buffer fails, without and with exceptions enabled.
  FailingBuf buf;
  std::ostream quiet(&buf);
  JsonLinesWriter quiet_writer(quiet);
  quiet_writer.onMessage("{}");
  EXPECT_TRUE(quiet_writer.failed());

  std::ostream loud(&buf);
  loud.exceptions(std::ios::badbit);
  JsonLinesWriter loud_writer(loud);
  loud_writer.onMessage("{}");  // the stream throws; the writer must not
  EXPECT_TRUE(loud_writer.failed());
}

// A sink can be any MessageSink: the producer hands it whole objects.
TEST(Protocol, CustomSinkReceivesWholeMessages) {
  struct Collect : MessageSink {
    std::vector<std::string> messages;
    void onMessage(std::string_view json) noexcept override {
      messages.emplace_back(json);
    }
  } sink;
  Tree tree = build(kTree);
  Producer producer(tree, sink);
  producer.tickOnce();
  ASSERT_EQ(sink.messages.size(), 3u);
  for (const auto& m : sink.messages) {
    EXPECT_EQ(m.front(), '{');
    EXPECT_EQ(m.back(), '}');
  }
}

//--------------------------------------------------------------------
// The validator itself: a valid hand-written log passes, and each violation
// of a consumer rule or producer invariant is caught.

TEST(Protocol, LogValidatorAcceptsValidAndRejectsInvalidLogs) {
  const std::string hello = R"({"type":"hello","protocol":1})"
                            "\n";
  const std::string tree =
      R"({"type":"tree","run":1,"tick":0,"time_ns":0,"nodes":[)"
      R"({"index":0,"parent":null,"type":"Sequence","name":"m","category":"Control","status":"Idle"},)"
      R"({"index":1,"parent":0,"type":"SubTree","name":"s","category":"Decorator","status":"Idle"},)"
      R"({"index":2,"parent":1,"type":"A","name":"a","category":"Leaf","status":"Idle","ports":{"p":"1"}}]})"
      "\n";
  const std::string tick1 =
      R"({"type":"tick","run":1,"tick":1,"time_ns":5,"result":"Running","changes":[[2,"Idle","Running"],[1,"Idle","Running"],[0,"Idle","Running"]]})"
      "\n";
  const std::string valid =
      hello + tree + tick1 +
      R"({"type":"halt","run":1,"tick":1,"changes":[[2,"Running","Idle"],[1,"Running","Idle"],[0,"Running","Idle"]]})"
      "\n"
      R"({"type":"end","run":1,"tick":1,"reason":"stopped"})"
      "\n";
  {
    LogValidator v(valid);
    EXPECT_VALID(v);
    EXPECT_EQ(v.state(), (std::vector<std::string>{"Idle", "Idle", "Idle"}));
  }

  const auto replace = [](std::string s, const std::string& from,
                          const std::string& to) {
    const std::size_t at = s.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    return s.replace(at, from.size(), to);
  };
  // A resync after tick1: same structure, the reconstructed statuses.
  const std::string resync = replace(
      replace(replace(replace(tree, R"("tick":0,"time_ns":0)",
                              R"("tick":1,"time_ns":5)"),
                      R"("name":"m","category":"Control","status":"Idle")",
                      R"("name":"m","category":"Control","status":"Running")"),
              R"("name":"s","category":"Decorator","status":"Idle")",
              R"("name":"s","category":"Decorator","status":"Running")"),
      R"("name":"a","category":"Leaf","status":"Idle")",
      R"("name":"a","category":"Leaf","status":"Running")");
  {
    LogValidator v(hello + tree + tick1 + resync);
    EXPECT_VALID(v);
  }
  // Valid child counts, but node 4's parent (1) is neither node 3 nor an
  // ancestor of node 3: only the pre-order rule catches it.
  const std::string not_pre_order =
      hello +
      R"({"type":"tree","run":1,"tick":0,"time_ns":0,"nodes":[)"
      R"({"index":0,"parent":null,"type":"C","name":"c0","category":"Control","status":"Idle"},)"
      R"({"index":1,"parent":0,"type":"C","name":"c1","category":"Control","status":"Idle"},)"
      R"({"index":2,"parent":1,"type":"L","name":"l2","category":"Leaf","status":"Idle"},)"
      R"({"index":3,"parent":0,"type":"L","name":"l3","category":"Leaf","status":"Idle"},)"
      R"({"index":4,"parent":1,"type":"L","name":"l4","category":"Leaf","status":"Idle"}]})"
      "\n";

  struct Case {
    const char* what;
    std::string log;
    const char* error;  // a substring of the expected violation
  };
  const std::vector<Case> invalid = {
      {"no trailing newline", valid.substr(0, valid.size() - 1),
       "does not end with a newline"},
      {"first is not hello", tree + tick1, "the first message is not hello"},
      {"wrong protocol", replace(valid, R"("protocol":1)", R"("protocol":2)"),
       "hello.protocol is not 1"},
      {"tick without tree", hello + tick1, "without that run's tree"},
      {"tick skips",
       replace(valid, R"("tick":1,"time_ns":5)", R"("tick":2,"time_ns":5)"),
       "tick is not last + 1"},
      {"previous mismatch",
       replace(valid, R"([2,"Idle","Running"])", R"([2,"Success","Running"])"),
       "change previous status differs"},
      {"root != result",
       replace(valid, R"("result":"Running")", R"("result":"Success")"),
       "root status != result"},
      {"result Idle",
       replace(valid, R"("result":"Running")", R"("result":"Idle")"),
       "tick.result Idle"},
      {"missing changes",
       hello + tree +
           R"({"type":"tick","run":1,"tick":1,"time_ns":5,"result":"Running"})"
           "\n",
       "changes is not an array"},
      {"prev == next",
       replace(valid, R"([2,"Idle","Running"])", R"([2,"Idle","Idle"])"),
       "malformed change"},
      {"index out of range",
       replace(valid, R"([2,"Idle","Running"])", R"([3,"Idle","Running"])"),
       "malformed change"},
      {"not pre-order", not_pre_order, "not a valid pre-order"},
      {"SubTree ports",
       replace(
           valid, R"("name":"s","category":"Decorator","status":"Idle")",
           R"("name":"s","category":"Decorator","status":"Idle","ports":{"x":"y"})"),
       "SubTree ports"},
      {"non-string port", replace(valid, R"({"p":"1"})", R"({"p":1})"),
       "a port value is not a string"},
      {"duplicate port", replace(valid, R"({"p":"1"})", R"({"p":"1","p":"2"})"),
       "duplicate key p"},
      {"duplicate field",
       replace(valid, R"("tick":1,"time_ns":5,)",
               R"("tick":1,"tick":1,"time_ns":5,)"),
       "duplicate key tick"},
      {"empty name", replace(valid, R"("name":"a")", R"("name":"")"),
       "empty name"},
      {"index mismatch", replace(valid, R"("index":1,)", R"("index":5,)"),
       "index != position"},
      {"halt tick",
       replace(valid, R"("type":"halt","run":1,"tick":1)",
               R"("type":"halt","run":1,"tick":0)"),
       "halt.tick != last tick"},
      {"stopped tick",
       replace(valid, R"("tick":1,"reason":"stopped")",
               R"("tick":2,"reason":"stopped")"),
       "end(stopped).tick != last"},
      {"message after end", valid + tick1, "message after the run's end"},
      {"new run not at 0",
       valid + replace(tree, R"("run":1,"tick":0)", R"("run":2,"tick":1)"),
       "a new run's tree is not at tick 0"},
      {"wrong continues",
       valid + replace(tree, R"("run":1,"tick":0)",
                       R"("run":2,"tick":1,"continues":5)"),
       "continues != run - 1"},
      {"run jumps",
       valid + replace(tree, R"("run":1,"tick":0)", R"("run":3,"tick":0)"),
       "tree run is not current + 1"},
      {"resync statuses",
       hello + tree + tick1 +
           replace(tree, R"("tick":0,"time_ns":0)", R"("tick":1,"time_ns":5)"),
       "resync statuses differ"},
      {"resync structure",
       hello + tree + tick1 + replace(resync, R"("name":"a")", R"("name":"b")"),
       "resync structure differs"},
      {"resync continues",
       hello + tree + tick1 +
           replace(resync, R"("run":1,)", R"("run":1,"continues":0,)"),
       "resync continues differs"},
      {"time decreases",
       hello + tree + tick1 +
           R"({"type":"tick","run":1,"tick":2,"time_ns":4,"result":"Running","changes":[]})"
           "\n",
       "time_ns decreased"},
      {"error end tick",
       hello + tree +
           R"({"type":"end","run":1,"tick":0,"time_ns":0,"reason":"error"})"
           "\n",
       "end(error).tick != last+1"},
      {"leaf with a child",
       replace(valid, R"("type":"SubTree","name":"s","category":"Decorator")",
               R"("type":"B","name":"s","category":"Leaf")"),
       "does not fit Leaf"},
      // Stricter than the spec, which has a consumer ignore a malformed wall:
      // this producer must never write one.
      {"bad wall",
       replace(valid, R"("tick":1,"time_ns":5,)",
               R"("tick":1,"time_ns":5,"wall":{"sec":1,"nsec":1000000000},)"),
       "wall.nsec"},
  };
  for (const Case& c : invalid) {
    const std::string errors = LogValidator(c.log).errorText();
    EXPECT_NE(errors.find(c.error), std::string::npos)
        << c.what << ": expected \"" << c.error << "\", got:\n"
        << errors;
  }
}

//--------------------------------------------------------------------
// Constructor preconditions.

TEST(Protocol, RejectsATreeThatHasAlreadyTicked) {
  Tree tree = build(kTree);
  tree.tickOnce();
  std::ostringstream out;
  JsonLinesWriter writer(out);
  // A run 1 at tick > 0 without "continues" would break the spec.
  EXPECT_THROW((Producer{tree, writer}), LogicError);
  EXPECT_TRUE(out.str().empty());
}

TEST(Protocol, RejectsAHandAssembledTreeThatIsNotItsOwnPreOrder) {
  std::ostringstream out;
  JsonLinesWriter writer(out);

  // A child the tree does not own.
  Bag bag;
  auto* foreign = bag.add<Scripted>("foreign", cfg());
  Tree with_foreign;
  auto* seq = static_cast<ControlNode*>(
      with_foreign.own(std::make_unique<SequenceNode>("seq", cfg())));
  seq->addChild(foreign);
  with_foreign.setRoot(seq);
  EXPECT_THROW((Producer{with_foreign, writer}), LogicError);

  // The same child twice (it would get two parents).
  Tree twice;
  auto* seq2 = static_cast<ControlNode*>(
      twice.own(std::make_unique<SequenceNode>("seq", cfg())));
  TreeNode* leaf = twice.own(std::make_unique<Scripted>("leaf", cfg()));
  seq2->addChild(leaf);
  seq2->addChild(leaf);
  twice.setRoot(seq2);
  EXPECT_THROW((Producer{twice, writer}), LogicError);

  // A node the root never reaches (it would be emitted with a null parent).
  Tree unreached;
  TreeNode* a = unreached.own(std::make_unique<Scripted>("a", cfg()));
  unreached.own(std::make_unique<Scripted>("b", cfg()));
  unreached.setRoot(a);
  EXPECT_THROW((Producer{unreached, writer}), LogicError);

  // A root that is not node 0.
  Tree late_root;
  late_root.own(std::make_unique<Scripted>("a", cfg()));
  TreeNode* b = late_root.own(std::make_unique<Scripted>("b", cfg()));
  late_root.setRoot(b);
  EXPECT_THROW((Producer{late_root, writer}), LogicError);

  EXPECT_TRUE(out.str().empty());
}

TEST(Protocol, PortNamesThatCollideAfterUtf8RepairAreEmittedOnce) {
  ActionTreeFactory factory;
  registerNodes(factory);
  NodeDef root;
  root.type = "Ok";
  root.name = "leaf";
  root.ports["a\xFF"] = "2";
  root.ports["a\xFE"] = "1";
  root.ports["b"] = "3";
  Result<Tree> built = factory.createTreeFromDefinition(root);
  ASSERT_TRUE(built.hasValue()) << built.error();
  std::ostringstream out;
  JsonLinesWriter writer(out);
  Producer producer(built.value(), writer);
  producer.beginRun();
  LogValidator v(out.str());
  EXPECT_VALID(v);  // includes the duplicate-key check
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree"}));
  yyjson_val* ports =
      yyjson_obj_get(yyjson_arr_get(v.messages()[1].get("nodes"), 0), "ports");
  ASSERT_EQ(yyjson_obj_size(ports), 2u);
  EXPECT_EQ(Json::strOf(yyjson_obj_get(ports, "a\xEF\xBF\xBD")), "1");
  EXPECT_EQ(Json::strOf(yyjson_obj_get(ports, "b")), "3");
}

//--------------------------------------------------------------------
// More scenarios.

TEST(Protocol, HaltOutsideARunWithALatchedRootSendsTreeThenEmptyHalt) {
  // RunOnce keeps its terminal status across halt: the halt changes nothing,
  // but the mirror is not all Idle, so it is driving outside a run.
  Harness h(R"({ "root": { "type": "RunOnce", "name": "once",
                           "children": [ { "type": "Ok", "name": "a" } ] } })");
  EXPECT_EQ(h.producer->tickOnce(), Status::Success);
  h.producer->endRun();
  h.producer->halt();
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree", "tick", "end",
                                                 "tree", "halt"}));
  EXPECT_EQ(v.messages()[4].uint("run"), 2u);
  EXPECT_EQ(v.messages()[4].uint("continues"), 1u);
  EXPECT_EQ(v.messages()[5].uint("tick"), 1u);
  EXPECT_EQ(changesText(v.messages()[5]), "");
  EXPECT_EQ(v.state(), realStatuses(h.tree));
}

TEST(Protocol, ErrorTickAfterNormalTicks) {
  int calls = 0;
  ActionTreeFactory factory;
  registerNodes(factory);
  factory.registerSimpleAction("FailsThird", [&calls](TreeNode&) {
    return ++calls < 3 ? Status::Running : Status::Idle;  // Idle: a bug
  });
  // ReactiveSequence re-ticks "first" every tick, so the throwing tick has a
  // change before the exception.
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "ReactiveSequence", "name": "main", "children": [
      { "type": "Ok", "name": "first" }, { "type": "FailsThird" } ] } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  ManualClock clock;
  built.value().setClock(&clock);
  std::ostringstream out;
  JsonLinesWriter writer(out);
  Producer producer(built.value(), writer);
  producer.tickOnce();
  clock.advance(std::chrono::milliseconds(3));
  producer.tickOnce();
  clock.advance(std::chrono::milliseconds(3));
  EXPECT_THROW(producer.tickOnce(), LogicError);

  LogValidator v(out.str());
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(),
            (std::vector<std::string>{"hello", "tree", "tick", "tick", "end"}));
  const Json& end = v.messages()[4];
  EXPECT_EQ(end.uint("tick"), 3u);  // last tick (2) + 1
  EXPECT_EQ(end.uint("time_ns"), 6'000'000u);
  EXPECT_EQ(end.str("reason"), "error");
  EXPECT_EQ(changesText(end), "1:Idle>Success ");
}

TEST(Protocol, ANodeCanChangeSeveralTimesInOneTick) {
  ActionTreeFactory factory;
  registerNodes(factory);
  factory.registerSimpleCondition("Holds",
                                  [](TreeNode&) { return Status::Success; });
  // The Running child makes ReactiveSequence halt the condition every tick,
  // so the condition goes Idle -> Success -> Idle within each tick.
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "ReactiveSequence", "name": "main", "children": [
      { "type": "Holds", "name": "guard" },
      { "type": "Countdown", "name": "work", "ports": { "ticks": "5" } } ] } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  std::ostringstream out;
  JsonLinesWriter writer(out);
  Producer producer(built.value(), writer);
  producer.tickOnce();
  producer.tickOnce();
  LogValidator v(out.str());
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(),
            (std::vector<std::string>{"hello", "tree", "tick", "tick"}));
  EXPECT_EQ(changesText(v.messages()[2]),
            "1:Idle>Success 2:Idle>Running 1:Success>Idle 0:Idle>Running ");
  EXPECT_EQ(changesText(v.messages()[3]), "1:Idle>Success 1:Success>Idle ");
  EXPECT_EQ(v.state(), realStatuses(built.value()));
}

namespace {
// Forces Failure on the node named "target".
struct ForceFailure : PreTickHook {
  std::optional<Status> onPreTick(const TreeNode& node,
                                  std::uint64_t) noexcept override {
    if (node.name() == "target") {
      return Status::Failure;
    }
    return std::nullopt;
  }
};
}  // namespace

TEST(Protocol, AForcedResultFromAPreTickHookAppearsInChanges) {
  Harness h(R"({ "root": { "type": "Sequence", "name": "main", "children": [
      { "type": "Ok", "name": "target" }, { "type": "Ok", "name": "after" } ] } })");
  ForceFailure hook;
  h.tree.setPreTickHook(&hook);
  EXPECT_EQ(h.producer->tickOnce(), Status::Failure);
  LogValidator v = h.validate();
  EXPECT_VALID(v);
  ASSERT_EQ(v.types(), (std::vector<std::string>{"hello", "tree", "tick"}));
  EXPECT_EQ(v.messages()[2].str("result"), "Failure");
  // The forced Failure is an ordinary change (then the Sequence resets it).
  EXPECT_EQ(changesText(v.messages()[2]),
            "1:Idle>Failure 1:Failure>Idle 0:Idle>Failure ");
  EXPECT_EQ(v.state(), realStatuses(h.tree));
}
