#include "hal/thread_line_channel.h"

namespace phone::hal {

ThreadLinePair::ThreadLinePair() {
  core_.pair_ = ui_.pair_ = this;
  core_.other_ = &ui_;
  ui_.other_ = &core_;
}

bool ThreadLinePair::End::send(const std::string& line) {
  if (line.empty() || line.size() > kMaxLineBytes || line.find_first_of("\r\n") != std::string::npos) return false;
  std::lock_guard<std::mutex> lock(pair_->mutex_);
  if (!pair_->open_) return false;
  if (other_->inbox_.size() >= pair_->maxQueued_) return false;  // a stuck peer must not eat the heap
  other_->inbox_.push_back(line);
  return true;
}

bool ThreadLinePair::End::isOpen() const {
  std::lock_guard<std::mutex> lock(pair_->mutex_);
  return pair_->open_;
}

void ThreadLinePair::End::close() {
  std::lock_guard<std::mutex> lock(pair_->mutex_);
  if (!pair_->open_) return;
  pair_->open_ = false;
  pair_->core_.closedPending_ = true;
  pair_->ui_.closedPending_ = true;
}

bool ThreadLinePair::End::hasPending() const {
  std::lock_guard<std::mutex> lock(pair_->mutex_);
  return !inbox_.empty() || closedPending_;
}

void ThreadLinePair::End::dispatch() {
  for (;;) {
    std::string line;
    {
      std::lock_guard<std::mutex> lock(pair_->mutex_);
      if (inbox_.empty()) break;
      line = std::move(inbox_.front());
      inbox_.pop_front();
    }
    if (handler_) handler_(line);
  }
  bool notify = false;
  {
    std::lock_guard<std::mutex> lock(pair_->mutex_);
    notify = closedPending_;
    closedPending_ = false;
  }
  if (notify && closedHandler_) closedHandler_();
}

}  // namespace phone::hal
