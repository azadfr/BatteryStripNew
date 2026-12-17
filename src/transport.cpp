#include "mobile.hpp"
#ifdef _WIN32
#include "win.hpp"
#include <winsock2.h>
#include <bcrypt.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

namespace wt {
// Encode Unicode scalar values explicitly, including UTF-16 surrogate pairs on Windows.
static bool utf8Name(const Str& input, std::string& output) {
    output.clear();
    for (size_t i=0;i<input.size();++i) {
        auto cp=std::uint32_t(input[i]);
        if (sizeof(wchar_t)==2 && cp>=0xd800 && cp<=0xdbff) {
            if (++i==input.size()) return false;
            auto low=std::uint32_t(input[i]);
            if (low<0xdc00 || low>0xdfff) return false;
            cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
        }
        if (cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)) return false;
        auto append=[&](std::uint32_t byte) {output.push_back(static_cast<char>(byte));};
        if (cp<=0x7f) append(cp);
        else if (cp<=0x7ff) {append(0xc0|(cp>>6));append(0x80|(cp&63));}
        else if (cp<=0xffff) {append(0xe0|(cp>>12));append(0x80|((cp>>6)&63));append(0x80|(cp&63));}
        else {append(0xf0|(cp>>18));append(0x80|((cp>>12)&63));append(0x80|((cp>>6)&63));append(0x80|(cp&63));}
        if (output.size()>512) return false;
    }
    return true;
}

bool randomBytes(std::uint8_t* data,unsigned size) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr,data,size,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0;
#else
    return RAND_bytes(data,size)==1;
#endif
}

// Authenticated header (magic, direction, slot), 12-byte IV, 10-byte body, 16-byte tag.
static bool cryptBody(bool encrypt,Secret key,std::uint8_t* header,std::uint8_t* plain,unsigned size) {
    auto iv=header+5,body=iv+12,tag=body+size;
    auto input=encrypt?plain:body,output=encrypt?body:plain;
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm=nullptr;
    BCRYPT_KEY_HANDLE handle=nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_AES_ALGORITHM,nullptr,0)!=0) return false;
    wchar_t mode[]=BCRYPT_CHAIN_MODE_GCM;
    bool ok=false;
    if (BCryptSetProperty(algorithm,BCRYPT_CHAINING_MODE,reinterpret_cast<PUCHAR>(mode),sizeof(mode),0)==0 &&
        BCryptGenerateSymmetricKey(algorithm,&handle,nullptr,0,key.data(),ULONG(key.size()),0)==0) {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info{};
        info.cbSize=sizeof(info);info.dwInfoVersion=BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO_VERSION;
        info.pbNonce=iv;info.cbNonce=12;info.pbAuthData=header;info.cbAuthData=5;
        info.pbTag=tag;info.cbTag=16;
        ULONG used=0;
        auto transform=encrypt?BCryptEncrypt:BCryptDecrypt;
        ok=transform(handle,input,size,&info,nullptr,0,output,size,&used,0)==0 && used==size;
        BCryptDestroyKey(handle);
    }
    BCryptCloseAlgorithmProvider(algorithm,0);
    SecureZeroMemory(key.data(),key.size());
    return ok;
#else
    // Portable backend for interoperability tests with the Android sender.
    EVP_CIPHER_CTX* ctx=EVP_CIPHER_CTX_new();
    if (!ctx) return false;
    int n=0;
    unsigned char finalBlock[16]{};
    bool ok=EVP_CipherInit_ex(ctx,EVP_aes_128_gcm(),nullptr,key.data(),iv,encrypt)==1 &&
        EVP_CipherUpdate(ctx,nullptr,&n,header,5)==1 &&
        EVP_CipherUpdate(ctx,output,&n,input,int(size))==1 && n==int(size) &&
        (encrypt || EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,16,tag)==1) &&
        EVP_CipherFinal_ex(ctx,finalBlock,&n)==1 && n==0 &&
        (!encrypt || EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,16,tag)==1);
    EVP_CIPHER_CTX_free(ctx);
    return ok;
#endif
}

bool cryptPacket(bool encrypt,Secret key,Packet& packet,Payload& plain) {return cryptBody(encrypt,key,packet.data(),plain.data(),unsigned(plain.size()));}

bool processPacket(Slots& slots,Packet& wire,Millis now,Millis ticks) {
    if (wire[0]!='W' || wire[1]!='T' || wire[2]!='1' || wire[3]!='R' ||
        wire[4]<1 || wire[4]>slots.size()) return false;
    auto& slot=slots[wire[4]-1];
    Payload p{};
    if (!slot.key || !cryptPacket(false,*slot.key,wire,p)) return false;
    Slot next=slot;
    if (!next.update(p,now,ticks)) return false;
    wire[3]='A';
    if (!randomBytes(wire.data()+5,12) || !cryptPacket(true,*slot.key,wire,p)) return false;
    slot=next;
    return true;
}

void ReceiverSocket::closeSocket() {
    if (!ready()) return;
#ifdef _WIN32
    closesocket(fd);
    WSACleanup();
#else
    close(fd);
#endif
    fd=-1;
    peerValid.fill(false);
}
static bool allowedHost(std::uint32_t host) {
#if defined(WT_LOOPBACK_TEST) && !defined(_WIN32)
    return host==0x7f000001;
#else
    return privateV4(host);
#endif
}
bool ReceiverSocket::openAt(std::uint32_t host) {
    closeSocket();
    if (!allowedHost(host)) return false;
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2,2),&wsa)!=0) return false;
    fd=static_cast<std::intptr_t>(socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP));
    if (!ready()) {WSACleanup();return false;}
    u_long nonblock=1;
    BOOL exclusive=TRUE;
    bool ok=ioctlsocket(fd,FIONBIO,&nonblock)==0 &&
        setsockopt(fd,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&exclusive),sizeof(exclusive))==0;
#else
    fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    bool ok=ready() && fcntl(fd,F_SETFL,O_NONBLOCK)==0;
#endif
    sockaddr_in address{};
    address.sin_family=AF_INET;address.sin_port=htons(mobilePort);address.sin_addr.s_addr=htonl(host);
    if (ok && ::bind(fd,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0) return true;
    closeSocket();
    return false;
}
bool ReceiverSocket::drain(Slots& slots,Millis ticks) {
    if (!ready()) return false;
    bool changed=false;
    for (int i=0;i<24;++i) {
        sockaddr_in peer{};
#ifdef _WIN32
        int length=sizeof(peer);
#else
        socklen_t length=sizeof(peer);
#endif
        std::array<char,44> buffer{};
        auto addr=reinterpret_cast<sockaddr*>(&peer);
        auto n=recvfrom(fd,buffer.data(),int(buffer.size()),0,addr,&length);
        if (n<0) break;
        if (n!=43 || !allowedHost(ntohl(peer.sin_addr.s_addr))) continue;
        Packet wire{};
        std::copy_n(buffer.begin(),wire.size(),wire.begin());
        if (!processPacket(slots,wire,wallMs(),ticks)) continue;
        const auto index=size_t(wire[4]-1);
        peerHost[index]=ntohl(peer.sin_addr.s_addr); peerPort[index]=ntohs(peer.sin_port); peerValid[index]=true;
        changed=true;
        sendto(fd,reinterpret_cast<const char*>(wire.data()),int(wire.size()),0,addr,length);
    }
    return changed;
}

void ReceiverSocket::broadcast(const Slots& slots,const Snapshot& snapshot,Millis now,int seconds,unsigned refresh) {
    if (!ready()) return;
    (void)now;
    // One encrypted status frame per visible device. The recipient slot in the
    // header selects the paired key. The index is stable within this update and
    // lets Android show all computer-side devices without exposing addresses.
    for (size_t recipient=0;recipient<slots.size();++recipient) {
        if (!peerValid[recipient] || !slots[recipient].key) continue;
        for (size_t index=0;index<=snapshot.devices.size() && index<65;++index) {
            bool control=index==snapshot.devices.size() || index==64;
            const Device* d=control?nullptr:&snapshot.devices[index];
            Packet wire{}; wire[0]='W'; wire[1]='T'; wire[2]='1'; wire[3]=control?'C':'D'; wire[4]=std::uint8_t(recipient+1);
            if (!randomBytes(wire.data()+5,12)) continue;
            Payload body{};
            if (control) {
                for (int n=0;n<4;++n) {body[n]=std::uint8_t(unsigned(seconds)>>(24-8*n));body[n+4]=std::uint8_t(refresh>>(24-8*n));}
            } else {
                std::uint64_t hash=14695981039346656037ULL;
                for (auto c:d->id) {hash^=std::uint32_t(c);hash*=1099511628211ULL;}
                for (int n=0;n<8;++n) body[n]=std::uint8_t(hash>>(56-8*n));
                body[8]=validLevel(d->level)?std::uint8_t(d->level):255;
                body[9]=d->detail.find(L"充电中")!=Str::npos?1:0;
            }
            if (!cryptPacket(true,*slots[recipient].key,wire,body)) continue;
            sockaddr_in peer{}; peer.sin_family=AF_INET; peer.sin_port=htons(peerPort[recipient]); peer.sin_addr.s_addr=htonl(peerHost[recipient]);
            sendto(fd,reinterpret_cast<const char*>(wire.data()),int(wire.size()),0,reinterpret_cast<sockaddr*>(&peer),sizeof(peer));
            if (d) {
                std::string name;
                if (!utf8Name(d->name,name)) continue;
                std::vector<std::uint8_t> plain(8+name.size()), packet(33+plain.size());
                std::copy_n(body.begin(),8,plain.begin());
                std::copy(name.begin(),name.end(),plain.begin()+8);
                std::copy_n(wire.begin(),5,packet.begin()); packet[3]='N';
                if (randomBytes(packet.data()+5,12) && cryptBody(true,*slots[recipient].key,packet.data(),plain.data(),unsigned(plain.size())))
                    sendto(fd,reinterpret_cast<const char*>(packet.data()),int(packet.size()),0,reinterpret_cast<sockaddr*>(&peer),sizeof(peer));
            }
        }
    }
}
} // namespace wt
