SDL2DIR ?= ../..

CFLAGS += -I. -I$(SDL2DIR)/include

OBJS = SDL2_framerate.o SDL2_gfxPrimitives.o SDL2_imageFilter.o SDL2_rotozoom.o
TARGET = libSDL2_gfx.a
TESTS = test/testgfx test/testframerate test/testrotozoom test/testimagefilter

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
		-o $@ $< -L. -L$(SDL2DIR) -lSDL2_gfx -lSDL2_test -lSDL2 $(LIBS)

clean:
	rm -f $(OBJS) $(TARGET) $(TESTS)
