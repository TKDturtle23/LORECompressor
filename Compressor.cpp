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
#include <array>
#include <fstream>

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

    const size_t block_count = (input.size() + block_size - 1) / block_size;

    size_t max_threads =
        multithreaded ? std::max<size_t>(1, std::thread::hardware_concurrency() / 2)
                      : 1;

    // --------------------------------------------------------
    // fused per-block pipeline
    // BWT → MTF → RLE
    // --------------------------------------------------------
    struct EncodedBlock { Huffman::Encoded huffman; size_t plain_size = 0; };
    std::vector<EncodedBlock> encoded_blocks(block_count);

    for_each_block(block_count, max_threads, [&](size_t i)
    {
        const size_t begin = i * block_size;
        const size_t end = std::min(input.size(), begin + block_size);
        std::vector<uint8_t> src(input.begin() + begin, input.begin() + end);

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

        // ------------------ RLE + independent Huffman ------------------
        auto rle = RLE::encode(mtf);
        encoded_blocks[i].plain_size = rle.size();
        encoded_blocks[i].huffman = Huffman::encode(rle);
    });

    // CHN2: each block carries its own Huffman table and can be decoded alone.
    std::vector<uint8_t> encoded_bytes;
    encoded_bytes.insert(encoded_bytes.end(), {'C','H','N','2'});
    BigEndian::write64(encoded_bytes, input.size());
    BigEndian::write64(encoded_bytes, block_count);
    for (const auto& block : encoded_blocks) {
        BigEndian::write64(encoded_bytes, block.plain_size);
        BigEndian::write64(encoded_bytes, block.huffman.bit_count);
        BigEndian::write64(encoded_bytes, block.huffman.data.size());
        encoded_bytes.insert(encoded_bytes.end(), block.huffman.code_lengths.begin(), block.huffman.code_lengths.end());
        encoded_bytes.insert(encoded_bytes.end(), block.huffman.data.begin(), block.huffman.data.end());
    }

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

    // New chunked format. The old format is handled below for compatibility.
    if (input.size() >= 20 && input[0] == 'C' && input[1] == 'H' && input[2] == 'N' && input[3] == '2') {
        size_t index = 4;
        const size_t expected_size = BigEndian::read64(input, index);
        const size_t block_count = BigEndian::read64(input, index);
        struct EncodedBlock { size_t plain_size, bit_count; std::vector<uint8_t> lengths, data; };
        std::vector<EncodedBlock> blocks(block_count);
        for (auto& b : blocks) {
            if (index + 24 + 256 > input.size()) throw std::runtime_error("Corrupt chunk header");
            b.plain_size = BigEndian::read64(input, index);
            b.bit_count = BigEndian::read64(input, index);
            const size_t data_size = BigEndian::read64(input, index);
            b.lengths.assign(input.begin() + index, input.begin() + index + 256); index += 256;
            if (data_size > input.size() - index) throw std::runtime_error("Corrupt chunk data");
            b.data.assign(input.begin() + index, input.begin() + index + data_size); index += data_size;
        }
        std::vector<std::vector<uint8_t>> output(block_count);
        const size_t max_threads = multithreaded ? std::max<size_t>(1, std::thread::hardware_concurrency() / 2) : 1;
        for_each_block(block_count, max_threads, [&](size_t i) {
            auto rle = Huffman::decode(Huffman::Encoded(blocks[i].lengths, blocks[i].bit_count, blocks[i].data), blocks[i].plain_size);
            auto mtf = mtf_decode(rle);
            if (mtf.size() < 8) throw std::runtime_error("Corrupt block");
            output[i] = bwt_inverse(std::vector<uint8_t>(mtf.begin() + 8, mtf.end()), BigEndian::peek64(mtf, 0));
        });
        std::vector<uint8_t> result;
        result.reserve(expected_size);
        for (auto& block : output) result.insert(result.end(), block.begin(), block.end());
        if (result.size() != expected_size) throw std::runtime_error("Decompressed size mismatch");
        return result;
    }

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

void Compressor::compress_file_stream(const std::filesystem::path& input_path,
                                      const std::filesystem::path& output_path,
                                      bool multithreaded)
{
    std::ifstream in(input_path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("Cannot open input file: " + input_path.string());
    const uint64_t input_size = static_cast<uint64_t>(in.tellg());
    in.seekg(0);

    std::ofstream out(output_path, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot open output file: " + output_path.string());

    // LORE header: magic, version, regular-file flag, uncompressed size.
    const uint8_t header[] = {'L','O','R','E',1,0,0};
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    std::vector<uint8_t> size_bytes;
    BigEndian::write64(size_bytes, input_size);
    out.write(reinterpret_cast<const char*>(size_bytes.data()), 8);

    constexpr size_t CHUNK = 32ULL * 1024 * 1024;
    std::vector<uint8_t> chunk(CHUNK);
    std::vector<uint8_t> archive_header({'C','H','N','2'});
    BigEndian::write64(archive_header, input_size);
    BigEndian::write64(archive_header, 0); // patched after streaming
    out.write(reinterpret_cast<const char*>(archive_header.data()), 20);
    const std::streampos block_count_pos = 7 + 8 + 4 + 8;
    uint64_t block_count = 0;

    while (in) {
        in.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()));
        const auto count = static_cast<size_t>(in.gcount());
        if (!count) break;
        chunk.resize(count);
        auto encoded = compress(chunk, multithreaded);
        // Skip CHN2 magic, total size, and one-block count; copy its block record.
        if (encoded.size() < 20) throw std::runtime_error("Internal chunk encoding failure");
        out.write(reinterpret_cast<const char*>(encoded.data() + 20),
                  static_cast<std::streamsize>(encoded.size() - 20));
        ++block_count;
        chunk.resize(CHUNK);
    }

    out.seekp(block_count_pos);
    std::vector<uint8_t> count_bytes;
    BigEndian::write64(count_bytes, block_count);
    out.write(reinterpret_cast<const char*>(count_bytes.data()), 8);
    if (!out) throw std::runtime_error("Failed writing streamed archive");
}

void Compressor::decompress_file_stream(const std::filesystem::path& input_path,
                                        const std::filesystem::path& output_path)
{
    std::ifstream in(input_path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open archive: " + input_path.string());
    std::array<uint8_t, 35> header{};
    in.read(reinterpret_cast<char*>(header.data()), header.size());
    if (in.gcount() != static_cast<std::streamsize>(header.size()) ||
        std::string(header.begin(), header.begin() + 4) != "LORE" ||
        std::string(header.begin() + 15, header.begin() + 19) != "CHN2")
        throw std::runtime_error("Unsupported or corrupt streamed archive");

    std::ofstream out(output_path, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot open output file: " + output_path.string());
    uint64_t block_count = 0;
    for (int i = 0; i < 8; ++i) block_count = (block_count << 8) | header[27 + i];

    for (uint64_t block = 0; block < block_count; ++block) {
        std::array<uint8_t, 24> record{};
        in.read(reinterpret_cast<char*>(record.data()), record.size());
        if (in.gcount() != static_cast<std::streamsize>(record.size())) throw std::runtime_error("Truncated chunk record");
        uint64_t plain_size = 0, bit_count = 0, data_size = 0;
        for (int i = 0; i < 8; ++i) plain_size = (plain_size << 8) | record[i];
        for (int i = 0; i < 8; ++i) bit_count = (bit_count << 8) | record[8 + i];
        for (int i = 0; i < 8; ++i) data_size = (data_size << 8) | record[16 + i];
        std::vector<uint8_t> one;
        one.insert(one.end(), {'C','H','N','2'});
        BigEndian::write64(one, plain_size);
        BigEndian::write64(one, 1);
        one.resize(20 + 24 + 256 + data_size);
        std::copy(record.begin(), record.end(), one.begin() + 20);
        in.read(reinterpret_cast<char*>(one.data() + 20 + 24), 256 + data_size);
        if (!in) throw std::runtime_error("Truncated chunk data");
        auto decoded = decompress(one, false);
        out.write(reinterpret_cast<const char*>(decoded.data()), static_cast<std::streamsize>(decoded.size()));
    }
}
