#include "../../SDL_internal.h"

#if SDL_THREAD_WARPOS

#include "../SDL_thread_c.h"

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/tasks.h>
#include <powerpc/powerpc.h>
#include <powerpc/tasksPPC.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

void SDL_SYS_InitTLSData(void)
{
}

SDL_TLSData *SDL_SYS_GetTLSData(void)
{
    return (SDL_TLSData *)FindTaskPPC(NULL)->tp_Task.tc_UserData;
}

int SDL_SYS_SetTLSData(SDL_TLSData *data)
{
    FindTaskPPC(NULL)->tp_Task.tc_UserData = data;
    return 0;
}

void SDL_SYS_QuitTLSData(void)
{
}

#endif
