// Windows-only integration test. It never opens a receiver, saves settings or sets autostart.
#include "../src/main.cpp"
#include <cstdlib>
using namespace wt;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"FAIL %s at %d Win32=%lu\n",#x,__LINE__,GetLastError()); return 1;} } while(false)
int main() {
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&cc);
    HINSTANCE h=GetModuleHandleW(nullptr);
    CHECK(LoadIconW(h,MAKEINTRESOURCEW(ICON_APP)));
    HWND owner=CreateWindowW(L"STATIC",L"Smoke",WS_POPUP,0,0,20,20,nullptr,nullptr,h,nullptr);
    CHECK(owner);
    HWND dlg=CreateDialogParamW(h,MAKEINTRESOURCEW(DLG_SETTINGS),owner,settingsDialog,0);
    CHECK(dlg);
    CHECK(GetDlgItem(dlg,BTN_NAMES) && GetDlgItem(dlg,BTN_COPY) && GetDlgItem(dlg,BTN_MOBILE));
    fillOptions(dlg,Options{},false);
    CHECK(IsWindowEnabled(GetDlgItem(dlg,IDOK)));
    SetDlgItemTextW(dlg,ED_RED,L"30");
    CHECK(!IsWindowEnabled(GetDlgItem(dlg,IDOK)));
    SetDlgItemTextW(dlg,ED_RED,L"31");
    CHECK(!IsWindowEnabled(GetDlgItem(dlg,IDOK)));
    SetDlgItemTextW(dlg,ED_RED,L"10");
    SetDlgItemTextW(dlg,ED_SECONDS,L"0");
    CHECK(!IsWindowEnabled(GetDlgItem(dlg,IDOK)));
    SetDlgItemTextW(dlg,ED_SECONDS,L"75");
    CHECK(IsWindowEnabled(GetDlgItem(dlg,IDOK)));
    CHECK(readFields(dlg).seconds==75);
    DestroyWindow(dlg);
    DeviceList items={{L"demo1",L"First",L"蓝牙",Kind::mouse,99},
                      {L"demo2",L"Second",L"2.4 GHz",Kind::keyboard,30}};
    dlg=CreateDialogParamW(h,MAKEINTRESOURCEW(DLG_NAMES),owner,namesDialog,reinterpret_cast<LPARAM>(&items));
    CHECK(dlg);
    CHECK(SendDlgItemMessageW(dlg,CB_DEVICE,CB_GETCOUNT,0,0)==2);
    SetDlgItemTextW(dlg,ED_ALIAS,L"示例");
    SendMessageW(dlg,WM_COMMAND,BTN_CLEAR,0);
    CHECK(GetWindowTextLengthW(GetDlgItem(dlg,ED_ALIAS))==0);
    DestroyWindow(dlg);
    Mobile mobile;
    dlg=CreateDialogParamW(h,MAKEINTRESOURCEW(DLG_MOBILE),owner,mobileDialog,reinterpret_cast<LPARAM>(&mobile));
    CHECK(dlg && SendDlgItemMessageW(dlg,CB_PROFILE,CB_GETCOUNT,0,0)==5);
    CHECK(!IsWindowEnabled(GetDlgItem(dlg,BTN_DISABLE)));
    CHECK(!IsWindowEnabled(GetDlgItem(dlg,BTN_FORGET)));
    DestroyWindow(dlg);
    for(auto state:{Color::normal,Color::yellow,Color::red}) for (bool light:{false,true}) {
        HICON icon=trayIcon(state,light,32);
        CHECK(icon);DestroyIcon(icon);
    }
    Snapshot s;Options o;Panel p;
    CHECK(p.create(owner,&s,&o));
    for (int i=0;i<128;i++)
        s.devices.push_back({std::to_wstring(i),L"Simulated",L"HID",Kind(i%6),i-1});
    s.finish();p.updated=L"12:00:00";p.initial=false;
    p.show(false);UpdateWindow(p.window);
    CHECK(p.shown() && p.capacity>0 && p.capacity<p.count());
    int start=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    for(int i=0;i<144;i++){p.scroll(1);UpdateWindow(p.window);}
    CHECK(p.first+p.capacity==p.count());
    CHECK(int(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS))<start+8);
    s.devices.clear();p.show(false,true);CHECK(p.first==0);
    p.show(true);CHECK(p.pinned);
    SendMessageW(p.window,WM_KEYDOWN,VK_ESCAPE,0);CHECK(!p.shown());
    DestroyWindow(owner);
    std::puts("PASS  native Windows dialogs, icons and device panel");
    return 0;
}
