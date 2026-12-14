// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_datagram.h
// Created:     2026-12-14
// Description: In-memory UDP for tests: a hub that routes datagrams between
//              sockets by (host, port), with a drop switch and a loss counter.
//              Delivery happens only in pump(), so tests control ordering.
// ---------------------------------------------------------------------------
#pragma once
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "hal/datagram_socket.h"

namespace phone::hal {

class FakeDatagramHub {
 public:
  FakeDatagramHub() = default;
  FakeDatagramHub(const FakeDatagramHub&) = delete;
  FakeDatagramHub& operator=(const FakeDatagramHub&) = delete;
  ~FakeDatagramHub();

  // A socket bound to host:port. It stays valid until the hub or the pointer is destroyed.
  std::unique_ptr<DatagramSocket> bind(const std::string& host, std::uint16_t port);

  void pump();                       // deliver everything queued, including replies queued meanwhile
  void setDropEvery(int n) { dropEvery_ = n; }   // drop every n-th datagram (0: none)
  void setCut(bool cut) { cut_ = cut; }
  std::size_t sent() const { return sent_; }
  std::size_t dropped() const { return dropped_; }

 private:
  class Socket;
  friend class Socket;
  struct Item {
    std::string toHost, fromHost;
    std::uint16_t toPort, fromPort;
    std::vector<std::uint8_t> data;
  };
  void post(Item item);
  void unbind(const std::string& host, std::uint16_t port);

  std::map<std::pair<std::string, std::uint16_t>, Socket*> sockets_;
  std::deque<Item> queue_;
  int dropEvery_{0};
  bool cut_{false};
  std::size_t sent_{0}, dropped_{0};
};

}  // namespace phone::hal
