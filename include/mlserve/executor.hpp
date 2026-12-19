#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace mlserve {
struct Execution {
  std::vector<float> logits;
  double queue_wait_us;
  double engine_us;
  std::int64_t start_ns;
  std::int64_t end_ns;
  std::size_t batch_size = 1;
  std::size_t batch_index = 0;
};
class AdmissionRejected : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};
// One bounded FIFO and fixed workers. Runner never runs under the queue mutex.
class Executor {
public:
  using Runner = std::function<std::vector<float>(std::vector<float> &)>;
  using Batch = std::vector<std::vector<float>>;
  using BatchRunner = std::function<Batch(Batch &)>;
  Executor(std::size_t workers, std::size_t capacity, Runner runner);
  Executor(std::size_t workers, std::size_t capacity, BatchRunner runner,
           std::size_t max_batch_size, std::chrono::milliseconds delay);
  ~Executor();
  Executor(const Executor &) = delete;
  Executor &operator=(const Executor &) = delete;
  std::future<Execution> submit(std::vector<float> input);
  void
  close(); // reject new work, drain accepted tasks, join; not an HTTP stop API
private:
  struct Task {
    std::vector<float> input;
    std::promise<Execution> promise;
    std::chrono::steady_clock::time_point enqueued;
  };
  void work();
  std::size_t capacity_;
  BatchRunner runner_;
  std::size_t max_batch_size_;
  std::chrono::milliseconds delay_;
  std::mutex mutex_;
  std::condition_variable available_;
  std::deque<std::unique_ptr<Task>> queue_;
  bool closing_ = false;
  std::once_flag close_once_;
  std::vector<std::thread> workers_;
};
} // namespace mlserve
