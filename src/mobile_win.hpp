#pragma once
#include "win.hpp"
#include "mobile.hpp"

namespace wt {
struct Mobile {
    Slots slots{};
    ReceiverSocket socket;
    std::uint32_t host=0;
    Millis retry=0;
    void load();
    bool setHost(std::uint32_t ip);
    bool pair(size_t i,bool create);
    bool tick(Millis now);
    Str status() const;
    void addTo(Snapshot& s,Millis now) const;
};
INT_PTR CALLBACK mobileDialog(HWND,UINT,WPARAM,LPARAM);
}
