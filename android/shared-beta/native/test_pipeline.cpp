// SPDX-License-Identifier: GPL-3.0-or-later
#include "multi/preallocated_ring.hpp"
#include "../adaptive_refresh.hpp"
#include <thread>
#include <new>
#include <cstdio>
static std::atomic<unsigned long> allocations{0};
void* operator new(size_t n) {allocations.fetch_add(1);if(void* p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,size_t) noexcept {std::free(p);}
int main() {
    bsdr_multi::SpscRing<uint64_t,7> ring;uint64_t value=0;
    for(uint64_t i=0;i<7;++i)assert(ring.push(i));
    assert(!ring.push(999));for(uint64_t i=0;i<7;++i){assert(ring.pop(value));assert(value==i);}assert(!ring.pop(value));
    allocations=0;
    for(uint64_t i=0;i<1000000;++i){assert(ring.push(i));assert(ring.pop(value) && value==i);}
    assert(allocations==0);
    ring.resetQuiescent();std::atomic<bool> ready{false},begin{false};
    std::thread producer([&]{ready=true;while(!begin.load())std::this_thread::yield();for(uint64_t i=0;i<500000;++i)while(!ring.push(i))std::this_thread::yield();});
    while(!ready.load())std::this_thread::yield();
    allocations=0;begin=true;
    for(uint64_t i=0;i<500000;++i){while(!ring.pop(value))std::this_thread::yield();assert(value==i);}
    producer.join();assert(allocations==0 && ring.size()==0);
    bsdr_multi::ByteRing<8> bytes;unsigned char input[]{0,1,2,3,4,5,6,7};
    assert(bytes.append(input,6));bytes.consume(5);assert(bytes.append(input,7));assert(!bytes.append(input,1));
    unsigned char expected[]{5,0,1,2,3,4,5,6};size_t index=0;
    while(bytes.size()){auto front=bytes.front();for(auto x:front)assert(x==expected[index++]);bytes.consume(front.size());}
    assert(index==8);bytes.clear();assert(bytes.size()==0);
    setenv("BSDR_ADAPTIVE_UI","1",1);AdaptiveRefresh refresh;
    using C=std::chrono::steady_clock;auto t=C::now();assert(refresh.due(t,1,100,24,60));refresh.completed(t,t+std::chrono::milliseconds(1));
    assert(!refresh.due(t+std::chrono::milliseconds(20),1,100,24,60));
    assert(refresh.due(t+std::chrono::milliseconds(70),2,100,24,60));refresh.completed(t+std::chrono::milliseconds(70),t+std::chrono::milliseconds(120));
    assert(!refresh.due(t+std::chrono::milliseconds(130),3,100,24,60));
    refresh.request();assert(refresh.due(t+std::chrono::milliseconds(131),3,100,24,60));
    assert(refresh.due(t+std::chrono::milliseconds(140),3,101,24,60));
    assert(refresh.due(t+std::chrono::milliseconds(400),3,101,24,60));
    std::printf("PASS FIFO/wrap/full/empty; 500000 concurrent transfers; zero steady-state C++ allocations; adaptive dirty/idle/pressure/input/resize\n");
}
