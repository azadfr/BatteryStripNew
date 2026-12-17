#include "../src/mobile.hpp"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace wt;
int main() {
    Secret key{};
    for (size_t i=0;i<key.size();++i) key[i]=std::uint8_t(i);
    Slots slots{};
    for (auto& s:slots) s.key=key;
    Packet report{'W','T','1','R',1};
    Payload p{0,0,0,0,0,1,2,3,99,1};
    assert(cryptPacket(true,key,report,p));
    // Fixed AES-GCM fixture also exercises the Windows CNG backend on Windows.
    const std::array<std::uint8_t,26> expected{0x49,0xd6,0x87,0x53,0x99,0x9a,0xa4,0x8f,0x80,0x88,0x04,0xe8,0x66,0x68,0x1a,0xd1,0x0c,0x1a,0x9c,0x95,0x8f,0xc0,0x0f,0xc3,0x79,0xf5};
    assert(std::equal(expected.begin(),expected.end(),report.begin()+17));
    constexpr Millis stamp=0x010203;
    for (size_t i=0;i<report.size();++i) {
        Packet bad=report;
        bad[i]^=1;
        assert(!processPacket(slots,bad,stamp,0));
    }
    slots[0].key.reset();
    assert(!processPacket(slots,report,stamp,0));
    slots[0].key=Secret{};
    assert(!processPacket(slots,report,stamp,0));
    slots[0].key=key;
    Packet copy=report;
    assert(processPacket(slots,copy,stamp,1));
    assert(!processPacket(slots,report,stamp,2));
    assert(!processPacket(slots,copy,stamp,2));
    Payload decoded{};
    assert(cryptPacket(false,key,copy,decoded) && decoded==p);
    Packet control{};
    assert(makeControlPacket(key,3,75,true,control));
    assert(control[0]=='W' && control[1]=='T' && control[2]=='1' && control[3]=='C' && control[4]==3);
    Payload command{};
    assert(cryptPacket(false,key,control,command));
    assert(command[0]==1 && command[1]==1 && command[2]==0 && command[3]==0 &&
           command[4]==0 && command[5]==75 && command[6]==0 && command[9]==0);
    assert(!makeControlPacket(key,3,0,true,control));
    assert(!makeControlPacket(key,6,75,true,control));
    std::puts("PASS  authenticated reports, refresh controls, invalid keys, replay and corruption");
    std::fflush(stdout);
#ifdef WT_LOOPBACK_TEST
    for (auto& s:slots) {s=Slot{};s.key=key;}
    ReceiverSocket listener;
    assert(listener.openAt(0x7f000001));
    std::puts("READY");
    std::fflush(stdout);
    Snapshot snapshot;
    snapshot.devices.push_back({L"TEST-DEVICE",L"Test device",L"2.4 GHz",Kind::mouse,55});
    for (int n=0;n<1500 && !slots.back().stamp;++n) {
        if (listener.drain(slots,100)) listener.broadcast(slots,snapshot,75,true);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    for (size_t i=0;i<slots.size();++i) {
        assert(slots[i].level==int(i*25));
        assert(slots[i].charging==bool(i%2));
    }
#endif
}
