// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_identity.h
// Created:     2026-12-14
// Description: Fake Identity for tests: a MAC address given by the test and the node id
//              derived from it.
// ---------------------------------------------------------------------------
#pragma once
#include "hal/identity.h"

namespace phone::hal {

class FakeIdentity final : public Identity {
 public:
  explicit FakeIdentity(MacAddress mac) : mac_(mac) {}
  MacAddress mac() const override { return mac_; }
  std::string nodeId() const override {
    std::string id = "node-";
    for (auto b : mac_.bytes) {
      static constexpr char kHex[] = "0123456789abcdef";
      id.push_back(kHex[b >> 4]);
      id.push_back(kHex[b & 0x0F]);
    }
    return id;
  }

 private:
  MacAddress mac_;
};

}  // namespace phone::hal
