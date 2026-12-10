#include <cstdint>
#include <iostream>
#include <vector>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include "Compressor.h"
#include "BE/BigEndian.h"

namespace fs = std::filesystem;

// --- utilities ---
std::vector<uint8_t> read_all_bytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open file: " + p.string());
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), {});
}

void write_file_bytes(const std::string& path, const std::vector<uint8_t>& data) {
    std::ofstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Failed to open file for writing: " + path);
    file.write(reinterpret_cast<const char*>(data.data()), data.size());
    if (!file)
        throw std::runtime_error("Failed to write all bytes to file: " + path);
}

void write_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((v >> 24) & 0xFF);
    out.push_back((v >> 16) & 0xFF);
    out.push_back((v >> 8) & 0xFF);
    out.push_back(v & 0xFF);
}

void write_u64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 7; i >= 0; --i)
        out.push_back((v >> (i * 8)) & 0xFF);
}

uint32_t read_u32(const std::vector<uint8_t>& v, size_t& i) {
    uint32_t r =
        (uint32_t(v[i]) << 24) |
        (uint32_t(v[i + 1]) << 16) |
        (uint32_t(v[i + 2]) << 8) |
        (uint32_t(v[i + 3]));
    i += 4;
    return r;
}

uint64_t read_u64(const std::vector<uint8_t>& v, size_t& i) {
    uint64_t r = 0;
    for (int b = 0; b < 8; ++b) r = (r << 8) | v[i + b];
    i += 8;
    return r;
}
/*
 * path_length      uint32_t
 * path             char[path_length]
 * file_data_length uint64_t
 * data             uint8_t[file_data_length]
 **/
std::vector<uint8_t> pack_folder(const fs::path& root) {
    std::vector<uint8_t> out;

    // Recursively iterate through all files in the folder
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;

        // Compute the relative path to preserve folder structure
        fs::path rel_path = fs::relative(entry.path(), root);
        std::string rel_utf8 = rel_path.generic_string();

        // Read the file contents
        auto data = read_all_bytes(entry.path());

        // Write the length of the relative path (4 bytes)
        write_u32(out, static_cast<uint32_t>(rel_utf8.size()));

        // Write the relative path itself
        out.insert(out.end(), rel_utf8.begin(), rel_utf8.end());

        // Write the length of the file data (8 bytes)
        write_u64(out, static_cast<uint64_t>(data.size()));

        // Write the file data
        out.insert(out.end(), data.begin(), data.end());
    }

    return out;
}

void unpack_to_folder(const std::vector<uint8_t>& bytes, const fs::path& out_root) {
    size_t i = 0;

    while (i < bytes.size()) {
        // Read the length of the relative path
        uint32_t path_len = read_u32(bytes, i);

        // Read the relative path
        std::string rel_path(bytes.begin() + i, bytes.begin() + i + path_len);
        i += path_len;

        // Read the file size
        uint64_t file_size = read_u64(bytes, i);

        // Read the file data
        std::vector<uint8_t> file_bytes(bytes.begin() + i, bytes.begin() + i + file_size);
        i += file_size;

        // Construct the full path and create directories if needed
        fs::path full_path = out_root / fs::path(rel_path);
        fs::create_directories(full_path.parent_path());

        // Write the file data to disk
        std::ofstream f(full_path, std::ios::binary);
        f.write(reinterpret_cast<const char*>(file_bytes.data()), file_bytes.size());
    }
}

// --- main ---
int main(int argc, char* argv[]) {
    if (argc < 4) {
        std::cout << "Usage:\n"
                  << argv[0] << " <compress|decompress> <input path> <output path> [--no-mt]\n";
        return 1;
    }

    std::string mode = argv[1];
    fs::path input(argv[2]);
    fs::path output(argv[3]);
    bool multithread = true;
    if (argc > 4 && std::string(argv[4]) == "--no-mt") multithread = false;

    try {
        if (mode == "compress") {
            if (fs::is_regular_file(input)) {
                Compressor::compress_file_stream(input, output, multithread);
                std::cout << "Compression complete: " << output << "\n";
                return 0;
            }
            std::vector<uint8_t> to_compress;
            if (fs::is_directory(input)) {
                to_compress = pack_folder(input);
            } else {
                to_compress = read_all_bytes(input);
            }

            auto compressed = Compressor::compress(to_compress, multithread);

            // LORE header
            std::vector<uint8_t> file;
            // LORE header
            file.push_back('L'); file.push_back('O'); file.push_back('R'); file.push_back('E');
            file.push_back(1); // major
            file.push_back(0); // minor
            file.push_back(fs::is_directory(input) ? 1 : 0); // type: folder=1, file=0
            BigEndian::write64(file, to_compress.size());
            file.insert(file.end(), compressed.begin(), compressed.end());

            write_file_bytes(output.string(), file);

            std::cout << "Compression complete: " << output << "\n";

        } else if (mode == "decompress") {
            std::ifstream probe(input, std::ios::binary);
            probe.seekg(15);
            char chunk_magic[4]{};
            probe.read(chunk_magic, 4);
            probe.seekg(6);
            char probe_type_flag{};
            probe.read(&probe_type_flag, 1);
            if (probe_type_flag == 0 && std::string(chunk_magic, 4) == "CHN2") {
                Compressor::decompress_file_stream(input, output);
                std::cout << "Decompression complete: File restored at " << output << "\n";
                return 0;
            }
            auto lore_bytes = read_all_bytes(input.string());

            if (lore_bytes.size() < 11 ||
                lore_bytes[0] != 'L' || lore_bytes[1] != 'O' || lore_bytes[2] != 'R' || lore_bytes[3] != 'E')
                throw std::runtime_error("Invalid LORE file");

            size_t index = 6; // skip 'LORE' + version
            uint8_t type_flag = lore_bytes[index++]; // 0=file, 1=folder
            uint64_t uncompressed_size = BigEndian::read64(lore_bytes, index);

            std::vector<uint8_t> compressed(lore_bytes.begin() + index, lore_bytes.end());
            auto decompressed = Compressor::decompress(compressed, multithread);

            if (type_flag == 1) {
                unpack_to_folder(decompressed, output);
                std::cout << "Decompression complete. Folder restored at " << output << "\n";
            } else {
                write_file_bytes(output.string(), decompressed);
                std::cout << "Decompression complete. File restored at " << output << "\n";
            }

        } else {
            throw std::runtime_error("Unknown mode: " + mode);
        }

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
