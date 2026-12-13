/*
 * mdns_responder.cpp — mDNS / DNS-SD 服务发布（responder）实现。
 *
 * 参考 Apple mDNSResponder（Apache License 2.0）与 RFC 6762/6763：
 *   - 启动后发送 3 次 announcement（PTR + SRV + TXT + A）
 *   - 响应组播/单播查询；QU 查询或非 5353 源端口的查询以单播响应
 *   - 支持 _services._dns-sd._udp.local 服务类型枚举
 *   - 周期重发 announcement；停止时发送两次 Goodbye（TTL=0）
 */

#include "mdns_responder.h"

#include "mdns_platform.h"
#include "mdns_wire.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr size_t kMaxServices = 8;
constexpr uint32_t kDefaultTtlSeconds = 4500;
constexpr uint32_t kDefaultAnnounceIntervalMs = 60000;

struct PublishedService {
    std::string instance;
    std::string service_type;
    std::string fullname;
    uint16_t port = 0;
    std::vector<std::string> txt;
};

std::string lower_ascii(const std::string &text) {
    std::string result(text);
    for (char &ch : result) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return result;
}

bool iequals(const std::string &a, const std::string &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<char>(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<char>(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

bool ends_with_ignore_case(const std::string &text, const char *suffix) {
    const size_t suffix_len = std::strlen(suffix);
    if (text.size() < suffix_len) {
        return false;
    }
    return iequals(text.substr(text.size() - suffix_len), suffix);
}

bool interface_matches(const mdns::NetInterface &iface,
                       const std::string &name) {
    return iequals(iface.name, name) ||
           (!iface.friendly_name.empty() &&
            iequals(iface.friendly_name, name));
}

bool interface_matches_any(const mdns::NetInterface &iface,
                           const std::vector<std::string> &names) {
    for (const std::string &name : names) {
        if (interface_matches(iface, name)) {
            return true;
        }
    }
    return false;
}

} // namespace

struct mdns_responder {
    mdns_responder_options_t options{};
    std::string hostname; /* 含 .local */
    std::vector<std::string> addresses;
    std::vector<PublishedService> services;
    std::vector<std::string> multicast_ifnames;
    std::vector<std::string> unicast_ifnames;

    mdns::MulticastSocket socket;
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> refresh{false};

    std::mutex mutex;
    std::string last_error;
    bool started = false;
};

namespace {

uint32_t effective_ttl(const mdns_responder &responder) {
    return responder.options.ttl_seconds != 0
               ? responder.options.ttl_seconds
               : kDefaultTtlSeconds;
}

void log_message(mdns_responder &responder, devd_log_level_t level,
                 const std::string &message) {
    if (responder.options.log_callback != nullptr) {
        responder.options.log_callback(level, message.c_str(),
                                       responder.options.log_userdata);
    }
}

mdns::wire::OutRecord make_ptr_record(const PublishedService &service,
                                      uint32_t ttl) {
    mdns::wire::OutRecord record;
    record.name = service.service_type;
    record.type = mdns::wire::kTypePTR;
    record.klass = mdns::wire::kClassIN;
    record.ttl = ttl;
    record.rdata = mdns::wire::encode_name(service.fullname);
    return record;
}

mdns::wire::OutRecord make_service_enum_record(const std::string &service_type,
                                               uint32_t ttl) {
    mdns::wire::OutRecord record;
    record.name = "_services._dns-sd._udp.local";
    record.type = mdns::wire::kTypePTR;
    record.klass = mdns::wire::kClassIN;
    record.ttl = ttl;
    record.rdata = mdns::wire::encode_name(service_type);
    return record;
}

mdns::wire::OutRecord make_srv_record(const mdns_responder &responder,
                                      const PublishedService &service,
                                      uint32_t ttl) {
    mdns::wire::OutRecord record;
    record.name = service.fullname;
    record.type = mdns::wire::kTypeSRV;
    record.klass = mdns::wire::kClassIN | mdns::wire::kCacheFlushBit;
    record.ttl = ttl;

    record.rdata.resize(6);
    record.rdata[0] = 0; /* priority */
    record.rdata[1] = 0;
    record.rdata[2] = 0; /* weight */
    record.rdata[3] = 0;
    record.rdata[4] = static_cast<uint8_t>(service.port >> 8);
    record.rdata[5] = static_cast<uint8_t>(service.port & 0xFF);

    const std::vector<uint8_t> target = mdns::wire::encode_name(responder.hostname);
    record.rdata.insert(record.rdata.end(), target.begin(), target.end());
    return record;
}

mdns::wire::OutRecord make_txt_record(const PublishedService &service,
                                      uint32_t ttl) {
    mdns::wire::OutRecord record;
    record.name = service.fullname;
    record.type = mdns::wire::kTypeTXT;
    record.klass = mdns::wire::kClassIN | mdns::wire::kCacheFlushBit;
    record.ttl = ttl;

    for (const std::string &item : service.txt) {
        const size_t length = std::min<size_t>(item.size(), 255);
        record.rdata.push_back(static_cast<uint8_t>(length));
        record.rdata.insert(record.rdata.end(), item.begin(),
                            item.begin() + static_cast<std::ptrdiff_t>(length));
    }
    if (record.rdata.empty()) {
        record.rdata.push_back(0); /* 空 TXT：单个零长度字符串 */
    }
    return record;
}

std::vector<mdns::wire::OutRecord> make_address_records(
    const mdns_responder &responder, uint32_t ttl) {
    std::vector<mdns::wire::OutRecord> records;
    for (const std::string &address : responder.addresses) {
        uint8_t bytes[4] = {0};
        if (!mdns::parse_ipv4_address(address, bytes)) {
            continue;
        }
        mdns::wire::OutRecord record;
        record.name = responder.hostname;
        record.type = mdns::wire::kTypeA;
        record.klass = mdns::wire::kClassIN | mdns::wire::kCacheFlushBit;
        record.ttl = ttl;
        record.rdata.assign(bytes, bytes + 4);
        records.push_back(std::move(record));
    }
    return records;
}

std::string record_signature(const mdns::wire::OutRecord &record) {
    std::string signature = std::to_string(record.type);
    signature.push_back('|');
    signature += lower_ascii(record.name);
    signature.push_back('|');
    if (!record.rdata.empty()) {
        signature.append(reinterpret_cast<const char *>(record.rdata.data()),
                         record.rdata.size());
    }
    return signature;
}

void add_unique(std::vector<mdns::wire::OutRecord> &records,
                const mdns::wire::OutRecord &record,
                std::vector<std::string> &signatures) {
    const std::string signature = record_signature(record);
    if (std::find(signatures.begin(), signatures.end(), signature) !=
        signatures.end()) {
        return;
    }
    signatures.push_back(signature);
    records.push_back(record);
}

bool send_response(mdns_responder &responder,
                   const std::vector<mdns::wire::OutRecord> &answers,
                   const std::vector<mdns::wire::OutRecord> &additionals,
                   std::string *error) {
    const std::vector<uint8_t> packet = mdns::wire::build_message(
        0x8400, {}, answers, {}, additionals);
    if (packet.empty()) {
        if (error != nullptr) {
            *error = "failed to build response packet";
        }
        return false;
    }

    std::string send_error;
    if (!responder.socket.send(packet.data(), packet.size(), send_error)) {
        if (error != nullptr) {
            *error = send_error;
        }
        return false;
    }
    return true;
}

void send_announcement(mdns_responder &responder, bool goodbye) {
    const uint32_t ttl = goodbye ? 0 : effective_ttl(responder);

    for (const PublishedService &service : responder.services) {
        std::vector<mdns::wire::OutRecord> answers;
        std::vector<mdns::wire::OutRecord> additionals;
        std::vector<std::string> signatures;

        add_unique(answers, make_ptr_record(service, ttl), signatures);
        add_unique(additionals, make_srv_record(responder, service, ttl), signatures);
        add_unique(additionals, make_txt_record(service, ttl), signatures);
        for (const auto &record : make_address_records(responder, ttl)) {
            add_unique(additionals, record, signatures);
        }
        /* 服务类型枚举记录：让发现端知道设备提供了哪些服务类型。 */
        add_unique(additionals,
                   make_service_enum_record(service.service_type, ttl),
                   signatures);

        std::string error;
        if (!send_response(responder, answers, additionals, &error)) {
            {
                std::lock_guard<std::mutex> lock(responder.mutex);
                responder.last_error = error;
            }
            log_message(responder, DEVD_LOG_WARN,
                        std::string("announcement send failed: ") + error);
            continue;
        }

        char text[256] = {0};
        std::snprintf(text, sizeof(text), "%s: %s (%s:%u)",
                      goodbye ? "Goodbye" : "Announce",
                      service.fullname.c_str(), responder.hostname.c_str(),
                      static_cast<unsigned>(service.port));
        log_message(responder, DEVD_LOG_INFO, text);
    }
}

void handle_query(mdns_responder &responder, const uint8_t *data, size_t len,
                  const std::string &from_ip, uint16_t from_port) {
    mdns::wire::Message message;
    if (!mdns::wire::parse_message(data, len, message) || message.is_response) {
        return;
    }
    if (message.questions.empty()) {
        return;
    }

    const uint32_t ttl = effective_ttl(responder);
    std::vector<mdns::wire::OutRecord> answers;
    std::vector<mdns::wire::OutRecord> additionals;
    std::vector<std::string> signatures;

    bool matched = false;
    /* 查询源端口不是 5353 时必须单播响应；带 QU 位的查询可以单播响应。 */
    bool unicast = from_port != 5353;

    for (const mdns::wire::Question &question : message.questions) {
        if (question.unicast_response) {
            unicast = true;
        }

        for (const PublishedService &service : responder.services) {
            if ((question.type == mdns::wire::kTypePTR ||
                 question.type == mdns::wire::kTypeANY) &&
                iequals(question.name, service.service_type)) {
                add_unique(answers, make_ptr_record(service, ttl), signatures);
                add_unique(additionals, make_srv_record(responder, service, ttl),
                           signatures);
                add_unique(additionals, make_txt_record(service, ttl), signatures);
                for (const auto &record : make_address_records(responder, ttl)) {
                    add_unique(additionals, record, signatures);
                }
                add_unique(additionals,
                           make_service_enum_record(service.service_type, ttl),
                           signatures);
                matched = true;
            } else if ((question.type == mdns::wire::kTypePTR ||
                        question.type == mdns::wire::kTypeANY) &&
                       iequals(question.name, "_services._dns-sd._udp.local")) {
                add_unique(answers, make_service_enum_record(service.service_type, ttl),
                           signatures);
                matched = true;
            } else if ((question.type == mdns::wire::kTypeSRV ||
                        question.type == mdns::wire::kTypeANY) &&
                       iequals(question.name, service.fullname)) {
                add_unique(answers, make_srv_record(responder, service, ttl),
                           signatures);
                if (question.type == mdns::wire::kTypeANY) {
                    add_unique(answers, make_txt_record(service, ttl), signatures);
                }
                for (const auto &record : make_address_records(responder, ttl)) {
                    add_unique(additionals, record, signatures);
                }
                matched = true;
            } else if ((question.type == mdns::wire::kTypeTXT ||
                        question.type == mdns::wire::kTypeANY) &&
                       iequals(question.name, service.fullname)) {
                add_unique(answers, make_txt_record(service, ttl), signatures);
                matched = true;
            } else if ((question.type == mdns::wire::kTypeA ||
                        question.type == mdns::wire::kTypeANY) &&
                       iequals(question.name, responder.hostname)) {
                for (const auto &record : make_address_records(responder, ttl)) {
                    add_unique(answers, record, signatures);
                }
                matched = true;
            }
        }
    }

    if (!matched) {
        return;
    }

    const std::vector<uint8_t> packet = mdns::wire::build_message(
        0x8400, {}, answers, {}, additionals);
    if (packet.empty()) {
        return;
    }

    std::string error;
    bool ok = false;
    if (unicast && !from_ip.empty() && from_port != 0) {
        ok = responder.socket.send_unicast(from_ip, from_port, packet.data(),
                                           packet.size(), error);
    } else {
        ok = responder.socket.send(packet.data(), packet.size(), error);
    }

    if (!ok) {
        {
            std::lock_guard<std::mutex> lock(responder.mutex);
            responder.last_error = error;
        }
        log_message(responder, DEVD_LOG_WARN,
                    std::string("response send failed: ") + error);
        return;
    }

    char text[512] = {0};
    std::snprintf(text, sizeof(text),
                  "query response: %zu answers, %zu additionals -> %s:%u (%s)",
                  answers.size(), additionals.size(), from_ip.c_str(),
                  static_cast<unsigned>(from_port),
                  unicast ? "unicast" : "multicast");
    log_message(responder, DEVD_LOG_DEBUG, text);
}

void worker_loop(mdns_responder &responder) {
    /* 启动时发送 3 次 announcement，间隔约 1 秒。 */
    for (int i = 0; i < 3 && responder.running.load(); ++i) {
        send_announcement(responder, false);
        if (i < 2) {
            for (int tick = 0; tick < 10 && responder.running.load(); ++tick) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    }

    const uint32_t interval = responder.options.announce_interval_ms != 0
                                  ? responder.options.announce_interval_ms
                                  : kDefaultAnnounceIntervalMs;
    uint64_t next_announce = mdns::now_ms() + interval;
    std::vector<uint8_t> buffer(9000);

    while (responder.running.load()) {
        const uint64_t now = mdns::now_ms();
        if (responder.refresh.exchange(false) || now >= next_announce) {
            send_announcement(responder, false);
            next_announce = mdns::now_ms() + interval;
        }

        std::string from_ip;
        std::string error;
        uint16_t from_port = 0;
        const int received = responder.socket.receive(
            buffer.data(), buffer.size(), from_ip, 100, error, &from_port);
        if (received > 0) {
            handle_query(responder, buffer.data(),
                         static_cast<size_t>(received), from_ip, from_port);
        } else if (received < 0) {
            std::lock_guard<std::mutex> lock(responder.mutex);
            responder.last_error = error;
        }
    }
}

} // namespace

extern "C" {

mdns_responder_t *mdns_responder_create(const mdns_responder_options_t *options) {
    if (!mdns::net_init()) {
        return nullptr;
    }

    auto *responder = new (std::nothrow) mdns_responder();
    if (responder == nullptr) {
        mdns::net_shutdown();
        return nullptr;
    }

    if (options != nullptr) {
        responder->options = *options;
        if (options->multicast_ifnames != nullptr) {
            for (size_t i = 0; i < options->multicast_ifname_count; ++i) {
                if (options->multicast_ifnames[i] != nullptr &&
                    options->multicast_ifnames[i][0] != '\0') {
                    responder->multicast_ifnames.emplace_back(
                        options->multicast_ifnames[i]);
                }
            }
        }
        if (options->unicast_ifnames != nullptr) {
            for (size_t i = 0; i < options->unicast_ifname_count; ++i) {
                if (options->unicast_ifnames[i] != nullptr &&
                    options->unicast_ifnames[i][0] != '\0') {
                    responder->unicast_ifnames.emplace_back(
                        options->unicast_ifnames[i]);
                }
            }
        }
    }
    if (responder->options.announce_interval_ms == 0) {
        responder->options.announce_interval_ms = kDefaultAnnounceIntervalMs;
    }
    if (responder->options.ttl_seconds == 0) {
        responder->options.ttl_seconds = kDefaultTtlSeconds;
    }

    std::string hostname =
        (options != nullptr && options->hostname != nullptr &&
         options->hostname[0] != '\0')
            ? options->hostname
            : mdns::local_hostname();
    if (hostname.empty()) {
        hostname = "devdserver";
    }
    if (!ends_with_ignore_case(hostname, ".local")) {
        hostname += ".local";
    }
    if (mdns::wire::encode_name(hostname).empty()) {
        hostname = "devdserver.local";
    }
    responder->hostname = hostname;

    bool address_configured = false;
    if (options != nullptr && options->address != nullptr &&
        options->address[0] != '\0') {
        uint8_t bytes[4] = {0};
        if (mdns::parse_ipv4_address(options->address, bytes)) {
            responder->addresses.emplace_back(options->address);
            address_configured = true;
        }
    }
    if (!address_configured) {
        const std::vector<mdns::NetInterface> interfaces =
            mdns::enumerate_ipv4_interfaces();
        for (const auto &iface : interfaces) {
            if (iface.ipv4.empty()) {
                continue;
            }
            /* 未配置 mcast.list 时发布所有接口地址；
             * 配置后发布组播接口与单播接口的地址。 */
            if (!responder->multicast_ifnames.empty() &&
                !interface_matches_any(iface, responder->multicast_ifnames) &&
                !interface_matches_any(iface, responder->unicast_ifnames)) {
                continue;
            }
            responder->addresses.push_back(iface.ipv4);
        }
    }
    if (responder->addresses.empty()) {
        responder->last_error = "no usable IPv4 address";
    }

    return responder;
}

void mdns_responder_destroy(mdns_responder_t *responder) {
    if (responder == nullptr) {
        return;
    }
    mdns_responder_stop(responder);
    delete responder;
    mdns::net_shutdown();
}

int mdns_responder_add_service(mdns_responder_t *responder,
                               const mdns_service_desc_t *desc) {
    if (responder == nullptr || desc == nullptr) {
        return -1;
    }
    if (desc->instance == nullptr || desc->instance[0] == '\0' ||
        desc->service_type == nullptr || desc->service_type[0] == '\0') {
        std::lock_guard<std::mutex> lock(responder->mutex);
        responder->last_error =
            "invalid service description "
            "(instance/service_type must not be empty)";
        return -1;
    }

    PublishedService service;
    service.instance = desc->instance;
    service.service_type = desc->service_type;
    service.fullname = service.instance + "." + service.service_type;
    service.port = desc->port;
    if (desc->txt != nullptr) {
        for (size_t i = 0; i < desc->txt_count; ++i) {
            if (desc->txt[i] != nullptr) {
                service.txt.emplace_back(desc->txt[i]);
            }
        }
    }

    std::lock_guard<std::mutex> lock(responder->mutex);
    if (responder->started) {
        responder->last_error =
            "services must be added before mdns_responder_start";
        return -1;
    }
    if (responder->services.size() >= kMaxServices) {
        responder->last_error = "too many services";
        return -1;
    }
    if (mdns::wire::encode_name(service.fullname).empty()) {
        responder->last_error =
            "invalid service instance/type "
            "(label exceeds 63 bytes or name too long)";
        return -1;
    }
    responder->services.push_back(std::move(service));
    return 0;
}

int mdns_responder_start(mdns_responder_t *responder) {
    if (responder == nullptr) {
        return -1;
    }

    std::lock_guard<std::mutex> lock(responder->mutex);
    if (responder->started) {
        return 0;
    }
    if (responder->services.empty()) {
        responder->last_error = "no services to publish";
        return -1;
    }
    if (responder->addresses.empty()) {
        responder->last_error = "no usable IPv4 address";
        return -1;
    }

    std::string error;
    responder->socket.set_interface_filter(responder->multicast_ifnames,
                                           responder->unicast_ifnames);
    if (!responder->socket.open(error)) {
        responder->last_error = "failed to bind port 5353: " + error;
        return -1;
    }

    /* 诊断：实际用于组播的接口，以及配置中不存在的接口名。 */
    const std::vector<mdns::NetInterface> all_interfaces =
        mdns::enumerate_ipv4_interfaces();
    for (const std::string &name : responder->multicast_ifnames) {
        bool found = false;
        for (const auto &iface : all_interfaces) {
            if (interface_matches(iface, name)) {
                found = true;
                break;
            }
        }
        if (!found) {
            log_message(*responder, DEVD_LOG_WARN,
                        "mcast.list interface not found: " + name);
        }
    }
    for (const std::string &name : responder->unicast_ifnames) {
        bool found = false;
        for (const auto &iface : all_interfaces) {
            if (interface_matches(iface, name)) {
                found = true;
                log_message(*responder, DEVD_LOG_INFO,
                            "unicast-only interface: " + name + " (" +
                                iface.ipv4 + ")");
                break;
            }
        }
        if (!found) {
            log_message(*responder, DEVD_LOG_WARN,
                        "ucast.list interface not found: " + name);
        }
    }
    for (const mdns::NetInterface &iface :
         responder->socket.multicast_interfaces()) {
        std::string text = "multicast interface: " + iface.name;
        if (!iface.ipv4.empty()) {
            text += " (" + iface.ipv4 + ")";
        }
        log_message(*responder, DEVD_LOG_INFO, text);
    }

    responder->running.store(true);
    responder->refresh.store(false);
    try {
        responder->worker = std::thread(worker_loop, std::ref(*responder));
    } catch (const std::exception &ex) {
        responder->running.store(false);
        responder->socket.close();
        responder->last_error =
            std::string("failed to create responder thread: ") + ex.what();
        return -1;
    }

    responder->started = true;
    return 0;
}

void mdns_responder_stop(mdns_responder_t *responder) {
    if (responder == nullptr) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(responder->mutex);
        if (!responder->started) {
            return;
        }
        responder->running.store(false);
    }

    if (responder->worker.joinable()) {
        responder->worker.join();
    }

    /* 发送两次 Goodbye（TTL=0）。 */
    send_announcement(*responder, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    send_announcement(*responder, true);
    responder->socket.close();

    std::lock_guard<std::mutex> lock(responder->mutex);
    responder->started = false;
}

int mdns_responder_refresh(mdns_responder_t *responder) {
    if (responder == nullptr) {
        return -1;
    }
    responder->refresh.store(true);
    return 0;
}

const char *mdns_responder_last_error(mdns_responder_t *responder) {
    if (responder == nullptr) {
        return "";
    }
    return responder->last_error.c_str();
}

const char *mdns_responder_hostname(const mdns_responder_t *responder) {
    if (responder == nullptr) {
        return "";
    }
    return responder->hostname.c_str();
}

size_t mdns_responder_address_count(const mdns_responder_t *responder) {
    return responder != nullptr ? responder->addresses.size() : 0;
}

const char *mdns_responder_address_at(const mdns_responder_t *responder,
                                      size_t index) {
    if (responder == nullptr || index >= responder->addresses.size()) {
        return "";
    }
    return responder->addresses[index].c_str();
}

} // extern "C"
