#include "mobile_win.hpp"
#include <winsock2.h>
#include <iphlpapi.h>
#include <wincrypt.h>
#if __has_include(<dpapi.h>)
#include <dpapi.h>
#endif
#include "../res/ids.h"

namespace wt {
namespace {
constexpr wchar_t path[]=L"Software\\WirelessTray\\Mobile";
Str valueName(size_t i) {return L"Key"+std::to_wstring(i+1);}
Str address(std::uint32_t ip) {
    return std::to_wstring(ip>>24)+L"."+std::to_wstring((ip>>16)&255)+L"."+
           std::to_wstring((ip>>8)&255)+L"."+std::to_wstring(ip&255);
}
std::vector<std::uint32_t> addresses() {
    ULONG size=0;
    if (GetIpAddrTable(nullptr,&size,FALSE)!=ERROR_INSUFFICIENT_BUFFER || !size) return {};
    Bytes buffer(size);
    auto table=reinterpret_cast<PMIB_IPADDRTABLE>(buffer.data());
    if (GetIpAddrTable(table,&size,FALSE)!=NO_ERROR) return {};
    std::vector<std::uint32_t> result;
    for (DWORD i=0;i<table->dwNumEntries;++i) {
        auto ip=ntohl(table->table[i].dwAddr);
        if (privateV4(ip)) result.push_back(ip);
    }
    return result;
}
Str code(size_t i,const Secret& key) {
    constexpr wchar_t digits[]=L"0123456789ABCDEF";
    Str s=std::to_wstring(i+1);
    for (size_t j=0;j<key.size();++j) {
        if (j%4==0) s+=L'-';
        s+=digits[key[j]>>4];s+=digits[key[j]&15];
    }
    return s;
}
void display(HWND h,Mobile& m,bool updateCode) {
    auto index=size_t(SendDlgItemMessageW(h,CB_PROFILE,CB_GETCURSEL,0,0));
    if (index>=profiles.size()) return;
    auto& item=m.slots[index];
    SetDlgItemTextW(h,LABEL_SOCKET,m.status().c_str());
    EnableWindow(GetDlgItem(h,BTN_DISABLE),m.host!=0);
    EnableWindow(GetDlgItem(h,BTN_FORGET),item.key.has_value());
    if (updateCode) {
        SetDlgItemTextW(h,ED_CODE,item.key?code(index,*item.key).c_str():L"");
        SetDlgItemTextW(h,BTN_PAIR,item.key?L"重新生成":L"生成配对码");
    }
    Str report=!item.key?L"未配对":!m.host?L"已生成配对码，接收已关闭":
        !item.stamp?L"等待首次上报":item.row(index,GetTickCount64()).detail+L"    "+percent(item.level);
    SetDlgItemTextW(h,LABEL_REPORT,report.c_str());
}
}
void Mobile::load() {
    DWORD ip=0,n=sizeof(ip);
    if (RegGetValueW(HKEY_CURRENT_USER,path,L"Address",RRF_RT_REG_DWORD,nullptr,&ip,&n)==ERROR_SUCCESS &&
        privateV4(ip)) host=ip;
    for (size_t i=0;i<slots.size();++i) {
        BYTE blob[2048];
        DWORD size=sizeof(blob);
        if (RegGetValueW(HKEY_CURRENT_USER,path,valueName(i).c_str(),RRF_RT_REG_BINARY,nullptr,blob,&size)!=ERROR_SUCCESS) continue;
        DATA_BLOB in{size,blob},out{};
        if (CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out)) {
            Secret key{};
            if (out.cbData==key.size()) {
                std::copy_n(out.pbData,key.size(),key.begin());
                slots[i].key=key;
            }
            SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);
        }
    }
    if (host) socket.openAt(host);
}
bool Mobile::setHost(std::uint32_t ip) {
    if (ip && !privateV4(ip)) return false;
    if (RegSetKeyValueW(HKEY_CURRENT_USER,path,L"Address",REG_DWORD,&ip,sizeof(ip))!=ERROR_SUCCESS) return false;
    host=ip;retry=0;
    socket.closeSocket();
    for (auto& slot:slots) {slot.level=-1;slot.stamp=0;}
    if (host) socket.openAt(host);
    return true;
}
bool Mobile::pair(size_t i,bool create) {
    if (i>=slots.size()) return false;
    Slot next{};
    if (create) {
        Secret key{};
        if (!randomBytes(key.data(),unsigned(key.size()))) return false;
        DATA_BLOB in{DWORD(key.size()),key.data()},out{};
        if (!CryptProtectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out)) return false;
        auto result=RegSetKeyValueW(HKEY_CURRENT_USER,path,valueName(i).c_str(),REG_BINARY,out.pbData,out.cbData);
        LocalFree(out.pbData);
        if (result!=ERROR_SUCCESS) return false;
        next.key=key;
    } else if (RegDeleteKeyValueW(HKEY_CURRENT_USER,path,valueName(i).c_str())!=ERROR_SUCCESS) return false;
    slots[i]=next;
    return true;
}
bool Mobile::tick(Millis now) {
    if (!host) return false;
    if (now>=retry) {
        retry=now+15000;
        if (socket.ready()) {
            auto list=addresses();
            if (std::find(list.begin(),list.end(),host)==list.end()) socket.closeSocket();
        }
        if (!socket.ready()) socket.openAt(host);
    }
    bool changed=socket.drain(slots,now);
    for (auto& slot:slots) if (slot.expire(now)) changed=true;
    return changed;
}
Str Mobile::status() const {
    if (!host) return L"接收已关闭。请选择电脑当前的局域网 IPv4 地址。";
    if (!socket.ready()) return address(host)+L" 绑定失败。请检查电脑地址或 UDP 47821 端口占用，程序将自动重试。";
    return L"正在接收    "+address(host)+L"    UDP 47821\r\n请让手机和平板连接同一局域网的 Wi-Fi。";
}
void Mobile::addTo(Snapshot& s,Millis now) const {
    if (!host) return;
    s.diagnostics+=socket.ready()?L"\r\n移动设备接收已开启\r\n":L"\r\n移动设备接收地址绑定失败\r\n";
    for (size_t i=0;i<slots.size();++i)
        if (slots[i].key && slots[i].stamp) s.devices.push_back(slots[i].row(i,now));
}

INT_PTR CALLBACK mobileDialog(HWND h,UINT msg,WPARAM w,LPARAM l) {
    auto m=reinterpret_cast<Mobile*>(GetWindowLongPtrW(h,DWLP_USER));
    if (msg==WM_INITDIALOG) {
        m=reinterpret_cast<Mobile*>(l);
        SetWindowLongPtrW(h,DWLP_USER,l);
        int selected=0;
        auto list=addresses();
        for (auto ip:list) {
            auto index=SendDlgItemMessageW(h,CB_HOST,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(address(ip).c_str()));
            SendDlgItemMessageW(h,CB_HOST,CB_SETITEMDATA,index,ip);
            if (m->host==ip) selected=int(index);
        }
        if (list.empty()) SendDlgItemMessageW(h,CB_HOST,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"未找到局域网地址"));
        EnableWindow(GetDlgItem(h,BTN_ENABLE),!list.empty());
        SendDlgItemMessageW(h,CB_HOST,CB_SETCURSEL,selected,0);
        for (const auto& p:profiles) SendDlgItemMessageW(h,CB_PROFILE,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(p.name));
        SendDlgItemMessageW(h,CB_PROFILE,CB_SETCURSEL,0,0);
        SetTimer(h,1,1000,nullptr);
        display(h,*m,true);return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL))) {
        EndDialog(h,IDOK);return TRUE;
    }
    if (!m) return FALSE;
    if (msg==WM_TIMER) {display(h,*m,false);return TRUE;}
    if (msg!=WM_COMMAND) return FALSE;
    int id=LOWORD(w);
    bool ok=true;
    if (id==BTN_ENABLE || id==BTN_DISABLE) {
        auto index=SendDlgItemMessageW(h,CB_HOST,CB_GETCURSEL,0,0);
        auto ip=SendDlgItemMessageW(h,CB_HOST,CB_GETITEMDATA,index,0);
        ok=m->setHost(id==BTN_DISABLE?0:std::uint32_t(ip));
    } else if (id==BTN_PAIR || id==BTN_FORGET) {
        auto i=size_t(SendDlgItemMessageW(h,CB_PROFILE,CB_GETCURSEL,0,0));
        if (i>=profiles.size()) return FALSE;
        if (m->slots[i].key && MessageBoxW(h,L"原配对码会立即失效。是否继续？",profiles[i].name,
                                           MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) return TRUE;
        ok=m->pair(i,id==BTN_PAIR);
    } else if (id!=CB_PROFILE || HIWORD(w)!=CBN_SELCHANGE) return FALSE;
    if (!ok) MessageBoxW(h,L"保存失败，请检查当前用户注册表权限。",L"移动设备",MB_OK|MB_ICONWARNING);
    display(h,*m,true);return TRUE;
}
}
