#if defined(WARPUP)

#define __LINUX_ERRNO_EXTENSIONS__

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/libraries.h>
#include <proto/exec.h>
#include <powerpc/powerpc.h>
#include <powerpc/tasksPPC.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#include <errno.h>
#include <stdlib.h>

#include "SDL.h"
#include "SDL_net.h"
#include "SDLnet_wos_ppc.h"

#define WOSNET_FIRST_ERROR  35
#ifndef WOSNET_LOOK_EVERY
#define WOSNET_LOOK_EVERY   20
#endif
#define WOSNET_WAIT_MOST    1000

extern void WOSNET_OpenTCP68k(void);
extern void WOSNET_OpenUDP68k(void);
extern void WOSNET_Close68k(void);
extern void WOSNET_Quit68k(void);
extern void WOSNET_SendTCP68k(void);
extern void WOSNET_SendUDP68k(void);
extern void WOSNET_Recv68k(void);
extern void WOSNET_Fetch68k(void);
extern void WOSNET_FindHost68k(void);
extern void WOSNET_FindName68k(void);
extern void WOSNET_ListAddresses68k(void);

static WOSNET_State net = { NULL, "bsdsocket.library", 0, 0, -1, 0, 0, NULL };
static struct TaskPPC *owner = NULL;
static SDL_bool must_fetch = SDL_FALSE;
static Uint32 last_look = 0;
static SDL_bool exit_set = SDL_FALSE;

static int WOSNET_ErrorNumber(LONG error)
{
    static const unsigned char numbers[] = {
        EWOULDBLOCK, EINPROGRESS, EALREADY, ENOTSOCK, EDESTADDRREQ, EMSGSIZE,
        EPROTOTYPE, ENOPROTOOPT, EPROTONOSUPPORT, ESOCKTNOSUPPORT, EOPNOTSUPP, EPFNOSUPPORT,
        EAFNOSUPPORT, EADDRINUSE, EADDRNOTAVAIL, ENETDOWN, ENETUNREACH, ENETRESET,
        ECONNABORTED, ECONNRESET, ENOBUFS, EISCONN, ENOTCONN, ESHUTDOWN,
        ETOOMANYREFS, ETIMEDOUT, ECONNREFUSED, ELOOP, ENAMETOOLONG, EHOSTDOWN,
        EHOSTUNREACH
    };

    if (error >= WOSNET_FIRST_ERROR && error < WOSNET_FIRST_ERROR + (LONG)sizeof(numbers)) {
        return numbers[error - WOSNET_FIRST_ERROR];
    }
    return (int)error;
}

static LONG WOSNET_Call(APTR code, const void *p1, const void *p2, LONG n0, LONG n1, LONG n2)
{
    struct PPCArgs args;
    LONG result = -1;

    if (!exit_set) {
        exit_set = SDL_TRUE;
        (void)atexit(WOSNET_Quit);
    }

    net.error = 0;
    net.step  = 0;
    args.PP_Code      = code;
    args.PP_Offset    = 0;
    args.PP_Flags     = 0;
    args.PP_Stack     = NULL;
    args.PP_StackSize = 0;
    args.PP_Regs[PPREG_A0] = (ULONG)&net;
    args.PP_Regs[PPREG_A1] = (ULONG)p1;
    args.PP_Regs[PPREG_A2] = (ULONG)p2;
    args.PP_Regs[PPREG_D0] = (ULONG)n0;
    args.PP_Regs[PPREG_D1] = (ULONG)n1;
    args.PP_Regs[PPREG_D2] = (ULONG)n2;
    if (Run68K(&args) == PPERR_SUCCESS) {
        result = (LONG)args.PP_Regs[PPREG_D0];
    }
    if (!net.base) {
        errno = ENETDOWN;
    } else {
        if (net.error) {
            errno = WOSNET_ErrorNumber(net.error);
        }
        if (!owner) {
            owner = FindTaskPPC(NULL);
        }
    }
    return result;
}

void WOSNET_Quit(void)
{
    if (net.base) {
        const int saved = errno;
        WOSNET_Socket *s;

        for (s = net.first; s; s = s->next) {
            s->fd = -1;
            s->queued = 0;
        }
        net.first = NULL;
        WOSNET_Call((APTR)WOSNET_Quit68k, NULL, NULL, 0, 0, 0);
        owner = NULL;
        must_fetch = SDL_FALSE;
        errno = saved;
    }
}

SDL_bool WOSNET_HasEvents(void)
{
    return (net.mask && FindTaskPPC(NULL) == owner) ? SDL_TRUE : SDL_FALSE;
}

SDL_bool WOSNET_MustFetch(void)
{
    if ((SetSignalPPC(0, net.mask) & net.mask) || (net.events && SDL_GetTicks() - last_look >= WOSNET_LOOK_EVERY)) {
        must_fetch = SDL_TRUE;
    }
    return must_fetch;
}

SDL_bool WOSNET_HasData(const WOSNET_Socket *s)
{
    return (s->rd < s->wr || s->flags || s->queued) ? SDL_TRUE : SDL_FALSE;
}

int WOSNET_Fetch(Uint32 wait)
{
    LONG looked = 0;

    must_fetch = SDL_FALSE;
    if (net.first) {
        looked = WOSNET_Call((APTR)WOSNET_Fetch68k, NULL, NULL, (LONG)wait, WOSNET_HasEvents(), 0);
        if (looked < 0) {
            must_fetch = SDL_TRUE;
            return (errno == EINTR) ? 0 : -1;
        }
    }
    last_look = SDL_GetTicks();
    if (!looked && wait) {
        SDL_Delay(wait);
    }
    return 0;
}

void WOSNET_WaitEvent(Uint32 ms)
{
    ms = SDL_min(ms, WOSNET_WAIT_MOST);
    if (net.events) {
        const Uint32 used = SDL_GetTicks() - last_look;
        const Uint32 left = (used < WOSNET_LOOK_EVERY) ? (WOSNET_LOOK_EVERY - used) : 1;

        ms = SDL_min(ms, left);
    }
    if (WaitTime(net.mask, ms * 1000) & net.mask) {
        must_fetch = SDL_TRUE;
    }
}

void WOSNET_SetWaiting(WOSNET_Socket *s)
{
    if (s) {
        s->waiting = 1;
    } else {
        for (s = net.first; s; s = s->next) {
            s->waiting = 0;
        }
    }
}

static SDL_bool WOSNET_Refill(SDL_bool *asked)
{
    if (WOSNET_HasEvents() ? !WOSNET_MustFetch() : *asked) {
        return SDL_FALSE;
    }
    *asked = SDL_TRUE;
    return (WOSNET_Fetch(0) == 0) ? SDL_TRUE : SDL_FALSE;
}

WOSNET_Socket *WOSNET_NewSocket(int type)
{
    const LONG size = (type == WOSNET_UDP) ? WOSNET_UDPBUF : (type == WOSNET_CLIENT) ? WOSNET_TCPBUF : 0;
    WOSNET_Socket *s = (WOSNET_Socket *)SDL_malloc(sizeof(*s) + size);

    if (s) {
        SDL_memset(s, 0, sizeof(*s));
        s->fd   = -1;
        s->type = type;
        s->buf  = (UBYTE *)(s + 1);
        s->size = size;
    }
    return s;
}

static void WOSNET_Register(WOSNET_Socket *s)
{
    s->next = net.first;
    net.first = s;
    must_fetch = SDL_TRUE;
}

void WOSNET_FreeSocket(WOSNET_Socket *s)
{
    if (s) {
        if (s->fd >= 0) {
            WOSNET_Socket **link = &net.first;

            while (*link && *link != s) {
                link = &(*link)->next;
            }
            if (*link) {
                *link = s->next;
            }
            WOSNET_Call((APTR)WOSNET_Close68k, s, NULL, 0, 0, 0);
        }
        SDL_free(s);
    }
}

static int WOSNET_Opened(WOSNET_Socket *s, LONG fd)
{
    if (fd >= 0) {
        WOSNET_Register(s);
        return (int)fd;
    }
    switch (net.step) {
    case WOSNET_NO_CONNECT:
        SDLNet_SetError("Couldn't connect to remote host");
        break;
    case WOSNET_NO_BIND:
        SDLNet_SetError("Couldn't bind to local port");
        break;
    case WOSNET_NO_LISTEN:
        SDLNet_SetError("Couldn't listen to local port");
        break;
    case WOSNET_NO_ADDRESS:
        SDLNet_SetError("Couldn't get socket address");
        break;
    default:
        SDLNet_SetError("Couldn't create socket");
        break;
    }
    return -1;
}

int WOSNET_OpenTCP(WOSNET_Socket *s, Uint32 host, Uint16 port, int server)
{
    return WOSNET_Opened(s, WOSNET_Call((APTR)WOSNET_OpenTCP68k, s, NULL, (LONG)host, port, server));
}

int WOSNET_OpenUDP(WOSNET_Socket *s, Uint16 port, Uint32 *myhost, Uint16 *myport)
{
    const int fd = WOSNET_Opened(s, WOSNET_Call((APTR)WOSNET_OpenUDP68k, s, NULL, port, 0, 0));

    *myhost = (Uint32)s->queue[0].host;
    *myport = (Uint16)s->queue[0].port;
    return fd;
}

SDL_bool WOSNET_NextClient(WOSNET_Socket *server, WOSNET_Peer *peer)
{
    SDL_bool asked = SDL_FALSE;

    errno = 0;
    if (!server->queued) {
        WOSNET_Refill(&asked);
    }
    if (!server->queued) {
        if (!errno) {
            errno = EWOULDBLOCK;
        }
        return SDL_FALSE;
    }
    *peer = server->queue[0];
    return SDL_TRUE;
}

void WOSNET_TakeClient(WOSNET_Socket *server, WOSNET_Socket *client)
{
    int i;

    client->fd = server->queue[0].fd;
    server->queued--;
    for (i = 0; i < server->queued; i++) {
        server->queue[i] = server->queue[i + 1];
    }
    server->full = 0;
    WOSNET_Register(client);
}

int WOSNET_SendTCP(WOSNET_Socket *s, const void *data, int len)
{
    const LONG hold = (len >= WOSNET_LARGE && SDL_max(len, s->burst) >= WOSNET_BURST);
    LONG change = (hold == s->hold) ? WOSNET_KEEP : hold ? WOSNET_HOLD : WOSNET_AT_ONCE;
    int sent = 0;

    if (s->fd < 0) {
        errno = EBADF;
        return 0;
    }
    s->hold = hold;
    if (len < WOSNET_LARGE) {
        s->burst = 0;
    } else {
        s->burst += SDL_min(len, WOSNET_BURST - s->burst);
    }
    errno = 0;
    while (sent < len) {
        const LONG n = WOSNET_Call((APTR)WOSNET_SendTCP68k, (const Uint8 *)data + sent, NULL, s->fd, len - sent, change);

        change = WOSNET_KEEP;
        if (n > 0) {
            sent += n;
        }
        if (sent >= len || errno != EINTR) {
            break;
        }
        errno = 0;
    }
    return sent;
}

static LONG WOSNET_RecvNow(WOSNET_Socket *s, void *data, LONG len)
{
    LONG n;

    if (s->fd < 0) {
        errno = EBADF;
        return -1;
    }
    do {
        errno = 0;
        n = WOSNET_Call((APTR)WOSNET_Recv68k, data, NULL, s->fd, len, 0);
    } while (n < 0 && errno == EINTR);

    if (n == len || n < 0) {
        must_fetch = SDL_TRUE;
    } else if (n == 0) {
        s->flags = WOSNET_EOF;
    }
    return n;
}

int WOSNET_RecvTCP(WOSNET_Socket *s, void *data, int maxlen)
{
    int n;

    errno = 0;
    if (maxlen <= 0) {
        return maxlen;
    }
    s->burst = 0;
    if (s->rd == s->wr && !s->flags) {
        if (maxlen >= s->size) {
            return (int)WOSNET_RecvNow(s, data, maxlen);
        }
        n = (int)WOSNET_RecvNow(s, s->buf, s->size);
        if (n <= 0) {
            return n;
        }
        s->rd = 0;
        s->wr = n;
        s->full = (n == s->size);
    }
    if (s->rd < s->wr) {
        n = SDL_min(maxlen, (int)(s->wr - s->rd));
        SDL_memcpy(data, s->buf + s->rd, n);
        s->rd += n;
        if (s->rd == s->wr) {
            s->rd = 0;
            s->wr = 0;
            if (s->full) {
                s->full = 0;
                must_fetch = SDL_TRUE;
            }
        }
        return n;
    }
    if (s->flags == WOSNET_FAILED) {
        errno = WOSNET_ErrorNumber(s->error);
        s->flags = 0;
        must_fetch = SDL_TRUE;
        return -1;
    }
    return 0;
}

void WOSNET_SendUDP(WOSNET_Socket *s, WOSNET_Datagram *batch, int count)
{
    if (s->fd < 0) {
        errno = EBADF;
    } else {
        WOSNET_Call((APTR)WOSNET_SendUDP68k, batch, NULL, s->fd, count, 0);
    }
}

SDL_bool WOSNET_WaitingPacket(WOSNET_Socket *s, SDL_bool *asked)
{
    if (!WOSNET_HasData(s) && !WOSNET_Refill(asked)) {
        return SDL_FALSE;
    }
    return WOSNET_HasData(s);
}

int WOSNET_TakePacket(WOSNET_Socket *s, void *data, int maxlen, Uint32 *host, Uint16 *port)
{
    const WOSNET_Packet *packet = (const WOSNET_Packet *)(s->buf + s->rd);
    int len;

    if (s->rd == s->wr) {
        errno = WOSNET_ErrorNumber(s->error);
        s->flags = 0;
        must_fetch = SDL_TRUE;
        return -1;
    }
    len = SDL_min((int)packet->len, maxlen);
    SDL_memcpy(data, packet + 1, len);
    *host = (Uint32)packet->host;
    *port = (Uint16)packet->port;
    s->rd += sizeof(*packet) + ((packet->len + 3) & ~3UL);
    if (s->rd == s->wr) {
        s->rd = 0;
        s->wr = 0;
        if (s->full) {
            s->full = 0;
            must_fetch = SDL_TRUE;
        }
    }
    return len;
}

static SDL_bool WOSNET_ParseHost(const char *text, Uint32 *host)
{
    unsigned long part[4];
    Uint32 value = 0;
    int i, n = 0;

    for ( ; ; ) {
        char *end = NULL;

        if (*text < '0' || *text > '9' || n == 4) {
            return SDL_FALSE;
        }
        part[n++] = SDL_strtoul(text, &end, 0);
        text = end;
        if (*text != '.') {
            break;
        }
        text++;
    }
    if (*text) {
        return SDL_FALSE;
    }
    for (i = 0; i < n - 1; i++) {
        if (part[i] > 255) {
            return SDL_FALSE;
        }
        value |= (Uint32)part[i] << (24 - 8 * i);
    }
    if (part[n - 1] > (0xFFFFFFFFUL >> (8 * (n - 1)))) {
        return SDL_FALSE;
    }
    *host = SDL_SwapBE32(value | (Uint32)part[n - 1]);
    return SDL_TRUE;
}

int WOSNET_FindHost(const char *name, Uint32 *host)
{
    ULONG found = 0;

    if (WOSNET_ParseHost(name, host)) {
        return 0;
    }
    if (WOSNET_Call((APTR)WOSNET_FindHost68k, name, &found, 0, 0, 0) < 0) {
        *host = 0xFFFFFFFFU;
        return -1;
    }
    *host = (Uint32)found;
    return 0;
}

int WOSNET_FindName(Uint32 host, char *name, int size)
{
    return (int)WOSNET_Call((APTR)WOSNET_FindName68k, name, NULL, (LONG)host, size, 0);
}

int WOSNET_ListAddresses(void *data, int size)
{
    return (int)WOSNET_Call((APTR)WOSNET_ListAddresses68k, data, NULL, size, 0, 0);
}

#endif
