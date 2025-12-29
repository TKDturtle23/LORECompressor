//
// Created by tkdtu on 12/28/2025.
//

#ifndef ESFASDF_COMPRESSOR_H
#define ESFASDF_COMPRESSOR_H
#include <cstdint>
#include <vector>
#include <filesystem>

class Compressor {
public:
    static std::vector<uint8_t> compress(const std::vector<uint8_t>& input,
                                  bool multithreaded = false);

    static std::vector<uint8_t> decompress(const std::vector<uint8_t>& input,
                                    bool multithreaded = false);


};




#endif //ESFASDF_COMPRESSOR_H
