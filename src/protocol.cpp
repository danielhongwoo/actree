#include "actree/protocol.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <exception>
#include <limits>
#include <memory>
#include <new>
#include <ostream>
#include <string>
#include <utility>

#include "yyjson.h"

namespace actree::protocol {
namespace {

constexpr std::size_t kNoParent = std::numeric_limits<std::size_t>::max();
constexpr std::int64_t kNanosPerSecond = 1'000'000'000;

// The protocol's status and category strings (exhaustive switches, so a new
// enumerator is a compile-time warning rather than an out-of-bounds read).
const char* statusName(Status s) noexcept {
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
  return "Idle";  // unreachable: the switch is exhaustive
}

const char* categoryName(NodeCategory c) noexcept {
  switch (c) {
    case NodeCategory::Leaf:
      return "Leaf";
    case NodeCategory::Control:
      return "Control";
    case NodeCategory::Decorator:
      return "Decorator";
  }
  return "Leaf";  // unreachable: the switch is exhaustive
}

// One valid UTF-8 lead byte range: its sequence length and the allowed range
// of the second byte (which excludes overlong forms and surrogates).
struct Utf8Lead {
  unsigned char first = 0;
  unsigned char last = 0;
  std::size_t length = 0;
  unsigned char second_lo = 0;
  unsigned char second_hi = 0;
};

constexpr std::array<Utf8Lead, 8> kUtf8Leads = {
    Utf8Lead{0xC2, 0xDF, 2, 0x80, 0xBF}, Utf8Lead{0xE0, 0xE0, 3, 0xA0, 0xBF},
    Utf8Lead{0xE1, 0xEC, 3, 0x80, 0xBF}, Utf8Lead{0xED, 0xED, 3, 0x80, 0x9F},
    Utf8Lead{0xEE, 0xEF, 3, 0x80, 0xBF}, Utf8Lead{0xF0, 0xF0, 4, 0x90, 0xBF},
    Utf8Lead{0xF1, 0xF3, 4, 0x80, 0xBF}, Utf8Lead{0xF4, 0xF4, 4, 0x80, 0x8F},
};

// The length of the valid UTF-8 sequence starting at s[i], or 0 if the bytes
// there do not form one.
std::size_t utf8SequenceLength(std::string_view s, std::size_t i) noexcept {
  const auto byteAt = [&s](std::size_t k) {
    return static_cast<unsigned char>(s[k]);
  };
  const unsigned char lead = byteAt(i);
  if (lead < 0x80) {
    return 1;
  }
  for (const Utf8Lead& range : kUtf8Leads) {
    if (lead < range.first || lead > range.last) {
      continue;
    }
    if (s.size() - i < range.length || byteAt(i + 1) < range.second_lo ||
        byteAt(i + 1) > range.second_hi) {
      return 0;
    }
    for (std::size_t k = 2; k < range.length; ++k) {
      if (byteAt(i + k) < 0x80 || byteAt(i + k) > 0xBF) {
        return 0;
      }
    }
    return range.length;
  }
  return 0;
}

// The protocol requires valid UTF-8, but node names, port values and exception
// messages are arbitrary bytes: replace every invalid byte with U+FFFD.
std::string toValidUtf8(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size()) {
    const std::size_t length = utf8SequenceLength(s, i);
    if (length == 0) {
      out += "\xEF\xBF\xBD";
      ++i;
    } else {
      out.append(s.substr(i, length));
      i += length;
    }
  }
  return out;
}

// One message under construction: a yyjson mutable document whose root is an
// object. Every add records whether yyjson could allocate, so a failure is
// reported once, at write time.
class Message {
 public:
  explicit Message(const char* type)
      : doc_(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free),
        root_(doc_ ? yyjson_mut_obj(doc_.get()) : nullptr),
        ok_(root_ != nullptr) {
    if (ok_) {
      yyjson_mut_doc_set_root(doc_.get(), root_);
      addStr(root_, "type", type);
    }
  }

  yyjson_mut_val* root() const noexcept { return root_; }

  yyjson_mut_val* addObj(yyjson_mut_val* obj, const char* key) {
    return check(yyjson_mut_obj_add_obj(doc_.get(), obj, key));
  }
  yyjson_mut_val* addArr(yyjson_mut_val* obj, const char* key) {
    return check(yyjson_mut_obj_add_arr(doc_.get(), obj, key));
  }
  // Appends an empty object to `arr` and returns it.
  yyjson_mut_val* appendObj(yyjson_mut_val* arr) {
    return check(yyjson_mut_arr_add_obj(doc_.get(), arr));
  }
  // `key` and `value` must outlive the message (string literals).
  void addStr(yyjson_mut_val* obj, const char* key, const char* value) {
    ok_ = ok_ && yyjson_mut_obj_add_str(doc_.get(), obj, key, value);
  }
  // Copies `key` and `value` into the document, as valid UTF-8.
  void addText(yyjson_mut_val* obj, std::string_view key,
               std::string_view value) {
    const std::string k = toValidUtf8(key);
    const std::string v = toValidUtf8(value);
    yyjson_mut_val* key_val =
        yyjson_mut_strncpy(doc_.get(), k.data(), k.size());
    yyjson_mut_val* value_val =
        yyjson_mut_strncpy(doc_.get(), v.data(), v.size());
    ok_ = ok_ && yyjson_mut_obj_add(obj, key_val, value_val);
  }
  void addUint(yyjson_mut_val* obj, const char* key, std::uint64_t value) {
    ok_ = ok_ && yyjson_mut_obj_add_uint(doc_.get(), obj, key, value);
  }
  void addSint(yyjson_mut_val* obj, const char* key, std::int64_t value) {
    ok_ = ok_ && yyjson_mut_obj_add_sint(doc_.get(), obj, key, value);
  }
  void addNull(yyjson_mut_val* obj, const char* key) {
    ok_ = ok_ && yyjson_mut_obj_add_null(doc_.get(), obj, key);
  }

  // Appends [index, "prev", "next"] to `arr`.
  void appendChange(yyjson_mut_val* arr, std::size_t index, Status previous,
                    Status next) {
    yyjson_mut_val* item = check(yyjson_mut_arr_add_arr(doc_.get(), arr));
    ok_ = ok_ && yyjson_mut_arr_add_uint(doc_.get(), item, index) &&
          yyjson_mut_arr_add_str(doc_.get(), item, statusName(previous)) &&
          yyjson_mut_arr_add_str(doc_.get(), item, statusName(next));
  }

  // Serializes compactly (no newline) and hands the text to the sink. The
  // text lives only for the duration of the call.
  void send(MessageSink& sink) {
    std::size_t length = 0;
    // The buffer comes from the document's allocator and goes back to it.
    struct Free {
      yyjson_alc* alc;
      void operator()(char* p) const noexcept { alc->free(alc->ctx, p); }
    };
    std::unique_ptr<char, Free> text(
        ok_ ? yyjson_mut_write_opts(doc_.get(), YYJSON_WRITE_NOFLAG, &doc_->alc,
                                    &length, nullptr)
            : nullptr,
        Free{&doc_->alc});
    if (text == nullptr) {
      throw std::bad_alloc();  // OOM path: yyjson fails only on allocation
    }
    sink.onMessage(std::string_view(text.get(), length));
  }

 private:
  yyjson_mut_val* check(yyjson_mut_val* v) {
    ok_ = ok_ && v != nullptr;
    return v;
  }

  std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc_;
  yyjson_mut_val* root_ = nullptr;
  bool ok_ = false;
};

}  // namespace

//---------------------------------------------------------------------
void JsonLinesWriter::onMessage(std::string_view json) noexcept {
  if (failed_) {
    return;
  }
  try {
    out_->write(json.data(), static_cast<std::streamsize>(json.size()));
    out_->put('\n');
    out_->flush();
    failed_ = !*out_;
  } catch (...) {  // a stream with exceptions() enabled
    failed_ = true;
  }
}

std::optional<WallTime> toWallTime(
    std::chrono::nanoseconds since_epoch) noexcept {
  const std::int64_t ns = since_epoch.count();
  if (ns < 0) {
    return std::nullopt;
  }
  return WallTime{
      ns / kNanosPerSecond,
      static_cast<std::int32_t>(ns % kNanosPerSecond),
  };
}

//---------------------------------------------------------------------
Producer::Producer(Tree& tree, MessageSink& sink, ProducerOptions options)
    : tree_(&tree), sink_(&sink), options_(std::move(options)) {
  if (tree.root() == nullptr) {
    throw LogicError("Producer requires a built tree (no root)");
  }
  if (tree.tickIndex() != 0) {
    throw LogicError("Producer must be attached before the tree's first tick");
  }
  const std::size_t count = tree.nodes().size();
  nodes_.reserve(count);
  mirror_.reserve(count);
  for (const auto& node : tree.nodes()) {
    nodes_.push_back(node.get());
    mirror_.push_back(node->status());
  }
  // Parent indices from the structure (pre-order, iterative: no recursion).
  // A factory-built tree always passes the checks; they guard a hand-assembled
  // tree whose structure reaches a node this tree does not own.
  parent_.assign(count, kNoParent);
  std::vector<const TreeNode*> pending{tree.root()};
  while (!pending.empty()) {
    const TreeNode* node = pending.back();
    pending.pop_back();
    for (std::size_t i = 0; i < node->childCount(); ++i) {
      const TreeNode* child = node->child(i);
      const std::size_t child_index = child->index();
      if (child_index >= count || nodes_[child_index] != child ||
          parent_[child_index] != kNoParent) {
        throw LogicError("Producer: tree structure is not the pre-order of " +
                         std::string("its own nodes"));
      }
      parent_[child_index] = node->index();
      pending.push_back(child);
    }
  }
  // Every node but the root (index 0) must have been reached as a child, so
  // no non-root node is ever emitted with a null parent.
  const bool rooted = !nodes_.empty() && nodes_.front() == tree.root();
  if (!rooted ||
      std::count(parent_.begin() + 1, parent_.end(), kNoParent) != 0) {
    throw LogicError("Producer: a node is not reachable from the root at 0");
  }
  changes_.reserve(2 * count);

  // hello first: if it throws, the tree is left untouched (no observer).
  emitHello();
  tree.setObserver(this);
}

Producer::~Producer() {
  // A moved-from Tree (no root, no instrumentation) has nothing to detach.
  if (tree_->root() != nullptr) {
    tree_->setObserver(nullptr);
  }
}

// The change buffer may grow here; an allocation failure at this noexcept
// boundary terminates (coding guidelines 3.3).
// NOLINTNEXTLINE(bugprone-exception-escape)
void Producer::onStatusChange(const TreeNode& node, Status previous,
                              Status next, std::uint64_t tick_index) noexcept {
  const std::size_t index = node.index();
  assert(index < mirror_.size() && nodes_[index] == &node);
  mirror_[index] = next;
  if (collecting_) {
    changes_.push_back(Change{index, previous, next});
  }
  if (host_observer_ != nullptr) {
    host_observer_->onStatusChange(node, previous, next, tick_index);
  }
}

void Producer::beginRun() {
  if (run_active_) {
    endRun();
  }
  // Every run after the first observes the same instance again.
  continues_ = run_;
  ++run_;
  emitTree();
  run_active_ = true;  // only once the tree message is out
}

Status Producer::tickOnce() {
  if (!run_active_) {
    beginRun();  // driving outside a run starts a continuation run
  }
  changes_.clear();
  collecting_ = true;
  Status result = Status::Idle;
  try {
    result = tree_->tickOnce();
  } catch (const std::exception& e) {
    collecting_ = false;
    emitEndOnError(e.what());
    throw;
  } catch (...) {
    collecting_ = false;
    emitEndOnError(nullptr);
    throw;
  }
  collecting_ = false;
  emitTick(result);
  return result;
}

void Producer::halt() {
  if (!run_active_ && mirrorAllIdle()) {
    tree_->halt();  // produces no change, hence no message and no run
    return;
  }
  const bool started = !run_active_;
  if (started) {
    beginRun();  // the snapshot is the state before the halt
  }
  changes_.clear();
  collecting_ = true;
  try {
    tree_->halt();
  } catch (...) {
    collecting_ = false;
    run_active_ = false;  // see the header: the run ends without a message
    throw;
  }
  collecting_ = false;
  // A halt that changes nothing may be omitted, except right after the tree
  // of a run it started (driving outside a run must produce its message).
  if (started || !changes_.empty()) {
    emitHalt();
  }
}

// The error end must not replace the tree's own exception: an allocation
// failure while building it is swallowed (the run is over either way) and the
// original exception propagates.
void Producer::emitEndOnError(const char* message) noexcept {
  try {
    emitEnd(EndReason::Error, message);
  } catch (...) {  // OOM path: std::bad_alloc only, nothing else throws here
    run_active_ = false;
  }
}

void Producer::endRun() {
  if (run_active_) {
    emitEnd(EndReason::Stopped, nullptr);
  }
}

bool Producer::snapshot() {
  if (!run_active_) {
    return false;
  }
  emitTree();
  return true;
}

bool Producer::mirrorAllIdle() const noexcept {
  return std::all_of(mirror_.begin(), mirror_.end(),
                     [](Status s) { return s == Status::Idle; });
}

//---------------------------------------------------------------------
// Message builders. Each common header field is added in the spec's order.

namespace {
void addWall(Message& msg, bool enabled) {
  if (!enabled) {
    return;
  }
  const std::optional<WallTime> wall =
      toWallTime(std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()));
  if (wall) {
    yyjson_mut_val* obj = msg.addObj(msg.root(), "wall");
    msg.addSint(obj, "sec", wall->sec);
    msg.addSint(obj, "nsec", wall->nsec);
  }
}
}  // namespace

template <typename Build>
void Producer::emit(const char* type, Build build) {
  if (!broken_) {
    broken_ = true;  // stays set if building or sending throws std::bad_alloc
    Message msg(type);
    build(msg);
    msg.send(*sink_);
    broken_ = false;
  }
}

void Producer::emitHello() {
  emit("hello", [this](Message& msg) {
    msg.addUint(msg.root(), "protocol", kProtocolVersion);
    if (!options_.producer.empty()) {
      msg.addText(msg.root(), "producer", options_.producer);
    }
    if (!options_.session.empty()) {
      msg.addText(msg.root(), "session", options_.session);
    }
  });
}

void Producer::emitTree() {
  emit("tree", [this](Message& msg) {
    yyjson_mut_val* root = msg.root();
    msg.addUint(root, "run", run_);
    msg.addUint(root, "tick", tree_->tickIndex());
    msg.addSint(root, "time_ns", tree_->tickTime().count());
    if (continues_ != 0) {
      msg.addUint(root, "continues", continues_);
    }
    addWall(msg, options_.wall);
    yyjson_mut_val* nodes = msg.addArr(root, "nodes");
    // Port names after the UTF-8 repair, which can make two names equal.
    std::vector<std::pair<std::string, std::string_view>> ports;
    for (std::size_t i = 0; i < nodes_.size(); ++i) {
      const TreeNode& node = *nodes_[i];
      yyjson_mut_val* elem = msg.appendObj(nodes);
      msg.addUint(elem, "index", i);
      if (parent_[i] == kNoParent) {
        msg.addNull(elem, "parent");
      } else {
        msg.addUint(elem, "parent", parent_[i]);
      }
      msg.addText(elem, "type", node.registrationId());
      msg.addText(elem, "name", node.name());
      msg.addStr(elem, "category", categoryName(node.category()));
      msg.addStr(elem, "status", statusName(mirror_[i]));
      if (!node.config().ports.empty()) {
        // Sorted, so the same tree always serializes the same way; a repaired
        // name equal to the previous one is skipped (keep the first), since a
        // duplicate key is a violation.
        ports.clear();
        for (const auto& [name, value] : node.config().ports) {
          ports.emplace_back(toValidUtf8(name), value);
        }
        std::sort(ports.begin(), ports.end());
        yyjson_mut_val* obj = msg.addObj(elem, "ports");
        const std::string* previous = nullptr;
        for (const auto& [name, value] : ports) {
          if (previous == nullptr || *previous != name) {
            msg.addText(obj, name, value);
          }
          previous = &name;
        }
      }
    }
  });
}

void Producer::emitTick(Status result) {
  emit("tick", [this, result](Message& msg) {
    yyjson_mut_val* root = msg.root();
    msg.addUint(root, "run", run_);
    msg.addUint(root, "tick", tree_->tickIndex());
    msg.addSint(root, "time_ns", tree_->tickTime().count());
    addWall(msg, options_.wall);
    msg.addStr(root, "result", statusName(result));
    yyjson_mut_val* changes = msg.addArr(root, "changes");
    for (const Change& c : changes_) {
      msg.appendChange(changes, c.index, c.previous, c.next);
    }
  });
}

void Producer::emitHalt() {
  emit("halt", [this](Message& msg) {
    yyjson_mut_val* root = msg.root();
    msg.addUint(root, "run", run_);
    msg.addUint(root, "tick", tree_->tickIndex());
    addWall(msg, options_.wall);
    yyjson_mut_val* changes = msg.addArr(root, "changes");
    for (const Change& c : changes_) {
      msg.appendChange(changes, c.index, c.previous, c.next);
    }
  });
}

void Producer::emitEnd(EndReason reason, const char* message) {
  // The run is over whatever happens to the message.
  run_active_ = false;
  emit("end", [this, reason, message](Message& msg) {
    const bool error = reason == EndReason::Error;
    yyjson_mut_val* root = msg.root();
    msg.addUint(root, "run", run_);
    msg.addUint(root, "tick", tree_->tickIndex());
    if (error) {
      msg.addSint(root, "time_ns", tree_->tickTime().count());
    }
    addWall(msg, options_.wall);
    msg.addStr(root, "reason", error ? "error" : "stopped");
    if (message != nullptr) {
      msg.addText(root, "message", message);
    }
    if (error && !changes_.empty()) {
      yyjson_mut_val* changes = msg.addArr(root, "changes");
      for (const Change& c : changes_) {
        msg.appendChange(changes, c.index, c.previous, c.next);
      }
    }
  });
}

}  // namespace actree::protocol
