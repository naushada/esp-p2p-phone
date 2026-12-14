// ---------------------------------------------------------------------------
// File:        ports/linux/tools/phone_node.cpp
// Created:     2026-12-14
// Description: One emulated phone unit for the container rig: loads the Lua
//              config, joins the emulated Wi-Fi air over UDP multicast, runs
//              the real role election and prints one STATUS line on stdout
//              whenever the role, state, peers or address change.
//              usage: phone-node --mac <aa:bb:..> [--defaults dir] [--runtime dir]
//                     [--iface eth0] [--group 239.255.77.77] [--port 47077]
//                     [--dry-ip] [--run-seconds N]
// ---------------------------------------------------------------------------
#include <poll.h>
#include <signal.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

#include "../emulation/air_mux.h"
#include "../emulation/command_runner.h"
#include "../emulation/emulated_net_if.h"
#include "../emulation/emulated_wifi.h"
#include "../emulation/udp_multicast_air.h"
#include "../inotify_file_watcher.h"
#include "../posix_storage.h"
#include "../system_clock.h"
#include "config/config_manager.h"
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

}  // namespace

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  std::string macText, defaults = "/etc/phone", runtime = "/runtime/config", iface = "eth0";
  emulation::UdpAirOptions air;
  bool dryIp = false;
  int runSeconds = 0;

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

  controller.start();
  const auto deadline = runSeconds > 0 ? clock.now() + std::chrono::seconds(runSeconds) : hal::Clock::TimePoint::max();
  report();

  while (!g_stop && clock.now() < deadline) {
    wifi.tick();
    net.tick();
    controller.tick();
    configManager.tick();
    report();

    auto wake = clock.now() + 1s;
    for (const auto& t : {wifi.nextWake(), net.nextWake(), controller.nextWake(), configManager.nextWake()}) {
      if (t && *t < wake) wake = *t;
    }
    const auto wait = std::clamp(std::chrono::duration_cast<std::chrono::milliseconds>(wake - clock.now()),
                                 0ms, 1000ms);
    pollfd fds[2] = {{transport->fd(), POLLIN, 0}, {watcher.fd(), POLLIN, 0}};
    poll(fds, 2, static_cast<int>(wait.count()));
    transport->dispatch();
    watcher.dispatch();
  }
  std::cout << "EXIT mac=" << mac->toString() << std::endl;
  return 0;
}
