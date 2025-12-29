#include "BigEndian.h"
#include <stdexcept>

// ------------------ Write ------------------

void BigEndian::write16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void BigEndian::write32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void BigEndian::write64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 7; i >= 0; --i)
        out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}

// ------------------ Read ------------------

uint16_t BigEndian::read16(const std::vector<uint8_t>& in, size_t& offset) {
    if (offset + 2 > in.size())
        throw std::runtime_error("BigEndian::read16: out of range");

    uint16_t v = (static_cast<uint16_t>(in[offset]) << 8) |
                 (static_cast<uint16_t>(in[offset + 1]));

    offset += 2;
    return v;
}

uint32_t BigEndian::read32(const std::vector<uint8_t>& in, size_t& offset) {
    if (offset + 4 > in.size())
        throw std::runtime_error("BigEndian::read32: out of range");

    uint32_t v = (static_cast<uint32_t>(in[offset]) << 24) |
                 (static_cast<uint32_t>(in[offset + 1]) << 16) |
                 (static_cast<uint32_t>(in[offset + 2]) << 8) |
                 (static_cast<uint32_t>(in[offset + 3]));

    offset += 4;
    return v;
}

uint64_t BigEndian::read64(const std::vector<uint8_t>& in, size_t& offset) {
    if (offset + 8 > in.size())
        throw std::runtime_error("BigEndian::read64: out of range");

    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
        v = (v << 8) | static_cast<uint64_t>(in[offset + i]);

    offset += 8;
    return v;
}

uint16_t BigEndian::peek16(const std::vector<uint8_t> &in, size_t offset) {
    if (offset + 2 > in.size())
        throw std::runtime_error("BigEndian::read16: out of range");

    uint16_t v = (static_cast<uint16_t>(in[offset]) << 8) |
                 (static_cast<uint16_t>(in[offset + 1]));

    return v;
}

uint32_t BigEndian::peek32(const std::vector<uint8_t> &in, size_t offset) {
    if (offset + 4 > in.size())
        throw std::runtime_error("BigEndian::read32: out of range");

    uint32_t v = (static_cast<uint32_t>(in[offset]) << 24) |
                 (static_cast<uint32_t>(in[offset + 1]) << 16) |
                 (static_cast<uint32_t>(in[offset + 2]) << 8) |
                 (static_cast<uint32_t>(in[offset + 3]));

    return v;
}

uint64_t BigEndian::peek64(const std::vector<uint8_t> &in, size_t offset) {
    if (offset + 8 > in.size())
        throw std::runtime_error("BigEndian::peek64: out of range");

    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
        v = (v << 8) | static_cast<uint64_t>(in[offset + i]);

    return v;
}
