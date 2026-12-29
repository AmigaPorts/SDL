#ifndef SDLNET_WOS_H_
#define SDLNET_WOS_H_

#define WOSNET_CLIENT   0
#define WOSNET_SERVER   1
#define WOSNET_UDP      2

#define WOSNET_EOF      1
#define WOSNET_FAILED   2

#define WOSNET_NO_SOCKET    1
#define WOSNET_NO_CONNECT   2
#define WOSNET_NO_BIND      3
#define WOSNET_NO_LISTEN    4
#define WOSNET_NO_ADDRESS   5

#define WOSNET_QUEUE    4
#define WOSNET_TCPBUF   32768
#define WOSNET_UDPBUF   131072
#define WOSNET_UDPMAX   65535

#define WOSNET_KEEP     0
#define WOSNET_AT_ONCE  1
#define WOSNET_HOLD     2
#define WOSNET_LARGE    2920
#define WOSNET_BURST    16384

typedef struct WOSNET_Peer
{
    LONG fd;
    ULONG host;
    ULONG port;
} WOSNET_Peer;

typedef struct WOSNET_Packet
{
    ULONG len;
    ULONG host;
    ULONG port;
} WOSNET_Packet;

#define WOSNET_UDPROOM  (WOSNET_UDPMAX + 1 + (LONG)sizeof(WOSNET_Packet))

typedef struct WOSNET_Datagram
{
    const void *data;
    LONG len;
    ULONG host;
    ULONG port;
    LONG status;
} WOSNET_Datagram;

typedef struct WOSNET_Socket
{
    struct WOSNET_Socket *next;
    LONG fd;
    LONG type;
    LONG flags;
    LONG error;
    UBYTE *buf;
    LONG size;
    LONG rd;
    LONG wr;
    LONG full;
    LONG waiting;
    LONG hold;
    LONG burst;
    LONG queued;
    WOSNET_Peer queue[WOSNET_QUEUE];
} WOSNET_Socket;

typedef struct WOSNET_State
{
    struct Library *base;
    const char *name;
    ULONG mask;
    LONG events;
    LONG sigbit;
    LONG error;
    LONG step;
    WOSNET_Socket *first;
} WOSNET_State;

#ifndef WOSNET_REG
#define WOSNET_REG(r) __asm__(r)
#endif

#define WOSNET_CODE(name) \
    LONG name(WOSNET_State *st WOSNET_REG("a0"), APTR p1 WOSNET_REG("a1"), APTR p2 WOSNET_REG("a2"), \
              LONG n0 WOSNET_REG("d0"), LONG n1 WOSNET_REG("d1"), LONG n2 WOSNET_REG("d2"))

#endif
