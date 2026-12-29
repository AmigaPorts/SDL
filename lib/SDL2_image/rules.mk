SDL2DIR ?= ../..

CFLAGS += $(FORMATS) -Iinclude -I$(SDL2DIR)/include

OBJS = src/IMG.o src/IMG_bmp.o src/IMG_gif.o src/IMG_jpg.o src/IMG_lbm.o \
       src/IMG_pcx.o src/IMG_png.o src/IMG_pnm.o src/IMG_qoi.o \
       src/IMG_svg.o src/IMG_tga.o src/IMG_tif.o src/IMG_webp.o \
       src/IMG_xcf.o src/IMG_xpm.o src/IMG_xv.o src/IMG_avif.o \
       src/IMG_jxl.o $(PORT_OBJS)
TARGET = libSDL2_image.a
TESTS = examples/showimage examples/showanim test/testimage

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
		-o $@ $< -L. -L$(SDL2DIR) -lSDL2_image -lSDL2_test -lSDL2 $(LIBS)

clean:
	rm -f $(OBJS) $(TARGET) $(TESTS)
