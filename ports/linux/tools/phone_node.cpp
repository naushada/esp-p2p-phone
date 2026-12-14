// ---------------------------------------------------------------------------
// File:        ports/linux/tools/phone_node.cpp
// Created:     2026-12-14
// Description: One emulated phone unit for the container rig: loads the Lua
//              config, joins the emulated Wi-Fi air over UDP multicast, runs
//              the real role election and prints one STATUS line on stdout
//              whenever the role, state, peers or address change.
//              usage: phone-node --mac <aa:bb:..> [--defaults dir] [--runtime dir]
//                     [--iface eth0] [--group 239.255.77.77] [--port 47077]
//                     [--dry-ip] [--run-seconds N] [--auto-answer] [--cmd-fifo path]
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
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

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
#include "config/config_manager.h"
#include "hal/fakes/fake_audio.h"
#include "role/role_controller.h"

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

  bool init(const std::string& address, const config::Config& cfg, const hal::Clock& clock, bool answer,
            std::string* error) {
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
    call::CallManagerOptions m;
    m.ptime = cfg.audio.ptime;
    m.jitter.minDelay = cfg.audio.jitterMin;
    m.jitter.maxDelay = cfg.audio.jitterMax;
    m.callVolumePct = cfg.audio.callVolumePct;
    m.ringVolumePct = cfg.audio.ringVolumePct;
    m.ringOn = cfg.audio.ringOn;
    m.ringOff = cfg.audio.ringOff;
    mgr = std::make_unique<call::CallManager>(*ua, audio, *sipSock, *rtpSock, clock, m);
    mgr->setListener(this);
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

void handleCommand(CallStack* calls, const std::string& line) {
  std::istringstream in(line);
  std::string cmd, arg;
  in >> cmd >> arg;
  if (!calls) {
    std::cout << "CMD ignored (no address yet): " << line << std::endl;
    return;
  }
  if (cmd == "CALL") {
    const auto uri = sip::SipUri::parse(arg);
    if (!uri || !calls->ua->call(*uri)) std::cout << "CMD CALL refused" << std::endl;
  } else if (cmd == "ANSWER") {
    calls->ua->answer();
  } else if (cmd == "HANGUP") {
    calls->ua->hangup();
  } else if (!cmd.empty()) {
    std::cout << "CMD unknown: " << cmd << std::endl;
  }
}

}  // namespace

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  std::string macText, defaults = "/etc/phone", runtime = "/runtime/config", iface = "eth0";
  emulation::UdpAirOptions air;
  bool dryIp = false;
  int runSeconds = 0;
  bool autoAnswer = false;
  std::string cmdFifo;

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
  const config::Config cfg = configManager.config();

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
  std::string cmdBuffer;
  if (!cmdFifo.empty()) {
    ::mkfifo(cmdFifo.c_str(), 0600);
    cmdFd = ::open(cmdFifo.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
  }
  std::unique_ptr<CallStack> calls;
  auto syncCalls = [&]() {
    const std::string ip = net.address() ? net.address()->address.toString() : std::string();
    if (calls && calls->ip == ip) return;
    calls.reset();  // the address changed (or went away): the old sockets are no longer valid
    if (ip.empty()) return;
    auto fresh = std::make_unique<CallStack>();
    std::string err;
    if (fresh->init(ip, cfg, clock, autoAnswer, &err)) calls = std::move(fresh);
    else std::fprintf(stderr, "cannot start SIP: %s\n", err.c_str());
  };

  controller.start();
  const auto deadline = runSeconds > 0 ? clock.now() + std::chrono::seconds(runSeconds) : hal::Clock::TimePoint::max();
  report();

  while (!g_stop && clock.now() < deadline) {
    wifi.tick();
    net.tick();
    controller.tick();
    configManager.tick();
    report();
    syncCalls();
    if (calls) {
      calls->ua->tick();
      calls->mgr->tick();
    }

    auto wake = clock.now() + 1s;
    for (const auto& t : {wifi.nextWake(), net.nextWake(), controller.nextWake(), configManager.nextWake(),
                          calls ? calls->ua->nextWake() : std::nullopt, calls ? calls->mgr->nextWake() : std::nullopt}) {
      if (t && *t < wake) wake = *t;
    }
    const auto wait = std::clamp(std::chrono::duration_cast<std::chrono::milliseconds>(wake - clock.now()),
                                 0ms, 1000ms);
    pollfd fds[5] = {{transport->fd(), POLLIN, 0}, {watcher.fd(), POLLIN, 0}, {cmdFd, POLLIN, 0},
                     {calls ? calls->sipSock->fd() : -1, POLLIN, 0}, {calls ? calls->rtpSock->fd() : -1, POLLIN, 0}};
    poll(fds, 5, static_cast<int>(wait.count()));
    transport->dispatch();
    watcher.dispatch();
    if (calls) {
      calls->sipSock->dispatch();
      calls->rtpSock->dispatch();
    }
    if (cmdFd >= 0 && (fds[2].revents & POLLIN)) {
      char buf[256];
      const ssize_t n = ::read(cmdFd, buf, sizeof buf);
      if (n > 0) cmdBuffer.append(buf, static_cast<std::size_t>(n));
      for (auto nl = cmdBuffer.find('\n'); nl != std::string::npos; nl = cmdBuffer.find('\n')) {
        handleCommand(calls.get(), cmdBuffer.substr(0, nl));
        cmdBuffer.erase(0, nl + 1);
      }
    }
  }
  calls.reset();
  std::cout << "EXIT mac=" << mac->toString() << std::endl;
  return 0;
}
