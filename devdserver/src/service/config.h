/*
 * config.h — devdserver JSON 配置。
 *
 * 配置文件为 JSON 对象，顶层键是设备/系统名称（如 OpenWrt、CatRoute2）。
 * 启动时读取系统 hostname，与顶层键做不区分大小写的包含匹配
 * （多个命中时取最长的键），选中对应配置段。
 *
 * 示例（Linux 默认 /etc/devds_info.json）：
 * {
 *     "OpenWrt": {
 *         "txtver": "1.0",
 *         "register.types": "_ydevds._udp.local",
 *         "base.class": "route",
 *         "sub.class": "",
 *         "devices.attr": "",
 *         "services": {
 *             "web.port": "80"
 *         }
 *     }
 * }
 *
 * 字段用途：
 *   - register.types  发布的服务类型，缺省 _ydevds._udp.local；
 *   - txtver          发布 TXT "txtver=<值>"；缺失/空白/无效时默认 1.0；
 *   - base.class      TXT "base.class=<值>"，覆盖内置默认平台名
 *                     （linux/windows/macos/android）；
 *   - sub.class       TXT "sub.class=<值>"；
 *   - devices.attr    TXT "devices.attr=<值>"；
 *   - services        对象，逐项发布为 TXT "<key>=<value>"（如 web.port=80）；
 *   - mcast.list      组播网卡列表（逗号分隔），缺省使用所有可用接口；
 *   - ucast.list      只处理单播、不参与组播的网卡列表（逗号分隔）；
 *   - ka.times        组播保活间隔（秒），缺省 60；
 *   - mac.ifname      取哪个网卡的 MAC 作为设备 MAC，缺省自动选择。
 * 空字符串字段不发布。
 */

#ifndef DEVD_CONFIG_H
#define DEVD_CONFIG_H

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace devdserv {

/* services 中的一项，如 name="web.port"、value="80"。 */
struct ConfigService {
    std::string name;
    std::string value;
};

struct Profile {
    /* true 表示 hostname 在配置文件中匹配到了配置段。 */
    bool matched = false;
    /* 匹配到的顶层键（配置段名称）。 */
    std::string name;
    std::string txtver;
    /* 发布的服务类型；未配置时为空，由调用方回退到默认服务类型。 */
    std::string register_types;
    std::string base_class;
    std::string sub_class;
    std::string devices_attr;
    std::vector<ConfigService> services;
    /* mcast.list / ucast.list 解析后的网卡名列表。 */
    std::vector<std::string> mcast_list;
    std::vector<std::string> ucast_list;
    /* mac.ifname：取 MAC 的网卡名。 */
    std::string mac_ifname;
    /* ka.times 原始文本与解析后的保活秒数（0 表示未配置/无效）。 */
    std::string ka_times;
    uint32_t ka_seconds = 0;
    /* 解析过程中发现的可恢复问题（字段类型错误等），由调用方输出。 */
    std::vector<std::string> warnings;
};

/* 实际生效的配置（配置文件字段应用内置默认值之后）。 */
struct EffectiveConfig {
    /* 顶层键：命中的配置段名；未命中时用 hostname。 */
    std::string profile_name;
    std::string txtver;
    std::string register_types;
    std::string base_class;
    std::string sub_class;
    std::string devices_attr;
    std::vector<ConfigService> services;
    std::vector<std::string> mcast_list;
    std::vector<std::string> ucast_list;
    /* 实际生效的保活秒数文本。 */
    std::string ka_times;
    std::string mac_ifname;
};

/* 运行时配置快照路径：
 *   - Linux/macOS/Android：/tmp/devds_info.json；
 *   - Windows：系统临时目录下的 devds_info.json。 */
std::string default_effective_config_path();

/* 把实际生效配置写入 path（JSON，与配置文件同构，顶层键为配置段名）。
 * 失败时 error 返回英文原因描述。 */
bool write_effective_config(const EffectiveConfig &config,
                            const std::string &path, std::string &error);

enum class ConfigStatus {
    Ok,       /* 文件已解析（matched 表示是否命中配置段）。 */
    NotFound, /* 文件不存在或无法打开。 */
    Invalid,  /* 文件存在但 JSON 无效/结构错误。 */
};

/* 默认配置文件路径：
 *   - Linux：/etc/devds_info.json；
 *   - Windows/macOS/Android：可执行文件同目录下的 devds_info.json。 */
std::string default_config_path(const char *argv0);

/* 读取 path，用 hostname 匹配配置段并填充 profile。
 * 失败时 error 写入英文原因描述。 */
ConfigStatus load_profile(const std::string &path, const std::string &hostname,
                          Profile &profile, std::string &error);

/* 不区分大小写的“hostname 包含配置键”匹配，返回命中的最长键；
 * 未命中返回空串。用于单元测试与诊断。 */
std::string match_profile_key(const std::vector<std::string> &keys,
                              const std::string &hostname);

} // namespace devdserv

#endif /* DEVD_CONFIG_H */
