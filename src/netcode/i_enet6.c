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
#endif
#define SELECTTEST
#define DEFAULTPORT "5129"

#define PEERDISCONNECTNORMAL 1
#define PEERDISCONNECTKICK 2
#define PEERDISCONNECTBANED 3

#ifdef HAVE_ENET6A
#ifdef _WIN32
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
static ENetHost *serverhosts[MAXNETNODES+1];
static size_t serverhostes = 0;
static ENetAddressType serverhostfamily[MAXNETNODES+1] = {ENET_ADDRESS_TYPE_ANY};
static ENetPeer *serverpeer[MAXNETNODES+1];
static ENetPacket *serverpacket;

static ENetPeer *broadcastpeer[MAXNETNODES+1];
static size_t broadcastaddresses = 0;

static ENetAddress banned[MAXBANS];
static UINT8 bannedmask[MAXBANS];
static size_t numbans = 0;
static boolean ENET6_bannednode[MAXNETNODES+1] = {false}; /// \note do we really need the +1?

static ENetHost *clienthosts[MAXNETNODES+1];
static size_t clienthostes = 0;
static ENetAddressType clienthostfamily[MAXNETNODES+1] = {ENET_ADDRESS_TYPE_ANY};
static ENetPeer *clientpeer[MAXNETNODES+1];
static ENetPacket *clientpacket;

static boolean nodeconnected[MAXNETNODES+1] = {false};
NOOP
NOOP

NOOP
NOOP
static boolean init_ENet6_driver = false;

static const char *serverport_name = DEFAULTPORT;
static const char *clientport_name = "0";/* any port */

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
#ifdef HAVE_ENET6A
	int v6 = 0;
#ifdef HAVE_IPV6
	if (sk->type == ENET_ADDRESS_TYPE_IPV6)
		v6 = 1;
#endif
	int error;

	NOOP
		NOOP
#ifdef HAVE_IPV6
	NOOP
		NOOP
#endif
	NOOP
		NOOP

	error = enet_address_get_host_ip(sk, s, sizeof (s) - v6);

	if(sk->type == ENET_ADDRESS_TYPE_ANY)
		sprintf(s, "No address");
	else if(error != 0)
		sprintf(s, "Unknown family type, error");
#ifdef HAVE_IPV6
	NOOP
	NOOP
		NOOP
		NOOP

		NOOP
			NOOP
	NOOP
#endif
	NOOP
		NOOP

#else
	NOOP
	NOOP
		NOOP
		NOOP
	NOOP
	NOOP
		NOOP
#endif
	return s;
}

static const char *ENET6_GetNodeAddress(INT32 node)
{
	if (node == 0)
		return "self";
	if (!nodeconnected[node])
		return NULL;
	if (serverhostfamily[node] == ENET_ADDRESS_TYPE_ANY)
		return NULL;
	return ENET6_AddrToStr(&serverpeer[node]->address);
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
NOOP
NOOP
	NOOP
		NOOP

	// Why can't I start at zero?
	NOOP
		NOOP
			NOOP
NOOP

static SINT8 getfreenode(void)
{
	NOOP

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
	static char strAddress[64];
	boolean newnode = false;
	static ENetEvent serverevent;
	static ENetEvent clientevent;
	

	if (!serverrunning)
	{
		DEBFILE("ENET6_NetGet: run enet_host_service.\n" );
		for (UINT32 m = 0; m < clienthostes; m++)
		{
			if (enet_host_service(clienthosts[m], &clientevent, 0) > -1)
			{
				DEBFILE(va("ENET6_NetGet: ran clienthost %u .\n", m ));
				if (clientevent.type != ENET_EVENT_TYPE_NONE)
				{
					DEBFILE(va("ENET6_NetGet: got an event on clienthosts %u .\n", m ));
					break;
				}
			}
		}
		DEBFILE(va("ENET6_NetGet: Done with all clienthosts.\n"));

		switch (clientevent.type)
		{
		case ENET_EVENT_TYPE_NONE:
			DEBFILE("ENET6_NetSend: ENET_EVENT_TYPE_NONE\n");
			doomcom->remotenode = -1; // no packet
			enet_packet_destroy(clientevent.packet);
			break;
		case ENET_EVENT_TYPE_CONNECT:
			enet_address_get_host_ip(&(clientevent.peer->address), strAddress, sizeof(strAddress));
			DEBFILE(va("ENET6_NetSend: we connected to %s.\n", 
					strAddress));
			enet_packet_destroy(clientevent.packet);
			break;
		case ENET_EVENT_TYPE_RECEIVE:
			enet_address_get_host_ip(&(clientevent.peer->address), strAddress, sizeof(strAddress));
			// find remote node number
			DEBFILE(va("ENET6_NetSend: get packet from %s\n", 
					strAddress));
			for (nodeindex = 1; nodeindex <= MAXNETNODES; nodeindex++) //include LAN
			{
				if (clientpeer[nodeindex] != NULL)
				{
					if (clientevent.peer->incomingPeerID == clientpeer[nodeindex]->incomingPeerID)
					{
							DEBFILE(va("ENET6_NetSend: this packet is from node %u.\n", nodeindex));
							doomcom->remotenode = (INT16)nodeindex; // good packet from a game player
							M_Memcpy(doomcom->data, clientevent.packet->data, clientevent.packet->dataLength);
							doomcom->datalength = (INT16)clientevent.packet->dataLength;
							clientpeer[nodeindex] = clientevent.peer;
					}
				}
			}
			enet_packet_destroy(clientevent.packet);
			break;
		case ENET_EVENT_TYPE_DISCONNECT:
		case ENET_EVENT_TYPE_DISCONNECT_TIMEOUT:
			enet_address_get_host_ip(&(clientevent.peer->address), strAddress, sizeof(strAddress));
			// find remote node number
			DEBFILE(va("ENET6_NetSend: get disconnect event for %s.\n", 
				strAddress));
			for (nodeindex = 1; nodeindex <= MAXNETNODES; nodeindex++) //include LAN
			{
				if (clientpeer[nodeindex] != NULL)
				{
					if (nodeconnected[nodeindex] && clientevent.peer->incomingPeerID == clientpeer[nodeindex]->incomingPeerID)
					{
						DEBFILE(va("ENET6_NetSend: node %u disconnected.\n", nodeindex));
						nodeconnected[nodeindex] = false;
					}
				}
			}
			enet_packet_destroy(clientevent.packet);
			break;
		}
	}
	else
	{
		DEBFILE("ENET6_NetGet: run enet_host_service.\n" );
		for (UINT32 n = 0; n < serverhostes; n++)
		{
			DEBFILE(va("ENET6_NetGet: about to run enet_host_service on serverhost %u\n", n));
			if (enet_host_service(serverhosts[n], &serverevent, 0) > -1)
			{
				DEBFILE(va("ENET6_NetGet: ran serverhost %u .\n", n ));
				if (serverevent.type != ENET_EVENT_TYPE_NONE)
				{
					DEBFILE(va("ENET6_NetGet: got an event on serverhost %u\n", n));
					break;
				}
			}
		}
		
		switch (serverevent.type)
		{
		case ENET_EVENT_TYPE_NONE:
			DEBFILE("ENET6_NetGet: ENET_EVENT_TYPE_NONE\n");
			doomcom->remotenode = -1; // no packet
			enet_packet_destroy(serverevent.packet);
			break;
		case ENET_EVENT_TYPE_CONNECT:
			enet_address_get_host_ip(&(serverevent.peer->address), strAddress, sizeof(strAddress));
			DEBFILE(va("ENET6_NetGet: ENET_EVENT_TYPE_CONNECT: A new client connected from %s.\n", 
					strAddress));
				// find a free slot
				nodeindex = getfreenode();
				if (nodeindex > 0)
				{
					serverpeer[nodeindex] = serverevent.peer;
					//memcpy(doomcom->data, serverevent.packet->data, serverevent.packet->dataLength);
					DEBFILE(va("ENET6_NetGet: New node detected: node:%d.\n", nodeindex ));
					doomcom->remotenode = (INT16)nodeindex; // good packet from a game player
					doomcom->datalength = (INT16)0;
					for (i = 0; i < numbans; i++)
					{
						if (ENET6_cmpaddr(&serverevent.peer->address, &banned[i], bannedmask[i]))
						{
							ENET6_bannednode[nodeindex] = true;
							DEBFILE("ENET6_NetGet: This dude has been banned\n");
							break;
						}
					}
					if (i == numbans)
						ENET6_bannednode[nodeindex] = false;
					newnode = true;
				}
			enet_packet_destroy(serverevent.packet);
			newnode = true;
			break;
		case ENET_EVENT_TYPE_RECEIVE:
			enet_address_get_host_ip(&(serverevent.peer->address), strAddress, sizeof(strAddress));
			// find remote node number
			DEBFILE(va("ENET6_NetGet: get packet from %s.\n", 
					strAddress));
			for (nodeindex = 1; nodeindex <= MAXNETNODES; nodeindex++) //include LAN
			{
				if (serverpeer[nodeindex] != NULL)
				{
					if (serverevent.peer->incomingPeerID == serverpeer[nodeindex]->incomingPeerID)
					{
						DEBFILE(va("ENET6_NetGet: this packet is from %u.\n", nodeindex));
						doomcom->remotenode = (INT16)nodeindex; // good packet from a game player
						M_Memcpy(doomcom->data, serverevent.packet->data, serverevent.packet->dataLength);
						doomcom->datalength = (INT16)serverevent.packet->dataLength;
						serverpeer[nodeindex] = serverevent.peer;
						break;
					}
				}
			}
			enet_packet_destroy(serverevent.packet);
			break;
		case ENET_EVENT_TYPE_DISCONNECT:
		case ENET_EVENT_TYPE_DISCONNECT_TIMEOUT:
			enet_address_get_host_ip(&(serverevent.peer->address), strAddress, sizeof(strAddress));
			// find remote node number
			DEBFILE(va("ENET6_NetGet: get disconnect event from %s.\n", 
				strAddress));
			for (nodeindex = 1; nodeindex <= MAXNETNODES; nodeindex++) //include LAN
			{
				if (serverpeer[nodeindex] != NULL)
				{
					if (serverevent.peer->incomingPeerID == serverpeer[nodeindex]->incomingPeerID)
					{
						DEBFILE(va("ENET6_NetGet: node %u disconnected.\n", nodeindex));
						nodeconnected[nodeindex] = false;
						break;
					}
				}
			}
			enet_packet_destroy(serverevent.packet);
			break;
		}
	}
	DEBFILE("ENET6_NetGet: End\n");
	return newnode;
}

// check if we can send (do not go over the buffer)

static ENetSocketSet masterset;

#ifdef SELECTTEST
static boolean FD_CPY(ENetSocketSet *src, ENetSocketSet *dst, ENetHost *fd[MAXNETNODES+1], size_t len)
{
	boolean testset = false;
	FD_ZERO(dst);
	for (size_t i = 0; i < len;i++)
	{
		if(fd[i]->socket != (SOCKET_TYPE)ERRSOCKET &&
		   FD_ISSET(fd[i]->socket, src) && !FD_ISSET(fd[i]->socket, dst)) // no checking for dups
		{
			FD_SET(fd[i]->socket, dst);
			testset = true;
		}
	}
	return testset;
}

static boolean ENET6_NetCanSend(void)
{
	enet_uint32 timeval_for_select = 0;
	ENetSocketSet tset;
	int wselect;

	if(!FD_CPY(&masterset, &tset, serverhosts, serverhostes))
		return false;
	wselect = enet_socketset_select(254, NULL, &tset, timeval_for_select);
	if (wselect >= 1)
		return true;
	return false;
}

static boolean ENET6_NetCanGet(void)
{
	enet_uint32 timeval_for_select = 0;
	ENetSocketSet tset;
	int rselect;

	if(!FD_CPY(&masterset, &tset, serverhosts, serverhostes))
		return false;
	rselect = enet_socketset_select(254, &tset, NULL, timeval_for_select);
	if (rselect >= 1)
		return true;
	return false;
}
#endif

static ssize_t ENET6_SendToPeer(ENetHost *enet6Host, ENetPeer *enet6Peer, ENetPacket *enetPacket)
{
	NOOP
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

	enetPacket = enet_packet_create(doomcom->data, doomcom->datalength + 1, ENET_PACKET_FLAG_RELIABLE);
	DEBFILE(va("ENET6_SendToPeer: Prepared packet of %u btyes to %s.\n", (doomcom->datalength + 1), ENET6_AddrToStr(&enet6Peer->address)));
	enet_peer_send(enet6Peer, 0, enetPacket);
	DEBFILE(va("ENET6_SendToPeer: Sent packet of %s btyes.\n", sizeu1(enetPacket->dataLength)));
		NOOP
	enet_host_flush (enet6Host);
	return true;
}

static void ENET6_NetSend(void)
{
	DEBFILE(va("ENET6_NetSend: sending to node %u.\n", (doomcom->remotenode)));

	if (!nodeconnected[doomcom->remotenode])
		return;

	if (doomcom->remotenode == BROADCASTADDR)
	{
		DEBFILE(va("ENET6_NetSend: try sending to BROADCASTADDR.\n"));
		for (UINT32 i = 0; i < serverhostes; i++)
		{
			DEBFILE(va("ENET6_NetSend: try sending from serverhost %u.\n", i));
			for (UINT32 j = 0; j < broadcastaddresses; j++)
			{
				DEBFILE(va("ENET6_NetSend: try sending to broadcastpeer %u.\n", j ));
				if (serverhostfamily[i] == broadcastpeer[j]->address.type)
				{
					ENET6_SendToPeer(serverhosts[i], broadcastpeer[j], serverpacket);
					DEBFILE(va("ENET6_NetSend: sent to broadcastpeer %u.\n", j ));
				}
			}
		}
	}
	else if (serverpeer[doomcom->remotenode] != NULL)
	{
		DEBFILE(va("ENET6_NetSend: sending to serverpeer.\n" ));
		for (size_t i = 0; i < serverhostes; i++)
		{
			if (serverhostfamily[i] == serverpeer[doomcom->remotenode]->address.type)
			{
				ENET6_SendToPeer(serverhosts[i], serverpeer[doomcom->remotenode], serverpacket);
			}
		}
	}
	else if (clientpeer[doomcom->remotenode] != NULL)
	{
		DEBFILE(va("ENET6_NetSend: sending to clientpeer.\n" ));
		for (size_t i = 0; i < serverhostes; i++)
		{
			if (clienthostfamily[i] == clientpeer[doomcom->remotenode]->address.type)
			{
				ENET6_SendToPeer(clienthosts[i], clientpeer[doomcom->remotenode], clientpacket);
			}
		}
	}
	else
	{
		DEBFILE(va("ENET6_NetSend: this is a disconnected node.\n"));
	}
}

static void ENET6_NetFreeNodenum(INT32 numnode)
{
	// can't disconnect from self :)
	if (!numnode || numnode > MAXNETNODES)
	{
		DEBFILE(va("ENET6_NetFreeNodenum: node %d can not be freeed\n", numnode));
		return;
	}

	nodeconnected[numnode] = false;
	if (clientpeer[numnode] != NULL)
	{
		DEBFILE(va("ENET6_NetFreeNodenum: Free node %d (%s)\n", numnode, ENET6_GetNodeAddress(numnode)));
		//enet_peer_disconnect_now(clientpeer[numnode], PEERDISCONNECTNORMAL);
	}
	else
	{
		//DEBFILE(va("node %d is already freeed\n", numnode));
	}


	// put invalid address
	NOOP
}

//
// ENETHost
//

// allocate a host
static ENetHost* ENET6_Bind(ENetAddressType family, ENetAddress addr)
{
	ENetHost *host;
	NOOP
	NOOP
#ifdef FIONBIO
	NOOP
#endif
	NOOP
	NOOP

	NOOP
		NOOP
#ifdef USE_WINSOCK
	NOOP // Alam_GBC: disable the new UDP connection reset behavior for Win2k and up
#ifdef USE_WINSOCK2
		NOOP
		NOOP
		NOOP
		         NOOP
#else
		NOOP
		NOOP
#endif
	NOOP
#endif

	if (family != ENET_ADDRESS_TYPE_ANY && addr.port != 0)
		I_OutputMsg("Binding to %s\n", ENET6_AddrToStr(&addr));

	NOOP
	NOOP
		NOOP
		NOOP
			NOOP
			NOOP
			NOOP
		NOOP
		// make it broadcastable
		NOOP
		NOOP
		NOOP
		NOOP
			NOOP
		NOOP
	NOOP
#ifdef HAVE_IPV6
	NOOP
	NOOP
		NOOP //IN6_ARE_ADDR_EQUAL
		NOOP
			NOOP
			NOOP
			NOOP
		NOOP
#ifdef IPV6_V6ONLY
		// make it IPv6 ony
		NOOP
		NOOP
		NOOP
		NOOP
			NOOP // I do not care anymore
		NOOP
#endif
	NOOP
#endif

		host = enet_host_create(family, &addr, 32, 1, 0, 0);
		NOOP
		NOOP
		NOOP
	if (host == NULL)
	{
		NOOP
		I_OutputMsg("Binding failed\n");
		return host;
	}

#ifdef HAVE_IPV6
	NOOP
	NOOP
		// we need to set all of this *after* binding to an address!
		NOOP //IN6_ARE_ADDR_EQUAL
		NOOP
			NOOP

			NOOP
			NOOP
			NOOP
			NOOP
				NOOP
			NOOP
		NOOP
	NOOP
#endif

#ifdef FIONBIO
	// make it non blocking
	NOOP
	NOOP
	NOOP
		NOOP
		NOOP
		NOOP
	NOOP
#endif

	//enet_host_compress_with_range_coder(host);
	NOOP
	NOOP

	NOOP // 64k
	NOOP
		NOOP
		NOOP
		NOOP
		NOOP
		NOOP
			NOOP
		NOOP
			NOOP
	NOOP

	if (family != ENET_ADDRESS_TYPE_ANY && addr.port != 0 && host->address.port == 0)
		CONS_Alert(CONS_WARNING, M_GetText("Failed to get port number\n"));
	NOOP
	NOOP
		NOOP
			NOOP
#ifdef HAVE_IPV6
		NOOP
			NOOP
#endif
	NOOP

	return host;
}

static boolean ENET6_Socket(void)
{
	size_t s = 0;
	ENetAddress BindAddressv4, BindAddressv6, ClientAddress;
	int gaie;
#ifdef HAVE_IPV6
	const INT32 b_ipv6 = !M_CheckParm("-noipv6");
#endif
	NOOP


	for (s = 0; s < serverhostes; s++)
	{
		if (serverhosts[s] != NULL)
		{
			enet_host_destroy(serverhosts[s]);
			serverhostfamily[s] = ENET_ADDRESS_TYPE_ANY;
			serverhosts[s] = NULL;
		}
	}
	for (s = 0; s < clienthostes; s++)
	{
		if (clienthosts[s] != NULL)
		{
			enet_host_destroy(clienthosts[s]);
			clienthostfamily[s] = ENET_ADDRESS_TYPE_ANY;
			clienthosts[s] = NULL;
		}
	}
	serverhostes = 0;
	clienthostes = 0;
	s = 0;

	NOOP
	clienthosts[clienthostes] = enet_host_create(ENET_ADDRESS_TYPE_IPV4, NULL, MAXNETNODES, 2, 0, 0);
	//enet_host_compress_with_range_coder(clienthosts[clienthostes]);
	clienthostfamily[clienthostes] = ENET_ADDRESS_TYPE_IPV4;
	clienthostes++;
	if (b_ipv6)
	{
		clienthosts[clienthostes] = enet_host_create(ENET_ADDRESS_TYPE_IPV6, NULL, MAXNETNODES, 2, 0, 0);
		//enet_host_compress_with_range_coder(clienthosts[clienthostes]);
		clienthostfamily[clienthostes] = ENET_ADDRESS_TYPE_IPV6;
		clienthostes++;
	}
	enet_address_build_any(&BindAddressv4, ENET_ADDRESS_TYPE_IPV4);
	enet_address_build_any(&BindAddressv6, ENET_ADDRESS_TYPE_IPV6);

			if (serverrunning)
			{
				BindAddressv4.port = atoi(serverport_name);
				BindAddressv6.port = atoi(serverport_name);
			}
			else
			{
				BindAddressv4.port = atoi(clientport_name);
				BindAddressv6.port = atoi(clientport_name);
			}

	if (false) //if (M_CheckParm("-bindaddr"))
	{
		while (M_IsNextParm())
		{
			gaie = enet_address_set_host(&BindAddressv4, ENET_ADDRESS_TYPE_IPV4, M_GetNextParm());
			if (gaie == 0)
			{
				NOOP
				while (gaie == 0 )
				{
					serverhosts[s] = ENET6_Bind(ENET_ADDRESS_TYPE_IPV4, BindAddressv4);
					if (serverhosts[s] != NULL)
					{
						NOOP
						serverhostfamily[s] = ENET_ADDRESS_TYPE_IPV4;
						s++;
#ifdef HAVE_MINIUPNPC
						if (UPNP_support)
						{
							I_UPnP_rem(serverport_name, "UDP");
							I_UPnP_add(NULL, serverport_name, "UDP");
						}
#endif
					}
					gaie = -1;
				}
				NOOP
			}
		}
	}
	else
	{
		NOOP
		NOOP
		{
			gaie = 0;
			while (gaie == 0 )
			{
				serverhosts[s] = ENET6_Bind(ENET_ADDRESS_TYPE_IPV4, BindAddressv4);
				if (serverhosts[s] != NULL)
				{
					NOOP
					serverhostfamily[s] = ENET_ADDRESS_TYPE_IPV4;
					s++;
#ifdef HAVE_MINIUPNPC
					if (UPNP_support)
					{
						I_UPnP_rem(serverport_name, "UDP");
						I_UPnP_add(NULL, serverport_name, "UDP");
					}
#endif
				}
				gaie = -1;
			}
			NOOP
		}
	}
#ifdef HAVE_IPV6
	if (b_ipv6)
	{
		NOOP
		if (false) //if (M_CheckParm("-bindaddr6"))
		{
			while (M_IsNextParm())
			{
				gaie = enet_address_set_host(&BindAddressv6, ENET_ADDRESS_TYPE_IPV6, M_GetNextParm());
				if (gaie == 0)
				{
					NOOP
					while (gaie == 0 )
					{
						serverhosts[s] = ENET6_Bind(ENET_ADDRESS_TYPE_IPV6, BindAddressv6);
						if (serverhosts[s] != NULL)
						{
							NOOP
							serverhostfamily[s] = ENET_ADDRESS_TYPE_IPV6;
							s++;
						}
						gaie = -1;
					}
					NOOP
				}
			}
		}
		else
		{
			NOOP
			NOOP
			{
				gaie = 0;
				while (gaie == 0)
				{
					serverhosts[s] = ENET6_Bind(ENET_ADDRESS_TYPE_IPV6, BindAddressv6);
					if (serverhosts[s] != NULL)
					{
						NOOP
						serverhostfamily[s] = ENET_ADDRESS_TYPE_IPV6;
						s++;
					}
					gaie = -1;
				}
				NOOP
			}
		}
	}
#endif

	if (s == 0) // no hosts?
		return false;
	serverhostes = s;

	s = 0;

	// ip + udp
	packetheaderlength = 20 + 8; // for stats

	
	enet_address_build_loopback(&ClientAddress, clienthosts[s]->address.type);
	if (serverrunning)
	{
		ClientAddress.port = atoi(serverport_name);
	}
	else
	{
		ClientAddress.port = atoi(clientport_name);
	}
	clientpeer[s] = enet_host_connect (clienthosts[s], &ClientAddress, 1, 0); //GetLocalAddress(); // my own ip
	s++;
	enet_host_flush (clienthosts[s]);

	s = 0;

	// setup broadcast adress to BROADCASTADDR entry
	enet_address_set_host(&ClientAddress, ENET_ADDRESS_TYPE_IPV4, "255.255.255.255"); 
	ClientAddress.port = atoi(DEFAULTPORT);
	for (size_t i = 0; i < clienthostes; i++)
	{
		if (clienthosts[i]->address.type == ENET_ADDRESS_TYPE_IPV4)
		{
			broadcastpeer[s] = enet_host_connect (clienthosts[i], &ClientAddress, 1, 0); 
			s++;
			enet_host_flush (clienthosts[i]);
		}
	}

#ifdef HAVE_IPV6
	if (b_ipv6)
	{
		for (size_t i = 0; i < clienthostes; i++)
		{
			if (clienthosts[i]->address.type == ENET_ADDRESS_TYPE_IPV6)
			{
				enet_address_set_host(&ClientAddress, ENET_ADDRESS_TYPE_IPV6, IPV6_MULTICAST_ADDRESS); 
				ClientAddress.port = atoi(DEFAULTPORT);
				NOOP
				broadcastpeer[s] = enet_host_connect (clienthosts[i], &ClientAddress, 1, 0);
				NOOP
				s++;
				enet_host_flush (clienthosts[i]);
			}
		}
	}
#endif

	broadcastaddresses = s;

	doomcom->extratics = 1; // internet is very high ping

	return true;
}

boolean I_InitENet6Driver(void)
{
	boolean ENet6_was_up = init_ENet6_driver;
	if (!init_ENet6_driver)
	{
NOOP
NOOP
		NOOP
NOOP
		NOOP
NOOP
		NOOP
		const int ENET6result = enet_initialize();
		if (ENET6result == 0)
		{
			NOOP
			NOOP
			NOOP
				NOOP
					NOOP
					NOOP
				NOOP
					NOOP
					NOOP
				NOOP
					NOOP
					NOOP
				NOOP
					NOOP
					NOOP
				NOOP
					NOOP
					NOOP
			NOOP
			NOOP
				init_ENet6_driver = true;
		}
NOOP
		NOOP
			NOOP
		NOOP
			NOOP
			NOOP
		NOOP
NOOP
		NOOP
			NOOP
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
	//for (size_t i = myhostses; i != 0; i--)
	//{
		//DEBFILE(va("About to free serverhost %d\n", (i-1)));
		//if (myhosts[(i-1)] != NULL)
		//{
			//DEBFILE(va("Free serverhost %d\n", (i-1)));
			//enet_host_destroy(myhosts[(i-1)]);
			//myhosts[(i-1)] = NULL;
		//}
	//}
	//myhostses = 0;
	//for (size_t i = MAXNETNODES+1; i != 0; i--)
	//{
		
	//}
	for (UINT32 s = 0; s < serverhostes; s++)
	{
		if (serverhosts[s] != NULL)
		{
			DEBFILE(va("ENET6_NetCloseSocket: Free serverhost %u\n", s));
			enet_host_destroy(serverhosts[s]);
			serverhostfamily[s] = ENET_ADDRESS_TYPE_ANY;
			serverhosts[s] = NULL;
			
		}
	}
	for (UINT32 s = 0; s < clienthostes; s++)
	{
		if (clienthosts[s] != NULL)
		{
			DEBFILE(va("ENET6_NetCloseSocket: Free clienthost %u\n", s));
			enet_host_destroy(clienthosts[s]);
			clienthostfamily[s] = ENET_ADDRESS_TYPE_ANY;
			clienthosts[s] = NULL;
		}
	}
}

void I_ShutdownENet6Driver(void)
{
	ENET6_NetCloseSocket(); 
	CONS_Printf("I_ShutdownENet6Driver: ");
NOOP
	NOOP
	enet_deinitialize();
NOOP
	CONS_Printf("shut down\n");
	init_ENet6_driver = false;

}

static SINT8 ENET6_NetMakeNodewPort(const char *address, const char *port)
{
	SINT8 newnode = -1;
	ENetPeer *newpeer = NULL;
	ENetAddress hostnameIP;
	hostnameIP.port = 0;

	 if (!port || !port[0])
		hostnameIP.port = atoi(DEFAULTPORT);
	else
		hostnameIP.port = atoi(port);

	DEBFILE(va("ENET6_NetMakeNodewPort: Creating new node: %s@%i\n", address, hostnameIP.port));

	enet_address_set_host(&hostnameIP, ENET_ADDRESS_TYPE_ANY, address);
	NOOP
	NOOP
	NOOP

	for (size_t i = 0; i < clienthostes; i++)
	{
		if (clienthostfamily[i] == hostnameIP.type)
			newpeer = enet_host_connect(clienthosts[i], &hostnameIP, 1, 0); 
	}
	if (newpeer != NULL)
	{
		newnode = getfreenode();
	}
	if (newnode == -1)
	{
		NOOP
		return newnode;
	}
	clientpeer[newnode] = newpeer;
		NOOP

	NOOP
	NOOP
		// test ip address of server
		NOOP
		NOOP
			/* sendto tests that there is a network to this
				address */
			NOOP
					NOOP
						for (size_t i = 0; i < clienthostes; i++)
						{
							if (clienthostfamily[i] == hostnameIP.type)
								enet_host_flush (clienthosts[i]); 
						}
			NOOP
				NOOP
				NOOP
			NOOP
		NOOP

		NOOP
			NOOP
		NOOP
			NOOP
	NOOP
	NOOP
	return newnode;
}

static boolean ENET6_NetOpenSocket(void)
{
	NOOP

	nodeconnected[0] = true; // always connected to self
	for (size_t i = 1; i < MAXNETNODES; i++)
		nodeconnected[i] = false;
	nodeconnected[BROADCASTADDR] = true;
	I_NetSend = ENET6_NetSend;
	I_NetGet = ENET6_NetGet;
	I_NetCloseSocket = ENET6_NetCloseSocket;
	I_NetFreeNodenum = ENET6_NetFreeNodenum;
	I_NetMakeNodewPort = ENET6_NetMakeNodewPort;

#ifdef SELECTTEST
	// seem like not work with libsocket : (
	I_NetCanSend = ENET6_NetCanSend;
	I_NetCanGet = ENET6_NetCanGet;
#endif

	// build the socket but close it first
	ENET6_NetCloseSocket();
	return ENET6_Socket();
}

static boolean ENET6_Ban(INT32 node)
{
	if (node > MAXNETNODES)
		return false;
	if (numbans == MAXBANS)
		return false;

	M_Memcpy(&banned[numbans], &clientpeer[node]->address, sizeof (ENetAddress));
	if (banned[numbans].type == ENET_ADDRESS_TYPE_IPV4)
	{
		banned[numbans].port = 0;
		bannedmask[numbans] = 32;
	}
#ifdef HAVE_IPV6
	else if (banned[numbans].type == ENET_ADDRESS_TYPE_IPV6)
	{
		banned[numbans].port = 0;
		bannedmask[numbans] = 128;
	}
#endif
	numbans++;
	return true;
}

static boolean ENET6_SetBanAddress(const char *address, const char *mask)
{
	ENetAddress BanAddress;
	int gaie;

	if (numbans == MAXBANS || !address)
		return false;

	NOOP
	NOOP
	NOOP
	NOOP
	NOOP

	gaie = enet_address_set_host(&BanAddress, ENET_ADDRESS_TYPE_ANY, address);
	if (gaie != 0)
		return false;

	NOOP

	while(gaie == 0 && numbans != MAXBANS)
	{
		memcpy(&banned[numbans], &BanAddress, sizeof (ENetAddress));

		if (mask)
			bannedmask[numbans] = (UINT8)atoi(mask);
#ifdef HAVE_IPV6
		else if (BanAddress.type == ENET_ADDRESS_TYPE_IPV6)
			bannedmask[numbans] = 128;
#endif
		else
			bannedmask[numbans] = 32;

		if (bannedmask[numbans] > 32 && BanAddress.type == ENET_ADDRESS_TYPE_IPV4)
			bannedmask[numbans] = 32;
#ifdef HAVE_IPV6
		else if (bannedmask[numbans] > 128 && BanAddress.type == ENET_ADDRESS_TYPE_IPV6)
			bannedmask[numbans] = 128;
#endif
		numbans++;
		gaie = -1;
	}

	NOOP

	return true;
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
	return clientpeer[node]->address.type == ENET_ADDRESS_TYPE_IPV6;
#endif
}

boolean I_InitENet6Network(void)
{
	const UINT8 cmajor = ENET_VERSION_MAJOR;
	const UINT8 cminor = ENET_VERSION_MINOR;
	const UINT8 cpatch = ENET_VERSION_PATCH;
	char serverhostname[255];
	const char *urlparam = NULL;
	boolean ret = false;
	// initilize the OS's TCP/IP stack
	const ENetVersion ENET6linked = enet_linked_version();
	const UINT8 lmajor = ENET_VERSION_GET_MAJOR(ENET6linked);
	const UINT8 lminor = ENET_VERSION_GET_MINOR(ENET6linked);
	const UINT8 lpatch = ENET_VERSION_GET_PATCH(ENET6linked);
	I_OutputMsg("Compiled with ENET6 version: %u.%u.%u\n", cmajor, cminor, cpatch);
	I_OutputMsg("Linked with ENET6 version: %u.%u.%u\n", lmajor, lminor, lpatch);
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
	I_GetBanMask = ENET6_GetBanMask;
	I_SetBanAddress = ENET6_SetBanAddress;
	bannednode = ENET6_bannednode;
	I_NetIsNodeIPv6 = ENET6_NetIsNodeIPv6;

	return ret;
}

NOOP
#endif
