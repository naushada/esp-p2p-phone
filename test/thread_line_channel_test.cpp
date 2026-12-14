#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "hal/thread_line_channel.h"

using namespace phone::hal;
using namespace std::chrono_literals;

TEST(ThreadLineChannel, LinesArriveInOrderOnlyWhenTheOwnerDispatches) {
  ThreadLinePair p;
  std::vector<std::string> got;
  p.ui().setHandler([&](const std::string& l) { got.push_back(l); });
  EXPECT_TRUE(p.core().send("HELLO 1"));
  EXPECT_TRUE(p.core().send("LINK leader 0"));
  EXPECT_TRUE(got.empty());
  EXPECT_TRUE(p.ui().hasPending());
  p.ui().dispatch();
  EXPECT_EQ(got, (std::vector<std::string>{"HELLO 1", "LINK leader 0"}));
  EXPECT_FALSE(p.ui().hasPending());
}

TEST(ThreadLineChannel, BadLinesAndAFullQueueAreRefused) {
  ThreadLinePair p;
  EXPECT_FALSE(p.core().send(""));
  EXPECT_FALSE(p.core().send("a\nb"));
  EXPECT_FALSE(p.core().send(std::string(kMaxLineBytes + 1, 'x')));
  int accepted = 0;
  for (int i = 0; i < 200; ++i) accepted += p.core().send("X") ? 1 : 0;
  EXPECT_EQ(accepted, 64);
}

TEST(ThreadLineChannel, CloseClosesBothEndsAndNotifiesEachOnce) {
  ThreadLinePair p;
  int coreClosed = 0, uiClosed = 0;
  p.core().setClosedHandler([&] { ++coreClosed; });
  p.ui().setClosedHandler([&] { ++uiClosed; });
  p.ui().close();
  EXPECT_FALSE(p.core().isOpen());
  EXPECT_FALSE(p.core().send("X"));
  p.core().dispatch();
  p.core().dispatch();
  p.ui().dispatch();
  EXPECT_EQ(coreClosed, 1);
  EXPECT_EQ(uiClosed, 1);
}

TEST(ThreadLineChannel, TwoThreadsExchangeThousandsOfLinesWithoutLossOrReordering) {
  ThreadLinePair p;
  constexpr int kLines = 5000;
  std::vector<int> got;
  p.ui().setHandler([&](const std::string& l) { got.push_back(std::stoi(l)); });
  std::atomic<bool> done{false};
  std::thread producer([&] {
    for (int i = 0; i < kLines;) {
      if (p.core().send(std::to_string(i))) ++i;
      else std::this_thread::yield();
    }
    done = true;
  });
  while (!done || p.ui().hasPending()) p.ui().dispatch();
  producer.join();
  p.ui().dispatch();
  ASSERT_EQ(got.size(), static_cast<std::size_t>(kLines));
  for (int i = 0; i < kLines; ++i) ASSERT_EQ(got[static_cast<std::size_t>(i)], i);
}
