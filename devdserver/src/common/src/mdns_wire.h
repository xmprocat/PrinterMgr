/*
 * mdns_wire.h — DNS 报文（RFC 1035）编解码，供 mDNS 使用。
 *
 * 只处理 mDNS 设备发现需要的记录类型：
 *   PTR / SRV / TXT / A / AAAA，其余类型安全跳过。
 *
 * 该文件不依赖任何平台网络头文件，便于单独测试。
 */

#ifndef MDNS_WIRE_H
#define MDNS_WIRE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mdns {
namespace wire {

enum RecordType : uint16_t {
    kTypeA = 1,
    kTypeNS = 2,
    kTypeCNAME = 5,
    kTypePTR = 12,
    kTypeHINFO = 13,
    kTypeTXT = 16,
    kTypeAAAA = 28,
    kTypeSRV = 33,
    kTypeNSEC = 47,
    kTypeANY = 255
};

constexpr uint16_t kClassIN = 1;
constexpr uint16_t kClassMask = 0x7FFF;
constexpr uint16_t kUnicastResponseBit = 0x8000;
constexpr uint16_t kCacheFlushBit = 0x8000;

struct Question {
    std::string name;
    uint16_t type = 0;
    uint16_t klass = kClassIN;
    bool unicast_response = false;
};

struct Record {
    std::string name;
    uint16_t type = 0;
    uint16_t klass = kClassIN;
    bool cache_flush = false;
    uint32_t ttl = 0;

    /* PTR */
    std::string ptr_name;

    /* SRV */
    uint16_t srv_priority = 0;
    uint16_t srv_weight = 0;
    uint16_t srv_port = 0;
    std::string srv_target;

    /* A / AAAA：原始地址字节 */
    uint8_t addr_bytes[16] = {0};
    uint8_t addr_len = 0;

    /* TXT：逐条字符串（wire 中的 length-prefixed strings） */
    std::vector<std::string> txt_items;
};

struct Message {
    uint16_t id = 0;
    uint16_t flags = 0;
    bool is_response = false;
    bool authoritative = false;
    std::vector<Question> questions;
    std::vector<Record> answers;
    std::vector<Record> authorities;
    std::vector<Record> additionals;
};

/* 构造响应报文时使用的资源记录。rdata 为已序列化的原始数据。 */
struct OutRecord {
    std::string name;
    uint16_t type = 0;
    uint16_t klass = kClassIN;
    uint32_t ttl = 0;
    std::vector<uint8_t> rdata;
};

/* 将点分名称编码为 DNS wire 格式（不压缩）。失败返回空 vector。 */
std::vector<uint8_t> encode_name(const std::string &name);

/* 解析完整 DNS 报文。任何结构性错误都会返回 false（丢弃整包）。 */
bool parse_message(const uint8_t *data, size_t len, Message &out);

/* 构造 DNS 报文（不压缩名称）。ID 固定为 0。
 * flags 例：查询 0x0000，响应 0x8400（QR=1 + AA=1）。 */
std::vector<uint8_t> build_message(uint16_t flags,
                                   const std::vector<Question> &questions,
                                   const std::vector<OutRecord> &answers,
                                   const std::vector<OutRecord> &authorities,
                                   const std::vector<OutRecord> &additionals);

/* 构造单问题 DNS 查询报文（ID=0，标准查询）。name 为点分名称。 */
std::vector<uint8_t> build_query(const std::string &name,
                                 uint16_t type,
                                 bool unicast_response = false);

} // namespace wire
} // namespace mdns

#endif /* MDNS_WIRE_H */
