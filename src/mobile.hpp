#pragma once
#include "core.hpp"
#include <chrono>

namespace wt {
using Millis=std::uint64_t;
inline Millis wallMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}
inline constexpr int mobilePort=47821;
inline constexpr Millis expiryMs=8*60*1000;
struct Profile { const wchar_t* name; Kind kind; };
inline constexpr std::array<Profile,5> profiles{{
    {L"红米 K80 Pro",Kind::phone}, {L"小新 Pad Pro 2022",Kind::tablet},
    {L"魅族 20 classic",Kind::phone}, {L"MEIZU 18 Pro",Kind::phone},
    {L"小新 Pad 2024",Kind::tablet}
}};
inline bool privateV4(std::uint32_t ip) { // host order
    return (ip>>24)==10 || (ip>>20)==0xac1 || (ip>>16)==0xc0a8;
}
using Secret=std::array<std::uint8_t,16>;
using Payload=std::array<std::uint8_t,10>;
using Packet=std::array<std::uint8_t,43>;
struct Slot {
    std::optional<Secret> key;
    Millis stamp=0,received=0;
    int level=-1;
    bool charging=false;
    bool update(const Payload& p,Millis now,Millis ticks) {
        Millis t=0;
        for (int i=0;i<8;++i) t=(t<<8)|p[i];
        if (t<=stamp || (t>now?t-now:now-t)>120000 || p[8]>100 || p[9]>1) return false;
        stamp=t;received=ticks;level=p[8];charging=p[9]!=0;
        return true;
    }
    bool expire(Millis ticks) {
        if (level<0 || ticks-received<expiryMs) return false;
        level=-1;
        return true;
    }
    Device row(size_t i,Millis ticks) const {
        Str detail=L"Wi-Fi  ·  ";
        if (level<0) detail+=L"离线";
        else {
            if (charging) detail+=L"充电中  ·  ";
            auto age=(ticks-received)/60000;
            detail+=(age ? std::to_wstring(age)+L" 分钟前" : Str(L"刚刚"));
        }
        return {L"MOBILE-"+std::to_wstring(i+1),profiles[i].name,detail,profiles[i].kind,level};
    }
};
using Slots=std::array<Slot,profiles.size()>;
bool randomBytes(std::uint8_t* data,unsigned size);
bool cryptPacket(bool encrypt,Secret key,Packet& packet,Payload& plain);
bool makeControlPacket(Secret key,std::uint8_t slot,unsigned intervalSeconds,bool force,Packet& wire);
bool processPacket(Slots& slots,Packet& wire,Millis now,Millis ticks);
class ReceiverSocket {
    std::intptr_t fd=-1;
    std::array<std::uint32_t,profiles.size()> peerHost{};
    std::array<std::uint16_t,profiles.size()> peerPort{};
    std::array<size_t,profiles.size()> peerCounts{};
    std::array<std::array<std::uint64_t,64>,profiles.size()> peerDeviceKeys{};
    std::array<bool,profiles.size()> peerValid{};
public:
    ReceiverSocket()=default;
    ReceiverSocket(const ReceiverSocket&)=delete;
    ReceiverSocket& operator=(const ReceiverSocket&)=delete;
    ~ReceiverSocket(){closeSocket();}
    void closeSocket();
    bool openAt(std::uint32_t host);
    bool ready() const {return fd!=-1;}
    bool drain(Slots& slots,Millis ticks);
    void broadcast(const Slots& slots,const Snapshot& snapshot,unsigned intervalSeconds,bool forceRefresh);
};
} // namespace wt
