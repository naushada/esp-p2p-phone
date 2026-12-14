// phone-config-check <defaults-dir> [<runtime-dir>]
// Loads the same Lua config files the device would and prints what it finds.
// Exit status: 0 all files accepted, 1 some file rejected, 2 usage error.
#include <cstdio>
#include <filesystem>
#include <iostream>

#include "../posix_storage.h"
#include "../system_clock.h"
#include "config/config_loader.h"

int main(int argc, char** argv) {
  if (argc < 2 || argc > 3) {
    std::fprintf(stderr, "usage: %s <defaults-dir> [<runtime-dir>]\n", argv[0]);
    return 2;
  }
  namespace fs = std::filesystem;
  phone::config::ConfigPaths paths;
  paths.defaultsDir = fs::absolute(argv[1]).string();
  paths.runtimeDir = argc == 3 ? fs::absolute(argv[2]).string() : "/nonexistent-runtime-dir";

  phone::linux_port::SystemClock clock;
  phone::linux_port::PosixStorage storage("/", clock);
  const auto result = phone::config::ConfigLoader(storage, paths).load();

  for (const auto& file : result.accepted) std::cout << "accepted  " << file << "\n";
  for (const auto& error : result.errors) std::cout << "REJECTED  " << error.toString() << "\n";
  std::cout << "\nEffective configuration (psk hidden):\n" << phone::config::describe(result.config);
  return result.errors.empty() ? 0 : 1;
}
