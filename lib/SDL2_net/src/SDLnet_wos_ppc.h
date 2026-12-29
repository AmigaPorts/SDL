#ifndef SDLNET_WOS_PPC_H_
#define SDLNET_WOS_PPC_H_

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/libraries.h>
#pragma pack(pop)

#include "SDL.h"
#include "SDLnet_wos.h"

WOSNET_Socket *WOSNET_NewSocket(int type);
void WOSNET_FreeSocket(WOSNET_Socket *s);
int WOSNET_OpenTCP(WOSNET_Socket *s, Uint32 host, Uint16 port, int server);
int WOSNET_OpenUDP(WOSNET_Socket *s, Uint16 port, Uint32 *myhost, Uint16 *myport);

SDL_bool WOSNET_HasEvents(void);
SDL_bool WOSNET_MustFetch(void);
SDL_bool WOSNET_HasData(const WOSNET_Socket *s);
int WOSNET_Fetch(Uint32 wait);
void WOSNET_WaitEvent(Uint32 ms);
void WOSNET_SetWaiting(WOSNET_Socket *s);

SDL_bool WOSNET_NextClient(WOSNET_Socket *server, WOSNET_Peer *peer);
void WOSNET_TakeClient(WOSNET_Socket *server, WOSNET_Socket *client);
int WOSNET_SendTCP(WOSNET_Socket *s, const void *data, int len);
int WOSNET_RecvTCP(WOSNET_Socket *s, void *data, int maxlen);

void WOSNET_SendUDP(WOSNET_Socket *s, WOSNET_Datagram *batch, int count);
SDL_bool WOSNET_WaitingPacket(WOSNET_Socket *s, SDL_bool *asked);
int WOSNET_TakePacket(WOSNET_Socket *s, void *data, int maxlen, Uint32 *host, Uint16 *port);

int WOSNET_FindHost(const char *name, Uint32 *host);
int WOSNET_FindName(Uint32 host, char *name, int size);
int WOSNET_ListAddresses(void *data, int size);
void WOSNET_Quit(void);

#endif
