#include "Huffman.h"
#include <queue>
#include <array>
#include <stdexcept>
#include <algorithm>

namespace {

struct Node {
    uint32_t freq;
    int symbol;            // -1 if internal
    Node* left;
    Node* right;

    Node(uint32_t f, int s, Node* l=nullptr, Node* r=nullptr)
        : freq(f), symbol(s), left(l), right(r) {}
};

struct Cmp {
    bool operator()(const Node* a, const Node* b) const {
        return a->freq > b->freq;
    }
};

struct Code {
    uint32_t bits = 0;
    uint8_t  len  = 0;
};

// Recursively compute code lengths
void build_lengths(Node* n, uint8_t depth, std::array<uint8_t,256>& lens) {
    if (!n) return;
    if (n->symbol >= 0) {
        lens[n->symbol] = depth ? depth : 1;  // at least length 1
        return;
    }
    build_lengths(n->left,  depth+1, lens);
    build_lengths(n->right, depth+1, lens);
}

// Build canonical codes from code lengths
std::array<Code,256> make_canonical(const std::array<uint8_t,256>& lens) {
    std::array<Code,256> table{};

    // 1) Count how many codes for each length
    std::array<uint32_t,33> bl_count{};
    for (uint8_t l: lens)
        if (l) bl_count[l]++;

    // 2) Determine first code for each length
    std::array<uint32_t,33> next_code{};
    uint32_t code = 0;
    for (int bits = 1; bits <= 32; ++bits) {
        code = (code + bl_count[bits-1]) << 1;
        next_code[bits] = code;
    }

    // 3) Assign canonical codes
    for (int s = 0; s < 256; ++s) {
        uint8_t len = lens[s];
        if (!len) continue;
        table[s].len = len;
        table[s].bits = next_code[len]++;
    }

    return table;
}

} // anonymous namespace

// -----------------------------------------------------------
// ENCODE
// -----------------------------------------------------------

Huffman::Encoded Huffman::encode(const std::vector<uint8_t>& input) {
    if (input.empty())
        return {};

    // 1) frequency table
    std::array<uint32_t,256> freq{};
    for (uint8_t b: input)
        freq[b]++;

    // 2) priority queue build
    std::priority_queue<Node*, std::vector<Node*>, Cmp> pq;

    for (int i = 0; i < 256; ++i) {
        if (freq[i])
            pq.push(new Node(freq[i], i));
    }

    // edge case: single symbol
    if (pq.size() == 1) {
        Node* only = pq.top(); pq.pop();
        Node* root = new Node(only->freq, -1, only, nullptr);
        pq.push(root);
    }

    // 3) build tree
    while (pq.size() > 1) {
        Node* a = pq.top(); pq.pop();
        Node* b = pq.top(); pq.pop();
        pq.push(new Node(a->freq + b->freq, -1, a, b));
    }

    Node* root = pq.top();

    // 4) compute code lengths per symbol
    std::array<uint8_t,256> lengths{};
    build_lengths(root, 0, lengths);

    // 5) canonical code table
    auto codes = make_canonical(lengths);

    // 6) output struct
    Encoded out;
    out.code_lengths.assign(lengths.begin(), lengths.end());

    // 7) bit packing
    std::vector<uint8_t>& bits = out.data;
    bits.clear();
    bits.push_back(0);

    size_t bitpos = 0;

    auto push_bit = [&](int bit){
        if (bitpos == 8) {
            bits.push_back(0);
            bitpos = 0;
        }
        if (bit) bits.back() |= (1u << (7 - bitpos));
        bitpos++;
    };

    for (uint8_t b: input) {
        Code c = codes[b];
        for (int i = c.len - 1; i >= 0; --i)
            push_bit((c.bits >> i) & 1);
        out.bit_count += c.len;
    }

    return out;
}

// -----------------------------------------------------------
// DECODE
// -----------------------------------------------------------

std::vector<uint8_t> Huffman::decode(const Encoded& enc, size_t output_size) {
    if (output_size == 0)
        return {};

    if (enc.code_lengths.size() != 256)
        throw std::runtime_error("Huffman decode: invalid code length table");

    // rebuild canonical codes
    std::array<uint8_t,256> lengths{};
    std::copy(enc.code_lengths.begin(), enc.code_lengths.end(), lengths.begin());
    auto codes = make_canonical(lengths);

    // build fast decode table (reverse map: code -> symbol)
    struct Entry { uint32_t code; uint8_t len; uint8_t sym; };
    std::vector<Entry> table;

    for (int s = 0; s < 256; ++s) {
        if (!codes[s].len) continue;
        table.push_back({codes[s].bits, codes[s].len, static_cast<uint8_t>(s)});
    }

    // bit reader
    const auto& data = enc.data;
    size_t total_bits = enc.bit_count;

    auto get_bit = [&](size_t idx)->int{
        size_t byte = idx / 8;
        size_t off  = idx % 8;
        if (byte >= data.size())
            return 0;
        return (data[byte] >> (7 - off)) & 1;
    };

    std::vector<uint8_t> out;
    out.reserve(output_size);

    size_t bit_index = 0;

    while (out.size() < output_size && bit_index < total_bits) {
        uint32_t current = 0;

        for (int len = 1; len <= 32; ++len) {
            current = (current << 1) | get_bit(bit_index++);
            // try to match
            for (const auto& e : table) {
                if (e.len == len && e.code == current) {
                    out.push_back(e.sym);
                    goto matched;
                }
            }
        }
        throw std::runtime_error("Huffman decode: invalid code");
    matched:
        continue;
    }

    if (out.size() != output_size)
        throw std::runtime_error("Huffman decode: size mismatch");

    return out;
}
