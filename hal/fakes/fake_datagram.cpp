#include "hal/fakes/fake_datagram.h"

namespace phone::hal {

class FakeDatagramHub::Socket final : public DatagramSocket {
 public:
  Socket(FakeDatagramHub& hub, std::string host, std::uint16_t port) : hub_(&hub), host_(std::move(host)), port_(port) {}
  ~Socket() override {
    if (hub_) hub_->unbind(host_, port_);
  }
  bool sendTo(const std::string& host, std::uint16_t port, std::span<const std::uint8_t> data) override {
    if (!hub_) return false;
    hub_->post(Item{host, host_, port, port_, std::vector<std::uint8_t>(data.begin(), data.end())});
    return true;
  }
  void setHandler(Handler handler) override { handler_ = std::move(handler); }
  void deliver(const Item& item) {
    if (handler_) handler_(item.fromHost, item.fromPort, item.data);
  }
  void hubGone() { hub_ = nullptr; }

 private:
  FakeDatagramHub* hub_;
  std::string host_;
  std::uint16_t port_;
  Handler handler_;
};

FakeDatagramHub::~FakeDatagramHub() {
  for (auto& [key, socket] : sockets_) socket->hubGone();
}

std::unique_ptr<DatagramSocket> FakeDatagramHub::bind(const std::string& host, std::uint16_t port) {
  auto socket = std::make_unique<Socket>(*this, host, port);
  sockets_[{host, port}] = socket.get();
  return socket;
}

void FakeDatagramHub::unbind(const std::string& host, std::uint16_t port) { sockets_.erase({host, port}); }

void FakeDatagramHub::post(Item item) {
  ++sent_;
  if (cut_ || (dropEvery_ > 0 && sent_ % static_cast<std::size_t>(dropEvery_) == 0)) {
    ++dropped_;
    return;
  }
  queue_.push_back(std::move(item));
}

void FakeDatagramHub::pump() {
  while (!queue_.empty()) {
    Item item = std::move(queue_.front());
    queue_.pop_front();
    const auto it = sockets_.find({item.toHost, item.toPort});
    if (it != sockets_.end()) it->second->deliver(item);  // no listener: like UDP, it vanishes
  }
}

}  // namespace phone::hal
