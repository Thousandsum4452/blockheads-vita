# Blockheads Vita - plain Makefile for VitaSDK (arm-vita-eabi).
#   tools/build_vitagl.sh VITAGL_SOURCE      once: the vitaGL variant this port uses (build/vgl/libvitaGL.a)
#   tools/build_ffmpeg.sh FFMPEG_SOURCE      once: the decoder for the music (build/ffmpeg)
#   make VITASDK=/path                       -> blockheads-vita.vpk
# The bench (32-bit ARM Linux under qemu) is built and run by tests/run_bench.sh instead.

TITLE_ID   = BLKH00001
APP_NAME   = blockheads-vita
APP_SHORT  = Blockheads Vita
APP_TITLE  = Blockheads Vita
APP_VER    = 01.04
VITASDK   ?= /usr/local/vitasdk
PREFIX     = $(VITASDK)/bin/arm-vita-eabi
CC         = $(PREFIX)-gcc
BIN        = $(VITASDK)/bin
VGL        = build/vgl/libvitaGL.a
FF         = build/ffmpeg

SRCS = $(wildcard src/core/*.c) $(wildcard src/loader/*.c) $(wildcard src/android/*.c) $(wildcard src/jni/*.c) $(wildcard src/game/*.c) \
       $(wildcard src/audio/*.c) $(wildcard src/ui/*.c) $(wildcard src/setup/*.c) $(wildcard src/gfx/*.c) $(wildcard src/platform/*.c) $(wildcard src/platform/vita/*.c)
ASMS = src/loader/trampoline.S src/android/setjmp.S src/game/patches.S
# libdeflate (libs/libdeflate, MIT)
DEFLATE = $(patsubst %,build/libdeflate/%.c.o,deflate_decompress deflate_compress gzip_decompress gzip_compress crc32 arm/cpu_features utils)
OBJS = $(patsubst src/%,build/%.o,$(SRCS) $(ASMS)) $(DEFLATE)

CFLAGS  = -O2 -g -MMD -Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -ffunction-sections -fdata-sections \
          -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -std=gnu11 -Ibuild/vgl/source -I$(FF)/include -I$(VITASDK)/arm-vita-eabi/include/freetype2
LDFLAGS = -Wl,-q -Wl,--gc-sections -Wl,--no-warn-execstack -Wl,-z,nocopyreloc
LIBS    = $(FF)/lib/libavformat.a $(FF)/lib/libavcodec.a $(FF)/lib/libswresample.a $(FF)/lib/libavutil.a $(VGL) -lvitashark -lSceShaccCgExt -lmathneon -ltaihen_stub -lSceShaccCg_stub -lSceKernelDmacMgr_stub \
          -lfreetype -lpng -lkubridge_stub -lSceGxm_stub -lSceDisplay_stub -lSceCtrl_stub -lSceTouch_stub -lSceAudio_stub \
          -lSceAppMgr_stub -lSceAppUtil_stub -lScePower_stub -lSceRtc_stub -lSceSysmodule_stub \
          -lSceCommonDialog_stub -lSceIme_stub -lSceLibKernel_stub -lstdc++ -lz -lpthread -lm -lc

all: $(APP_NAME).vpk

build/%.c.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/libdeflate/%.c.o: libs/libdeflate/lib/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wno-sign-compare -c $< -o $@

build/%.S.o: src/%.S
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/$(APP_NAME).elf: $(OBJS) $(VGL) $(FF)/lib/libavutil.a $(FF)/lib/libavcodec.a
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJS) $(LIBS) -o $@

build/$(APP_NAME).velf: build/$(APP_NAME).elf
	$(BIN)/vita-elf-create $< $@

build/eboot.bin: build/$(APP_NAME).velf
	$(BIN)/vita-make-fself -s -c $< $@

build/param.sfo: Makefile
	@mkdir -p build
	$(BIN)/vita-mksfoex -s TITLE_ID=$(TITLE_ID) -s APP_VER=$(APP_VER) -s STITLE="$(APP_SHORT)" -d ATTRIBUTE2=12 "$(APP_TITLE)" $@

# The icon and the start page: the pictures of the game in own-look/ (Majic Jungle Software, used with permission). Without that folder: our own art in sce_sys.
LOOK_ICON = $(firstword $(wildcard own-look/icon0.png) sce_sys/icon0.png)
LOOK_BG = $(firstword $(wildcard own-look/bg.png) sce_sys/livearea/contents/bg.png)
LOOK_START = $(firstword $(wildcard own-look/startup.png) sce_sys/livearea/contents/startup.png)

$(APP_NAME).vpk: build/eboot.bin build/param.sfo $(wildcard sce_sys/* sce_sys/livearea/contents/* own-look/*)
	$(BIN)/vita-pack-vpk -s build/param.sfo -b build/eboot.bin \
		-a $(LOOK_ICON)=sce_sys/icon0.png \
		-a $(LOOK_BG)=sce_sys/livearea/contents/bg.png \
		-a $(LOOK_START)=sce_sys/livearea/contents/startup.png \
		-a sce_sys/livearea/contents/template.xml=sce_sys/livearea/contents/template.xml \
		$@

clean:
	rm -rf $(filter-out build/vgl build/ffmpeg,$(wildcard build/*)) $(APP_NAME).vpk

-include $(OBJS:.o=.d)
.PHONY: all clean
