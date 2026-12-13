/*
 * mdns_platform.h — 平台网络抽象（Winsock2 / BSD socket）。
 */

#ifndef MDNS_PLATFORM_H
#define MDNS_PLATFORM_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mdns {

struct NetInterface {
    std::string name;          /* 系统接口名（Linux: eth0；Windows: AdapterName） */
    std::string friendly_name; /* Windows FriendlyName；其他平台为空 */
    std::string ipv4;          /* 接口 IPv4 地址（点分十进制） */
    std::string mac;           /* 接口 MAC（12 位小写十六进制），可能为空 */
};

/* 全局网络子系统初始化/反初始化；内部带引用计数，可重复调用。 */
bool net_init();
void net_shutdown();

/* 枚举可用的 IPv4 接口（非回环、已启用）。 */
std::vector<NetInterface> enumerate_ipv4_interfaces();

/* 单调毫秒时钟。 */
uint64_t now_ms();

/* 将 4 字节（IPv4）或 16 字节（IPv6）地址格式化为文本。失败返回空串。 */
std::string format_ip_address(const uint8_t *bytes, uint8_t len);

/* 将点分十进制 IPv4 文本解析为 4 字节。失败返回 false。 */
bool parse_ipv4_address(const std::string &text, uint8_t out[4]);

/* 本机主机名（不含 .local）。失败返回 "devdserver"。 */
std::string local_hostname();

/* 本机主接口的 MAC 地址（12 位小写十六进制，无分隔符）。
 * 获取失败返回 "000000000000"。 */
std::string local_mac_address();

/* 按接口名取 MAC 地址（12 位小写十六进制，无分隔符）。
 * Windows 同时匹配 AdapterName 与 FriendlyName；找不到返回空串。 */
std::string interface_mac_address(const std::string &ifname);

/* mDNS 通信 socket。
 *
 * 包含两条通道：
 *   - 主通道（open）：绑定 5353 并加入 224.0.0.251 组播组，用于规范的
 *     mDNS 查询/监听，接收主动广播和组播响应。
 *   - 探测通道（open_probe）：绑定系统分配的随机端口，专门发送带 QU
 *     （unicast-response）标志的组播查询，设备会把响应单播回该端口。
 *     用于绕开 Windows 防火墙对 5353 入站组播的限制，以及 5353 端口被
 *     其他软件（如 Chrome Cast）共享的场景。
 *
 * 两条通道可独立使用，任意一条打开成功即可工作。 */
class MulticastSocket {
public:
    MulticastSocket() = default;
    ~MulticastSocket();
    MulticastSocket(const MulticastSocket &) = delete;
    MulticastSocket &operator=(const MulticastSocket &) = delete;

    bool open(std::string &error);
    bool open_probe(std::string &error);
    void close();

    /* 配置组播接口过滤（应在 open/open_probe 前调用）：
     *   - multicast_ifnames 非空时，仅这些接口加入组播组并发送组播；
     *   - unicast_ifnames 中的接口不参与组播（只保留单播收发）。
     * 列表为空表示不限制。 */
    void set_interface_filter(
        const std::vector<std::string> &multicast_ifnames,
        const std::vector<std::string> &unicast_ifnames);

    bool has_main() const;
    bool has_probe() const;

    /* open 之后实际用于组播的接口（已应用 set_interface_filter 过滤）。 */
    const std::vector<NetInterface> &multicast_interfaces() const {
        return interfaces_;
    }

    /* 接收一个数据报。
     * 返回 >0 为字节数；0 为超时；-1 为错误（error 填错误描述）。
     * from_port 非空时写回源端口。 */
    int receive(uint8_t *buffer, size_t capacity, std::string &from_ip,
                int timeout_ms, std::string &error,
                uint16_t *from_port = nullptr);
    int receive_probe(uint8_t *buffer, size_t capacity, std::string &from_ip,
                      int timeout_ms, std::string &error,
                      uint16_t *from_port = nullptr);

    /* 向 224.0.0.251:5353 发送数据（逐个接口发送）。 */
    bool send(const uint8_t *data, size_t len, std::string &error);
    bool send_probe(const uint8_t *data, size_t len, std::string &error);

    /* 单播发送（使用主通道 socket，源端口为 5353）。 */
    bool send_unicast(const std::string &dest_ip, uint16_t dest_port,
                      const uint8_t *data, size_t len, std::string &error);

private:
    uintptr_t main_sock_ = static_cast<uintptr_t>(~0ULL);
    uintptr_t probe_sock_ = static_cast<uintptr_t>(~0ULL);
    std::vector<NetInterface> interfaces_;
    std::vector<std::string> multicast_filter_;
    std::vector<std::string> unicast_filter_;
};

} // namespace mdns

#endif /* MDNS_PLATFORM_H */
