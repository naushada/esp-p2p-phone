// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_wifi_hal.h
// Created:     2026-12-14
// Description: hal::WifiHal on ESP-IDF's Wi-Fi driver: hidden-SSID AP plus
//              station on one radio. Driver events arrive on the ESP event
//              task; they are queued and delivered to the handler only from
//              pump(), which the core task calls, so the core stays
//              single-threaded.
// ---------------------------------------------------------------------------
#pragma once
#include <deque>
#include <mutex>

#include "esp_event.h"
#include "hal/wifi_hal.h"

namespace phone::esp {

class EspWifi final : public hal::WifiHal {
 public:
  bool init();  // netifs, driver, event handlers; call once, after esp_event_loop_create_default()
  void setEventHandler(EventHandler handler) override { handler_ = std::move(handler); }
  void startScan(const std::string& directedSsid, int channel = 0) override;
  void stopScan() override;
  void startAp(const hal::ApConfig& config) override;
  void stopAp() override;
  void connect(const hal::StaConfig& config) override;
  void disconnect() override;

  // Regulatory domain (ISO alpha-2, e.g. "IN"). Empty keeps the driver default (world-safe 1..11).
  // Returns false if the driver does not know the code.
  bool setCountry(const std::string& code);

  void pump();  // deliver queued events on the caller's task
  hal::MacAddress staMac() const;

 private:
  static void onEvent(void* arg, esp_event_base_t base, std::int32_t id, void* data);
  void push(hal::WifiEvent event);
  void collectScan(std::uint32_t status);

  EventHandler handler_;
  std::mutex mutex_;
  std::deque<hal::WifiEvent> queue_;
  bool apWanted_{false};
  bool staRequestedDisconnect_{false};
  std::int64_t scanStartedUs_{0};  // for the scan log line
};

}  // namespace phone::esp
