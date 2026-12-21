// SPDX-License-Identifier: GPL-3.0-or-later
#include <dsd-neo/protocol/edacs/edacs_bch.h>

// Systematic shortened (40,28) code. Divide the padded payload by
// x^12 + x^10 + x^8 + x^5 + x^4 + x^3 + 1 over GF(2).
unsigned long long edacs_bch(unsigned long long payload) {
    const unsigned long long frame = (payload & 0xfffffffULL) << 12;
    unsigned long long remainder = frame;
    for (int shift = 27; shift >= 0; --shift)
        if (remainder & (0x1000ULL << shift))
            remainder ^= 0x1539ULL << shift;
    return frame | remainder;
}
