#include "../src/art.hpp"
#include <fstream>
int main(int argc,char** argv) {
    if (argc!=2) return 2;
    std::ofstream out(argv[1],std::ios::binary);
    auto u8=[&](unsigned v){out.put(char(v));};
    auto u16=[&](unsigned v){u8(v);u8(v>>8);};
    auto u32=[&](unsigned v){u16(v);u16(v>>16);};
    const int sizes[]={16,32,48,64};
    u16(0);u16(1);u16(4);
    int offset=6+4*16;
    for (int s:sizes) {
        int n=40+s*s*4+((s+31)/32)*4*s;
        u8(s);u8(s);u16(0);u16(1);u16(32);u32(n);u32(offset);offset+=n;
    }
    for (int s:sizes) {
        u32(40);u32(s);u32(s*2);u16(1);u16(32);u32(0);u32(s*s*4);
        u32(0);u32(0);u32(0);u32(0);
        for (int y=s-1;y>=0;y--) for (int x=0;x<s;x++) {
            auto pixel=wt::ringPixel(x,y,s,0x72e4c7,true);
            unsigned alpha=pixel>>24;
            if (alpha) for (int k=0;k<24;k+=8) u8(((pixel>>k)&255)*255/alpha);
            else {u8(0);u8(0);u8(0);}
            u8(alpha);
        }
        for (int i=0;i<s*((s+31)/32);i++) u32(0);
    }
    return out?0:1;
}
