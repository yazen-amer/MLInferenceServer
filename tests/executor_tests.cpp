#include "mlserve/executor.hpp"
#include <atomic>
#include <barrier>
#include <chrono>
#include <gtest/gtest.h>

using namespace mlserve;
TEST(Executor, BoundedQueueFIFOAndDrain) {
  std::promise<void> entered, release;
  auto gate = release.get_future().share();
  std::vector<float> seen;
  Executor pool(1, 1, [&](auto &input) {
    if (input[0] == 0) {
      entered.set_value();
      gate.wait();
    }
    seen.push_back(input[0]);
    return input;
  });
  auto first = pool.submit({0});
  entered.get_future().wait();
  auto second = pool.submit({1});
  EXPECT_THROW(pool.submit({2}), AdmissionRejected);
  release.set_value();
  pool.close();
  EXPECT_EQ(first.get().logits[0], 0);
  auto result = second.get();
  EXPECT_EQ(result.logits[0], 1);
  EXPECT_GE(result.queue_wait_us, 0);
  EXPECT_EQ(seen, (std::vector<float>{0, 1}));
  EXPECT_THROW(pool.submit({3}), AdmissionRejected);
  pool.close();
}
TEST(Executor, ExecutesOutsideMutexAndKeepsResultsAssociated) {
  std::barrier overlap(2);
  Executor pool(2, 4, [&](auto &input) {
    overlap.arrive_and_wait();
    return input;
  });
  auto a = pool.submit({11});
  auto b = pool.submit({22});
  // A mutex held across Runner would deadlock this barrier. CTest has an outer
  // timeout.
  EXPECT_EQ(a.get().logits[0], 11);
  EXPECT_EQ(b.get().logits[0], 22);
}
TEST(Executor, ExceptionsReachOnlyTheirRequestAndWorkerContinues) {
  Executor pool(1, 4, [](auto &input) {
    if (input[0] < 0)
      throw std::runtime_error("injected model error");
    return input;
  });
  auto bad = pool.submit({-1});
  auto good = pool.submit({9});
  EXPECT_THROW(bad.get(), std::runtime_error);
  EXPECT_EQ(good.get().logits[0], 9);
}
TEST(Executor, ConcurrentSubmitAndCloseResolveEveryAcceptedFuture) {
  Executor pool(2, 64, [](auto &input) { return input; });
  std::barrier go(3);
  std::atomic<int> accepted{0}, rejected{0};
  auto producer = [&] {
    go.arrive_and_wait();
    for (int i = 0; i < 100; ++i) {
      try {
        auto future = pool.submit({static_cast<float>(i)});
        EXPECT_EQ(future.get().logits[0], i);
        ++accepted;
      } catch (const AdmissionRejected &) {
        ++rejected;
      }
    }
  };
  std::thread a(producer), b(producer);
  go.arrive_and_wait();
  pool.close();
  a.join();
  b.join();
  EXPECT_EQ(accepted + rejected, 200);
}
TEST(Executor, DestructorDrainsQueuedRequests) {
  std::future<Execution> future;
  {
    Executor pool(1, 1, [](auto &input) { return input; });
    future = pool.submit({4});
  }
  EXPECT_EQ(future.get().logits[0], 4);
}
TEST(Executor, RejectsInvalidConfiguration) {
  EXPECT_THROW((Executor(0, 1, [](auto &x) { return x; })),
               std::invalid_argument);
  EXPECT_THROW((Executor(1, 0, [](auto &x) { return x; })),
               std::invalid_argument);
}

TEST(Batching, FullBatchHasAssociatedRowsAndSharedWindow) {
  std::promise<void> entered, release;
  auto gate = release.get_future().share();
  Executor pool(1, 8, Executor::BatchRunner([&](auto &inputs) {
                  if (inputs[0][0] == -99) {
                    entered.set_value();
                    gate.wait();
                  }
                  return inputs;
                }),
                4, std::chrono::milliseconds(100));
  auto primer = pool.submit({-99});
  entered.get_future().wait();
  std::vector<std::future<Execution>> futures;
  for (int i = 0; i < 4; ++i)
    futures.push_back(pool.submit({static_cast<float>(i)}));
  release.set_value();
  pool.close();
  EXPECT_EQ(primer.get().logits[0], -99);
  std::int64_t start = 0;
  for (std::size_t i = 0; i < futures.size(); ++i) {
    auto result = futures[i].get();
    EXPECT_EQ(result.logits[0], i);
    EXPECT_EQ(result.batch_size, 4);
    EXPECT_EQ(result.batch_index, i);
    if (i == 0)
      start = result.start_ns;
    EXPECT_EQ(result.start_ns, start);
  }
}
TEST(Batching, PartialBatchFlushesAndCloseDrainsRemainder) {
  Executor pool(1, 8,
                Executor::BatchRunner([](auto &inputs) { return inputs; }), 4,
                std::chrono::milliseconds(1));
  auto sparse = pool.submit({5});
  EXPECT_EQ(sparse.get().batch_size,
            1); // must complete without waiting for more arrivals
  auto a = pool.submit({7});
  auto b = pool.submit({8});
  pool.close();
  EXPECT_EQ(a.get().logits[0], 7);
  EXPECT_EQ(b.get().logits[0], 8);
}
TEST(Batching, FailureFansOutAndFollowingBatchStillRuns) {
  std::promise<void> entered, release;
  auto gate = release.get_future().share();
  Executor pool(1, 8, Executor::BatchRunner([&](auto &inputs) {
                  if (inputs[0][0] == -99) {
                    entered.set_value();
                    gate.wait();
                  }
                  if (inputs[0][0] == -1)
                    throw std::runtime_error("batch failed");
                  return inputs;
                }),
                2, std::chrono::milliseconds(100));
  auto primer = pool.submit({-99});
  entered.get_future().wait();
  auto a = pool.submit({-1});
  auto b = pool.submit({2});
  release.set_value();
  EXPECT_EQ(primer.get().logits[0], -99);
  EXPECT_THROW(a.get(), std::runtime_error);
  EXPECT_THROW(b.get(), std::runtime_error);
  auto good = pool.submit({9});
  pool.close();
  EXPECT_EQ(good.get().logits[0], 9);
}
TEST(Batching, RejectsOutputCountMismatchForWholeBatch) {
  Executor pool(1, 8,
                Executor::BatchRunner([](auto &) { return Executor::Batch{}; }),
                2, std::chrono::milliseconds(100));
  auto a = pool.submit({1});
  auto b = pool.submit({2});
  EXPECT_THROW(a.get(), std::runtime_error);
  EXPECT_THROW(b.get(), std::runtime_error);
}
