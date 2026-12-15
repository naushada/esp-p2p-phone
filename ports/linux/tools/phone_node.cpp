// ---------------------------------------------------------------------------
// File:        ports/linux/tools/phone_node.cpp
// Created:     2026-12-14
// Description: One emulated phone unit for the container rig: loads the Lua
//              config, joins the emulated Wi-Fi air over UDP multicast, runs
//              the real role election and prints one STATUS line on stdout
//              whenever the role, state, peers or address change.
//              usage: phone-node --mac <aa:bb:..> [--defaults dir] [--runtime dir]
//                     [--iface eth0] [--group 239.255.77.77] [--port 47077]
//                     [--dry-ip] [--run-seconds N] [--auto-answer] [--cmd-fifo path] [--serial-ui]
//                     [--name unit-name]
//              --serial-ui runs the real UI module in this process, as on the board, and speaks the
//              board's serial UI lines on stdin/stdout (ui/remote_ui.h), so scripts/phone_ui.py can
//              drive it (scripts/ui-rig.sh). The other output (STATUS, CALL ...) stays on stdout.
//              Once the unit has an address it also runs SIP and RTP on it. Commands (one per
//              line, written to the fifo): CALL <sip-uri>, ANSWER, HANGUP. Call events are
//              printed as CALL ... lines; CALL_END carries the media statistics.
// ---------------------------------------------------------------------------
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>
#include <signal.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <variant>

#include "hal/fakes/fake_line_channel.h"
#include "hal/fakes/fake_secret_store.h"
#include "system/identity.h"
#include "hal/fakes/fake_ui.h"
#include "ui/remote_ui.h"
#include "ui/ui_controller.h"
#include "../emulation/air_mux.h"
#include "../emulation/command_runner.h"
#include "../emulation/emulated_net_if.h"
#include "../emulation/emulated_wifi.h"
#include "../emulation/udp_multicast_air.h"
#include "../inotify_file_watcher.h"
#include "../posix_storage.h"
#include "../udp_socket.h"
#include "../system_clock.h"
#include "call/call_manager.h"
#include "control/control_server.h"
#include "fd_line_channel.h"
#include "mdns/mdns_node.h"
#include "multicast_socket.h"
#include "config/config_manager.h"
#include "hal/fakes/fake_audio.h"
#include "role/role_controller.h"
#include "sip/sip_trace.h"

using namespace phone;
using namespace std::chrono_literals;

namespace {

volatile sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }

// Accepts every command without running it, for hosts without NET_ADMIN.
class DryRunner final : public emulation::CommandRunner {
 public:
  bool run(const std::vector<std::string>&) override { return true; }
};

const char* roleName(role::Role r) {
  switch (r) {
    case role::Role::Leader: return "leader";
    case role::Role::Follower: return "follower";
    case role::Role::None: break;
  }
  return "none";
}

// Dominant frequency of the second half of mono 8 kHz samples, by zero crossings.
double toneHz(const std::vector<std::int16_t>& s) {
  if (s.size() < 4000) return 0;
  const std::size_t from = s.size() / 2;
  int crossings = 0;
  for (std::size_t i = from + 1; i < s.size(); ++i) {
    if ((s[i - 1] < 0) != (s[i] < 0)) ++crossings;
  }
  return crossings / 2.0 / (static_cast<double>(s.size() - from) / 8000.0);
}

const char* endReasonName(sip::EndReason r) {
  switch (r) {
    case sip::EndReason::LocalHangup: return "local_hangup";
    case sip::EndReason::RemoteHangup: return "remote_hangup";
    case sip::EndReason::Cancelled: return "cancelled";
    case sip::EndReason::Rejected: return "rejected";
    case sip::EndReason::NoAnswer: return "no_answer";
    case sip::EndReason::Timeout: return "timeout";
    case sip::EndReason::Failed: return "failed";
  }
  return "failed";
}

// SIP, RTP and a fake audio device (a 440 Hz microphone, a recording speaker) on the unit's address.
struct CallStack final : sip::UaListener {
  std::string ip;
  bool autoAnswer{false};
  std::unique_ptr<linux_port::UdpSocket> sipSock, rtpSock;
  hal::FakeAudio audio;
  struct Tx final : sip::SipTransport {
    hal::DatagramSocket* sock{nullptr};
    bool send(const sip::Endpoint& to, std::string_view d) override {
      return sock->sendTo(to.host, to.port,
                          std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(d.data()), d.size()));
    }
  } tx;
  std::unique_ptr<sip::UserAgent> ua;
  std::unique_ptr<call::CallManager> mgr;
  std::unique_ptr<control::ControlServer> server;
  std::unique_ptr<linux_port::MulticastSocket> mdnsSock;
  std::unique_ptr<mdns::MdnsNode> mdns;
  hal::Ipv4Interface iface;

  bool init(const hal::Ipv4Interface& ifc, const std::string& hostLabel, const config::Config& cfg,
            const hal::Clock& clock, bool answer, hal::LineChannel& channel, std::string* error) {
    iface = ifc;
    const std::string address = ifc.address.toString();
    ip = address;
    autoAnswer = answer;
    sipSock = linux_port::UdpSocket::create(cfg.sip.port, error);
    rtpSock = sipSock ? linux_port::UdpSocket::create(16384, error) : nullptr;
    if (!sipSock || !rtpSock) return false;
    tx.sock = sipSock.get();
    sip::UaOptions o;
    o.user = cfg.sip.user;
    o.localHost = address;
    o.port = cfg.sip.port;
    o.ringTimeout = cfg.call.ringTimeout;
    o.ptimeMs = static_cast<int>(cfg.audio.ptime.count());
    for (auto c : cfg.sip.codecs) o.codecs.push_back(c == config::Codec::Pcmu ? sip::AudioCodec::Pcmu : sip::AudioCodec::Pcma);
    ua = std::make_unique<sip::UserAgent>(o, tx, clock);
    if (cfg.log.sipTrace) {  // one line per SIP message on stdout (log.sip_trace / log.sip_hex)
      ua->setTraceSink([unit = cfg.sip.user, hex = cfg.log.sipHex, &clock](bool outgoing, const sip::Endpoint& peer,
                                                                           std::string_view text) {
        sip::TraceRecord r;
        r.outgoing = outgoing;
        r.uptimeMs = std::chrono::duration_cast<std::chrono::milliseconds>(clock.now().time_since_epoch()).count();
        r.unit = unit;
        r.peer = peer.host + ":" + std::to_string(peer.port);
        r.bytes = text;
        r.withHex = hex;
        std::cout << sip::formatTraceLine(r) << std::endl;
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
    mgr = std::make_unique<call::CallManager>(*ua, audio, *sipSock, *rtpSock, clock, m);
    control::ControlOptions co;
    co.volume = media::VolumeState::fromConfig(cfg.audio);
    // "CALL -": the configured peer, else the first unit mDNS found, else the leader at the subnet's .1
    co.defaultPeer = [this, &cfg]() -> std::optional<sip::SipUri> {
      if (!cfg.call.peer.empty()) return sip::SipUri::parse(cfg.call.peer);
      if (mdns) {
        const auto peers = mdns->peers();
        if (!peers.empty()) {
          sip::SipUri u;
          u.user = peers.front().user;
          u.host = peers.front().ip;
          u.port = peers.front().port;
          return u;
        }
      }
      const hal::Ipv4Address leader{(iface.subnet().network.value) + 1};
      if (leader == iface.address) return std::nullopt;  // we are the leader and nobody was found
      sip::SipUri u;
      u.user.clear();  // the unit behind the leader address is not known by name
      u.host = leader.toString();
      return u;
    };
    co.resolve = [this](const std::string& host) -> std::optional<std::string> {
      if (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0 && mdns) return mdns->resolve(host);
      return std::nullopt;
    };
    mdnsSock = linux_port::MulticastSocket::create(mdns::kMdnsGroup, mdns::kMdnsPort, address, error);
    if (!mdnsSock) return false;
    mdns::MdnsOptions mo;
    mo.host = hostLabel;
    mo.instance = hostLabel;
    mo.localIp = address;
    mo.port = cfg.sip.port;
    mo.user = cfg.sip.user;
    mdns = std::make_unique<mdns::MdnsNode>(*mdnsSock, clock, mo);
    mdns->setPeerHandler([](const mdns::MdnsPeer& p, bool present) {
      std::cout << "MDNS peer " << (present ? "+" : "-") << " name=" << p.host << " ip=" << p.ip << " port=" << p.port
                << " role=" << p.role << " user=" << p.user << std::endl;
    });
    mdns->start();
    server = std::make_unique<control::ControlServer>(*ua, *mgr, channel, co);
    server->setListener(this);
    std::cout << "SIP ready ip=" << address << " port=" << cfg.sip.port << std::endl;
    return true;
  }

  void onIncoming(const sip::CallInfo& c) override {
    std::cout << "CALL incoming from=" << c.peer.toString() << std::endl;
    if (autoAnswer) ua->answer();
  }
  void onRinging() override { std::cout << "CALL ringing" << std::endl; }
  void onEstablished(const sip::CallInfo& c, const sip::MediaInfo& m) override {
    std::cout << "CALL established peer=" << c.peer.toString() << " media=" << m.remote.address << ":" << m.remote.rtpPort << std::endl;
  }
  void onEnded(const sip::EndInfo& e) override {
    const auto& s = mgr->lastStats();
    std::cout << "CALL_END reason=" << endReasonName(e.reason) << " status=" << e.status << " sent=" << s.sent
              << " received=" << s.received << " lost=" << s.jitter.lost << " late=" << s.jitter.late
              << " concealed=" << s.concealed << " delay_ms=" << s.jitter.currentDelay.count()
              << " tone_hz=" << static_cast<int>(toneHz(audio.played()) + 0.5) << std::endl;
    audio = hal::FakeAudio();
  }
};

}  // namespace

namespace {
// Lines from stdin (the serial UI), read without blocking. Returns false at end of input.
class StdinLines {
 public:
  explicit StdinLines(std::function<void(const std::string&)> onLine) : onLine_(std::move(onLine)) {
    ::fcntl(STDIN_FILENO, F_SETFL, ::fcntl(STDIN_FILENO, F_GETFL) | O_NONBLOCK);
  }
  bool dispatch() {
    char buf[512];
    for (;;) {
      const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
      if (n == 0) return false;
      if (n < 0) return true;  // nothing more for now (EAGAIN)
      pending_.append(buf, static_cast<std::size_t>(n));
      for (std::size_t nl; (nl = pending_.find('\n')) != std::string::npos;) {
        onLine_(pending_.substr(0, nl));
        pending_.erase(0, nl + 1);
      }
      if (pending_.size() > 4096) pending_.clear();
    }
  }

 private:
  std::function<void(const std::string&)> onLine_;
  std::string pending_;
};
}  // namespace

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  std::string macText, defaults = "/etc/phone", runtime = "/runtime/config", iface = "eth0";
  emulation::UdpAirOptions air;
  bool dryIp = false;
  int runSeconds = 0;
  bool autoAnswer = false;
  std::string cmdFifo;
  std::string unitName;
  bool serialUi = false;

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
    if (a == "--mac") macText = next();
    else if (a == "--defaults") defaults = next();
    else if (a == "--runtime") runtime = next();
    else if (a == "--iface") iface = next();
    else if (a == "--group") air.group = next();
    else if (a == "--port") air.port = static_cast<std::uint16_t>(std::atoi(next().c_str()));
    else if (a == "--dry-ip") dryIp = true;
    else if (a == "--auto-answer") autoAnswer = true;
    else if (a == "--cmd-fifo") cmdFifo = next();
    else if (a == "--serial-ui") serialUi = true;
    else if (a == "--name") unitName = next();
    else if (a == "--run-seconds") runSeconds = std::atoi(next().c_str());
    else {
      std::fprintf(stderr, "unknown argument: %s\n", a.c_str());
      return 2;
    }
  }
  const auto mac = hal::MacAddress::parse(macText);
  if (!mac) {
    std::fprintf(stderr, "usage: %s --mac aa:bb:cc:dd:ee:ff [options]\n", argv[0]);
    return 2;
  }

  signal(SIGINT, onSignal);
  signal(SIGTERM, onSignal);

  linux_port::SystemClock clock;
  linux_port::PosixStorage storage("/", clock);
  std::error_code ec;
  fs::create_directories(runtime, ec);  // the watcher needs the directory to exist
  linux_port::InotifyFileWatcher watcher("/");

  config::ConfigManagerOptions copts;
  copts.paths.defaultsDir = defaults;
  copts.paths.runtimeDir = runtime;
  config::ConfigManager configManager(storage, clock, watcher, copts);
  configManager.start();
  for (const auto& e : configManager.errors()) std::fprintf(stderr, "config: %s\n", e.toString().c_str());
  config::Config cfg = configManager.config();
  {
    // The unit's SIP user: --name (what provisioning stores on the board), else sip.user, else phone-<mac>.
    hal::FakeSecretStore names;
    if (!unitName.empty()) {
      if (!sys::isValidUnitName(unitName)) {
        std::fprintf(stderr, "invalid --name '%s' (letters, digits and '-', 1 to 24 characters)\n", unitName.c_str());
        return 2;
      }
      names.set(hal::kSecretUnitName, unitName);
    }
    cfg.sip.user = sys::effectiveUserName(cfg, names, *mac);
  }

  std::string error;
  auto transport = emulation::UdpMulticastAir::create(air, &error);
  if (!transport) {
    std::fprintf(stderr, "cannot join the air: %s\n", error.c_str());
    return 1;
  }
  emulation::AirMux mux(*transport);
  emulation::EmulatedWifi wifi(mux, clock, *mac);
  emulation::ExecCommandRunner realRunner;
  DryRunner dryRunner;
  emulation::CommandRunner& runner = dryIp ? static_cast<emulation::CommandRunner&>(dryRunner) : realRunner;
  emulation::EmulatedNetIfOptions nopts;
  nopts.interfaceName = iface;
  emulation::EmulatedNetIf net(mux, clock, *mac, runner, nopts);

  auto planner = [&]() {
    net::SubnetRequest req;
    req.ssid = cfg.network.ssid;
    req.candidates = cfg.network.subnetCandidates;
    req.avoid = cfg.network.avoid;
    req.visible = net.visibleSubnets();
    req.maxFollowers = cfg.network.maxFollowers;
    return net::chooseSubnet(req);
  };
  role::RoleController controller(role::RoleParams::fromConfig(cfg.network, *mac), wifi, net, clock, planner);
  wifi.setEventHandler([&](const hal::WifiEvent& e) { controller.onWifiEvent(e); });

  std::string lastLine;
  auto report = [&]() {
    const auto& s = controller.status();
    std::string line = "STATUS mac=" + mac->toString();
    line += " role=";
    line += roleName(s.role);
    line += " state=";
    line += std::string(role::stateName(s.state));
    line += " peers=" + std::to_string(s.peers);
    line += " ip=";
    line += net.address() ? net.address()->address.toString() : std::string("-");
    if (line != lastLine) {
      std::cout << line << std::endl;
      lastLine = line;
    }
  };

  int cmdFd = -1;
  if (!cmdFifo.empty()) {
    ::mkfifo(cmdFifo.c_str(), 0600);
    cmdFd = ::open(cmdFifo.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
  }
  linux_port::FdLineChannel fdChannel(cmdFd, STDOUT_FILENO, "UI ");

  // --serial-ui: the core talks to a UiController in this process (as on the board), and a host drives
  // that UI through stdin/stdout.
  hal::FakeLinePair uiPair;
  hal::FakePower uiPower;
  uiPower.set({6000, false, std::nullopt});  // full 4xAA: the rig has no battery
  const ui::LineSink uiSink = [](const std::string& l) { std::cout << l << std::endl; };
  ui::TeeLineChannel uiTee(uiPair.ui(), uiSink);
  ui::RemoteInput uiInput(nullptr);
  ui::MirrorDisplay uiDisplay(nullptr, uiSink);
  std::unique_ptr<ui::UiController> uiController;
  std::unique_ptr<StdinLines> uiStdin;
  bool stdinOpen = false;
  if (serialUi) {
    uiController = std::make_unique<ui::UiController>(uiTee, uiInput, uiDisplay, uiPower, clock, cfg.ui, cfg.power);
    uiStdin = std::make_unique<StdinLines>([&](const std::string& line) {
      const auto action = ui::parseRemoteLine(line);
      if (!action) return;
      if (const auto* key = std::get_if<ui::RemoteKey>(&*action)) uiInput.inject(key->event);
      else if (const auto* cmd = std::get_if<ui::RemoteCommand>(&*action)) uiPair.ui().send(cmd->line);
      else uiDisplay.resend();
    });
    stdinOpen = true;
  }
  hal::LineChannel& channel = serialUi ? static_cast<hal::LineChannel&>(uiPair.core())
                                       : static_cast<hal::LineChannel&>(fdChannel);
  auto installNoLinkHandler = [&]() {
    channel.setHandler([&](const std::string&) { channel.send("ERROR no link"); });
  };
  installNoLinkHandler();
  char labelBuf[32];
  std::snprintf(labelBuf, sizeof labelBuf, "phone-%02x%02x%02x", mac->bytes[3], mac->bytes[4], mac->bytes[5]);
  const std::string hostLabel = labelBuf;
  std::unique_ptr<CallStack> calls;
  auto syncCalls = [&]() {
    const std::string ip = net.address() ? net.address()->address.toString() : std::string();
    if (calls && calls->ip == ip) return;
    calls.reset();  // the address changed (or went away): the old sockets are no longer valid
    installNoLinkHandler();
    if (ip.empty()) return;
    auto fresh = std::make_unique<CallStack>();
    std::string err;
    if (fresh->init(*net.address(), hostLabel, cfg, clock, autoAnswer, channel, &err)) calls = std::move(fresh);
    else std::fprintf(stderr, "cannot start SIP: %s\n", err.c_str());
  };

  controller.start();
  const auto deadline = runSeconds > 0 ? clock.now() + std::chrono::seconds(runSeconds) : hal::Clock::TimePoint::max();
  report();

  while (!g_stop && clock.now() < deadline) {
    if (serialUi) {
      uiPair.pump();
      uiInput.poll();
      uiController->tick();
      uiPair.pump();
    }
    wifi.tick();
    net.tick();
    controller.tick();
    configManager.tick();
    report();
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

    auto wake = clock.now() + 1s;
    if (uiController) {
      if (const auto t = uiController->nextWake(); t && *t < wake) wake = *t;
    }
    for (const auto& t : {wifi.nextWake(), net.nextWake(), controller.nextWake(), configManager.nextWake(),
                          calls ? calls->ua->nextWake() : std::nullopt, calls ? calls->mgr->nextWake() : std::nullopt,
                          calls ? calls->mdns->nextWake() : std::nullopt}) {
      if (t && *t < wake) wake = *t;
    }
    const auto wait = std::clamp(std::chrono::duration_cast<std::chrono::milliseconds>(wake - clock.now()),
                                 0ms, 1000ms);
    pollfd fds[7] = {{transport->fd(), POLLIN, 0}, {watcher.fd(), POLLIN, 0}, {cmdFd, POLLIN, 0},
                     {calls ? calls->sipSock->fd() : -1, POLLIN, 0}, {calls ? calls->rtpSock->fd() : -1, POLLIN, 0},
                     {calls ? calls->mdnsSock->fd() : -1, POLLIN, 0},
                     {stdinOpen ? STDIN_FILENO : -1, POLLIN, 0}};
    poll(fds, 7, static_cast<int>(wait.count()));
    transport->dispatch();
    watcher.dispatch();
    if (calls) {
      calls->sipSock->dispatch();
      calls->rtpSock->dispatch();
      calls->mdnsSock->dispatch();
    }
    if (!serialUi && cmdFd >= 0 && (fds[2].revents & POLLIN)) fdChannel.dispatch();
    if (stdinOpen && (fds[6].revents & (POLLIN | POLLHUP))) {
      if (!uiStdin->dispatch()) g_stop = 1;  // the host closed the UI: shut the unit down
    }
  }
  if (calls) calls->mdns->stop();  // goodbye so peers drop us at once
  calls.reset();
  std::cout << "EXIT mac=" << mac->toString() << std::endl;
  return 0;
}
