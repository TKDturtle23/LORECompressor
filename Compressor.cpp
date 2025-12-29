//
// Optimized Compressor.cpp
//

#include "Compressor.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <future>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>
#include <algorithm>

#include "BWT/BWT.h"
#include "BE/BigEndian.h"
#include "MTF/MTF.h"
#include "RLE/RLE.h"
#include "HuffmanEncoding/Huffman.h"

// ------------------------------------------------------------
// Bounded parallel for_each
// ------------------------------------------------------------
template<typename F>
void for_each_block(size_t n, size_t max_threads, F&& func)
{
    if (n == 0) return;

    max_threads = std::max<size_t>(1, max_threads);

    std::atomic<size_t> next{0};
    std::vector<std::thread> workers;
    workers.reserve(max_threads);

    for (size_t t = 0; t < max_threads; ++t) {
        workers.emplace_back([&] {
            while (true) {
                size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= n) break;
                func(i);
            }
        });
    }

    for (auto& w : workers) w.join();
}

// ------------------------------------------------------------
// ideal chunk size (unchanged except cleaned formatting)
// ------------------------------------------------------------
size_t ideal_chunk_size(size_t total_input_size_bytes,
                        size_t available_ram_bytes)
{
    if (total_input_size_bytes == 0)
        return 0;

    if (total_input_size_bytes <= 1024 * 1024)
        return total_input_size_bytes;

    const size_t MIN_BLOCK = 256 * 1024;
    const size_t MAX_BLOCK = 64ULL * 1024 * 512; // 32 MB
    const double BWT_MEMORY_MULTIPLIER = 6.0;

    size_t max_under_ram =
        static_cast<size_t>(available_ram_bytes / BWT_MEMORY_MULTIPLIER);

    size_t target = std::min(MAX_BLOCK, max_under_ram);
    target = std::min(target, total_input_size_bytes);

    if (total_input_size_bytes > MIN_BLOCK)
        target = std::max(target, MIN_BLOCK);
    else
        target = total_input_size_bytes;

    const size_t ALIGN = 1ULL * 1024 * 1024;
    if (target > ALIGN)
        target = (target / ALIGN) * ALIGN;

    return target;
}

// ------------------------------------------------------------
// Compress
// ------------------------------------------------------------
std::vector<uint8_t> Compressor::compress(const std::vector<uint8_t>& input,
                                          bool multithreaded)
{
    if (input.empty())
        return {};

    auto block_size = ideal_chunk_size(input.size(), 1024 * 1024);

    // split into blocks
    std::vector<std::vector<uint8_t>> blocks;
    size_t block_remainder = input.size() % block_size;

    for (size_t i = 0; i < input.size() - block_remainder; i += block_size)
        blocks.emplace_back(input.begin() + i, input.begin() + i + block_size);

    if (block_remainder != 0)
        blocks.emplace_back(input.end() - block_remainder, input.end());

    size_t max_threads =
        multithreaded ? std::max<size_t>(1, std::thread::hardware_concurrency() / 2)
                      : 1;

    // --------------------------------------------------------
    // fused per-block pipeline
    // BWT → MTF → RLE
    // --------------------------------------------------------
    struct EncodedBlock {
        std::vector<uint8_t> bytes;
    };

    std::vector<EncodedBlock> encoded_blocks(blocks.size());

    for_each_block(blocks.size(), max_threads, [&](size_t i)
    {
        const auto& src = blocks[i];

        // ------------------ BWT ------------------
        auto bwt = bwt_transform(src);

        std::vector<uint8_t> bwt_buf;
        bwt_buf.reserve(8 + bwt.transformed.size());

        BigEndian::write64(bwt_buf, bwt.primary_index);
        bwt_buf.insert(bwt_buf.end(),
                       bwt.transformed.begin(),
                       bwt.transformed.end());

        // ------------------ MTF ------------------
        auto mtf = mtf_encode(bwt_buf);

        // ------------------ RLE ------------------
        auto rle = RLE::encode(mtf);

        encoded_blocks[i].bytes = std::move(rle);
    });

    // --------------------------------------------------------
    // concatenate blocks and prepend per-block size
    // --------------------------------------------------------
    std::vector<uint8_t> prepared_pre_huffman;

    size_t est = 0;
    for (auto& b : encoded_blocks)
        est += 8 + b.bytes.size();
    prepared_pre_huffman.reserve(est);

    for (auto& blk : encoded_blocks) {
        BigEndian::write64(prepared_pre_huffman, blk.bytes.size());
        prepared_pre_huffman.insert(
            prepared_pre_huffman.end(),
            blk.bytes.begin(),
            blk.bytes.end());
    }

    // --------------------------------------------------------
    // Huffman encode whole stream
    // --------------------------------------------------------
    auto encoded = Huffman::encode(prepared_pre_huffman);

    std::vector<uint8_t> encoded_bytes;
    encoded_bytes.reserve(
        16 + encoded.code_lengths.size() + encoded.data.size());

    BigEndian::write64(encoded_bytes, encoded.bit_count);
    BigEndian::write64(encoded_bytes, prepared_pre_huffman.size());

    encoded_bytes.insert(encoded_bytes.end(),
                         encoded.code_lengths.begin(),
                         encoded.code_lengths.end());

    encoded_bytes.insert(encoded_bytes.end(),
                         encoded.data.begin(),
                         encoded.data.end());

    std::cout << "Compression ratio: "
              << static_cast<double>(encoded_bytes.size()) /
                     static_cast<double>(input.size())
              << std::endl;

    return encoded_bytes;
}

// ------------------------------------------------------------
// Decompress
// ------------------------------------------------------------
std::vector<uint8_t> Compressor::decompress(const std::vector<uint8_t>& input,
                                            bool multithreaded)
{
    if (input.empty())
        return {};

    size_t index = 0;

    auto bit_count = BigEndian::read64(input, index);
    auto size = BigEndian::read64(input, index);

    std::vector<uint8_t> code_lengths(input.begin() + index,
                                      input.begin() + index + 256);
    index += 256;

    std::vector<uint8_t> data(input.begin() + index, input.end());

    auto huffman_decoded =
        Huffman::decode(Huffman::Encoded(code_lengths, bit_count, data), size);

    // --------------------------------------------------------
    // split into stored blocks
    // --------------------------------------------------------
    index = 0;
    std::vector<std::vector<uint8_t>> block_bytes;

    while (index < huffman_decoded.size()) {
        uint64_t block_size_decode =
            BigEndian::read64(huffman_decoded, index);

        if (index + block_size_decode > huffman_decoded.size())
            throw std::runtime_error("Corrupt block size detected");

        block_bytes.emplace_back(
            huffman_decoded.begin() + index,
            huffman_decoded.begin() + index + block_size_decode);

        index += block_size_decode;
    }

    size_t max_threads =
        multithreaded ? std::max<size_t>(1, std::thread::hardware_concurrency() / 2)
                      : 1;

    // --------------------------------------------------------
    // fused reverse pipeline per block
    // RLE⁻¹ → MTF⁻¹ → BWT⁻¹
    // --------------------------------------------------------
    std::vector<std::vector<uint8_t>> per_block_output(block_bytes.size());

    for_each_block(block_bytes.size(), max_threads, [&](size_t i)
    {
        auto& blk = block_bytes[i];

        // -------------- RLE decode --------------
        auto rle = RLE::decode(blk);

        // -------------- MTF decode --------------
        auto mtf = mtf_decode(rle);

        if (mtf.size() < 8)
            throw std::runtime_error("Corrupt block");

        uint64_t primary_index = BigEndian::peek64(mtf, 0);

        std::vector<uint8_t> data(mtf.begin() + 8, mtf.end());

        // -------------- inverse BWT --------------
        per_block_output[i] = bwt_inverse(data, primary_index);
    });

    // --------------------------------------------------------
    // concatenate to final output
    // --------------------------------------------------------
    std::vector<uint8_t> uncompressed_bytes;
    uncompressed_bytes.reserve(size);

    for (auto& v : per_block_output)
        uncompressed_bytes.insert(uncompressed_bytes.end(),
                                  v.begin(), v.end());

    return uncompressed_bytes;
}
