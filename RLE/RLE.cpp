#include "RLE.h"
#include <stdexcept>

namespace {

// Layout:
// [0lllllll]  literal packet, length = 1..127, followed by bytes
// [1rrrrrrr]  run packet,     length = 1..127, followed by 1 byte

constexpr uint8_t RUN_FLAG = 0x80;       // high bit marks run
constexpr uint8_t LEN_MASK = 0x7F;       // low 7 bits are length
constexpr size_t  MAX_LEN = 0x7F;        // 127

} // anonymous namespace

// ------------------------------------
// Encode
// ------------------------------------

std::vector<uint8_t> RLE::encode(const std::vector<uint8_t>& in) {
    std::vector<uint8_t> out;
    out.reserve(in.size());

    size_t i = 0;

    while (i < in.size()) {
        // detect run
        size_t run_len = 1;
        while (i + run_len < in.size()
               && in[i] == in[i + run_len]
               && run_len < MAX_LEN) {
            ++run_len;
        }

        // if useful run (≥3 is typical threshold)
        if (run_len >= 3) {
            uint8_t header = RUN_FLAG | static_cast<uint8_t>(run_len);
            out.push_back(header);
            out.push_back(in[i]);
            i += run_len;
            continue;
        }

        // otherwise emit literal packet
        size_t lit_start = i;
        size_t lit_len = 1;

        while (lit_start + lit_len < in.size() && lit_len < MAX_LEN) {
            // stop literal if a run of >=3 starts
            if (lit_start + lit_len + 2 < in.size() &&
                in[lit_start + lit_len] == in[lit_start + lit_len + 1] &&
                in[lit_start + lit_len] == in[lit_start + lit_len + 2]) {
                break;
            }
            ++lit_len;
        }

        uint8_t header = static_cast<uint8_t>(lit_len);  // top bit = 0
        out.push_back(header);
        out.insert(out.end(),
                   in.begin() + lit_start,
                   in.begin() + lit_start + lit_len);

        i += lit_len;
    }

    return out;
}

// ------------------------------------
// Decode
// ------------------------------------

std::vector<uint8_t> RLE::decode(const std::vector<uint8_t>& in) {
    std::vector<uint8_t> out;

    size_t i = 0;
    while (i < in.size()) {
        uint8_t header = in[i++];
        bool is_run = (header & RUN_FLAG) != 0;
        uint8_t len = header & LEN_MASK;

        if (len == 0)
            throw std::runtime_error("RLE decode: zero-length packet");

        if (is_run) {
            // run packet
            if (i >= in.size())
                throw std::runtime_error("RLE decode: truncated run");

            uint8_t value = in[i++];
            out.insert(out.end(), len, value);
        } else {
            // literal packet
            if (i + len > in.size())
                throw std::runtime_error("RLE decode: truncated literal");

            out.insert(out.end(), in.begin() + i, in.begin() + i + len);
            i += len;
        }
    }

    return out;
}
