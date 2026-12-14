// ---------------------------------------------------------------------------
// File:        hal/line_channel.h
// Created:     2026-12-14
// Description: LineChannel HAL: the one pipe between the core and the UI
//              module. Carries one text line per message (no '\n' inside, at
//              most 512 bytes). Implementations: in-memory pair (tests),
//              file descriptors (Linux), FreeRTOS queues (ESP32).
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <string>

namespace phone::hal {

class LineChannel {
 public:
  using LineHandler = std::function<void(const std::string& line)>;  // line without the '\n'
  using ClosedHandler = std::function<void()>;

  virtual ~LineChannel() = default;
  // False when the channel is closed or the line is not sendable (too long, contains '\n' or '\r').
  virtual bool send(const std::string& line) = 0;
  virtual void setHandler(LineHandler handler) = 0;
  virtual void setClosedHandler(ClosedHandler handler) = 0;
  virtual bool isOpen() const = 0;
  virtual void close() = 0;
};

constexpr std::size_t kMaxLineBytes = 512;

}  // namespace phone::hal
