# Extra SDL2 libraries

These libraries are separate from SDL2 itself: nothing in the SDL2 sources or
makefiles refers to them, and `libSDL2.a` does not change.

| Folder | Version | Original authors | License |
|---|---|---|---|
| `SDL2_gfx` | 1.0.5 | Andreas Schiffler | zlib, `LICENSE` |
| `SDL2_net` | 2.4.0 | Sam Lantinga | zlib, `LICENSE.txt` |
| `SDL2_image` | 2.9.0 | Sam Lantinga | zlib, `LICENSE.txt` |
| `SDL2_mixer` | 2.9.0 | Sam Lantinga | zlib, `LICENSE.txt` |
| `SDL2_sound` | 2.0.4 | Ryan C. Gordon and others | zlib, `LICENSE.txt` |

The MIDI players in `SDL2_mixer/src/codecs/timidity` and
`SDL2_sound/src/timidity` are TiMidity by Tuukka Toivonen, under their own
license: see `COPYING` and `README` there.

All five were taken from SteffenHaeuser/SDL2_68k at 3632f48d. Files that no
build here uses were left out.

## Altered files

These files are not the original versions:

- `SDL2_gfx/SDL2_gfxPrimitives.c`: a textured polygon does not show the window
  by itself on WarpOS.
- `SDL2_net/src`: the WarpOS network code (`SDLnet_wos*.[ch]`, and the parts
  under `WARPUP` in `SDLnet.c`, `SDLnetTCP.c`, `SDLnetUDP.c`, `SDLnetselect.c`
  and `SDLnetsys.h`), and casts for the 68k network headers.
- `SDL2_sound/src/SDL_sound.c`: `Sound_Rewind` and `Sound_Seek` also work after
  the end of a sound that is converted. `src/sound_names.h` renames the MIDI
  functions, so that one program can use SDL2_sound and SDL2_mixer together.
- `SDL2_image/examples`: `SDL_FALLTHROUGH` in `showanim.c` and `showimage.c`.
- Variables that nothing reads, so that gcc 16 gives no warnings:
  `SDL2_gfx/SDL2_gfxPrimitives.c`, `SDL2_image/src/IMG_xcf.c`,
  `SDL2_mixer/src/codecs/timidity/timidity.c`, `SDL2_sound/src/timidity/timidity.c`
  and `SDL2_sound/src/libmodplug/snd_fx.c`. The same for `testgfx.c` and
  `testrotozoom.c` in `SDL2_gfx/test`.
- The makefiles (`rules.mk`, `Makefile.wos`, `Makefile.os3`) are new.

## Building

Build SDL2 first, then in the folder of the library:

    make -f Makefile.wos all tests    (WarpOS)
    make -f Makefile.os3 all tests    (68k)

`tests` builds the example programs. `SDL2DIR` names the SDL2 folder and is
`../..` by default.

What a program must link in front of `-lSDL2`:

| Library | WarpOS | 68k |
|---|---|---|
| `SDL2_net` | `-lSDL2_net` | the same |
| `SDL2_sound` | `-lSDL2_sound` | the same |
| `SDL2_image` | `-lSDL2_image -lpng -ltiff -ljpeg -lz -lwebpdemux -lwebp` | `-lSDL2_image` |
| `SDL2_mixer` | `-lSDL2_mixer -lFLAC -lvorbisfile -lvorbis -logg` | `-lSDL2_mixer` |

The 68k build uses the PNG, JPG, FLAC and Ogg readers in the source itself. It
has no TIF and no WEBP pictures.
