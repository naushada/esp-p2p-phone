// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/loopback_air.h
// Created:     2026-12-14
// Description: In-memory air for tests: a hub that connects any number of
//              AirTransport endpoints. send() queues a copy for every endpoint
//              (including the sender); pump() delivers until the queue is empty,
//              so tests control ordering and nothing runs re-entrantly.
// ---------------------------------------------------------------------------
#pragma once
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "air_transport.h"

namespace phone::emulation {

class LoopbackAirHub {
 public:
  LoopbackAirHub() = default;
  ~LoopbackAirHub();
  LoopbackAirHub(const LoopbackAirHub&) = delete;
  LoopbackAirHub& operator=(const LoopbackAirHub&) = delete;

  // The endpoint stays valid until the hub is destroyed or the returned pointer is.
  std::unique_ptr<AirTransport> attach();

  // Deliver queued datagrams (and any queued by handlers meanwhile) until none remain.
  void pump();
  std::size_t pending() const { return queue_.size(); }
  // Every datagram ever sent, in order, for tests that inspect the traffic.
  const std::vector<std::string>& sent() const { return sent_; }
  // Drop all datagrams sent while the hub is "cut" (a unit moved out of range).
  void setCut(bool cut) { cut_ = cut; }

 private:
  class Endpoint;
  friend class Endpoint;
  void post(const std::string& datagram);
  void detach(Endpoint* endpoint);

  std::vector<Endpoint*> endpoints_;
  std::deque<std::string> queue_;
  std::vector<std::string> sent_;
  bool cut_{false};
};

}  // namespace phone::emulation
