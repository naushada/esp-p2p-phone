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
