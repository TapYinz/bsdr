// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstring>
#include <span>
#include <type_traits>
namespace bsdr_multi {
// Exactly one producer and one consumer; only reset while both are quiescent.
template<class T,size_t Capacity> class SpscRing {
    static_assert(Capacity>0 && std::is_trivially_copyable_v<T>);
    static_assert(std::atomic<size_t>::is_always_lock_free);
    alignas(64) std::atomic<size_t> written{0};
    alignas(64) std::atomic<size_t> read{0};
    alignas(64) std::array<T,Capacity> storage{};
public:
    bool push(const T& value) {
        auto w=written.load(std::memory_order_relaxed);
        if(w-read.load(std::memory_order_acquire)>=Capacity)return false;
        storage[w%Capacity]=value;written.store(w+1,std::memory_order_release);return true;
    }
    bool pop(T& value) {
        auto r=read.load(std::memory_order_relaxed);
        if(r==written.load(std::memory_order_acquire))return false;
        value=storage[r%Capacity];read.store(r+1,std::memory_order_release);return true;
    }
    size_t size() const {
        auto r=read.load(std::memory_order_acquire),w=written.load(std::memory_order_acquire);
        return std::min(w-r,Capacity);
    }
    void resetQuiescent() {written.store(0);read.store(0);}
};
// Capture owns both ends. Its existing VFO/lifecycle mutex remains in place.
template<size_t Capacity> class ByteRing {
    std::array<unsigned char,Capacity> storage{};
    size_t first=0,used=0;
public:
    size_t size() const {return used;}
    void clear() {first=used=0;}
    bool append(const unsigned char* data,size_t n) {
        if(n>Capacity-used)return false;
        size_t tail=(first+used)%Capacity,part=std::min(n,Capacity-tail);
        std::memcpy(storage.data()+tail,data,part);std::memcpy(storage.data(),data+part,n-part);used+=n;return true;
    }
    std::span<const unsigned char> front() const {return {storage.data()+first,std::min(used,Capacity-first)};}
    void consume(size_t n) {assert(n<=used);first=(first+n)%Capacity;used-=n;}
};
}
