#ifndef SDL_wosevents_h_
#define SDL_wosevents_h_

#define WOS_INPUT_MAX   22
#define WOS_INPUT_CHARS 9

typedef struct WOS_InputMsg {
    ULONG Class;
    UWORD Code;
    WORD  MouseX;
    WORD  MouseY;
    UBYTE NumChars;
    UBYTE Chars[WOS_INPUT_CHARS];
} WOS_InputMsg;

_Static_assert(sizeof(WOS_InputMsg) == 20, "WOS_InputMsg is shared between the 68k and the PPC");

typedef struct WOS_InputBatch {
    int count;
    int next;
    WOS_InputMsg msgs[WOS_INPUT_MAX];
} WOS_InputBatch;

struct MsgPort;

extern void WOS_InitInput(void);
extern void WOS_QuitInput(void);
extern const WOS_InputMsg *WOS_NextInput(WOS_InputBatch *batch, struct MsgPort *port);
extern void WOS_SendText(const WOS_InputMsg *msg);

#endif /* SDL_wosevents_h_ */
