// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <sys/socket.h>
namespace bsdr_multi {
constexpr uint32_t magic=0x42534452;
enum class Kind:uint32_t {Status=1,Grant,Pcm,Quit,Squelch,Record,Listen,Policy};
struct Call {uint32_t target=0,source=0;int32_t state=6,slot=0;};
struct Packet {
    uint32_t tag=magic;Kind kind=Kind::Status;
    uint32_t frequency=0,target=0,source=0,wacn=0,system=0,nac=0,rfss=0,site=0;
    uint32_t good=0,bad=0,frames=0,phase=1,slot=0,count=0;
    uint32_t enabled=0,encrypted=0;
    uint64_t sequence=0;
    double ccTime=0;
    Call calls[2]{};
    char text[160]{};
    int16_t pcm[160]{};
};
inline bool sendPacket(int fd,const Packet& packet) {
    return send(fd,&packet,sizeof packet,MSG_DONTWAIT|MSG_NOSIGNAL)==sizeof packet;
}
int workerMain(int argc,char** argv);
}
