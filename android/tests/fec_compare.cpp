// SPDX-License-Identifier: GPL-3.0-or-later
// Compile against the unmodified, pinned decoder headers for local regression only.
#define DSDGolay24 Reference
#include <dsd-neo/fec/Golay24.hpp>
#undef DSDGolay24
#include "../fec/Golay24.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
extern "C" unsigned long long edacs_bch(unsigned long long);
extern "C" unsigned long long reference_bch(unsigned long long);
int main() {
    for (unsigned i=0;i<4096;i++) {
        unsigned long long x = (i * 2654435761ULL) & 0xfffffff;
        assert(edacs_bch(x)==reference_bch(x));
    }
    for (int n : {6,12}) {
        auto encode = n==6 ? DSDGolay24::encode_6 : DSDGolay24::encode_12;
        auto reference = n==6 ? Reference::encode_6 : Reference::encode_12;
        auto decode = n==6 ? DSDGolay24::decode_6 : DSDGolay24::decode_12;
        auto oracle = n==6 ? Reference::decode_6 : Reference::decode_12;
        char a[12]={},b[12]={},p[12],q[12];
        for (int i=0;i<(1<<n);i++) {
            bsdr_fec::pack(a,i,n);
            encode(a,p);
            reference(a,q);
            assert(!memcmp(p,q,12));
        }
        // All syndromes and both overall parity states for representative payloads.
        for (unsigned x=0;x<64;++x) for(unsigned y=0;y<4096;++y) {
            bsdr_fec::pack(a,(x*317)&4095,n);
            memcpy(b,a,12);
            bsdr_fec::pack(p,y,12);
            int e,f;
            int result=decode(a,p,&e), expected=oracle(b,p,&f);
            if(result!=expected || e!=f || memcmp(a,b,n)) {
                printf("n=%d x=%u y=%u result=%d/%d count=%d/%d\n",n,x,y,result,expected,e,f);
                return 1;
            }
        }
    }
    puts("PASS 4096 EDACS frames, 4160 Golay encodes and 524288 decodes");
}
