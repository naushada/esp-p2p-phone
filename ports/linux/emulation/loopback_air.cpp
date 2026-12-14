#include "loopback_air.h"

#include <algorithm>

namespace phone::emulation {

class LoopbackAirHub::Endpoint final : public AirTransport {
 public:
  explicit Endpoint(LoopbackAirHub& hub) : hub_(&hub) {}
  ~Endpoint() override {
    if (hub_) hub_->detach(this);
  }
  void setHandler(Handler handler) override { handler_ = std::move(handler); }
  bool send(std::string_view datagram) override {
    if (!hub_) return false;
    hub_->post(std::string(datagram));
    return true;
  }
  int fd() const override { return -1; }
  void dispatch() override {}  // the hub's pump() drives delivery

  void deliver(const std::string& datagram) {
    if (handler_) handler_(datagram);
  }
  void hubGone() { hub_ = nullptr; }

 private:
  LoopbackAirHub* hub_;
  Handler handler_;
};

LoopbackAirHub::~LoopbackAirHub() {
  for (Endpoint* e : endpoints_) e->hubGone();
}

std::unique_ptr<AirTransport> LoopbackAirHub::attach() {
  auto endpoint = std::make_unique<Endpoint>(*this);
  endpoints_.push_back(endpoint.get());
  return endpoint;
}

void LoopbackAirHub::detach(Endpoint* endpoint) {
  endpoints_.erase(std::remove(endpoints_.begin(), endpoints_.end(), endpoint), endpoints_.end());
}

void LoopbackAirHub::post(const std::string& datagram) {
  sent_.push_back(datagram);
  if (!cut_) queue_.push_back(datagram);
}

void LoopbackAirHub::pump() {
  while (!queue_.empty()) {
    const std::string datagram = std::move(queue_.front());
    queue_.pop_front();
    const auto snapshot = endpoints_;  // a handler may attach or destroy endpoints
    for (Endpoint* e : snapshot) {
      if (std::find(endpoints_.begin(), endpoints_.end(), e) != endpoints_.end()) e->deliver(datagram);
    }
  }
}

}  // namespace phone::emulation
