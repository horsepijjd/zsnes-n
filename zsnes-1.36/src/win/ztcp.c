//Copyright (C) 1997-2001 ZSNES Team ( zsknight@zsnes.com / _demo_@zsnes.com )
//
//This program is free software; you can redistribute it and/or
//modify it under the terms of the GNU General Public License
//as published by the Free Software Foundation; either
//version 2 of the License, or (at your option) any later
//version.
//
//This program is distributed in the hope that it will be useful,
//but WITHOUT ANY WARRANTY; without even the implied warranty of
//MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//GNU General Public License for more details.
//
//You should have received a copy of the GNU General Public License
//along with this program; if not, write to the Free Software
//Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.


/**********************************************************\
* ZSNES TCP/IP MODULE FOR NETWORK PLAY                     *
*                                                          *
* Coded by the ZSNES team                                  *
*   TCP/IP drivers coded by _Demo_, revised by Pharos      *
*   UDP drivers coded by _Demo_, revised by zsKnight       *
*   Gameplay netplay implementation by zsKnight            *
*   UDP Packet loss/out of order algorithm/implementation  *
*     by zsKnight, assistance on normal packets by Pharos  *
\**********************************************************/

// UDP Algorithm:
//
// UDP Header (1 byte): 1 = Normal Packet w/ reply req, 2 = Reply Packet,
//            3 = Gameplay Packet (single byte),
//            4 = Gameplay Packet (larger packet), 5 = Re-request gameplay
//            packet
//
// Normal Packets:
//   Note: The actual implementation turned out to be quite different
//         than the below descriptions.
//   First byte contains the packet counter, followed by packet contents.
//   Remote will send a Reply Packet (just contains packet counter)
//   Each packet buffer will have a timer counter which decreases after
//     every 1/60 seconds (value set at start is 60).  If this reaches 0
//     that packet will be re-sent and reset the timer value back to 60.
//   If the local side receives the reply packet, it will set the timer
//     counter to -1.
//   
// Gameplay Packets:
//   Note: Gameplay counter is separate from normal packet counter.
//   Note2: When referring to TCP/IP, it refers to the Normal Packets above.
//   Each packet in TCP/IP will contain a byte counter when UDP is
//     enabled.
//   Each UDP packet will contain a byte counter, the number of packets,
//     then each packet will contain a byte size only if there are > 1
//     packets.  If the packet is just one byte long and contains a value<2,
//     it will follow by a byte containing info on how many packets its has
//     been like that for (it will not go beyond 32).  If the packet is
//     more than one byte long, it will repeat that packet as the extra
//     packets for the next 3 packets, with the first byte of those packets
//     as the byte counter of that packet, then the second as the size.
//     Also, the send data will be stored in a 256*32 byte buffer in case
//     of packet loss.
//   When receiving, since no UDP packets will exceed 32bytes in length,
//     there will be a 256*32 byte buffer and a 256 byte flag buffer.
//     The flag clearing pointer will move at an offset of 128 from the
//     actual point of the receive buffer.  When it receives data from
//     the UDP (or TCP), if the byte count of the data matches the
//     receive pointer, it will just send the data directly and increase the
//     receive pointer.  Else it will fill the buffer accordingly based on
//     the send data (for a maximum of 32 bytes).  Then if the bit on the
//     flag buffer is set for the current receive pointer, return the
//     appropriate buffer and increase receive pointer.
//   In case of packet loss, if no data has been received for every 500ms, the
//     local side would send a re-send package request.  What this would
//     do is let the remote side build up a package containing all the
//     data from the requested send point to the current receive point.
//     A resend request will start off with 0x00,0xFF, then the counter
//     number.  A resent packet will start off with 0x00,0xFE, the # of
//     packets, then the packet data (size of packet, data).  A resend will
//     only be done if the requested packet is within the past 64 packets.
//   In-game chat will be moved to a separate packet in TCP/IP

#include <stdio.h>
#include "netplat.h"

#ifdef NET_POSIX
typedef unsigned int UINT;
typedef struct sockaddr_in SOCKADDR_IN;
typedef struct sockaddr *LPSOCKADDR;
typedef struct hostent HOSTENT, *LPHOSTENT;
typedef struct in_addr *LPIN_ADDR;
#define CopyMemory memcpy
#ifdef __DJGPP__
/* stderr would draw over the VESA screen; the GUI reports the failure. */
#define MessageBox(window,text,title,flags) ((void)0)
#else
#define MessageBox(window,text,title,flags) fprintf(stderr,"%s: %s\n",title,text)
#endif
#endif

#ifdef ZSNES_138N
extern SOCKET PublicConnectSocket(const char *, unsigned, int);
extern unsigned char PublicReason[];
static int connected_udp, host_shared_port, direct_accepted;
extern SOCKET DirectTake(void);
#ifdef ZSNES_W32S
extern void W32sTrace(const char *, ...);
#endif
#ifdef ZSNES_139N
#include "netcrypt.h"
extern SOCKET DirectTakeListener(void);
#define send NetCryptoWrite
#define recv NetCryptoRead
static void close_game_socket(SOCKET *socket) {
   NetCryptoClose(*socket);
   NetClose(socket);
}
#define NetClose close_game_socket
#endif
static int public_sendto(SOCKET s,const void *p,int n,int flags,const struct sockaddr *to,int size) {
   return connected_udp ? send(s,p,n,flags) : sendto(s,p,n,flags,to,size);
}
#define sendto public_sendto
#endif

int RecvPtr;
int RecvPtr2;
unsigned char RecvFlags[256];
unsigned char RecvBuffer[256*32];
int RecvBufferSize[256];

int SendPtr;
int SendPtr2;
unsigned char SendBuffer[256*32];
int SendBufferSize[256];

int SendRepeated;

int PrevSPacket[16];
int PrevSData[16*32];
int PrevSSize[16];
int PrevSPtr[16];

int tcperr;
unsigned short portval;
int UDPEnable = 1;
#ifdef ZSNES_136N
int UDPConfig = 0;
#else
int UDPConfig = 1;
#endif
int UDPBackTrace = 6;
int blahblahblah = 0;
int CounterA = -1;
int CounterB = -1;
int UDPMode2 = 0;

int packetnum,packetnumhead;
int packetrecvhead;
unsigned char packetdata[2048*16];
unsigned char packetrdata[2048*32];
int packetconfirm[256];
int packetreceived[256];
int packetreceivesize[256];
int packetsize[256];
unsigned char cpacketdata[2048+32];
UINT ConnectAddr;
int packettimeleft[256];
int packetresent[256];
int PacketCounter=0;
unsigned char CLatencyVal=0;


SOCKET   gamesocket=INVALID_SOCKET;    /* tcp socket for the game */
SOCKET   serversocket=INVALID_SOCKET;  /* tcp socket when the server is listening */

SOCKET   ugamesocket=INVALID_SOCKET;    /* udp socket sending */
SOCKET   userversocket=INVALID_SOCKET;  /* udp socket listening */

static void CloseUdp(void)
{
   if (ugamesocket==userversocket) ugamesocket=INVALID_SOCKET;
   NetClose(&ugamesocket);
   NetClose(&userversocket);
}

SOCKADDR_IN    serveraddress; /* address of the server */
SOCKADDR_IN    ugameaddress; /* address of the server */
SOCKADDR_IN    userveraddress; /* address of the server */

char blah[256];
char remotehost[256];
char hostname[50] = "IP N/A";

// Function Prototypes

int SendData(int dsize,unsigned char *dptr);
int GetData(int dsize,unsigned char *dptr);
int GetLeftUDP(void);

/**********************************************************\
* Initialize the zsnes tcpip module                        *
* - no parameters                                          *
* - return 0 on success other value on error               *
*                                                          *
* - no known side effects                                  *
\**********************************************************/

int InitTCP()
{

   UDPEnable=0;
#ifdef ZSNES_138N
   connected_udp=0;
   host_shared_port=direct_accepted=0;
#endif
#ifdef ZSNES_139N
   NetCryptoPrepare();
#endif
   return NetStartup();
}


/**********************************************************\
* Deinitialize the zsnes tcpip module                      *
* - no parameters                                          *
*                                                          *
* - no known side effects                                  *
\**********************************************************/

void DeInitTCP()
{
   NetCleanup();
}

/**********************************************************\
* Gets UDP Status through sending data                     *
* - no parameters                                          *
*                                                          *
* - no known side effects                                  *
\**********************************************************/

void GetUDPStatus() {
  int retval;
  char NoSend = 0;

  UDPEnable=UDPConfig;

  if (!UDPEnable){
    blah[0]=0;
    retval = send(gamesocket,blah,1,NET_SEND_FLAG);
    gethostname(blah,255);
    retval = send(gamesocket,blah,strlen(blah),NET_SEND_FLAG);
  }
  else {
    blah[0]=1;
    retval = send(gamesocket,blah,1,NET_SEND_FLAG);
    gethostname(blah,255);
    retval = send(gamesocket,blah,strlen(&blah[1])+1,NET_SEND_FLAG);
  }

  retval = recv(gamesocket,blah,256,0);
  if (blah[0]==0) UDPEnable=0;
  retval = recv(gamesocket,blah,256,0);
}

/**********************************************************\
* Connect to game server                                   *
* - parameters                                             *
*     - pointer server name                                *
*     - server port                                        *
* - return 0 on success other value on error               *
*                                                          *
* - no known side effects                                  *
\**********************************************************/

int isipval(char *name){
  int i;
  int tcperr;
  i=0;
  while(name[i]!=0){
    if (!((name[i]=='.') || ((name[i]>='0') && (name[i]<='9'))))
      return(0);
    i++;
  }
  return(1);
}

int ConnectServer(char *servername, unsigned int port)
{
   char blah[255];
   int retval,i;
   LPHOSTENT host1;
   unsigned long addr1;
   int yesip;
   packetnum = 0;
   packetnumhead = 0;
   packetrecvhead = 0;
   RecvPtr = 0;
   SendPtr = 0;
   RecvPtr2 = 0;
   SendPtr2 = 0;

   ConnectAddr = 0;
   SendRepeated = 0;
   for (i=0;i<16;i++)
     PrevSPacket[i]=0;

#ifdef ZSNES_138N
   connected_udp=0;
   {
      SOCKET remote=DirectTake();
      if (remote==INVALID_SOCKET) remote=PublicConnectSocket(servername,port,UDPConfig);
      if (remote!=INVALID_SOCKET) {
#ifdef ZSNES_139N
         if (!NetCryptoStart(remote,UDPConfig,0,servername,INVALID_SOCKET)) {
            NetClose(&remote);
            return -3;
         }
#endif
         UDPEnable=UDPConfig;
         if (!UDPEnable) {gamesocket=remote; return 0;}
         connected_udp=1;
         userversocket=ugamesocket=remote;
         PacketCounter=1;
         for (i=0;i<256;i++) {packettimeleft[i]=-1; packetconfirm[i]=1; packetreceived[i]=0; RecvFlags[i]=0;}
         blah[0]=1; blah[1]='N';
         return SendData(2,blah);
      }
#ifdef ZSNES_139N
      if (NetCryptoMode()!=NET_CRYPTO_OFF) return -3;
#endif
   }
#endif
   /* get host and verify if it is valid */
   yesip = isipval(servername);
   if (!yesip){
     host1 = gethostbyname(servername);
     if (host1 == NULL)
     {
        return(-1);
     }
   }

//   return(-1);
   if (UDPConfig) UDPEnable = 1;

   if (UDPEnable)
   {
      PacketCounter=1;
      for (i=0;i<256;i++) {packettimeleft[i]=-1; packetconfirm[i]=1; packetreceived[i]=0; RecvFlags[i]=0;}

      userveraddress.sin_family = AF_INET;
      ugameaddress.sin_family = AF_INET;

      if (!yesip)
      {
         ugameaddress.sin_addr = *( (LPIN_ADDR) *host1->h_addr_list );
      }
      else
      {
         ugameaddress.sin_addr.s_addr = inet_addr(servername);
      }

      ConnectAddr = ugameaddress.sin_addr.s_addr;

      userveraddress.sin_addr.s_addr = INADDR_ANY;

//      port++;
      ugameaddress.sin_port = htons((unsigned short) port);
      userveraddress.sin_port = htons((unsigned short) port);
//      port--;

#ifdef ZSNES_136N
      // The server replies to the source endpoint of this socket.
      userversocket = socket(AF_INET, SOCK_DGRAM, 0);
      if (userversocket == INVALID_SOCKET) return -2;
#ifndef ZSNES_137N
      if ((ntohl(ugameaddress.sin_addr.s_addr) >> 24) == 127)
#endif
         userveraddress.sin_port = 0;
      if (bind(userversocket,(struct sockaddr*)&userveraddress,sizeof(userveraddress)) == SOCKET_ERROR) {
#ifndef ZSNES_137N
         userveraddress.sin_port = 0;
         if (bind(userversocket,(struct sockaddr*)&userveraddress,sizeof(userveraddress)) == SOCKET_ERROR)
#endif
         {
            NetClose(&userversocket);
            return -2;
         }
      }
      ugamesocket = userversocket;
#else
      userversocket = socket(AF_INET, SOCK_DGRAM,0);
      ugamesocket = socket(AF_INET, SOCK_DGRAM,0);

      if (ugamesocket == INVALID_SOCKET)
      {
                 tcperr=NetSocketError();
                 sprintf(blah,"Could not initialize UDP(2) : %d",tcperr);
                 MessageBox(NULL,blah,"Error",MB_SYSTEMMODAL|MB_OK);
                 return(-2);
      }

      if (userversocket == INVALID_SOCKET)
      {
                 tcperr=NetSocketError();
                 sprintf(blah,"Could not initialize UDP(2.5) : %d",tcperr);
                 MessageBox(NULL,blah,"Error",MB_SYSTEMMODAL|MB_OK);
                 return(-2);
      }

      if (bind(userversocket,(struct sockaddr*)&userveraddress,sizeof(userveraddress))==
          SOCKET_ERROR)
      {
         tcperr=NetSocketError();
         sprintf(blah,"Could not initialize UDP(16) : %d",tcperr);
         MessageBox(NULL,blah,"Error",MB_SYSTEMMODAL|MB_OK);
         return(-2);
      }


#endif
//      blah[0]=1;
//      retval = sendto(ugamesocket,blah,1,NET_SEND_FLAG,(struct sockaddr*)&ugameaddress,sizeof(struct sockaddr));
//      if (retval == SOCKET_ERROR) return(-1);

      blah[0]=1;
#ifdef ZSNES_136N
      blah[1]='N';
      SendData(2,blah);
#else
      SendData(1,blah);
#endif

//      retval = sendto(ugamesocket,blah,5,NET_SEND_FLAG,(struct sockaddr*)&ugameaddress,sizeof(struct sockaddr));
//      blah[0]=0;
//      i = sizeof(struct sockaddr);
//      retval = recvfrom(userversocket,blah,5,0,(struct sockaddr*)&userveraddress,&i);

//      MessageBox(NULL,blah,
//              "Error",
//              MB_SYSTEMMODAL|MB_OK);
      
      return(0);

//      retval = send(gamesocket,blah,1,NET_SEND_FLAG);
//      retval = recv(gamesocket,blah,1,0);
   }


   /* create the game socket and verify if it is valid */
   gamesocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   if (gamesocket == INVALID_SOCKET)
	{
      return(-2);
	}


   /* initialize server address */
   serveraddress.sin_family = AF_INET;
   if (!yesip)
     serveraddress.sin_addr = *( (LPIN_ADDR) *host1->h_addr_list );
   else
     serveraddress.sin_addr.s_addr = inet_addr(servername);

   serveraddress.sin_port = htons((unsigned short)port);


   /* try to connect to the server */
   retval = connect( gamesocket,
                     (LPSOCKADDR)&serveraddress,
                     sizeof(struct sockaddr));
   if (retval == SOCKET_ERROR)
	{

      sprintf(blah,"Could not connect to other side");
      MessageBox(NULL,blah,
              "Error",
              MB_SYSTEMMODAL|MB_OK);

      NetClose(&gamesocket);
      return(-3);
	}

//   GetUDPStatus();

   return(0);
}

int WaitForServer(){
  int i;

  if (UDPEnable){
    i=GetData(1,blah);
    if (i<0) return -1;
    if (i){
      if ((i==1) && (blah[0]==1))
        return(1);
    }
    return(0);
  }
  return(1);
}


/**********************************************************\
* Disconnect from game server                              *
* - no parameters                                          *
*                                                          *
* - no known side effects                                  *
\**********************************************************/

void Disconnect()
{
   if (UDPEnable)
   {
#ifdef ZSNES_136N
     sendto(ugamesocket,"\x18N",2,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
#endif
     CloseUdp();
     return;
   }
   PacketCounter=0;
   NetClose(&gamesocket);
}


/**********************************************************\
* Start the game server                                    *
* - parameters                                             *
      - port number
* - return 0 on success other value on error               *
*                                                          *
* - no known side effects                                  *
\**********************************************************/

int StartServerCycle(unsigned short port)
{
   int retval,sizet,i;

   portval = port;
   packetnum = 0;
   packetnumhead = 0;
   packetrecvhead = 0;
   ConnectAddr = 0;
   SendRepeated = 0;
   RecvPtr = 0;
   SendPtr = 0;
   RecvPtr2 = 0;
   SendPtr2 = 0;

   for (i=0;i<16;i++)
     PrevSPacket[i]=0;


#ifdef ZSNES_138N
   {
      SOCKET peer=DirectTake();
      if (peer!=INVALID_SOCKET) {
#ifdef ZSNES_139N
         SOCKET listener=DirectTakeListener();
         int secured=NetCryptoStart(peer,UDPConfig,1,NULL,listener);
         NetClose(&listener);
         if (!secured) {
            NetClose(&peer);
            return -3;
         }
#endif
         UDPEnable=UDPConfig;
         if (!UDPEnable) {gamesocket=peer;direct_accepted=1;return 0;}
         connected_udp=1;
         userversocket=ugamesocket=peer;
         PacketCounter=1;
         for (i=0;i<256;i++) {packettimeleft[i]=-1;packetconfirm[i]=1;packetreceived[i]=0;RecvFlags[i]=0;}
         return 0;
      }
   }
#endif
   if (UDPConfig) UDPEnable = 1;

   if (UDPEnable)
   {
      /* get host and verify if it is valid */
      PacketCounter=1;
      for (i=0;i<256;i++) {packettimeleft[i]=-1; packetconfirm[i]=1; packetreceived[i]=0; RecvFlags[i]=0;}

      userveraddress.sin_family = AF_INET;
      ugameaddress.sin_family = AF_INET;

      userveraddress.sin_addr.s_addr = INADDR_ANY;
      ugameaddress.sin_addr.s_addr = INADDR_ANY;

//      portval++;
      ugameaddress.sin_port = htons((unsigned short) portval);
      userveraddress.sin_port = htons((unsigned short) portval);
//      portval--;

      userversocket = socket(AF_INET, SOCK_DGRAM,0);
#ifdef ZSNES_138N
      ugamesocket = userversocket;
#else
      ugamesocket = socket(AF_INET, SOCK_DGRAM,0);
#endif

      if (userversocket == INVALID_SOCKET)
      {
         tcperr=NetSocketError();
                 sprintf(blah,"Could not initialize UDP(5) : %d",tcperr);
                 MessageBox(NULL,blah,"Error",MB_SYSTEMMODAL|MB_OK);
                 return(-2);
      }
      if (bind(userversocket,(struct sockaddr*)&userveraddress,sizeof(userveraddress))==
          SOCKET_ERROR)
      {
         tcperr=NetSocketError();
         CloseUdp();
         sprintf(blah,"Could not initialize UDP(6) : %d",tcperr);
         MessageBox(NULL,blah,"Error",MB_SYSTEMMODAL|MB_OK);
         return(-2);
      }


      blah[0]=2;
      blah[1]='C';
      blah[2]='B';
      blah[3]='A';
      blah[4]=0;


//      retval = recvfrom(userversocket,blah,5,0,
//                        (struct sockaddr *)&userveraddress,&socklen);

      ugameaddress.sin_addr.s_addr = userveraddress.sin_addr.s_addr;

      return(0);

//      retval = send(gamesocket,blah,1,NET_SEND_FLAG);
//      retval = recv(gamesocket,blah,1,0);

   }

   /* Create the listen socket */
   serversocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   if (serversocket == INVALID_SOCKET)
	{
	  tcperr=NetSocketError();

      return(-1);
	}

   serveraddress.sin_family = AF_INET;
   serveraddress.sin_addr.s_addr = INADDR_ANY;
   serveraddress.sin_port = htons(port);

   /* bind name and socket */
   retval = bind(serversocket,
                 (LPSOCKADDR)&serveraddress,
                 sizeof(struct sockaddr));
   if (retval == SOCKET_ERROR)
	{
	  tcperr=NetSocketError();
      NetClose(&serversocket);
      return(-2);
	}

   /* setup socket to listen */
   retval = listen(serversocket, SOMAXCONN);
   if (retval == SOCKET_ERROR)
	{
      tcperr=NetSocketError();
      NetClose(&serversocket);
      return(-3);
	}

   return 0;
}

int acceptzuser()
{
   int retval,r,i;
   LPHOSTENT host1;
   int yesip;

   if (UDPEnable)
   {
     return(0);
   }

#ifdef ZSNES_138N
   if (direct_accepted) {direct_accepted=0;return 0;}
#endif
   /* wait for connection */

   gamesocket = accept(serversocket, NULL, NULL);
   if (gamesocket == INVALID_SOCKET)
	{
      tcperr=NetSocketError();
      NetClose(&serversocket);
      serversocket=-1;
      return(-1);
	}

//   GetUDPStatus();

#ifdef ZSNES_139N
   if (!NetCryptoStart(gamesocket,0,1,NULL,serversocket)) {
      NetClose(&gamesocket);
      return -1;
   }
#endif
   return(0);
}

int ServerCheckNewClient()
{
	fd_set zrf;
	struct timeval nto;
	int r;

#ifdef ZSNES_138N
        if (direct_accepted) return 1;
#endif
        if (UDPEnable)
        {
#ifdef ZSNES_139N
          if (!connected_udp && NetCryptoMode()!=NET_CRYPTO_OFF) {
            unsigned char header[2080];
            struct sockaddr_storage source;
            NetAddrLen size=sizeof(source);
            fd_set readable;
            struct timeval now={0,0};
            FD_ZERO(&readable);
            FD_SET(userversocket,&readable);
            if (select(userversocket+1,&readable,NULL,NULL,&now)<=0) return 0;
            r=recvfrom(userversocket,(char *)header,sizeof(header),MSG_PEEK,
                       (struct sockaddr *)&source,&size);
            if (r>=3 && header[0]==22 && header[1]==254 && header[2]==253) {
               if (connect(userversocket,(struct sockaddr *)&source,size) ||
                   !NetCryptoStart(userversocket,1,1,NULL,INVALID_SOCKET)) {
                  CloseUdp();
                  return StartServerCycle((unsigned short)portval) ? -1 : 0;
               }
               connected_udp=1;
               if (source.ss_family==AF_INET) {
                   userveraddress=*(struct sockaddr_in *)&source;
                   ugameaddress=userveraddress;
               }
            } else if (NetCryptoForced()) {
               recvfrom(userversocket,(char *)header,sizeof(header),0,
                        (struct sockaddr *)&source,&size);
               return 0;
            }
          }
#endif
          r=GetData(256,blah);
          if (r == -1) return(-1);
          if (r > 0){
            ugameaddress.sin_addr.s_addr=userveraddress.sin_addr.s_addr;
            ConnectAddr = ugameaddress.sin_addr.s_addr;
#ifdef ZSNES_136N
            if (r == 2 && blah[0] == 1 && blah[1] == 'N')
                ugameaddress.sin_port = userveraddress.sin_port;
#endif
            blah[0]=1;
            r=SendData(1,blah);
            return(1);
          }
          return(0);
        } 

	if(serversocket == INVALID_SOCKET)
	{
		return(-1);
	}
	nto.tv_sec=0;
	nto.tv_usec=0; /* return immediately */

        FD_ZERO(&zrf);
	FD_SET(serversocket,&zrf);
	r=select(serversocket+1,&zrf,0,0,&nto);

	if(r == -1)
	{
                tcperr=NetSocketError();
                return(-2);
	}
	if(r == 0)
	{
		return(0);
	}
        if(FD_ISSET(serversocket,&zrf))
	{
		return 1;
	}
	return(0);

}


/**********************************************************\
* Stop the game server                                     *
* - no parameters                                          *
*                                                          *
* - no known side effects                                  *
\**********************************************************/

void StopServer()
{
   if (UDPEnable)
   {
     CloseUdp();
     return;
   }
   PacketCounter=0;
   NetClose(&gamesocket);
   NetClose(&serversocket);
}


/**********************************************************\
* Send data                                                *
* - parameters :                                           *
*        - size of data                                    *
*        - pointer to data                                 *
* - return 0 on success other value on error               *
*                                                          *
* - side effects :                                         *
*        - close the socket on error                       *
\**********************************************************/

int PacketReceive()
{
   int dataleft,i,i2,i3,i4,i5,i6,i7,retval;
   NetAddrLen address_size=sizeof(userveraddress);

   dataleft=GetLeftUDP();
#ifdef ZSNES_W32S
   {
      /* UDP state every 2 s in the Win32s port's trace file. */
      static DWORD last; static unsigned long calls, ready;
      DWORD now=GetTickCount();
      ++calls; if (dataleft>0) ++ready;
      if (now-last>=2000) {
         W32sTrace("udp: %lu polls, %lu readable, last %d, RecvPtr %d/%d SendPtr %d/%d CounterA %d mode2 %d",
                   calls,ready,dataleft,RecvPtr,RecvPtr2,SendPtr,SendPtr2,(int)CounterA,(int)UDPMode2);
         last=now;
      }
   }
#endif
   if (dataleft<=0) return(dataleft);
#ifdef ZSNES_138N
   if (connected_udp) {
       retval=recv(userversocket,cpacketdata,sizeof(cpacketdata),0);
       if (retval>=2 && cpacketdata[0]==24 && cpacketdata[1]=='N') {
           int len=retval-2; if (len>26) len=26;
           memcpy(PublicReason,cpacketdata+2,len); PublicReason[len]=0;
           return -1;
       }
   } else
#endif
   retval = recvfrom(userversocket,(char *)cpacketdata,sizeof(cpacketdata),0,
                     (struct sockaddr *)&userveraddress,&address_size);
#ifdef ZSNES_136N
   if (retval == 2 && cpacketdata[0] == 24 && cpacketdata[1] == 'N' &&
       ConnectAddr == userveraddress.sin_addr.s_addr && ugameaddress.sin_port == userveraddress.sin_port)
     return -1;
#endif
   if ((ConnectAddr!=0) && (ConnectAddr != userveraddress.sin_addr.s_addr)) return(0);
#ifdef ZSNES_138N
   if (ConnectAddr && host_shared_port && ugameaddress.sin_port != userveraddress.sin_port) return 0;
   if (!connected_udp && !ConnectAddr && retval==4 && !memcmp(cpacketdata,"\x01\x00\x01N",4)) {
       ugameaddress=userveraddress;
       host_shared_port=1;
   }
#endif
   if (retval == SOCKET_ERROR)
   {
      CloseUdp();
      return(-1);
   }
   if (retval < 2) return 0;
   if (cpacketdata[0]==1 && retval >= 3 && retval <= 2050) {
#ifdef ZSNES_138N
     int ahead;
#endif
     i=(unsigned char)cpacketdata[1];
#ifdef ZSNES_138N
     ahead=(i-packetrecvhead)&255;
     /* The receive ring has 16 slots. Re-ACK old duplicates without storing them. */
     if (ahead>=16 && ahead<128) return 0;
#endif
     blah[0]=2;
     blah[1]=cpacketdata[1];
     sendto(ugamesocket,blah,2,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
#ifdef ZSNES_138N
     if (ahead>=16) return 0;
#endif
     if (!packetreceived[i]){
       packetreceived[i]=1;
       packetreceivesize[i]=retval-2;
       CopyMemory(&(packetrdata[2048*(i & 0x0F)]),&(cpacketdata[2]),retval-2);
     }
   }
   if (cpacketdata[0]==2){
     packetconfirm[cpacketdata[1]]=1;
     while ((packetconfirm[packetnumhead]) && (packetnum!=packetnumhead))
       packetnumhead=(packetnumhead+1) & 0xFF;
   }

   if (retval == 2 && (cpacketdata[0]==16) && (cpacketdata[1]!=SendPtr)){
      i=cpacketdata[1];
      cpacketdata[0]=17;
      cpacketdata[2]=SendPtr;
      i3=3;
      while (i!=SendPtr){
        if (i3 + 1 + SendBufferSize[i] > sizeof(cpacketdata)) break;
        cpacketdata[i3]=SendBufferSize[i];
        i3++;
        for (i4=0;i4<SendBufferSize[i];i4++){
          cpacketdata[i3]=SendBuffer[i4+(i << 5)];
          i3++;
        }
        i=(i+1) & 0xFF;
      }
      cpacketdata[2]=i;
      sendto(ugamesocket,cpacketdata,i3,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
      return(0);
   }

   if (retval >= 3 && cpacketdata[0]==17){
     i2=cpacketdata[1];
     i3=3;
     while (i2!=cpacketdata[2]){
       if (i3 >= retval) return 0;
       i4=cpacketdata[i3];
       i3++;
       if (i4 < 2 || i4 > 32 || i3 + i4 > retval) return 0;
       RecvFlags[i2]=1;
       RecvBufferSize[i2]=i4;
       for (i5=0;i5<i4;i5++){
         RecvBuffer[(i2 << 5)+i5]=cpacketdata[i3];
         i3++;
       }
       i2=(i2+1) & 0xFF;
     }
   }

   if (retval < 5) return 0;
   i2=RecvPtr+(RecvPtr2 << 8);
   i3=(cpacketdata[2]+(cpacketdata[3] << 8))-i2;
   if (i3<0) i3+=65536;

   if ((((cpacketdata[0] & 0xF7)==4) || ((cpacketdata[0] & 0xF7)==5))
      && ((i3>=0) && (i3<=127))) {


      CLatencyVal=cpacketdata[1];
      i=cpacketdata[2];
      i3=0;

      if ((cpacketdata[0] & 0x07)==4){
        for (i2=0;i2<cpacketdata[4];i2++){
          RecvBuffer[((i-i2) & 0xFF) << 5] = 0;
          RecvBuffer[(((i-i2) & 0xFF) << 5)+1] = CLatencyVal;
          RecvFlags[((i-i2) & 0xFF)] = 1;
          RecvBufferSize[((i-i2) & 0xFF)] = 2;
        }
        i3+=5;
      } else {
        if (cpacketdata[4] > 32 || 5 + cpacketdata[4] > retval) return 0;
        for (i2=0;i2<cpacketdata[4];i2++){
          RecvBuffer[(i << 5) + i2] = cpacketdata[i2+5];
        }
        RecvFlags[i] = 1;
        RecvBufferSize[i] = cpacketdata[4];
        i3+=cpacketdata[4]+5;
      }
      if (cpacketdata[0] & 0x08){
        int wire_size=retval;
        if (i3 >= wire_size) return 0;
        retval=cpacketdata[i3];
        i3++;
        for (i2=0;i2<retval;i2++){
          if (i3+2 > wire_size) return 0;
          i=cpacketdata[i3];
          i5=cpacketdata[i3+1];
          i3+=2;
          if (i5 < 2 || i5 > 32 || i3+i5 > wire_size) return 0;
          RecvFlags[i] = 1;
          RecvBufferSize[i] = i5;
          if ((cpacketdata[i3]==0) && (i5==3)){
            i7 = cpacketdata[i3+2];
            for (i6=0;i6<i7;i6++){
              RecvFlags[(i-i6) & 0xFF] = 1;
              RecvBufferSize[(i-i6) & 0xFF] = 2;
            }
            for (i4=0;i4<i5;i4++){
              for (i6=0;i6<i7;i6++)
                RecvBuffer[(((i-i6) & 0xFF) << 5)+i4]=cpacketdata[i3];
              i3++;
            }
          }
          else
          {
           for (i4=0;i4<i5;i4++){
              RecvBuffer[(i << 5)+i4]=cpacketdata[i3];
              i3++;
            }
          }
        }
      }
   }

   return(1);  /* A datagram was consumed, even if it only acknowledged a send. */
}


void PacketResend()
{
   int i;
   for (i=0;i<256;i++) {
     if ((packettimeleft[i]==0) && (packetconfirm[i]==0)){
       packettimeleft[i]=180;
       if (packetresent[i]==1) packettimeleft[i]=60;
       if (packetresent[i]==2) packettimeleft[i]=90;
       if (packetsize[i]>512) packettimeleft[i]=60*3;
       packetresent[i]++;
       CopyMemory(&(cpacketdata[2]),&(packetdata[2048*(i & 0x0F)]),packetsize[i]);
       cpacketdata[0]=1;
       cpacketdata[1]=(char)i;
       sendto(ugamesocket,cpacketdata,packetsize[i]+2,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
     }
   }
}

extern void UpdateVFrame(void);

int SendData(int dsize,unsigned char *dptr)
{
   int retval;
    char message1[256];

   if (UDPEnable){
     if (dsize<=0 || dsize>2048) return -1;
/*      retval = sendto(ugamesocket,dptr,dsize,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
      if (retval == SOCKET_ERROR)
           {
         NetClose(&gamesocket);
         return(-1);
           }
      return(0);  */

     if (((packetnum-packetnumhead) & 0xFF) >= 15){
//        sprintf(message1,"Packet Overflow.");
//        MessageBox (NULL, message1, "Init Error" , MB_ICONERROR );

        // wait for receive packet, call JoyRead while waiting
        while (((packetnum-packetnumhead) & 0xFF) >= 15){
           PacketResend();
           if (PacketReceive() < 0) return -1;
           UpdateVFrame();
           while ((packetconfirm[packetnumhead]) && (packetnum!=packetnumhead))
             packetnumhead=(packetnumhead+1) & 0xFF;
        }
     }
     CopyMemory(&(cpacketdata[2]),dptr,dsize);
     CopyMemory(&(packetdata[2048*(packetnum & 0x0F)]),dptr,dsize);
     packetsize[packetnum]=dsize;
     packetconfirm[packetnum]=0;
     cpacketdata[0]=1;
     cpacketdata[1]=(char)packetnum;
     retval = sendto(ugamesocket,cpacketdata,dsize+2,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
     packettimeleft[packetnum]=60;
     if (dsize>512) packettimeleft[packetnum]=90;
     packetresent[packetnum]=1;
     packetnum=(packetnum+1) & 0xFF;
     if (retval == SOCKET_ERROR)
          {
        CloseUdp();
        return(-1);
          }
     return(0);
   }

   /* send data with the socket */
#ifdef ZSNES_136N
   while (dsize > 0) {
      retval = send(gamesocket,dptr,dsize,NET_SEND_FLAG);
      if (retval <= 0) return -1;
      dptr += retval;
      dsize -= retval;
   }
   return 0;
#else
   retval = send(gamesocket,dptr,dsize,NET_SEND_FLAG);
   if (retval == SOCKET_ERROR)
	{
      NetClose(&gamesocket);
      return(-1);
	}
   return(0);
#endif
}


/**********************************************************\
* Send data UDP                                            *
* - parameters :                                           *
*        - size of data                                    *
*        - pointer to data                                 *
* - return 0 on success other value on error               *
*                                                          *
* - side effects :                                         *
*        - close the socket on error                       *
\**********************************************************/

int AttachEnd(int psb){
   int i,i2,i3,ps;
//int PrevSPacket[4];
//int PrevSData[4*32];
//int PrevSSize[4];

   ps=psb;
   i2=0;
   for (i=0;i<(UDPBackTrace-1);i++){
     if (PrevSPacket[i]) i2++;
   }
//   if (PrevSPacket[0]) i2=0;
   if (i2){
      cpacketdata[0]+=8;
      cpacketdata[ps]=(char)i2;
      ps++;
      for (i=0;i<(UDPBackTrace-1);i++){
        if (PrevSPacket[i]){
          cpacketdata[ps]=PrevSPtr[i];
          cpacketdata[ps+1]=PrevSSize[i];
          ps+=2;
          for (i3=0;i3<PrevSSize[i];i3++){
            cpacketdata[ps]=PrevSData[i*32+i3];
            ps++;
          }
        }
      }
      for (i=0;i<(UDPBackTrace-2);i++){
        PrevSPacket[i]=PrevSPacket[i+1];
        PrevSSize[i]=PrevSSize[i+1];
        PrevSPtr[i]=PrevSPtr[i+1];
        CopyMemory(&(PrevSData[i*32]),&(PrevSData[i*32+32]),32);
      }
   }

   return ps;
}

int SendDataUDP(int dsize,unsigned char *dptr)
{
   int retval,i;
   int packetsize;



//   return (SendData(dsize,dptr));

   if (UDPEnable){

/*int SendPtr;
char SendBuffer[256*32];
char SendBufferSize[256];*/
      blahblahblah++;

      packetsize = 0;

      for (i=0;i<dsize;i++)
        SendBuffer[SendPtr*32+i]=dptr[i];
      SendBufferSize[SendPtr]=dsize;

      if ((dsize == 2) && (dptr[0]<=1)){
        if (SendRepeated < 32) SendRepeated++;
        cpacketdata[0]=4;
        cpacketdata[1]=dptr[1];
        cpacketdata[2]=(char)SendPtr;
        cpacketdata[3]=(char)SendPtr2;
        cpacketdata[4]=(char)SendRepeated;
        packetsize=5;
        packetsize=AttachEnd(packetsize);
        PrevSPacket[UDPBackTrace-2]=0;
        SendPtr=(SendPtr+1) & 0xFF;
        if (!SendPtr) SendPtr2=(SendPtr2+1) & 0xFF;
        retval = sendto(ugamesocket,cpacketdata,packetsize,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
        if (retval == SOCKET_ERROR)
           {
         NetClose(&gamesocket);
         return(-1);
           }
      } else {
        if (SendRepeated){
          PrevSPacket[UDPBackTrace-2]=1;
          PrevSSize[UDPBackTrace-2]=3;
          PrevSData[(UDPBackTrace-2)*32]=0;
          PrevSData[(UDPBackTrace-2)*32+1]=dptr[1];
          PrevSData[(UDPBackTrace-2)*32+2]=SendRepeated;
          PrevSPtr[UDPBackTrace-2]=(SendPtr-1) & 0xFF;
        }
        SendRepeated=0;
        cpacketdata[0]=5;
        cpacketdata[1]=dptr[1];
        cpacketdata[2]=SendPtr;
        cpacketdata[3]=SendPtr2;
        cpacketdata[4]=dsize;
        packetsize=5;
        for (i=0;i<dsize;i++)
          cpacketdata[i+5]=dptr[i];
        packetsize+=dsize;
        packetsize=AttachEnd(packetsize);

        PrevSPacket[UDPBackTrace-2]=1;
        PrevSSize[UDPBackTrace-2]=dsize;
        for (i=0;i<dsize;i++)
          PrevSData[(UDPBackTrace-2)*32+i]=dptr[i];
        PrevSPtr[UDPBackTrace-2]=SendPtr;

        SendPtr=(SendPtr+1) & 0xFF;
        if (!SendPtr) SendPtr2=(SendPtr2+1) & 0xFF;
        retval = sendto(ugamesocket,cpacketdata,packetsize,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
        if (retval == SOCKET_ERROR)
           {
         NetClose(&gamesocket);
         return(-1);
           }
      }
      return(0); 
   }

   /* send data with the socket */
#ifdef ZSNES_136N
#ifdef ZSNES_139N
   if (NetCryptoTCPData(gamesocket)) return NetCryptoWriteFrame(dptr,dsize);
#endif
   return SendData(dsize,dptr);
#else
   retval = sendto(gamesocket,dptr,dsize,NET_SEND_FLAG,(struct sockaddr *) &ugameaddress,sizeof(struct sockaddr));
   if (retval == SOCKET_ERROR)
	{
      NetClose(&gamesocket);
      return(-1);
	}
   return(0);
#endif
}


/**********************************************************\
* Get data left                                            *
* - return size left on success negative value on error    *
*                                                          *
* - side effects :                                         *
*        - close the socket on error                       *
\**********************************************************/

int GetLeft()
{
   int retval;
   int tempsize;
#ifdef ZSNES_139N
   if (NetCryptoActive(gamesocket)) {
      unsigned char pending[2048];
      return NetCryptoRead(gamesocket,pending,sizeof pending,MSG_PEEK);
   }
#endif
#ifdef __DJGPP__
   retval = ioctlsocket(gamesocket,FIONREAD,(char *)&tempsize);
#elif defined(__LINUX__)
   retval = ioctl(gamesocket,FIONREAD,&tempsize);
#else
   retval = ioctlsocket(gamesocket,FIONREAD,(u_long *)&tempsize);
#endif
   if (retval == SOCKET_ERROR)
	{
      NetClose(&gamesocket);
      return(-1);
	}
   return(tempsize);
}

int GetLeftUDP()
{
   fd_set zrf;
   struct timeval nto;
   int r;
   int tempsize;

   nto.tv_sec=0;
   nto.tv_usec=0; /* return immediately */

   if (userversocket==INVALID_SOCKET) return -1;
#ifdef ZSNES_139N
   if (NetCryptoActive(userversocket)) {
      unsigned char pending[1];
      return NetCryptoRead(userversocket,pending,sizeof pending,MSG_PEEK);
   }
#endif
   FD_ZERO(&zrf);
   FD_SET(userversocket,&zrf);
   r=select(userversocket+1,&zrf,0,0,&nto);

   if (r == SOCKET_ERROR)
	{
      CloseUdp();
      return(-1);
	}
   return(r);
}


/**********************************************************\
* Receive data                                             *
* - parameters :                                           *
*        - size of data                                    *
*        - pointer to data                                 *
* - return size on success negative value on error         *
*                                                          *
* - side effects :                                         *
*        - close the socket on error                       *
\**********************************************************/

int GetData(int dsize,unsigned char *dptr)
{
   int retval,i;
   int dataleft;

   retval=0;

      // Temporary UDP routines
   if (UDPEnable) {
     PacketResend();
#ifdef ZSNES_138N
     /* Control datagrams can be interleaved with ROM blocks. Stop once a
        reliable block is ready, or after a bounded amount of socket work. */
     for (i=0; i<32; ++i) {
       int result=PacketReceive();
       if (result<0) return -1;
       if (result==0 || UDPMode2 || packetreceived[packetrecvhead]) break;
     }
#else
     if (PacketReceive() < 0) return -1;
#endif

     i=packetrecvhead;
     if (packetreceived[i]){
       if (packetreceivesize[i] > dsize) return -1;
       CopyMemory(dptr,&(packetrdata[2048*(i & 0x0F)]),packetreceivesize[i]);
       retval = packetreceivesize[i];
#ifdef ZSNES_138N
       packetreceived[i]=0;
#else
       packetreceived[(i+128) & 0xFF]=0;
#endif
       packetrecvhead=(i+1) & 0xFF;
       return(retval); 
     }

     i=RecvPtr;
     if ((RecvFlags[i]) && (UDPMode2)){
       if (RecvBufferSize[i] > dsize) return -1;
       CopyMemory(dptr,&(RecvBuffer[32*i]),RecvBufferSize[i]);
       retval = RecvBufferSize[i];
       RecvFlags[(i+128) & 0xFF]=0;
       RecvPtr=(RecvPtr+1) & 0xFF;
       if (!RecvPtr) RecvPtr2=(RecvPtr2+1) & 0xFF;
       CounterA=90;
       return(retval);
     }

     if ((CounterA==0) & (UDPMode2)){
       // Send 16+RecvPtr
       cpacketdata[0]=16;
       cpacketdata[1]=RecvPtr;
       sendto(ugamesocket,cpacketdata,2,NET_SEND_FLAG,(struct sockaddr *)&ugameaddress,sizeof(ugameaddress));
       CounterA=90;
       return(0);
     }

     return(0);
   }

#ifdef ZSNES_136N
   {
      fd_set readable;
      struct timeval now = {0, 0};
      if (gamesocket==INVALID_SOCKET) return -1;
#ifdef ZSNES_139N
      if (NetCryptoActive(gamesocket)) return NetCryptoRead(gamesocket,dptr,dsize,0);
#endif
      FD_ZERO(&readable);
      FD_SET(gamesocket, &readable);
      retval = select(gamesocket+1, &readable, NULL, NULL, &now);
      if (retval <= 0) return retval;
      retval = recv(gamesocket,dptr,dsize,0);
      return retval > 0 ? retval : -1;
   }
#endif
   dataleft=GetLeft();
   if(dataleft==0) return(0);

   if(dataleft<dsize)
   {
      dsize=dataleft;
   }
   /* get data with the socket */
   retval = recv(gamesocket,dptr,dsize,0);
   if (retval == SOCKET_ERROR)
	{
      NetClose(&gamesocket);
      return(-1);
	}
   return(retval);
}


void GetHostName()
{
#ifdef __DJGPP__
  extern void DOSNetDescribe(void);
  DOSNetDescribe();
  return;
#endif
  HOSTENT* phe;

  if (!NetStartup()){

    strcpy(hostname,"IP N/A");
    gethostname(blah,255);
    phe = gethostbyname(blah);
    if (phe && phe->h_addr)
        sprintf(hostname,"YOUR IP: %s",inet_ntoa(*(struct in_addr*)phe->h_addr));
    NetCleanup();
  }
}

void UDPWait1Sec(){
  CounterB=60;
  while (CounterB>0)
    UpdateVFrame();
}

void UDPClearVars(){
  int i;
  CounterA=-1;
#ifdef ZSNES_136N
  SendRepeated=0;
#endif
  RecvPtr = 0;
  SendPtr = 0;
  for (i=0;i<16;i++)
    PrevSPacket[i]=0;
  for (i=0;i<256;i++)
    RecvFlags[i]=0;
}

void UDPEnableMode(){
#ifdef ZSNES_136N
  CounterA=90;
#endif
  UDPMode2=1;
}

void UDPDisableMode(){
  UDPMode2=0;
}

void WinErrorA2(void){
    char message1[256];
    sprintf(message1,"Failed waiting for checksum.");
    MessageBox (NULL, message1, "Init Error" , MB_ICONERROR );
}

void WinErrorB2(void){
    char message1[256];
    sprintf(message1,"Failed waiting for confirmation.");
    MessageBox (NULL, message1, "Init Error" , MB_ICONERROR );
}

void WinErrorC2(void){
    char message1[256];
    sprintf(message1,"Failed waiting for confirmation(B).");
    MessageBox (NULL, message1, "Init Error" , MB_ICONERROR );
}

