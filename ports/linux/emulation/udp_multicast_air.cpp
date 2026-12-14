#include "udp_multicast_air.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>

#include "air_messages.h"

namespace phone::emulation {

namespace {
void fail(std::string* error, const char* what) {
  if (!error) return;
  std::string s = what;
  s += ": ";
  s += std::strerror(errno);
  *error = s;
}
}  // namespace

std::unique_ptr<UdpMulticastAir> UdpMulticastAir::create(const UdpAirOptions& options, std::string* error) {
  in_addr group{};
  if (inet_pton(AF_INET, options.group.c_str(), &group) != 1 || !IN_MULTICAST(ntohl(group.s_addr))) {
    if (error) {
      std::string s = "invalid multicast group address: ";
      s += options.group;
      *error = s;
    }
    return nullptr;
  }
  in_addr iface{};
  if (inet_pton(AF_INET, options.interfaceAddress.c_str(), &iface) != 1) {
    if (error) {
      std::string s = "invalid interface address: ";
      s += options.interfaceAddress;
      *error = s;
    }
    return nullptr;
  }

  const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    fail(error, "socket");
    return nullptr;
  }
  auto bad = [&](const char* what) -> std::unique_ptr<UdpMulticastAir> {
    const int saved = errno;
    fail(error, what);
    ::close(fd);
    errno = saved;
    return nullptr;
  };

  const int on = 1;
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) return bad("SO_REUSEADDR");
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof on) < 0) return bad("SO_REUSEPORT");

  sockaddr_in local{};
  local.sin_family = AF_INET;
  local.sin_addr.s_addr = htonl(INADDR_ANY);
  local.sin_port = htons(options.port);
  if (::bind(fd, reinterpret_cast<const sockaddr*>(&local), sizeof local) < 0) return bad("bind");

  ip_mreq membership{};
  membership.imr_multiaddr = group;
  membership.imr_interface = iface;
  if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof membership) < 0)
    return bad("IP_ADD_MEMBERSHIP");

  if (iface.s_addr != htonl(INADDR_ANY) && setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &iface, sizeof iface) < 0)
    return bad("IP_MULTICAST_IF");

  const unsigned char loop = 1;
  if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop) < 0) return bad("IP_MULTICAST_LOOP");
  const int ttl = options.ttl;
  if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl) < 0) return bad("IP_MULTICAST_TTL");

  return std::unique_ptr<UdpMulticastAir>(new UdpMulticastAir(fd, group.s_addr, options.port));
}

UdpMulticastAir::~UdpMulticastAir() {
  if (fd_ >= 0) ::close(fd_);
}

bool UdpMulticastAir::send(std::string_view datagram) {
  if (datagram.empty() || datagram.size() > kMaxDatagram) return false;
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = group_;
  to.sin_port = htons(port_);
  const ssize_t n = ::sendto(fd_, datagram.data(), datagram.size(), MSG_DONTWAIT,
                             reinterpret_cast<const sockaddr*>(&to), sizeof to);
  return n == static_cast<ssize_t>(datagram.size());
}

void UdpMulticastAir::dispatch() {
  std::array<char, 2048> buffer;
  for (;;) {
    const ssize_t n = ::recvfrom(fd_, buffer.data(), buffer.size(), MSG_DONTWAIT, nullptr, nullptr);
    if (n < 0) {
      if (errno == EINTR) continue;
      return;  // EAGAIN or a real error: nothing more to read now
    }
    if (n == 0 || static_cast<std::size_t>(n) > kMaxDatagram) continue;
    if (handler_) handler_(std::string_view(buffer.data(), static_cast<std::size_t>(n)));
  }
}

}  // namespace phone::emulation
