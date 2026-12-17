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
namespace {
// Stable 56-bit FNV-1a identifier. Windows device IDs are ASCII PnP/GUID strings;
// hashing their low byte keeps the value identical in the C++ and Java clients.
std::uint64_t stableDeviceKey(const Str& id) {
    std::uint64_t hash=14695981039346656037ull;
    for (wchar_t c:id) {
        hash^=std::uint8_t(c&0xff); hash*=1099511628211ull;
        if (std::uint32_t(c)>0xff) {hash^=std::uint8_t((std::uint32_t(c)>>8)&0xff);hash*=1099511628211ull;}
    }
    return hash&0x00ffffffffffffffull;
}
}
bool randomBytes(std::uint8_t* data,unsigned size) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr,data,size,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0;
#else
    return RAND_bytes(data,size)==1;
#endif
}

// Authenticated header (magic, direction, slot), 12-byte IV, 10-byte body, 16-byte tag.
bool cryptPacket(bool encrypt,Secret key,Packet& packet,Payload& plain) {
    auto header=packet.data(),iv=header+5,body=iv+12,tag=body+10;
    auto input=encrypt?plain.data():body,output=encrypt?body:plain.data();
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
        ok=transform(handle,input,10,&info,nullptr,0,output,10,&used,0)==0 && used==10;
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
        EVP_CipherUpdate(ctx,output,&n,input,10)==1 && n==10 &&
        (encrypt || EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,16,tag)==1) &&
        EVP_CipherFinal_ex(ctx,finalBlock,&n)==1 && n==0 &&
        (!encrypt || EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,16,tag)==1);
    EVP_CIPHER_CTX_free(ctx);
    return ok;
#endif
}

bool makeControlPacket(Secret key,std::uint8_t slot,unsigned intervalSeconds,bool force,Packet& wire) {
    if (slot<1 || slot>5 || intervalSeconds<1 || intervalSeconds>86400) return false;
    wire.fill(0);
    wire[0]='W'; wire[1]='T'; wire[2]='1'; wire[3]='C'; wire[4]=slot;
    if (!randomBytes(wire.data()+5,12)) return false;
    Payload body{};
    body[0]=1; // control message version
    body[1]=force?1:0;
    body[2]=std::uint8_t(intervalSeconds>>24);
    body[3]=std::uint8_t(intervalSeconds>>16);
    body[4]=std::uint8_t(intervalSeconds>>8);
    body[5]=std::uint8_t(intervalSeconds);
    return cryptPacket(true,key,wire,body);
}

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
    peerCounts.fill(0);
    for (auto& keys:peerDeviceKeys) keys.fill(0);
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

void ReceiverSocket::broadcast(const Slots& slots,const Snapshot& snapshot,
                               unsigned intervalSeconds,bool forceRefresh) {
    if (!ready()) return;
    // Send interval/refresh control first. Android keeps the authenticated UDP
    // socket open, so the computer can request an immediate reading at any time.
    for (size_t recipient=0;recipient<slots.size();++recipient) {
        if (!peerValid[recipient] || !slots[recipient].key) continue;
        Packet control{};
        if (makeControlPacket(*slots[recipient].key,std::uint8_t(recipient+1),intervalSeconds,forceRefresh,control)) {
            sockaddr_in peer{}; peer.sin_family=AF_INET; peer.sin_port=htons(peerPort[recipient]); peer.sin_addr.s_addr=htonl(peerHost[recipient]);
            sendto(fd,reinterpret_cast<const char*>(control.data()),int(control.size()),0,reinterpret_cast<sockaddr*>(&peer),sizeof(peer));
        }
    }
    // Status index refers to the sorted desktop list. Explicit offline/hidden
    // markers clear stale rows when a device disappears or is the phone itself.
    for (size_t recipient=0;recipient<slots.size();++recipient) {
        if (!peerValid[recipient] || !slots[recipient].key) continue;
        sockaddr_in peer{}; peer.sin_family=AF_INET; peer.sin_port=htons(peerPort[recipient]); peer.sin_addr.s_addr=htonl(peerHost[recipient]);
        auto sendStatus=[&](size_t index,const Device* device,bool hidden,std::uint64_t key) {
            Packet wire{}; wire[0]='W'; wire[1]='T'; wire[2]='1'; wire[3]='S'; wire[4]=std::uint8_t(recipient+1);
            if (!randomBytes(wire.data()+5,12)) return;
            Payload body{};
            body[0]=std::uint8_t(index);
            for (int n=7;n>=1;--n) body[n]=std::uint8_t((key>>(8*(7-n)))&255);
            body[8]=device && validLevel(device->level)?std::uint8_t(device->level):std::uint8_t(0xff);
            body[9]=hidden?2:(device && device->detail.find(L"充电中")!=Str::npos?1:0);
            if (!cryptPacket(true,*slots[recipient].key,wire,body)) return;
            sendto(fd,reinterpret_cast<const char*>(wire.data()),int(wire.size()),0,reinterpret_cast<sockaddr*>(&peer),sizeof(peer));
        };
        size_t count=std::min<size_t>(snapshot.devices.size(),64);
        for (size_t index=0;index<count;++index) {
            const auto& d=snapshot.devices[index];
            const auto key=stableDeviceKey(d.id);
            peerDeviceKeys[recipient][index]=key;
            // The receiving phone already displays its own battery locally.
            if (d.id==L"MOBILE-"+std::to_wstring(recipient+1)) sendStatus(index,nullptr,true,key);
            else sendStatus(index,&d,false,key);
        }
        for (size_t index=count;index<peerCounts[recipient];++index)
            sendStatus(index,nullptr,false,peerDeviceKeys[recipient][index]);
        peerCounts[recipient]=count;
    }
}
} // namespace wt
