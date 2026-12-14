#include "air_mux.h"

namespace phone::emulation {

AirMux::AirMux(AirTransport& transport) : transport_(transport) {
  transport_.setHandler([this](std::string_view datagram) {
    const auto message = decode(datagram);
    if (!message) {
      ++malformed_;
      return;
    }
    const auto snapshot = listeners_;  // a listener may subscribe another
    for (const auto& listener : snapshot) listener(*message);
  });
}

AirMux::~AirMux() { transport_.setHandler(nullptr); }

void AirMux::subscribe(Listener listener) { listeners_.push_back(std::move(listener)); }

bool AirMux::send(const Message& message) { return transport_.send(encode(message)); }

}  // namespace phone::emulation
