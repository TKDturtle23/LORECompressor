//
// Created by tkdtu on 12/28/2025.
//

#ifndef ESFASDF_MTF_H
#define ESFASDF_MTF_H
#include <cstdint>
#include <vector>


// --------------------
// Move-To-Front encode
// --------------------
std::vector<uint8_t> mtf_encode(const std::vector<uint8_t>& input);
// ----------------------
// Move-To-Front decode
// ----------------------
std::vector<uint8_t> mtf_decode(const std::vector<uint8_t>& input);

#endif //ESFASDF_MTF_H