/*
 * mdns_platform_posix.cpp — Linux / macOS / Android（BSD socket）平台实现。
 */

#if !defined(_WIN32)

#include "mdns_platform.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

#if defined(__linux__)
#include <netpacket/packet.h>
#elif defined(__APPLE__)
#include <net/if_dl.h>
#endif

namespace mdns {

namespace {

constexpr uint16_t kMdnsPort = 5353;
constexpr const char *kMdnsGroup = "224.0.0.251";
constexpr uintptr_t kInvalidSocket = static_cast<uintptr_t>(-1);

std::string posix_error(const char *what) {
    return std::string(what) + ": " + std::strerror(errno);
}

std::string format_mac_bytes(const uint8_t *bytes) {
    static const char kHex[] = "0123456789abcdef";
    std::string result;
    result.reserve(12);
    for (int i = 0; i < 6; ++i) {
        result.push_back(kHex[bytes[i] >> 4]);
        result.push_back(kHex[bytes[i] & 0x0F]);
    }
    return result;
}

char lower_ascii(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

bool iequals_ascii(const std::string &a, const std::string &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (lower_ascii(a[i]) != lower_ascii(b[i])) {
            return false;
        }
    }
    return true;
}

bool ifname_matches(const NetInterface &iface, const std::string &name) {
    return iequals_ascii(iface.name, name) ||
           (!iface.friendly_name.empty() &&
            iequals_ascii(iface.friendly_name, name));
}

bool matches_any_ifname(const NetInterface &iface,
                        const std::vector<std::string> &names) {
    for (const std::string &name : names) {
        if (ifname_matches(iface, name)) {
            return true;
        }
    }
    return false;
}

/* 组播接口过滤：
 *   - multicast_ifnames 非空时只保留其中的接口；
 *   - unicast_ifnames 中的接口始终排除（不参与组播）。 */
std::vector<NetInterface> filter_multicast_interfaces(
    const std::vector<NetInterface> &interfaces,
    const std::vector<std::string> &multicast_ifnames,
    const std::vector<std::string> &unicast_ifnames) {
    std::vector<NetInterface> result;
    for (const NetInterface &iface : interfaces) {
        if (!unicast_ifnames.empty() &&
            matches_any_ifname(iface, unicast_ifnames)) {
            continue;
        }
        if (!multicast_ifnames.empty() &&
            !matches_any_ifname(iface, multicast_ifnames)) {
            continue;
        }
        result.push_back(iface);
    }
    return result;
}

bool mac_from_ifaddr(const ifaddrs *p, std::string &mac) {
    if (p->ifa_addr == nullptr) {
        return false;
    }
#if defined(__linux__)
    if (p->ifa_addr->sa_family != AF_PACKET) {
        return false;
    }
    const auto *sll = reinterpret_cast<const sockaddr_ll *>(p->ifa_addr);
    if (sll->sll_halen != 6) {
        return false;
    }
    mac = format_mac_bytes(sll->sll_addr);
    return true;
#elif defined(__APPLE__)
    if (p->ifa_addr->sa_family != AF_LINK) {
        return false;
    }
    const auto *sdl = reinterpret_cast<const sockaddr_dl *>(p->ifa_addr);
    if (sdl->sdl_alen != 6) {
        return false;
    }
    mac = format_mac_bytes(reinterpret_cast<const uint8_t *>(LLADDR(sdl)));
    return true;
#else
    (void)p;
    (void)mac;
    return false;
#endif
}

bool mac_for_interface_name(ifaddrs *interfaces, const std::string &name,
                            std::string &mac) {
    for (ifaddrs *p = interfaces; p != nullptr; p = p->ifa_next) {
        if (p->ifa_name == nullptr || name != p->ifa_name) {
            continue;
        }
        if (mac_from_ifaddr(p, mac)) {
            return true;
        }
    }
    return false;
}

/* 创建一个 UDP socket。
 * mdns_port=true：绑定 5353 并加入组播组（主接收通道）。
 * mdns_port=false：绑定系统随机端口（QU 探测通道）。 */
bool open_udp_socket(bool mdns_port, bool join_group,
                     std::vector<NetInterface> &interfaces,
                     uintptr_t &out_socket, std::string &error) {
    const int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
        error = posix_error("socket()");
        return false;
    }

    int yes = 1;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    int rcvbuf = 512 * 1024;
    ::setsockopt(s, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    unsigned char ttl = 255;
    ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));

    unsigned char loop = 1;
    ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(mdns_port ? kMdnsPort : 0);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        error = posix_error(mdns_port ? "bind(0.0.0.0:5353)" : "bind(0.0.0.0:0)");
        ::close(s);
        return false;
    }

    if (join_group) {
        int joined = 0;
        auto join_one = [&s, &joined](const std::string &iface_ip) {
            ip_mreq mreq{};
            ::inet_pton(AF_INET, kMdnsGroup, &mreq.imr_multiaddr);
            if (iface_ip.empty()) {
                mreq.imr_interface.s_addr = htonl(INADDR_ANY);
            } else {
                ::inet_pton(AF_INET, iface_ip.c_str(), &mreq.imr_interface);
            }
            if (::setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                             &mreq, sizeof(mreq)) == 0) {
                ++joined;
            }
        };

        if (interfaces.empty()) {
            join_one(std::string());
        } else {
            for (const auto &iface : interfaces) {
                join_one(iface.ipv4);
            }
        }

        if (joined == 0) {
            error = "failed to join multicast group 224.0.0.251 "
                    "(no usable network interface?)";
            ::close(s);
            return false;
        }
    }

    out_socket = static_cast<uintptr_t>(s);
    return true;
}

int receive_udp(uintptr_t socket_value, uint8_t *buffer, size_t capacity,
                std::string &from_ip, int timeout_ms, std::string &error,
                uint16_t *from_port) {
    if (socket_value == kInvalidSocket) {
        error = "socket is not open";
        return -1;
    }
    const int s = static_cast<int>(socket_value);

    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(s, &readfds);

    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    const int ready = ::select(s + 1, &readfds, nullptr, nullptr, &tv);
    if (ready == 0) {
        return 0;
    }
    if (ready < 0) {
        if (errno == EINTR) {
            return 0;
        }
        error = posix_error("select()");
        return -1;
    }

    sockaddr_in from{};
    socklen_t from_len = sizeof(from);
    const ssize_t received = ::recvfrom(
        s, buffer, capacity, 0, reinterpret_cast<sockaddr *>(&from), &from_len);
    if (received < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK ||
            errno == ECONNREFUSED) {
            return 0;
        }
        error = posix_error("recvfrom()");
        return -1;
    }

    char ip[INET_ADDRSTRLEN] = {0};
    ::inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
    from_ip = ip;
    if (from_port != nullptr) {
        *from_port = ntohs(from.sin_port);
    }
    return static_cast<int>(received);
}

bool send_udp_unicast(uintptr_t socket_value, const std::string &dest_ip,
                      uint16_t dest_port, const uint8_t *data, size_t len,
                      std::string &error) {
    if (socket_value == kInvalidSocket) {
        error = "socket is not open";
        return false;
    }
    const int s = static_cast<int>(socket_value);

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(dest_port);
    if (::inet_pton(AF_INET, dest_ip.c_str(), &dest.sin_addr) != 1) {
        error = "invalid destination address: " + dest_ip;
        return false;
    }

    const ssize_t sent = ::sendto(s, data, len, 0,
                                  reinterpret_cast<sockaddr *>(&dest),
                                  sizeof(dest));
    if (sent != static_cast<ssize_t>(len)) {
        error = posix_error("sendto(unicast)");
        return false;
    }
    return true;
}

bool send_udp(uintptr_t socket_value,
              const std::vector<NetInterface> &interfaces,
              const uint8_t *data, size_t len, std::string &error) {
    if (socket_value == kInvalidSocket) {
        error = "socket is not open";
        return false;
    }
    const int s = static_cast<int>(socket_value);

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(kMdnsPort);
    ::inet_pton(AF_INET, kMdnsGroup, &dest.sin_addr);

    auto send_one = [&]() -> bool {
        const ssize_t sent = ::sendto(s, data, len, 0,
                                      reinterpret_cast<sockaddr *>(&dest),
                                      sizeof(dest));
        return sent == static_cast<ssize_t>(len);
    };

    bool any_sent = false;
    std::string last_error;
    if (interfaces.empty()) {
        if (send_one()) {
            any_sent = true;
        } else {
            last_error = posix_error("sendto()");
        }
    } else {
        for (const auto &iface : interfaces) {
            in_addr ifaddr{};
            ::inet_pton(AF_INET, iface.ipv4.c_str(), &ifaddr);
            ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &ifaddr, sizeof(ifaddr));
            if (send_one()) {
                any_sent = true;
            } else {
                last_error = posix_error("sendto()");
            }
        }
    }

    if (!any_sent) {
        error = last_error.empty() ? "multicast send failed" : last_error;
    }
    return any_sent;
}

} // namespace

bool net_init() {
    return true;
}

void net_shutdown() {}

uint64_t now_ms() {
    timespec ts{};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

std::vector<NetInterface> enumerate_ipv4_interfaces() {
    std::vector<NetInterface> result;

    ifaddrs *interfaces = nullptr;
    if (::getifaddrs(&interfaces) != 0) {
        return result;
    }

    for (ifaddrs *p = interfaces; p != nullptr; p = p->ifa_next) {
        if (p->ifa_addr == nullptr || p->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if ((p->ifa_flags & IFF_UP) == 0) {
            continue;
        }
        if (p->ifa_flags & IFF_LOOPBACK) {
            continue;
        }
        if ((p->ifa_flags & IFF_MULTICAST) == 0) {
            continue;
        }
        const auto *sin = reinterpret_cast<const sockaddr_in *>(p->ifa_addr);
        char ip[INET_ADDRSTRLEN] = {0};
        if (::inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip)) == nullptr) {
            continue;
        }
        if (ip[0] == '\0' || std::strncmp(ip, "127.", 4) == 0) {
            continue;
        }
        NetInterface iface;
        iface.name = p->ifa_name != nullptr ? p->ifa_name : "";
        iface.ipv4 = ip;
        result.push_back(std::move(iface));
    }

    for (NetInterface &iface : result) {
        mac_for_interface_name(interfaces, iface.name, iface.mac);
    }

    ::freeifaddrs(interfaces);
    return result;
}

std::string format_ip_address(const uint8_t *bytes, uint8_t len) {
    char text[INET6_ADDRSTRLEN] = {0};
    if (len == 4) {
        if (::inet_ntop(AF_INET, bytes, text, sizeof(text)) == nullptr) {
            return {};
        }
    } else if (len == 16) {
        if (::inet_ntop(AF_INET6, bytes, text, sizeof(text)) == nullptr) {
            return {};
        }
    } else {
        return {};
    }
    return text;
}

bool parse_ipv4_address(const std::string &text, uint8_t out[4]) {
    in_addr addr{};
    if (::inet_pton(AF_INET, text.c_str(), &addr) != 1) {
        return false;
    }
    std::memcpy(out, &addr, 4);
    return true;
}

std::string local_hostname() {
    char name[256] = {0};
    if (::gethostname(name, sizeof(name)) != 0 || name[0] == '\0') {
        return "devdserver";
    }
    return name;
}

std::string local_mac_address() {
    ifaddrs *interfaces = nullptr;
    if (::getifaddrs(&interfaces) != 0) {
        return "000000000000";
    }

    std::vector<std::string> candidates;
    for (ifaddrs *p = interfaces; p != nullptr; p = p->ifa_next) {
        if (p->ifa_addr == nullptr || p->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if ((p->ifa_flags & IFF_LOOPBACK) != 0 ||
            (p->ifa_flags & IFF_UP) == 0) {
            continue;
        }
        candidates.emplace_back(p->ifa_name);
    }
    const std::string preferred =
        candidates.empty() ? std::string() : candidates.front();

    std::string result = "000000000000";
    for (ifaddrs *p = interfaces; p != nullptr; p = p->ifa_next) {
        if (p->ifa_addr == nullptr || (p->ifa_flags & IFF_LOOPBACK) != 0) {
            continue;
        }
        std::string mac;
        if (!mac_from_ifaddr(p, mac)) {
            continue;
        }
        if (!candidates.empty() &&
            std::find(candidates.begin(), candidates.end(), p->ifa_name) ==
                candidates.end()) {
            continue;
        }
        if (candidates.empty() || p->ifa_name == preferred) {
            result = mac;
            break;
        }
        if (result == "000000000000") {
            result = mac;
        }
    }

    ::freeifaddrs(interfaces);
    return result;
}

std::string interface_mac_address(const std::string &ifname) {
    if (ifname.empty()) {
        return std::string();
    }

    ifaddrs *interfaces = nullptr;
    if (::getifaddrs(&interfaces) != 0) {
        return std::string();
    }

    std::string mac;
    mac_for_interface_name(interfaces, ifname, mac);
    ::freeifaddrs(interfaces);
    return mac;
}

MulticastSocket::~MulticastSocket() {
    close();
}

bool MulticastSocket::open(std::string &error) {
    if (interfaces_.empty()) {
        interfaces_ = enumerate_ipv4_interfaces();
    }
    interfaces_ = filter_multicast_interfaces(
        interfaces_, multicast_filter_, unicast_filter_);
    if (interfaces_.empty() &&
        (!multicast_filter_.empty() || !unicast_filter_.empty())) {
        error = "no multicast interface matches mcast.list/ucast.list";
        return false;
    }

    uintptr_t socket_value = kInvalidSocket;
    if (!open_udp_socket(true, true, interfaces_, socket_value, error)) {
        return false;
    }
    main_sock_ = socket_value;
    return true;
}

bool MulticastSocket::open_probe(std::string &error) {
    if (interfaces_.empty()) {
        interfaces_ = enumerate_ipv4_interfaces();
    }
    if (!multicast_filter_.empty() || !unicast_filter_.empty()) {
        interfaces_ = filter_multicast_interfaces(
            interfaces_, multicast_filter_, unicast_filter_);
        if (interfaces_.empty()) {
            error = "no interface matches mcast.list/ucast.list";
            return false;
        }
    }

    uintptr_t socket_value = kInvalidSocket;
    if (!open_udp_socket(false, false, interfaces_, socket_value, error)) {
        return false;
    }
    probe_sock_ = socket_value;
    return true;
}

void MulticastSocket::set_interface_filter(
    const std::vector<std::string> &multicast_ifnames,
    const std::vector<std::string> &unicast_ifnames) {
    multicast_filter_ = multicast_ifnames;
    unicast_filter_ = unicast_ifnames;
}

void MulticastSocket::close() {
    if (main_sock_ != kInvalidSocket) {
        ::close(static_cast<int>(main_sock_));
        main_sock_ = kInvalidSocket;
    }
    if (probe_sock_ != kInvalidSocket) {
        ::close(static_cast<int>(probe_sock_));
        probe_sock_ = kInvalidSocket;
    }
    interfaces_.clear();
}

bool MulticastSocket::has_main() const {
    return main_sock_ != kInvalidSocket;
}

bool MulticastSocket::has_probe() const {
    return probe_sock_ != kInvalidSocket;
}

int MulticastSocket::receive(uint8_t *buffer, size_t capacity,
                             std::string &from_ip, int timeout_ms,
                             std::string &error, uint16_t *from_port) {
    return receive_udp(main_sock_, buffer, capacity, from_ip, timeout_ms,
                       error, from_port);
}

int MulticastSocket::receive_probe(uint8_t *buffer, size_t capacity,
                                   std::string &from_ip, int timeout_ms,
                                   std::string &error, uint16_t *from_port) {
    return receive_udp(probe_sock_, buffer, capacity, from_ip, timeout_ms,
                       error, from_port);
}

bool MulticastSocket::send(const uint8_t *data, size_t len, std::string &error) {
    return send_udp(main_sock_, interfaces_, data, len, error);
}

bool MulticastSocket::send_probe(const uint8_t *data, size_t len, std::string &error) {
    return send_udp(probe_sock_, interfaces_, data, len, error);
}

bool MulticastSocket::send_unicast(const std::string &dest_ip,
                                   uint16_t dest_port, const uint8_t *data,
                                   size_t len, std::string &error) {
    return send_udp_unicast(main_sock_, dest_ip, dest_port, data, len, error);
}

} // namespace mdns

#endif /* !_WIN32 */
