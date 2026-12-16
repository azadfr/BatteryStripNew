#include "win.hpp"
#include <winsock2.h>
#include <ws2bth.h>
#include <bluetoothapis.h>
#include <bluetoothleapis.h>
#include <cstring>

namespace wt {
namespace {
// devquery.h is not shipped with some MinGW-w64 releases. Keep its Win32 ABI local.
struct Key { DEVPROPKEY key; int store; PCWSTR locale; };
struct Prop { Key key; DEVPROPTYPE type; ULONG bytes; const void* data; };
struct Object { int type; PCWSTR id; ULONG count; const Prop* props; };
static_assert(sizeof(void*)==8 && sizeof(Key)==32 && sizeof(Prop)==48 && sizeof(Object)==32);
using Links=std::map<Str,Link>;
template<class T> T proc(HMODULE mod,const char* name) {
    FARPROC p=GetProcAddress(mod,name);
    T f=nullptr;
    static_assert(sizeof(f)==sizeof(p));
    std::memcpy(&f,&p,sizeof(f)); return f;
}
bool containers(Links& links) {
    using Query=HRESULT(WINAPI*)(int,ULONG,ULONG,const Key*,ULONG,const void*,ULONG*,const Object**);
    using Release=void(WINAPI*)(ULONG,const Object*);
    HMODULE dll=GetModuleHandleW(L"cfgmgr32.dll");
    if (!dll) return false;
    auto get=proc<Query>(dll,"DevGetObjects");
    auto release=proc<Release>(dll,"DevFreeObjects");
    if (!get || !release) return false;
    const Key keys[]={{DEVPKEY_DeviceContainer_IsConnected,0,nullptr},
                      {DEVPKEY_DeviceContainer_Category,0,nullptr},
                      {DEVPKEY_DeviceContainer_FriendlyName,0,nullptr},
                      {batteryLife,0,nullptr}};
    const Object* list=nullptr;
    ULONG count=0;
    if (FAILED(get(2,0,4,keys,0,nullptr,&count,&list))) return false;
    for (ULONG i=0;i<count;i++) {
        if (!list[i].id) continue;
        auto& l=links[upper(list[i].id)];
        for (ULONG j=0;j<list[i].count;j++) {
            auto& p=list[i].props[j];
            if (!p.data || !p.bytes) continue;
            auto id=p.key.key.pid;
            if (id==10 && p.type==DEVPROP_TYPE_BYTE && p.bytes==1) {
                auto level=*static_cast<const BYTE*>(p.data);
                if (level<=100) l.battery=level;
            }
            if (id==55 && p.type==DEVPROP_TYPE_BOOLEAN)
                l.connected=*static_cast<const BYTE*>(p.data)!=0;
            if ((id==90 || id==12288) && (p.type==DEVPROP_TYPE_STRING || p.type==DEVPROP_TYPE_STRING_LIST)) {
                Str s(static_cast<const wchar_t*>(p.data),p.bytes/sizeof(wchar_t));
                while (!s.empty() && !s.back()) s.pop_back();
                if (id==90) l.category=s;
                else l.name=s;
            }
        }
    }
    if (list) release(count,list);
    return true;
}
void collectNodes(Links& links,const wchar_t* enumerator) {
    const ULONG flags=CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
    ULONG n=0;
    if (CM_Get_Device_ID_List_SizeW(&n,enumerator,flags)!=CR_SUCCESS || n<2) return;
    std::vector<wchar_t> ids(n+2);
    if (CM_Get_Device_ID_ListW(enumerator,ids.data(),n,flags)!=CR_SUCCESS) return;
    for (wchar_t* p=ids.data();*p;p+=wcslen(p)+1) {
        DEVINST dev=0;
        if (CM_Locate_DevNodeW(&dev,p,CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS) continue;
        auto cid=containerID(dev);
        if (cid.empty()) continue;
        Str path=upper(p);
        const bool le=path.find(L"BTHLE\\DEV_")==0;
        const bool classic=path.find(L"BTHENUM\\DEV_")==0;
        auto& l=links[cid];
        int percent=systemBattery(dev);
        if (validLevel(percent) && (!validLevel(l.battery) || le || classic)) l.battery=percent;
        if (!le && !classic) continue;
        l.root=true;
        l.le|=le;
        l.classic|=classic;
        DEVPROP_BOOLEAN connected=0;
        if (property(dev,DEVPKEY_DeviceContainer_IsConnected,DEVPROP_TYPE_BOOLEAN,connected) && connected)
            l.connected=true;
        auto name=stringProperty(dev,DEVPKEY_Device_FriendlyName);
        if (name.empty()) name=stringProperty(dev,DEVPKEY_Device_BusReportedDeviceDesc);
        if (!name.empty() && (classic || l.name.empty())) l.name=name;
        if (!l.address || classic) {
            auto digits=path.substr(path.find(L"DEV_")+4,12);
            if (digits.size()==12 && digits.find_first_not_of(L"0123456789ABCDEF")==Str::npos)
                l.address=wcstoull(digits.c_str(),nullptr,16);
        }
    }
}
void liveClassic(Links& links) {
    BLUETOOTH_DEVICE_SEARCH_PARAMS q{};
    q.dwSize=sizeof(q); q.fReturnConnected=TRUE; // no inquiry, never initiate pairing
    BLUETOOTH_DEVICE_INFO d{};
    d.dwSize=sizeof(d);
    auto search=BluetoothFindFirstDevice(&q,&d);
    if (!search) return;
    do {
        if (!d.fConnected) continue;
        auto it=std::find_if(links.begin(),links.end(),[&](const auto& pair){
            return pair.second.root && pair.second.address==d.Address.ullLong;
        });
        Link& l=it!=links.end()?it->second:links[L"live-"+std::to_wstring(d.Address.ullLong)];
        l.connected=l.root=l.classic=l.liveClassic=true;
        l.address=d.Address.ullLong;
        if (*d.szName) l.name=d.szName;
    } while (BluetoothFindNextDevice(search,&d));
    BluetoothFindDeviceClose(search);
}

constexpr GUID serviceUUID(unsigned short id) {
    return {id,0x0000,0x1000,{0x80,0x00,0x00,0x80,0x5f,0x9b,0x34,0xfb}};
}
int readGatt(const Str& path) {
    Handle h(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr));
    if (!h) return -1;
    BTH_LE_GATT_CHARACTERISTIC chars[32]{};
    USHORT n=0;
    if (FAILED(BluetoothGATTGetCharacteristics(h.h,nullptr,32,chars,&n,0)) || n>32) return -1;
    for (USHORT i=0;i<n;i++) {
        auto& id=chars[i].CharacteristicUuid;
        if (!chars[i].IsReadable || !(id.IsShortUuid?id.Value.ShortUuid==0x2a19:id.Value.LongUuid==serviceUUID(0x2a19))) continue;
        BTH_LE_GATT_CHARACTERISTIC_VALUE value{};
        USHORT used=0;
        if (SUCCEEDED(BluetoothGATTGetCharacteristicValue(h.h,&chars[i],sizeof(value),&value,&used,
                   BLUETOOTH_GATT_FLAG_FORCE_READ_FROM_DEVICE)) && value.DataSize==1 && value.Data[0]<=100)
            return value.Data[0];
    }
    return -1;
}

// Only query headphones that the classic Bluetooth stack reports as connected.
struct Radio {
    WSADATA info{};
    bool started=WSAStartup(MAKEWORD(2,2),&info)==0;
    SOCKET s=started?socket(AF_BTH,SOCK_STREAM,BTHPROTO_RFCOMM):INVALID_SOCKET;
    ULONGLONG end=GetTickCount64()+2300;
    ~Radio(){ if(s!=INVALID_SOCKET) closesocket(s); if(started) WSACleanup(); }
    bool ready(bool write) {
        auto now=GetTickCount64();
        if (now>=end) return false;
        long ms=long(end-now);
        timeval tv{ms/1000,(ms%1000)*1000};
        fd_set f{},err{};
        FD_SET(s,&f); FD_SET(s,&err);
        return select(0,write?nullptr:&f,write?&f:nullptr,&err,&tv)>0 && !FD_ISSET(s,&err);
    }
    bool open(ULONGLONG address,bool vivo) {
        if (s==INVALID_SOCKET) return false;
        u_long mode=1;
        if (ioctlsocket(s,FIONBIO,&mode)!=0) return false;
        SOCKADDR_BTH dst{};
        dst.addressFamily=AF_BTH; dst.btAddr=address;
        if (vivo) dst.serviceClassId=GUID{0x837,0xd102,0x11e1,{0x9b,0x23,0,2,0x5b,0,0xa5,0xa5}};
        else dst.port=8;
        if (connect(s,reinterpret_cast<sockaddr*>(&dst),sizeof(dst))==0) return true;
        if (WSAGetLastError()!=WSAEWOULDBLOCK || !ready(true)) return false;
        int err=0,n=sizeof(err);
        return getsockopt(s,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&err),&n)==0 && !err;
    }
    bool request(const Bytes& data) {
        for (size_t i=0;i<data.size();) {
            if (!ready(true)) return false;
            int n=send(s,reinterpret_cast<const char*>(data.data()+i),int(data.size()-i),0);
            if (n<=0) return false;
            i+=size_t(n);
        }
        return true;
    }
};
void headsetBattery(const Link& l, Device& d,HANDLE stop) {
    bool vivo=vivo3(l.name);
    if ((!vivo && !bose35(l.name)) || !l.address || !l.liveClassic) return;
    Radio radio;
    if (!radio.open(l.address,vivo)) return;
    if (vivo) {
        if (!radio.request({0xff,4,0,0,0,0x0a,3,0})) return;
    } else {
        if (!radio.request({0,1,1,0,2,2,1,0})) return;
    }
    Bytes stream,frame;
    bool sent=false;
    while (WaitForSingleObject(stop,0)!=WAIT_OBJECT_0 && radio.ready(false)) {
        std::uint8_t data[512];
        int n=recv(radio.s,reinterpret_cast<char*>(data),sizeof(data),0);
        if (n<=0) return;
        stream.insert(stream.end(),data,data+n);
        while (popFrame(stream,vivo,frame)) {
            if (vivo && !sent && gaia(frame,0x0a,0x8300)) {
                if (!radio.request({0xff,4,0,0,0,0x1b,2,7})) return;
                sent=true;
            } else if (vivo && sent) {
                auto b=vivoBattery(frame);
                if (validLevel(b.minimum())) {
                    d.level=b.minimum(); d.detail=L"蓝牙  ·  "+b.label(); return;
                }
            } else if (!vivo && validLevel(boseBattery(frame))) {
                d.level=boseBattery(frame); d.detail=L"蓝牙  ·  Bose"; return;
            }
        }
    }
}
} // namespace

void readBluetooth(PollContext& c) {
    Links links;
    bool ok=containers(links);
    c.snapshot.diagnostics+=ok?L"蓝牙连接状态  Windows 设备容器 + 经典蓝牙\r\n":L"容器查询不可用，部分低功耗蓝牙设备可能缺失\r\n";
    for (const auto& [id,l]:links)
        if (l.connected && validLevel(l.battery)) c.reportedByContainer[id]=l.battery;
    for (auto e : {L"BTHENUM",L"BTHLE",L"BTHLEDEVICE",L"BTHHFENUM",L"BTHHFPAUDIO",L"BTHA2DP"})
        collectNodes(links,e);
    liveClassic(links);
    for (auto& [id,l] : links) {
        if (c.stopping()) return;
        auto row=connectedDevice(id,l);
        if (!row) continue;
        auto& d=*row;
        if (c.opt.headset && !validLevel(d.level)) headsetBattery(l,d,c.stop);
        // Keep hardware lookup independent from the presentation key.
        d.id=L"BT-"+(l.classic && l.address?std::to_wstring(l.address):id);
        c.bluetooth[id]=c.snapshot.devices.size();
        c.snapshot.devices.push_back(d);
    }
    // Windows may list the Battery Service directly or under the generic GATT interface.
    auto read=[&](DEVINST dev,const Str& path) {
        auto it=c.bluetooth.find(containerID(dev));
        if (it==c.bluetooth.end() || c.stopping()) return;
        auto& d=c.snapshot.devices[it->second];
        if (validLevel(d.level)) return;
        int level=readGatt(path);
        if (validLevel(level)) { d.level=level; d.detail=L"低功耗蓝牙  ·  GATT"; }
    };
    interfaces(serviceUUID(0x180f),read);
    constexpr GUID serviceClass={0x6e3bb679,0x4372,0x40c8,{0x9e,0xaa,0x45,9,0xdf,0x26,0xc,0xd8}};
    interfaces(serviceClass,[&](DEVINST dev,const Str& path){
        if (contains(deviceID(dev),L"0000180F-0000-1000-8000-00805F9B34FB")) read(dev,path);
    });
}
}
