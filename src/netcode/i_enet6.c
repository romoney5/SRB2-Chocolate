// SONIC ROBO BLAST 2
//-----------------------------------------------------------------------------
// Copyright (C) 2024 by Sonic Team Junior.
//
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  i_enet.c
/// \brief ENET6 driver, peer code.
///        This is not really OS-dependent because all OSes have the same socket API.
///        Just use ifdef for OS-dependent parts.

#define NOOP
#define HAVE_ENET6A
#ifdef HAVE_ENET6A
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef __GNUC__
#include <unistd.h>
#endif

#ifndef NO_IPV6
	#define HAVE_IPV6
#endif

#ifdef HAVE_SOCKSA
#ifdef _WIN32
	#define USE_WINSOCK
	#if defined (_WIN64) || defined (HAVE_IPV6)
		#define USE_WINSOCK2
	#else //_WIN64/HAVE_IPV6
		#define USE_WINSOCK1
	#endif
#endif //WIN32 OS

#ifdef USE_WINSOCK2
	#include <ws2tcpip.h>
#endif
#endif

#ifdef HAVE_ENET6A
#include "enet6/enet.h"
#endif

#include "../doomdef.h"

#ifdef HAVE_SOCKSA
#ifdef USE_WINSOCK1
	#include <winsock.h>
#else
	#ifndef USE_WINSOCK
		#include <arpa/inet.h>
		#ifdef __APPLE_CC__
			#ifndef _BSD_SOCKLEN_T_
				#define _BSD_SOCKLEN_T_
			#endif //_BSD_SOCKLEN_T_
		#endif //__APPLE_CC__
		#include <sys/socket.h>
		#include <netinet/in.h>
		#include <netdb.h>
		#include <sys/ioctl.h>
	#endif //normal BSD API

	#include <errno.h>
	#include <time.h>

	#if defined (__unix__) || defined (__APPLE__) || defined (UNIXCOMMON)
		#include <sys/time.h>
	#endif // UNIXCOMMON
#endif

#ifdef USE_WINSOCK
	// some undefined under win32
	#undef errno
	//#define errno WSAGetLastError() //Alam_GBC: this is the correct way, right?
	#define errno h_errno // some very strange things happen when not using h_error?!?
	#ifdef EWOULDBLOCK
	#undef EWOULDBLOCK
	#endif
	#define EWOULDBLOCK WSAEWOULDBLOCK
	#ifdef EMSGSIZE
	#undef EMSGSIZE
	#endif
	#define EMSGSIZE WSAEMSGSIZE
	#ifdef ECONNREFUSED
	#undef ECONNREFUSED
	#endif
	#define ECONNREFUSED WSAECONNREFUSED
	#ifdef ETIMEDOUT
	#undef ETIMEDOUT
	#endif
	#define ETIMEDOUT WSAETIMEDOUT
	#ifdef EHOSTUNREACH
	#undef EHOSTUNREACH
	#endif
	#define EHOSTUNREACH WSAEHOSTUNREACH
	#ifndef IOC_VENDOR
	#define IOC_VENDOR 0x18000000
	#endif
	#ifndef _WSAIOW
	#define _WSAIOW(x,y) (IOC_IN|(x)|(y))
	#endif
	#ifndef SIO_UDP_CONNRESET
	#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR,12)
	#endif
	#ifndef AI_ADDRCONFIG
	#define AI_ADDRCONFIG 0x00000400
	#endif
	#ifndef STATUS_INVALID_PARAMETER
	#define STATUS_INVALID_PARAMETER 0xC000000D
	#endif
#endif // USE_WINSOCK

typedef union
{
	struct sockaddr     any;
	struct sockaddr_in  ip4;
#ifdef HAVE_IPV6
	struct sockaddr_in6 ip6;
#endif
} mysockaddr_t;
#endif

#ifdef HAVE_MINIUPNPC
	#ifdef MINIUPNP_STATICLIB
		#include "miniwget.h"
		#include "miniupnpc.h"
		#include "upnpcommands.h"
	#else
		#include "miniupnpc/miniwget.h"
		#include "miniupnpc/miniupnpc.h"
		#include "miniupnpc/upnpcommands.h"
	#endif
		static boolean UPNP_support = true;
#endif // HAVE_MINIUPNC

#define MAXBANS 100

#include "../i_system.h"
#include "i_net.h"
#include "d_net.h"
#include "d_netfil.h"
#include "i_enet6.h"
#include "../m_argv.h"

#include "../doomstat.h"

#ifdef HAVE_SOCKSA
// win32
#ifdef USE_WINSOCK
	// winsock stuff (in winsock a socket is not a file)
	#define ioctl ioctlsocket
	#define close closesocket
#endif

#include "i_addrinfo.h"
#define SELECTTEST
#endif
#define DEFAULTPORT "5129"

#define PEERDISCONNECTNORMAL 1
#define PEERDISCONNECTKICK 2
#define PEERDISCONNECTBANED 3

#ifdef HAVE_SOCKSA
#ifdef USE_WINSOCK
	typedef SOCKET SOCKET_TYPE;
	#define ERRSOCKET (SOCKET_ERROR)
#else
	#if defined (__unix__) || defined (__APPLE__) || defined (__HAIKU__)
		typedef int SOCKET_TYPE;
	#else
		typedef unsigned long SOCKET_TYPE;
	#endif
	#define ERRSOCKET (-1)
#endif
#endif

#define IPV6_MULTICAST_ADDRESS "ff15::57e1:1a12"

#ifdef HAVE_SOCKSA
// define socklen_t in DOS/Windows if it is not already defined
#ifdef USE_WINSOCK1
	typedef int socklen_t;
#endif
#endif
static ENetHost *myhost;
static size_t myhostses = 0;
static ENetAddressType myfamily[MAXNETNODES+1] = {ENET_ADDRESS_TYPE_ANY};
static ENetEvent myevent;
static ENetPeer mypeer[MAXNETNODES+1];
static ENetPacket mypacket;
static ENetHost *nodehost;
static ENetEvent nodeevent;
static ENetPeer nodepeer[MAXNETNODES+1];
static ENetAddress clientaddress[MAXNETNODES+1];
static ENetAddress broadcastaddress[MAXNETNODES+1];
static ENetPeer broadcastpeer[MAXNETNODES+1];
static size_t broadcastaddresses = 0;
static boolean nodeconnected[MAXNETNODES+1] = {FALSE};
static ENetAddress banned[MAXBANS];
static UINT8 bannedmask[MAXBANS];

static size_t numbans = 0;
static boolean ENET6_bannednode[MAXNETNODES+1] = {FALSE}; /// \note do we really need the +1?
static boolean init_ENet6_driver = false;

static const char *serverport_name = DEFAULTPORT;
static const char *clientport_name;/* any port */

#ifdef HAVE_SOCKSA
#ifdef USE_WINSOCK
// stupid microsoft makes things complicated
static char *get_WSAErrorStr(int e)
{
	static char buf[256]; // allow up to 255 bytes

	buf[0] = '\0';

	FormatMessageA(
		FORMAT_MESSAGE_FROM_SYSTEM |
		FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL,
		(DWORD)e,
		MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
		(LPTSTR)buf,
		sizeof (buf),
		NULL);

	if (!buf[0]) // provide a fallback error message if no message is available for some reason
		sprintf(buf, "Unknown error");

	return buf;
}
#undef strerror
#define strerror get_WSAErrorStr
#endif

#ifdef USE_WINSOCK2
#define inet_ntop inet_ntopA
#define HAVE_NTOP
static const char* inet_ntopA(short af, const void *cp, char *buf, socklen_t len)
{
	DWORD Dlen = len, AFlen = 0;
	SOCKADDR_STORAGE any;
	LPSOCKADDR anyp = (LPSOCKADDR)&any;
	LPSOCKADDR_IN any4 = (LPSOCKADDR_IN)&any;
	LPSOCKADDR_IN6 any6 = (LPSOCKADDR_IN6)&any;

	if (!buf)
	{
		WSASetLastError(STATUS_INVALID_PARAMETER);
		return NULL;
	}

	if (af != AF_INET && af != AF_INET6)
	{
		WSASetLastError(WSAEAFNOSUPPORT);
		return NULL;
	}

	ZeroMemory(&any, sizeof(SOCKADDR_STORAGE));
	any.ss_family = af;

	switch (af)
	{
		case AF_INET:
		{
			CopyMemory(&any4->sin_addr, cp, sizeof(IN_ADDR));
			AFlen = sizeof(SOCKADDR_IN);
			break;
		}
		case AF_INET6:
		{
			CopyMemory(&any6->sin6_addr, cp, sizeof(IN6_ADDR));
			AFlen = sizeof(SOCKADDR_IN6);
			break;
		}
	}

	if (WSAAddressToStringA(anyp, AFlen, NULL, buf, &Dlen) == SOCKET_ERROR)
		return NULL;
	return buf;
}
#elif !defined (USE_WINSOCK1)
#define HAVE_NTOP
#endif
#endif

#ifdef HAVE_MINIUPNPC // based on old XChat patch
static void I_ShutdownUPnP(void);
static struct UPNPUrls urls;
static struct IGDdatas data;
static char lanaddr[64];

static inline void I_InitUPnP(void)
{
	const char * const deviceTypes[] = {
		"urn:schemas-upnp-org:device:InternetGatewayDevice:2",
		"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
		0
	};
	struct UPNPDev * devlist = NULL;
	int upnp_error = -2;
	int scope_id = 0;
	int status_code = 0;
	CONS_Printf(M_GetText("Looking for UPnP Internet Gateway Device\n"));
	devlist = upnpDiscoverDevices(deviceTypes, 500, NULL, NULL, 0, false, 2, &upnp_error, 0);
	if (devlist)
	{
		struct UPNPDev *dev = devlist;
		char * descXML;
		int descXMLsize = 0;
		while (dev)
		{
			if (strstr (dev->st, "InternetGatewayDevice"))
				break;
			dev = dev->pNext;
		}
		if (!dev)
			dev = devlist; /* defaulting to first device */

		CONS_Printf(M_GetText("Found UPnP device:\n desc: %s\n st: %s\n"),
		           dev->descURL, dev->st);

		UPNP_GetValidIGD(devlist, &urls, &data, lanaddr, sizeof(lanaddr));
		CONS_Printf(M_GetText("Local LAN IP address: %s\n"), lanaddr);
		descXML = miniwget(dev->descURL, &descXMLsize, scope_id, &status_code);
		if (descXML)
		{
			parserootdesc(descXML, descXMLsize, &data);
			free(descXML);
			descXML = NULL;
			memset(&urls, 0, sizeof(struct UPNPUrls));
			memset(&data, 0, sizeof(struct IGDdatas));
			GetUPNPUrls(&urls, &data, dev->descURL, status_code);
			I_AddExitFunc(I_ShutdownUPnP);
		}
		freeUPNPDevlist(devlist);
	}
	else if (upnp_error == UPNPDISCOVER_SOCKET_ERROR)
	{
		CONS_Printf(M_GetText("No UPnP devices discovered\n"));
	}
}

static inline void I_UPnP_add(const char * addr, const char *port, const char * servicetype)
{
	if (addr == NULL)
		addr = lanaddr;
	if (!urls.controlURL || urls.controlURL[0] == '\0')
		return;
	UPNP_AddPortMapping(urls.controlURL, data.first.servicetype,
	                    port, port, addr, "SRB2", servicetype, NULL, NULL);
}

static inline void I_UPnP_rem(const char *port, const char * servicetype)
{
	if (!urls.controlURL || urls.controlURL[0] == '\0')
		return;
	UPNP_DeletePortMapping(urls.controlURL, data.first.servicetype,
	                       port, servicetype, NULL);
}

static void I_ShutdownUPnP(void)
{
	I_UPnP_rem(serverport_name, "UDP");
	FreeUPNPUrls(&urls);
}
#endif

static const char *ENET6_AddrToStr(ENetAddress *sk)
{
	static char s[64]; // 255.255.255.255:65535 or
	// [ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff]:65535
#ifdef HAVE_IPV6
#ifdef HAVE_IPV6
	int v6 = (sk->type == ENET_ADDRESS_TYPE_IPV6);
#else
	int v6 = 0;
#endif
	void *addr;
	int error;

	if(sk->type == ENET_ADDRESS_TYPE_IPV4)
		addr = &sk->host.v4;
#ifdef HAVE_IPV6
	else if(sk->type == ENET_ADDRESS_TYPE_IPV6)
		addr = &sk->host.v6;
#endif
	else
		addr = NULL;

	error = enet_address_get_host_ip(sk, s, sizeof (s) - v6);

	if(addr == NULL)
		sprintf(s, "No address");
	else if(error != 0)
		sprintf(s, "Unknown family type, error");
#ifdef HAVE_IPV6
	else if(sk->type == ENET_ADDRESS_TYPE_IPV6)
	{
		s[0] = '[';
		strcat(s, "]");

		if (sk->port != 0)
			strcat(s, va(":%d", sk->port));
	}
#endif
	else if(sk->type == ENET_ADDRESS_TYPE_IPV4  && sk->port  != 0)
		strcat(s, va(":%d", sk->port));

#else
	if (sk->type == ENET_ADDRESS_TYPE_IPV4)
	{
		strcpy(s, enet_address_get_host_ip(sk, s, sizeof (s) - v6));
		if (sk->port != 0) strcat(s, va(":%d", sk->port));
	}
	else
		sprintf(s, "Unknown type");
#endif
	return s;
}

static const char *ENET6_GetNodeAddress(INT32 node)
{
	if (node == 0)
		return "self";
	switch (nodepeer[node].state)
	{
		case ENET_PEER_STATE_CONNECTING:
		case ENET_PEER_STATE_ACKNOWLEDGING_CONNECT:
		case ENET_PEER_STATE_CONNECTION_PENDING:
		case ENET_PEER_STATE_CONNECTION_SUCCEEDED:
		case ENET_PEER_STATE_CONNECTED:
			return ENET6_AddrToStr(&nodepeer[node].address);
			break;
		case ENET_PEER_STATE_DISCONNECTED:
		case ENET_PEER_STATE_DISCONNECT_LATER:
		case ENET_PEER_STATE_DISCONNECTING:
		case ENET_PEER_STATE_ACKNOWLEDGING_DISCONNECT:
		case ENET_PEER_STATE_ZOMBIE:
			return NULL;
			break;
	}
}

static const char *ENET6_GetBanAddress(size_t ban)
{
	if (ban >= numbans)
		return NULL;
	return ENET6_AddrToStr(&banned[ban]);
}

static const char *ENET6_GetBanMask(size_t ban)
{
	static char s[16]; //255.255.255.255 netmask? no, just CDIR for only
	if (ban >= numbans)
		return NULL;
	if (sprintf(s,"%d",bannedmask[ban]) > 0)
		return s;
	return NULL;
}

#ifdef HAVE_IPV6
static boolean ENET6_cmpipv6(ENetAddress *a, ENetAddress *b, UINT8 mask)
{
	UINT8 bitmask;
	I_Assert(mask <= 128);
	if (memcmp(&a->host.v6, &b->host.v6, mask / 8) != 0)
		return false;
	if (mask % 8 == 0)
		return true;
	bitmask = 255 << (mask % 8);
	return (a->host.v6[mask / 8] & bitmask) == (b->host.v6[mask / 8] & bitmask);
}
#endif

typedef union {
	UINT32 bitmask;
	UINT8 bitmask8[4];
} ATTRPACK bitmaskv4;

static boolean ENET6_cmpaddr(ENetAddress *a, ENetAddress *b, UINT8 mask)
{
	bitmaskv4 bm;
	bm.bitmask = INADDR_NONE;

	if (a->type != b->type)
		return false;

	if (mask && mask < 32)
		bm.bitmask = htonl((UINT32)(-1) << (32 - mask));

	if (b->type == ENET_ADDRESS_TYPE_IPV4)
		return (
				(a->host.v4[0] & bm.bitmask8[0]) == (b->host.v4[0] & bm.bitmask8[0]) &&
				(a->host.v4[1] & bm.bitmask8[1]) == (b->host.v4[1] & bm.bitmask8[1]) &&
				(a->host.v4[2] & bm.bitmask8[2]) == (b->host.v4[2] & bm.bitmask8[2]) &&
				(a->host.v4[3] & bm.bitmask8[3]) == (b->host.v4[3] & bm.bitmask8[3])
		       )
			&& (b->port == 0 || (a->port == b->port));
#ifdef HAVE_IPV6
	else if (b->type == ENET_ADDRESS_TYPE_IPV6)
		return ENET6_cmpipv6(a, b, mask)
			&& (b->port == 0 || (a->port == b->port));
#endif
	else
		return false;
}

// This is a hack. For some reason, nodes aren't being freed properly.
// This goes through and cleans up what nodes were supposed to be freed.
/** \warning This function causes the file downloading to stop if someone joins.
  *          How? Because it removes nodes that are connected but not in game,
  *          which is exactly what clients downloading a file are.
  */
static void cleanupnodes(void)
{
	if (!Playing())
		return;

	// Why can't I start at zero?
	for (SINT8 j = 1; j < MAXNETNODES; j++)
		if (!(netnodes[j].ingame || SendingFile(j)))
			nodeconnected[j] = false;
}

static SINT8 getfreenode(void)
{
	cleanupnodes();

	for (SINT8 j = 0; j < MAXNETNODES; j++)
		if (!nodeconnected[j])
		{
			nodeconnected[j] = true;
			return j;
		}

	/** \warning No free node? Just in case a node might not have been freed properly,
	  *          look if there are connected nodes that aren't in game, and forget them.
	  *          It's dirty, and might result in a poor guy having to restart
	  *          downloading a needed wad, but it's better than not letting anyone join...
	  */
	/*I_Error("No more free nodes!!1!11!11!!1111\n");
	for (SINT8 j = 1; j < MAXNETNODES; j++)
		if (!netnodes[j].ingame)
			return j;*/

	return -1;
}

#ifdef _DEBUG
void Command_Numnodes(void)
{
	INT32 connected = 0;
	INT32 ingame = 0;

	for (INT32 i = 1; i < MAXNETNODES; i++)
	{
		if (!(nodeconnected[i] || netnodes[i].ingame))
			continue;

		if (nodeconnected[i])
			connected++;
		if (netnodes[i].ingame)
			ingame++;

		CONS_Printf("%2d - ", i);
		if (netnodes[i].player != -1)
			CONS_Printf("player %.2d", netnodes[i].player);
		else
			CONS_Printf("         ");
		if (nodeconnected[i])
			CONS_Printf(" - connected");
		else
			CONS_Printf(" -          ");
		if (netnodes[i].ingame)
			CONS_Printf(" - ingame");
		else
			CONS_Printf(" -       ");
		CONS_Printf(" - %s\n", I_GetNodeAddress(i));
	}

	CONS_Printf("\n"
				"Connected: %d\n"
				"Ingame:    %d\n",
				connected, ingame);
}
#endif

// Returns true if a packet was received from a new node, false in all other cases
static boolean ENET6_NetGet(void)
{
	size_t i;
	int nodeindex;
	ENetAddress fromaddress;
	static char strAddress[64];
	NOOP
	
	while (enet_host_service(nodehost, &nodeevent, 0) > 0)
	{
		switch (nodeevent.type)
		{
		case ENET_EVENT_TYPE_NONE:
			doomcom->remotenode = -1; // no packet
			return false;
		case ENET_EVENT_TYPE_CONNECT:
			for (i = 0; i < numbans; i++)
			{
				if (ENET6_cmpaddr(&nodeevent.peer->address, &banned[i], bannedmask[i]))
				{ 
					DEBFILE("This dude has been banned\n");
					enet_peer_disconnect_later(nodeevent.peer, PEERDISCONNECTBANED);
					return false;
				}
			}
			enet_address_get_host(&(nodeevent.peer->address), strAddress, sizeof(strAddress));
			DEBFILE(va("A new client connected from %s:%u.\n", 
					strAddress,
					nodeevent.peer -> address.port));
				// find a free slot
				nodeindex = getfreenode();
				if (nodeindex > 0)
				{
					nodepeer[nodeindex] = *nodeevent.peer;
					clientaddress[nodeindex] = nodeevent.peer->address;
					DEBFILE(va("New node detected: node:%d address:%s\n", nodeindex,
							ENET6_GetNodeAddress(nodeindex)));
					doomcom->remotenode = (INT16)nodeindex; // good packet from a game player
					doomcom->datalength = (INT16)nodeevent.packet->dataLength;
					for (i = 0; i < numbans; i++)
					{
						if (ENET6_cmpaddr(&nodeevent.peer->address, &banned[i], bannedmask[i]))
						{
							ENET6_bannednode[nodeindex] = true;
							DEBFILE("This dude has been banned\n");
							break;
						}
					}
					if (i == numbans)
						ENET6_bannednode[nodeindex] = false;
					return true;
				}
			return true;
			break;
		case ENET_EVENT_TYPE_RECEIVE:
			// find remote node number
			for (nodeindex = 1; nodeindex <= MAXNETNODES; nodeindex++) //include LAN
			{
				if (ENET6_cmpaddr(&fromaddress, &clientaddress[nodeindex], 0))
				{
					doomcom->remotenode = (INT16)nodeindex; // good packet from a game player
					doomcom->datalength = (INT16)nodeevent.packet->dataLength;
					nodepeer[nodeindex] = *nodeevent.peer;
					return false;
				}
			}
			return false;
			break;
		case ENET_EVENT_TYPE_DISCONNECT:
		case ENET_EVENT_TYPE_DISCONNECT_TIMEOUT:
			// find remote node number
			for (nodeindex = 1; nodeindex <= MAXNETNODES; nodeindex++) //include LAN
			{
				if (ENET6_cmpaddr(&fromaddress, &clientaddress[nodeindex], 0))
				{
					nodeconnected[nodeindex] = false;
					return false;
				}
			}
			return false;
			break;
		}
	}
	
}

// check if we can send (do not go over the buffer)

static fd_set masterset;

#ifdef SELECTTEST
static boolean FD_CPY(fd_set *src, fd_set *dst, SOCKET_TYPE *fd, size_t len)
{
	boolean testset = false;
	FD_ZERO(dst);
	for (size_t i = 0; i < len;i++)
	{
		if(fd[i] != (SOCKET_TYPE)ERRSOCKET &&
		   FD_ISSET(fd[i], src) && !FD_ISSET(fd[i], dst)) // no checking for dups
		{
			FD_SET(fd[i], dst);
			testset = true;
		}
	}
	return testset;
}

static boolean ENET6_CanSend(void)
{
	return true;
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
}

static boolean ENET6_CanGet(void)
{
	return true;
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
}
#endif

static inline ssize_t ENET6_SendToPeer(ENetHost *host, ENetPeer *enet6addr)
{
	ENetPacket *packet;
#ifdef HAVE_IPV6
	NOOP
#endif
	NOOP
	NOOP

	NOOP
	NOOP
	NOOP
#ifdef HAVE_IPV6
	NOOP
#endif
	NOOP
	NOOP

	packet = enet_packet_create(doomcom->data, doomcom->datalength + 1, ENET_PACKET_FLAG_RELIABLE);
	enet_peer_send(enet6addr, 0, packet);
	enet_host_flush(host);
	NOOP
	NOOP
	return true;
}

static void ENET6_NetSend(void)
{
	NOOP

	if (!nodeconnected[doomcom->remotenode])
		return;

	if (doomcom->remotenode == BROADCASTADDR)
	{
		for (size_t i = 0; i < myhostses; i++)
		{
			for (size_t j = 0; j < broadcastaddresses; j++)
			{
				if (myfamily[i] == broadcastaddress[j].type)
					ENET6_SendToPeer(myhost, broadcastpeer[j]);
			}
		}
		return;
	}
	else if (nodepeer[doomcom->remotenode].state == ENET_PEER_STATE_DISCONNECTED )
	{
		for (size_t i = 0; i < myhostes; i++)
		{
	NOOP
				ENET6_SendToPeer(myhost, mypeer[doomcom->remotenode]);
	NOOP
		return;
	}
	else
	{
		ENET6_SendToPeer(nodehost, clientpeer[doomcom->remotenode]);
	}

	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	NOOP
	}
}

static void ENET6_NetFreeNodenum(INT32 numnode)
{
	// can't disconnect from self :)
	if (!numnode || numnode > MAXNETNODES)
		return;

	DEBFILE(va("Free node %d (%s)\n", numnode, ENET6_GetNodeAddress(numnode)));

	nodeconnected[numnode] = false;
	enet_peer_disconnect_now(nodepeer[numnode], PEERDISCONNECTNORMAL);

	memset(&clientaddress[numnode], 0, sizeof (ENetAddress));
}

//
// ENETHost
//

// allocate a host
static SOCKET_TYPE ENET6_Bind(int family, struct sockaddr *addr, socklen_t addrlen)
{
	SOCKET_TYPE s = socket(family, SOCK_DGRAM, IPPROTO_UDP);
	int opt;
	socklen_t opts;
#ifdef FIONBIO
	unsigned long trueval = true;
#endif
	mysockaddr_t straddr;
	socklen_t len = sizeof(straddr);

	if (s == (SOCKET_TYPE)ERRSOCKET)
		return (SOCKET_TYPE)ERRSOCKET;
#ifdef USE_WINSOCK
	{ // Alam_GBC: disable the new UDP connection reset behavior for Win2k and up
#ifdef USE_WINSOCK2
		DWORD dwBytesReturned = 0;
		BOOL bfalse = FALSE;
		WSAIoctl(s, SIO_UDP_CONNRESET, &bfalse, sizeof(bfalse),
		         NULL, 0, &dwBytesReturned, NULL, NULL);
#else
		unsigned long falseval = false;
		ioctl(s, SIO_UDP_CONNRESET, &falseval);
#endif
	}
#endif

	memcpy(&straddr, addr, addrlen);
	I_OutputMsg("Binding to %s\n", SOCK_AddrToStr(&straddr));

	if (family == AF_INET)
	{
		if (straddr.ip4.sin_addr.s_addr == htonl(INADDR_ANY))
		{
			opt = true;
			opts = (socklen_t)sizeof(opt);
			setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (char *)&opt, opts);
		}
		// make it broadcastable
		opt = true;
		opts = (socklen_t)sizeof(opt);
		if (setsockopt(s, SOL_SOCKET, SO_BROADCAST, (char *)&opt, opts))
		{
			CONS_Alert(CONS_WARNING, M_GetText("Could not get broadcast rights\n")); // I do not care anymore
		}
	}
#ifdef HAVE_IPV6
	else if (family == AF_INET6)
	{
		if (memcmp(&straddr.ip6.sin6_addr, &in6addr_any, sizeof(in6addr_any)) == 0) //IN6_ARE_ADDR_EQUAL
		{
			opt = true;
			opts = (socklen_t)sizeof(opt);
			setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (char *)&opt, opts);
		}
#ifdef IPV6_V6ONLY
		// make it IPv6 ony
		opt = true;
		opts = (socklen_t)sizeof(opt);
		if (setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&opt, opts))
		{
			CONS_Alert(CONS_WARNING, M_GetText("Could not limit IPv6 bind\n")); // I do not care anymore
		}
#endif
	}
#endif

	if (bind(s, addr, addrlen) == ERRSOCKET)
	{
		close(s);
		I_OutputMsg("Binding failed\n");
		return (SOCKET_TYPE)ERRSOCKET;
	}

#ifdef HAVE_IPV6
	if (family == AF_INET6)
	{
		// we need to set all of this *after* binding to an address!
		if (memcmp(&straddr.ip6.sin6_addr, &in6addr_any, sizeof(in6addr_any)) == 0) //IN6_ARE_ADDR_EQUAL
		{
			struct ipv6_mreq maddr;

			inet_pton(AF_INET6, IPV6_MULTICAST_ADDRESS, &maddr.ipv6mr_multiaddr);
			maddr.ipv6mr_interface = 0;
			if (setsockopt(s, IPPROTO_IPV6, IPV6_JOIN_GROUP, (const char *)&maddr, sizeof(maddr)) != 0)
			{
				CONS_Alert(CONS_WARNING, M_GetText("Could not register multicast address\n"));
			}
		}
	}
#endif

#ifdef FIONBIO
	// make it non blocking
	opt = true;
	if (ioctl(s, FIONBIO, &trueval) != 0)
	{
		close(s);
		I_OutputMsg("Seting FIOBIO on failed\n");
		return (SOCKET_TYPE)ERRSOCKET;
	}
#endif

	opts = (socklen_t)sizeof(opt);
	getsockopt(s, SOL_SOCKET, SO_RCVBUF, (char *)&opt, &opts);
	CONS_Printf(M_GetText("Network system buffer: %dKb\n"), opt>>10);

	if (opt < 64<<10) // 64k
	{
		opt = 64<<10;
		opts = (socklen_t)sizeof(opt);
		setsockopt(s, SOL_SOCKET, SO_RCVBUF, (char *)&opt, opts);
		getsockopt(s, SOL_SOCKET, SO_RCVBUF, (char *)&opt, &opts);
		if (opt < 64<<10)
			CONS_Alert(CONS_WARNING, M_GetText("Can't set buffer length to 64k, file transfer will be bad\n"));
		else
			CONS_Printf(M_GetText("Network system buffer set to: %dKb\n"), opt>>10);
	}

	if (getsockname(s, &straddr.any, &len) == -1)
		CONS_Alert(CONS_WARNING, M_GetText("Failed to get port number\n"));
	else
	{
		if (family == AF_INET)
			current_port = (UINT16)ntohs(straddr.ip4.sin_port);
#ifdef HAVE_IPV6
		else if (family == AF_INET6)
			current_port = (UINT16)ntohs(straddr.ip6.sin6_port);
#endif
	}

	return s;
}

static boolean ENET6_Socket(void)
{
	size_t s;
	ENetAddress BindAddress;
	int gaie;
#ifdef HAVE_IPV6
	const INT32 b_ipv6 = !M_CheckParm("-noipv6");
#endif
	const char *serv;


	for (s = 0; s < mysocketses; s++)
		mysockets[s] = ERRSOCKET;
	for (s = 0; s < MAXNETNODES+1; s++)
		nodesocket[s] = ERRSOCKET;
	FD_ZERO(&masterset);
	s = 0;

	NOOP
	NOOP
	NOOP
	NOOP
	NOOP

	enet_address_build_any(ENET_ADDRESS_TYPE_ANY, &BindAddress);
	if (serverrunning)
		serv = serverport_name;
	else
		serv = clientport_name;

	if (M_CheckParm("-bindaddr"))
	{
		while (M_IsNextParm())
		{
			BindAddress.host = M_GetNextParm();
			EnetHostServer = enet_host_create(ENET_ADDRESS_TYPE_ANY, &BindAddress, MAXNETNODES+1, 2, net_bandwidth, net_bandwidth);
			if (EnetHostServer != NULL)
			{
#ifdef HAVE_MINIUPNPC
				if (UPNP_support)
				{
					I_UPnP_rem(serverport_name, "UDP");
					I_UPnP_add(NULL, serverport_name, "UDP");
				}
#endif
			}
		}
	}
	else
	{
		EnetHostServer = enet_host_create(ENET_ADDRESS_TYPE_ANY, &BindAddress, MAXNETNODES+1, 2, net_bandwidth, net_bandwidth);
		if (EnetHostServer != NULL)
		{
#ifdef HAVE_MINIUPNPC
			if (UPNP_support)
			{
				I_UPnP_rem(serverport_name, "UDP");
				I_UPnP_add(NULL, serverport_name, "UDP");
			}
		}
	}
#endif

	mysocketses = s;
	if (s == 0) // no sockets?
		return false;

	s = 0;

	// ip + udp
	packetheaderlength = 20 + 8; // for stats

	clientaddress[s].type = ENET_ADDRESS_TYPE_IPV4;
	clientaddress[s].port = 0;
	enet_address_set_host_ip(clientaddress[s].host, INADDR_LOOPBACK); //GetLocalAddress(); // my own ip
	s++;

	s = 0;

	// setup broadcast adress to BROADCASTADDR entry
	broadcastaddress[s].type = ENET_ADDRESS_TYPE_IPV4;
	broadcastaddress[s].port = atoi(DEFAULTPORT);
	enet_address_set_host_ip(clientaddress[s].host, INADDR_BROADCAST);
	s++;

#ifdef HAVE_IPV6
	if (b_ipv6)
	{
		broadcastaddress[s].type = ENET_ADDRESS_TYPE_IPV6;
		broadcastaddress[s].port = atoi(DEFAULTPORT);
		broadcastaddress[s].ip6.sin6_flowinfo = 0;
		inet_pton(AF_INET6, IPV6_MULTICAST_ADDRESS, &broadcastaddress[s].ip6.sin6_addr);
		broadcastaddress[s].ip6.sin6_scope_id = 0;
		s++;
	}
#endif

	broadcastaddresses = s;

	doomcom->extratics = 1; // internet is very high ping

	return true;
}

void I_ShutdownENet6Driver(void)
{
	enet_deinitialize();
	init_ENet6_driver = false;
}

boolean I_InitENet6Driver(void)
{
	boolean ENet6_was_up = init_ENet6_driver;
	if (init_ENet6_driver)
		I_ShutdownENet6Driver();
	if (enet_initialize() == -1)
	{
		init_ENet6_driver = 0;
		return init_ENet6_driver; // No good!
	}
	D_SetDoomcom();
	mypacket.data = doomcom->data;
	init_ENet6_driver = true;
	

	if (!ENet6_was_up && init_ENet6_driver)
	{
		I_AddExitFunc(I_ShutdownENet6Driver);
#ifdef HAVE_MINIUPNPC
		if (M_CheckParm("-noUPnP"))
			UPNP_support = false;
		else
			I_InitUPnP();
#endif
	}
	return init_ENet6_driver;
}

static void ENET6_NetCloseSocket(void)
{
	if (mysocket)
		ENET6_UDP_Close(mysocket);
	mysocket = NULL;
}

static SINT8 ENET6_NetMakeNodewPort(const char *address, const char *port)
{
	SINT8 newnode = -1;
	ENetPeer newpeer;
	ENetAddress hostnameIP;
	size_t i;

	 if (!port || !port[0])
		port = atoi(DEFAULTPORT);

	DEBFILE(va("Creating new node: %s@%s\n", address, port));

	enet_address_set_host(&hostnameIP, ENET_ADDRESS_TYPE_ANY, *address);
	hostnameIP.port = port;

	newpeer = enet_host_connect(EnetHostClient, &hostnameIP, 2, 0); 
	if (newpeer != NULL)
	{
		newnode = getfreenode();
	}
	if (newnode == NULL)
	{
		return -1;
	}

	return newnode;
}


static boolean ENET6_NetOpenSocket(void)

	memset(clientaddress, 0, sizeof (clientaddress));
{
	I_NetSend = ENET6_NetSend;
	I_NetGet = ENET6_NetGet;
	I_NetCloseSocket = ENET6_NetCloseSocket;
	I_NetFreeNodenum = ENET6_NetFreeNodenum;
	I_NetMakeNodewPort = ENET6_NetMakeNodewPort;

	ENET6_NetCloseSocket();

	EnetHostClient = enet_host_create (,NULL, MAXNETNODES+1, 2, net_bandwidth, net_bandwidth);

	return true;
}

static boolean ENET6_Ban(INT32 node)
{
		return false;
}

static boolean ENET6_SetBanAddress(const char *address, const char *mask)
{
		return false;
}

static void ENET6_ClearBans(void)
{
	numbans = 0;
}

static boolean ENET6_NetIsNodeIPv6(INT32 node)
{
#ifdef NO_IPV6
	return false;
#else
	return clientaddress[node].type == ENET_ADDRESS_TYPE_IPV6;
#endif
}

//
// I_InitNetwork
// Only required for DOS, so this is more a dummy
//
boolean I_InitENet6Network(void)
{
	char serverhostname[255];
	const char *urlparam = NULL;
	boolean ret = false;
	const ENetVersion ENET6linked = enet_linked_version();
	I_OutputMsg("Linked with ENET6 version: %cui\n",
                        ENET6linked);
	//if (!M_CheckParm ("-sdlnet"))
	//	return false;
	// initilize the driver

	if (!I_InitENet6Driver())
		return false;
	I_AddExitFunc(I_ShutdownENet6Driver);

	if (M_CheckParm("-port") || M_CheckParm("-serverport"))
	// Combined -udpport and -clientport into -port
	// As it was really redundant having two seperate parms that does the same thing
	/* Sorry Steel, I'm adding these back. But -udpport is a stupid name. */
	{
		/*
		If it's NULL, that's okay! Because then
		we'll get a random port from getaddrinfo.
		*/
		serverport_name = M_GetNextParm();
	}
	if (M_CheckParm("-clientport"))
		clientport_name = M_GetNextParm();

	// parse network game options,
	if (M_CheckParm("-server") || dedicated)
	{
		server = true;

		// If a number of clients (i.e. nodes) is specified, the server will wait for the clients
		// to connect before starting.
		// If no number is specified here, the server starts with 1 client, and others can join
		// in-game.
		// Since Boris has implemented join in-game, there is no actual need for specifying a
		// particular number here.
		// FIXME: for dedicated server, numnodes needs to be set to 0 upon start
		if (dedicated)
			doomcom->numnodes = 0;
/*		else if (M_IsNextParm())
			doomcom->numnodes = (INT16)atoi(M_GetNextParm());*/
		else
			doomcom->numnodes = 1;

		if (doomcom->numnodes < 0)
			doomcom->numnodes = 0;
		if (doomcom->numnodes > MAXNETNODES)
			doomcom->numnodes = MAXNETNODES;

		// server
		servernode = 0;
		// FIXME:
		// ??? and now ?
		// server on a big modem ??? 4*isdn
		net_bandwidth = 16000;
		hardware_MAXPACKETLENGTH = INETPACKETLENGTH;

		ret = true;
	}
	else if ((urlparam = M_GetUrlProtocolArg()) != NULL || M_CheckParm("-connect"))
	{
		if (urlparam != NULL)
			strlcpy(serverhostname, urlparam, sizeof(serverhostname));
		else if (M_IsNextParm())
			strlcpy(serverhostname, M_GetNextParm(), sizeof(serverhostname));
		else
			serverhostname[0] = 0; // assuming server in the LAN, use broadcast to detect it

		// server address only in ip
		if (serverhostname[0])
		{
			COM_BufAddText("connect \"");
			COM_BufAddText(serverhostname);
			COM_BufAddText("\"\n");

			// probably modem
			hardware_MAXPACKETLENGTH = INETPACKETLENGTH;
		}
		else
		{
			// so we're on a LAN
			COM_BufAddText("connect any\n");

			net_bandwidth = 800000;
			hardware_MAXPACKETLENGTH = MAXPACKETLENGTH;
		}
	}

	I_NetOpenSocket = ENET6_NetOpenSocket;
	I_Ban = ENET6_Ban;
	I_ClearBans = ENET6_ClearBans;
	I_GetNodeAddress = ENET6_GetNodeAddress;
	I_GetBanAddress = ENET6_GetBanAddress;
	I_SetBanAddress = ENET6_SetBanAddress;
	bannednode = ENET6_bannednode;
	I_NetIsNodeIPv6 = ENET6_NetIsNodeIPv6;

	return ret;

}
#endif
