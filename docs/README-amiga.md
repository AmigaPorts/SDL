# Building the Amiga targets with CMake

The `amigadev/crosstools` Docker images contain CMake wrappers that select the
matching cross-toolchain file automatically. Do not pass
`CMAKE_TOOLCHAIN_FILE` for the AmigaOS 3 or AmigaOS 4 commands below.

Run all commands from the repository root. The source tree is mounted at
`/work`, so build products remain on the host.

To install into a staging directory, set an absolute container path at
configure time, for example `-DCMAKE_INSTALL_PREFIX=/work/stage`, then run
`cmake --build <build-directory> --target install`. The images' toolchain
wrappers do not support the newer `cmake --install ... --prefix ...` form.

## AmigaOS 3

Build the static libraries with the m68k image:

```sh
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:m68k-amigaos \
  cmake -S . -B build-amigaos3 \
    -DSDL_AMIGAOS3_LIBRARY=OFF -DSDL_TEST=OFF -DSDL_TESTS=OFF
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:m68k-amigaos \
  cmake --build build-amigaos3 -j2
```

To also build the native Amiga `sdl2.library`:

```sh
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:m68k-amigaos \
  cmake -S . -B build-amigaos3-library \
    -DSDL_AMIGAOS3_LIBRARY=ON -DSDL_TEST=OFF -DSDL_TESTS=OFF
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:m68k-amigaos \
  cmake --build build-amigaos3-library --target SDL2-amiga-library -j2
```

`SDL_AMIGAOS3_AGA=ON` enables the Kalms chunky-to-planar assembly and
requires `vasmm68k_mot`, which the image supplies. The driver uses
`WriteChunkyPixels` when the screen layout differs from the assembly's
fixed plane spacing or the option is off.

The AmigaOS 3 audio bootstrap order is Paula, AHI, then dummy. AHI is an
optional runtime installation and can be selected explicitly with
`SDL_AUDIODRIVER=ahi`. The backend supports playback and capture through
`ahi.device` version 4 or newer. FS-UAE's old AHI stub can open successfully
while producing no sound, so audio still needs testing on a working AHI
installation or real hardware.

For a capture test, set `SDL_HINT_AUDIODRIVER` to `"ahi"` before
`SDL_Init` if the C runtime does not import the shell environment.
On a half-duplex AHI unit, pause playback before starting capture and
pause capture before resuming playback. In `testaudiocapture`, hold the
left mouse button to record, release it to play back and press Escape to
quit. A red, green, red sequence checks the state transitions. Verify
the recorded samples separately, especially with an emulated input.

On OS3 and WarpOS, `checkkeys` exercises the system keymap. Type a
lowercase letter, a shifted letter and a space, then a Ctrl shortcut.
The printable keys should produce UTF-8 text events. The shortcut should
only produce key events. If Shell output takes focus from an RTG window,
run the test with `Run >NIL: <NIL: SYS:checkkeys >NIL:` from a test
volume containing the binary at its root.

The existing `build.sh` workflow remains available for the classic native
library and packaging. CMake is the portable build-system entry point.

## AmigaOS 4

The OS4 compositing renderer needs `graphics.library` 54. On a stock
4.1 Final Edition system with version 53, the Video and Render tests
use software rendering. Test hardware compositing separately on a
version 54 system.

When a newlib installation contains both the static archive and the
ELF shared object, CMake consumers whose toolchain disables shared
libraries use the static archive. The native `sdl2.library` has its
own SDK and calling convention.

The image defaults to clib2, which builds the static library:

```sh
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:ppc-amigaos \
  cmake -S . -B build-amigaos4 -DSDL_TEST=OFF -DSDL_TESTS=OFF
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:ppc-amigaos \
  cmake --build build-amigaos4 -j2
```

Use newlib when building the ELF shared object:

```sh
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:ppc-amigaos \
  cmake -S . -B build-amigaos4-so \
    -DPPC_CRT=newlib -DSDL_TEST=OFF -DSDL_TESTS=OFF
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:ppc-amigaos \
  cmake --build build-amigaos4-so -j2
```

For an ELF client, use newlib too. The AmigaDev toolchain defaults to
static-only targets, so enable shared libraries in the client project
after `project()` and before `find_package(SDL2 CONFIG REQUIRED)` with
`set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS TRUE)`.
Link the client to `SDL2::SDL2`. This target selects the dynamic loader
and resolves GCC helpers from the archive to avoid unresolved
`__gthread_*` symbols in the GCC 11.5 shared runtime. Make the installed
`libSDL2-2.33.so` available on `SOBJS:` in the guest. For example, run
`Assign SOBJS: SDLTEST: ADD` for a test CD named SDLTEST with the shared
object in its root.

The native AmigaOS 4 `.library` format is a separate option and also requires
newlib:

```sh
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:ppc-amigaos \
  cmake -S . -B build-amigaos4-library \
    -DPPC_CRT=newlib -DSDL_SHARED=OFF -DSDL_AMIGAOS4_LIBRARY=ON \
    -DSDL_AMIGAOS4_PREFS=OFF -DSDL_TEST=OFF -DSDL_TESTS=OFF
docker run --rm -v "$PWD:/work" -w /work \
  amigadev/crosstools:ppc-amigaos \
  cmake --build build-amigaos4-library \
    --target SDL2-amigaos4-library -j2
```

This produces `build-amigaos4-library/sdl2.library`. Following the
`gic400.library` example, CMake calls `sfdc(...)` once, makes the executable
depend on and link the resulting `sdl2` interface target, and installs both
the source and generated SDK headers. The OS4 resident and SFDC-generated
server gates/function table are normal project sources under
`library/amigaos4/`; there is no Python OS4 library generator.

The native OS4 interface omits four `va_list` entry points that SFDC's PPC/68K
compatibility gates cannot marshal. They remain available in the static and
ELF shared libraries.

Enable `SDL_TESTS` to build `testamigaos4-library` alongside the resident.
Copy both to the same directory and run the test from the Shell. It opens
the main interface, draws a green window and closes twice. On systems with
`graphics.library` 53, SDL uses a software framebuffer. Shaped windows and
the compositing renderer require version 54.

When `library/amigaos4/sdl2_lib.sfd` changes, regenerate the checked-in files
under `library/amigaos4/generated/` and
`library/amigaos4/include/interfaces/` with the pinned SFDC version. CMake's
single `sfdc(...)` call continues to own the clib/proto/inline/pragmas SDK
headers in the build directory.

## CPM, SFDC and offline builds

The native `.library` options use CPM.cmake to obtain the pinned
`cmake-amiga-common-library` package. The m68k image contains SFDC at
`/opt/m68k-amigaos/bin/sfdc`. The PPC image does not currently contain SFDC,
so CMake obtains the pinned `AmigaPorts/sfdc` source through CPM and runs it as
a Perl program.

The first native-library configure therefore requires network access unless
the dependencies are already cached. Set `CPM_SOURCE_CACHE` to a mounted,
persistent directory to reuse downloads. For a fully offline build, populate
that cache beforehand and pass `-DSDL_SFDC_EXECUTABLE=/path/to/sfdc` when SFDC
is not installed in the image. Exact dependency revisions are recorded in
`package-lock.cmake`. The native-library setup uses `file(CHMOD)` for its
target-specific SFDC launcher and therefore requires CMake 3.19 or newer; both
documented Docker images satisfy this requirement.

`SDL_AMIGA_SFDC_TARGET` defaults to `m68k-amigaos` or `ppc-amigaos` as
appropriate. SFDC also supports targets such as `ppc-morphos` and
`i386-aros`; override the cache variable when reusing the generated SDK setup
for those toolchains. This selects SFDC's header dialect; it does not by itself
turn this repository's OS3/OS4 CMake platform backend into an AROS or MorphOS
build.

## WarpOS

Use `build-scripts/cmake-toolchain-warpos.cmake` with `ppc-warpos-gcc` and
`m68k-amigaos-gcc`, which builds the `*_68k.c` files. Each
compiler is found in the `PATH`, or in the directory that the environment
variable `AMIGA_TOOLCHAIN_BIN` names:

```sh
cmake -S . -B build-warpos \
  -DCMAKE_TOOLCHAIN_FILE=build-scripts/cmake-toolchain-warpos.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-warpos -j2
```

This builds the static libraries. `-DSDL_WARPOS_DEBUG=ON` adds the debug logs,
written to `PROGDIR:`. AHI is the enabled audio driver, and programs
also link with `-lamigawos`; `sdl2-config --static-libs` and the CMake package
name it.

The current `amigadev/crosstools:m68k-amigaos` image does not provide
`ppc-warpos-gcc`, so it cannot validate this target by itself.

### WarpOS shared libraries

Both models are optional. To build both with tests, first install the OS3
library into a staging directory as described above. Then use a separate
build directory for the PPC compiler.

```sh
cmake -S . -B build-wos-libs \
  -DCMAKE_TOOLCHAIN_FILE=build-scripts/cmake-toolchain-warpos.cmake \
  -DCMAKE_BUILD_TYPE=Release -DSDL_TESTS=ON \
  -DSDL_WARPOS_LIBRARY=ON -DSDL_WARPOS_68K_LIBRARY=ON \
  -DSDL_WARPOS_68K_LIBRARY_FILE="$PWD/stage/lib/sdl2.library"
cmake --build build-wos-libs -j2
cmake --install build-wos-libs --prefix "$PWD/stage-wos"
```

- `SDL_WARPOS_LIBRARY` builds `warpos-ppc/sdl2.library`. Exec loads a
  68k resident and SDL runs on the PPC. It needs the WarpOS GCC runtime
  objects `startupwos.o` and `end.o`, plus `m68k-amigaos-objcopy`.
  Include `SDL_warpos.h`, open with `SDL_WarpOSOpen("PROGDIR:sdl2.library")`,
  check for NULL and call through `base->api->SDL_Init(...)`. The resident
  accepts one client at a time. Stop all SDL work before `SDL_WarpOSClose(base)`.
- `SDL_WARPOS_68K_LIBRARY` uses Python 3 to generate `SDL_warpos_68k.h`
  from the OS3 vector descriptions. It reuses the m68k library. The file
  option copies that binary to `warpos-68k/sdl2.library`. Omit the file
  option if the client already has a matching OS3 resident. Include the
  bridge header first to get two-byte structure packing, define
  `struct Library *SDL2Base;`, assign the result of
  `SDL_WarpOSOpen68K("PROGDIR:sdl2.library")` and check for NULL. Use
  `SDL2_Init(...)`, `SDL2_Quit()` and `CloseLibrary(SDL2Base)`. The
  synchronous Run68K wrappers omit paired-register, floating-point,
  variadic and callback signatures. Never pass PPC callback addresses
  through structures such as SDL_AudioSpec. Use queued audio with a NULL
  callback. Treat 68k RWops as opaque.

Compile clients with `ppc-warpos-gcc` and link with `-lamigawos`.
Keep the installed `lib/warpos-ppc` and `lib/warpos-68k` directories
separate. Exec can reuse a resident by name even with an explicit path.
Use only one model per session and start a fresh guest when switching.
Each build directory contains a matching `testwarpos-ppc` or
`testwarpos-68k`. Put the executable and its library together and run it
with a 250000-byte stack. It draws green twice and returns 0 on success.
The 68k directory also contains `sdl2test-68k`, `cuckoo.raw` and
`sdl2test.cfg` for a longer display and audio check.

### Repeating WarpOS tests in FS-UAE

Use a private A4000/PPC guest with CyberStorm PPC, WarpUP 5.1 and the
CyberStorm version of `warpHW.library`. For the video tests, start the
Picasso96 `uaegfx` monitor and set `Stack 500000` in the guest Shell.
Write the Video log to the guest RAM disk. Continuous output to a
host-backed volume has stalled during this suite. From a writable test
directory, run `testautomation >RAM:result --filter Video --seed RTXCHKAPABOAH8QI`.
Check `Echo $RC` before using `C:Copy RAM:result video.log` to save the
log. Expect 26 passes and exit code 0. Repeat with seed
`2Z1ATK1Q6PF9FQ9A` and a different log filename.

On Linux, if a run stalls, start FS-UAE on one available host CPU and
repeat the same seed. For example, use `taskset -c 11 fs-uae test.fs-uae`
if CPU 11 is available. Record the affinity setting and seed alongside
the result. CPU affinity alone did not prevent every stall.

FS-UAE 3.2.35 with QEMU-UAE 3.8.9 can raise a PowerPC exception when
launching a second PPC executable in the same boot. This also occurred
when running the same build of WarpUP's Hello World example twice.
Use a fresh boot per executable to check each program independently.

To check SDL_mixer and SDL_sound in one boot, run
`playwave cuckoo.wav` first. After it exits, copy the second executable
with `C:Copy playsound RAM:playsound` and run `RAM:playsound cuckoo.wav`
from the directory containing the WAV. Check `Echo $RC` immediately
after each program. This workaround changes the guest memory layout.
Test direct launches separately when investigating the exception.

## MorphOS

The MorphOS backend is part of this SDL source tree. It incorporates
[BeWorld's release-2.32.x-MOS work](https://github.com/BeWorld2018/SDL/commit/97154aae2cd21c40b6458c6d0e1d2419ecd49300).
CMake compiles the current SDL core, native drivers, resident and client
glue directly from the checkout. The library version 53.23 identifies the
MorphOS interface. Use `testver` to check the SDL version at runtime.

Use CMake 3.18 or newer, a MorphOS cross SDK with TinyGL and cvinclude.pl,
and Perl with Tie::IxHash. Start with a clean build directory. No source
archive or network access is needed.

```sh
cmake -S . -B build-morphos -DSDL_MORPHOS_LIBRARY=ON \
  -DSDL_MORPHOS_SDK=/path/to/ppc-morphos-sdk \
  -DCMAKE_BUILD_TYPE=Release -DSDL_TESTS=ON
cmake --build build-morphos -j4
cmake --install build-morphos --prefix "$PWD/stage-morphos"
```

The install includes `lib/sdl2.library`, the matching `lib/libSDL2.a`
client glue, headers and `bin/sdl2-config`. Use the staged headers and
link clients with `-noixemul -lSDL2 -lGL -lm`. Make the resident available
on LIBS: in a fresh session. Run `testver`, `testlocale`, `testsem 2` and
`testautomation --filter Video` with a 500000-byte stack. For file I/O and
audio conversion run `testresample cuckoo.wav RAM:out.wav 22050 2` with
the WAV from the test directory.

## Reference implementations and tooling

These repositories are the primary references used for the Amiga work:

- [AmigaOS 4 SDL](https://github.com/AmigaPorts/SDL)
- [AROS SDL2 contribution](https://github.com/aros-development-team/contrib/tree/master/SDL2/main)
- [MorphOS SDL 2.32 branch](https://github.com/BeWorld2018/SDL/tree/release-2.32.x-MOS)
- [Classic SDL 1.2](https://github.com/AmigaPorts/libSDL12)
- [CMake Amiga common library](https://github.com/AmigaPorts/cmake-amiga-common-library)
- [SFDC](https://github.com/AmigaPorts/sfdc)
- [gic400.library CMake example](https://github.com/MBeijer/emu68-gic400-library/tree/feature/cmake-improvements)
- [CPM.cmake](https://github.com/cpm-cmake/CPM.cmake)

The AHI SDK headers and `ahi.device` autodoc used for the AmigaOS 3 backend
are installed in the m68k cross-tools image.
