#include "mlserve/executor.hpp"
#include <algorithm>

namespace mlserve {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<double, std::micro>(b - a).count();
}
Executor::BatchRunner adapt(Executor::Runner run) {
  if (!run)
    throw std::invalid_argument("runner required");
  return [run = std::move(run)](Executor::Batch &inputs) {
    Executor::Batch outputs;
    for (auto &input : inputs)
      outputs.push_back(run(input));
    return outputs;
  };
}
} // namespace
Executor::Executor(std::size_t workers, std::size_t capacity, Runner runner)
    : Executor(workers, capacity, adapt(std::move(runner)), 1,
               std::chrono::milliseconds(0)) {}

Executor::Executor(std::size_t workers, std::size_t capacity,
                   BatchRunner runner, std::size_t max_batch_size,
                   std::chrono::milliseconds delay)
    : capacity_(capacity), runner_(std::move(runner)),
      max_batch_size_(max_batch_size), delay_(delay) {
  if (workers == 0 || capacity == 0 || !runner_ || max_batch_size == 0 ||
      max_batch_size > 8 || delay.count() < 0 || delay.count() > 100)
    throw std::invalid_argument("invalid executor settings");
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
  available_.notify_all();
  return future;
}
void Executor::work() {
  for (;;) {
    std::vector<std::unique_ptr<Task>> tasks;
    Clock::time_point dequeued;
    {
      std::unique_lock lock(mutex_);
      available_.wait(lock, [this] { return closing_ || !queue_.empty(); });
      if (queue_.empty())
        return;
      // Oldest enqueue is the deadline anchor. Busy workers do not reset this
      // budget.
      while (!closing_ && !queue_.empty() && queue_.size() < max_batch_size_) {
        const auto deadline = queue_.front()->enqueued + delay_;
        if (Clock::now() >= deadline)
          break;
        available_.wait_until(lock, deadline, [this] {
          return closing_ || queue_.size() >= max_batch_size_;
        });
        // A peer can consume the front rows: recheck the surviving oldest
        // deadline.
      }
      if (queue_.empty())
        continue; // another worker may have consumed the pending rows
      const auto count = std::min(max_batch_size_, queue_.size());
      for (std::size_t i = 0; i < count; ++i) {
        tasks.push_back(std::move(queue_.front()));
        queue_.pop_front();
      }
      dequeued = Clock::now();
    }
    try {
      const auto begin = Clock::now();
      Batch inputs;
      inputs.reserve(tasks.size());
      for (auto &task : tasks)
        inputs.push_back(std::move(task->input));
      auto outputs = runner_(inputs);
      if (outputs.size() != tasks.size())
        throw std::runtime_error("batch output count mismatch");
      const auto end = Clock::now();
      for (std::size_t i = 0; i < tasks.size(); ++i) {
        auto &task = tasks[i];
        task->promise.set_value(
            {std::move(outputs[i]), elapsed(task->enqueued, dequeued),
             elapsed(begin, end),
             std::chrono::duration_cast<std::chrono::nanoseconds>(
                 begin.time_since_epoch())
                 .count(),
             std::chrono::duration_cast<std::chrono::nanoseconds>(
                 end.time_since_epoch())
                 .count(),
             tasks.size(), i});
      }
    } catch (...) {
      for (auto &task : tasks)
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
