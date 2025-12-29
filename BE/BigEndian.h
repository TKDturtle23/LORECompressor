#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

class BigEndian {
public:
    // Write
    static void write16(std::vector<uint8_t>& out, uint16_t v);
    static void write32(std::vector<uint8_t>& out, uint32_t v);
    static void write64(std::vector<uint8_t>& out, uint64_t v);

    // Read (advances offset, throws on out-of-range)
    static uint16_t read16(const std::vector<uint8_t>& in, size_t& offset);
    static uint32_t read32(const std::vector<uint8_t>& in, size_t& offset);
    static uint64_t read64(const std::vector<uint8_t>& in, size_t& offset);

    static uint16_t peek16(const std::vector<uint8_t>& in, size_t offset);
    static uint32_t peek32(const std::vector<uint8_t>& in, size_t offset);
    static uint64_t peek64(const std::vector<uint8_t>& in, size_t offset);
};
