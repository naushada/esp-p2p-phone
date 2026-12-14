// ---------------------------------------------------------------------------
// File:        hal/ui.h
// Created:     2026-12-14
// Description: HAL interfaces for the user interface hardware: raw button edges (green
//              CALL, red END), the ringer, and the small SPI LCD (text rows and
//              backlight).
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace phone::hal {

enum class Button { Call, End };  // green CALL, red END
enum class ButtonEdge { Pressed, Released };

struct ButtonEvent {
  Button button;
  ButtonEdge edge;
};

// Raw button edges. Debounce and long-press are handled above this layer.
class Input {
 public:
  using Handler = std::function<void(const ButtonEvent&)>;
  virtual ~Input() = default;
  virtual void setHandler(Handler handler) = 0;
};

class Ringer {
 public:
  virtual ~Ringer() = default;
  virtual void start() = 0;
  virtual void stop() = 0;
  virtual bool isRinging() const = 0;
};

// Small SPI LCD. The caller supplies already-laid-out text rows.
class Display {
 public:
  virtual ~Display() = default;
  virtual void show(const std::vector<std::string>& rows) = 0;
  virtual void setBacklight(bool on) = 0;
};

}  // namespace phone::hal
