#pragma once

// Monitor-protocol producer (protocol spec, v1): turns the status changes of
// one Tree into the messages of the monitoring stream / log format - hello,
// tree, tick, halt, end - and hands each message, as one compact JSON object
// text, to a MessageSink.
//
// Allocation: the producer serializes every message (and collects the status
// changes of a tick), so it allocates on the tick path. That is outside the
// core's allocation-free tick path; a host that needs a hard real-time tick
// does not attach a producer.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "actree/status.h"
#include "actree/tree.h"
#include "actree/tree_node.h"

namespace actree::protocol {

/// The protocol version this producer writes (hello.protocol).
inline constexpr std::uint64_t kProtocolVersion = 1;

/// Receives the producer's messages in stream order: one complete JSON object
/// text per call, without a trailing newline. `json` is valid only for the
/// duration of the call; a sink that defers the text must copy it. Called
/// synchronously on the tree thread, inside the producer's tickOnce()/halt()/
/// ..., so a sink that must not delay the tick (protocol spec "Ordering and
/// delivery") copies the text to a queue and returns. A sink must not call
/// back into the producer. A noexcept boundary: a sink must not throw.
class MessageSink {
 public:
  MessageSink() = default;
  MessageSink(const MessageSink&) = delete;
  MessageSink& operator=(const MessageSink&) = delete;
  MessageSink(MessageSink&&) = delete;
  MessageSink& operator=(MessageSink&&) = delete;
  virtual ~MessageSink() = default;

  virtual void onMessage(std::string_view json) noexcept = 0;
};

/// Log-file binding (JSON Lines): writes each message followed by '\n' and
/// flushes, synchronously on the tree thread - a convenience for hosts whose
/// tick period tolerates a local file write; a host that must never delay the
/// tick puts a queue between the producer and the file instead. The stream is
/// not owned and must outlive the writer; it should be a fresh file (the spec
/// forbids appending to an existing log). Once a write
/// fails the writer stops writing for good ("the log has no gaps": a producer
/// that cannot continue writing stops writing to that file), and failed()
/// reports it.
class JsonLinesWriter final : public MessageSink {
 public:
  explicit JsonLinesWriter(std::ostream& out) : out_(&out) {}

  void onMessage(std::string_view json) noexcept override;

  /// True once a write has failed; nothing is written after that.
  bool failed() const noexcept { return failed_; }

 private:
  std::ostream* out_;
  bool failed_ = false;
};

/// A wall-clock (UTC, Unix epoch) reading as the protocol's "wall" object.
struct WallTime {
  std::int64_t sec = 0;
  std::int32_t nsec = 0;  // 0..999999999
};

/// Splits a time since the Unix epoch into a WallTime; nullopt for a time
/// before the epoch (outside the protocol's range, so "wall" is omitted).
std::optional<WallTime> toWallTime(
    std::chrono::nanoseconds since_epoch) noexcept;

struct ProducerOptions {
  std::string producer;  // hello.producer; omitted when empty
  std::string session;   // hello.session; omitted when empty
  bool wall = false;     // add "wall" to every tree/tick/halt/end
};

/// The producer role for one Tree instance and one stream (protocol spec).
///
/// The host drives the tree through the producer - tickOnce() and halt()
/// instead of Tree::tickOnce() / Tree::halt() - so the producer knows the tick
/// boundaries and the root result. The constructor sends hello and installs
/// the producer as the tree's observer, replacing any observer already
/// installed on the tree (the core has one observer slot and no getter); the
/// destructor leaves the slot empty (nullptr), not restored. A host that needs
/// its own observer installs it with setObserver() here instead, and the
/// producer forwards (fans out) every notification to it.
///
/// The producer must be attached before the tree's first tick (precondition:
/// tree.tickIndex() == 0), so the first run is a new run at tick 0. v1
/// supports neither log rotation nor resuming a stream after a write failure:
/// a host that needs a new stream builds a new tree instance and attaches a
/// new producer to it (a new stream of a new instance).
///
/// Every member function is a tree-thread operation (core spec "Time"): call
/// it only from the thread that ticks the tree, never concurrently with a tick,
/// and never re-entrantly from a notification (the host observer) or from the
/// sink. While a producer is attached, the Tree must not be moved from,
/// move-assigned, or rebuilt, and nothing else may call Tree::setObserver (a
/// second producer on the same tree would replace this one in the tree's
/// single observer slot). Multiple consumers, per-consumer queues, dropping
/// and resync requests belong to the runner, not to this class: it writes one
/// complete stream. Serialization allocates; this component sits outside the
/// core's allocation-free tick path. An allocation failure while emitting
/// propagates as std::bad_alloc; the producer then stops emitting for good (a
/// producer that cannot keep writing stops writing), while tickOnce()/halt()
/// keep driving the tree.
///
/// Runs: run numbers start at 1. The first run observes a freshly attached
/// instance (no "continues"); every later run continues the same instance
/// ("continues" = previous run). A run starts with beginRun(), or implicitly
/// when tickOnce()/halt() would produce a message while no run is active.
class Producer final : public TreeObserver {
 public:
  /// The tree and the sink are not owned and must outlive the producer. The
  /// tree must be built (have a root), not yet ticked (tickIndex() == 0), and
  /// structured as the pre-order of its own nodes; otherwise LogicError.
  Producer(Tree& tree, MessageSink& sink, ProducerOptions options = {});
  ~Producer() override;

  Producer(const Producer&) = delete;
  Producer& operator=(const Producer&) = delete;
  Producer(Producer&&) = delete;
  Producer& operator=(Producer&&) = delete;

  /// Forwards every status notification to `observer` (not owned; nullptr
  /// removes it), after the producer has recorded it.
  void setObserver(TreeObserver* observer) noexcept {
    host_observer_ = observer;
  }

  /// Ends the active run ("stopped") if any, then starts a new run with a
  /// tree snapshot of the current state.
  void beginRun();

  /// Ticks the tree once and emits its tick message; returns the root status.
  /// Starts a run first if none is active. If the tick throws, emits an "end"
  /// with reason "error" (and the changes seen before the exception) instead
  /// of a tick, and rethrows.
  Status tickOnce();

  /// Halts the tree and emits the resulting halt message. Without an active
  /// run, a halt of an all-Idle tree emits nothing (and starts no run);
  /// otherwise a run is started first. An active run's halt that changes
  /// nothing emits nothing. If Tree::halt() throws (a user onHalted()), the
  /// partial changes cannot be expressed in v1 (an open question of the
  /// spec): the run ends without a message, the next run's tree carries the
  /// current state, and the exception propagates.
  void halt();

  /// Ends the active run with reason "stopped"; no-op without an active run.
  void endRun();

  /// Emits a resync tree (same run, current state) for the active run and
  /// returns true; returns false and emits nothing without an active run. Per
  /// the spec, send a resync only in answer to a resync request or after
  /// messages were dropped (the runner's concern).
  bool snapshot();

  /// The current (or last) run number; 0 before the first run.
  std::uint64_t run() const noexcept { return run_; }
  bool runActive() const noexcept { return run_active_; }

  // TreeObserver: records the change (status mirror and the change buffer of
  // the current operation) and forwards it to the host observer.
  void onStatusChange(const TreeNode& node, Status previous, Status next,
                      std::uint64_t tick_index) noexcept override;

 private:
  struct Change {
    std::size_t index = 0;
    Status previous = Status::Idle;
    Status next = Status::Idle;
  };

  enum class EndReason { Stopped, Error };

  bool mirrorAllIdle() const noexcept;
  // Builds one message with `build` and sends it - the single path to the
  // sink. After a failure (std::bad_alloc) every later emit is a no-op.
  template <typename Build>
  void emit(const char* type, Build build);
  void emitHello();
  void emitTree();
  void emitTick(Status result);
  void emitHalt();
  void emitEnd(EndReason reason, const char* message);
  void emitEndOnError(const char* message) noexcept;

  Tree* tree_;
  MessageSink* sink_;
  ProducerOptions options_;
  TreeObserver* host_observer_ = nullptr;

  std::vector<const TreeNode*> nodes_;  // index order
  std::vector<std::size_t> parent_;     // kNoParent for the root
  std::vector<Status> mirror_;          // last notified status per node
  // The status changes of the current tickOnce()/halt(), in notification
  // order. Reserved at construction (2 x node count) but allowed to grow: the
  // spec's bounded-buffer clause is conditional, and a complete log must not
  // drop, so this producer grows rather than drops.
  std::vector<Change> changes_;
  bool collecting_ = false;
  bool broken_ = false;  // a send failed: emit nothing more

  std::uint64_t run_ = 0;
  std::uint64_t continues_ = 0;  // 0: the active run is a new run
  bool run_active_ = false;
};

}  // namespace actree::protocol
