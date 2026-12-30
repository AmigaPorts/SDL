"""Generate synchronous WarpOS -> 68k calls from the OS3 register ABI."""
from pathlib import Path
import re
import sys

import genabi


def generate(sfd):
    genabi.WIDE = genabi.wide_types()
    offset = None
    yield """/* Generated from sdl2_lib.sfd. Include before other SDL/Exec headers. */
#ifndef SDL_warpos_68k_h_
#define SDL_warpos_68k_h_
#pragma pack(push, 2)
#include <exec/libraries.h>
#include <proto/exec.h>
#include <powerpc/powerpc.h>
#include <powerpc/powerpc_protos.h>
#include "SDL.h"
#include "SDL_syswm.h"
#pragma pack(pop)

extern struct Library *SDL2Base;
"""
    for line in sfd.splitlines():
        if line.startswith("==bias "):
            offset = int(line.split()[1])
        elif line.startswith("==reserve "):
            offset += 6 * int(line.split()[1])
        elif line and not line.startswith(("==", "*")):
            ret, name, params, regs = re.fullmatch(
                r"(.+?) (SDL2_\w+)\((.*)\) \(([AD0-7,]*)\)", line
            ).groups()
            bias = offset
            offset += 6
            args = genabi.split_args(params)
            registers = regs.split(",") if regs else []
            if len(args) != len(registers):
                raise ValueError(line)

            # A PPC function pointer cannot serve as a 68k callback. Also
            # exclude FPU and paired-register values, including typedefs.
            if re.search(r"Callback|Handler|EventFilter|Function|_func\b|va_list|VirtualJoystickDesc|SDL_HitTest", line):
                continue
            if any(genabi.is_wide(t) or
                   (not genabi.is_pointer(t) and re.search(r"\bfloat\b", t))
                   for t in args + [ret]):
                continue

            yield f"static inline {ret} {name}({params})"
            yield "{"
            yield "    struct PPCArgs call = { 0 };"
            # Only queued audio is safe. A PPC callback inside SDL_AudioSpec
            # would otherwise be invoked as 68k machine code.
            if name in ("SDL2_OpenAudio", "SDL2_OpenAudioDevice"):
                spec = next(genabi.arg_name(arg) for arg in args if "SDL_AudioSpec" in arg)
                failure = -1 if name == "SDL2_OpenAudio" else 0
                yield f"    if (!{spec} || {spec}->callback) {{"
                yield f"        return {failure};"
                yield "    }"
            yield "    call.PP_Code = SDL2Base;"
            yield f"    call.PP_Offset = -{bias};"
            yield "    call.PP_Regs[PPREG_A6] = (ULONG)SDL2Base;"
            for arg, reg in zip(args, registers):
                yield f"    call.PP_Regs[PPREG_{reg}] = (ULONG){genabi.arg_name(arg)};"
            yield "    Run68K(&call);"
            if ret != "void":
                yield f"    return ({ret})call.PP_Regs[PPREG_D0];"
            yield "}\n"

    yield """static inline struct Library *SDL_WarpOSOpen68K(const char *path)
{
    struct Library *lib = OpenLibrary((STRPTR)path, 0);
    /* Reject the PPC resident and older, shorter vector tables. */
    if (lib && (lib->lib_Version < SDL_MINOR_VERSION || lib->lib_NegSize < %d)) {
        CloseLibrary(lib);
        return NULL;
    }
    return lib;
}
#endif
""" % (offset - 6)


if __name__ == "__main__":
    Path(sys.argv[2]).write_text("\n".join(generate(Path(sys.argv[1]).read_text())))
