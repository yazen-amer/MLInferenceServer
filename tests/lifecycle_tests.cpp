#include "mlserve/lifecycle.hpp"
#include <future>
#include <gtest/gtest.h>
#include <thread>

using namespace mlserve;
using namespace std::chrono_literals;
TEST(Lifecycle, LeaseMoveReleasesExactlyOnce) {
  Lifecycle gate;
  {
    auto a = gate.acquire();
    ASSERT_TRUE(a);
    auto b = std::move(a);
    EXPECT_EQ(gate.snapshot().active, 1);
    EXPECT_EQ(b->generation(), 1);
  }
  EXPECT_EQ(gate.snapshot().active, 0);
}
TEST(Lifecycle, TimedOutDrainStaysClosedUntilResume) {
  Lifecycle gate;
  auto lease = gate.acquire();
  EXPECT_EQ(gate.drain(0ms), Lifecycle::Result::Timeout);
  EXPECT_FALSE(gate.acquire());
  lease.reset();
  EXPECT_EQ(gate.snapshot().state, Lifecycle::State::Drained);
  EXPECT_EQ(gate.resume(), Lifecycle::Result::Done);
  EXPECT_TRUE(gate.acquire());
}
TEST(Lifecycle, DrainWaitsForAcceptedLease) {
  Lifecycle gate;
  auto lease = gate.acquire();
  auto result = std::async(std::launch::async, [&] { return gate.drain(5s); });
  while (gate.snapshot().state == Lifecycle::State::Ready)
    std::this_thread::yield();
  EXPECT_FALSE(gate.acquire());
  EXPECT_EQ(result.wait_for(0ms), std::future_status::timeout);
  lease.reset();
  EXPECT_EQ(result.get(), Lifecycle::Result::Done);
}
TEST(Lifecycle, ReloadSerializesControlsAndRestoresOnFailure) {
  Lifecycle gate;
  std::promise<void> entered, release;
  auto wait = release.get_future().share();
  auto load = std::async(std::launch::async, [&] {
    EXPECT_THROW(gate.reload(0ms,
                             [&] {
                               EXPECT_EQ(gate.snapshot().active, 0);
                               entered.set_value();
                               wait.wait();
                               throw std::runtime_error("warmup failed");
                             }),
                 std::runtime_error);
  });
  entered.get_future().wait();
  EXPECT_EQ(gate.snapshot().state, Lifecycle::State::Loading);
  EXPECT_FALSE(gate.acquire());
  EXPECT_EQ(gate.resume(), Lifecycle::Result::Busy);
  EXPECT_EQ(gate.drain(0ms), Lifecycle::Result::Busy);
  release.set_value();
  load.get();
  EXPECT_EQ(gate.snapshot().state, Lifecycle::State::Ready);
  EXPECT_EQ(gate.acquire()->generation(), 1);
}
TEST(Lifecycle, ReloadWhileDrainedPreservesClosedAdmission) {
  Lifecycle gate;
  EXPECT_EQ(gate.drain(0ms), Lifecycle::Result::Done);
  bool installed = false;
  EXPECT_EQ(gate.reload(0ms, [&] { installed = true; }), Lifecycle::Result::Done);
  EXPECT_TRUE(installed);
  EXPECT_EQ(gate.snapshot().generation, 2);
  EXPECT_FALSE(gate.acquire());
  EXPECT_EQ(gate.resume(), Lifecycle::Result::Done);
  EXPECT_EQ(gate.acquire()->generation(), 2);
}
