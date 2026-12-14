// ---------------------------------------------------------------------------
// File:        core/call/conference_bridge.h
// Created:     2026-12-14
// Description: Interface for a leader-hosted conference (DESIGN 10): every
//              follower sends one stream to the leader, the leader sends back
//              the mix of all the others (N-1). v1 ships NullConferenceBridge
//              (refuses legs, so more than one follower cannot join a call)
//              and MixingConferenceBridge, a small tested N-1 mixer to build
//              on. Not wired into calls yet.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <cstddef>
#include <map>
#include <span>
#include <vector>

namespace phone::call {

using LegId = std::uint32_t;

class ConferenceBridge {
 public:
  virtual ~ConferenceBridge() = default;
  virtual bool addLeg(LegId id) = 0;   // false: refused (unsupported or full)
  virtual void removeLeg(LegId id) = 0;
  virtual std::size_t legCount() const = 0;
  // One 20 ms frame (equal length for all legs) received from a leg; replaces its previous frame.
  virtual void pushFrame(LegId id, std::span<const std::int16_t> frame) = 0;
  // The mix of every other leg for `id`, saturated to 16 bits. False for an unknown leg.
  virtual bool mixFor(LegId id, std::span<std::int16_t> out) const = 0;
};

class NullConferenceBridge final : public ConferenceBridge {
 public:
  bool addLeg(LegId) override { return false; }
  void removeLeg(LegId) override {}
  std::size_t legCount() const override { return 0; }
  void pushFrame(LegId, std::span<const std::int16_t>) override {}
  bool mixFor(LegId, std::span<std::int16_t>) const override { return false; }
};

class MixingConferenceBridge final : public ConferenceBridge {
 public:
  explicit MixingConferenceBridge(std::size_t maxLegs = 4) : maxLegs_(maxLegs) {}
  bool addLeg(LegId id) override;
  void removeLeg(LegId id) override { legs_.erase(id); }
  std::size_t legCount() const override { return legs_.size(); }
  void pushFrame(LegId id, std::span<const std::int16_t> frame) override;
  bool mixFor(LegId id, std::span<std::int16_t> out) const override;

 private:
  std::size_t maxLegs_;
  std::map<LegId, std::vector<std::int16_t>> legs_;
};

}  // namespace phone::call
