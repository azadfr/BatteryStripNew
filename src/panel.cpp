#include "panel.hpp"
#include <shellscalingapi.h>
#include <windowsx.h>

namespace wt {
HICON trayIcon(Color state,bool light,int size) {
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=size;info.bmiHeader.biHeight=-size;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    void* bits=nullptr;
    auto dib=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (!dib) return nullptr;
    auto rgb=iconColor(state,light);
    auto dst=static_cast<std::uint32_t*>(bits);
    for (int y=0;y<size;y++) for (int x=0;x<size;x++) *dst++=ringPixel(x,y,size,rgb);
    Bytes maskBits(((size+15)/16)*2*size);
    HBITMAP mask=CreateBitmap(size,size,1,1,maskBits.data());
    ICONINFO i{TRUE,0,0,mask,dib};
    HICON icon=mask?CreateIconIndirect(&i):nullptr;
    DeleteObject(dib); if (mask) DeleteObject(mask);
    return icon;
}
namespace {
constexpr int row=58, head=52, foot=41;
constexpr UINT closeTimer=400;
struct Palette {
    COLORREF bg,fg,sub,line,accent,yellow,red,track;
};
constexpr Palette lightColors={RGB(252,253,254),RGB(23,39,51),RGB(87,106,120),RGB(228,233,237),
    RGB(0,121,103),RGB(166,100,0),RGB(194,46,53),RGB(226,234,234)};
constexpr Palette darkColors={RGB(30,34,40),RGB(245,248,251),RGB(166,180,192),RGB(52,61,70),
    RGB(104,223,194),RGB(255,198,76),RGB(255,112,118),RGB(59,72,78)};

struct Pen {
    HDC dc;
    HPEN pen;
    HGDIOBJ old;
    Pen(HDC d,COLORREF c,int w):dc(d),pen(CreatePen(PS_SOLID,w,c)),old(SelectObject(d,pen)){}
    ~Pen(){SelectObject(dc,old); DeleteObject(pen);}
};
void rect(HDC dc,int x,int y,int right,int bottom,COLORREF color) {
    RECT r{x,y,right,bottom};
    SetDCBrushColor(dc,color); FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
void symbol(HDC dc,int x,int y,Kind kind,int dpi,COLORREF color) {
    auto s=[=](int n){return MulDiv(n,dpi,96);};
    Pen pen(dc,color,s(2));
    auto brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
    auto line=[&](int a,int b,int c,int d){MoveToEx(dc,x+s(a),y+s(b),nullptr);LineTo(dc,x+s(c),y+s(d));};
    auto box=[&](int a,int b,int c,int d,int t){RoundRect(dc,x+s(a),y+s(b),x+s(c),y+s(d),s(t),s(t));};
    if (kind==Kind::mouse) {
        box(5,1,20,24,14); line(12,6,12,10);
    } else if (kind==Kind::keyboard) {
        box(1,5,24,21,5);
        for (int k=5;k<22;k+=5) {line(k,10,k+1,10);line(k,13,k+1,13);}
        line(8,17,17,17);
    } else if (kind==Kind::headset) {
        Arc(dc,x+s(2),y+s(2),x+s(23),y+s(23),x+s(25),y+s(13),x,y+s(13));
        box(2,12,8,22,4);box(17,12,23,22,4);
    } else if (kind==Kind::phone || kind==Kind::tablet) {
        int left=kind==Kind::phone?6:2;
        box(left,1,25-left,24,5);line(11,20,14,20);
    } else {
        box(1,6,21,20,4);line(24,11,24,15);line(6,13,14,13);
    }
    SelectObject(dc,brush);
}
} // namespace

bool Panel::create(HWND parent,const Snapshot* snapshot,const Options* opt) {
    owner=parent;data=snapshot;options=opt;
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"WirelessTray.Panel";
    wc.lpfnWndProc=proc;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.style=CS_DROPSHADOW;
    if (!RegisterClassW(&wc)) return false;
    window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,wc.lpszClassName,L"无线设备电量",
        WS_POPUP,0,0,1,1,parent,nullptr,wc.hInstance,this);
    return window!=nullptr;
}
void Panel::show(bool pin,bool reposition) {
    if (shown() && !reposition) {
        if (pin) { pinned=true;KillTimer(window,closeTimer);SetForegroundWindow(window);InvalidateRect(window,nullptr,FALSE); }
        return;
    }
    pinned=pin; leave=0;
    NOTIFYICONIDENTIFIER id{};
    id.cbSize=sizeof(id);id.hWnd=owner;id.uID=trayId;
    if (FAILED(Shell_NotifyIconGetRect(&id,&anchor)) || IsRectEmpty(&anchor)) {
        POINT p{};GetCursorPos(&p);
        anchor={p.x-14,p.y-14,p.x+14,p.y+14};
    }
    MONITORINFO mi{};mi.cbSize=sizeof(mi);
    GetMonitorInfoW(MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST),&mi);
    auto work=mi.rcWork;
    UINT dx=96,dy=96;
    GetDpiForMonitor(MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST),MDT_EFFECTIVE_DPI,&dx,&dy);
    dpi=int(dx);
    int width=std::min(scale(390),int(work.right-work.left)-12);
    int above=std::clamp(int(anchor.top),int(work.top),int(work.bottom))-work.top;
    int below=work.bottom-std::clamp(int(anchor.bottom),int(work.top),int(work.bottom));
    int space=std::max(above,below);
    capacity=std::max(1,(space-scale(head+foot+22))/scale(row));
    int height=scale(head+foot+row*std::clamp(count(),1,capacity));
    int x=std::clamp(int((anchor.left+anchor.right)/2)-width/2,int(work.left)+5,int(work.right)-width-5);
    int y=above>=below?std::min(int(anchor.top),int(work.bottom))-height-scale(6)
                      :std::max(int(anchor.bottom),int(work.top))+scale(6);
    y=std::clamp(y,int(work.top)+4,std::max(int(work.top)+4,int(work.bottom)-height-4));
    first=std::clamp(first,0,std::max(0,count()-capacity));
    SetWindowPos(window,HWND_TOPMOST,x,y,width,height,SWP_NOACTIVATE);
    int radius=scale(20);
    HRGN region=CreateRoundRectRgn(0,0,width+1,height+1,radius,radius);
    if (region && !SetWindowRgn(window,region,TRUE)) DeleteObject(region);
    ShowWindow(window,SW_SHOWNOACTIVATE);
    if (pin) { KillTimer(window,closeTimer); if(!reposition) SetForegroundWindow(window); }
    else SetTimer(window,closeTimer,100,nullptr);
    InvalidateRect(window,nullptr,FALSE);
}
void Panel::hide() {
    if (!window) return;
    pinned=false;leave=0;first=0;KillTimer(window,closeTimer);
    ShowWindow(window,SW_HIDE);
}
void Panel::scroll(int n) {
    first=std::clamp(first+n,0,std::max(0,count()-capacity));
    InvalidateRect(window,nullptr,FALSE);
}
void Panel::paint() {
    PAINTSTRUCT ps{};
    HDC target=BeginPaint(window,&ps);
    RECT area{};GetClientRect(window,&area);
    const int w=area.right,h=area.bottom;
    HDC dc=CreateCompatibleDC(target);
    HBITMAP image=CreateCompatibleBitmap(target,w,h);
    auto old=SelectObject(dc,image);
    SetBkMode(dc,TRANSPARENT);
    auto s=[&](int n){return scale(n);};
    auto font=[&](int pixels,int weight){
        return CreateFontW(-s(pixels),0,0,0,weight,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    };
    HFONT large=font(17,FW_SEMIBOLD),body=font(14,FW_MEDIUM),small=font(12,FW_NORMAL),number=font(16,FW_SEMIBOLD);
    auto label=[&](const Str& text,HFONT f,COLORREF ink,int l,int top,int r,int bottom,UINT align=DT_LEFT) {
        RECT a{l,top,r,bottom};
        auto before=SelectObject(dc,f); SetTextColor(dc,ink);
        DrawTextW(dc,text.c_str(),-1,&a,align|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,before);
    };
    const auto& p=lightTheme(false)?lightColors:darkColors;
    rect(dc,0,0,w,h,p.bg);
    label(L"无线设备",large,p.fg,s(19),s(2),w-s(140),s(head));
    Str total=std::to_wstring(count())+L" 台";
    if (count()>capacity) total=std::to_wstring(first+1)+L"–"+std::to_wstring(first+capacity)+L" / "+std::to_wstring(count());
    label(total,small,p.sub,s(105),s(5),w-s(112),s(head));
    if (count()>capacity) {
        label(L"上页",body,first?p.accent:p.sub,w-s(151),0,w-s(103),s(head),DT_CENTER);
        label(L"下页",body,first+capacity<count()?p.accent:p.sub,w-s(103),0,w-s(55),s(head),DT_CENTER);
    }
    label(pinned?L"关闭":L"固定",body,p.accent,w-s(56),0,w-s(8),s(head),DT_CENTER);
    rect(dc,s(16),s(head)-1,w-s(16),s(head),p.line);
    if (!count()) {
        Str msg=initial?L"正在读取设备…":data->problem.empty()?L"暂未检测到无线设备":data->problem;
        label(msg,body,p.sub,s(12),s(head),w-s(12),h-s(foot),DT_CENTER);
    }
    for (int i=first;i<std::min(first+capacity,count());++i) {
        const auto& d=data->devices[i];
        const int y=s(head+(i-first)*row);
        const bool known=validLevel(d.level);
        auto c=colorFor(d.level,*options);
        COLORREF ink=!known?p.sub:c==Color::red?p.red:c==Color::yellow?p.yellow:p.accent;
        symbol(dc,s(18),y+s(16),d.kind,dpi,p.sub);
        label(d.name,body,p.fg,s(56),y+s(6),w-s(92),y+s(31));
        Str detail=d.detail;
        if (!known && !contains(detail,L"未上报") && !contains(detail,L"休眠") && !contains(detail,L"离线")) detail+=L"  ·  未上报电量";
        label(detail,small,p.sub,s(56),y+s(30),w-s(86),y+s(50));
        label(percent(d.level),number,ink,w-s(85),y+s(7),w-s(20),y+s(34),DT_RIGHT);
        if (known) {
            int left=w-s(74),right=w-s(20);
            rect(dc,left,y+s(38),right,y+s(42),p.track);
            rect(dc,left,y+s(38),left+MulDiv(right-left,d.level,100),y+s(42),ink);
        }
        if (i+1<std::min(first+capacity,count())) rect(dc,s(56),y+s(row)-1,w-s(18),y+s(row),p.line);
    }
    int base=h-s(foot);
    rect(dc,s(16),base,w-s(16),base+1,p.line);
    Str status=busy?L"读取中…":L"更新于 "+updated;
    if (!initial && !busy && !data->problem.empty()) status=data->problem;
    label(status,small,p.sub,s(19),base,w-s(141),h);
    label(L"刷新",body,p.accent,w-s(124),base,w-s(66),h,DT_CENTER);
    label(L"设置",body,p.accent,w-s(66),base,w-s(8),h,DT_CENTER);
    BitBlt(target,0,0,w,h,dc,0,0,SRCCOPY);
    for (auto f:{large,body,small,number}) DeleteObject(f);
    SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);EndPaint(window,&ps);
}
LRESULT CALLBACK Panel::proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_NCCREATE) {
        auto p=static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        p->window=hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
    }
    auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!p) return DefWindowProcW(hwnd,msg,w,l);
    switch(msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:p->paint();return 0;
    case WM_MOUSEACTIVATE: return p->pinned?MA_ACTIVATE:MA_NOACTIVATE;
    case WM_CLOSE:p->hide();return 0;
    case WM_MOUSEWHEEL:p->scroll(GET_WHEEL_DELTA_WPARAM(w)>0?-1:1);return 0;
    case WM_KEYDOWN:
        if (w==VK_ESCAPE) p->hide();
        if (w==VK_UP || w==VK_DOWN) p->scroll(w==VK_UP?-1:1);
        if (w==VK_PRIOR || w==VK_NEXT) p->scroll(w==VK_PRIOR?-p->capacity:p->capacity);
        return 0;
    case WM_LBUTTONUP:{
        RECT r{};GetClientRect(hwnd,&r);
        int right=r.right-GET_X_LPARAM(l),y=GET_Y_LPARAM(l);
        if (y<p->scale(head)) {
            if (right<p->scale(56)) {
                if (p->pinned) p->hide();else p->show(true);
            } else if (p->count()>p->capacity && right<p->scale(151)) {
                p->scroll(right<p->scale(103)?p->capacity:-p->capacity);
            }
        } else if (y>r.bottom-p->scale(foot) && right<p->scale(124))
            PostMessageW(p->owner,WM_COMMAND,right<p->scale(66)?menuSettings:menuRefresh,0);
        return 0;
    }
    case WM_TIMER:
        if (w==closeTimer && !p->pinned) {
            POINT pt{};GetCursorPos(&pt);
            RECT r{};GetWindowRect(hwnd,&r);InflateRect(&r,4,4);
            if (PtInRect(&r,pt) || PtInRect(&p->anchor,pt)) p->leave=0;
            else if (!p->leave) p->leave=GetTickCount64();
            else if (GetTickCount64()-p->leave>300) p->hide();
        }
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
