/*
 * mdns_wire.cpp — DNS 报文编解码实现。
 *
 * 名称压缩（compression pointer）按 RFC 1035 处理，指针偏移以整个报文
 * 为基准；解析过程中对越界、过长名称和指针循环做防护。
 */

#include "mdns_wire.h"

#include <algorithm>
#include <cstring>

namespace mdns {
namespace wire {

namespace {

uint16_t read_u16(const uint8_t *p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t read_u32(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

/* 读取一个（可能被压缩的）DNS 名称。
 * off 输入为名称起始位置，输出为名称之后的偏移（压缩指针只占 2 字节）。 */
bool read_name(const uint8_t *msg, size_t len, size_t &off, std::string &name) {
    size_t pos = off;
    size_t next_pos = 0;
    bool jumped = false;
    size_t total = 0;
    int hops = 0;
    std::string result;

    for (;;) {
        if (pos >= len) {
            return false;
        }
        const uint8_t label_len = msg[pos];
        if (label_len == 0) {
            ++pos;
            if (!jumped) {
                next_pos = pos;
            }
            break;
        }
        if ((label_len & 0xC0) == 0xC0) {
            if (pos + 1 >= len) {
                return false;
            }
            const size_t ptr = (static_cast<size_t>(label_len & 0x3F) << 8) | msg[pos + 1];
            if (ptr >= len) {
                return false;
            }
            if (!jumped) {
                next_pos = pos + 2;
            }
            jumped = true;
            pos = ptr;
            if (++hops > 128) { /* 防止指针循环 */
                return false;
            }
            continue;
        }
        if ((label_len & 0xC0) != 0) { /* 0x40 / 0x80 为保留类型 */
            return false;
        }
        if (pos + 1 + label_len > len) {
            return false;
        }
        total += static_cast<size_t>(label_len) + 1;
        if (total > 255) {
            return false;
        }
        if (!result.empty()) {
            result.push_back('.');
        }
        result.append(reinterpret_cast<const char *>(msg + pos + 1), label_len);
        pos += 1 + label_len;
        if (!jumped) {
            next_pos = pos;
        }
    }

    off = next_pos;
    name.swap(result);
    return true;
}

bool parse_rdata(const uint8_t *msg, size_t len, Record &record,
                 size_t rdata_off, uint16_t rdlen) {
    switch (record.type) {
    case kTypePTR: {
        size_t p = rdata_off;
        return read_name(msg, len, p, record.ptr_name);
    }
    case kTypeSRV: {
        if (rdlen < 6) {
            return false;
        }
        record.srv_priority = read_u16(msg + rdata_off);
        record.srv_weight = read_u16(msg + rdata_off + 2);
        record.srv_port = read_u16(msg + rdata_off + 4);
        size_t p = rdata_off + 6;
        return read_name(msg, len, p, record.srv_target);
    }
    case kTypeA: {
        if (rdlen != 4) {
            return false;
        }
        std::memcpy(record.addr_bytes, msg + rdata_off, 4);
        record.addr_len = 4;
        return true;
    }
    case kTypeAAAA: {
        if (rdlen != 16) {
            return false;
        }
        std::memcpy(record.addr_bytes, msg + rdata_off, 16);
        record.addr_len = 16;
        return true;
    }
    case kTypeTXT: {
        size_t p = 0;
        while (p < rdlen) {
            const uint8_t item_len = msg[rdata_off + p];
            ++p;
            if (p + item_len > rdlen) {
                return false;
            }
            record.txt_items.emplace_back(
                reinterpret_cast<const char *>(msg + rdata_off + p), item_len);
            p += item_len;
        }
        return true;
    }
    default:
        /* 其他类型（NSEC、HINFO、OPT 等）安全跳过。 */
        return true;
    }
}

} // namespace

bool parse_message(const uint8_t *data, size_t len, Message &out) {
    out = Message{};
    if (data == nullptr || len < 12) {
        return false;
    }

    out.id = read_u16(data);
    out.flags = read_u16(data + 2);
    out.is_response = (out.flags & 0x8000) != 0;
    out.authoritative = (out.flags & 0x0400) != 0;

    const uint16_t qdcount = read_u16(data + 4);
    const uint16_t ancount = read_u16(data + 6);
    const uint16_t nscount = read_u16(data + 8);
    const uint16_t arcount = read_u16(data + 10);

    /* 报文中最小的 question 为 5 字节、最小的 RR 为 11 字节，
     * 据此限制计数，避免恶意报文造成长时间循环。 */
    const size_t body = len - 12;
    if (qdcount > body / 5 + 1 ||
        ancount > body / 11 + 1 ||
        nscount > body / 11 + 1 ||
        arcount > body / 11 + 1) {
        return false;
    }

    size_t off = 12;

    for (uint16_t i = 0; i < qdcount; ++i) {
        Question question;
        if (!read_name(data, len, off, question.name) || off + 4 > len) {
            return false;
        }
        question.type = read_u16(data + off);
        const uint16_t klass = read_u16(data + off + 2);
        question.klass = static_cast<uint16_t>(klass & kClassMask);
        question.unicast_response = (klass & kUnicastResponseBit) != 0;
        off += 4;
        out.questions.push_back(std::move(question));
    }

    auto read_records = [&](uint16_t count, std::vector<Record> &records) -> bool {
        for (uint16_t i = 0; i < count; ++i) {
            Record record;
            if (!read_name(data, len, off, record.name) || off + 10 > len) {
                return false;
            }
            record.type = read_u16(data + off);
            const uint16_t klass = read_u16(data + off + 2);
            record.klass = static_cast<uint16_t>(klass & kClassMask);
            record.cache_flush = (klass & kCacheFlushBit) != 0;
            record.ttl = read_u32(data + off + 4);
            const uint16_t rdlen = read_u16(data + off + 8);
            off += 10;
            if (off + rdlen > len) {
                return false;
            }
            if (!parse_rdata(data, len, record, off, rdlen)) {
                return false;
            }
            off += rdlen;
            records.push_back(std::move(record));
        }
        return true;
    };

    return read_records(ancount, out.answers) &&
           read_records(nscount, out.authorities) &&
           read_records(arcount, out.additionals);
}

std::vector<uint8_t> encode_name(const std::string &name) {
    std::vector<uint8_t> encoded;
    encoded.reserve(name.size() + 2);

    size_t start = 0;
    size_t total = 0;
    while (start < name.size()) {
        size_t dot = name.find('.', start);
        if (dot == std::string::npos) {
            dot = name.size();
        }
        const size_t label_len = dot - start;
        if (label_len > 0) {
            if (label_len > 63) {
                return {};
            }
            total += label_len + 1;
            if (total > 255) {
                return {};
            }
            encoded.push_back(static_cast<uint8_t>(label_len));
            encoded.insert(encoded.end(),
                           name.begin() + static_cast<std::ptrdiff_t>(start),
                           name.begin() + static_cast<std::ptrdiff_t>(dot));
        }
        start = dot + 1;
    }
    encoded.push_back(0);
    return encoded;
}

std::vector<uint8_t> build_message(uint16_t flags,
                                   const std::vector<Question> &questions,
                                   const std::vector<OutRecord> &answers,
                                   const std::vector<OutRecord> &authorities,
                                   const std::vector<OutRecord> &additionals) {
    if (questions.size() > 0xFFFF || answers.size() > 0xFFFF ||
        authorities.size() > 0xFFFF || additionals.size() > 0xFFFF) {
        return {};
    }

    std::vector<uint8_t> packet;
    packet.reserve(512);

    auto put_u16 = [&packet](uint16_t value) {
        packet.push_back(static_cast<uint8_t>(value >> 8));
        packet.push_back(static_cast<uint8_t>(value & 0xFF));
    };
    auto put_u32 = [&packet](uint32_t value) {
        packet.push_back(static_cast<uint8_t>(value >> 24));
        packet.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
        packet.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
        packet.push_back(static_cast<uint8_t>(value & 0xFF));
    };

    put_u16(0); /* ID */
    put_u16(flags);
    put_u16(static_cast<uint16_t>(questions.size()));
    put_u16(static_cast<uint16_t>(answers.size()));
    put_u16(static_cast<uint16_t>(authorities.size()));
    put_u16(static_cast<uint16_t>(additionals.size()));

    for (const Question &question : questions) {
        const std::vector<uint8_t> name = encode_name(question.name);
        if (name.empty()) {
            return {};
        }
        packet.insert(packet.end(), name.begin(), name.end());
        put_u16(question.type);
        put_u16(static_cast<uint16_t>(
            question.klass |
            (question.unicast_response ? kUnicastResponseBit : 0)));
    }

    auto write_records = [&](const std::vector<OutRecord> &records) -> bool {
        for (const OutRecord &record : records) {
            const std::vector<uint8_t> name = encode_name(record.name);
            if (name.empty() || record.rdata.size() > 0xFFFF) {
                return false;
            }
            packet.insert(packet.end(), name.begin(), name.end());
            put_u16(record.type);
            put_u16(record.klass);
            put_u32(record.ttl);
            put_u16(static_cast<uint16_t>(record.rdata.size()));
            packet.insert(packet.end(), record.rdata.begin(), record.rdata.end());
        }
        return true;
    };

    if (!write_records(answers) || !write_records(authorities) ||
        !write_records(additionals)) {
        return {};
    }
    return packet;
}

std::vector<uint8_t> build_query(const std::string &name,
                                 uint16_t type,
                                 bool unicast_response) {
    Question question;
    question.name = name;
    question.type = type;
    question.klass = kClassIN;
    question.unicast_response = unicast_response;
    return build_message(0, {question}, {}, {}, {});
}

} // namespace wire
} // namespace mdns
