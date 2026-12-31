#include "mlserve/lifecycle.hpp"
#include <utility>

namespace mlserve {
Lifecycle::Lease::Lease(Lease &&other) noexcept
    : owner_(std::exchange(other.owner_, nullptr)), generation_(other.generation_) {}
Lifecycle::Lease::~Lease() {
  if (owner_)
    owner_->release();
}
std::optional<Lifecycle::Lease> Lifecycle::acquire() {
  std::lock_guard lock(mutex_);
  if (state_ != State::Ready)
    return std::nullopt;
  ++active_;
  return Lease(this, generation_);
}
void Lifecycle::release() {
  std::lock_guard lock(mutex_);
  --active_;
  if (active_ == 0) {
    if (state_ == State::Draining)
      state_ = State::Drained;
    changed_.notify_all();
  }
}
Lifecycle::Snapshot Lifecycle::snapshot() const {
  std::lock_guard lock(mutex_);
  return {state_, active_, generation_};
}
bool Lifecycle::wait_drained(std::unique_lock<std::mutex> &lock,
                             std::chrono::milliseconds timeout) {
  state_ = State::Draining;
  if (!changed_.wait_for(lock, timeout, [this] { return active_ == 0; }))
    return false;
  state_ = State::Drained;
  return true;
}
Lifecycle::Result Lifecycle::drain(std::chrono::milliseconds timeout) {
  std::unique_lock control(control_, std::try_to_lock);
  if (!control.owns_lock())
    return Result::Busy;
  std::unique_lock lock(mutex_);
  return wait_drained(lock, timeout) ? Result::Done : Result::Timeout;
}
Lifecycle::Result Lifecycle::resume() {
  std::unique_lock control(control_, std::try_to_lock);
  if (!control.owns_lock())
    return Result::Busy;
  std::lock_guard lock(mutex_);
  state_ = State::Ready;
  return Result::Done;
}
Lifecycle::Result Lifecycle::reload(std::chrono::milliseconds timeout,
                                    const std::function<void()> &install) {
  std::unique_lock control(control_, std::try_to_lock);
  if (!control.owns_lock())
    return Result::Busy;
  bool resume_after;
  {
    std::unique_lock lock(mutex_);
    resume_after = state_ == State::Ready;
    if (!wait_drained(lock, timeout))
      return Result::Timeout;
    state_ = State::Loading;
  }
  try {
    install();
  } catch (...) {
    std::lock_guard lock(mutex_);
    state_ = resume_after ? State::Ready : State::Drained;
    throw;
  }
  {
    std::lock_guard lock(mutex_);
    ++generation_;
    state_ = resume_after ? State::Ready : State::Drained;
  }
  return Result::Done;
}
const char *Lifecycle::name(State state) {
  switch (state) {
  case State::Ready:
    return "ready";
  case State::Draining:
    return "draining";
  case State::Drained:
    return "drained";
  case State::Loading:
    return "loading";
  }
  return "unknown";
}
} // namespace mlserve
