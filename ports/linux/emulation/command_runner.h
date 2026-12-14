// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/command_runner.h
// Created:     2026-12-14
// Description: Runs an external command given as an argument vector. The real
//              runner uses fork + execvp and never a shell, so no argument is
//              ever interpreted; tests substitute a recording fake.
// ---------------------------------------------------------------------------
#pragma once
#include <string>
#include <vector>

namespace phone::emulation {

class CommandRunner {
 public:
  virtual ~CommandRunner() = default;
  // True only when the command ran and exited with status 0.
  virtual bool run(const std::vector<std::string>& argv) = 0;
};

// fork + execvp + waitpid. The child's stdin/stdout/stderr are /dev/null.
class ExecCommandRunner final : public CommandRunner {
 public:
  bool run(const std::vector<std::string>& argv) override;
};

}  // namespace phone::emulation
