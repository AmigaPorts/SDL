#pragma pack(push,2)
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <devices/inputevent.h>
#include <dos/dosextens.h>
#include <graphics/layers.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <libraries/iffparse.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/icon.h>
#include <proto/iffparse.h>
#include <proto/keymap.h>
#include <proto/wb.h>
#pragma pack(pop)

#include "SDL_os3services_68k.h"

#if defined(WARPUP)
#define OS3_HUNK0 __attribute__((section("startup")))
#else
#define OS3_HUNK0
#endif

#define OS3_ICON_NAME 32
#define OS3_FILE_NAME 108

#define OS3_ID_FTXT MAKE_ID('F', 'T', 'X', 'T')
#define OS3_ID_CHRS MAKE_ID('C', 'H', 'R', 'S')

struct OS3_Icon {
    struct MsgPort Port;
    struct Library *IconBase;
    struct Library *WorkbenchBase;
    struct DiskObject *Object;
    struct AppIcon *AppIcon;
    UBYTE Name[OS3_ICON_NAME];
};

struct OS3_Drops {
    struct MsgPort Port;
    struct Library *WorkbenchBase;
    struct AppWindow *AppWindow;
    struct AppMessage *Message;
    LONG Next;
};

OS3_HUNK0
ULONG OS3_WindowBox68k(OS3_WindowBox *box __asm__("a0"))
{
    struct IntuitionBase *IntuitionBase = box->Intuition;
    struct Window *window = box->Window;
    const LONG border_w = window->BorderLeft + window->BorderRight;
    const LONG border_h = window->BorderTop + window->BorderBottom;

    if (box->What == OS3_BOX_CHANGE) {
        const LONG screen_w = window->WScreen->Width;
        const LONG screen_h = window->WScreen->Height;
        LONG left = box->Left;
        LONG top = box->Top;
        LONG w = box->Width + border_w;
        LONG h = box->Height + border_h;

        if (w > screen_w) {
            w = screen_w;
        }
        if (h > screen_h) {
            h = screen_h;
        }
        if (left > screen_w - w) {
            left = screen_w - w;
        }
        if (top > screen_h - h) {
            top = screen_h - h;
        }
        if (left < 0) {
            left = 0;
        }
        if (top < 0) {
            top = 0;
        }
        ChangeWindowBox(window, left, top, w, h);
        box->Left   = (WORD)left;
        box->Top    = (WORD)top;
        box->Width  = (WORD)(w - border_w);
        box->Height = (WORD)(h - border_h);
        return 1;
    }
    if (box->What == OS3_BOX_LIMITS) {
        return WindowLimits(window, box->Width + border_w, box->Height + border_h,
                            box->MaxWidth ? (ULONG)(box->MaxWidth + border_w) : 0xFFFFUL,
                            box->MaxHeight ? (ULONG)(box->MaxHeight + border_h) : 0xFFFFUL) ? 1 : 0;
    }
    if (window->RPort->Layer->Flags & LAYERREFRESH) {
        BeginRefresh(window);
        EndRefresh(window, TRUE);
    }
    box->Left   = window->LeftEdge;
    box->Top    = window->TopEdge;
    box->Width  = (WORD)(window->Width - border_w);
    box->Height = (WORD)(window->Height - border_h);
    return 1;
}

OS3_HUNK0
static LONG OS3_CopyName(UBYTE *to, CONST_STRPTR from, LONG max)
{
    const UBYTE *src = (const UBYTE *)from;
    LONG n = 0;

    while (n < max - 1 && src[n]) {
        to[n] = src[n];
        n++;
    }
    to[n] = 0;
    return n;
}

OS3_HUNK0
ULONG OS3_AskIcon68k(OS3_Icon *icon __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct AppMessage *msg;
    ULONG open = 0;

    while ((msg = (struct AppMessage *)GetMsg(&icon->Port)) != NULL) {
        if (msg->am_Type == AMTYPE_APPICON && msg->am_NumArgs == 0) {
            open = 1;
        }
        ReplyMsg(&msg->am_Message);
    }
    return open;
}

OS3_HUNK0
ULONG OS3_RemoveIcon68k(OS3_Icon *icon __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *IconBase = icon->IconBase;
    struct Library *WorkbenchBase = icon->WorkbenchBase;
    struct Message *msg;

    if (icon->AppIcon) {
        RemoveAppIcon(icon->AppIcon);
        while ((msg = GetMsg(&icon->Port)) != NULL) {
            ReplyMsg(msg);
        }
    }
    if (icon->Object) {
        FreeDiskObject(icon->Object);
    }
    if (WorkbenchBase) {
        CloseLibrary(WorkbenchBase);
    }
    if (IconBase) {
        CloseLibrary(IconBase);
    }
    FreeVec(icon);
    return 0;
}

OS3_HUNK0
ULONG OS3_AddIcon68k(OS3_IconJob *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct DosLibrary *DOSBase = job->Dos;
    struct Library *IconBase;
    struct Library *WorkbenchBase;
    struct Process *me = (struct Process *)FindTask(NULL);
    OS3_Icon *icon = (OS3_Icon *)AllocVec(sizeof(*icon), MEMF_PUBLIC | MEMF_CLEAR);
    UBYTE path[OS3_FILE_NAME];
    UBYTE name[OS3_FILE_NAME + 16];
    LONG n;

    if (!icon) {
        return 0;
    }
    icon->Port.mp_Node.ln_Type = NT_MSGPORT;
    icon->Port.mp_Flags        = PA_IGNORE;
    icon->Port.mp_MsgList.lh_Head     = (struct Node *)&icon->Port.mp_MsgList.lh_Tail;
    icon->Port.mp_MsgList.lh_TailPred = (struct Node *)&icon->Port.mp_MsgList.lh_Head;

    IconBase = icon->IconBase = OpenLibrary(job->IconLibrary, 36);
    WorkbenchBase = icon->WorkbenchBase = OpenLibrary(job->WorkbenchLibrary, 36);
    if (IconBase && WorkbenchBase) {
        n = OS3_CopyName(name, job->Drawer, 16);
        path[0] = 0;
        if (me->pr_Task.tc_Node.ln_Type == NT_PROCESS && me->pr_CLI) {
            if (!GetProgramName((STRPTR)path, sizeof(path))) {
                path[0] = 0;
            }
        } else {
            OS3_CopyName(path, (CONST_STRPTR)me->pr_Task.tc_Node.ln_Name, sizeof(path));
        }
        if (path[0]) {
            OS3_CopyName(name + n, (CONST_STRPTR)FilePart((STRPTR)path), OS3_FILE_NAME);
            icon->Object = GetDiskObject((STRPTR)name);
        }
        if (!icon->Object) {
            icon->Object = GetDefDiskObject(WBTOOL);
        }
        if (icon->Object) {
            icon->Object->do_Type     = 0;
            icon->Object->do_CurrentX = NO_ICON_POSITION;
            icon->Object->do_CurrentY = NO_ICON_POSITION;
            if (OS3_CopyName(icon->Name, job->Title, OS3_ICON_NAME) == 0) {
                OS3_CopyName(icon->Name, (CONST_STRPTR)FilePart((STRPTR)path), OS3_ICON_NAME);
            }
            icon->AppIcon = AddAppIconA(0, 0, (STRPTR)icon->Name, &icon->Port, 0, icon->Object, NULL);
        }
    }
    if (!icon->AppIcon) {
        OS3_RemoveIcon68k(icon);
        return 0;
    }
    return (ULONG)icon;
}

OS3_HUNK0
ULONG OS3_Request68k(OS3_RequestJob *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct IntuitionBase *IntuitionBase = (struct IntuitionBase *)OpenLibrary(job->Library, 37);
    struct EasyStruct easy;
    LONG answer;

    if (!IntuitionBase) {
        return (ULONG)-1L;
    }
    easy.es_StructSize   = sizeof(easy);
    easy.es_Flags        = 0;
    easy.es_Title        = (APTR)job->Title;
    easy.es_TextFormat   = (APTR)job->Format;
    easy.es_GadgetFormat = (APTR)job->Buttons;

    if (job->Window) {
        ScreenToFront(job->Window->WScreen);
    } else {
        WBenchToFront();
    }
    answer = EasyRequestArgs(job->Window, &easy, NULL, (APTR)&job->Text);
    CloseLibrary((struct Library *)IntuitionBase);
    return (ULONG)answer;
}

OS3_HUNK0
ULONG OS3_WriteClip68k(OS3_ClipJob *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *IFFParseBase = OpenLibrary(job->Library, 36);
    struct IFFHandle *iff;
    ULONG ok = 0;

    if (!IFFParseBase) {
        return 0;
    }
    iff = AllocIFF();
    if (iff) {
        iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP);
        if (iff->iff_Stream) {
            InitIFFasClip(iff);
            if (OpenIFF(iff, IFFF_WRITE) == 0) {
                ok = PushChunk(iff, OS3_ID_FTXT, ID_FORM, IFFSIZE_UNKNOWN) == 0 &&
                     PushChunk(iff, 0, OS3_ID_CHRS, IFFSIZE_UNKNOWN) == 0 &&
                     (job->Length == 0 || WriteChunkBytes(iff, job->Text, job->Length) == job->Length) &&
                     PopChunk(iff) == 0 && PopChunk(iff) == 0;
                CloseIFF(iff);
            }
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    CloseLibrary(IFFParseBase);
    return ok;
}

OS3_HUNK0
ULONG OS3_ReadClip68k(OS3_ClipJob *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *IFFParseBase = OpenLibrary(job->Library, 36);
    struct IFFHandle *iff;

    job->Text   = NULL;
    job->Length = 0;
    if (!IFFParseBase) {
        return 0;
    }
    iff = AllocIFF();
    if (iff) {
        iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP);
        if (iff->iff_Stream) {
            InitIFFasClip(iff);
            if (OpenIFF(iff, IFFF_READ) == 0) {
                if (StopChunk(iff, OS3_ID_FTXT, OS3_ID_CHRS) == 0) {
                    while (ParseIFF(iff, IFFPARSE_SCAN) == 0) {
                        const struct ContextNode *chunk = CurrentChunk(iff);
                        UBYTE *text;
                        LONG got;

                        if (!chunk || chunk->cn_Size <= 0) {
                            continue;
                        }
                        text = (UBYTE *)AllocVec(job->Length + chunk->cn_Size + 1, MEMF_PUBLIC);
                        if (!text) {
                            break;
                        }
                        if (job->Text) {
                            CopyMem(job->Text, text, job->Length);
                            FreeVec(job->Text);
                        }
                        job->Text = text;
                        got = ReadChunkBytes(iff, text + job->Length, chunk->cn_Size);
                        if (got > 0) {
                            job->Length += got;
                        }
                        text[job->Length] = 0;
                        if (got < 0) {
                            break;
                        }
                    }
                }
                CloseIFF(iff);
            }
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    CloseLibrary(IFFParseBase);
    return job->Text ? 1 : 0;
}

OS3_HUNK0
ULONG OS3_ReadKeys68k(OS3_KeyJob *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *KeymapBase = OpenLibrary(job->Library, 36);
    struct InputEvent ie;
    UBYTE chars[8];
    LONG i;

    for (i = 0; i < OS3_KEYS; i++) {
        job->Chars[i] = 0;
    }
    if (!KeymapBase) {
        return 0;
    }
    ie.ie_NextEvent    = NULL;
    ie.ie_Class        = IECLASS_RAWKEY;
    ie.ie_SubClass     = 0;
    ie.ie_Qualifier    = 0;
    ie.ie_EventAddress = NULL;
    for (i = 0; i < OS3_KEYS; i++) {
        ie.ie_Code = (UWORD)i;
        if (MapRawKey(&ie, (STRPTR)chars, sizeof(chars), NULL) == 1) {
            job->Chars[i] = chars[0];
        }
    }
    CloseLibrary(KeymapBase);
    return 1;
}

OS3_HUNK0
ULONG OS3_Flash68k(OS3_FlashJob *job __asm__("a0"))
{
    struct IntuitionBase *IntuitionBase = job->Intuition;
    struct GfxBase *GfxBase = job->Graphics;
    struct Window *window = job->Window;

    if (job->What == OS3_FLASH_BEEP) {
        struct Screen *screen = window ? window->WScreen : LockPubScreen(NULL);

        if (!screen) {
            return 0;
        }
        DisplayBeep(screen);
        if (!window) {
            UnlockPubScreen(NULL, screen);
        }
        return 1;
    }
    if (job->What == OS3_FLASH_INVERT) {
        struct RastPort rp = window->BorderRPort ? *window->BorderRPort : *window->RPort;

        rp.AreaPtrn = NULL;
        rp.Mask     = 0xFF;
        SetDrMd(&rp, COMPLEMENT);
        RectFill(&rp, 0, 0, window->Width - 1, window->BorderTop - 1);
        return 1;
    }
    RefreshWindowFrame(window);
    return 1;
}

OS3_HUNK0
ULONG OS3_RemoveDrops68k(OS3_Drops *drops __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *WorkbenchBase = drops->WorkbenchBase;
    struct Message *msg;

    if (drops->AppWindow && !RemoveAppWindow(drops->AppWindow)) {
        return 0;
    }
    if (drops->Message) {
        ReplyMsg(&drops->Message->am_Message);
    }
    while ((msg = GetMsg(&drops->Port)) != NULL) {
        ReplyMsg(msg);
    }
    if (WorkbenchBase) {
        CloseLibrary(WorkbenchBase);
    }
    FreeVec(drops);
    return 1;
}

OS3_HUNK0
ULONG OS3_AddDrops68k(OS3_DropPort *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *WorkbenchBase;
    OS3_Drops *drops = (OS3_Drops *)AllocVec(sizeof(*drops), MEMF_PUBLIC | MEMF_CLEAR);

    if (!drops) {
        return 0;
    }
    drops->Port.mp_Node.ln_Type = NT_MSGPORT;
    drops->Port.mp_Flags        = PA_IGNORE;
    drops->Port.mp_MsgList.lh_Head     = (struct Node *)&drops->Port.mp_MsgList.lh_Tail;
    drops->Port.mp_MsgList.lh_TailPred = (struct Node *)&drops->Port.mp_MsgList.lh_Head;

    WorkbenchBase = drops->WorkbenchBase = OpenLibrary(job->WorkbenchLibrary, 36);
    if (WorkbenchBase) {
        drops->AppWindow = AddAppWindowA(0, 0, job->Window, &drops->Port, NULL);
    }
    if (!drops->AppWindow) {
        OS3_RemoveDrops68k(drops);
        return 0;
    }
    return (ULONG)drops;
}

OS3_HUNK0
ULONG OS3_ReadDrop68k(OS3_DropJob *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct DosLibrary *DOSBase = job->Dos;
    OS3_Drops *drops = job->Drops;
    struct AppMessage *msg = drops->Message;
    struct Process *me = (struct Process *)FindTask(NULL);
    const int is_process = me->pr_Task.tc_Node.ln_Type == NT_PROCESS;
    LONG left = OS3_DROP_BYTES;
    STRPTR to = job->Names;

    job->Count = 0;
    if (!msg) {
        msg = (struct AppMessage *)GetMsg(&drops->Port);
        if (!msg) {
            return 0;
        }
        drops->Message = msg;
        drops->Next    = 0;
    }

    while (is_process && drops->Next < msg->am_NumArgs) {
        const struct WBArg *arg = &msg->am_ArgList[drops->Next];
        CONST_STRPTR name = (CONST_STRPTR)arg->wa_Name;
        APTR requesters;

        if (left < OS3_DROP_NAME) {
            return OS3_DROP_MORE;
        }
        requesters = me->pr_WindowPtr;
        me->pr_WindowPtr = (APTR)-1L;
        if (arg->wa_Lock && NameFromLock(arg->wa_Lock, to, OS3_DROP_NAME) &&
            (!name || !*name || AddPart(to, name, OS3_DROP_NAME))) {
            do {
                left--;
            } while (*to++);
            job->Count++;
        }
        me->pr_WindowPtr = requesters;
        drops->Next++;
    }

    drops->Message = NULL;
    ReplyMsg(&msg->am_Message);
    return IsListEmpty(&drops->Port.mp_MsgList) ? OS3_DROP_READ : OS3_DROP_READ | OS3_DROP_MORE;
}
