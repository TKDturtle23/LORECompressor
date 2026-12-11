//
// Created by tkdtu on 12/28/2025.
//

#ifndef ESFASDF_COMPRESSOR_H
#define ESFASDF_COMPRESSOR_H
#include <cstdint>
#include <vector>
#include <filesystem>
#include <string>

class Compressor {
public:
    static std::vector<uint8_t> compress(const std::vector<uint8_t>& input,
                                  bool multithreaded = false);

    static std::vector<uint8_t> decompress(const std::vector<uint8_t>& input,
                                    bool multithreaded = false);

    static void compress_file_stream(const std::filesystem::path& input,
                                     const std::filesystem::path& output,
                                     bool multithreaded = false);
    static void decompress_file_stream(const std::filesystem::path& input,
                                       const std::filesystem::path& output);
    static void compress_file_stream(
        const std::filesystem::path& input,
        const std::filesystem::path& output,
        bool multithreaded = false,
        uint8_t type_flag = 0
    );

    static void decompress_file_stream(
        const std::filesystem::path& input,
        const std::filesystem::path& output,
        bool multithreaded = false
    );

};




#endif //ESFASDF_COMPRESSOR_H
