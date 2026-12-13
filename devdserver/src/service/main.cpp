/*
 * devdserver/main.cpp — mDNS 设备发布服务。
 *
 * 在局域网中发布自定义 mDNS/DNS-SD 服务（默认 _ydevds._udp.local），
 * 响应发现端的查询，并周期发送 announcement；退出时发送 Goodbye。
 *
 * 日志：
 *   - 默认输出到 syslog（Linux/macOS；Windows/Android 默认 stdout）；
 *   - --stdout 指定输出到 stdout；
 *   - --log-level error|warn|info|debug 指定日志等级，默认 info。
 *
 * 配置：
 *   - 默认读取 /etc/devds_info.json（Linux）；其他平台默认可执行文件
 *     同目录下的 devds_info.json；--config 可指定路径；
 *   - 配置文件顶层键（如 OpenWrt、CatRoute2）与系统 hostname 匹配，
 *     选中对应配置段；未匹配时使用内置默认值。
 *
 * 用法示例：
 *   devdserver
 *   devdserver --address 192.0.2.10
 *   devdserver --config ./devds_info.json --stdout --log-level debug
 */

#include "config.h"
#include "devd_log.h"
#include "mdns_platform.h"
#include "mdns_responder.h"
#include "version.h"

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <csignal>
#endif

#if !defined(_WIN32) && !defined(__ANDROID__)
#define DEVD_USE_SYSLOG 1
#include <syslog.h>
#else
#define DEVD_USE_SYSLOG 0
#endif

namespace {

std::atomic<bool> g_running{true};
std::atomic<devd_log_level_t> g_log_level{DEVD_LOG_INFO};
bool g_log_to_syslog = false;

constexpr uint16_t kServicePort = 7000;
constexpr int kAnnounceIntervalSeconds = 60;
constexpr const char kServiceType[] = "_ydevds._udp.local";
constexpr const char kDefaultTxtver[] = "1.0";

#if defined(_WIN32)
BOOL WINAPI console_ctrl_handler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT ||
        type == CTRL_CLOSE_EVENT) {
        g_running.store(false);
        return TRUE;
    }
    return FALSE;
}
#else
void signal_handler(int) {
    g_running.store(false);
}
#endif

const char *level_name(devd_log_level_t level) {
    switch (level) {
    case DEVD_LOG_ERROR:
        return "ERROR";
    case DEVD_LOG_WARN:
        return "WARN";
    case DEVD_LOG_INFO:
        return "INFO";
    case DEVD_LOG_DEBUG:
        return "DEBUG";
    }
    return "LOG";
}

void log_write(devd_log_level_t level, const char *format, ...) {
    if (level > g_log_level.load(std::memory_order_relaxed)) {
        return;
    }

    char message[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);

#if DEVD_USE_SYSLOG
    if (g_log_to_syslog) {
        int priority = LOG_INFO;
        switch (level) {
        case DEVD_LOG_ERROR:
            priority = LOG_ERR;
            break;
        case DEVD_LOG_WARN:
            priority = LOG_WARNING;
            break;
        case DEVD_LOG_INFO:
            priority = LOG_INFO;
            break;
        case DEVD_LOG_DEBUG:
            priority = LOG_DEBUG;
            break;
        }
        ::syslog(priority, "%s", message);
        return;
    }
#endif

    std::printf("[devdserver][%s] %s\n", level_name(level), message);
    std::fflush(stdout);
}

bool parse_log_level(const std::string &text, devd_log_level_t &level) {
    std::string lower(text);
    for (char &ch : lower) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    if (lower == "error") {
        level = DEVD_LOG_ERROR;
        return true;
    }
    if (lower == "warn" || lower == "warning") {
        level = DEVD_LOG_WARN;
        return true;
    }
    if (lower == "info") {
        level = DEVD_LOG_INFO;
        return true;
    }
    if (lower == "debug") {
        level = DEVD_LOG_DEBUG;
        return true;
    }
    return false;
}

/* responder 库日志回调：按同一等级输出。 */
void responder_log_callback(devd_log_level_t level, const char *message,
                            void *userdata) {
    (void)userdata;
    log_write(level, "%s", message);
}

/* 读取文本文件并去掉尾部空白/NUL（设备树 model 常以 NUL 结尾）。 */
std::string read_trimmed_file(const char *path) {
    std::FILE *file = std::fopen(path, "rb");
    if (file == nullptr) {
        return std::string();
    }
    char buffer[256];
    const size_t length = std::fread(buffer, 1, sizeof(buffer) - 1, file);
    std::fclose(file);

    std::string text(buffer, length);
    while (!text.empty()) {
        const char ch = text.back();
        if (ch != '\0' && ch != '\n' && ch != '\r' && ch != ' ' &&
            ch != '\t') {
            break;
        }
        text.pop_back();
    }
    return text;
}

/* 机型：优先 DMI product_name，其次设备树 model，最后回退 miaomiao。
 * source 非空时写回来源描述，用于诊断日志。 */
std::string default_model_name(std::string *source) {
#if defined(__linux__)
    std::string model = read_trimmed_file("/sys/class/dmi/id/product_name");
    if (!model.empty()) {
        if (source != nullptr) {
            *source = "dmi product_name";
        }
        return model;
    }
    model = read_trimmed_file("/proc/device-tree/model");
    if (!model.empty()) {
        if (source != nullptr) {
            *source = "device-tree model";
        }
        return model;
    }
#endif
    if (source != nullptr) {
        *source = "default";
    }
    return "miaomiao";
}

/* txtver 仅接受数字和点，且至少包含一个数字；其他视为无效。 */
bool is_valid_txtver(const std::string &text) {
    bool has_digit = false;
    for (char ch : text) {
        if (ch >= '0' && ch <= '9') {
            has_digit = true;
        } else if (ch != '.') {
            return false;
        }
    }
    return has_digit;
}

/* base.class 未配置时的平台默认值。 */
const char *default_base_class() {
#if defined(_WIN32)
    return "windows";
#elif defined(__ANDROID__)
    return "android";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

std::vector<std::string> default_txt_records(const std::string &model_name) {
    return {
        "model=" + model_name,
        "manufacturer=laomao",
        "sn=1234567890ABCD",
        std::string("base.class=") + default_base_class(),
        "mac=000000000000", /* 运行时替换为本机 MAC */
        "srcvers=1.0.0",
        std::string("txtver=") + kDefaultTxtver,
    };
}

void set_txt_record(std::vector<std::string> &records, const std::string &item) {
    const size_t equal = item.find('=');
    if (equal == std::string::npos) {
        records.push_back(item);
        return;
    }
    const std::string key = item.substr(0, equal + 1); /* "key=" */
    for (std::string &record : records) {
        if (record.size() >= key.size() &&
            record.compare(0, key.size(), key) == 0) {
            record = item;
            return;
        }
    }
    records.push_back(item);
}

std::string join_names(const std::vector<std::string> &items) {
    std::string result;
    for (const std::string &item : items) {
        if (!result.empty()) {
            result += ", ";
        }
        result += item;
    }
    return result;
}

/* 进程启动时生成一次：<7 位随机数>@<hostname>_<mac>。
 * host_short 已包含 _<mac> 后缀，作为本次进程运行的唯一标识符。 */
std::string make_instance_name(const std::string &host_short) {
    std::random_device random_device;
    const auto seed = static_cast<std::mt19937::result_type>(
        random_device() ^
        static_cast<unsigned>(std::chrono::high_resolution_clock::now()
                                  .time_since_epoch()
                                  .count()));
    std::mt19937 generator(seed);
    std::uniform_int_distribution<int> distribution(1000000, 9999999);
    const int identifier = distribution(generator);

    return std::to_string(identifier) + "@" + host_short;
}

void print_usage(const char *program) {
    std::printf("Usage: %s [options]\n", program);
    std::printf("  -a, --address <ip>         IPv4 address to publish "
                "(default: all interfaces)\n");
    std::printf("  -c, --config <path>        configuration file "
                "(default: /etc/devds_info.json on Linux,\n"
                "                             devds_info.json next to the "
                "executable elsewhere)\n");
    std::printf("  -l, --log-level <level>    error|warn|info|debug "
                "(default info)\n");
    std::printf("      --stdout               log to stdout "
                "(default syslog; Windows defaults to stdout)\n");
    std::printf("  -v, --verbose              same as --log-level debug\n");
    std::printf("  -h, --help                 show this help\n");
}

struct Options {
    std::string address;
    std::string config_path;
    bool config_path_explicit = false;
    bool log_to_stdout = false;
    devd_log_level_t log_level = DEVD_LOG_INFO;
};

bool parse_options(int argc, char **argv, Options &options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next_value = [&](const char *what) -> const char * {
            if (i + 1 >= argc) {
                std::printf("option %s requires a value (%s)\n",
                            arg.c_str(), what);
                return nullptr;
            }
            return argv[++i];
        };

        if (arg == "-a" || arg == "--address") {
            const char *value = next_value("IPv4 address");
            if (value == nullptr) return false;
            options.address = value;
        } else if (arg == "-c" || arg == "--config") {
            const char *value = next_value("configuration file");
            if (value == nullptr) return false;
            options.config_path = value;
            options.config_path_explicit = true;
        } else if (arg == "-l" || arg == "--log-level") {
            const char *value = next_value("log level");
            if (value == nullptr) return false;
            if (!parse_log_level(value, options.log_level)) {
                std::printf("invalid log level: %s "
                            "(expected error/warn/info/debug)\n",
                            value);
                return false;
            }
        } else if (arg == "--stdout") {
            options.log_to_stdout = true;
        } else if (arg == "-v" || arg == "--verbose") {
            options.log_level = DEVD_LOG_DEBUG;
        } else if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            std::exit(0);
        } else {
            std::printf("unknown option: %s\n", arg.c_str());
            print_usage(argv[0]);
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
#if defined(_WIN32)
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
#else
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
#endif
    std::setvbuf(stdout, nullptr, _IOLBF, 0);

    Options options;
    if (!parse_options(argc, argv, options)) {
        return 1;
    }

    g_log_level.store(options.log_level, std::memory_order_relaxed);
    g_log_to_syslog = (DEVD_USE_SYSLOG != 0) && !options.log_to_stdout;
#if DEVD_USE_SYSLOG
    if (g_log_to_syslog) {
        ::openlog("devd", LOG_PID | LOG_NDELAY, LOG_DAEMON);
    }
#endif

    /* 原始 hostname 只读取一次：
     * - 响应中的 name（A 记录 name / SRV target）：<hostname>_<mac>.local
     * - PTR 的 domain_name（实例名）保持不变：<7位随机数>@<hostname>_<mac> */
    const std::string base_hostname = mdns::local_hostname();

    /* 配置文件：顶层键与 hostname 匹配，决定服务类型、TXT 与网卡配置。 */
    const std::string config_path =
        options.config_path.empty() ? devdserv::default_config_path(argv[0])
                                    : options.config_path;
    devdserv::Profile profile;
    std::string config_error;
    const devdserv::ConfigStatus config_status = devdserv::load_profile(
        config_path, base_hostname, profile, config_error);
    if (config_status == devdserv::ConfigStatus::Invalid ||
        (config_status == devdserv::ConfigStatus::NotFound &&
         options.config_path_explicit)) {
        log_write(DEVD_LOG_ERROR, "configuration error: %s",
                  config_error.c_str());
        return 1;
    }
    if (config_status == devdserv::ConfigStatus::NotFound) {
        log_write(DEVD_LOG_WARN, "%s; using built-in defaults",
                  config_error.c_str());
    } else if (!profile.matched) {
        log_write(DEVD_LOG_WARN,
                  "hostname %s does not match any profile in %s; "
                  "using built-in defaults",
                  base_hostname.c_str(), config_path.c_str());
    }

    /* MAC：mac.ifname 指定优先，取不到时回退主接口。 */
    std::string mac_address;
    if (!profile.mac_ifname.empty()) {
        mac_address = mdns::interface_mac_address(profile.mac_ifname);
        if (mac_address.empty()) {
            log_write(DEVD_LOG_WARN,
                      "interface %s for mac.ifname not found; "
                      "using default MAC",
                      profile.mac_ifname.c_str());
        }
    }
    if (mac_address.empty()) {
        mac_address = mdns::local_mac_address();
    }
    const std::string host_with_mac = base_hostname + "_" + mac_address;

    const std::string service_type = profile.register_types.empty()
                                         ? kServiceType
                                         : profile.register_types;

    /* 组播保活间隔：ka.times（秒）；未配置或无效时用内置默认值。 */
    const uint32_t announce_seconds =
        profile.ka_seconds != 0
            ? profile.ka_seconds
            : static_cast<uint32_t>(kAnnounceIntervalSeconds);
    if (!profile.ka_times.empty() && profile.ka_seconds == 0) {
        log_write(DEVD_LOG_WARN, "invalid ka.times \"%s\"; using %d s",
                  profile.ka_times.c_str(), kAnnounceIntervalSeconds);
    }

    /* txtver：缺失/空白/无效时默认 1.0。 */
    const bool txtver_valid = is_valid_txtver(profile.txtver);
    if (!profile.txtver.empty() && !txtver_valid) {
        log_write(DEVD_LOG_WARN, "invalid txtver \"%s\"; using %s",
                  profile.txtver.c_str(), kDefaultTxtver);
    }
    const std::string txtver = txtver_valid ? profile.txtver : kDefaultTxtver;

    std::string model_source;
    const std::string model_name = default_model_name(&model_source);
    std::vector<std::string> txt = default_txt_records(model_name);
    set_txt_record(txt, "mac=" + mac_address);
    set_txt_record(txt, "txtver=" + txtver);
    if (!profile.base_class.empty()) {
        set_txt_record(txt, "base.class=" + profile.base_class);
    }
    if (!profile.sub_class.empty()) {
        set_txt_record(txt, "sub.class=" + profile.sub_class);
    }
    if (!profile.devices_attr.empty()) {
        set_txt_record(txt, "devices.attr=" + profile.devices_attr);
    }
    for (const devdserv::ConfigService &entry : profile.services) {
        set_txt_record(txt, entry.name + "=" + entry.value);
    }

    /* 配置诊断日志：来源、恢复性告警与默认值选择。 */
    if (profile.matched) {
        log_write(DEVD_LOG_INFO, "configuration: %s (profile: %s)",
                  config_path.c_str(), profile.name.c_str());
    } else {
        log_write(DEVD_LOG_INFO, "configuration: built-in defaults");
    }
    for (const std::string &warning : profile.warnings) {
        log_write(DEVD_LOG_WARN, "%s", warning.c_str());
    }
    log_write(DEVD_LOG_INFO, "model: %s (%s)", model_name.c_str(),
              model_source.c_str());
    if (!profile.mcast_list.empty()) {
        log_write(DEVD_LOG_INFO, "mcast.list: %s",
                  join_names(profile.mcast_list).c_str());
    }
    if (!profile.ucast_list.empty()) {
        log_write(DEVD_LOG_INFO, "ucast.list: %s",
                  join_names(profile.ucast_list).c_str());
    }
    if (!profile.mac_ifname.empty()) {
        log_write(DEVD_LOG_INFO, "mac.ifname: %s (%s)",
                  profile.mac_ifname.c_str(), mac_address.c_str());
    }
    if (profile.register_types.empty()) {
        log_write(DEVD_LOG_DEBUG, "register.types not configured; using %s",
                  kServiceType);
    }
    if (profile.txtver.empty()) {
        log_write(DEVD_LOG_DEBUG, "txtver not configured; using %s",
                  kDefaultTxtver);
    }
    if (profile.base_class.empty()) {
        log_write(DEVD_LOG_DEBUG,
                  "base.class not configured; using platform default %s",
                  default_base_class());
    }
    if (profile.ka_times.empty()) {
        log_write(DEVD_LOG_DEBUG, "ka.times not configured; using %d s",
                  kAnnounceIntervalSeconds);
    }
    if (profile.mac_ifname.empty()) {
        log_write(DEVD_LOG_DEBUG,
                  "mac.ifname not configured; using default MAC %s",
                  mac_address.c_str());
    }
    if (profile.mcast_list.empty()) {
        log_write(DEVD_LOG_DEBUG,
                  "mcast.list not configured; using all interfaces");
    }
    if (profile.ucast_list.empty()) {
        log_write(DEVD_LOG_DEBUG, "ucast.list not configured");
    }
    if (profile.sub_class.empty()) {
        log_write(DEVD_LOG_DEBUG, "sub.class not configured; omitted");
    }
    if (profile.devices_attr.empty()) {
        log_write(DEVD_LOG_DEBUG, "devices.attr not configured; omitted");
    }
    if (profile.services.empty()) {
        log_write(DEVD_LOG_DEBUG,
                  "services not configured; no extra TXT entries");
    }

    std::vector<const char *> mcast_ptrs;
    mcast_ptrs.reserve(profile.mcast_list.size());
    for (const std::string &name : profile.mcast_list) {
        mcast_ptrs.push_back(name.c_str());
    }
    std::vector<const char *> ucast_ptrs;
    ucast_ptrs.reserve(profile.ucast_list.size());
    for (const std::string &name : profile.ucast_list) {
        ucast_ptrs.push_back(name.c_str());
    }

    mdns_responder_options_t responder_options{};
    responder_options.hostname = host_with_mac.c_str();
    responder_options.address =
        options.address.empty() ? nullptr : options.address.c_str();
    responder_options.announce_interval_ms = announce_seconds * 1000u;
    responder_options.ttl_seconds = 4500;
    responder_options.multicast_ifnames =
        mcast_ptrs.empty() ? nullptr : mcast_ptrs.data();
    responder_options.multicast_ifname_count = mcast_ptrs.size();
    responder_options.unicast_ifnames =
        ucast_ptrs.empty() ? nullptr : ucast_ptrs.data();
    responder_options.unicast_ifname_count = ucast_ptrs.size();
    responder_options.log_callback = responder_log_callback;

    mdns_responder_t *responder = mdns_responder_create(&responder_options);
    if (responder == nullptr) {
        log_write(DEVD_LOG_ERROR,
                  "initialization failed: unable to initialize mDNS responder");
        return 1;
    }

    const std::string hostname = mdns_responder_hostname(responder);
    /* PTR 实例名固定为 <随机数>@<hostname>_<mac>，不随响应 name 字段变化。 */
    const std::string instance = make_instance_name(host_with_mac);

    std::vector<const char *> txt_ptrs;
    txt_ptrs.reserve(txt.size());
    for (const std::string &item : txt) {
        txt_ptrs.push_back(item.c_str());
    }

    mdns_service_desc_t service{};
    service.instance = instance.c_str();
    service.service_type = service_type.c_str();
    service.port = kServicePort;
    service.txt = txt_ptrs.data();
    service.txt_count = txt_ptrs.size();

    if (mdns_responder_add_service(responder, &service) != 0) {
        log_write(DEVD_LOG_ERROR, "failed to add service: %s",
                  mdns_responder_last_error(responder));
        mdns_responder_destroy(responder);
        return 1;
    }

    if (mdns_responder_start(responder) != 0) {
        log_write(DEVD_LOG_ERROR, "failed to start responder: %s",
                  mdns_responder_last_error(responder));
        mdns_responder_destroy(responder);
        return 1;
    }

    log_write(DEVD_LOG_INFO, "devdserver %s started", DEVD_SERVER_VERSION);

    /* 启动成功后写一份实际生效配置快照，便于现场排查。 */
    devdserv::EffectiveConfig effective;
    effective.profile_name = profile.matched
                                 ? profile.name
                                 : (base_hostname.empty() ? "default"
                                                          : base_hostname);
    effective.txtver = txtver;
    effective.register_types = service_type;
    effective.base_class = profile.base_class.empty()
                               ? default_base_class()
                               : profile.base_class;
    effective.sub_class = profile.sub_class;
    effective.devices_attr = profile.devices_attr;
    effective.services = profile.services;
    effective.mcast_list = profile.mcast_list;
    effective.ucast_list = profile.ucast_list;
    effective.ka_times = std::to_string(announce_seconds);
    effective.mac_ifname = profile.mac_ifname;
    const std::string effective_path =
        devdserv::default_effective_config_path();
    std::string effective_error;
    if (devdserv::write_effective_config(effective, effective_path,
                                         effective_error)) {
        log_write(DEVD_LOG_INFO, "effective configuration: %s",
                  effective_path.c_str());
    } else {
        log_write(DEVD_LOG_WARN,
                  "failed to write effective configuration: %s",
                  effective_error.c_str());
    }

    log_write(DEVD_LOG_INFO, "service: %s.%s", instance.c_str(),
              service_type.c_str());
    log_write(DEVD_LOG_INFO, "hostname: %s", hostname.c_str());
    const size_t address_count = mdns_responder_address_count(responder);
    for (size_t i = 0; i < address_count; ++i) {
        log_write(DEVD_LOG_INFO, "address: %s",
                  mdns_responder_address_at(responder, i));
    }
    log_write(DEVD_LOG_INFO, "port: %u",
              static_cast<unsigned>(kServicePort));
    std::string txt_summary;
    for (size_t i = 0; i < txt.size(); ++i) {
        if (!txt_summary.empty()) {
            txt_summary += "; ";
        }
        txt_summary += txt[i];
    }
    log_write(DEVD_LOG_INFO, "TXT: %s", txt_summary.c_str());
    log_write(DEVD_LOG_INFO, "announcement interval: %u s",
              static_cast<unsigned>(announce_seconds));
    log_write(DEVD_LOG_INFO,
              "waiting for mDNS queries (Ctrl+C to stop and send Goodbye)");

    const char *error = mdns_responder_last_error(responder);
    if (error != nullptr && error[0] != '\0') {
        log_write(DEVD_LOG_WARN, "%s", error);
    }

    while (g_running.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    log_write(DEVD_LOG_INFO, "stopping, sending Goodbye...");
    mdns_responder_stop(responder);
    mdns_responder_destroy(responder);
    log_write(DEVD_LOG_INFO, "exited");

#if DEVD_USE_SYSLOG
    if (g_log_to_syslog) {
        ::closelog();
    }
#endif
    return 0;
}
