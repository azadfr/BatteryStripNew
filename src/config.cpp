#include <initguid.h>
#include "win.hpp"

namespace wt {
namespace {
constexpr wchar_t key[]=L"Software\\WirelessTray";
constexpr wchar_t run[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
// Preserve the registry path for existing USB aliases. New BT and mobile IDs are namespaced.
constexpr wchar_t aliases[]=L"Software\\WirelessTray\\Receivers";
constexpr wchar_t personal[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t app[]=L"WirelessTray";
Str readText(const wchar_t* path,const wchar_t* value) {
    wchar_t buf[1024]={};
    DWORD size=sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER,path,value,RRF_RT_REG_SZ,nullptr,buf,&size)!=ERROR_SUCCESS) return {};
    return buf;
}
bool writeText(const wchar_t* path,const wchar_t* value,const Str& text) {
    if (text.empty()) {
        auto status=RegDeleteKeyValueW(HKEY_CURRENT_USER,path,value);
        return status==ERROR_SUCCESS || status==ERROR_FILE_NOT_FOUND || status==ERROR_PATH_NOT_FOUND;
    }
    return RegSetKeyValueW(HKEY_CURRENT_USER,path,value,REG_SZ,text.c_str(),DWORD((text.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
Str startupCommand() {
    wchar_t path[1024];
    DWORD n=GetModuleFileNameW(nullptr,path,1024);
    if (!n || n>=1024) return {};
    return L"\"" + Str(path,n) + L"\"";
}
}
bool startupEnabled() {
    auto value=readText(run,app);
    return !value.empty() && _wcsicmp(value.c_str(),startupCommand().c_str())==0;
}
Options loadOptions() {
    DWORD data[6]={},size=sizeof(data);
    if (RegGetValueW(HKEY_CURRENT_USER,key,L"Options1",RRF_RT_REG_BINARY,nullptr,data,&size)!=ERROR_SUCCESS ||
        (size!=sizeof(DWORD)*4 && size!=sizeof(data)) || data[3]>1) return {};
    Options o; o.yellow=int(data[0]); o.red=int(data[1]); o.seconds=int(data[2]); o.headset=bool(data[3]);
    if(size==sizeof(data)){o.yellowSound=data[4]!=0;o.redSound=data[5]!=0;o.yellowRecording=readText(key,L"YellowRecording");o.redRecording=readText(key,L"RedRecording");}
    return o.valid()?o:Options{};
}
bool saveOptions(Options opt,bool startup) {
    if (!opt.valid()) return false;
    Str prev=readText(run,app),next=startup?startupCommand():Str{};
    if (startup && (next.empty() || next.size()>260)) return false;
    if (prev!=next && !writeText(run,app,next)) return false;
    DWORD data[]={DWORD(opt.yellow),DWORD(opt.red),DWORD(opt.seconds),DWORD(opt.headset),DWORD(opt.yellowSound),DWORD(opt.redSound)};
    if (RegSetKeyValueW(HKEY_CURRENT_USER,key,L"Options1",REG_BINARY,data,sizeof(data))==ERROR_SUCCESS) { writeText(key,L"YellowRecording",opt.yellowRecording); writeText(key,L"RedRecording",opt.redRecording); return true; }
    if (prev!=next) writeText(run,app,prev);
    return false;
}
bool lightTheme(bool taskbar) {
    DWORD light=0,n=sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,personal,taskbar?L"SystemUsesLightTheme":L"AppsUseLightTheme",
                 RRF_RT_REG_DWORD,nullptr,&light,&n);
    return light!=0;
}
Str aliasOf(const Str& id) { return readText(aliases,id.c_str()); }
bool storeAlias(const Str& id,const Str& name) { return !id.empty() && writeText(aliases,id.c_str(),name); }
bool deviceSound(const Str& id) { if(id.empty()) return true; DWORD value=1,size=sizeof(value); Str safe=id; for(auto& c:safe) if(c==L'\\') c=L'_'; if(RegGetValueW(HKEY_CURRENT_USER,key,(L"Alert-"+safe).c_str(),RRF_RT_REG_DWORD,nullptr,&value,&size)!=ERROR_SUCCESS) return true; return value!=0; }
bool storeDeviceSound(const Str& id,bool enabled) { if(id.empty()) return false; Str safe=id; for(auto& c:safe) if(c==L'\\') c=L'_'; DWORD value=enabled?1:0; return RegSetKeyValueW(HKEY_CURRENT_USER,key,(L"Alert-"+safe).c_str(),REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS; }

bool deviceThresholdSound(const Str& id,bool yellow) {
    DWORD value=1,size=sizeof(value); auto name=(yellow?L"Yellow-":L"Red-")+id;
    if(RegGetValueW(HKEY_CURRENT_USER,key,name.c_str(),RRF_RT_REG_DWORD,nullptr,&value,&size)!=ERROR_SUCCESS) return deviceSound(id);
    return value!=0;
}
bool storeThresholdSound(const Str& id,bool yellow,bool enabled) {
    DWORD value=enabled?1:0; auto name=(yellow?L"Yellow-":L"Red-")+id;
    return RegSetKeyValueW(HKEY_CURRENT_USER,key,name.c_str(),REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
bool saveRecording(bool yellow,const Str& path) { return writeText(key,yellow?L"YellowRecording":L"RedRecording",path); }
}

