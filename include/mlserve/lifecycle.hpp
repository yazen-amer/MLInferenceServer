#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>

namespace mlserve {
// Reader admission gate. Resource access requires a Lease; control actions run
// only at quiescence. The owner must outlive its leases (serve's destruction order).
class Lifecycle {
public:
  enum class State { Ready, Draining, Drained, Loading };
  enum class Result { Done, Busy, Timeout };
  struct Snapshot {
    State state;
    std::size_t active;
    std::uint64_t generation;
  };
  class Lease {
  public:
    Lease(Lease &&other) noexcept;
    Lease(const Lease &) = delete;
    Lease &operator=(const Lease &) = delete;
    ~Lease();
    std::uint64_t generation() const { return generation_; }

  private:
    friend class Lifecycle;
    Lease(Lifecycle *owner, std::uint64_t generation) : owner_(owner), generation_(generation) {}
    Lifecycle *owner_;
    std::uint64_t generation_;
  };
  std::optional<Lease> acquire();
  Snapshot snapshot() const;
  Result drain(std::chrono::milliseconds timeout);
  Result resume();
  // install validates/warms/swaps resources. A throw restores prior admission
  // state and leaves generation unchanged; the callback must provide rollback.
  Result reload(std::chrono::milliseconds timeout, const std::function<void()> &install);
  static const char *name(State state);

private:
  void release();
  bool wait_drained(std::unique_lock<std::mutex> &lock, std::chrono::milliseconds timeout);
  mutable std::mutex mutex_;
  std::mutex control_;
  std::condition_variable changed_;
  State state_ = State::Ready;
  std::size_t active_ = 0;
  std::uint64_t generation_ = 1;
};
} // namespace mlserve
