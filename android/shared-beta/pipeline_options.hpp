// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
namespace bsdr_pipeline {
inline bool flag(const char* name) {const char* value=std::getenv(name);return value && !std::strcmp(value,"1");}
inline bool buffers() {static const bool value=flag("BSDR_PREALLOC_BUFFERS");return value;}
inline bool adaptive() {static const bool value=flag("BSDR_ADAPTIVE_UI");return value;}
inline std::atomic<unsigned long long> renders{},skips{},iqDrops{},pcmDrops{},iqPeak{},pcmPeak{},growths{},compactedBytes{};
inline bool statistics() {static const bool value=std::getenv("BSDR_PIPELINE_STATS_DIR")!=nullptr;return value;}
inline void add(std::atomic<unsigned long long>& value,unsigned long long n=1) {if(statistics())value.fetch_add(n,std::memory_order_relaxed);}
inline void peak(std::atomic<unsigned long long>& value,unsigned long long n) {
    if(!statistics())return;
    auto old=value.load(std::memory_order_relaxed);
    while(old<n && !value.compare_exchange_weak(old,n,std::memory_order_relaxed)){}
}
inline void initialize() {
    static const bool initialized=[] {
        if(statistics())std::atexit([] {
            const char* dir=std::getenv("BSDR_PIPELINE_STATS_DIR");if(!dir)return;
            char path[4096];int n=std::snprintf(path,sizeof path,"%s/%ld.json",dir,static_cast<long>(getpid()));
            if(n<0 || static_cast<size_t>(n)>=sizeof path)return;
            if(FILE* f=std::fopen(path,"w")) {
                std::fprintf(f,"{\"adaptive\":%s,\"buffers\":%s,\"renders\":%llu,\"skips\":%llu,\"iq_dropped_blocks\":%llu,\"pcm_dropped_blocks\":%llu,\"iq_peak_bytes\":%llu,\"pcm_peak_blocks\":%llu,\"iq_capacity_growths\":%llu,\"iq_compacted_bytes\":%llu}\n",
                    adaptive()?"true":"false",buffers()?"true":"false",renders.load(),skips.load(),iqDrops.load(),pcmDrops.load(),iqPeak.load(),pcmPeak.load(),growths.load(),compactedBytes.load());
                std::fclose(f);
            }
        });return true;
    }();(void)initialized;
}
}
