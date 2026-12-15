#include "esp_wifi_hal.h"

#include <cstring>
#include <vector>

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"

namespace phone::esp {

namespace {
const char* TAG = "wifi";

hal::MacAddress toMac(const std::uint8_t* m) {
  hal::MacAddress mac;
  std::memcpy(mac.bytes.data(), m, 6);
  return mac;
}

hal::DisconnectReason mapReason(std::uint8_t reason, bool requested) {
  if (requested) return hal::DisconnectReason::Requested;
  switch (reason) {
    case WIFI_REASON_NO_AP_FOUND: return hal::DisconnectReason::NotFound;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE: return hal::DisconnectReason::AuthFailed;
    case WIFI_REASON_ASSOC_TOOMANY: return hal::DisconnectReason::ApFull;
    default: return hal::DisconnectReason::ApLost;
  }
}
}  // namespace

bool EspWifi::init() {
  esp_netif_create_default_wifi_ap();
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&cfg) != ESP_OK) return false;
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  if (esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &EspWifi::onEvent, this) != ESP_OK) return false;
  esp_wifi_set_ps(WIFI_PS_NONE);  // the leader cannot sleep its AP; voice wants low latency (Phase 11 tunes followers)
  if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) return false;
  return esp_wifi_start() == ESP_OK;
}

bool EspWifi::setCountry(const std::string& code) {
  if (code.empty()) return true;
  const auto err = esp_wifi_set_country_code(code.c_str(), false);  // false: ignore other APs' country IEs
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "country '%s' not accepted (%s): staying on the driver default", code.c_str(), esp_err_to_name(err));
    return false;
  }
  ESP_LOGI(TAG, "country %s", code.c_str());
  return true;
}

hal::MacAddress EspWifi::staMac() const {
  std::uint8_t m[6] = {};
  esp_read_mac(m, ESP_MAC_WIFI_STA);
  return toMac(m);
}

void EspWifi::push(hal::WifiEvent event) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (queue_.size() < 64) queue_.push_back(std::move(event));
}

void EspWifi::pump() {
  for (;;) {
    hal::WifiEvent e;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (queue_.empty()) return;
      e = std::move(queue_.front());
      queue_.pop_front();
    }
    if (handler_) handler_(e);
  }
}

void EspWifi::collectScan(std::uint32_t status) {
  std::uint16_t n = 0;
  esp_wifi_scan_get_ap_num(&n);
  if (n > 20) n = 20;
  std::vector<wifi_ap_record_t> records(n);
  esp_wifi_scan_get_ap_records(&n, records.data());
  ESP_LOGI(TAG, "scan done: status=%u, %u result(s) in %lld ms", static_cast<unsigned>(status),
           static_cast<unsigned>(n), static_cast<long long>((esp_timer_get_time() - scanStartedUs_) / 1000));
  hal::wifi_event::ScanDone done;
  for (std::uint16_t i = 0; i < n; ++i) {
    hal::ScanResult r;
    r.ssid = reinterpret_cast<const char*>(records[i].ssid);
    r.bssid = toMac(records[i].bssid);
    r.channel = records[i].primary;
    r.rssi = records[i].rssi;
    ESP_LOGI(TAG, "  ssid='%s' ch=%d rssi=%d bssid=%02x:%02x:%02x:%02x:%02x:%02x", r.ssid.c_str(), r.channel, r.rssi,
             records[i].bssid[0], records[i].bssid[1], records[i].bssid[2], records[i].bssid[3], records[i].bssid[4],
             records[i].bssid[5]);
    done.results.push_back(std::move(r));
  }
  push(done);
}

void EspWifi::onEvent(void* arg, esp_event_base_t, std::int32_t id, void* data) {
  auto* self = static_cast<EspWifi*>(arg);
  switch (id) {
    case WIFI_EVENT_SCAN_DONE: {
      const auto* e = static_cast<wifi_event_sta_scan_done_t*>(data);
      self->collectScan(e ? e->status : 0);
      break;
    }
    case WIFI_EVENT_STA_CONNECTED: {
      auto* e = static_cast<wifi_event_sta_connected_t*>(data);
      self->push(hal::wifi_event::StaConnected{toMac(e->bssid)});
      break;
    }
    case WIFI_EVENT_STA_DISCONNECTED: {
      auto* e = static_cast<wifi_event_sta_disconnected_t*>(data);
      const bool requested = self->staRequestedDisconnect_;
      self->staRequestedDisconnect_ = false;
      self->push(hal::wifi_event::StaDisconnected{mapReason(e->reason, requested)});
      break;
    }
    case WIFI_EVENT_AP_START: self->push(hal::wifi_event::ApStarted{}); break;
    case WIFI_EVENT_AP_STOP: self->push(hal::wifi_event::ApStopped{}); break;
    case WIFI_EVENT_AP_STACONNECTED: {
      auto* e = static_cast<wifi_event_ap_staconnected_t*>(data);
      self->push(hal::wifi_event::ApClientJoined{toMac(e->mac)});
      break;
    }
    case WIFI_EVENT_AP_STADISCONNECTED: {
      auto* e = static_cast<wifi_event_ap_stadisconnected_t*>(data);
      self->push(hal::wifi_event::ApClientLeft{toMac(e->mac)});
      break;
    }
    default: break;
  }
}

void EspWifi::stopScan() {
  const auto err = esp_wifi_scan_stop();
  ESP_LOGI(TAG, "scan stop requested: %s", esp_err_to_name(err));
}

void EspWifi::startScan(const std::string& directedSsid, int channel) {
  wifi_scan_config_t scan{};
  scan.channel = static_cast<std::uint8_t>(channel);  // 0: all channels; otherwise only this one
  scan.show_hidden = true;
  scan.scan_type = WIFI_SCAN_TYPE_ACTIVE;  // a hidden AP only answers a directed probe request
  scan.scan_time.active.min = 100;
  scan.scan_time.active.max = 300;
  std::vector<std::uint8_t> ssid(directedSsid.begin(), directedSsid.end());
  ssid.push_back(0);
  if (!directedSsid.empty()) scan.ssid = ssid.data();
  scanStartedUs_ = esp_timer_get_time();
  ESP_LOGI(TAG, "scan start: ssid='%s' channel=%d", directedSsid.c_str(), channel);
  const auto err = esp_wifi_scan_start(&scan, false);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "scan_start failed: %s", esp_err_to_name(err));
    push(hal::wifi_event::ScanDone{});  // report an empty result instead of leaving the controller waiting
  }
}

void EspWifi::startAp(const hal::ApConfig& config) {
  wifi_config_t ap{};
  std::strncpy(reinterpret_cast<char*>(ap.ap.ssid), config.ssid.c_str(), sizeof ap.ap.ssid - 1);
  ap.ap.ssid_len = static_cast<std::uint8_t>(std::min<std::size_t>(config.ssid.size(), sizeof ap.ap.ssid - 1));
  std::strncpy(reinterpret_cast<char*>(ap.ap.password), config.psk.c_str(), sizeof ap.ap.password - 1);
  ap.ap.channel = static_cast<std::uint8_t>(config.channel);
  ap.ap.ssid_hidden = config.hidden ? 1 : 0;
  ap.ap.max_connection = static_cast<std::uint8_t>(config.maxClients);
  ap.ap.authmode = config.psk.size() >= 8 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
  apWanted_ = true;
  esp_wifi_set_mode(WIFI_MODE_APSTA);
  esp_wifi_set_config(WIFI_IF_AP, &ap);
}

void EspWifi::stopAp() {
  apWanted_ = false;
  esp_wifi_set_mode(WIFI_MODE_STA);  // raises WIFI_EVENT_AP_STOP
}

void EspWifi::connect(const hal::StaConfig& config) {
  wifi_config_t sta{};
  std::strncpy(reinterpret_cast<char*>(sta.sta.ssid), config.ssid.c_str(), sizeof sta.sta.ssid - 1);
  std::strncpy(reinterpret_cast<char*>(sta.sta.password), config.psk.c_str(), sizeof sta.sta.password - 1);
  sta.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  sta.sta.threshold.authmode = config.psk.size() >= 8 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
  sta.sta.pmf_cfg.capable = true;
  sta.sta.pmf_cfg.required = false;
  esp_wifi_set_config(WIFI_IF_STA, &sta);
  staRequestedDisconnect_ = false;
  esp_wifi_connect();
}

void EspWifi::disconnect() {
  staRequestedDisconnect_ = true;
  esp_wifi_disconnect();
}

}  // namespace phone::esp
