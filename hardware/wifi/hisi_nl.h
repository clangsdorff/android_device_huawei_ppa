//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace hisi {

class AttrBuf {
  public:
    void put(uint16_t type, const void* data, size_t len);
    void putU8(uint16_t type, uint8_t v) { put(type, &v, sizeof(v)); }
    void putU16(uint16_t type, uint16_t v) { put(type, &v, sizeof(v)); }
    void putU32(uint16_t type, uint32_t v) { put(type, &v, sizeof(v)); }
    const std::vector<uint8_t>& bytes() const { return buf_; }
    size_t size() const { return buf_.size(); }

  private:
    std::vector<uint8_t> buf_;
};

// 1 found, 0 absent, -1 malformed. Nested and byte order flags are masked off the type.
int findAttr(const uint8_t* p, size_t len, uint16_t type, const uint8_t** data, size_t* data_len);

// Walks a sequence of attributes. Returns false on a malformed sequence.
template <typename F>
bool forEachAttr(const uint8_t* p, size_t len, F&& f);

struct McastGroup {
    std::string name;
    uint32_t id;
};

class GenlSocket {
  public:
    GenlSocket() = default;
    GenlSocket(const GenlSocket&) = delete;
    GenlSocket& operator=(const GenlSocket&) = delete;
    ~GenlSocket() { close(); }

    int open(int recv_timeout_ms);
    void close();
    int fd() const { return fd_; }

    // Sends one request and waits for the ack. payload receives the attributes of the first
    // data message of the given type (without the genl header). Returns 0 or -errno.
    int transact(uint16_t type, uint8_t cmd, const AttrBuf& attrs, std::vector<uint8_t>* payload);

    int resolveFamily(const char* name, uint16_t* id, std::vector<McastGroup>* groups);
    int joinGroup(uint32_t group);

  private:
    int fd_ = -1;
    uint32_t seq_ = 0;
    std::mutex mu_;
    std::vector<uint8_t> rx_;
};

template <typename F>
bool forEachAttr(const uint8_t* p, size_t len, F&& f) {
    while (len >= 4) {
        uint16_t nla_len;
        uint16_t nla_type;
        __builtin_memcpy(&nla_len, p, 2);
        __builtin_memcpy(&nla_type, p + 2, 2);
        if (nla_len < 4 || nla_len > len) return false;
        f(static_cast<uint16_t>(nla_type & 0x3fff), p + 4, static_cast<size_t>(nla_len) - 4);
        const size_t step = (static_cast<size_t>(nla_len) + 3) & ~static_cast<size_t>(3);
        if (step >= len) break;
        p += step;
        len -= step;
    }
    return true;
}

}  // namespace hisi
