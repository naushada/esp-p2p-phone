// ---------------------------------------------------------------------------
// File:        ports/linux/fd_line_channel.h
// Created:     2026-12-14
// Description: Linux hal::LineChannel over file descriptors (a FIFO, a pipe or
//              a socket). The owner polls readFd() and calls dispatch(), which
//              reads, splits on '\n' and runs the handler per line. Lines over
//              512 bytes or containing '\r' are dropped. End of input closes
//              the channel. Writes go to writeFd with an optional prefix
//              (useful when it is stdout shared with logs).
// ---------------------------------------------------------------------------
#pragma once
#include <string>

#include "hal/line_channel.h"

namespace phone::linux_port {

class FdLineChannel final : public hal::LineChannel {
 public:
  // The channel does not own the descriptors. writeFd may be -1 (events are dropped).
  FdLineChannel(int readFd, int writeFd, std::string writePrefix = {});

  bool send(const std::string& line) override;
  void setHandler(LineHandler handler) override { handler_ = std::move(handler); }
  void setClosedHandler(ClosedHandler handler) override { closedHandler_ = std::move(handler); }
  bool isOpen() const override { return open_; }
  void close() override;

  int readFd() const noexcept { return readFd_; }
  void dispatch();  // call when readFd() is readable; never blocks

 private:
  void deliver(const std::string& line);

  int readFd_;
  int writeFd_;
  std::string prefix_;
  bool open_{true};
  bool discarding_{false};  // inside an over-long line: skip to the next '\n'
  std::string buffer_;
  LineHandler handler_;
  ClosedHandler closedHandler_;
};

}  // namespace phone::linux_port
