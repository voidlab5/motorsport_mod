#include "wheel_telemetry_udp.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>

namespace motorsport::telemetry_udp {

Sender::~Sender() {
    close();
}

void Sender::close() noexcept {
    if(sock_!=~uintptr_t(0)){
        closesocket(static_cast<SOCKET>(sock_));
        sock_=~uintptr_t(0);
    }
    if(wsa_){
        WSACleanup();
        wsa_=false;
    }
    port_=0;
}

void Sender::send(uint16_t port,const Snapshot& snap) noexcept {
    if(port==0){
        if(sock_!=~uintptr_t(0)||wsa_)close();
        return;
    }
    if(!wsa_){
        WSADATA data{};
        if(WSAStartup(MAKEWORD(2,2),&data)!=0)return;
        wsa_=true;
    }
    if(sock_==~uintptr_t(0)){
        SOCKET s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        if(s==INVALID_SOCKET)return;
        u_long nonblock=1;
        ioctlsocket(s,FIONBIO,&nonblock);
        sock_=static_cast<uintptr_t>(s);
    }
    port_=port;
    const auto pkt=encode_codemasters(snap);
    sockaddr_in dst{};
    dst.sin_family=AF_INET;
    dst.sin_port=htons(port_);
    dst.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    const int n=sendto(static_cast<SOCKET>(sock_),reinterpret_cast<const char*>(pkt.data()),
                       int(pkt.size()),0,reinterpret_cast<const sockaddr*>(&dst),sizeof(dst));
    if(n==int(pkt.size()))++sent_;
}

}
