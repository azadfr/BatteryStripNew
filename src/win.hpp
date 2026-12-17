#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <devpkey.h>
#include <cstdio>
#include <map>
#include "core.hpp"

namespace wt {
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE x):h(x){}
    ~Handle(){ if (*this) CloseHandle(h); }
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    explicit operator bool() const { return h && h!=INVALID_HANDLE_VALUE; }
};

inline Str upper(Str s) {
    if (!s.empty()) CharUpperBuffW(s.data(),DWORD(s.size()));
    return s;
}
inline Str deviceID(DEVINST instance) {
    wchar_t buf[MAX_DEVICE_ID_LEN]={};
    return CM_Get_Device_IDW(instance,buf,MAX_DEVICE_ID_LEN,0)==CR_SUCCESS?upper(buf):Str{};
}
inline Str stringProperty(DEVINST instance,const DEVPROPKEY& key) {
    wchar_t buf[512]={};
    DEVPROPTYPE type=0;
    ULONG size=sizeof(buf)-sizeof(wchar_t);
    if (CM_Get_DevNode_PropertyW(instance,&key,&type,reinterpret_cast<BYTE*>(buf),&size,0)!=CR_SUCCESS ||
        type!=DEVPROP_TYPE_STRING) return {};
    return buf;
}
template<typename T>
inline bool property(DEVINST dev,const DEVPROPKEY& key,DEVPROPTYPE expected,T& value) {
    DEVPROPTYPE type=0;
    ULONG size=sizeof(value);
    return CM_Get_DevNode_PropertyW(dev,&key,&type,reinterpret_cast<BYTE*>(&value),&size,0)==CR_SUCCESS
        && type==expected && size==sizeof(value);
}
inline Str containerID(DEVINST dev) {
    GUID id{};
    if (!property(dev,DEVPKEY_Device_ContainerId,DEVPROP_TYPE_GUID,id) || id==GUID{}) return {};
    wchar_t s[48]={};
    StringFromGUID2(id,s,48);
    Str result=upper(s);
    return result==L"{00000000-0000-0000-FFFF-FFFFFFFFFFFF}"?Str{}:result;
}
// Both SDK properties have type BYTE, with a percentage in the range 0..100.
inline constexpr DEVPROPKEY bluetoothLevel={{0x104ea319,0x6ee2,0x4701,{0xbd,0x47,0x8d,0xdb,0xf4,0x25,0xbb,0xe5}},2};
inline constexpr DEVPROPKEY batteryLife={{0x49cd1f76,0x5626,0x4b17,{0xa4,0xe8,0x18,0xb4,0xaa,0x1a,0x22,0x13}},10};
inline int systemBattery(DEVINST dev) {
    BYTE v=255;
    if (property(dev,bluetoothLevel,DEVPROP_TYPE_BYTE,v) && v<=100) return int(v);
    return property(dev,batteryLife,DEVPROP_TYPE_BYTE,v) && v<=100 ? int(v) : -1;
}

template<typename F>
bool interfaces(const GUID& guid, F visit) {
    HDEVINFO list=SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if (list==INVALID_HANDLE_VALUE) return false;
    struct Guard { HDEVINFO h; ~Guard(){SetupDiDestroyDeviceInfoList(h);} } guard{list};
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize=sizeof(iface);
    for (DWORD i=0;SetupDiEnumDeviceInterfaces(list,nullptr,&guid,i,&iface);i++) {
        DWORD n=0;
        SetupDiGetDeviceInterfaceDetailW(list,&iface,nullptr,0,&n,nullptr);
        if (n<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || n>65536) continue;
        Bytes raw(n);
        auto p=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(raw.data());
        p->cbSize=sizeof(*p);
        SP_DEVINFO_DATA info{};
        info.cbSize=sizeof(info);
        if (SetupDiGetDeviceInterfaceDetailW(list,&iface,p,n,nullptr,&info))
            visit(info.DevInst,Str(p->DevicePath));
    }
    return true;
}

struct PollContext {
    Options opt;
    Snapshot snapshot;
    std::map<Str,size_t> bluetooth;
    std::map<Str,int> reportedByContainer;
    HANDLE stop;
    PollContext(Options o,HANDLE event):opt(o),stop(event){}
    bool stopping() const {return WaitForSingleObject(stop,0)==WAIT_OBJECT_0;}
};
void readBluetooth(PollContext& c);
void readReceivers(PollContext& c);
Options loadOptions();
bool saveOptions(Options opt, bool startup);
bool startupEnabled();
bool lightTheme(bool taskbar);
Str aliasOf(const Str& id);
bool storeAlias(const Str& id, const Str& name);
bool deviceSound(const Str& id);
bool storeDeviceSound(const Str& id, bool enabled);
bool saveRecording(bool yellow, const Str& path);
Str recordingPath(bool yellow);
Str deviceRecording(const Str& id,bool yellow);
bool deviceThresholdSound(const Str& id,bool yellow);
bool storeThresholdSound(const Str& id,bool yellow,bool enabled);
bool recordWav(HWND owner, const Str& path);
void playRecording(const Str& path);
}
