#pragma once

#include <cstdint>
#include <vector>

namespace RLE {

    // Encode input into RLE packets
    std::vector<uint8_t> encode(const std::vector<uint8_t>& in);

    // Decode RLE packets back into original bytes
    std::vector<uint8_t> decode(const std::vector<uint8_t>& in);
}
