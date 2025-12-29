#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace Huffman {

    struct Encoded {
        Encoded(std::vector<uint8_t> code_lengths, const size_t bit_count, std::vector<uint8_t> data) : code_lengths(std::move(code_lengths)), bit_count(bit_count), data(std::move(data)) {}
        Encoded() = default;
        std::vector<uint8_t> code_lengths; // 256 entries
        std::vector<uint8_t> data;         // packed bits
        size_t bit_count = 0;              // number of valid bits
    };

    // Compress arbitrary bytes
    Encoded encode(const std::vector<uint8_t>& input);

    // Decompress back to original bytes
    std::vector<uint8_t> decode(const Encoded& encoded, size_t output_size);
}