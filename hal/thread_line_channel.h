// ---------------------------------------------------------------------------
// File:        hal/thread_line_channel.h
// Created:     2026-12-14
// Description: LineChannel pair for two threads (FreeRTOS tasks on the ESP32,
//              std::thread in tests). A send on one end is queued under a
//              mutex and handed to the other end's handler when that end's
//              owner calls dispatch() in its own task, so each end's handlers
//              only ever run on its owner's task. Closing either end closes
//              both; the far end learns of it in its next dispatch().
// ---------------------------------------------------------------------------
#pragma once
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#include "hal/line_channel.h"

namespace phone::hal {

class ThreadLinePair {
 public:
  ThreadLinePair();
  ThreadLinePair(const ThreadLinePair&) = delete;
  ThreadLinePair& operator=(const ThreadLinePair&) = delete;

  class End final : public LineChannel {
   public:
    bool send(const std::string& line) override;
    void setHandler(LineHandler handler) override { handler_ = std::move(handler); }
    void setClosedHandler(ClosedHandler handler) override { closedHandler_ = std::move(handler); }
    bool isOpen() const override;
    void close() override;
    // Run on the owner's task: deliver queued lines, then the closed notice once.
    void dispatch();
    bool hasPending() const;

   private:
    friend class ThreadLinePair;
    ThreadLinePair* pair_{nullptr};
    End* other_{nullptr};
    LineHandler handler_;
    ClosedHandler closedHandler_;
    std::deque<std::string> inbox_;  // guarded by pair_->mutex_
    bool closedPending_{false};      // guarded by pair_->mutex_
  };

  End& core() { return core_; }
  End& ui() { return ui_; }

 private:
  mutable std::mutex mutex_;
  bool open_{true};
  std::size_t maxQueued_{64};
  End core_;
  End ui_;
};

}  // namespace phone::hal
