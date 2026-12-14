// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_ui.h
// Created:     2026-12-14
// Description: Fakes for the user-interface HAL: buttons the test can press, a ringer, a
//              display that keeps the last rows, and a battery whose status the test
//              sets.
// ---------------------------------------------------------------------------
#pragma once
#include <string>
#include <vector>

#include "hal/power.h"
#include "hal/ui.h"

namespace phone::hal {

class FakeInput final : public Input {
 public:
  void setHandler(Handler handler) override { handler_ = std::move(handler); }

  void press(Button b) { emit({b, ButtonEdge::Pressed}); }
  void release(Button b) { emit({b, ButtonEdge::Released}); }
  void tap(Button b) {
    press(b);
    release(b);
  }

 private:
  void emit(const ButtonEvent& e) {
    if (handler_) handler_(e);
  }
  Handler handler_;
};

class FakeRinger final : public Ringer {
 public:
  void start() override {
    ringing_ = true;
    ++starts_;
  }
  void stop() override { ringing_ = false; }
  bool isRinging() const override { return ringing_; }
  int startCount() const { return starts_; }

 private:
  bool ringing_{false};
  int starts_{0};
};

class FakeDisplay final : public Display {
 public:
  void show(const std::vector<std::string>& rows) override {
    rows_ = rows;
    ++shown_;
  }
  void setBacklight(bool on) override { backlight_ = on; }

  const std::vector<std::string>& rows() const { return rows_; }
  bool backlight() const { return backlight_; }
  int showCount() const { return shown_; }

 private:
  std::vector<std::string> rows_;
  bool backlight_{true};
  int shown_{0};
};

class FakePower final : public Power {
 public:
  BatteryStatus read() const override { return status_; }
  void set(const BatteryStatus& s) { status_ = s; }

 private:
  BatteryStatus status_{4800, false, std::nullopt};
};

}  // namespace phone::hal
