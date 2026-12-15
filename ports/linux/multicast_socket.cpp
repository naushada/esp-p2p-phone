#include "multicast_socket.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>

// lwIP (ESP-IDF) has no SOCK_NONBLOCK/SOCK_CLOEXEC: the flag is set with fcntl() below instead.
#ifndef SOCK_NONBLOCK
#define SOCK_NONBLOCK 0
#endif
#ifndef SOCK_CLOEXEC
#define SOCK_CLOEXEC 0
#endif

#include <array>
#include <cerrno>
#include <cstring>

namespace phone::linux_port {

namespace {
void note(std::string* error, const char* what) {
  if (!error) return;
  std::string s = what;
  s.append(": ");
  s.append(std::strerror(errno));
  *error = s;
}
}  // namespace

std::unique_ptr<MulticastSocket> MulticastSocket::create(const std::string& group, std::uint16_t port,
                                                         const std::string& localAddress, std::string* error) {
  in_addr g{};
  in_addr local{};
  if (inet_pton(AF_INET, group.c_str(), &g) != 1 || !IN_MULTICAST(ntohl(g.s_addr)) ||
      inet_pton(AF_INET, localAddress.c_str(), &local) != 1) {
    if (error) *error = "bad multicast group or local address";
    return nullptr;
  }
  const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    note(error, "socket");
    return nullptr;
  }
  ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  auto bad = [&](const char* what) -> std::unique_ptr<MulticastSocket> {
    const int saved = errno;
    note(error, what);
    ::close(fd);
    errno = saved;
    return nullptr;
  };
  const int on = 1;
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) return bad("SO_REUSEADDR");
// lwIP (ESP-IDF) defines SO_REUSEPORT but does not implement it: the call fails with ENOPROTOOPT.
// SO_REUSEADDR above (CONFIG_LWIP_SO_REUSE) is what lets several sockets share the mDNS port there.
#if defined(SO_REUSEPORT) && !defined(ESP_PLATFORM)
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof on) < 0) return bad("SO_REUSEPORT");
#endif
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);
  if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) < 0) return bad("bind");
  ip_mreq m{};
  m.imr_multiaddr = g;
  m.imr_interface = local;
  if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m) < 0) return bad("IP_ADD_MEMBERSHIP");
  if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &local, sizeof local) < 0) return bad("IP_MULTICAST_IF");
  const unsigned char loop = 0;
  if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop) < 0) return bad("IP_MULTICAST_LOOP");
  const int ttl = 255;  // mDNS is link-local; receivers check nothing here but 255 is the convention
  if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl) < 0) return bad("IP_MULTICAST_TTL");
  return std::unique_ptr<MulticastSocket>(new MulticastSocket(fd));
}

MulticastSocket::~MulticastSocket() {
  if (fd_ >= 0) ::close(fd_);
}

bool MulticastSocket::sendTo(const std::string& host, std::uint16_t port, std::span<const std::uint8_t> data) {
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(port);
  if (inet_pton(AF_INET, host.c_str(), &to.sin_addr) != 1) return false;
  const ssize_t n = ::sendto(fd_, data.data(), data.size(), MSG_DONTWAIT, reinterpret_cast<const sockaddr*>(&to), sizeof to);
  return n == static_cast<ssize_t>(data.size());
}

void MulticastSocket::dispatch() {
  std::array<std::uint8_t, 2048> buf;
  for (;;) {
    sockaddr_in from{};
    socklen_t len = sizeof from;
    const ssize_t n = ::recvfrom(fd_, buf.data(), buf.size(), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &len);
    if (n < 0) {
      if (errno == EINTR) continue;
      return;
    }
    if (n == 0 || !handler_) continue;
    char text[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &from.sin_addr, text, sizeof text);
    handler_(text, ntohs(from.sin_port), std::span<const std::uint8_t>(buf.data(), static_cast<std::size_t>(n)));
  }
}

}  // namespace phone::linux_port
