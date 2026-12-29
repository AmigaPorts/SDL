#if defined(WARPUP)

#define __NO_NET_API 1

#include <exec/types.h>
#include <exec/execbase.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/bsdsocket.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <net/if.h>
#include <netdb.h>

#include "SDLnet_wos.h"

#define WOSNET_HUNK0        __attribute__((section("startup")))
#define WOSNET_DATA_EVENTS  (FD_READ | FD_CLOSE | FD_ERROR)
#define WOSNET_ALL_HOSTS    0xE0000001UL
#define WOSNET_WOULDBLOCK   35
#define WOSNET_TOO_MANY     24

typedef union WOSNET_Address
{
    struct sockaddr_in in;
    ULONG raw[4];
} WOSNET_Address;

WOSNET_HUNK0
static LONG WOSNET_AskSignal(struct Library *SocketBase, ULONG tag, ULONG mask)
{
    struct TagItem tags[2];

    tags[0].ti_Tag  = tag;
    tags[0].ti_Data = mask;
    tags[1].ti_Tag  = TAG_DONE;
    tags[1].ti_Data = 0;
    return SocketBaseTagList(tags) == 0;
}

WOSNET_HUNK0
static struct Library *WOSNET_Base(WOSNET_State *st)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *SocketBase = st->base;

    if (!SocketBase) {
        SocketBase = OpenLibrary((CONST_STRPTR)st->name, 4);
        if (SocketBase) {
            const LONG bit = AllocSignal(-1);

            st->base   = SocketBase;
            st->mask   = 0;
            st->events = 0;
            st->sigbit = bit;
            if (bit >= 0) {
                if (WOSNET_AskSignal(SocketBase, SBTM_SETVAL(SBTC_SIGIOMASK), 1UL << bit)) {
                    st->mask = 1UL << bit;
                } else if (WOSNET_AskSignal(SocketBase, SBTM_SETVAL(SBTC_SIGEVENTMASK), 1UL << bit)) {
                    st->mask   = 1UL << bit;
                    st->events = 1;
                }
            }
        }
    }
    return SocketBase;
}

WOSNET_HUNK0
static void WOSNET_Watch(WOSNET_State *st, struct Library *SocketBase, LONG fd, LONG events)
{
    LONG yes = 1;

    if (st->mask && (st->events ? setsockopt(fd, SOL_SOCKET, SO_EVENTMASK, (void *)&events, sizeof(events)) : IoctlSocket(fd, FIOASYNC, (void *)&yes)) != 0) {
        st->mask = 0;
    }
}

WOSNET_HUNK0
static void WOSNET_SetAddress(WOSNET_Address *sa, ULONG host, ULONG port)
{
    sa->raw[0] = 0;
    sa->raw[2] = 0;
    sa->raw[3] = 0;
    sa->in.sin_len         = sizeof(sa->in);
    sa->in.sin_family      = AF_INET;
    sa->in.sin_port        = (UWORD)port;
    sa->in.sin_addr.s_addr = host;
}

WOSNET_HUNK0
static LONG WOSNET_NewSocket(WOSNET_State *st, struct Library *SocketBase, LONG type)
{
    LONG fd = socket(AF_INET, type, 0);

    if (fd < 0) {
        st->error = Errno();
    } else if (fd >= FD_SETSIZE) {
        CloseSocket(fd);
        st->error = WOSNET_TOO_MANY;
        fd = -1;
    }
    if (fd < 0) {
        st->step = WOSNET_NO_SOCKET;
    }
    return fd;
}

WOSNET_HUNK0
static LONG WOSNET_GiveUp(WOSNET_State *st, struct Library *SocketBase, LONG fd, LONG step)
{
    st->error = Errno();
    st->step  = step;
    CloseSocket(fd);
    return -1;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_OpenTCP68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    WOSNET_Socket *s = (WOSNET_Socket *)p1;
    WOSNET_Address sa;
    LONG fd, yes = 1;

    (void)p2;
    if (!SocketBase) {
        return -1;
    }
    fd = WOSNET_NewSocket(st, SocketBase, SOCK_STREAM);
    if (fd < 0) {
        return -1;
    }
    WOSNET_SetAddress(&sa, (ULONG)n0, (ULONG)n1);
    if (n2) {
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (void *)&yes, sizeof(yes));
        if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
            return WOSNET_GiveUp(st, SocketBase, fd, WOSNET_NO_BIND);
        }
        if (listen(fd, 5) < 0) {
            return WOSNET_GiveUp(st, SocketBase, fd, WOSNET_NO_LISTEN);
        }
        IoctlSocket(fd, FIONBIO, (void *)&yes);
        WOSNET_Watch(st, SocketBase, fd, FD_ACCEPT);
    } else {
        if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
            return WOSNET_GiveUp(st, SocketBase, fd, WOSNET_NO_CONNECT);
        }
        WOSNET_Watch(st, SocketBase, fd, WOSNET_DATA_EVENTS);
    }
    yes = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (void *)&yes, sizeof(yes));
    s->fd = fd;
    return fd;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_OpenUDP68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    WOSNET_Socket *s = (WOSNET_Socket *)p1;
    WOSNET_Address sa;
    struct ip_mreq group;
    LONG fd, yes = 1;
    socklen_t len = sizeof(sa);

    (void)p2;
    (void)n1;
    (void)n2;
    if (!SocketBase) {
        return -1;
    }
    fd = WOSNET_NewSocket(st, SocketBase, SOCK_DGRAM);
    if (fd < 0) {
        return -1;
    }
    WOSNET_SetAddress(&sa, INADDR_ANY, (ULONG)n0);
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        return WOSNET_GiveUp(st, SocketBase, fd, WOSNET_NO_BIND);
    }
    if (getsockname(fd, (struct sockaddr *)&sa, &len) < 0) {
        return WOSNET_GiveUp(st, SocketBase, fd, WOSNET_NO_ADDRESS);
    }
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, (void *)&yes, sizeof(yes));
    group.imr_multiaddr.s_addr = htonl(WOSNET_ALL_HOSTS);
    group.imr_interface.s_addr = INADDR_ANY;
    setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, (void *)&group, sizeof(group));
    WOSNET_Watch(st, SocketBase, fd, WOSNET_DATA_EVENTS);
    s->queue[0].host = sa.in.sin_addr.s_addr;
    s->queue[0].port = sa.in.sin_port;
    s->fd = fd;
    return fd;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_Close68k)
{
    struct Library *SocketBase = st->base;
    WOSNET_Socket *s = (WOSNET_Socket *)p1;
    LONG i;

    (void)p2;
    (void)n0;
    (void)n1;
    (void)n2;
    if (SocketBase) {
        for (i = 0; i < s->queued; i++) {
            CloseSocket(s->queue[i].fd);
        }
        CloseSocket(s->fd);
    }
    return 0;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_Quit68k)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;

    (void)p1;
    (void)p2;
    (void)n0;
    (void)n1;
    (void)n2;
    if (st->base) {
        CloseLibrary(st->base);
        if (st->sigbit >= 0) {
            FreeSignal(st->sigbit);
        }
        st->base   = NULL;
        st->mask   = 0;
        st->sigbit = -1;
    }
    return 0;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_SendTCP68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    const UBYTE *data = (const UBYTE *)p1;
    LONG sent = 0;

    (void)p2;
    if (SocketBase && n2 != WOSNET_KEEP) {
        LONG at_once = n2 == WOSNET_AT_ONCE;

        setsockopt(n0, IPPROTO_TCP, TCP_NODELAY, (void *)&at_once, sizeof(at_once));
    }
    while (SocketBase && sent < n1) {
        const LONG n = send(n0, (void *)(data + sent), n1 - sent, 0);

        if (n < 0) {
            st->error = Errno();
        }
        if (n <= 0) {
            break;
        }
        sent += n;
    }
    return sent;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_SendUDP68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    WOSNET_Datagram *d = (WOSNET_Datagram *)p1;
    WOSNET_Address sa;

    (void)p2;
    (void)n2;
    while (SocketBase && n1-- > 0) {
        WOSNET_SetAddress(&sa, d->host, d->port);
        d->status = sendto(n0, (void *)d->data, d->len, 0, (struct sockaddr *)&sa, sizeof(sa));
        if (d->status < 0) {
            st->error = Errno();
        }
        d++;
    }
    return 0;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_Recv68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    LONG n;

    (void)p2;
    (void)n2;
    if (!SocketBase) {
        return -1;
    }
    n = recv(n0, p1, n1, 0);
    if (n < 0) {
        st->error = Errno();
    }
    return n;
}

WOSNET_HUNK0
static LONG WOSNET_Readable(struct Library *SocketBase, LONG fd)
{
    struct timeval tv;
    fd_set set;

    FD_ZERO(&set);
    FD_SET(fd, &set);
    tv.tv_sec  = 0;
    tv.tv_usec = 0;
    return WaitSelect(fd + 1, &set, NULL, NULL, &tv, NULL) > 0;
}

WOSNET_HUNK0
static LONG WOSNET_HasRoom(const WOSNET_Socket *s)
{
    switch (s->type) {
    case WOSNET_SERVER:
        return s->queued < WOSNET_QUEUE;
    case WOSNET_UDP:
        return !s->flags && s->size - s->wr >= WOSNET_UDPROOM;
    default:
        return !s->flags && s->size > s->wr;
    }
}

WOSNET_HUNK0
static void WOSNET_FetchPackets(struct Library *SocketBase, WOSNET_Socket *s)
{
    do {
        WOSNET_Packet *packet = (WOSNET_Packet *)(s->buf + s->wr);
        WOSNET_Address sa;
        socklen_t len = sizeof(sa);
        const LONG n = recvfrom(s->fd, (void *)(packet + 1), WOSNET_UDPMAX, 0, (struct sockaddr *)&sa, &len);

        if (n < 0) {
            s->error = Errno();
            s->flags = WOSNET_FAILED;
            return;
        }
        packet->len  = n;
        packet->host = sa.in.sin_addr.s_addr;
        packet->port = sa.in.sin_port;
        s->wr += sizeof(*packet) + ((n + 3) & ~3);
        if (!WOSNET_HasRoom(s)) {
            s->full = 1;
            return;
        }
    } while (WOSNET_Readable(SocketBase, s->fd));
}

WOSNET_HUNK0
static void WOSNET_FetchStream(struct Library *SocketBase, WOSNET_Socket *s)
{
    do {
        const LONG n = recv(s->fd, (void *)(s->buf + s->wr), s->size - s->wr, 0);

        if (n == 0) {
            s->flags = WOSNET_EOF;
            return;
        }
        if (n < 0) {
            const LONG error = Errno();

            if (error != WOSNET_WOULDBLOCK) {
                s->error = error;
                s->flags = WOSNET_FAILED;
            }
            return;
        }
        s->wr += n;
        if (s->wr == s->size) {
            s->full = 1;
            return;
        }
    } while (WOSNET_Readable(SocketBase, s->fd));
}

WOSNET_HUNK0
static void WOSNET_FetchClients(WOSNET_State *st, struct Library *SocketBase, WOSNET_Socket *s)
{
    while (s->queued < WOSNET_QUEUE) {
        WOSNET_Address sa;
        socklen_t len = sizeof(sa);
        LONG no = 0, yes = 1;
        const LONG fd = accept(s->fd, (struct sockaddr *)&sa, &len);

        if (fd < 0) {
            return;
        }
        if (fd >= FD_SETSIZE) {
            CloseSocket(fd);
            continue;
        }
        IoctlSocket(fd, FIONBIO, (void *)&no);
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (void *)&yes, sizeof(yes));
        WOSNET_Watch(st, SocketBase, fd, WOSNET_DATA_EVENTS);
        s->queue[s->queued].fd   = fd;
        s->queue[s->queued].host = sa.in.sin_addr.s_addr;
        s->queue[s->queued].port = sa.in.sin_port;
        s->queued++;
    }
    s->full = 1;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_Fetch68k)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *SocketBase = WOSNET_Base(st);
    const ULONG wait = (ULONG)n0;
    WOSNET_Socket *s;
    struct timeval tv;
    fd_set set;
    LONG top = 0, n;

    (void)p1;
    (void)p2;
    (void)n2;
    if (!SocketBase) {
        return -1;
    }
    if (st->mask && n1) {
        ULONG events;
        LONG left = 256;

        SetSignal(0, st->mask);
        while (st->events && left-- > 0 && GetSocketEvents((void *)&events) != -1) {
        }
    }

    FD_ZERO(&set);
    for (s = st->first; s; s = s->next) {
        if ((!wait || s->waiting) && WOSNET_HasRoom(s)) {
            FD_SET(s->fd, &set);
            if (s->fd >= top) {
                top = s->fd + 1;
            }
        }
    }
    if (!top) {
        return 0;
    }
    tv.tv_sec  = wait / 1000;
    tv.tv_usec = (wait % 1000) * 1000;
    n = WaitSelect(top, &set, NULL, NULL, &tv, NULL);
    if (n < 0) {
        st->error = Errno();
        return -1;
    }
    for (s = st->first; s && n > 0; s = s->next) {
        if ((!wait || s->waiting) && WOSNET_HasRoom(s) && FD_ISSET(s->fd, &set)) {
            n--;
            switch (s->type) {
            case WOSNET_SERVER:
                WOSNET_FetchClients(st, SocketBase, s);
                break;
            case WOSNET_UDP:
                WOSNET_FetchPackets(SocketBase, s);
                break;
            default:
                WOSNET_FetchStream(SocketBase, s);
                break;
            }
        }
    }
    return 1;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_FindHost68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    struct hostent *hp;

    (void)n0;
    (void)n1;
    (void)n2;
    if (!SocketBase) {
        return -1;
    }
    hp = gethostbyname((void *)p1);
    if (!hp || !hp->h_addr_list[0]) {
        st->error = Errno();
        return -1;
    }
    *(ULONG *)p2 = ((struct in_addr *)hp->h_addr_list[0])->s_addr;
    return 0;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_FindName68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    struct hostent *hp;
    struct in_addr in;
    const char *from;
    char *to = (char *)p1;

    (void)p2;
    (void)n2;
    if (!SocketBase) {
        return -1;
    }
    in.s_addr = (ULONG)n0;
    hp = gethostbyaddr((void *)&in, sizeof(in), AF_INET);
    if (!hp || !hp->h_name) {
        st->error = Errno();
        return -1;
    }
    from = (const char *)hp->h_name;
    while (--n1 > 0 && *from) {
        *to++ = *from++;
    }
    *to = 0;
    return 0;
}

WOSNET_HUNK0
WOSNET_CODE(WOSNET_ListAddresses68k)
{
    struct Library *SocketBase = WOSNET_Base(st);
    struct ifconf conf;
    LONG fd, used = -1;

    (void)p2;
    (void)n1;
    (void)n2;
    if (!SocketBase) {
        return -1;
    }
    fd = WOSNET_NewSocket(st, SocketBase, SOCK_DGRAM);
    if (fd < 0) {
        return -1;
    }
    conf.ifc_len = n0;
    conf.ifc_buf = (void *)p1;
    if (IoctlSocket(fd, SIOCGIFCONF, (void *)&conf) < 0) {
        st->error = Errno();
    } else {
        used = conf.ifc_len;
    }
    CloseSocket(fd);
    return used;
}

#endif
