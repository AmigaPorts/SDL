#ifndef SDL_wosevents_h_
#define SDL_wosevents_h_

#define WOS_INPUT_MAX   20
#define WOS_INPUT_CHARS 8
#define WOS_JOY_PORTS   2
#define WOS_INPUT_DROP  0x10000

typedef struct WOS_InputMsg {
    ULONG Class;
    UWORD Code;
    WORD  MouseX;
    WORD  MouseY;
    UBYTE Repeat;
    UBYTE NumChars;
    UBYTE Chars[WOS_INPUT_CHARS];
} WOS_InputMsg;

_Static_assert(sizeof(WOS_InputMsg) == 20, "WOS_InputMsg is shared between the 68k and the PPC");

struct OS3_Drops;

typedef struct WOS_InputBatch {
    int count;
    int next;
    struct OS3_Drops *drops;
    int dropped;
    WOS_InputMsg msgs[WOS_INPUT_MAX];
} WOS_InputBatch;

struct MsgPort;
struct Library;
struct Window;
struct OS3_StickMouse;

typedef struct WOS_JoyRead {
    struct Library *LowLevelBase;
    ULONG PortMask;
    ULONG State[WOS_JOY_PORTS];
    struct OS3_StickMouse *StickMouse;
    struct Window *FocusWindow;
} WOS_JoyRead;

_Static_assert(sizeof(WOS_JoyRead) == 24, "WOS_JoyRead is shared between the 68k and the PPC");

extern void WOS_InitInput(void);
extern void WOS_QuitInput(void);
extern const WOS_InputMsg *WOS_NextInput(WOS_InputBatch *batch, struct MsgPort *port);
extern void WOS_SendText(const WOS_InputMsg *msg);
extern void WOS_SetJoyPorts(struct Library *lowlevel, ULONG mask);
extern ULONG WOS_GetJoyState(int port);
extern void WOS_NewJoyRound(void);
extern void WOS_StartStickMouse(void);
extern void WOS_StopStickMouse(void);
extern ULONG WOS_CallMouse68k(APTR code, struct Window *window, const void *a1, LONG d0, LONG d1);

#endif /* SDL_wosevents_h_ */
