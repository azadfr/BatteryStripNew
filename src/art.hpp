#pragma once
#include <cstdint>
#include "core.hpp"

namespace wt {
// All dimensions are fractions of a fixed icon. Neither ring represents a device.
inline std::uint32_t ringPixel(int x,int y,int size,std::uint32_t rgb,bool tile=false) {
    int a=0,r=0,g=0,b=0;
    for (int j=0;j<6;j++) for (int i=0;i<6;i++) {
        double dx=(x+(i+.5)/6)/size-.5,dy=(y+(j+.5)/6)/size-.5;
        double d=dx*dx+dy*dy;
        double radius=tile?.405:.469;
        bool ring=(d<radius*radius && d>(radius-.085)*(radius-.085)) ||
                  (d<.222*.222 && d>.144*.144);
        auto u=std::max(0.,(dx<0?-dx:dx)-.264);
        auto v=std::max(0.,(dy<0?-dy:dy)-.264);
        if (!ring && (!tile || u*u+v*v>.226*.226)) continue;
        auto ink=ring?rgb:0x162d38u;
        a+=255; r+=int((ink>>16)&255);g+=int((ink>>8)&255);b+=int(ink&255);
    }
    return (unsigned(a/36)<<24)|(unsigned(r/36)<<16)|(unsigned(g/36)<<8)|unsigned(b/36);
}
inline std::uint32_t iconColor(Color c,bool light) {
    if (c==Color::red) return 0xff4848u;
    if (c==Color::yellow) return 0xffc442u;
    return light?0x202020u:0xffffffu;
}
}
