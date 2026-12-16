#pragma once
#include "win.hpp"
#include "art.hpp"
#include <shellapi.h>

namespace wt {
constexpr UINT menuRefresh=10,menuSettings=11,menuReceiver=12,menuCopy=13,menuExit=14,menuList=15;
constexpr UINT trayId=1;
struct Panel {
    HWND owner=nullptr,window=nullptr;
    const Snapshot* data=nullptr;
    const Options* options=nullptr;
    bool pinned=false,initial=true,busy=false;
    int first=0,capacity=1,dpi=96;
    RECT anchor{};
    ULONGLONG leave=0;
    Str updated;
    int scale(int value) const {return MulDiv(value,dpi,96);}
    int count() const {return int(data->devices.size());}
    bool shown() const {return window && IsWindowVisible(window);}
    bool create(HWND parent,const Snapshot* snapshot,const Options* opt);
    void show(bool pin,bool reposition=false);
    void hide();
    void paint();
    void scroll(int n);
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
};
HICON trayIcon(Color state,bool light,int size);
}
