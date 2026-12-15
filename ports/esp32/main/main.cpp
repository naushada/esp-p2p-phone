// ---------------------------------------------------------------------------
// File:        ports/esp32/main/main.cpp
// Created:     2026-12-14
// Description: ESP32-WROOM-32 entry point. Two FreeRTOS tasks joined by a
//              ThreadLinePair (the same text protocol as the Linux rig): the
//              core task runs config, election, SIP, media, mDNS and the
//              ControlServer; the UI task runs buttons, the LCD, the battery
//              and the UiController. The core is single-threaded: the Wi-Fi
//              driver's events are queued and handled on the core task.
// ---------------------------------------------------------------------------
#include <sys/select.h>

#include <atomic>
#include <string_view>
#include <mutex>

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "call/call_manager.h"
#include "config/config_manager.h"
#include "config/polling_file_watcher.h"
#include "net/wifi_channels.h"
#include "sip/sip_trace.h"
#include "control/control_server.h"
#include "esp_audio.h"
#include "esp_display.h"
#include "xpt2046.h"
#include "ui/touch_input.h"
#include "esp_event.h"
#include "esp_input.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_flash_encrypt.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_net_if.h"
#include "esp_power.h"
#include "esp_storage.h"
#include "esp_wifi_hal.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/thread_line_channel.h"
#include "mdns/mdns_node.h"
#include "multicast_socket.h"
#include "net/subnet_selector.h"
#include "nvs_flash.h"
#include "role/role_controller.h"
#include "system/boot_guard.h"
#include "system/identity.h"
#include "system/secrets.h"
#include "ui/remote_ui.h"
#include "driver/uart.h"
#include "esp_secret_store.h"
#include "ui/ui_controller.h"
#include "udp_socket.h"

using namespace std::chrono_literals;

namespace {

const char* TAG = "phone";

class SteadyClock final : public phone::hal::Clock {
 public:
  TimePoint now() const override { return std::chrono::steady_clock::now(); }
};

SteadyClock gClock;
phone::hal::ThreadLinePair gLines;
// UI-side settings, written by the core task when the config changes and read by the UI task.
std::mutex gUiMutex;
phone::config::UiConfig gUiConfig;
phone::config::DisplayConfig gDisplayConfig;
phone::config::TouchConfig gTouchConfig;
phone::config::PowerConfig gPowerConfig;
std::atomic<unsigned> gUiVersion{0};
std::atomic<bool> gConfigReady{false};
// Serial UI (scripts/phone_ui.py): published by the UI task, used by the serial task.
std::atomic<phone::ui::RemoteInput*> gRemoteInput{nullptr};
std::atomic<bool> gUiResync{false};

// Survives a reset (not a power cycle): feeds the restart-loop protection.
RTC_NOINIT_ATTR phone::sys::BootRecord gBootRecord;

phone::sys::ResetReason mapResetReason(esp_reset_reason_t r) {
  using phone::sys::ResetReason;
  switch (r) {
    case ESP_RST_POWERON: return ResetReason::PowerOn;
    case ESP_RST_SW: return ResetReason::Software;
    case ESP_RST_PANIC: return ResetReason::Panic;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return ResetReason::Watchdog;
    case ESP_RST_BROWNOUT: return ResetReason::Brownout;
    default: return ResetReason::Other;
  }
}

// SIP, RTP, mDNS and the call machinery for one local address; rebuilt when the address changes.
struct CallStack final : phone::sip::UaListener {
  std::string ip;
  phone::hal::Ipv4Interface iface;
  phone::esp::EspAudio audio;
  std::unique_ptr<phone::linux_port::UdpSocket> sipSock, rtpSock;
  std::unique_ptr<phone::linux_port::MulticastSocket> mdnsSock;
  struct Tx final : phone::sip::SipTransport {
    phone::hal::DatagramSocket* sock{nullptr};
    bool send(const phone::sip::Endpoint& to, std::string_view d) override {
      return sock->sendTo(to.host, to.port,
                          std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(d.data()), d.size()));
    }
  } tx;
  std::unique_ptr<phone::sip::UserAgent> ua;
  std::unique_ptr<phone::call::CallManager> mgr;
  std::unique_ptr<phone::mdns::MdnsNode> mdns;
  std::unique_ptr<phone::control::ControlServer> server;
  phone::role::RoleController* roles{nullptr};

  bool init(const phone::hal::Ipv4Interface& ifc, const std::string& hostLabel, const phone::config::Config& cfg,
            phone::role::RoleController& controller) {
    using namespace phone;
    iface = ifc;
    ip = ifc.address.toString();
    roles = &controller;
    std::string err;
    sipSock = linux_port::UdpSocket::create(cfg.sip.port, &err);
    rtpSock = sipSock ? linux_port::UdpSocket::create(16384, &err) : nullptr;
    if (!sipSock || !rtpSock) {
      ESP_LOGE(TAG, "sockets: %s", err.c_str());
      return false;
    }
    mdnsSock = linux_port::MulticastSocket::create(mdns::kMdnsGroup, mdns::kMdnsPort, ip, &err);
    if (!mdnsSock) {
      ESP_LOGE(TAG, "mdns socket: %s", err.c_str());
      return false;
    }
    tx.sock = sipSock.get();
    sip::UaOptions o;
    o.user = cfg.sip.user;
    o.localHost = ip;
    o.port = cfg.sip.port;
    o.ringTimeout = cfg.call.ringTimeout;
    o.ptimeMs = static_cast<int>(cfg.audio.ptime.count());
    for (auto c : cfg.sip.codecs) o.codecs.push_back(c == config::Codec::Pcmu ? sip::AudioCodec::Pcmu : sip::AudioCodec::Pcma);
    ua = std::make_unique<sip::UserAgent>(o, tx, gClock);
    if (cfg.log.sipTrace) {  // one log line per SIP message (log.sip_trace / log.sip_hex, restart-only)
      ua->setTraceSink([unit = cfg.sip.user, hex = cfg.log.sipHex](bool outgoing, const sip::Endpoint& peer,
                                                                    std::string_view text) {
        sip::TraceRecord r;
        r.outgoing = outgoing;
        r.uptimeMs = std::chrono::duration_cast<std::chrono::milliseconds>(gClock.now().time_since_epoch()).count();
        r.unit = unit;
        r.peer = peer.host + ":" + std::to_string(peer.port);
        r.bytes = text;
        r.withHex = hex;
        ESP_LOGI("sip", "%s", sip::formatTraceLine(r).c_str());
      });
    }
    call::CallManagerOptions m;
    m.ptime = cfg.audio.ptime;
    m.jitter.minDelay = cfg.audio.jitterMin;
    m.jitter.maxDelay = cfg.audio.jitterMax;
    m.callVolumePct = cfg.audio.callVolumePct;
    m.ringVolumePct = cfg.audio.ringVolumePct;
    m.ringOn = cfg.audio.ringOn;
    m.ringOff = cfg.audio.ringOff;
    mgr = std::make_unique<call::CallManager>(*ua, audio, *sipSock, *rtpSock, gClock, m);

    mdns::MdnsOptions mo;
    mo.host = hostLabel;
    mo.instance = hostLabel;
    mo.localIp = ip;
    mo.port = cfg.sip.port;
    mo.user = cfg.sip.user;
    mdns = std::make_unique<mdns::MdnsNode>(*mdnsSock, gClock, mo);
    mdns->setPeerHandler([](const mdns::MdnsPeer& p, bool present) {
      ESP_LOGI(TAG, "mdns peer %c name=%s user=%s ip=%s port=%u role=%s", present ? '+' : '-', p.host.c_str(),
               p.user.c_str(), p.ip.c_str(), static_cast<unsigned>(p.port), p.role.c_str());
    });
    mdns->start();

    control::ControlOptions co;
    co.volume = media::VolumeState::fromConfig(cfg.audio);
    co.defaultPeer = [this, &cfg]() -> std::optional<sip::SipUri> {
      if (!cfg.call.peer.empty()) return sip::SipUri::parse(cfg.call.peer);
      const auto peers = mdns->peers();
      if (!peers.empty()) {
        sip::SipUri u;
        u.user = peers.front().user;
        u.host = peers.front().ip;
        u.port = peers.front().port;
        return u;
      }
      const hal::Ipv4Address leader{iface.subnet().network.value + 1};
      if (leader == iface.address) return std::nullopt;
      sip::SipUri u;
      u.user.clear();  // the unit behind the leader address is not known by name
      u.host = leader.toString();
      return u;
    };
    co.resolve = [this](const std::string& host) -> std::optional<std::string> {
      if (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0) return mdns->resolve(host);
      return std::nullopt;
    };
    server = std::make_unique<control::ControlServer>(*ua, *mgr, gLines.core(), co);
    server->setListener(this);
    ESP_LOGI(TAG, "SIP ready ip=%s port=%u", ip.c_str(), static_cast<unsigned>(cfg.sip.port));
    return true;
  }

  // Scanning is suppressed while a call is up so the leader's AP never leaves the voice channel.
  void onIncoming(const phone::sip::CallInfo&) override { roles->setCallActive(true); }
  void onRinging() override { roles->setCallActive(true); }
  void onEstablished(const phone::sip::CallInfo&, const phone::sip::MediaInfo&) override { roles->setCallActive(true); }
  void onEnded(const phone::sip::EndInfo&) override { roles->setCallActive(false); }
};

void coreTask(void*) {
  using namespace phone;
  esp::EspStorage storage(gClock);
  config::PollingFileWatcher watcher(storage, gClock, 1000ms);
  config::ConfigManagerOptions copts;
  copts.paths.defaultsDir = "/etc/phone";
  copts.paths.runtimeDir = "/runtime";  // SPIFFS is flat: the partition mount is the runtime directory
  copts.limits.maxMemoryBytes = 64 * 1024;
  copts.limits.maxSourceBytes = 16 * 1024;
  config::ConfigManager configManager(storage, gClock, watcher, copts);
  configManager.start();
  for (const auto& e : configManager.errors()) ESP_LOGW(TAG, "config: %s", e.toString().c_str());
  config::Config cfg = configManager.config();
  {
    esp::EspSecretStore secrets;
    switch (sys::applySecrets(cfg, secrets)) {
      case sys::SecretOutcome::Applied: ESP_LOGI(TAG, "pair key loaded from the secure store"); break;
      case sys::SecretOutcome::StoredButInvalid:
        ESP_LOGW(TAG, "the stored pair key is not a valid Wi-Fi key; ignoring it");
        break;
      case sys::SecretOutcome::NoneStored: break;
    }
  }
  if (config::usesFactoryPsk(cfg)) {
    ESP_LOGW(TAG, "WARNING: the factory Wi-Fi key is in use; provision a per-pair key (docs/SECURITY.md)");
  }
  {
    std::lock_guard<std::mutex> lock(gUiMutex);
    gUiConfig = cfg.ui;
    gDisplayConfig = cfg.display;
    gTouchConfig = cfg.touch;
    gPowerConfig = cfg.power;
  }
  gConfigReady = true;
  esp_task_wdt_add(nullptr);  // a hung core task resets the chip instead of leaving a dead unit

  esp::EspWifi wifi;
  if (!wifi.init()) {
    ESP_LOGE(TAG, "wifi init failed");
    vTaskDelete(nullptr);
    return;
  }
  esp::EspNetIf net;
  const hal::MacAddress mac = wifi.staMac();
  ESP_LOGI(TAG, "mac %s", mac.toString().c_str());
  wifi.setCountry(cfg.network.country);  // before the role controller starts the AP
  ESP_LOGI(TAG, "wifi channel %d (country %s)", net::resolveChannel24(cfg.network.country, cfg.network.channel),
           cfg.network.country.empty() ? "-" : cfg.network.country.c_str());
  {
    // The unit's SIP user: the name stored by provisioning, else sip.user, else phone-<mac>.
    esp::EspSecretStore names;
    cfg.sip.user = sys::effectiveUserName(cfg, names, mac);
    ESP_LOGI(TAG, "unit name: %s", cfg.sip.user.c_str());
  }
  char labelBuf[32];
  std::snprintf(labelBuf, sizeof labelBuf, "phone-%02x%02x%02x", mac.bytes[3], mac.bytes[4], mac.bytes[5]);
  const std::string hostLabel = labelBuf;

  auto planner = [&]() {
    net::SubnetRequest req;
    req.ssid = cfg.network.ssid;
    req.candidates = cfg.network.subnetCandidates;
    req.avoid = cfg.network.avoid;
    req.visible = net.visibleSubnets();
    req.maxFollowers = cfg.network.maxFollowers;
    return net::chooseSubnet(req);
  };
  role::RoleController controller(role::RoleParams::fromConfig(cfg.network, mac), wifi, net, gClock, planner);
  wifi.setEventHandler([&](const hal::WifiEvent& e) { controller.onWifiEvent(e); });

  std::unique_ptr<CallStack> calls;
  auto installNoLinkHandler = [&]() {
    gLines.core().setHandler([](const std::string&) { gLines.core().send("ERROR no link"); });
  };
  installNoLinkHandler();
  gLines.core().send(control::formatHello());  // the UI task waits for this before it sends anything

  auto nextInitTry = gClock.now();  // after a failed CallStack init, wait before the next try
  auto syncCalls = [&]() {
    const auto addr = net.address();
    const std::string ip = addr ? addr->address.toString() : std::string();
    if (calls && calls->ip == ip) return;
    if (calls && calls->mdns) calls->mdns->stop();
    calls.reset();
    installNoLinkHandler();
    if (!addr) return;
    if (gClock.now() < nextInitTry) return;
    auto fresh = std::make_unique<CallStack>();
    if (fresh->init(*addr, hostLabel, cfg, controller)) calls = std::move(fresh);
    else nextInitTry = gClock.now() + 2s;  // do not retry (and log) on every pass of the loop
  };

  controller.start();
  role::State lastState = role::State::Idle;
  int lastPeers = -1;
  const auto startedAt = gClock.now();
  bool healthyMarked = false;
  config::UiConfig seenUi = cfg.ui;
  config::PowerConfig seenPower = cfg.power;
  for (;;) {
    esp_task_wdt_reset();
    if (!healthyMarked && gClock.now() - startedAt >= 60s) {
      sys::markHealthy(gBootRecord);  // it ran a minute: the next abnormal reset starts a fresh count
      healthyMarked = true;
    }
    wifi.pump();
    controller.tick();
    configManager.tick();
    {
      const auto& live = configManager.config();  // hot-reloaded UI and power settings go to the UI task
      if (!(live.ui == seenUi) || !(live.power == seenPower)) {
        seenUi = live.ui;
        seenPower = live.power;
        std::lock_guard<std::mutex> lock(gUiMutex);
        gUiConfig = seenUi;
        gPowerConfig = seenPower;
        ++gUiVersion;
      }
    }
    watcher.tick();
    gLines.core().dispatch();
    if (controller.status().state != lastState || controller.status().peers != lastPeers) {
      lastState = controller.status().state;
      lastPeers = controller.status().peers;  // a follower joining or leaving is worth a line too
      ESP_LOGI(TAG, "state=%s peers=%d", std::string(role::stateName(lastState)).c_str(), lastPeers);
    }
    syncCalls();
    if (calls) {
      const auto& rs = controller.status();
      control::LinkState link = control::LinkState::Searching;
      if (rs.role == role::Role::Follower && rs.state == role::State::Follower) link = control::LinkState::Connected;
      else if (rs.role == role::Role::Leader) link = rs.peers > 0 ? control::LinkState::Connected : control::LinkState::Leader;
      calls->server->setLink(link, rs.peers);
      calls->server->setPeers(control::choicesFromMdns(calls->mdns->peers()));
      calls->mdns->setRole(rs.role == role::Role::Leader ? "leader" : "follower");
      calls->ua->tick();
      calls->mgr->tick();
      calls->mdns->tick();
    }

    // Sleep until the next deadline, but at most 20 ms: Wi-Fi events and UI lines arrive from other tasks.
    auto wake = gClock.now() + 20ms;
    for (const auto& t : {controller.nextWake(), configManager.nextWake(), watcher.nextWake(),
                          calls ? calls->ua->nextWake() : std::nullopt, calls ? calls->mgr->nextWake() : std::nullopt,
                          calls ? calls->mdns->nextWake() : std::nullopt}) {
      if (t && *t < wake) wake = *t;
    }
    const auto waitMs = std::clamp<long>(std::chrono::duration_cast<std::chrono::milliseconds>(wake - gClock.now()).count(), 0, 20);
    if (calls) {
      fd_set rd;
      FD_ZERO(&rd);
      int maxFd = -1;
      for (int fd : {calls->sipSock->fd(), calls->rtpSock->fd(), calls->mdnsSock->fd()}) {
        FD_SET(fd, &rd);
        maxFd = std::max(maxFd, fd);
      }
      timeval tv{0, static_cast<suseconds_t>(waitMs * 1000)};
      if (select(maxFd + 1, &rd, nullptr, nullptr, &tv) > 0) {
        calls->sipSock->dispatch();
        calls->rtpSock->dispatch();
        calls->mdnsSock->dispatch();
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(std::max<long>(waitMs, 1)));
    }
  }
}

void uiTask(void*) {
  using namespace phone;
  while (!gConfigReady) vTaskDelay(pdMS_TO_TICKS(20));
  esp::EspInput input(gClock);
  input.init();
  esp::EspDisplay display;
  config::DisplayConfig displayCfg;
  config::TouchConfig touchCfg;
  {
    std::lock_guard<std::mutex> lock(gUiMutex);
    displayCfg = gDisplayConfig;
    touchCfg = gTouchConfig;
  }
  const bool lcdOk = display.init(displayCfg.driver);
  if (!lcdOk) ESP_LOGW(TAG, "no LCD (display.driver none or init failed): the screen is mirrored to the serial UI only");
  esp::EspPower power;
  if (!power.init()) ESP_LOGE(TAG, "battery ADC init failed");
  config::UiConfig uiCfg;
  config::PowerConfig powerCfg;
  unsigned seen = 0;
  {
    std::lock_guard<std::mutex> lock(gUiMutex);
    uiCfg = gUiConfig;
    powerCfg = gPowerConfig;
    seen = gUiVersion.load();
  }
  // The screen, the events and the buttons are also available over the USB serial line, so a host can
  // stand in for the LCD and the buttons (scripts/phone_ui.py).
  const ui::LineSink sink = [](const std::string& l) {
    std::printf("\n%s\n", l.c_str());
    std::fflush(stdout);
  };
  // The stylus is two more virtual buttons: top half CALL, bottom half END (ui/touch_input.h).
  ui::TouchInput touchInput(&input);
  esp::Xpt2046 touchChip;
  const bool touchOk = touchCfg.enabled && touchChip.init();
  if (touchCfg.enabled && !touchOk) ESP_LOGW(TAG, "touch enabled but the XPT2046 did not start");
  const ui::TouchCalibration touchCal;  // measured values go here (docs/VERIFICATION.md)
  const int screenW = lcdOk ? display.panelInfo().width : 320;
  const int screenH = lcdOk ? display.panelInfo().height : 240;
  bool touchLogged = false;
  ui::RemoteInput remoteInput(&touchInput);
  ui::MirrorDisplay mirror(lcdOk ? &display : nullptr, sink);
  ui::TeeLineChannel tee(gLines.ui(), sink);
  ui::UiController ui(tee, remoteInput, mirror, power, gClock, uiCfg, powerCfg);
  gRemoteInput = &remoteInput;
  esp_task_wdt_add(nullptr);
  for (;;) {
    esp_task_wdt_reset();
    if (gUiVersion.load() != seen) {
      std::lock_guard<std::mutex> lock(gUiMutex);
      seen = gUiVersion.load();
      ui.setConfig(gUiConfig, gPowerConfig);
    }
    input.poll();
    if (touchOk) {
      const auto raw = touchChip.read();
      if (raw) {
        if (!touchLogged) ESP_LOGI(TAG, "touch raw x=%d y=%d", raw->x, raw->y);  // first sample of each touch, for calibration
        touchLogged = true;
        touchInput.feed(ui::mapTouch(raw->x, raw->y, touchCal, screenW, screenH), screenH);
      } else {
        touchLogged = false;
        touchInput.feed(std::nullopt, screenH);
      }
    }
    remoteInput.poll();
    if (gUiResync.exchange(false)) mirror.resend();
    gLines.ui().dispatch();
    ui.tick();
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

}  // namespace

// Serial input task: the only reader of the console UART. Handles provisioning (docs/SECURITY.md: a host
// script sends "P2P-PSK-SET <key>" or "P2P-NAME-SET <name>") and the bench serial UI (UI-KEY, UI-CMD, UI-SYNC).
// The key goes into NVS; replies never contain it. Anyone with the cable can already reflash a
// development-mode unit, so this adds no new access.
void serialTask(void*) {
  const uart_port_t port = static_cast<uart_port_t>(CONFIG_ESP_CONSOLE_UART_NUM);
  uart_driver_install(port, 256, 0, 0, nullptr, 0);
  phone::esp::EspSecretStore secrets;
  std::string line;
  for (;;) {
    uint8_t c;
    if (uart_read_bytes(port, &c, 1, pdMS_TO_TICKS(1000)) != 1) continue;
    if (c != '\n') {
      if (line.size() < 160) line.push_back(static_cast<char>(c));
      continue;
    }
    const auto reply = phone::sys::handleProvisioningLine(line, secrets);
    if (!reply.handled) {
      // Not a provisioning line: maybe the serial UI (UI-KEY, UI-CMD, UI-SYNC).
      if (const auto action = phone::ui::parseRemoteLine(line)) {
        if (const auto* key = std::get_if<phone::ui::RemoteKey>(&*action)) {
          if (auto* in = gRemoteInput.load()) in->inject(key->event);
        } else if (const auto* cmd = std::get_if<phone::ui::RemoteCommand>(&*action)) {
          gLines.ui().send(cmd->line);
        } else {
          gUiResync = true;
        }
      }
      line.clear();
      continue;
    }
    line.clear();
    std::printf("\n%s\n", reply.text.c_str());
    std::fflush(stdout);
    if (reply.restart) {
      vTaskDelay(pdMS_TO_TICKS(500));
      esp_restart();
    }
  }
}

extern "C" void app_main() {
  using namespace phone;
  ESP_LOGI(TAG, "firmware %s", esp_app_get_description()->version);
#ifndef P2P_FLAVOR
#define P2P_FLAVOR ""
#endif
  {
    const bool encrypted = esp_flash_encryption_enabled();
    const bool wantSecure = std::string_view(P2P_FLAVOR) == "secure";
    // A secure image on a chip that is not encrypted yet is normal on the very first boot in development
    // mode (the bootloader encrypts it); a plain image on an encrypted chip means a mix-up in the lab.
    if (wantSecure && !encrypted) ESP_LOGW(TAG, "secure build, but flash encryption is not active on this chip");
    if (!wantSecure && encrypted) ESP_LOGW(TAG, "plain build running on a chip with flash encryption active");
  }
  const auto reason = mapResetReason(esp_reset_reason());
  const auto boot = sys::evaluateBoot(reason, gBootRecord);
  ESP_LOGI(TAG, "boot: reset reason %s, %u abnormal in a row", sys::resetReasonName(reason),
           static_cast<unsigned>(boot.abnormalResets));
  if (boot.holdOff.count() > 0) {
    // Repeated brown-outs/hangs: starting the radio again at once would drain the cells for nothing.
    ESP_LOGW(TAG, "restart loop (%u): waiting %d s before starting Wi-Fi", static_cast<unsigned>(boot.abnormalResets),
             static_cast<int>(boot.holdOff.count()));
    vTaskDelay(pdMS_TO_TICKS(boot.holdOff.count() * 1000));
  }
  // NVS holds the Wi-Fi driver's data and the pair key. Erase it only for the errors that mean "unusable,
  // start over" (a new layout, or a flavor switch: plaintext NVS cannot be read with encryption on, and
  // the reverse). Any other error is left alone so a transient fault cannot wipe the pair key.
  const esp_err_t nvsErr = nvs_flash_init();
  if (nvsErr == ESP_ERR_NVS_NO_FREE_PAGES || nvsErr == ESP_ERR_NVS_NEW_VERSION_FOUND ||
      nvsErr == ESP_ERR_NVS_WRONG_ENCRYPTION || nvsErr == ESP_ERR_NVS_CORRUPT_KEY_PART) {
    ESP_LOGW(TAG, "NVS unusable (%s): erasing it; the pair key must be provisioned again", esp_err_to_name(nvsErr));
    nvs_flash_erase();
    ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_flash_init());
  } else if (nvsErr != ESP_OK) {
    ESP_LOGE(TAG, "NVS init failed (%s); the pair key and Wi-Fi calibration are unavailable", esp_err_to_name(nvsErr));
  }
  esp_netif_init();
  esp_event_loop_create_default();
  if (!phone::esp::mountStorage()) ESP_LOGE(TAG, "storage mount failed; running on built-in defaults");
  xTaskCreate(coreTask, "core", 20 * 1024, nullptr, 5, nullptr);
  xTaskCreate(uiTask, "ui", 8 * 1024, nullptr, 4, nullptr);
  xTaskCreate(serialTask, "serial", 4 * 1024, nullptr, 3, nullptr);
}
