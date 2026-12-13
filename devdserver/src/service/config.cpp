/*
 * config.cpp — devdserver JSON 配置加载（cJSON 1.7.19）。
 */

#include "config.h"

#include "cJSON.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace devdserv {

namespace {

char lower_ascii(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

bool contains_ignore_case(const std::string &haystack,
                          const std::string &needle) {
    if (needle.empty() || needle.size() > haystack.size()) {
        return false;
    }
    for (size_t start = 0; start + needle.size() <= haystack.size(); ++start) {
        size_t offset = 0;
        while (offset < needle.size() &&
               lower_ascii(haystack[start + offset]) ==
                   lower_ascii(needle[offset])) {
            ++offset;
        }
        if (offset == needle.size()) {
            return true;
        }
    }
    return false;
}

/* 把 JSON 标量转成 TXT 值文本；对象/数组/空值返回空串。 */
std::string scalar_text(const cJSON *item) {
    if (cJSON_IsString(item)) {
        return item->valuestring != nullptr ? item->valuestring : "";
    }
    if (cJSON_IsNumber(item)) {
        char buffer[64];
        if (item->valuedouble == static_cast<double>(item->valueint)) {
            std::snprintf(buffer, sizeof(buffer), "%d", item->valueint);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%g", item->valuedouble);
        }
        return buffer;
    }
    if (cJSON_IsBool(item)) {
        return cJSON_IsTrue(item) ? "true" : "false";
    }
    return std::string();
}

std::string text_field(const cJSON *object, const char *name,
                       std::vector<std::string> *warnings) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (item == nullptr) {
        return std::string();
    }
    if (!cJSON_IsString(item) && !cJSON_IsNumber(item) &&
        !cJSON_IsBool(item)) {
        if (warnings != nullptr) {
            warnings->push_back(std::string(name) +
                                " must be a string or number; using default");
        }
        return std::string();
    }
    return scalar_text(item);
}

std::string trim_ascii(const std::string &text) {
    size_t begin = 0;
    while (begin < text.size() &&
           (text[begin] == ' ' || text[begin] == '\t' ||
            text[begin] == '\r' || text[begin] == '\n')) {
        ++begin;
    }
    size_t end = text.size();
    while (end > begin &&
           (text[end - 1] == ' ' || text[end - 1] == '\t' ||
            text[end - 1] == '\r' || text[end - 1] == '\n')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::vector<std::string> split_commas(const std::string &text) {
    std::vector<std::string> result;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t comma = text.find(',', start);
        const size_t length =
            comma == std::string::npos ? std::string::npos : comma - start;
        const std::string item = trim_ascii(text.substr(start, length));
        if (!item.empty()) {
            result.push_back(item);
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return result;
}

std::string join_commas(const std::vector<std::string> &items) {
    std::string result;
    for (const std::string &item : items) {
        if (!result.empty()) {
            result.push_back(',');
        }
        result += item;
    }
    return result;
}

/* ka.times：正整数秒，范围 1..86400；无效返回 0。 */
uint32_t parse_seconds(const std::string &text) {
    if (text.empty()) {
        return 0;
    }
    errno = 0;
    char *end = nullptr;
    const unsigned long value = std::strtoul(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0' || value == 0 ||
        value > 86400) {
        return 0;
    }
    return static_cast<uint32_t>(value);
}

/* Linux 默认路径不经过这两个函数；属性避免开启警告时的 unused 提示。 */
[[maybe_unused]] std::string executable_dir(const char *argv0) {
#if defined(_WIN32)
    char buffer[MAX_PATH];
    const DWORD length = ::GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
        std::string path(buffer, length);
        const size_t slash = path.find_last_of("\\/");
        if (slash != std::string::npos) {
            return path.substr(0, slash);
        }
    }
#elif defined(__linux__) && !defined(__ANDROID__)
    char buffer[4096];
    const ssize_t length =
        ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0) {
        std::string path(buffer, static_cast<size_t>(length));
        const size_t slash = path.find_last_of('/');
        if (slash != std::string::npos) {
            return path.substr(0, slash);
        }
    }
#endif
    if (argv0 != nullptr) {
        std::string path(argv0);
        const size_t slash = path.find_last_of("/\\");
        if (slash != std::string::npos) {
            return path.substr(0, slash);
        }
    }
    return ".";
}

[[maybe_unused]] std::string join_path(const std::string &dir, const char *name) {
#if defined(_WIN32)
    const char separator = '\\';
#else
    const char separator = '/';
#endif
    if (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) {
        return dir + name;
    }
    return dir + separator + name;
}

} // namespace

std::string default_config_path(const char *argv0) {
#if defined(__linux__) && !defined(__ANDROID__)
    (void)argv0;
    return "/etc/devds_info.json";
#else
    return join_path(executable_dir(argv0), "devds_info.json");
#endif
}

std::string default_effective_config_path() {
#if defined(_WIN32)
    char buffer[MAX_PATH];
    const DWORD length = ::GetTempPathA(MAX_PATH, buffer);
    if (length > 0 && length < MAX_PATH) {
        return join_path(std::string(buffer, length), "devds_info.json");
    }
    return "devds_info.json";
#else
    return "/tmp/devds_info.json";
#endif
}

std::string match_profile_key(const std::vector<std::string> &keys,
                              const std::string &hostname) {
    std::string best;
    for (const std::string &key : keys) {
        if (key.size() <= best.size()) {
            continue;
        }
        if (contains_ignore_case(hostname, key)) {
            best = key;
        }
    }
    return best;
}

ConfigStatus load_profile(const std::string &path, const std::string &hostname,
                          Profile &profile, std::string &error) {
    profile = Profile{};
    error.clear();

    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        error = "config file not found or not readable: " + path;
        return ConfigStatus::NotFound;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (stream.bad()) {
        error = "failed to read config file: " + path;
        return ConfigStatus::Invalid;
    }
    const std::string content = buffer.str();
    if (content.empty()) {
        error = "config file is empty: " + path;
        return ConfigStatus::Invalid;
    }

    std::unique_ptr<cJSON, void (*)(cJSON *)> root(
        cJSON_ParseWithLength(content.data(), content.size()), cJSON_Delete);
    if (!root) {
        error = "invalid JSON in " + path;
        const char *position = cJSON_GetErrorPtr();
        if (position != nullptr && position >= content.data() &&
            position <= content.data() + content.size()) {
            error += " near byte " +
                     std::to_string(static_cast<size_t>(position -
                                                        content.data()));
        }
        return ConfigStatus::Invalid;
    }
    if (!cJSON_IsObject(root.get())) {
        error = "config root must be a JSON object: " + path;
        return ConfigStatus::Invalid;
    }

    std::vector<std::string> keys;
    for (const cJSON *item = root->child; item != nullptr; item = item->next) {
        if (item->string != nullptr && cJSON_IsObject(item)) {
            keys.emplace_back(item->string);
        }
    }
    const std::string key = match_profile_key(keys, hostname);
    if (key.empty()) {
        /* 配置有效，但 hostname 未命中任何配置段。 */
        return ConfigStatus::Ok;
    }

    const cJSON *section = nullptr;
    for (const cJSON *item = root->child; item != nullptr; item = item->next) {
        if (item->string != nullptr && key == item->string &&
            cJSON_IsObject(item)) {
            section = item;
            break;
        }
    }
    if (section == nullptr) {
        /* 理论上不会发生：匹配键一定来自上面的遍历。 */
        return ConfigStatus::Ok;
    }

    profile.matched = true;
    profile.name = key;
    /* 字符串字段统一裁剪首尾空白：纯空白视为空，避免发布出
     * "base.class= " 或服务类型 "xxx. " 这类异常值。 */
    profile.txtver =
        trim_ascii(text_field(section, "txtver", &profile.warnings));
    profile.register_types = trim_ascii(
        text_field(section, "register.types", &profile.warnings));
    profile.base_class = trim_ascii(
        text_field(section, "base.class", &profile.warnings));
    profile.sub_class = trim_ascii(
        text_field(section, "sub.class", &profile.warnings));
    profile.devices_attr = trim_ascii(
        text_field(section, "devices.attr", &profile.warnings));
    profile.mcast_list = split_commas(
        text_field(section, "mcast.list", &profile.warnings));
    profile.ucast_list = split_commas(
        text_field(section, "ucast.list", &profile.warnings));
    profile.mac_ifname = trim_ascii(
        text_field(section, "mac.ifname", &profile.warnings));
    profile.ka_times =
        trim_ascii(text_field(section, "ka.times", &profile.warnings));
    profile.ka_seconds = parse_seconds(profile.ka_times);

    const cJSON *services =
        cJSON_GetObjectItemCaseSensitive(section, "services");
    if (services != nullptr && !cJSON_IsObject(services)) {
        profile.warnings.push_back("services must be an object; ignored");
    } else if (cJSON_IsObject(services)) {
        for (const cJSON *entry = services->child; entry != nullptr;
             entry = entry->next) {
            if (entry->string == nullptr || entry->string[0] == '\0') {
                continue;
            }
            if (!cJSON_IsString(entry) && !cJSON_IsNumber(entry) &&
                !cJSON_IsBool(entry)) {
                profile.warnings.push_back("services." +
                                           std::string(entry->string) +
                                           " has a non-scalar value; ignored");
                continue;
            }
            const std::string value = scalar_text(entry);
            if (value.empty()) {
                continue;
            }
            profile.services.push_back(ConfigService{entry->string, value});
        }
    }

    return ConfigStatus::Ok;
}

bool write_effective_config(const EffectiveConfig &config,
                            const std::string &path, std::string &error) {
    error.clear();

    cJSON *root = cJSON_CreateObject();
    if (root == nullptr) {
        error = "out of memory while building JSON";
        return false;
    }

    const char *profile_name =
        config.profile_name.empty() ? "default" : config.profile_name.c_str();
    cJSON *section = cJSON_AddObjectToObject(root, profile_name);
    if (section == nullptr) {
        cJSON_Delete(root);
        error = "failed to build JSON";
        return false;
    }

    cJSON_AddStringToObject(section, "txtver", config.txtver.c_str());
    cJSON_AddStringToObject(section, "register.types",
                            config.register_types.c_str());
    cJSON_AddStringToObject(section, "base.class", config.base_class.c_str());
    cJSON_AddStringToObject(section, "sub.class", config.sub_class.c_str());
    cJSON_AddStringToObject(section, "devices.attr",
                            config.devices_attr.c_str());
    const std::string mcast_list = join_commas(config.mcast_list);
    const std::string ucast_list = join_commas(config.ucast_list);
    cJSON_AddStringToObject(section, "mcast.list", mcast_list.c_str());
    cJSON_AddStringToObject(section, "ucast.list", ucast_list.c_str());
    cJSON_AddStringToObject(section, "ka.times", config.ka_times.c_str());
    cJSON_AddStringToObject(section, "mac.ifname", config.mac_ifname.c_str());
    cJSON *services = cJSON_AddObjectToObject(section, "services");
    if (services != nullptr) {
        for (const ConfigService &entry : config.services) {
            cJSON_AddStringToObject(services, entry.name.c_str(),
                                    entry.value.c_str());
        }
    }

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (text == nullptr) {
        error = "failed to serialize JSON";
        return false;
    }

    std::FILE *file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        cJSON_free(text);
        error = "cannot open " + path + " for writing";
        return false;
    }
    const size_t length = std::strlen(text);
    const size_t written = std::fwrite(text, 1, length, file);
    const int newline = std::fputc('\n', file);
    const int closed = std::fclose(file);
    cJSON_free(text);

    if (written != length || newline == EOF || closed != 0) {
        error = "failed to write " + path;
        return false;
    }
    return true;
}

} // namespace devdserv
