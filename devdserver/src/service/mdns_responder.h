/*
 * mdns_responder.h — mDNS / DNS-SD 服务发布（responder）库。
 *
 * 发布 PTR / SRV / TXT / A 记录，响应局域网内的 mDNS 查询，
 * 周期发送 announcement，退出时发送 Goodbye（TTL=0）。
 *
 * 协议行为参考 Apple mDNSResponder（Apache License 2.0）与 RFC 6762/6763。
 * 平台支持：Windows（Winsock2）/ Linux / macOS / Android。
 *
 * 线程模型：
 *   - mdns_responder_start() 后库内部创建一个接收线程，监听 224.0.0.251:5353，
 *     处理查询并按时发送 announcement；日志回调在该线程中执行。
 *   - mdns_responder_stop() 会等待线程退出并发送 Goodbye。
 */

#ifndef MDNS_RESPONDER_H
#define MDNS_RESPONDER_H

#include <stddef.h>
#include <stdint.h>

#include "devd_export.h"
#include "devd_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mdns_responder mdns_responder_t;

/* 日志回调（在 responder 线程中调用），message 为 UTF-8 文本。 */
typedef void (*mdns_responder_log_callback)(devd_log_level_t level,
                                            const char *message,
                                            void *userdata);

typedef struct mdns_responder_options {
    /* 主机名（例如 "myhost" 或 "myhost.local"）；NULL 表示使用 gethostname()。
     * 若不含 ".local" 后缀会自动追加。 */
    const char *hostname;
    /* 指定发布的 IPv4 地址（点分十进制）；NULL 表示发布所有非回环接口地址。 */
    const char *address;
    /* 周期 announcement 间隔（毫秒），0 表示默认 60000ms。 */
    uint32_t announce_interval_ms;
    /* 记录 TTL（秒），0 表示默认 4500 秒。 */
    uint32_t ttl_seconds;
    /* 组播接口名列表（mcast.list）；NULL/0 表示使用所有可用接口。 */
    const char *const *multicast_ifnames;
    size_t multicast_ifname_count;
    /* 只处理单播、不参与组播的接口名列表（ucast.list）。 */
    const char *const *unicast_ifnames;
    size_t unicast_ifname_count;
    /* 可选日志回调；设置后打印查询/响应等事件。 */
    mdns_responder_log_callback log_callback;
    void *log_userdata;
} mdns_responder_options_t;

typedef struct mdns_service_desc {
    /* 服务实例名，如 "1002736@myhost_aabbccddeeff"（不要包含服务类型后缀）。 */
    const char *instance;
    /* 服务类型，如 "_airplay._tcp.local"。 */
    const char *service_type;
    /* SRV 端口。 */
    uint16_t port;
    /* TXT 条目数组，每条为 "key=value"。 */
    const char *const *txt;
    size_t txt_count;
} mdns_service_desc_t;

/* 创建/销毁 responder。mdns_create 返回 NULL 表示初始化失败。 */
DEVD_API mdns_responder_t *mdns_responder_create(
    const mdns_responder_options_t *options);
DEVD_API void mdns_responder_destroy(mdns_responder_t *responder);

/* 添加要发布的服务（必须在 start 前调用，最多 8 个）。返回 0 成功。 */
DEVD_API int mdns_responder_add_service(mdns_responder_t *responder,
                                        const mdns_service_desc_t *desc);

/* 启动 responder（绑定 5353、加入组播组、开始 announcement）。
 * 返回 0 成功；-1 失败（错误信息见 mdns_responder_last_error）。 */
DEVD_API int mdns_responder_start(mdns_responder_t *responder);

/* 停止 responder：等待线程退出，发送两次 Goodbye 后关闭 socket。 */
DEVD_API void mdns_responder_stop(mdns_responder_t *responder);

/* 立即重新发送一轮 announcement（异步）。 */
DEVD_API int mdns_responder_refresh(mdns_responder_t *responder);

DEVD_API const char *mdns_responder_last_error(mdns_responder_t *responder);

/* 实际使用的主机名（含 .local）。 */
DEVD_API const char *mdns_responder_hostname(const mdns_responder_t *responder);
/* 发布的 IPv4 地址数量/第 index 个地址文本。 */
DEVD_API size_t mdns_responder_address_count(
    const mdns_responder_t *responder);
DEVD_API const char *mdns_responder_address_at(
    const mdns_responder_t *responder, size_t index);

#ifdef __cplusplus
}
#endif

#endif /* MDNS_RESPONDER_H */
