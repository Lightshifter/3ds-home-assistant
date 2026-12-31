export DEVKITPRO ?= /opt/devkitpro
export DEVKITARM ?= $(DEVKITPRO)/devkitARM
export PATH := $(DEVKITARM)/bin:$(DEVKITPRO)/tools/bin:$(PATH)

ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS := -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections $(ARCH) -D__3DS__ -I$(DEVKITPRO)/libctru/include
SPECS := 3dsx.specs

.PHONY: all clean assets screenshots-host
all: HA-Remote-3DS.cia HA-Remote-3DS.3dsx

assets:
	python3 generate_assets.py

source/fonts.h icon.png banner.png audio.wav: generate_assets.py
	python3 generate_assets.py

build/main.o: source/main.c source/fonts.h source/core.h source/gfx.h source/ui.h
	mkdir -p build
	$(DEVKITARM)/bin/arm-none-eabi-gcc $(CFLAGS) -c source/main.c -o $@

build/ha-remote.elf: build/main.o
	$(DEVKITARM)/bin/arm-none-eabi-g++ $(ARCH) -specs=$(SPECS) -Wl,--gc-sections -o $@ $< -L$(DEVKITPRO)/libctru/lib -lctru -lm

icon.icn: icon.png
	bannertool makesmdh -s "HA Remote 3DS" -l "Control Home Assistant lights, switches and scenes" -p "Lightshifter" -i icon.png -o icon.icn

banner.bnr: banner.png audio.wav
	bannertool makebanner -i banner.png -a audio.wav -o banner.bnr

HA-Remote-3DS.cia: build/ha-remote.elf ha-remote.rsf icon.icn banner.bnr
	makerom -f cia -o $@ -elf build/ha-remote.elf -rsf ha-remote.rsf -icon icon.icn -banner banner.bnr -target t

HA-Remote-3DS.3dsx: build/ha-remote.elf icon.icn
	3dsxtool build/ha-remote.elf $@ --smdh=icon.icn

screenshots-host: source/main.c source/fonts.h source/core.h source/gfx.h source/ui.h host_render.c
	mkdir -p build
	gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror -DHOST_PREVIEW -Wno-unused-function host_render.c -lm -o build/screenshots-host
	python3 check_host.py

clean:
	rm -rf build HA-Remote-3DS.cia HA-Remote-3DS.3dsx icon.icn banner.bnr
