//
// Created by tkdtu on 12/28/2025.
//

#ifndef ESFASDF_BWT_H
#define ESFASDF_BWT_H
#include <vector>


using Byte = uint8_t;

// ---------------------------
// Forward BWT
// ---------------------------
struct BWTResult {
    std::vector<Byte> transformed;
    size_t primary_index;
};

BWTResult bwt_transform(const std::vector<Byte>& data) ;

// ---------------------------
// Inverse BWT
// ---------------------------
std::vector<Byte> bwt_inverse(const std::vector<Byte>& last_column,
                              size_t primary_index);


#endif //ESFASDF_BWT_H