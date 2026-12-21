// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>

// P25 uses a systematic, least-significant-bit-first representation.
// A perfect binary Golay code has exactly 2048 error masks of weight <= 3,
// one for each possible 11-bit syndrome. Build the inverse map once.
namespace bsdr_fec {
inline unsigned check(unsigned data) {
    unsigned r = data & 4095;
    for (int n = 0; n < 12; ++n)
        r = (r >> 1) ^ ((r & 1) ? 0x571u : 0u);
    return r;
}
inline unsigned syndrome(unsigned bits) {
    return check(bits) ^ ((bits >> 12) & 2047);
}
struct Corrections {
    std::array<unsigned,2048> mask{};
    Corrections() {
        // Index zero represents an omitted bit.
        for (unsigned a = 1; a <= (1u << 22); a <<= 1)
            for (unsigned b = a >> 1; ; b >>= 1) {
                for (unsigned c = b >> 1; ; c >>= 1) {
                    unsigned pattern = a | b | c;
                    mask[syndrome(pattern)] = pattern;
                    if (!c) break;
                }
                if (!b) break;
            }
    }
};
inline int reported_count(unsigned mask) {
    int weight = __builtin_popcount(mask);
    // The receiver's soft-decision metric counts dispersed patterns one lower.
    if (weight < 2) return weight;
    unsigned long long doubled = mask | ((unsigned long long)mask << 23);
    for (int start = 0; start < 23; ++start)
        if (__builtin_popcount((doubled >> start) & 2047) == weight) return weight;
    return weight - 1;
}
inline int unpack(const char *p, int n) {
    if (!p) return -1;
    int result = 0;
    for (int i = 0; i < n; ++i) {
        if (p[i] != 0 && p[i] != 1) return -1;
        result |= p[i] << i;
    }
    return result;
}
inline void pack(char *p, unsigned value, int n) {
    for (int i = 0; i < n; ++i) p[i] = (value >> i) & 1;
}
}
class DSDGolay24 {
    static void encode(const char *bits, char *out, int n) {
        int value = bsdr_fec::unpack(bits,n);
        if (!out || value < 0) return;
        unsigned data = unsigned(value) << (12-n);
        unsigned parity = bsdr_fec::check(data);
        bsdr_fec::pack(out, parity | (__builtin_parity(data ^ parity) << 11),12);
    }
    static int decode(char *bits, const char *parity, int *count, int n) {
        if (!count) return 1;
        *count = 0;
        int value = bsdr_fec::unpack(bits,n), p = bsdr_fec::unpack(parity,12);
        if (value < 0 || p < 0) return 1;
        static const bsdr_fec::Corrections table;
        unsigned raw = (unsigned(value) << (12-n)) | (unsigned(p) << 12);
        unsigned error = table.mask[bsdr_fec::syndrome(raw)];
        unsigned corrected = raw ^ error;
        *count = bsdr_fec::reported_count(error);
        // Preserve the receiver's acceptance rule for the shortened word.
        if (__builtin_parity(corrected) && (corrected & 63)) return 1;
        bsdr_fec::pack(bits, corrected >> (12-n),n);
        return 0;
    }
public:
    static void encode_6(const char *b,char *p) { encode(b,p,6); }
    static void encode_12(const char *b,char *p) { encode(b,p,12); }
    static int decode_6(char *b,const char *p,int *c) { return decode(b,p,c,6); }
    static int decode_12(char *b,const char *p,int *c) { return decode(b,p,c,12); }
};
