#include "fd_line_channel.h"

#include <unistd.h>

#include <cerrno>

namespace phone::linux_port {

FdLineChannel::FdLineChannel(int readFd, int writeFd, std::string writePrefix)
    : readFd_(readFd), writeFd_(writeFd), prefix_(std::move(writePrefix)) {}

bool FdLineChannel::send(const std::string& line) {
  if (!open_) return false;
  if (line.size() > hal::kMaxLineBytes || line.find_first_of("\r\n") != std::string::npos) return false;
  if (writeFd_ < 0) return true;
  std::string out = prefix_;
  out.append(line);
  out.push_back('\n');
  const ssize_t n = ::write(writeFd_, out.data(), out.size());
  return n == static_cast<ssize_t>(out.size());  // short or failed writes (full pipe) drop the line
}

void FdLineChannel::close() {
  if (!open_) return;
  open_ = false;
  if (closedHandler_) closedHandler_();
}

void FdLineChannel::deliver(const std::string& line) {
  if (line.find('\r') != std::string::npos) return;  // "\r\n" is rejected by the line rules
  if (handler_) handler_(line);
}

void FdLineChannel::dispatch() {
  if (!open_ || readFd_ < 0) return;
  char buf[512];
  const ssize_t n = ::read(readFd_, buf, sizeof buf);
  if (n == 0) {
    close();
    return;
  }
  if (n < 0) {
    if (errno != EAGAIN && errno != EINTR) close();
    return;
  }
  for (ssize_t i = 0; i < n; ++i) {
    const char c = buf[i];
    if (c == '\n') {
      if (!discarding_) {
        std::string line = std::move(buffer_);
        buffer_.clear();
        deliver(line);
      }
      buffer_.clear();
      discarding_ = false;
    } else if (!discarding_) {
      buffer_.push_back(c);
      if (buffer_.size() > hal::kMaxLineBytes) {
        buffer_.clear();
        discarding_ = true;
      }
    }
  }
}

}  // namespace phone::linux_port
