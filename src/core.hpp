#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cwctype>
#include <optional>
#include <map>
#include <string>
#include <vector>

namespace wt {
using Str = std::wstring;
using Bytes = std::vector<std::uint8_t>;

struct Options {
    int yellow = 30, red = 15, seconds = 60;
    bool headset = true;
    bool yellowSound = false, redSound = false;
    Str yellowRecording, redRecording;
    bool valid() const {
        return red >= 0 && red < yellow && yellow <= 100 && seconds >= 1 && seconds <= 86400;
    }
};

inline int decimal(const Str& s) {
    if (s.empty() || s.size() > 6) return -1;
    int value = 0;
    for (wchar_t c : s) {
        if (c < '0' || c > '9') return -1;
        value = value * 10 + (c - '0');
    }
    return value;
}
enum class Color { normal, yellow, red };
inline bool validLevel(int value) { return value >= 0 && value <= 100; }
inline Color colorFor(int n, const Options& o) {
    if (!validLevel(n)) return Color::normal;
    return n < o.red ? Color::red : n < o.yellow ? Color::yellow : Color::normal;
}
inline int lowerKnown(int a, int b) {
    if (!validLevel(a)) return validLevel(b) ? b : -1;
    return validLevel(b) ? std::min(a, b) : a;
}
inline Str percent(int n) { return validLevel(n) ? std::to_wstring(n) + L"%" : L"—"; }

enum class Kind { mouse, keyboard, headset, other, phone, tablet };
struct Device {
    Str id, name, detail;
    Kind kind = Kind::other;
    int level = -1;
};
inline Str cleanName(Str s) {
    for (auto& c:s) if (c<32 || c==127) c=L' ';
    auto first=s.find_first_not_of(L" 　");
    if (first==Str::npos) return {};
    return s.substr(first,s.find_last_not_of(L" 　")-first+1);
}
struct Snapshot {
    std::vector<Device> devices;
    Str diagnostics;
    Str problem;
    int minimum() const {
        int m = -1;
        for (const auto& d : devices) m = lowerKnown(m, d.level);
        return m;
    }
    template<class Lookup>
    void applyNames(Lookup lookup) {
        for (auto& d:devices) {
            Str alias=cleanName(lookup(d.id));
            if (!alias.empty()) d.name=alias;
        }
    }
    void finish() {
        std::sort(devices.begin(), devices.end(), [](const Device& a, const Device& b){
            if (a.kind != b.kind) return a.kind < b.kind;
            if (a.name != b.name) return a.name < b.name;
            return a.id < b.id;
        });
        // Physical devices with the same display name must stay separate.
        std::map<Str,int> counts,seen;
        for (const auto& d:devices) ++counts[d.name];
        for (auto& d:devices) if (counts[d.name]>1) {
            Str base=d.name;
            do { d.name=base+L" · "+std::to_wstring(++seen[base]); } while (counts.count(d.name));
        }
    }
};
inline Str normalized(const Str& name) {
    Str s;
    for (auto c : name) {
        if (c == ' ' || c == '-' || c == '_' || c == '.' || c == '(' || c == ')') continue;
        s += (c >= 'A' && c <= 'Z') ? wchar_t(c+32) : c;
    }
    return s;
}
inline bool contains(const Str& s, const wchar_t* token) { return s.find(token) != Str::npos; }
inline bool vivo3(const Str& name) {
    auto n = normalized(name);
    return n == L"vivotws3" || n == L"vivotws3pro" || n == L"vivotws3e";
}
inline bool bose35(const Str& name) {
    auto n=normalized(name);
    return n==L"qc35" || n==L"qc35ii" || n==L"qc352" || contains(n,L"boseqc35") || contains(n,L"quietcomfort35");
}
inline Kind classify(const Str& s) {
    Str n=normalized(s);
    if (contains(n,L"tws") || bose35(n) || contains(n,L"buds") || contains(n,L"head") ||
        contains(n,L"airpods") || contains(n,L"耳机")) return Kind::headset;
    if (contains(n,L"keyboard") || contains(n,L"键盘") || contains(n,L"k902") ||
        contains(n,L"r75") || contains(n,L"maidian") || contains(n,L"麦点")) return Kind::keyboard;
    if (contains(n,L"mouse") || contains(n,L"鼠标") || contains(n,L"dragonfly") || contains(n,L"蜻蜓") ||
        contains(n,L"vxev3pro")) return Kind::mouse;
    return Kind::other;
}
inline bool receiverName(const Str& name) {
    auto n = normalized(name);
    // K902Pro is a dual-mode keyboard, not a 2.4 GHz receiver. Do not infer
    // wireless transport from its product name; its Bluetooth link is handled
    // by the Bluetooth device path below.
    for (auto token : {L"24g",L"wireless",L"receiver",L"dongle",L"lightspeed",L"unifying",L"无线",L"接收器",L"r75pro"})
        if (contains(n,token)) return true;
    return false;
}
inline bool k902WiredUsb(const Str& pair, const Str& product) {
    const auto n=normalized(product);
    // 05AC:0256 is the K902Pro USB HID identity from the device diagnostics.
    // The name check also covers firmware/descriptor variants of the same
    // wired-only USB personality. Bluetooth devices never pass through here.
    return pair==L"05AC:0256" || n==L"k902pro" || n==L"maidiank902" || n==L"麦点k902";
}
inline Str displayName(const Str& name) {
    Str n=normalized(name);
    if (n==L"r75pro" || n==L"rkr75pro") return L"RK R75 PRO";
    if (n==L"r75prov2" || n==L"rkr75prov2") return L"RK R75 PRO V2";
    if (n==L"maidiank902" || n==L"麦点k902") return L"MAIDIAN K902";
    if (n==L"vivotws3") return L"vivo TWS 3";
    if (n==L"boseqc35" || n==L"quietcomfort35") return L"Bose QC35";
    return name;
}

struct Link {
    Str name, category;
    std::uint64_t address=0;
    int battery=-1;
    bool connected=false, root=false, le=false, classic=false, liveClassic=false;
};
inline std::optional<Device> connectedDevice(const Str& id,const Link& l) {
    // A stale system property on a paired or service-only node is never a reading.
    if (!l.root || !l.connected) return {};
    Kind kind=classify(l.name+L" "+l.category);
    Str name=displayName(l.name);
    if (name.empty()) name=L"蓝牙设备";
    Str detail=l.le && !l.classic?L"低功耗蓝牙":L"蓝牙";
    if (validLevel(l.battery)) detail+=L"  ·  Windows";
    return Device{id,name,detail,kind,validLevel(l.battery)?l.battery:-1};
}
inline unsigned nextReadMs(unsigned seconds,std::uint64_t elapsedMs) {
    unsigned period=seconds*1000u;
    // A long I/O timeout must not turn into a continuous retry loop.
    return elapsedMs<period ? std::max(200u,period-unsigned(elapsedMs)) : period;
}

// A battery-strength field is meaningful only with a valid logical range.
inline int strength(long long raw, long long lo, long long hi) {
    if (lo < 0 || hi <= lo || raw < lo || raw > hi || hi > 0x7fffffffLL) return -1;
    return int(((raw-lo)*100+(hi-lo)/2)/(hi-lo));
}
enum class Protocol { none, dragonfly, sonix, by, mchoseA7, atkBitmouse };
struct Endpoint {
    unsigned vid=0, pid=0, page=0, usage=0, in=0, out=0, feature=0;
    int inId=-1, outId=-1;
    bool feature11=false;
};
inline Protocol match(const Endpoint& e) {
    const bool raw=e.inId==0 && e.outId==0;
    if (e.vid==0x391d && e.pid==0x1a03 && e.page==0xff01 && e.usage==0x10 &&
        raw && e.in==65 && e.out==65) return Protocol::dragonfly;
    if (e.vid==0x342d && (e.pid==0xe485 || e.pid==0xe487) && e.page==0xff60 &&
        e.usage==0x61 && raw && e.in==33 && e.out==33) return Protocol::sonix;
    if (((e.vid==0x3554 && e.pid==0xfa09) || (e.vid==0x41e4 && e.pid==0x2001)) &&
        (e.page==0xff02 || e.page==0xff04) && e.usage==2 && e.inId==0x13 && e.outId==0x13 &&
        e.in==20 && e.out==20) return Protocol::by;
    if (e.vid==0x5253 && e.pid==0x1021 && e.page==0xff01 && e.feature==65 && e.feature11)
        return Protocol::mchoseA7;
    // ATK / VXE NK NANO NearLink receiver. Its battery channel is distinct
    // from the other collections on this composite receiver: only FF05:0001
    // carries the BITMOUSE report-08 protocol.
    if (e.vid==0x373b && e.pid==0x1216 && e.page==0xff05 && e.usage==0x0001 &&
        e.in==64 && e.out==64 && e.inId==0x08 && e.outId==0x08)
        return Protocol::atkBitmouse;
    return Protocol::none;
}
inline unsigned sum8(const Bytes& b) {
    unsigned sum = 0;
    for (size_t i=0;i+1<b.size();++i) sum += b[i];
    return sum & 255;
}
// Wire format is the Win32 HID buffer including its report-ID byte (even ID zero).
inline Bytes query(Protocol p, bool model=false) {
    if (p==Protocol::dragonfly) { Bytes b(65); b[1]=0x55; b[2]=0x30; return b; }
    if (p==Protocol::sonix) { Bytes b(33); b[1]=0x20; b[2]=1; b.back()=0x21; return b; }
    if (p==Protocol::by) {
        Bytes b(20); b[0]=0x13; b[1]=model?5:0x4a; b[2]=1; b.back()=std::uint8_t(sum8(b)); return b;
    }
    if (p==Protocol::mchoseA7) { Bytes b(65,0xff); b[0]=0x11; b[1]=0xf9; return b; }
    if (p==Protocol::atkBitmouse) {
        // Windows HID buffers include the report-ID byte. The 63-byte
        // BITMOUSE payload starts at index 1; byte 1 is the checksum of
        // bytes 2..63, followed by marker, request length, sequence,
        // target mouse, command and expected reply length.
        Bytes b(64);
        b[0]=0x08; b[2]=0x72; b[3]=0x02; b[5]=0x01; b[6]=0x07; b[7]=0x01;
        unsigned sum=0;
        for (size_t i=2;i<b.size();++i) sum+=b[i];
        b[1]=std::uint8_t(sum & 0xff);
        return b;
    }
    return {};
}
inline bool byFrame(const Bytes& b, unsigned command) {
    return b.size()==20 && b[0]==0x13 && b[1]==command && b[2]==1 && b[3]==0;
}
inline bool rkV2(const Bytes& b) {
    if (!byFrame(b,5)) return false;
    unsigned high=(unsigned(b[5])<<24)|(unsigned(b[6])<<16)|(unsigned(b[7])<<8)|b[8];
    unsigned low=(unsigned(b[9])<<8)|b[10];
    return high==0x03000000 && low==0x0524;
}
inline int levelFrom(Protocol proto, const Bytes& b) {
    if (b.empty() || b==query(proto)) return -1;
    switch(proto) {
    case Protocol::dragonfly:
        return b.size()==65 && b[0]==0 && b[2]==0x30 && b[10]!=1 && b[9]<=100 ? int(b[9]) : -1;
    case Protocol::sonix:
        return b.size()==33 && b[0]==0 && b[1]==0x20 && b[2]==1 && b[3]==0 &&
               b[4]>0 && b[4]<=100 && sum8(b)==b.back() ? int(b[4]) : -1;
    case Protocol::by:
        // A zero from a sleeping receiver is ambiguous. Never turn the icon red for it.
        return byFrame(b,0x4a) && b[5]>0 && b[5]<=100 ? int(b[5]) : -1;
    case Protocol::mchoseA7:
        if (b.size()==65 && b[0]==0x11 && b[1]==0xf9 && b[2]==0xac && b[3]==0xad && (b[13]^255)<=100)
            return b[13]^255;
        return -1;
    case Protocol::atkBitmouse:
        // Reply: 08 72 status sequence target command payload-length payload...
        // The receiver may leave stale bytes after the declared payload, so
        // only byte 7 is battery data. A zero can mean a sleeping mouse and
        // must not be presented as an empty battery.
        return b.size()==64 && b[0]==0x08 && b[1]==0x72 && b[2]!=0xff &&
               b[5]==0x07 && b[6]>=1 && b[7]>0 && b[7]<=100 ? int(b[7]) : -1;
    default: return -1;
    }
}

struct Buds {
    int left=-1,right=-1,box=-1;
    int minimum() const { return lowerKnown(left,lowerKnown(right,box)); }
    Str label() const { return L"左 " + percent(left) + L"   右 " + percent(right) + L"   仓 " + percent(box); }
};
// The two streams can deliver a partial message or several in a single recv().
inline bool popFrame(Bytes& stream, bool vivo, Bytes& frame) {
    if (vivo) {
        auto start=std::find(stream.begin(),stream.end(),0xff);
        stream.erase(stream.begin(),start);
    }
    if (stream.size()<4) return false;
    const size_t n=(vivo?8:4)+stream[3]+(vivo && (stream[2]&1)?1:0);
    if (stream.size()<n) return false;
    frame.assign(stream.begin(),stream.begin()+n);
    stream.erase(stream.begin(),stream.begin()+n);
    return true;
}
inline bool gaia(const Bytes& f, int vendor, int cmd) {
    return f.size()>=8 && f[0]==0xff && f[1]==4 && f[2]==0 && f.size()==size_t(8+f[3]) &&
        f[4]==0 && f[5]==vendor && f[6]==(cmd>>8) && f[7]==(cmd&255);
}
inline Buds vivoBattery(const Bytes& f) {
    if (!gaia(f,0x1b,0x8207) || f[3]<5 || f[8]!=0) return {};
    auto v=[](int n){return validLevel(n)?n:-1;};
    return {v(f[9]),v(f[10]),v(f[11])};
}
inline int boseBattery(const Bytes& f) {
    return f.size()==5 && f[0]==2 && f[1]==2 && f[2]==3 && f[3]==1 && f[4]<=100 ? f[4] : -1;
}
} // namespace wt
