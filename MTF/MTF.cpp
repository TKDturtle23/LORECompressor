#include <vector>
#include <cstdint>
#include <algorithm>

// --------------------
// Move-To-Front encode
// --------------------
std::vector<uint8_t> mtf_encode(const std::vector<uint8_t>& input)
{
    // initial symbol table 0..255
    std::vector<uint8_t> table(256);
    for (int i = 0; i < 256; ++i) table[i] = static_cast<uint8_t>(i);

    std::vector<uint8_t> output;
    output.reserve(input.size());

    for (uint8_t c : input)
    {
        // find the index of c
        auto it = std::find(table.begin(), table.end(), c);
        uint8_t index = static_cast<uint8_t>(it - table.begin());

        output.push_back(index);

        // move symbol to front
        table.erase(it);
        table.insert(table.begin(), c);
    }

    return output;
}

// ----------------------
// Move-To-Front decode
// ----------------------
std::vector<uint8_t> mtf_decode(const std::vector<uint8_t>& input)
{
    // initial symbol table 0..255
    std::vector<uint8_t> table(256);
    for (int i = 0; i < 256; ++i) table[i] = static_cast<uint8_t>(i);

    std::vector<uint8_t> output;
    output.reserve(input.size());

    for (uint8_t index : input)
    {
        // fetch symbol at index
        uint8_t c = table[index];
        output.push_back(c);

        // move symbol to front
        table.erase(table.begin() + index);
        table.insert(table.begin(), c);
    }

    return output;
}
