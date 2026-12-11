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

void pack_folder(const fs::path& root, std::ostream& out) {
    constexpr size_t BUFFER_SIZE = 1024 * 1024 * 1024; // 1 GiB

    std::vector<uint8_t> buffer(BUFFER_SIZE);

    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file())
            continue;

        fs::path rel_path = fs::relative(entry.path(), root);
        std::string rel_utf8 = rel_path.generic_string();

        std::cout << "Packing file: " << entry.path() << '\n';

        // Write relative path length (big-endian uint32).
        uint32_t path_length = static_cast<uint32_t>(rel_utf8.size());

        uint8_t path_header[4] = {
            static_cast<uint8_t>(path_length >> 24),
            static_cast<uint8_t>(path_length >> 16),
            static_cast<uint8_t>(path_length >> 8),
            static_cast<uint8_t>(path_length)
        };

        out.write(reinterpret_cast<const char*>(path_header), 4);
        out.write(rel_utf8.data(), static_cast<std::streamsize>(rel_utf8.size()));

        // Get file size.
        uint64_t file_size = fs::file_size(entry.path());

        uint8_t size_header[8];

        for (int i = 7; i >= 0; --i) {
            size_header[7 - i] =
                static_cast<uint8_t>(file_size >> (i * 8));
        }

        out.write(reinterpret_cast<const char*>(size_header), 8);

        // Stream file contents.
        std::ifstream file(entry.path(), std::ios::binary);

        if (!file)
            throw std::runtime_error(
                "Cannot open file: " + entry.path().string()
            );

        while (file) {
            file.read(
                reinterpret_cast<char*>(buffer.data()),
                static_cast<std::streamsize>(buffer.size())
            );

            std::streamsize bytes_read = file.gcount();

            if (bytes_read > 0) {
                out.write(
                    reinterpret_cast<const char*>(buffer.data()),
                    bytes_read
                );
            }
        }

        if (!file.eof())
            throw std::runtime_error(
                "Error reading file: " + entry.path().string()
            );

        if (!out)
            throw std::runtime_error("Error writing packed folder");
    }
}


void unpack_to_folder(
    std::istream& in,
    const std::filesystem::path& out_root)
{
    constexpr size_t BUFFER_SIZE = 1024 * 1024 * 1024;

    std::vector<uint8_t> buffer(BUFFER_SIZE);

    fs::create_directories(out_root);

    while (true) {
        // A clean EOF is valid only between entries.
        if (in.peek() == std::char_traits<char>::eof()) {
            if (in.eof())
                break;

            throw std::runtime_error("Error reading folder archive");
        }

        // Read path length.
        uint8_t path_header[4];

        in.read(reinterpret_cast<char*>(path_header), 4);

        if (!in)
            throw std::runtime_error("Truncated path header");

        uint32_t path_length =
            (uint32_t(path_header[0]) << 24) |
            (uint32_t(path_header[1]) << 16) |
            (uint32_t(path_header[2]) << 8) |
            uint32_t(path_header[3]);

        if (path_length == 0 || path_length > 1024 * 1024)
            throw std::runtime_error("Invalid path length");

        // Read relative path.
        std::string relative_path(path_length, '\0');

        in.read(
            relative_path.data(),
            static_cast<std::streamsize>(path_length)
        );

        if (!in)
            throw std::runtime_error("Truncated folder path");

        fs::path rel(relative_path);

        // Prevent absolute paths and directory traversal.
        if (rel.is_absolute() || rel.has_root_name() ||
            rel.has_root_directory())
            throw std::runtime_error("Invalid archive path");

        for (const auto& component : rel) {
            if (component == "..")
                throw std::runtime_error("Archive path traversal detected");
        }

        // Read file size.
        uint8_t size_header[8];

        in.read(reinterpret_cast<char*>(size_header), 8);

        if (!in)
            throw std::runtime_error("Truncated file size");

        uint64_t file_size = 0;

        for (uint8_t byte : size_header)
            file_size = (file_size << 8) | byte;

        fs::path full_path = out_root / rel;

        fs::create_directories(full_path.parent_path());

        std::ofstream file(
            full_path,
            std::ios::binary | std::ios::trunc
        );

        if (!file)
            throw std::runtime_error(
                "Cannot create file: " + full_path.string()
            );

        std::cout << "Extracting: " << relative_path << '\n';

        // Copy file contents directly to disk.
        uint64_t remaining = file_size;

        while (remaining > 0) {
            const size_t amount = static_cast<size_t>(
                std::min<uint64_t>(remaining, buffer.size())
            );

            in.read(
                reinterpret_cast<char*>(buffer.data()),
                static_cast<std::streamsize>(amount)
            );

            if (in.gcount() != static_cast<std::streamsize>(amount))
                throw std::runtime_error("Truncated file contents");

            file.write(
                reinterpret_cast<const char*>(buffer.data()),
                static_cast<std::streamsize>(amount)
            );

            if (!file)
                throw std::runtime_error("Failed writing extracted file");

            remaining -= amount;
        }
    }
}

// --- main ---

int main(int argc, char* argv[]) {
    if (argc < 4) {
        std::cout
            << "Usage:\n"
            << argv[0]
            << " <compress|decompress> <input> <output> [--no-mt]\n";

        return 1;
    }

    const std::string mode = argv[1];

    const fs::path input = argv[2];
    const fs::path output = argv[3];

    bool multithreaded = true;

    if (argc > 4 && std::string(argv[4]) == "--no-mt")
        multithreaded = false;

    // Temporary files are placed beside the output.
    fs::path temp = output;
    temp += ".euclase_tmp";

    try {
        if (mode == "compress") {
            if (fs::is_regular_file(input)) {
                Compressor::compress_file_stream(
                    input,
                    output,
                    multithreaded,
                    0
                );
            }
            else if (fs::is_directory(input)) {
                try {
                    {
                        std::ofstream packed(
                            temp,
                            std::ios::binary | std::ios::trunc
                        );

                        if (!packed)
                            throw std::runtime_error(
                                "Cannot create temporary folder archive"
                            );

                        pack_folder(input, packed);

                        packed.flush();

                        if (!packed)
                            throw std::runtime_error(
                                "Failed packing folder"
                            );
                    }

                    Compressor::compress_file_stream(
                        temp,
                        output,
                        multithreaded,
                        1
                    );

                    fs::remove(temp);
                }
                catch (...) {
                    std::error_code ec;
                    fs::remove(temp, ec);
                    throw;
                }
            }
            else {
                throw std::runtime_error("Invalid input path");
            }

            std::cout << "Compression complete: "
                      << output << '\n';
        }
        else if (mode == "decompress") {
            // Inspect archive type.
            std::ifstream probe(input, std::ios::binary);

            if (!probe)
                throw std::runtime_error("Cannot open archive");

            uint8_t header[35]{};

            probe.read(
                reinterpret_cast<char*>(header),
                sizeof(header)
            );

            if (probe.gcount() != sizeof(header))
                throw std::runtime_error("Invalid or truncated archive");

            if (std::string(
                    reinterpret_cast<char*>(header), 4) != "LORE" ||
                std::string(
                    reinterpret_cast<char*>(header + 15), 4) != "CHN2")
            {
                throw std::runtime_error("Unsupported archive format");
            }

            const uint8_t type_flag = header[6];

            probe.close();

            if (type_flag == 0) {
                Compressor::decompress_file_stream(
                    input,
                    output,
                    multithreaded
                );
            }
            else if (type_flag == 1) {
                try {
                    Compressor::decompress_file_stream(
                        input,
                        temp,
                        multithreaded
                    );

                    std::ifstream packed(temp, std::ios::binary);

                    if (!packed)
                        throw std::runtime_error(
                            "Cannot open temporary folder data"
                        );

                    unpack_to_folder(packed, output);

                    packed.close();

                    fs::remove(temp);
                }
                catch (...) {
                    std::error_code ec;
                    fs::remove(temp, ec);
                    throw;
                }
            }
            else {
                throw std::runtime_error("Unknown archive type");
            }

            std::cout << "Decompression complete: "
                      << output << '\n';
        }
        else {
            throw std::runtime_error("Unknown mode: " + mode);
        }
    }
    catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }

    return 0;
}
