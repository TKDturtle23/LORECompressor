#include <vector>
#include <cstdint>
#include <algorithm>
#include <cstring>
#include "BWT.h"

using Byte = uint8_t;


// ---------------------------
// Fast suffix array for cyclic BWT
// ---------------------------
static std::vector<int> suffix_array_cyclic(const std::vector<Byte>& s) {
    int n = (int)s.size();
    std::vector<int> sa(n), r(n), tmp(n);

    // initial ranks
    for (int i = 0; i < n; i++) {
        sa[i] = i;
        r[i] = s[i];
    }

    for (int k = 1; k < n; k <<= 1) {
        // radix/counting sort based on 2nd key then 1st key
        std::vector<int> cnt(std::max(256, n), 0);

        // sort by second key (rank[i + k])
        for (int i = 0; i < n; i++)
            cnt[i + k < n ? r[i + k] : 0]++;
        for (int i = 1; i < cnt.size(); i++)
            cnt[i] += cnt[i - 1];
        for (int i = n - 1; i >= 0; i--) {
            int second_key = sa[i] + k < n ? r[sa[i] + k] : 0;
            tmp[--cnt[second_key]] = sa[i];
        }

        // sort by first key (rank[i])
        std::fill(cnt.begin(), cnt.end(), 0);
        for (int i = 0; i < n; i++)
            cnt[r[i]]++;
        for (int i = 1; i < cnt.size(); i++)
            cnt[i] += cnt[i - 1];
        for (int i = n - 1; i >= 0; i--) {
            int first_key = r[tmp[i]];
            sa[--cnt[first_key]] = tmp[i];
        }

        // re-rank
        tmp[sa[0]] = 0;
        for (int i = 1; i < n; i++) {
            int a = sa[i - 1], b = sa[i];
            tmp[b] = tmp[a] + (r[a] != r[b] || r[(a + k) % n] != r[(b + k) % n]);
        }
        r = tmp;

        if (r[sa[n - 1]] == n - 1)
            break;
    }

    return sa;
}

// ---------------------------
// BWT transform
// ---------------------------
BWTResult bwt_transform(const std::vector<Byte>& data) {
    size_t n = data.size();
    if (n == 0) return {{}, 0};

    auto sa = suffix_array_cyclic(data);

    std::vector<Byte> last(n);
    size_t primary = 0;

    for (size_t i = 0; i < n; i++) {
        int j = sa[i];
        last[i] = data[(j + n - 1) % n];
        if (j == 0) primary = i;
    }

    return {last, primary};
}

// ---------------------------
// Inverse BWT
// ---------------------------
std::vector<Byte> bwt_inverse(const std::vector<Byte>& last_column,
                              size_t primary_index) {
    size_t n = last_column.size();
    if (n == 0) return {};

    std::vector<size_t> count(256, 0);
    for (Byte c : last_column)
        ++count[c];

    std::vector<size_t> cum(256, 0);
    size_t sum = 0;
    for (int i = 0; i < 256; ++i) {
        cum[i] = sum;
        sum += count[i];
    }

    std::vector<size_t> lf(n);
    std::vector<size_t> occ(256, 0);

    for (size_t i = 0; i < n; ++i) {
        Byte c = last_column[i];
        lf[i] = cum[c] + occ[c];
        occ[c]++;
    }

    std::vector<Byte> result(n);
    size_t idx = primary_index;

    for (size_t k = n; k-- > 0;) {
        Byte c = last_column[idx];
        result[k] = c;
        idx = lf[idx];
    }

    return result;
}
