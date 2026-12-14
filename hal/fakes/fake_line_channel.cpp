#include "hal/fakes/fake_line_channel.h"

namespace phone::hal {

FakeLinePair::FakeLinePair() {
  core_.pair_ = ui_.pair_ = this;
  core_.other_ = &ui_;
  ui_.other_ = &core_;
}

bool FakeLinePair::End::send(const std::string& line) {
  if (!pair_->open_) return false;
  if (line.size() > kMaxLineBytes || line.find_first_of("\r\n") != std::string::npos) return false;
  other_->inbox_.push_back(line);
  return true;
}

void FakeLinePair::End::close() {
  if (!pair_->open_) return;
  pair_->open_ = false;
  pair_->core_.closedPending_ = true;
  pair_->ui_.closedPending_ = true;
}

void FakeLinePair::pump() {
  bool moved = true;
  while (moved) {
    moved = false;
    for (End* e : {&core_, &ui_}) {
      while (!e->inbox_.empty()) {
        std::string line = std::move(e->inbox_.front());
        e->inbox_.pop_front();
        moved = true;
        if (e->handler_) e->handler_(line);
      }
    }
  }
  for (End* e : {&core_, &ui_}) {
    if (e->closedPending_) {
      e->closedPending_ = false;
      if (e->closedHandler_) e->closedHandler_();
    }
  }
}

}  // namespace phone::hal
