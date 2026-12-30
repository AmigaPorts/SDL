| Exec loads this 68k hunk first. Only the four management vectors run
| here. The WarpOS client calls the PPC function table directly.
#define LIB_NEGSIZE 16
#define LIB_POSSIZE 18
#define LIB_OPENCNT 32
#define SEGMENT 36
#define MAGIC 40
#define TABLE 44
#define BASESIZE 48

        .section startup
        moveq   #-1,%d0
        rts
.Lresident:
        .word   0x4afc
        .long   .Lresident,.Lend
        .byte   0x80,SDL_MAJOR_REV,9,0
        .long   .Lname,.Lid,.Lauto
.Lname:
        .asciz  "sdl2.library"
        .ascii  "\0$VER: "
.Lid:
        .asciz  "sdl2.library " SDL_WOS_VERSION " (WarpOS)"
        .even
.Lauto:
        .long   BASESIZE,.Lvectors,0,.Linit
.Lvectors:
        .long   .Lopen,.Lclose,.Lexpunge,.Lzero,-1
.Linit:
        move.l  %d0,%a1
        move.l  %a0,SEGMENT(%a1)
        move.l  #0x53445043,MAGIC(%a1)
        move.l  #SDL_WarpOSTable,TABLE(%a1)
        rts

| SDL and the WarpOS runtime have process globals. Allow a single
| client and unload after the last close so each gets fresh state.
.Lopen:
        tst.w   LIB_OPENCNT(%a6)
        bne.s   .Lzero
        addq.w  #1,LIB_OPENCNT(%a6)
        move.l  %a6,%d0
        rts
.Lzero:
        moveq   #0,%d0
        rts
.Lclose:
        subq.w  #1,LIB_OPENCNT(%a6)
.Lexpunge:
        tst.w   LIB_OPENCNT(%a6)
        bne.s   .Lzero
        movem.l %d2/%a2/%a6,-(%sp)
        move.l  %a6,%a2
        move.l  SEGMENT(%a2),%d2
        move.l  (4).w,%a6
        move.l  %a2,%a1
        jsr     -252(%a6)       | Remove
        moveq   #0,%d0
        move.w  LIB_NEGSIZE(%a2),%d0
        move.l  %a2,%a1
        suba.l  %d0,%a1
        moveq   #0,%d1
        move.w  LIB_POSSIZE(%a2),%d1
        add.l   %d1,%d0
        jsr     -210(%a6)       | FreeMem
        move.l  %d2,%d0
        movem.l (%sp)+,%d2/%a2/%a6
        rts
        .balign 16
.Lend:
