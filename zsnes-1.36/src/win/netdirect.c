/* Brokered direct sessions reuse the socket that passed the mutual handshake. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#if defined(_MSC_VER) && _MSC_VER <= 1200
#include <nettypes.h>
#endif
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
extern unsigned char PublicConnected,PublicSwitchPending,UDPConfig,ClientPlayed;
extern unsigned TCPIPPortNum;
extern char TCPIPAddress[];
extern void CartSend(const unsigned char *,unsigned);

static SOCKET listener=INVALID_SOCKET, peer=INVALID_SOCKET, handed=INVALID_SOCKET;
static int host_family,host,udp,port,mode_port,mode_udp,active,ready,ref,connecting,used,sent,confirmed;
static int mode_known, direct_session;
enum { START_ANY, START_CREATOR, START_NONE };
static int start_policy;
static DWORD create_at,join_at,retry,accepted_at;
static char check[33],secret[33],ticket[33],message[34],answer[34],address[64];
static int valid(const char *token) {return strlen(token)==32 && strspn(token,"0123456789abcdef")==32;}
static void close_sock(SOCKET *s) {if (*s!=INVALID_SOCKET) closesocket(*s); *s=INVALID_SOCKET;}
static void reset_peer(void) {
    close_sock(&peer);used=sent=connecting=ready=confirmed=0;message[0]=answer[0]=0;
}
void DirectReset(void) {
    close_sock(&listener); reset_peer();active=0;check[0]=secret[0]=ticket[0]=0;
    create_at=join_at=0; mode_port=mode_known=direct_session=0;
    if (handed==INVALID_SOCKET) start_policy=START_ANY;
    if (ref && handed==INVALID_SOCKET) {WSACleanup();ref=0;}
}
void DirectCreateIntent(void) {if (PublicConnected && !ClientPlayed) create_at=GetTickCount()|1;}
int DirectAllowsLoad(int remote) {
    return !direct_session || start_policy==START_ANY ||
           (start_policy==START_CREATOR && !!remote!=!!host);
}
static void no_delay(SOCKET sock) {
    int on=1;
    setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,(const char *)&on,sizeof(on));
}
void DirectObserve(const char *s) {
    char mode[8];unsigned p=7845;
    if (!mode_known && !_strnicmp(s,"/MODE ",6)) {
        mode_port=0;
        if (sscanf(s+6,"%7s %u",mode,&p)>=1 && p>0 && p<=65535 &&
            (!_stricmp(mode,"TCP") || !_stricmp(mode,"UDP"))) {
            mode_port=p;mode_udp=!_stricmp(mode,"UDP");
        }
    } else if (!_strnicmp(s,"/CREATE ",8)) DirectCreateIntent();
    else if (!_strnicmp(s,"/J ",3)) join_at=GetTickCount()|1;
}
static void report(char type,const char *token) {
    unsigned char p[33];p[0]=type;memcpy(p+1,token,32);CartSend(p,33);
}
static int socket_addr(const char *ip,unsigned port,struct sockaddr_storage *dst) {
    struct sockaddr_in *v4=(struct sockaddr_in *)dst;
    typedef int (WSAAPI *Parse)(LPSTR,INT,LPWSAPROTOCOL_INFOA,LPSOCKADDR,LPINT);
    memset(dst,0,sizeof(*dst));
    if (strchr(ip,':')) {
        struct sockaddr_in6 *v6=(struct sockaddr_in6 *)dst;
        HMODULE ws=GetModuleHandleA("ws2_32.dll");
        Parse parse=ws?(Parse)GetProcAddress(ws,"WSAStringToAddressA"):NULL;
        char temp[64];int len=sizeof(*dst);
        lstrcpynA(temp,ip,sizeof(temp));
        if (!parse || parse(temp,AF_INET6,NULL,(struct sockaddr *)dst,&len)) return 0;
        v6->sin6_port=htons((u_short)port);return len;
    }
    v4->sin_family=AF_INET;v4->sin_port=htons((u_short)port);
    v4->sin_addr.s_addr=inet_addr(ip);
    return v4->sin_addr.s_addr==INADDR_NONE?0:sizeof(*v4);
}
static int begin_socket(SOCKET *sock,int family) {
    WSADATA w;u_long nonblock=1;
    if (!ref) {if (WSAStartup(MAKEWORD(2,2),&w)) return 0;ref=1;}
    *sock=socket(family,udp?SOCK_DGRAM:SOCK_STREAM,0);
    if (*sock!=INVALID_SOCKET && !udp) no_delay(*sock);
    return *sock!=INVALID_SOCKET && !ioctlsocket(*sock,FIONBIO,&nonblock);
}
static int open_listener(void) {
    struct sockaddr_storage addr;
    int len=socket_addr(host_family==4?"0.0.0.0":"::",port,&addr);
    if (len && begin_socket(&listener,addr.ss_family) && !bind(listener,(struct sockaddr *)&addr,len) &&
        (udp || !listen(listener,4))) return 1;
    close_sock(&listener);
    return 0;
}
static int recent(DWORD at) {return at && (DWORD)((GetTickCount()|1)-at)<30000;}
int DirectView(const char *s) {
    struct sockaddr_storage dst;
    char transport[4],nonce[33],proof[33],ip[64];
    int p,family,len;u_long block=0;
    if (!PublicConnected || s[0]!='P') return 0;
    if (!strncmp(s,"PM ",3)) {
        mode_known=1;mode_port=0;
        if (sscanf(s+3,"%3s %d",transport,&p)==2 && p>0 && p<=65535 &&
            (!strcmp(transport,"UDP")||!strcmp(transport,"TCP"))) {
            mode_port=p;mode_udp=!strcmp(transport,"UDP");
        }
    } else if (!strncmp(s,"PS ",3) && active) {
        start_policy=!strcmp(s+3,"NONE")?START_NONE:!strcmp(s+3,"ME")?START_CREATOR:START_ANY;
    } else if (sscanf(s,"PH %3s %d %d %32s %32s",transport,&p,&family,nonce,proof)==5 &&
        valid(nonce) && valid(proof) && recent(create_at) && mode_port==p &&
        (!strcmp(transport,"UDP"))==mode_udp && (family==4 || family==6)) {
        create_at=0;close_sock(&listener);reset_peer();ticket[0]=0;
        host=1;udp=mode_udp;port=p;strcpy(check,nonce);strcpy(secret,proof);
        host_family=family;
        if (!open_listener()) {
            close_sock(&listener);report('X',check);
        } else {active=1;report('B',check);}
    } else if (!strncmp(s,"PA ",3) && active && host && valid(s+3)) {
        reset_peer();strcpy(ticket,s+3);
    } else if (sscanf(s,"PK %3s %63s %d %32s",transport,ip,&p,nonce)==4 &&
               recent(join_at) && valid(nonce) && p>0 && p<=65535 && (!strcmp(transport,"UDP")||!strcmp(transport,"TCP"))) {
        join_at=0;reset_peer();host=0;udp=!strcmp(transport,"UDP");port=p;
        strcpy(ticket,nonce);strcpy(address,ip);
        len=socket_addr(ip,port,&dst);
        if (!len || !begin_socket(&peer,dst.ss_family)) {report('X',ticket);return 1;}
        connecting=connect(peer,(struct sockaddr *)&dst,len)!=0;
        if (connecting && WSAGetLastError()!=WSAEWOULDBLOCK) {report('X',ticket);reset_peer();return 1;}
        sprintf(answer,"P%s",ticket);retry=0;active=1;
    } else if (!strcmp(s,"PT") && active && ready && peer!=INVALID_SOCKET) {
        ioctlsocket(peer,FIONBIO,&block);handed=peer;peer=INVALID_SOCKET;PublicSwitchPending=2;active=0;
    } else if (!strcmp(s,"PX")) {
        int previous=mode_port,known=mode_known;
        DirectReset();
        mode_port=previous;mode_known=known;
    }
    else if (!strcmp(s,"PC") && host) {
        reset_peer();ticket[0]=0;
        if (listener==INVALID_SOCKET) open_listener();
    }
    else return 0;
    return 1;
}
static int progress_send(void) {
    int n=send(peer,answer+sent,33-sent,0);
    if(n>0) sent+=n;
    return sent==33;
}
static int progress_read(void) {
    int n=recv(peer,message+used,33-used,0);
    if (n>0) used+=n;
    return used==33;
}
void DirectPoll(void) {
    struct sockaddr_storage from;
    int len=sizeof(from),n,match;
    char dat[34];DWORD now=GetTickCount();
    if (!active || handed!=INVALID_SOCKET) return;
    if (ready && (!udp || !host)) return;
    if (host && udp) {
        SOCKET sock=ready?peer:listener;
        n=recvfrom(sock,dat,sizeof(dat),MSG_PEEK,(struct sockaddr *)&from,&len);
        if (n<=0) return;
        if (ready && (n!=33 || dat[0]!='P')) return; /* native hello waits for handoff */
        n=recvfrom(sock,dat,sizeof(dat),0,(struct sockaddr *)&from,&len);
        if(n!=33 || dat[0]!='P') return;
        dat[33]=0;match=ticket[0] && !strcmp(dat+1,ticket);
        if (!match && strcmp(dat+1,check)) return;
        sprintf(answer,"V%s",match?ticket:secret);
        if (ready) {send(peer,answer,33,0);return;}
        if (sendto(sock,answer,33,0,(struct sockaddr *)&from,len)!=33) return;
        if (match && !connect(sock,(struct sockaddr *)&from,len)) {
            peer=listener;listener=INVALID_SOCKET;ready=1;report('H',ticket);
        }
    } else if (host) {
        if (peer==INVALID_SOCKET) {
            peer=accept(listener,NULL,NULL);if (peer==INVALID_SOCKET) return;
            no_delay(peer);
            accepted_at=now;
        }
        if ((DWORD)(now-accepted_at)>2500) {reset_peer();return;}
        if (!answer[0]) {
            if (!progress_read()) return;
            match=ticket[0] && !strcmp(message+1,ticket);
            if (message[0]!='P' || (!match && strcmp(message+1,check))) {reset_peer();return;}
            sprintf(answer,"V%s",match?ticket:secret);confirmed=match;
        }
        if (progress_send()) {
            if (confirmed) {ready=1;report('H',ticket);}
            else reset_peer();
        }
    } else {
        if (connecting) {
            fd_set w,e;struct timeval t={0,0};FD_ZERO(&w);FD_ZERO(&e);FD_SET(peer,&w);FD_SET(peer,&e);
            if (select(0,NULL,&w,&e,&t)<=0) return;
            if (FD_ISSET(peer,&e)) {report('X',ticket);active=0;return;}
            connecting=0;
        }
        if (udp && sent==33 && (DWORD)(now-retry)>350) sent=0;
        if (sent<33) {if (!progress_send()) return;retry=now;}
        if (progress_read()) {
            if (message[0]=='V' && !strcmp(message+1,ticket)) {ready=1;report('G',ticket);}
            else {report('X',ticket);active=0;}
        }
    }
}
int DirectApply(void) {
    TCPIPPortNum=port;UDPConfig=(unsigned char)udp;
    if (!host) strcpy(TCPIPAddress,address);
    return host?40:41;
}
SOCKET DirectTake(void) {
    SOCKET s=handed;handed=INVALID_SOCKET;
    direct_session=s!=INVALID_SOCKET;
    if (s!=INVALID_SOCKET && ref) {WSACleanup();ref=0;}
    return s;
}
