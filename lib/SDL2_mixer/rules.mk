SDL2DIR ?= ../..

CFLAGS += $(FORMATS) -Iinclude -Isrc -Isrc/codecs -I$(SDL2DIR)/include

OBJS = src/effect_position.o src/effect_stereoreverse.o \
       src/effects_internal.o src/mixer.o src/music.o src/utils.o \
       src/codecs/load_aiff.o src/codecs/load_voc.o src/codecs/mp3utils.o \
       src/codecs/music_wav.o $(FORMAT_OBJS) src/codecs/music_minimp3.o \
       src/codecs/music_timidity.o src/codecs/timidity/common.o \
       src/codecs/timidity/instrum.o src/codecs/timidity/mix.o \
       src/codecs/timidity/output.o src/codecs/timidity/playmidi.o \
       src/codecs/timidity/readmidi.o src/codecs/timidity/resample.o \
       src/codecs/timidity/tables.o src/codecs/timidity/timidity.o
TARGET = libSDL2_mixer.a
TESTS = playwave playmus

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
		-o $@ $< -L. -L$(SDL2DIR) -lSDL2_mixer -lSDL2_test -lSDL2 $(LIBS)

clean:
	rm -f $(OBJS) $(TARGET) $(TESTS)
