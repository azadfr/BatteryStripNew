#include "panel.hpp"
#include "mobile_win.hpp"
#include "../res/ids.h"
#include <commctrl.h>
#include <windowsx.h>
#include <dbt.h>
#include <process.h>
#include <memory>
#include <cstring>

namespace wt {
namespace {
constexpr UINT trayMessage=WM_APP+1, dataMessage=WM_APP+2, readingMessage=WM_APP+3;
constexpr UINT deviceTimer=1,iconRetry=2,mobileTimer=3;
constexpr UINT settingsAction=WM_APP+4;
constexpr wchar_t windowClass[]=L"WirelessTray.Controller.1";
constexpr wchar_t title[]=L"无线设备电量";
constexpr wchar_t singleton[]=L"Local\\WirelessTray.5DD4B62C-8521-4789-BB6E-2616DC22828C";
void error(HWND hwnd,const wchar_t* msg) { MessageBoxW(hwnd,msg,title,MB_OK|MB_ICONWARNING); }

struct Worker {
    HWND owner;
    HANDLE stop,refresh;
};
unsigned __stdcall poll(void* arg) {
    auto worker=*static_cast<Worker*>(arg);
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    HANDLE events[]={worker.stop,worker.refresh};
    do {
        ULONGLONG began=GetTickCount64();
        PostMessageW(worker.owner,readingMessage,0,0);
        PollContext c(loadOptions(),worker.stop);
        auto& s=c.snapshot;
        s.diagnostics=L"WirelessTray 1.3.0   接口诊断\r\n";
        readBluetooth(c);
        if (!c.stopping()) readReceivers(c);
        if (c.stopping()) break;
        auto result=new Snapshot(std::move(s));
        if (!PostMessageW(worker.owner,dataMessage,0,reinterpret_cast<LPARAM>(result))) delete result;
        // Coalesce refresh requests. Never allow parallel polling of one receiver.
        auto used=GetTickCount64()-began;
        auto wait=nextReadMs(c.opt.seconds,used);
        if (WaitForMultipleObjects(2,events,FALSE,wait)==WAIT_OBJECT_0) break;
    } while (WaitForSingleObject(worker.stop,0)==WAIT_TIMEOUT);
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

void fillOptions(HWND h,Options o,bool run) {
    SetDlgItemInt(h,ED_YELLOW,o.yellow,FALSE);
    SetDlgItemInt(h,ED_RED,o.red,FALSE);
    SetDlgItemInt(h,ED_SECONDS,o.seconds,FALSE);
    CheckDlgButton(h,CHECK_RUN,run?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(h,CHECK_HEADSET,o.headset?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(h,CHECK_SOUND_YELLOW,o.yellowSound?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(h,CHECK_SOUND_RED,o.redSound?BST_CHECKED:BST_UNCHECKED);
    SetDlgItemTextW(h,BTN_RECORD_YELLOW,o.yellowRecording.empty()?L"录音黄色阈值":L"重新录音");
    SetDlgItemTextW(h,BTN_RECORD_RED,o.redRecording.empty()?L"录音红色阈值":L"重新录音");
}
int number(HWND h,int id) {
    wchar_t buf[32]={};
    GetDlgItemTextW(h,id,buf,32);
    return decimal(buf);
}
Options readFields(HWND h) {
    return {number(h,ED_YELLOW),number(h,ED_RED),number(h,ED_SECONDS),
            IsDlgButtonChecked(h,CHECK_HEADSET)==BST_CHECKED,
            IsDlgButtonChecked(h,CHECK_SOUND_YELLOW)==BST_CHECKED,
            IsDlgButtonChecked(h,CHECK_SOUND_RED)==BST_CHECKED,
            recordingPath(true),recordingPath(false)};
}
void validate(HWND h) {
    Options o=readFields(h);
    const wchar_t* reason=L"";
    if (o.yellow<0 || o.yellow>100 || o.red<0 || o.red>100) reason=L"阈值必须是 0 到 100 之间的整数。";
    else if (o.red>=o.yellow) reason=L"黄色阈值必须大于红色阈值。";
    else if (!o.valid()) reason=L"读取间隔必须是 1 到 86400 之间的整数秒。";
    else if (o.red==0) reason=L"红色阈值为 0 时，图标不会变红。";
    else if (o.seconds<10) reason=L"频繁读取可能增加外设耗电，建议使用 60 秒。";
    SetDlgItemTextW(h,LABEL_WARNING,reason);
    EnableWindow(GetDlgItem(h,IDOK),o.valid());
}
INT_PTR CALLBACK settingsDialog(HWND h,UINT m,WPARAM w,LPARAM) {
    if (m==WM_INITDIALOG) {
        for (int id:{ED_YELLOW,ED_RED,ED_SECONDS}) SendDlgItemMessageW(h,id,EM_SETLIMITTEXT,6,0);
        fillOptions(h,loadOptions(),startupEnabled()); validate(h);return TRUE;
    }
    if (m==WM_COMMAND) {
        if (HIWORD(w)==EN_CHANGE) {validate(h);return TRUE;}
        if (LOWORD(w)==BTN_RECORD_YELLOW || LOWORD(w)==BTN_RECORD_RED) {
            bool yellow=LOWORD(w)==BTN_RECORD_YELLOW; Str path=recordingPath(yellow);
            if (recordWav(h,path) && saveRecording(yellow,path)) { SetDlgItemTextW(h,LOWORD(w),L"重新录音"); MessageBoxW(h,L"录音已保存，点击保存后生效。",title,MB_OK|MB_ICONINFORMATION); }
            else error(h,L"无法录音，请检查麦克风权限或音频设备。");
            return TRUE;
        }
        if (LOWORD(w)==BTN_NAMES || LOWORD(w)==BTN_COPY || LOWORD(w)==BTN_MOBILE) {
            SendMessageW(GetParent(h),settingsAction,LOWORD(w),reinterpret_cast<LPARAM>(h));
            return TRUE;
        }
        if (LOWORD(w)==BTN_RESET) {fillOptions(h,Options{},false);validate(h);return TRUE;}
        if (LOWORD(w)==IDCANCEL) {EndDialog(h,IDCANCEL);return TRUE;}
        if (LOWORD(w)==IDOK) {
            auto o=readFields(h);
            if (!o.valid()) {validate(h);return TRUE;}
            if (!saveOptions(o,IsDlgButtonChecked(h,CHECK_RUN)==BST_CHECKED)) {
                error(h,L"无法保存设置，请检查当前用户的注册表权限和程序路径长度。");return TRUE;
            }
            EndDialog(h,IDOK);return TRUE;
        }
    }
    if (m==WM_CLOSE) {EndDialog(h,IDCANCEL); return TRUE;}
    return FALSE;
}

using DeviceList=std::vector<Device>;
INT_PTR CALLBACK namesDialog(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto list=reinterpret_cast<const DeviceList*>(GetWindowLongPtrW(h,DWLP_USER));
    if (m==WM_INITDIALOG) {
        list=reinterpret_cast<const DeviceList*>(l);
        SetWindowLongPtrW(h,DWLP_USER,l);
        for (const auto& d:*list) {
            Str label=d.name+L"    |    "+d.detail;
            SendDlgItemMessageW(h,CB_DEVICE,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        }
        SendDlgItemMessageW(h,ED_ALIAS,EM_SETLIMITTEXT,60,0);
        SendDlgItemMessageW(h,CB_DEVICE,CB_SETCURSEL,0,0);
    }
    if (m==WM_CLOSE || (m==WM_COMMAND && LOWORD(w)==IDCANCEL)) {EndDialog(h,IDCANCEL);return TRUE;}
    if (!list || (m!=WM_INITDIALOG && m!=WM_COMMAND)) return FALSE;
    size_t i=size_t(SendDlgItemMessageW(h,CB_DEVICE,CB_GETCURSEL,0,0));
    if (i>=list->size()) return FALSE;
    const auto& item=list->at(i);
    if (m==WM_INITDIALOG || (LOWORD(w)==CB_DEVICE && HIWORD(w)==CBN_SELCHANGE)) {
        SetDlgItemTextW(h,ED_ALIAS,aliasOf(item.id).c_str());
        CheckDlgButton(h,CHECK_DEVICE_YELLOW_SOUND,deviceSound(item.id,true)?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(h,CHECK_DEVICE_RED_SOUND,deviceSound(item.id,false)?BST_CHECKED:BST_UNCHECKED);
        return TRUE;
    }
    if (LOWORD(w)==CHECK_DEVICE_YELLOW_SOUND || LOWORD(w)==CHECK_DEVICE_RED_SOUND) {
        bool yellow=LOWORD(w)==CHECK_DEVICE_YELLOW_SOUND;
        storeDeviceSound(item.id,yellow,IsDlgButtonChecked(h,LOWORD(w))==BST_CHECKED);
        return TRUE;
    }
    if (LOWORD(w)==BTN_CLEAR) {SetDlgItemTextW(h,ED_ALIAS,L"");return TRUE;}
    if (LOWORD(w)==IDOK) {
        wchar_t text[64]={};GetDlgItemTextW(h,ED_ALIAS,text,64);
        if (!storeAlias(item.id,cleanName(text))) {error(h,L"无法保存设备名称。");return TRUE;}
        EndDialog(h,IDOK);return TRUE;
    }
    return FALSE;
}

bool copyToClipboard(HWND hwnd,const Str& text) {
    size_t len=(text.size()+1)*sizeof(wchar_t);
    auto mem=GlobalAlloc(GMEM_MOVEABLE,len);
    if (!mem) return false;
    void* p=GlobalLock(mem);
    if (!p) {GlobalFree(mem);return false;}
    std::memcpy(p,text.c_str(),len); GlobalUnlock(mem);
    if (!OpenClipboard(hwnd)) {GlobalFree(mem);return false;}
    bool ok=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,mem);
    CloseClipboard(); if (!ok) GlobalFree(mem);
    return ok;
}

struct App {
    HINSTANCE instance;
    HWND hwnd=nullptr;
    UINT explorer=RegisterWindowMessageW(L"TaskbarCreated");
    Options opt=loadOptions();
    Snapshot hardware,snapshot;
    Mobile mobile;
    Millis nextAge=0;
    Panel panel;
    Handle stop{CreateEventW(nullptr,TRUE,FALSE,nullptr)},refresh{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    Worker worker{};
    HICON icon=nullptr;
    bool added=false,version4=false,dialog=false;
    bool requestMobileRefresh=true;
    std::map<Str,int> alertLevels;
    Color previous=Color::normal;
    bool previousLight=false;
    ULONGLONG ignoreHover=0;
    explicit App(HINSTANCE h):instance(h){}
    NOTIFYICONDATAW notification() const {
        NOTIFYICONDATAW n{};n.cbSize=sizeof(n);n.hWnd=hwnd;n.uID=trayId;
        return n;
    }
    void updateIcon(bool force=false) {
        bool light=lightTheme(true);
        Color state=colorFor(snapshot.minimum(),opt);
        if (added && !force && light==previousLight && state==previous) return;
        int size=std::clamp(GetSystemMetrics(SM_CXSMICON)*2,32,96);
        HICON next=trayIcon(state,light,size);
        if (!next) {SetTimer(hwnd,iconRetry,5000,nullptr);return;}
        auto n=notification();
        n.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
        n.hIcon=next;n.uCallbackMessage=trayMessage;
        lstrcpynW(n.szTip,title,128);
        bool insert=!added;
        if (Shell_NotifyIconW(insert?NIM_ADD:NIM_MODIFY,&n)) {
            if (icon) DestroyIcon(icon);
            icon=next; added=true; previous=state;previousLight=light;
            if (insert) {n.uVersion=NOTIFYICON_VERSION_4;version4=Shell_NotifyIconW(NIM_SETVERSION,&n)!=0;}
            KillTimer(hwnd,iconRetry);
        } else {
            DestroyIcon(next); added=false; SetTimer(hwnd,iconRetry,4000,nullptr);
        }
    }
    void checkAlerts() {
        for (const auto& d:snapshot.devices) {
            if (!validLevel(d.level)) continue;
            auto found=alertLevels.find(d.id);
            int previous=found==alertLevels.end()?101:found->second;
            bool redCross=opt.red>0 && previous>=opt.red && d.level<opt.red;
            bool yellowCross=previous>=opt.yellow && d.level<opt.yellow;
            // A direct drop into red triggers the red recording only; it does
            // not play both recordings in succession.
            if (redCross && opt.redSound && deviceSound(d.id,false)) playRecording(opt.redRecording);
            else if (yellowCross && opt.yellowSound && deviceSound(d.id,true)) playRecording(opt.yellowRecording);
            alertLevels[d.id]=d.level;
        }
    }
    void rebuild(bool forceMobileRefresh=false) {
        auto now=GetTickCount64();
        snapshot=hardware;
        mobile.addTo(snapshot,now);
        snapshot.applyNames(aliasOf);
        snapshot.finish();
        mobile.socket.broadcast(mobile.slots,snapshot,unsigned(std::clamp(opt.seconds,1,86400)),forceMobileRefresh);
        checkAlerts();
        snapshot.diagnostics+=L"\r\n当前列表（未包含硬件路径、序列号、蓝牙地址或配对码）\r\n";
        for (const auto& d:snapshot.devices)
            snapshot.diagnostics+=d.name+L"    "+percent(d.level)+L"    "+d.detail+L"\r\n";
        updateIcon();
        if (panel.shown()) panel.show(panel.pinned,true);
    }
    void settingsTool(HWND h,UINT id) {
        if (id==BTN_COPY) {
            if (panel.initial) error(h,L"正在进行首次读取，请稍后重试。");
            else if (!copyToClipboard(h,snapshot.diagnostics)) error(h,L"无法打开剪贴板，请稍后重试。");
            else MessageBoxW(h,L"已复制设备名称、接口参数和本次读数。分享前可删除自定义名称。",title,MB_OK|MB_ICONINFORMATION);
        } else if (id==BTN_NAMES) {
            auto list=snapshot.devices; // A poll can complete while the dialog is open.
            if (list.empty()) {error(h,L"暂无设备。请连接设备或等待首次上报后重试。");return;}
            auto result=DialogBoxParamW(instance,MAKEINTRESOURCEW(DLG_NAMES),h,namesDialog,reinterpret_cast<LPARAM>(&list));
            if (result==IDOK) rebuild();
            if (result==-1) error(h,L"无法打开设备名称设置。");
        } else if (id==BTN_MOBILE) {
            SetTimer(hwnd,mobileTimer,500,nullptr);
            auto result=DialogBoxParamW(instance,MAKEINTRESOURCEW(DLG_MOBILE),h,mobileDialog,reinterpret_cast<LPARAM>(&mobile));
            if (!mobile.host) KillTimer(hwnd,mobileTimer);
            rebuild();
            if (result==-1) error(h,L"无法打开移动设备设置。");
        }
    }
    void menu(POINT point) {
        panel.hide();
        dialog=true;
        HMENU menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,menuList,L"查看所有设备");
        AppendMenuW(menu,MF_STRING,menuRefresh,L"立即刷新");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,menuSettings,L"设置…");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,menuExit,L"退出");
        SetForegroundWindow(hwnd);
        UINT selected=TrackPopupMenu(menu,TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,
                                     point.x,point.y,0,hwnd,nullptr);
        DestroyMenu(menu);
        PostMessageW(hwnd,WM_NULL,0,0);
        dialog=false;
        ignoreHover=GetTickCount64()+450;
        if (selected) PostMessageW(hwnd,WM_COMMAND,selected,0);
    }
    void command(UINT id) {
        if (dialog) return;
        if (id==menuExit) { DestroyWindow(hwnd);return; }
        if (id==menuList) { panel.show(true);return; }
        if (id==menuRefresh) { requestMobileRefresh=true; SetEvent(refresh.h);return; }
        panel.hide(); dialog=true;SetForegroundWindow(hwnd);
        if (id==menuSettings) {
            INT_PTR status=DialogBoxParamW(instance,MAKEINTRESOURCEW(DLG_SETTINGS),hwnd,settingsDialog,0);
            if (status==IDOK) {opt=loadOptions();updateIcon();requestMobileRefresh=true;SetEvent(refresh.h);}
            if (status==-1) error(hwnd,L"无法打开设置。");
        }
        dialog=false;ignoreHover=GetTickCount64()+450;
    }
    LRESULT process(UINT msg,WPARAM w,LPARAM l) {
        if (msg==explorer && explorer) {added=false;updateIcon(true);return 0;}
        switch (msg) {
        case trayMessage:{
            if (dialog) return 0;
            UINT evt=LOWORD(l);
            if (evt==WM_MOUSEMOVE || evt==NIN_POPUPOPEN) {
                if (!panel.shown() && GetTickCount64()>ignoreHover) panel.show(false);
            } else if (evt==NIN_SELECT || evt==NIN_KEYSELECT || evt==WM_LBUTTONUP) {
                panel.show(true);
            } else if (evt==WM_LBUTTONDBLCLK) { requestMobileRefresh=true; SetEvent(refresh.h); }
            else if (evt==WM_CONTEXTMENU || (!version4 && evt==WM_RBUTTONUP)) {
                POINT pt{};GetCursorPos(&pt);
                if (version4 && GET_X_LPARAM(w)!=-1) pt={GET_X_LPARAM(w),GET_Y_LPARAM(w)};
                menu(pt);
            }
            return 0;
        }
        case settingsAction:
            if (dialog) settingsTool(reinterpret_cast<HWND>(l),UINT(w));
            return 0;
        case WM_COMMAND: command(LOWORD(w));return 0;
        case readingMessage:
            panel.busy=true;
            if (panel.shown()) InvalidateRect(panel.window,nullptr,FALSE);
            return 0;
        case dataMessage:{
            std::unique_ptr<Snapshot> incoming(reinterpret_cast<Snapshot*>(l));
            hardware=std::move(*incoming);
            SYSTEMTIME now{};GetLocalTime(&now);
            wchar_t time[20];swprintf(time,20,L"%02d:%02d:%02d",now.wHour,now.wMinute,now.wSecond);
            panel.updated=time;panel.initial=panel.busy=false;
            mobile.tick(GetTickCount64());
            bool forceMobile=requestMobileRefresh;
            requestMobileRefresh=false;
            rebuild(forceMobile);
            return 0;
        }
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:case WM_DISPLAYCHANGE:
            if (panel.window) {updateIcon(true);if(panel.shown())panel.show(panel.pinned,true);}
            return 0;
        case WM_POWERBROADCAST:
            if (w==PBT_APMRESUMEAUTOMATIC || w==PBT_APMRESUMESUSPEND) {
                if (mobile.host) {mobile.tick(GetTickCount64());rebuild();}
                requestMobileRefresh=true;
                SetTimer(hwnd,deviceTimer,1300,nullptr);
            }
            return TRUE;
        case WM_DEVICECHANGE:
            if (w==DBT_DEVNODES_CHANGED || w==DBT_DEVICEARRIVAL || w==DBT_DEVICEREMOVECOMPLETE) {
                requestMobileRefresh=true;
                SetTimer(hwnd,deviceTimer,900,nullptr);
            }
            return TRUE;
        case WM_TIMER:
            if (w==mobileTimer && mobile.host) {
                auto now=GetTickCount64();
                if (mobile.tick(now) || now>=nextAge) {nextAge=now+30000;rebuild();}
            }
            if (w==deviceTimer) {KillTimer(hwnd,deviceTimer);SetEvent(refresh.h);}
            if (w==iconRetry) updateIcon(true);
            return 0;
        case WM_CLOSE: DestroyWindow(hwnd);return 0;
        case WM_DESTROY:{
            SetEvent(stop.h);
            auto n=notification();
            Shell_NotifyIconW(NIM_DELETE,&n);
            if (icon) DestroyIcon(icon);
            PostQuitMessage(0);return 0;
        }
        }
        return DefWindowProcW(hwnd,msg,w,l);
    }
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
        if (msg==WM_NCCREATE) {
            auto app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            app->hwnd=hwnd;
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
        }
        auto app=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        return app?app->process(msg,w,l):DefWindowProcW(hwnd,msg,w,l);
    }
    int run() {
        WNDCLASSW wc{};
        wc.hInstance=instance;wc.lpfnWndProc=proc;wc.lpszClassName=windowClass;
        wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(ICON_APP));
        if (!stop || !refresh || !RegisterClassW(&wc) ||
            !CreateWindowExW(WS_EX_TOOLWINDOW,windowClass,title,WS_POPUP,0,0,0,0,nullptr,nullptr,instance,this) ||
            !panel.create(hwnd,&snapshot,&opt)) {
            error(nullptr,L"无法创建托盘窗口。");return 1;
        }
        panel.busy=true;
        mobile.load();
        if (mobile.host) SetTimer(hwnd,mobileTimer,500,nullptr);
        requestMobileRefresh=true;
        updateIcon();
        worker={hwnd,stop.h,refresh.h};
        Handle thread(reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,poll,&worker,0,nullptr)));
        if (!thread) {error(hwnd,L"无法启动读取线程。");DestroyWindow(hwnd);return 1;}
        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0)>0) {
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        SetEvent(stop.h);
        if (WaitForSingleObject(thread.h,3000)!=WAIT_OBJECT_0) ExitProcess(0);
        while (PeekMessageW(&msg,nullptr,dataMessage,dataMessage,PM_REMOVE)) delete reinterpret_cast<Snapshot*>(msg.lParam);
        return 0;
    }
};
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    using namespace wt;
    Handle lock(CreateMutexW(nullptr,FALSE,singleton));
    if (!lock) return 1;
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND existing=FindWindowW(windowClass,nullptr);
        if (existing) PostMessageW(existing,WM_COMMAND,menuList,0);
        return 0;
    }
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    App app(instance);
    int code=app.run();
    if (SUCCEEDED(hr)) CoUninitialize();
    return code;
}
