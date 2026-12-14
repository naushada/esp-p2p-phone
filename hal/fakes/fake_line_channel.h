// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_line_channel.h
// Created:     2026-12-14
// Description: In-memory LineChannel pair for tests. A send on one end is
//              delivered to the other end only in pump(), so tests control
//              ordering. Closing either end closes both; the far end's closed
//              handler runs in the next pump().
// ---------------------------------------------------------------------------
#pragma once
#include <deque>
#include <string>

#include "hal/line_channel.h"

namespace phone::hal {

class FakeLinePair {
 public:
  FakeLinePair();

  class End final : public LineChannel {
   public:
    bool send(const std::string& line) override;
    void setHandler(LineHandler handler) override { handler_ = std::move(handler); }
    void setClosedHandler(ClosedHandler handler) override { closedHandler_ = std::move(handler); }
    bool isOpen() const override { return pair_->open_; }
    void close() override;

   private:
    friend class FakeLinePair;
    FakeLinePair* pair_{nullptr};
    End* other_{nullptr};
    LineHandler handler_;
    ClosedHandler closedHandler_;
    std::deque<std::string> inbox_;
    bool closedPending_{false};
  };

  End& core() { return core_; }
  End& ui() { return ui_; }
  // Deliver everything queued, including lines sent by handlers while delivering.
  void pump();

 private:
  bool open_{true};
  End core_;
  End ui_;
};

}  // namespace phone::hal
