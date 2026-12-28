#ifndef SDL_os3services_68k_h_
#define SDL_os3services_68k_h_

#define OS3_BOX_ASK    0
#define OS3_BOX_CHANGE 1
#define OS3_BOX_LIMITS 2

#define OS3_KEYS 0x40

struct IntuitionBase;
struct DosLibrary;
struct Window;

typedef struct OS3_WindowBox {
    struct IntuitionBase *Intuition;
    struct Window *Window;
    UWORD What;
    WORD  Left;
    WORD  Top;
    WORD  Width;
    WORD  Height;
    WORD  MaxWidth;
    WORD  MaxHeight;
    WORD  Pad;
} OS3_WindowBox;

_Static_assert(sizeof(OS3_WindowBox) == 24, "OS3_WindowBox is shared between the 68k and the PPC");

typedef struct OS3_IconJob {
    struct DosLibrary *Dos;
    CONST_STRPTR IconLibrary;
    CONST_STRPTR WorkbenchLibrary;
    CONST_STRPTR Drawer;
    CONST_STRPTR Title;
} OS3_IconJob;

_Static_assert(sizeof(OS3_IconJob) == 20, "OS3_IconJob is shared between the 68k and the PPC");

typedef struct OS3_RequestJob {
    CONST_STRPTR Library;
    struct Window *Window;
    CONST_STRPTR Title;
    CONST_STRPTR Format;
    CONST_STRPTR Buttons;
    CONST_STRPTR Text;
} OS3_RequestJob;

_Static_assert(sizeof(OS3_RequestJob) == 24, "OS3_RequestJob is shared between the 68k and the PPC");

typedef struct OS3_ClipJob {
    CONST_STRPTR Library;
    UBYTE *Text;
    LONG Length;
} OS3_ClipJob;

_Static_assert(sizeof(OS3_ClipJob) == 12, "OS3_ClipJob is shared between the 68k and the PPC");

typedef struct OS3_KeyJob {
    CONST_STRPTR Library;
    UBYTE Chars[OS3_KEYS];
} OS3_KeyJob;

_Static_assert(sizeof(OS3_KeyJob) == 4 + OS3_KEYS, "OS3_KeyJob is shared between the 68k and the PPC");

typedef struct OS3_Icon OS3_Icon;

#if defined(__mc68000__)

ULONG OS3_WindowBox68k(OS3_WindowBox *box __asm__("a0"));
ULONG OS3_AddIcon68k(OS3_IconJob *job __asm__("a0"));
ULONG OS3_AskIcon68k(OS3_Icon *icon __asm__("a0"));
ULONG OS3_RemoveIcon68k(OS3_Icon *icon __asm__("a0"));
ULONG OS3_Request68k(OS3_RequestJob *job __asm__("a0"));
ULONG OS3_WriteClip68k(OS3_ClipJob *job __asm__("a0"));
ULONG OS3_ReadClip68k(OS3_ClipJob *job __asm__("a0"));
ULONG OS3_ReadKeys68k(OS3_KeyJob *job __asm__("a0"));

#define OS3_CALL_JOB(code, job) code(job)

#else

extern void OS3_WindowBox68k(void);
extern void OS3_AddIcon68k(void);
extern void OS3_AskIcon68k(void);
extern void OS3_RemoveIcon68k(void);
extern void OS3_Request68k(void);
extern void OS3_WriteClip68k(void);
extern void OS3_ReadClip68k(void);
extern void OS3_ReadKeys68k(void);

#include "../warpos/SDL_wosevents.h"

#define OS3_CALL_JOB(code, job) WOS_CallMouse68k((APTR)(code), (struct Window *)(job), NULL, 0, 0)

#endif

#endif /* SDL_os3services_68k_h_ */
