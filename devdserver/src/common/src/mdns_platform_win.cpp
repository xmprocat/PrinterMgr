/*
 * mdns_platform_win.cpp — Windows（Winsock2）平台实现。
 */

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601 /* Windows 7+，使用 GetTickCount64 / inet_ntop */
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

#include "mdns_platform.h"

#include <atomic>
#include <cstring>
#include <string>
#include <vector>

namespace mdns {

namespace {

constexpr uint16_t kMdnsPort = 5353;
constexpr const char *kMdnsGroup = "224.0.0.251";
constexpr uintptr_t kInvalidSocket = static_cast<uintptr_t>(~0ULL);

std::atomic<int> g_net_refs{0};

std::string wsa_error(int code) {
    return "WSA error " + std::to_string(code);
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

/* IP_ADAPTER_ADDRESSES::FriendlyName 为宽字符，转换为 UTF-8。 */
std::string wide_to_utf8(const wchar_t *text) {
    if (text == nullptr) {
        return std::string();
    }
    const int length = ::WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0,
                                             nullptr, nullptr);
    if (length <= 1) {
        return std::string();
    }
    std::string result(static_cast<size_t>(length), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text, -1, &result[0], length, nullptr,
                          nullptr);
    result.resize(static_cast<size_t>(length - 1));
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

/* 创建一个 UDP socket。
 * mdns_port=true：绑定 5353 并加入组播组（主接收通道）。
 * mdns_port=false：绑定系统随机端口（QU 探测通道）。 */
bool open_udp_socket(bool mdns_port, bool join_group,
                     std::vector<NetInterface> &interfaces,
                     uintptr_t &out_socket, std::string &error) {
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        error = "socket() failed: " + wsa_error(::WSAGetLastError());
        return false;
    }

    BOOL yes = TRUE;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char *>(&yes), sizeof(yes));

    int rcvbuf = 512 * 1024;
    ::setsockopt(s, SOL_SOCKET, SO_RCVBUF,
                 reinterpret_cast<const char *>(&rcvbuf), sizeof(rcvbuf));

    DWORD ttl = 255;
    ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL,
                 reinterpret_cast<const char *>(&ttl), sizeof(ttl));

    BOOL loop = TRUE;
    ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_LOOP,
                 reinterpret_cast<const char *>(&loop), sizeof(loop));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(mdns_port ? kMdnsPort : 0);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        error = std::string("bind(0.0.0.0:") +
                (mdns_port ? "5353" : "0") + ") failed: " +
                wsa_error(::WSAGetLastError());
        ::closesocket(s);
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
                             reinterpret_cast<const char *>(&mreq),
                             sizeof(mreq)) == 0) {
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
            ::closesocket(s);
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
    const SOCKET s = static_cast<SOCKET>(socket_value);

    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(s, &readfds);

    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    const int ready = ::select(0, &readfds, nullptr, nullptr, &tv);
    if (ready == 0) {
        return 0;
    }
    if (ready == SOCKET_ERROR) {
        const int code = ::WSAGetLastError();
        if (code == WSAEINTR) {
            return 0;
        }
        error = "select() failed: " + wsa_error(code);
        return -1;
    }

    sockaddr_in from{};
    int from_len = sizeof(from);
    const int received = ::recvfrom(
        s, reinterpret_cast<char *>(buffer), static_cast<int>(capacity), 0,
        reinterpret_cast<sockaddr *>(&from), &from_len);
    if (received == SOCKET_ERROR) {
        const int code = ::WSAGetLastError();
        if (code == WSAEINTR || code == WSAECONNRESET || code == WSAEMSGSIZE) {
            return 0;
        }
        error = "recvfrom() failed: " + wsa_error(code);
        return -1;
    }

    char ip[INET_ADDRSTRLEN] = {0};
    ::inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
    from_ip = ip;
    if (from_port != nullptr) {
        *from_port = ntohs(from.sin_port);
    }
    return received;
}

bool send_udp_unicast(uintptr_t socket_value, const std::string &dest_ip,
                      uint16_t dest_port, const uint8_t *data, size_t len,
                      std::string &error) {
    if (socket_value == kInvalidSocket) {
        error = "socket is not open";
        return false;
    }
    const SOCKET s = static_cast<SOCKET>(socket_value);

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(dest_port);
    if (::inet_pton(AF_INET, dest_ip.c_str(), &dest.sin_addr) != 1) {
        error = "invalid destination address: " + dest_ip;
        return false;
    }

    const int sent = ::sendto(s, reinterpret_cast<const char *>(data),
                              static_cast<int>(len), 0,
                              reinterpret_cast<sockaddr *>(&dest), sizeof(dest));
    if (sent != static_cast<int>(len)) {
        error = "unicast send failed: " + wsa_error(::WSAGetLastError());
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
    const SOCKET s = static_cast<SOCKET>(socket_value);

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(kMdnsPort);
    ::inet_pton(AF_INET, kMdnsGroup, &dest.sin_addr);

    auto send_one = [&]() -> bool {
        const int sent = ::sendto(s, reinterpret_cast<const char *>(data),
                                  static_cast<int>(len), 0,
                                  reinterpret_cast<sockaddr *>(&dest),
                                  sizeof(dest));
        return sent == static_cast<int>(len);
    };

    bool any_sent = false;
    int last_error = 0;
    if (interfaces.empty()) {
        if (!send_one()) {
            last_error = ::WSAGetLastError();
        } else {
            any_sent = true;
        }
    } else {
        for (const auto &iface : interfaces) {
            in_addr ifaddr{};
            ::inet_pton(AF_INET, iface.ipv4.c_str(), &ifaddr);
            ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF,
                         reinterpret_cast<const char *>(&ifaddr), sizeof(ifaddr));
            if (send_one()) {
                any_sent = true;
            } else {
                last_error = ::WSAGetLastError();
            }
        }
    }

    if (!any_sent) {
        error = "multicast send failed: " + wsa_error(last_error);
    }
    return any_sent;
}

} // namespace

bool net_init() {
    if (g_net_refs.fetch_add(1) != 0) {
        return true;
    }
    WSADATA wsa{};
    if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        g_net_refs.fetch_sub(1);
        return false;
    }
    return true;
}

void net_shutdown() {
    const int previous = g_net_refs.fetch_sub(1);
    if (previous == 1) {
        ::WSACleanup();
    }
}

uint64_t now_ms() {
    return static_cast<uint64_t>(::GetTickCount64());
}

std::vector<NetInterface> enumerate_ipv4_interfaces() {
    std::vector<NetInterface> result;

    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                        GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 0;
    DWORD rc = ::GetAdaptersAddresses(AF_INET, flags, nullptr, nullptr, &size);
    if (rc != ERROR_BUFFER_OVERFLOW || size == 0) {
        return result;
    }

    std::vector<uint8_t> buffer(size);
    auto *addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    rc = ::GetAdaptersAddresses(AF_INET, flags, nullptr, addresses, &size);
    if (rc != NO_ERROR) {
        return result;
    }

    for (auto *adapter = addresses; adapter != nullptr; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp) {
            continue;
        }
        if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
            continue;
        }
        for (auto *unicast = adapter->FirstUnicastAddress; unicast != nullptr;
             unicast = unicast->Next) {
            if (unicast->Address.lpSockaddr == nullptr ||
                unicast->Address.lpSockaddr->sa_family != AF_INET) {
                continue;
            }
            auto *sin = reinterpret_cast<sockaddr_in *>(unicast->Address.lpSockaddr);
            char ip[INET_ADDRSTRLEN] = {0};
            if (::inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip)) == nullptr) {
                continue;
            }
            if (ip[0] == '\0' || std::strncmp(ip, "127.", 4) == 0) {
                continue;
            }
            NetInterface iface;
            iface.name = adapter->AdapterName != nullptr ? adapter->AdapterName : "";
            iface.friendly_name = wide_to_utf8(adapter->FriendlyName);
            if (adapter->PhysicalAddressLength == 6) {
                iface.mac = format_mac_bytes(adapter->PhysicalAddress);
            }
            iface.ipv4 = ip;
            result.push_back(std::move(iface));
        }
    }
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
    /* GetComputerNameA 不依赖 WSAStartup，可在 responder 初始化前调用。 */
    char name[MAX_COMPUTERNAME_LENGTH + 1] = {0};
    DWORD size = static_cast<DWORD>(sizeof(name));
    if (!::GetComputerNameA(name, &size) || name[0] == '\0') {
        return "devdserver";
    }
    return std::string(name, size);
}

std::string local_mac_address() {
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                        GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 0;
    DWORD rc = ::GetAdaptersAddresses(AF_INET, flags, nullptr, nullptr, &size);
    if (rc != ERROR_BUFFER_OVERFLOW || size == 0) {
        return "000000000000";
    }

    std::vector<uint8_t> buffer(size);
    auto *addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    rc = ::GetAdaptersAddresses(AF_INET, flags, nullptr, addresses, &size);
    if (rc != NO_ERROR) {
        return "000000000000";
    }

    for (auto *adapter = addresses; adapter != nullptr; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp ||
            adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
            continue;
        }
        if (adapter->PhysicalAddressLength != 6) {
            continue;
        }
        bool has_ipv4 = false;
        for (auto *unicast = adapter->FirstUnicastAddress; unicast != nullptr;
             unicast = unicast->Next) {
            if (unicast->Address.lpSockaddr != nullptr &&
                unicast->Address.lpSockaddr->sa_family == AF_INET) {
                has_ipv4 = true;
                break;
            }
        }
        if (!has_ipv4) {
            continue;
        }
        return format_mac_bytes(adapter->PhysicalAddress);
    }
    return "000000000000";
}

std::string interface_mac_address(const std::string &ifname) {
    if (ifname.empty()) {
        return std::string();
    }

    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                        GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 0;
    DWORD rc = ::GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, nullptr, &size);
    if (rc != ERROR_BUFFER_OVERFLOW || size == 0) {
        return std::string();
    }

    std::vector<uint8_t> buffer(size);
    auto *addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    rc = ::GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, addresses, &size);
    if (rc != NO_ERROR) {
        return std::string();
    }

    for (auto *adapter = addresses; adapter != nullptr; adapter = adapter->Next) {
        if (adapter->PhysicalAddressLength != 6) {
            continue;
        }
        const std::string name =
            adapter->AdapterName != nullptr ? adapter->AdapterName : "";
        const std::string friendly = wide_to_utf8(adapter->FriendlyName);
        if (!iequals_ascii(name, ifname) && !iequals_ascii(friendly, ifname)) {
            continue;
        }
        return format_mac_bytes(adapter->PhysicalAddress);
    }
    return std::string();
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
        ::closesocket(static_cast<SOCKET>(main_sock_));
        main_sock_ = kInvalidSocket;
    }
    if (probe_sock_ != kInvalidSocket) {
        ::closesocket(static_cast<SOCKET>(probe_sock_));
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

#endif /* _WIN32 */
