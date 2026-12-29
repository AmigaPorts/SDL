SDL2DIR ?= ../..

CFLAGS += -Iinclude -Isrc -I$(SDL2DIR)/include

OBJS = src/SDLnet.o src/SDLnetTCP.o src/SDLnetUDP.o src/SDLnetselect.o \
       $(PORT_OBJS)
TARGET = libSDL2_net.a
TESTS = examples/chat examples/chatd examples/showinterfaces

.PHONY: all tests clean

all: $(TARGET)

tests: $(TESTS)

$(TARGET): $(OBJS)
	rm -f $@
	$(AR) rcs $@ $(OBJS)

%_68k.o: %_68k.c
	$(M68K_CC) $(M68K_CFLAGS) -c -o $@ $<

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

$(TESTS): %: %.c $(TARGET) $(SDL2DIR)/libSDL2_test.a $(SDL2DIR)/libSDL2.a
	$(CC) $(CFLAGS) -include $(SDL2DIR)/examples/upstream/amiga_test_preamble.h \
		-o $@ $< -L. -L$(SDL2DIR) -lSDL2_net -lSDL2_test -lSDL2 $(LIBS)

clean:
	rm -f $(OBJS) $(TARGET) $(TESTS)
