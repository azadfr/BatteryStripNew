#include "win.hpp"
#include <winioctl.h>
#include <hidsdi.h>
#include <hidclass.h>

namespace wt {
namespace {
enum class Io { read, write, feature, input, setFeature };
bool transfer(HANDLE h, Io op, Bytes& b, HANDLE stop, DWORD ms) {
    if (b.empty() || WaitForSingleObject(stop,0)!=WAIT_TIMEOUT) return false;
    Handle ev(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    if (!ev) return false;
    OVERLAPPED ov{};
    ov.hEvent=ev.h;
    DWORD done=0, size=DWORD(b.size());
    BOOL ok=FALSE;
    if (op==Io::read) ok=ReadFile(h,b.data(),size,&done,&ov);
    else if (op==Io::write) ok=WriteFile(h,b.data(),size,&done,&ov);
    else if (op==Io::setFeature)
        ok=DeviceIoControl(h,IOCTL_HID_SET_FEATURE,nullptr,0,b.data(),size,&done,&ov);
    else ok=DeviceIoControl(h,op==Io::feature ? IOCTL_HID_GET_FEATURE : IOCTL_HID_GET_INPUT_REPORT,
                            b.data(),size,b.data(),size,&done,&ov);
    if (!ok && GetLastError()!=ERROR_IO_PENDING) return false;
    HANDLE events[]={ev.h,stop};
    if (!ok && WaitForMultipleObjects(2,events,FALSE,ms)!=WAIT_OBJECT_0) {
        CancelIoEx(h,&ov);
        // Driver must release the OVERLAPPED and the caller's buffer before return.
        GetOverlappedResult(h,&ov,&done,TRUE);
        return false;
    }
    if (!GetOverlappedResult(h,&ov,&done,TRUE)) return false;
    return op==Io::setFeature || done==size ||
        ((op==Io::input || op==Io::feature) && b[0]==0 && done+1==size);
}

struct HidInfo {
    PHIDP_PREPARSED_DATA data=nullptr;
    HIDP_CAPS caps{};
    ~HidInfo(){ if(data) HidD_FreePreparsedData(data); }
    bool load(HANDLE h) {
        return HidD_GetPreparsedData(h,&data) && HidP_GetCaps(data,&caps)==HIDP_STATUS_SUCCESS;
    }
    std::vector<HIDP_VALUE_CAPS> values(HIDP_REPORT_TYPE type) const {
        USHORT count=type==HidP_Input?caps.NumberInputValueCaps:
                     type==HidP_Output?caps.NumberOutputValueCaps:caps.NumberFeatureValueCaps;
        if (!count || count>2048) return {};
        std::vector<HIDP_VALUE_CAPS> v(count);
        if (HidP_GetValueCaps(type,v.data(),&count,data)!=HIDP_STATUS_SUCCESS) return {};
        v.resize(count); return v;
    }
    // Accept a private output only if the descriptor proves the selected report ID.
    int singleID(HIDP_REPORT_TYPE type) const {
        int id=-1;
        for (auto& v:values(type)) {
            if (id!=-1 && id!=v.ReportID) return -1;
            id=v.ReportID;
        }
        USHORT n=type==HidP_Input?caps.NumberInputButtonCaps:caps.NumberOutputButtonCaps;
        if (n) {
            if (n>2048) return -1;
            std::vector<HIDP_BUTTON_CAPS> v(n);
            if (HidP_GetButtonCaps(type,v.data(),&n,data)!=HIDP_STATUS_SUCCESS) return -1;
            for (USHORT i=0;i<n;i++) {
                if (id!=-1 && id!=v[i].ReportID) return -1;
                id=v[i].ReportID;
            }
        }
        return id;
    }
    Endpoint describe(const HIDD_ATTRIBUTES& attr) const {
        Endpoint e{attr.VendorID,attr.ProductID,caps.UsagePage,caps.Usage,
                   caps.InputReportByteLength,caps.OutputReportByteLength,caps.FeatureReportByteLength};
        e.inId=singleID(HidP_Input);
        e.outId=singleID(HidP_Output);
        for (auto& v:values(HidP_Feature)) if (v.ReportID==0x11) e.feature11=true;
        return e;
    }
    // Only use a descriptor-declared battery field. No vendor offsets or keystroke reads.
    int standard(HANDLE h,HANDLE stop,bool& declared) const {
        for (auto type:{HidP_Feature,HidP_Input}) {
            USHORT len=type==HidP_Feature?caps.FeatureReportByteLength:caps.InputReportByteLength;
            if (!len || len>4096) continue;
            for (auto& v:values(type)) {
                if (!v.IsAbsolute || !v.BitSize || v.BitSize>32) continue;
                for (USAGE usage:{0x20,0x64,0x65}) {
                    if (!((v.UsagePage==6 && usage==0x20) || (v.UsagePage==0x85 && usage>=0x64))) continue;
                    if (v.IsRange?(usage<v.Range.UsageMin || usage>v.Range.UsageMax):v.NotRange.Usage!=usage) continue;
                    declared=true;
                    Bytes report(len);
                    report[0]=v.ReportID;
                    if (!transfer(h,type==HidP_Feature?Io::feature:Io::input,report,stop,400) || report[0]!=v.ReportID) continue;
                    ULONG raw=0;
                    if (HidP_GetUsageValue(type,v.UsagePage,v.LinkCollection,usage,&raw,data,
                            reinterpret_cast<char*>(report.data()),len)!=HIDP_STATUS_SUCCESS) continue;
                    int val=v.UsagePage==6?strength(raw,v.LogicalMin,v.LogicalMax):(raw<=100?int(raw):-1);
                    if (validLevel(val)) return val;
                }
            }
        }
        return -1;
    }
};

struct Candidate { Str path; Endpoint e; };
struct Physical {
    Str product, pair, notes;
    bool keyboard=false,mouse=false,batteryDeclared=false,wireless=false;
    bool byMarker=false;
    int level=-1;
    Str source;
    std::vector<Candidate> privateEndpoints;
};
Str ids(unsigned vid,unsigned pid) {
    wchar_t text[16];
    swprintf(text,16,L"%04X:%04X",vid,pid);
    return text;
}
Str describe(const Endpoint& e) {
    wchar_t s[115];
    swprintf(s,115,L"  %04X:%04X  IN %u (ID %d)  OUT %u (ID %d)  FEATURE %u\r\n",
        e.page,e.usage,e.in,e.inId,e.out,e.outId,e.feature);
    return s;
}
// Resolve the USB device above all HID interfaces, including composite receivers.
bool usbParent(DEVINST inst,DEVINST& usb) {
    for (int i=0;i<8;i++) {
        Str id=deviceID(inst);
        if (id.rfind(L"BTH",0)==0) return false;
        if (id.rfind(L"USB\\VID_",0)==0 && !contains(id,L"&MI_")) { usb=inst;return true; }
        DEVINST parent=0;
        if (CM_Get_Parent(&parent,inst,0)!=CR_SUCCESS) break;
        inst=parent;
    }
    return false;
}
int request(HANDLE h, Protocol p, HANDLE stop, bool model=false) {
    auto packet=query(p,model);
    if (packet.empty()) return -1;
    if (p==Protocol::mchoseA7) {
        if (!transfer(h,Io::setFeature,packet,stop,450) || WaitForSingleObject(stop,120)!=WAIT_TIMEOUT) return -1;
        Bytes reply(65);reply[0]=0x11;
        return transfer(h,Io::feature,reply,stop,500)?levelFrom(p,reply):-1;
    }
    HidD_FlushQueue(h);
    if (!transfer(h,Io::write,packet,stop,450)) return -1;
    const auto deadline=GetTickCount64()+(model?650:1200);
    for (int i=0;i<16;i++) {
        auto now=GetTickCount64();
        Bytes b(packet.size());
        if (now>=deadline || !transfer(h,Io::read,b,stop,DWORD(deadline-now))) break;
        if (model) {
            if (byFrame(b,5) && b!=packet) return rkV2(b)?1:0;
        } else {
            int value=levelFrom(p,b);
            if (validLevel(value)) return value;
        }
    }
    return -1;
}
int proprietary(const Candidate& candidate,HANDLE stop,Str& name,Str& log) {
    const auto& e=candidate.e;
    auto p=match(e);
    if (p==Protocol::none) return -1;
    Handle h(CreateFileW(candidate.path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                         nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr));
    if (!h) {log+=L"  无法打开查询接口，可能被其他驱动占用\r\n";return -1;}
    // Check again on the actual handle in case a hot-plug occurred mid-scan.
    HidInfo info;
    HIDD_ATTRIBUTES a{};a.Size=sizeof(a);
    if (!HidD_GetAttributes(h.h,&a) || a.VendorID!=e.vid || a.ProductID!=e.pid ||
        !info.load(h.h) || match(info.describe(a))!=p) return -1;
    if (p==Protocol::by && e.vid==0x3554) {
        int model=request(h.h,p,stop,true);
        if (model==1) name=L"RK R75 PRO V2";
        else log+=L"  共享接收器，未确认 RK R75 PRO V2 型号\r\n";
    }
    return request(h.h,p,stop);
}
void record(PollContext& c, std::map<Str,Physical>& groups,DEVINST dev,const Str& path) {
    Str cid=containerID(dev);
    auto bt=c.bluetooth.find(cid);
    DEVINST usb=0;
    if (bt==c.bluetooth.end() && !usbParent(dev,usb)) return;
    Handle h(CreateFileW(path.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr));
    if (!h) return;
    HidInfo info;
    if (!info.load(h.h)) return;
    if (bt!=c.bluetooth.end()) {
        auto& d=c.snapshot.devices[bt->second];
        if (d.kind==Kind::other && info.caps.UsagePage==1) {
            if (info.caps.Usage==6) d.kind=Kind::keyboard;
            else if (info.caps.Usage==2) d.kind=Kind::mouse;
        }
        if (!validLevel(d.level)) {
            bool declared=false;
            int n=systemBattery(dev);
            if (!validLevel(n)) n=info.standard(h.h,c.stop,declared);
            if (validLevel(n)) {d.level=n;d.detail=L"蓝牙  ·  HID";}
        }
        return;
    }
    HIDD_ATTRIBUTES a{};
    a.Size=sizeof(a);
    if (!HidD_GetAttributes(h.h,&a)) return;
    auto e=info.describe(a);
    Str id=containerID(usb);
    if (id.empty()) id=deviceID(usb);
    if (id.empty()) return;
    Str pair=ids(e.vid,e.pid);
    auto& g=groups[pair+L" "+id];
    if (g.pair.empty()) {
        g.pair=pair;
        g.product=stringProperty(usb,DEVPKEY_Device_BusReportedDeviceDesc);
        g.level=systemBattery(usb);
        auto system=c.reportedByContainer.find(id);
        if (!validLevel(g.level) && system!=c.reportedByContainer.end()) g.level=system->second;
    }
    if (g.product.empty() || !receiverName(g.product)) {
        wchar_t buf[256]={};
        if (HidD_GetProductString(h.h,buf,sizeof(buf)-sizeof(wchar_t)) &&
            (g.product.empty() || receiverName(buf) || k902WiredUsb(pair,buf))) g.product=buf;
    }
    if (!validLevel(g.level)) g.level=systemBattery(dev);
    if (validLevel(g.level) && g.source.empty()) g.source=L"Windows";
    if (e.page==1 && e.usage==6) g.keyboard=true;
    if (e.page==1 && e.usage==2) g.mouse=true;
    if (e.page==0xff04 && e.usage==2) g.byMarker=true;
    if (!validLevel(g.level)) {
        g.level=info.standard(h.h,c.stop,g.batteryDeclared);
        if (validLevel(g.level)) g.source=L"标准 HID";
    }
    if (match(e)!=Protocol::none) g.privateEndpoints.push_back({path,e});
    if (e.vid==0x391d && e.pid==0x1a03) g.wireless=true;
    if (e.vid==0x3554 && e.pid==0xfa09) g.wireless=true;
    g.notes+=describe(e);
}
} // namespace
void readReceivers(PollContext& c) {
    std::map<Str,Physical> groups;
    GUID hid{};
    HidD_GetHidGuid(&hid);
    if (!interfaces(hid,[&](DEVINST dev,const Str& path){
        if (!c.stopping()) record(c,groups,dev,path);
    })) {
        c.snapshot.problem=L"无法枚举 HID 设备";
        return;
    }
    size_t index=0;
    for (auto& [id,g]:groups) {
        if (c.stopping()) break;
        Str alias=aliasOf(id);
        Str title=g.pair+L"   "+(g.product.empty()?L"USB HID":g.product);
        // K902Pro's USB identity is its wired personality, not a wireless
        // receiver. Keep it out of both the receiver picker and the device
        // list; its connected Bluetooth root is enumerated separately.
        if (k902WiredUsb(g.pair,g.product)) {
            c.snapshot.diagnostics+=L"\r\n"+title+L"    USB 有线连接，已隐藏；仅通过蓝牙显示电量\r\n"+g.notes;
            continue;
        }
        c.snapshot.receivers.push_back({id,std::to_wstring(++index)+L".   "+title});
        Str name=displayName(g.product);
        Kind kind=classify(name);
        bool wireless=receiverName(name) || g.wireless || !g.privateEndpoints.empty() || !alias.empty();
        if (g.pair==L"391D:1A03") { name=L"VGN 蜻蜓 3 Pro"; kind=Kind::mouse; }
        if (g.privateEndpoints.size()==1) {
            auto& ep=g.privateEndpoints.front();
            auto p=match(ep.e);
            bool allowed=true;
            switch (p) {
            case Protocol::dragonfly: break;
            case Protocol::sonix:
                kind=Kind::keyboard;
                if (!contains(normalized(name),L"r75")) name=L"RK 2.4G 键盘";
                break;
            case Protocol::by:
                kind=Kind::keyboard;
                allowed=g.byMarker && (receiverName(g.product) || contains(normalized(g.product),L"g87"));
                if (ep.e.vid==0x41e4) name=L"迈从 G87";
                else if (classify(name)!=Kind::keyboard) name=L"2.4G 无线键盘";
                break;
            case Protocol::mchoseA7: kind=Kind::mouse; name=L"迈从 A7";break;
            case Protocol::atkBitmouse:
                kind=Kind::mouse;
                // 373B:1216 is shared by several ATK/VXE NK mice. The USB
                // receiver cannot distinguish the exact mouse model.
                name=L"ATK / VXE NK 鼠标";
                break;
            default: allowed=false;
            }
            if (allowed && !validLevel(g.level)) {
                g.level=proprietary(ep,c.stop,name,g.notes);
                if (validLevel(g.level)) g.source=L"HID";
                else g.notes+=L"  未收到有效的电量回复\r\n";
            } else if (!allowed) g.notes+=L"  接口不符合型号条件，已跳过私有查询\r\n";
        } else if (g.privateEndpoints.size()>1) g.notes+=L"  多个候选接口，已跳过私有查询\r\n";
        if (!alias.empty()) {name=alias;kind=classify(name);}
        if (kind==Kind::other) {
            if (g.keyboard && !g.mouse) kind=Kind::keyboard;
            else if (g.mouse && !g.keyboard) kind=Kind::mouse;
        }
        if (name.empty()) name=L"无线设备";
        auto& s=c.snapshot;
        s.diagnostics+=L"\r\n"+title+L"    "+percent(g.level)+L"\r\n"+g.notes;
        if (g.batteryDeclared) s.diagnostics+=L"  声明了标准电量字段\r\n";
        if (!wireless && !g.batteryDeclared && !validLevel(g.level)) continue;
        Str detail=wireless?L"接收器":L"USB HID";
        if (!g.source.empty()) detail+=L"  ·  "+g.source;
        if (!validLevel(g.level)) detail+=g.privateEndpoints.empty()?L"  ·  未上报电量":L"  ·  可能休眠或未连接";
        else if (wireless && g.source==L"HID") detail=L"2.4 GHz  ·  HID";
        detail+=L"  ·  "+g.pair;
        s.devices.push_back({id,name,detail,kind,g.level});
    }
}
}
