SDL2DIR ?= ../..

CFLAGS += -include src/sound_names.h \
          -Isrc -Isrc/libmodplug -Isrc/timidity -I$(SDL2DIR)/include

OBJS = src/SDL_sound.o src/SDL_sound_aiff.o src/SDL_sound_au.o \
       src/SDL_sound_flac.o src/SDL_sound_midi.o src/SDL_sound_modplug.o \
       src/SDL_sound_mp3.o src/SDL_sound_raw.o src/SDL_sound_shn.o \
       src/SDL_sound_voc.o src/SDL_sound_vorbis.o src/SDL_sound_wav.o \
       src/libmodplug/fastmix.o src/libmodplug/load_669.o \
       src/libmodplug/load_amf.o src/libmodplug/load_ams.o \
       src/libmodplug/load_dbm.o src/libmodplug/load_dmf.o \
       src/libmodplug/load_dsm.o src/libmodplug/load_far.o \
       src/libmodplug/load_gdm.o src/libmodplug/load_it.o \
       src/libmodplug/load_mdl.o src/libmodplug/load_med.o \
       src/libmodplug/load_mod.o src/libmodplug/load_mt2.o \
       src/libmodplug/load_mtm.o src/libmodplug/load_okt.o \
       src/libmodplug/load_psm.o src/libmodplug/load_ptm.o \
       src/libmodplug/load_s3m.o src/libmodplug/load_stm.o \
       src/libmodplug/load_ult.o src/libmodplug/load_umx.o \
       src/libmodplug/load_xm.o src/libmodplug/mmcmp.o \
       src/libmodplug/modplug.o src/libmodplug/snd_dsp.o \
       src/libmodplug/snd_flt.o src/libmodplug/snd_fx.o \
       src/libmodplug/sndfile.o src/libmodplug/sndmix.o \
       src/timidity/common.o src/timidity/instrum.o src/timidity/mix.o \
       src/timidity/output.o src/timidity/playmidi.o \
       src/timidity/readmidi.o src/timidity/resample.o \
       src/timidity/tables.o src/timidity/timidity.o
TARGET = libSDL2_sound.a
TESTS = examples/playsound examples/playsound_simple

.PHONY: all tests clean

all: $(TARGET)

tests: $(TESTS)

$(TARGET): $(OBJS)
	rm -f $@
	$(AR) rcs $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

$(TESTS): %: %.c $(TARGET) $(SDL2DIR)/libSDL2_test.a $(SDL2DIR)/libSDL2.a
	$(CC) $(CFLAGS) -include $(SDL2DIR)/examples/upstream/amiga_test_preamble.h \
		-o $@ $< -L. -L$(SDL2DIR) -lSDL2_sound -lSDL2_test -lSDL2 $(LIBS)

clean:
	rm -f $(OBJS) $(TARGET) $(TESTS)
