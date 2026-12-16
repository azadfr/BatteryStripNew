#include "../src/art.hpp"
#include "../src/mobile.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace wt;
static int checks;
#define CHECK(x) do { ++checks; if (!(x)) {std::fprintf(stderr,"FAIL %s line %d\n", #x,__LINE__); std::exit(1);} } while(false)
static void options() {
    Options o;
    CHECK(o.valid()); CHECK(o.yellow==30);CHECK(o.red==15);CHECK(o.seconds==60);
    for (int y=-1;y<=101;y++) for(int r=-1;r<=101;r++) {
        o.yellow=y;o.red=r;
        bool ok=r>=0 && r<y && y<=100;
        CHECK(o.valid()==ok);
        if (ok) for (int n=-1;n<=101;n++) {
            auto color=colorFor(n,o);
            CHECK((color==Color::red)==(n>=0 && n<r));
            CHECK((color==Color::yellow)==(n>=r && n<y));
            CHECK((color==Color::normal)==(n<0 || n>=y));
        }
    }
    o=Options{};
    for (int sec:{-1,0,1,2,60,86399,86400,86401,10000000}) {
        o.seconds=sec;CHECK(o.valid()==(sec>=1 && sec<=86400));
    }
    for (auto s:{L"",L"-2",L"2.2",L" 1",L"9a",L"5000000",L"0x10"}) CHECK(decimal(s)==-1);
    CHECK(decimal(L"00015")==15);CHECK(decimal(L"86400")==86400);
    CHECK(nextReadMs(1,0)==1000);CHECK(nextReadMs(60,2650)==57350);
    CHECK(nextReadMs(1,1200)==1000);CHECK(nextReadMs(86400,0)==86400000);
}
static void multipleDevices() {
    Snapshot s;
    Options o;
    CHECK(s.minimum()==-1);CHECK(colorFor(s.minimum(),o)==Color::normal);
    s.devices.push_back({L"a",L"VGN 蜻蜓 3 Pro",L"2.4 GHz",Kind::mouse,66});
    s.devices.push_back({L"b",L"RK R75 PRO",L"2.4 GHz",Kind::keyboard,30});
    for (auto name:{L"MAIDIAN K902",L"vivo TWS3",L"Bose QC35"}) {
        Link l;l.name=name;l.root=true;l.connected=true;l.battery=70;
        auto d=connectedDevice(name,l);
        CHECK(d.has_value());s.devices.push_back(*d);
    }
    CHECK(s.devices.size()==5); CHECK(s.minimum()==30);
    CHECK(colorFor(s.minimum(),o)==Color::normal);
    s.devices[2].level=29;
    CHECK(colorFor(s.minimum(),o)==Color::yellow);
    s.devices[3].level=15;
    CHECK(colorFor(s.minimum(),o)==Color::yellow);
    s.devices[4].level=14;
    CHECK(colorFor(s.minimum(),o)==Color::red);
    std::reverse(s.devices.begin(),s.devices.end());CHECK(s.minimum()==14);
    s.devices.erase(s.devices.begin()); CHECK(colorFor(s.minimum(),o)==Color::yellow);
    s.devices[0].level=-1;s.devices[1].level=255;CHECK(s.minimum()==30);
    for (int i=0;i<64;i++) s.devices.push_back({std::to_wstring(i),L"同名键盘",L"蓝牙",Kind::keyboard,92});
    s.devices.back().level=0;
    s.finish();CHECK(s.devices.size()==68);CHECK(s.minimum()==0);CHECK(colorFor(s.minimum(),o)==Color::red);
    for (size_t i=1;i<s.devices.size();i++) CHECK(s.devices[i].name!=s.devices[i-1].name);
    Link detached; detached.name=L"Keyboard"; detached.battery=2; detached.root=true;
    CHECK(!connectedDevice(L"paired",detached));
    detached.connected=true;detached.root=false;CHECK(!connectedDevice(L"profile",detached));
    detached.root=true;detached.battery=255;
    CHECK(connectedDevice(L"connected",detached)->level==-1);
    Link k902;k902.name=L"K902Pro";k902.root=true;k902.connected=true;k902.battery=68;
    auto k902Bt=connectedDevice(L"K902Pro",k902);
    CHECK(k902Bt.has_value() && k902Bt->kind==Kind::keyboard && k902Bt->level==68);
    CHECK(displayName(L"R75Pro")==L"RK R75 PRO");CHECK(displayName(L"麦点 K902")==L"MAIDIAN K902");
    CHECK(classify(L"MAIDIAN K902")==Kind::keyboard);CHECK(classify(L"K902Pro")==Kind::keyboard);
    CHECK(classify(L"VGN Dragonfly3 Pro")==Kind::mouse);CHECK(classify(L"VXE V3 PRO NK")==Kind::mouse);
    CHECK(classify(L"vivo TWS 3")==Kind::headset);CHECK(bose35(L"Bose QuietComfort 35 II"));
    CHECK(!bose35(L"Bose QC45"));CHECK(!vivo3(L"vivo TWS 4"));
    CHECK(receiverName(L"2.4G Wireless Receiver"));CHECK(!receiverName(L"K902Pro"));
    CHECK(!receiverName(L"MAIDIAN K902"));
    CHECK(k902WiredUsb(L"05AC:0256",L"K902Pro"));
    CHECK(k902WiredUsb(L"1234:5678",L"K902Pro"));
    CHECK(k902WiredUsb(L"1234:5678",L"MAIDIAN K902"));
    CHECK(!k902WiredUsb(L"1234:5678",L"USB Keyboard"));
    CHECK(!receiverName(L"USB Keyboard"));
    CHECK(strength(128,0,255)==50);CHECK(strength(5,0,10)==50);
    CHECK(strength(100,0,100)==100);CHECK(strength(0,0,100)==0);
    CHECK(strength(255,0,100)==-1);CHECK(strength(0,0,0)==-1);
}
static void packets() {
    Endpoint e{0x391d,0x1a03,0xff01,16,65,65,0,0,0};
    CHECK(match(e)==Protocol::dragonfly);
    for (auto field:{&Endpoint::vid,&Endpoint::pid,&Endpoint::page,&Endpoint::usage,&Endpoint::in,&Endpoint::out}) {
        auto other=e;other.*field+=1;CHECK(match(other)==Protocol::none);
    }
    e.inId=1;CHECK(match(e)==Protocol::none);e.inId=0;e.outId=-1;CHECK(match(e)==Protocol::none);
    Endpoint sonix{0x342d,0xe485,0xff60,0x61,33,33,0,0,0};
    CHECK(match(sonix)==Protocol::sonix);sonix.pid=0xe487;CHECK(match(sonix)==Protocol::sonix);
    sonix.in=65;CHECK(match(sonix)==Protocol::none);
    Endpoint by{0x3554,0xfa09,0xff02,2,20,20,0,19,19};
    CHECK(match(by)==Protocol::by);by.outId=0;CHECK(match(by)==Protocol::none);
    by.outId=19;by.feature=8;by.in=0;CHECK(match(by)==Protocol::none);
    CHECK(match({0x41e4,0x2001,0xff02,2,20,20,0,19,19})==Protocol::by);
    CHECK(match({0x5253,0x1021,0xff01,1,0,0,65,-1,-1,true})==Protocol::mchoseA7);
    CHECK(match({0x5253,0x1021,0xff01,1,0,0,65,-1,-1,false})==Protocol::none);
    Endpoint atk{0x373b,0x1216,0xff05,1,64,64,0,8,8};
    CHECK(match(atk)==Protocol::atkBitmouse);
    for (auto field:{&Endpoint::vid,&Endpoint::pid,&Endpoint::page,&Endpoint::usage,&Endpoint::in,&Endpoint::out}) {
        auto other=atk;other.*field+=1;CHECK(match(other)==Protocol::none);
    }
    auto otherAtk=atk;otherAtk.inId=7;CHECK(match(otherAtk)==Protocol::none);
    otherAtk=atk;otherAtk.outId=7;CHECK(match(otherAtk)==Protocol::none);
    Endpoint wrongCollection{0x373b,0x1216,0xffb3,1,65,13,0,0,0};
    CHECK(match(wrongCollection)==Protocol::none);
    CHECK(query(Protocol::none).empty());
    for (auto proto:{Protocol::dragonfly,Protocol::sonix,Protocol::by,Protocol::mchoseA7,Protocol::atkBitmouse}) {
        CHECK(levelFrom(proto,query(proto))==-1);CHECK(levelFrom(proto,{})==-1);
    }
    auto v=query(Protocol::dragonfly);
    CHECK(v.size()==65 && v[0]==0 && v[1]==85 && v[2]==48);
    v[1]=0;
    auto s=query(Protocol::sonix); CHECK(s.size()==33 && s.back()==0x21);
    auto b=query(Protocol::by);CHECK(b.size()==20 && b[1]==74 && b.back()==0x5e);
    auto m=query(Protocol::by,true);CHECK(m.back()==0x19);CHECK(!rkV2(m));
    auto atkQuery=query(Protocol::atkBitmouse);
    CHECK(atkQuery.size()==64 && atkQuery[0]==0x08 && atkQuery[1]==0x7d);
    CHECK(atkQuery[2]==0x72 && atkQuery[3]==0x02 && atkQuery[4]==0x00);
    CHECK(atkQuery[5]==0x01 && atkQuery[6]==0x07 && atkQuery[7]==0x01 && atkQuery[8]==0x00);
    unsigned atkChecksum=0;for(size_t i=2;i<atkQuery.size();++i)atkChecksum+=atkQuery[i];
    CHECK(atkQuery[1]==(atkChecksum&0xff));
    Bytes atkReply(64);atkReply[0]=0x08;atkReply[1]=0x72;atkReply[2]=0x00;
    atkReply[3]=0x05;atkReply[4]=0x00;atkReply[5]=0x07;atkReply[6]=0x01;
    atkReply[7]=90;atkReply[8]=0xbc;atkReply[9]=0x10; // stale bytes after payload are ignored
    CHECK(levelFrom(Protocol::atkBitmouse,atkReply)==90);
    auto invalidAtk=atkReply;invalidAtk[2]=0xff;CHECK(levelFrom(Protocol::atkBitmouse,invalidAtk)==-1);
    invalidAtk=atkReply;invalidAtk[5]=0x0f;CHECK(levelFrom(Protocol::atkBitmouse,invalidAtk)==-1);
    invalidAtk=atkReply;invalidAtk[6]=0;CHECK(levelFrom(Protocol::atkBitmouse,invalidAtk)==-1);
    invalidAtk=atkReply;invalidAtk[7]=0;CHECK(levelFrom(Protocol::atkBitmouse,invalidAtk)==-1);
    invalidAtk=atkReply;invalidAtk[7]=101;CHECK(levelFrom(Protocol::atkBitmouse,invalidAtk)==-1);
    invalidAtk=atkReply;invalidAtk.pop_back();CHECK(levelFrom(Protocol::atkBitmouse,invalidAtk)==-1);
    m[5]=3;m[9]=5;m[10]=0x24;CHECK(rkV2(m));m[10]++;CHECK(!rkV2(m));
    for (int n=0;n<256;n++) {
        v[9]=n;CHECK(levelFrom(Protocol::dragonfly,v)==(n<=100?n:-1));
        s[4]=n;s.back()=sum8(s);CHECK(levelFrom(Protocol::sonix,s)==(n>0 && n<=100?n:-1));
        s.back()^=0x40;CHECK(levelFrom(Protocol::sonix,s)==-1);
        b[4]=2;b[5]=n;b[6]=1;b.back()=sum8(b);
        CHECK(levelFrom(Protocol::by,b)==(n>0 && n<=100?n:-1));
    }
    v[9]=73;v[10]=1;CHECK(levelFrom(Protocol::dragonfly,v)==-1);
    v[10]=0;v.pop_back();CHECK(levelFrom(Protocol::dragonfly,v)==-1);
    Bytes a(65);a[0]=0x11;a[1]=0xf9;a[2]=0xac;a[3]=0xad;a[13]=0x9d;
    CHECK(levelFrom(Protocol::mchoseA7,a)==98);
    b[5]=54;b[1]=5;CHECK(levelFrom(Protocol::by,b)==-1);
}
static void headphones() {
    Bytes bose{0,1,3,0,2,2,3,1,70},f;
    CHECK(popFrame(bose,false,f));CHECK(boseBattery(f)==-1);
    CHECK(popFrame(bose,false,f));CHECK(boseBattery(f)==70);
    CHECK(!popFrame(bose,false,f));CHECK(boseBattery({2,2,3,1,0})==0);
    CHECK(boseBattery({2,2,3,1,255})==-1);
    Bytes ga{0xff,4,0,0,0,10,0x83,0,0xff,4,0,5,0,27,0x82,7,0,8,52,255,0};
    for (size_t split=0;split<=ga.size();++split) {
        Bytes buffer(ga.begin(),ga.begin()+split);
        if (split<8) CHECK(!popFrame(buffer,true,f));
        buffer.insert(buffer.end(),ga.begin()+split,ga.end());
        CHECK(popFrame(buffer,true,f));CHECK(gaia(f,10,0x8300));
        CHECK(popFrame(buffer,true,f));auto r=vivoBattery(f);
        CHECK(r.left==8 && r.right==52 && r.box==-1 && r.minimum()==8);
        CHECK(buffer.empty());
    }
    f[8]=1;CHECK(vivoBattery(f).minimum()==-1);
    CHECK((Buds{99,82,2}.minimum()==2));
}
static void robustness() {
    std::mt19937 random(44);
    for (int i=0;i<15000;i++) {
        Bytes frame(random()%100);
        for(auto& b:frame)b=std::uint8_t(random());
        for (auto p:{Protocol::none,Protocol::by,Protocol::dragonfly,Protocol::sonix,Protocol::mchoseA7,Protocol::atkBitmouse}) {
            auto v=levelFrom(p,frame);CHECK(v==-1 || validLevel(v));
        }
        CHECK(boseBattery(frame)<=100); CHECK(vivoBattery(frame).minimum()<=100);
        Bytes output;
        while (popFrame(frame,(random()&1)!=0,output)) CHECK(output.size()>=4);
    }
    for (auto size:{16,20,24,32,48,64}) {
        int lit=0;
        for (int y=0;y<size;y++) for(int x=0;x<size;x++) {
            auto normal=ringPixel(x,y,size,iconColor(Color::normal,false));
            auto warn=ringPixel(x,y,size,iconColor(Color::yellow,false));
            auto danger=ringPixel(x,y,size,iconColor(Color::red,false));
            CHECK((normal>>24)==(warn>>24) && (normal>>24)==(danger>>24));
            if (normal>>24) lit++;
        }
        CHECK(lit>size*size/6 && lit<size*size*3/4);
    }
}
static void namingAndMobile() {
    Snapshot base;
    base.devices={{L"BT-a",L"vivo TWS 3",L"蓝牙",Kind::headset,81},
                  {L"usb-a",L"Mouse",L"2.4 GHz",Kind::mouse,62},
                  {L"BT-b",L"vivo TWS 3",L"蓝牙",Kind::headset,50}};
    auto shown=base;
    std::map<Str,Str> names{{L"BT-a",L" 测试  "},{L"usb-a",L"测试"},{L"BT-b",L"测试 · 1"}};
    shown.applyNames([&](const Str& id){return names[id];});
    shown.finish();
    CHECK(shown.devices[0].name==L"测试 · 2");
    CHECK(shown.devices[1].name==L"测试 · 3");
    CHECK(shown.devices[2].name==L"测试 · 1");
    CHECK(shown.devices[1].kind==Kind::headset && shown.minimum()==50);
    CHECK(vivo3(base.devices[0].name));
    CHECK(cleanName(L"　 \t ").empty());
    CHECK(cleanName(L"　 a\rb ").compare(L"a b")==0);
    base.applyNames([](const Str&){return L"  ";});
    CHECK(base.devices[1].name==L"Mouse");
    CHECK(privateV4(0x0affffff) && privateV4(0xc0a80001) && privateV4(0xac100000) && privateV4(0xac1fffff));
    CHECK(!privateV4(0xac0fffff) && !privateV4(0xac200000) && !privateV4(0x7f000001) && !privateV4(0x08080808));
    Slots slots{};
    for (size_t i=0;i<slots.size();++i) {
        auto& item=slots[i];
        Payload body{{0,0,0,0,0,2,0,1,std::uint8_t(i*25),std::uint8_t(i%2)}};
        CHECK(!item.update(body,1,20));
        CHECK(!item.update(body,251074,20));
        CHECK(item.update(body,131073,20));
        CHECK(!item.update(body,131073,21));
        CHECK(item.row(i,21).level==int(i*25));
        CHECK(item.row(i,21).name==profiles[i].name);
        CHECK(item.charging==(i%2==1));
        body[7]=2;body[8]=101;
        CHECK(!item.update(body,131074,22));
        body[8]=55;body[9]=2;
        CHECK(!item.update(body,131074,22));
        CHECK(!item.expire(20+expiryMs-1));
        base.devices.push_back(item.row(i,21));
    }
    CHECK(base.minimum()==0);
    for (size_t i=0;i<slots.size();++i) {
        CHECK(slots[i].expire(20+expiryMs));
        CHECK(!slots[i].expire(21+expiryMs));
        base.devices[3+i]=slots[i].row(i,21+expiryMs);
        CHECK(contains(base.devices[3+i].detail,L"离线"));
    }
    CHECK(base.minimum()==50);
}
int main() {
    namingAndMobile();
    options();multipleDevices();packets();headphones();robustness();
    std::printf("PASS  %d assertions\n",checks);
}
