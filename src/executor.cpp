#include "mlserve/executor.hpp"

namespace mlserve {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<double, std::micro>(b - a).count();
}
} // namespace
Executor::Executor(std::size_t workers, std::size_t capacity, Runner runner)
    : capacity_(capacity), runner_(std::move(runner)) {
  if (workers == 0 || capacity == 0 || !runner_)
    throw std::invalid_argument("positive worker/queue counts and a runner required");
  try {
    for (std::size_t i = 0; i < workers; ++i)
      workers_.emplace_back([this] { work(); });
  } catch (...) {
    close(); // partially constructed thread pools must join too
    throw;
  }
}
Executor::~Executor() { close(); }
std::future<Execution> Executor::submit(std::vector<float> input) {
  auto task = std::make_unique<Task>();
  task->input = std::move(input);
  auto future = task->promise.get_future();
  {
    std::lock_guard lock(mutex_);
    if (closing_)
      throw AdmissionRejected("executor closed");
    if (queue_.size() >= capacity_)
      throw AdmissionRejected("inference queue full");
    task->enqueued = Clock::now();
    queue_.push_back(std::move(task));
  }
  available_.notify_one();
  return future;
}
void Executor::work() {
  for (;;) {
    std::unique_ptr<Task> task;
    Clock::time_point dequeued;
    {
      std::unique_lock lock(mutex_);
      available_.wait(lock, [this] { return closing_ || !queue_.empty(); });
      if (queue_.empty())
        return;
      task = std::move(queue_.front());
      queue_.pop_front();
      dequeued = Clock::now();
    }
    try {
      const auto begin = Clock::now();
      auto logits = runner_(task->input);
      const auto end = Clock::now();
      task->promise.set_value(
          {std::move(logits), elapsed(task->enqueued, dequeued), elapsed(begin, end),
           std::chrono::duration_cast<std::chrono::nanoseconds>(begin.time_since_epoch()).count(),
           std::chrono::duration_cast<std::chrono::nanoseconds>(end.time_since_epoch()).count()});
    } catch (...) {
      task->promise.set_exception(std::current_exception());
    }
  }
}
void Executor::close() {
  std::call_once(close_once_, [this] {
    {
      std::lock_guard lock(mutex_);
      closing_ = true;
    }
    available_.notify_all();
    for (auto &worker : workers_)
      worker.join();
  });
}
} // namespace mlserve
